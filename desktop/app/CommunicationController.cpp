#include "CommunicationController.h"
#include "CommunicationFormat.h"
#include <QDBusArgument>
#include <QDBusVariant>
#include <QDateTime>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryFile>

namespace linkdeck {
namespace {
const QString Bluez = QStringLiteral("org.bluez");
const QString Telephony = QStringLiteral("org.pipewire.Telephony");
const QString TelephonyRoot = QStringLiteral("/org/pipewire/Telephony");
const QString Gateway = QStringLiteral("org.pipewire.Telephony.AudioGateway1");
const QString Call = QStringLiteral("org.pipewire.Telephony.Call1");
const QString Transport = QStringLiteral("org.pipewire.Telephony.AudioGatewayTransport1");
const QString Obex = QStringLiteral("org.bluez.obex");
const QString ObexRoot = QStringLiteral("/org/bluez/obex");
const QString Manager = QStringLiteral("org.freedesktop.DBus.ObjectManager");
const QString Properties = QStringLiteral("org.freedesktop.DBus.Properties");
const QString Hfp = QStringLiteral("0000111f-0000-1000-8000-00805f9b34fb");
const QString Map = QStringLiteral("00001132-0000-1000-8000-00805f9b34fb");
const QString A2dpSource = QStringLiteral("0000110a-0000-1000-8000-00805f9b34fb");
const QString A2dpSink = QStringLiteral("0000110b-0000-1000-8000-00805f9b34fb");
bool failed(const QDBusMessage &reply) { return reply.type() == QDBusMessage::ErrorMessage; }
QString failure(const QDBusMessage &reply) { return reply.errorMessage().left(240); }
}
CommunicationController::CommunicationController(QObject *parent)
    : CommunicationController(QDBusConnection::sessionBus(), QDBusConnection::systemBus(), parent) {}
CommunicationController::CommunicationController(const QDBusConnection &session,
    const QDBusConnection &system, QObject *parent)
    : QObject(parent), m_session(session), m_system(system)
{
    qDBusRegisterMetaType<DBusInterfaces>();
    qDBusRegisterMetaType<DBusObjects>();
    m_reduceOtherSounds = QSettings().value(QStringLiteral("Communication/reduceOtherSounds"), true).toBool();
    m_address = QSettings().value(QStringLiteral("Communication/phoneAddress")).toString();
    m_callStatus = tr("Connect a paired Bluetooth phone to call from your PC.");
    m_messageStatus = tr("Connect Bluetooth messaging to send SMS here.");
    auto *bluetoothWatcher = new QDBusServiceWatcher(Bluez, m_system,
        QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(bluetoothWatcher, &QDBusServiceWatcher::serviceOwnerChanged, this, [this]() {
        resetMediaAudioPolicy();
        scheduleBluetoothRefresh();
    });
    m_bluetoothRefreshTimer.setSingleShot(true);
    m_bluetoothRefreshTimer.setInterval(50);
    connect(&m_bluetoothRefreshTimer, &QTimer::timeout, this, &CommunicationController::refreshBluetooth);
    // React to media reconnects immediately; the regular poll also reconciles lost signals.
    m_system.connect(Bluez, {}, Manager, QStringLiteral("InterfacesAdded"),
        this, SLOT(scheduleBluetoothRefresh()));
    m_system.connect(Bluez, {}, Manager, QStringLiteral("InterfacesRemoved"),
        this, SLOT(scheduleBluetoothRefresh()));
    m_system.connect(Bluez, {}, Properties, QStringLiteral("PropertiesChanged"),
        this, SLOT(scheduleBluetoothRefresh()));
    auto *serviceWatcher = new QDBusServiceWatcher(this);
    serviceWatcher->setConnection(m_session);
    serviceWatcher->setWatchMode(QDBusServiceWatcher::WatchForOwnerChange);
    serviceWatcher->addWatchedService(Telephony);
    serviceWatcher->addWatchedService(Obex);
    connect(serviceWatcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
        [this](const QString &service, const QString &oldOwner, const QString &) {
            if (!oldOwner.isEmpty() && service == Obex) {
                ++m_messageGeneration;
                m_transferDeadline.stop(); m_transferRefreshing = false;
                m_messageSession.clear(); m_transferPath.clear();
                QFile::remove(m_outgoingPath); m_outgoingPath.clear();
                m_messageBusy = false;
                m_messageStatus = tr("Messaging disconnected. Check your phone before retrying a message.");
                emit changed();
            }
            if (!oldOwner.isEmpty() && service == Telephony) {
                ++m_generation;
                resetAudioPolicy();
                m_gateway.clear(); m_calls.clear(); m_callStarted.clear();
                m_pendingNumber.clear(); m_callDeadline.stop();
                m_dialSubmitted = false; m_callBusy = false; m_callError = true;
                m_audioRequested = false;
                stopAudio();
                m_callStatus = tr("Bluetooth calling disconnected.");
                emit changed();
            }
            refresh();
        });
    connect(&m_refreshTimer, &QTimer::timeout, this, &CommunicationController::refresh);
    m_refreshTimer.start(3000);
    m_transferDeadline.setSingleShot(true);
    m_transferDeadline.setInterval(90000);
    connect(&m_transferDeadline, &QTimer::timeout, this, [this]() {
        closeMessageSession();
        m_messageBusy = false;
        m_messageStatus = tr("The phone did not confirm the message. Check its outbox before trying again.");
        emit changed();
    });
    m_callDeadline.setSingleShot(true);
    m_callDeadline.setInterval(35000);
    connect(&m_callDeadline, &QTimer::timeout, this, [this]() {
        m_pendingNumber.clear(); m_dialSubmitted = false;
        m_callError = true;
        m_callStatus = tr("The phone did not confirm the call. Check the phone before trying again.");
        emit changed();
    });
    connect(&m_audioRelease, &QProcess::finished, this, [this]() { releasePhoneAudio(); });
    connect(&m_audioRelease, &QProcess::errorOccurred, this, [this]() {
        if (m_audioRelease.error() == QProcess::FailedToStart) {
            m_releaseNodes.clear(); finishAudioSwitch();
        }
    });
    connect(&m_audioDiscovery, &QProcess::errorOccurred, this, [this]() {
        if (m_stoppingAudio || m_audioDiscovery.error() != QProcess::FailedToStart) return;
        m_audioSwitching = false;
        m_audioRequested = false;
        m_audioStatus = tr("Could not inspect call audio. Check that pipewire-bin is installed.");
        emit changed();
    });
    m_session.connect(Telephony, {}, Manager, QStringLiteral("InterfacesAdded"),
        this, SLOT(refresh()));
    m_session.connect(Telephony, {}, Manager, QStringLiteral("InterfacesRemoved"),
        this, SLOT(refresh()));
    m_session.connect(Telephony, {}, Properties, QStringLiteral("PropertiesChanged"),
        this, SLOT(refresh()));
    m_session.connect(Obex, {}, Properties, QStringLiteral("PropertiesChanged"),
        this, SLOT(refresh()));
    m_session.connect(Obex, {}, Manager, QStringLiteral("InterfacesRemoved"),
        this, SLOT(messageInterfacesRemoved(QDBusObjectPath,QStringList)));
    connect(&m_audioDiscovery, &QProcess::finished, this, [this](int code) {
        if (m_stoppingAudio || (!m_audioRequested && !m_audioSwitching)) return;
        if (code != 0) {
            m_audioSwitching = false;
            m_audioStatus = tr("Could not inspect call audio. Select the audio device on your phone.");
            emit changed(); return;
        }
        const auto objects = QJsonDocument::fromJson(m_audioDiscovery.readAllStandardOutput()).array();
        QSet<QString> deviceIds;
        for (const auto &value : objects) {
            const auto object = value.toObject();
            const auto props = object.value(QStringLiteral("info")).toObject()
                .value(QStringLiteral("props")).toObject();
            if (props.value(QStringLiteral("api.bluez5.address")).toString().compare(
                    m_address, Qt::CaseInsensitive) == 0)
                deviceIds.insert(QString::number(object.value(QStringLiteral("id")).toInt()));
        }
        QString source, sink, pcSource, pcSink;
        QSet<QString> phoneNodeNames;
        m_phoneNodeIds.clear();
        for (const auto &value : objects) {
            for (const auto &entry : value.toObject().value(QStringLiteral("metadata")).toArray()) {
                const auto item = entry.toObject();
                const QString name = item.value(QStringLiteral("value")).toObject().value(QStringLiteral("name")).toString();
                if (item.value(QStringLiteral("key")).toString() == QLatin1String("default.audio.source")) pcSource = name;
                if (item.value(QStringLiteral("key")).toString() == QLatin1String("default.audio.sink")) pcSink = name;
            }
        }
        for (const auto &value : objects) {
            const auto props = value.toObject().value(QStringLiteral("info")).toObject()
                .value(QStringLiteral("props")).toObject();
            const auto device = props.value(QStringLiteral("device.id"));
            if (!deviceIds.contains(device.isDouble() ? QString::number(device.toInt()) : device.toString()))
                continue;
            phoneNodeNames.insert(props.value(QStringLiteral("node.name")).toString());
            // The audio-gateway device contains both media and call nodes. Only SCO
            // call nodes may be routed or suspended by the call controls.
            if (props.value(QStringLiteral("api.bluez5.profile")).toString() != QLatin1String("headset-audio-gateway"))
                continue;
            const QString type = props.value(QStringLiteral("media.class")).toString();
            if (type == QLatin1String("Audio/Source") || type == QLatin1String("Audio/Sink"))
                m_phoneNodeIds.append(QString::number(value.toObject().value(QStringLiteral("id")).toInt()));
            if (type == QLatin1String("Audio/Source")) source = props.value(QStringLiteral("node.name")).toString();
            if (type == QLatin1String("Audio/Sink")) sink = props.value(QStringLiteral("node.name")).toString();
        }
        if (!m_audioRequested && m_audioSwitching) {
            m_releaseNodes = m_phoneNodeIds;
            releasePhoneAudio();
            return;
        }
        if (source.isEmpty() || sink.isEmpty()) {
            m_audioStatus = tr("Waiting for the phone's Bluetooth call-audio devices.");
            emit changed();
            return;
        }
        if (pcSource.isEmpty() || pcSink.isEmpty() || phoneNodeNames.contains(pcSource) || phoneNodeNames.contains(pcSink)) {
            m_audioStatus = tr("Select a PC microphone and speakers in system sound settings.");
            emit changed();
            return;
        }
        const QString loopback = QStandardPaths::findExecutable(QStringLiteral("pw-loopback"));
        if (loopback.isEmpty()) {
            m_audioStatus = tr("Install pipewire-bin to use the PC microphone and speakers.");
            emit changed();
            return;
        }
        const QString routeProperties = QStringLiteral(
            "{ media.role = Communication node.dont-reconnect = true node.dont-fallback = true }");
        m_speaker.start(loopback, {QStringLiteral("--name"), QStringLiteral("linkdeck-call-speaker"),
            QStringLiteral("--capture"), source, QStringLiteral("--playback"), pcSink,
            QStringLiteral("--capture-props"), routeProperties,
            QStringLiteral("--playback-props"), routeProperties});
        m_microphone.setProgram(loopback);
        m_microphone.setArguments({QStringLiteral("--name"), QStringLiteral("linkdeck-call-microphone"),
            QStringLiteral("--playback"), sink, QStringLiteral("--capture"), pcSource,
            QStringLiteral("--capture-props"), routeProperties,
            QStringLiteral("--playback-props"), routeProperties});
        if (!m_microphoneMuted) m_microphone.start();
        m_audioStatus = tr("Connecting PC microphone and speakers…");
        emit changed();
    });
    for (auto *process : {&m_speaker, &m_microphone}) {
        connect(process, &QProcess::started, this, [this]() {
            if (m_speaker.state() == QProcess::Running && (m_microphoneMuted || m_microphone.state() == QProcess::Running)) {
                m_ducking.setActive(m_reduceOtherSounds && m_audioRequested && !m_stoppingAudio);
                m_audioStatus = m_microphoneMuted ? tr("PC microphone muted") : tr("PC microphone and speakers connected");
                emit changed();
            }
        });
        connect(process, &QProcess::errorOccurred, this, [this, process]() {
            if (m_stoppingAudio || (process == &m_microphone && m_microphoneMuted)) return;
            stopAudio();
            m_audioRequested = false;
            m_audioStatus = tr("PC audio could not start. Check the Bluetooth audio connection.");
            emit changed();
        });
        connect(process, &QProcess::finished, this, [this, process]() {
            if (m_stoppingAudio || !m_audioRequested || (process == &m_microphone && m_microphoneMuted)) return;
            stopAudio();
            m_audioRequested = false;
            m_audioStatus = tr("PC audio stopped. Reconnect call audio to try again.");
            emit changed();
        });
    }
    refresh();
}
CommunicationController::~CommunicationController()
{
    resetAudioPolicy();
    m_audioRequested = false;
    stopAudio();
    closeMessageSession();
}
void CommunicationController::request(const QDBusConnection &bus, const QString &service,
    const QString &path, const QString &interface, const QString &method,
    const QVariantList &args, ReplyHandler handler, int timeout)
{
    auto message = QDBusMessage::createMethodCall(service, path, interface, method);
    message.setArguments(args);
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(message, timeout), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [watcher, handler]() {
        const QDBusMessage reply = watcher->reply();
        watcher->deleteLater();
        handler(reply);
    });
}
QVariantMap CommunicationController::selectedPhone() const
{
    for (const auto &phone : m_phones)
        if (phone.toMap().value(QStringLiteral("address")).toString() == m_address) return phone.toMap();
    return {};
}
QString CommunicationController::phoneName() const { return selectedPhone().value(QStringLiteral("name")).toString(); }
void CommunicationController::selectPhone(const QString &address)
{
    if (address == m_address || m_callBusy || m_messageBusy || !m_calls.isEmpty() || !m_pendingNumber.isEmpty()) return;
    bool found = false;
    for (const auto &phone : m_phones)
        found |= phone.toMap().value(QStringLiteral("address")).toString() == address;
    if (!found) return;
    ++m_generation;
    resetMediaAudioPolicy();
    closeMessageSession();
    stopAudio();
    m_audioRequested = false;
    m_callerProfiles.clear(); m_callerLookups.clear();
    m_address = address;
    m_gateway.clear();
    m_calls.clear();
    QSettings().setValue(QStringLiteral("Communication/phoneAddress"), address);
    m_callStatus = tr("Connect this phone for calls.");
    m_messageStatus = tr("Connect this phone for SMS.");
    emit changed();
    refresh();
}
void CommunicationController::refresh()
{
    refreshTelephony();
    refreshTransfer();
    refreshBluetooth();
}
void CommunicationController::scheduleBluetoothRefresh()
{
    if (!m_bluetoothRefreshTimer.isActive()) m_bluetoothRefreshTimer.start();
}
void CommunicationController::refreshBluetooth()
{
    if (m_refreshing) { m_bluetoothRefreshPending = true; return; }
    m_refreshing = true;
    const int generation = m_mediaPolicyGeneration;
    request(m_system, Bluez, QStringLiteral("/"), Manager, QStringLiteral("GetManagedObjects"), {},
        [this, generation](const QDBusMessage &reply) {
            m_refreshing = false;
            if (m_bluetoothRefreshPending) {
                m_bluetoothRefreshPending = false;
                scheduleBluetoothRefresh();
            }
            if (generation != m_mediaPolicyGeneration) { scheduleBluetoothRefresh(); return; }
            QVariantList phones;
            DBusObjects objects;
            if (!failed(reply) && !reply.arguments().isEmpty()) {
                objects = qdbus_cast<DBusObjects>(reply.arguments().first());
                for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
                    const auto props = it.value().value(QStringLiteral("org.bluez.Device1"));
                    const auto uuids = qdbus_cast<QStringList>(props.value(QStringLiteral("UUIDs")));
                    if (!props.value(QStringLiteral("Paired")).toBool()
                        || (!uuids.contains(Hfp) && !uuids.contains(Map))) continue;
                    phones.append(QVariantMap{{QStringLiteral("path"), it.key().path()},
                        {QStringLiteral("address"), props.value(QStringLiteral("Address"))},
                        {QStringLiteral("name"), props.value(QStringLiteral("Alias"))},
                        {QStringLiteral("connected"), props.value(QStringLiteral("Connected"))},
                        {QStringLiteral("calls"), uuids.contains(Hfp)}, {QStringLiteral("messages"), uuids.contains(Map)}});
                }
            }
            if (m_phones != phones) {
                m_phones = phones;
                if (!m_messageSession.isEmpty() && !selectedPhone().value(QStringLiteral("connected")).toBool()) {
                    closeMessageSession(); m_messageBusy = false;
                    m_messageStatus = tr("Phone disconnected. Check its outbox before retrying a message.");
                }
                emit changed();
            }
            if (m_address.isEmpty() && phones.size() == 1)
                selectPhone(phones.first().toMap().value(QStringLiteral("address")).toString());
            else if (!failed(reply)) enforceCallsOnlyAudio(objects);
            else if (!m_address.isEmpty()) {
                m_mediaAudioStatus = tr("Could not check Bluetooth audio. Check your phone's audio output.");
                emit changed();
            }
        });
}
void CommunicationController::resetMediaAudioPolicy()
{
    ++m_mediaPolicyGeneration;
    m_mediaDisconnecting = false;
    m_mediaAudioConnected = false;
    m_mediaRetryTimer.invalidate();
    m_mediaAudioStatus.clear();
}
void CommunicationController::enforceCallsOnlyAudio(const DBusObjects &objects)
{
    const auto phone = selectedPhone();
    const QString path = phone.value(QStringLiteral("path")).toString();
    bool mediaConnected = false;
    if (!path.isEmpty() && phone.value(QStringLiteral("connected")).toBool()) {
        for (const auto &interfaces : objects) {
            const auto transport = interfaces.value(QStringLiteral("org.bluez.MediaTransport1"));
            // Transport.UUID describes the LOCAL endpoint (sink). DisconnectProfile
            // takes the REMOTE service (source). Never disconnect the device or HFP.
            if (qdbus_cast<QDBusObjectPath>(transport.value(QStringLiteral("Device"))).path() == path
                && transport.value(QStringLiteral("UUID")).toString().compare(A2dpSink, Qt::CaseInsensitive) == 0) {
                mediaConnected = true;
                break;
            }
        }
    }
    m_mediaAudioConnected = mediaConnected;
    if (!mediaConnected) {
        m_mediaRetryTimer.invalidate();
        if (!m_mediaAudioStatus.isEmpty()) { m_mediaAudioStatus.clear(); emit changed(); }
        return;
    }
    if (m_mediaDisconnecting || (m_mediaRetryTimer.isValid() && m_mediaRetryTimer.elapsed() < 5000)) return;
    m_mediaDisconnecting = true;
    m_mediaRetryTimer.start();
    m_mediaAudioStatus = tr("Returning music and other sounds to your phone…");
    emit changed();
    const int generation = m_mediaPolicyGeneration;
    request(m_system, Bluez, path, QStringLiteral("org.bluez.Device1"),
        QStringLiteral("DisconnectProfile"), {A2dpSource}, [this, generation](const QDBusMessage &reply) {
            if (generation != m_mediaPolicyGeneration) return;
            m_mediaDisconnecting = false;
            if (failed(reply) && m_mediaAudioConnected) {
                m_mediaAudioStatus = tr("Turn off Media audio for this PC in your phone's Bluetooth settings. Keep Calls enabled.");
                emit changed();
            }
            // Confirm removal before reporting calls-only audio, including on errors.
            scheduleBluetoothRefresh();
        });
}
void CommunicationController::applyCallObjects(const QString &gateway, const DBusObjects &objects)
{
    QVariantList calls;
    QSet<QString> paths;
    for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
        if (gateway.isEmpty() || !it.key().path().startsWith(gateway + QLatin1Char('/'))
            || !it.value().contains(Call)) continue;
        const auto props = it.value().value(Call);
        if (props.value(QStringLiteral("State")).toString() == QLatin1String("disconnected")) continue;
        const QString number = props.value(QStringLiteral("LineIdentification")).toString();
        const QString key = normalizedPhoneNumber(number);
        const QString state = props.value(QStringLiteral("State")).toString();
        const auto profile = m_callerProfiles.value(key);
        paths.insert(it.key().path());
        if (state == QLatin1String("active") && !m_callStarted.contains(it.key().path()))
            m_callStarted.insert(it.key().path(), QDateTime::currentMSecsSinceEpoch());
        calls.append(QVariantMap{{QStringLiteral("path"), it.key().path()},
            {QStringLiteral("number"), number},
            {QStringLiteral("name"), profile.value(QStringLiteral("name"), props.value(QStringLiteral("Name")))},
            {QStringLiteral("photoUrl"), profile.value(QStringLiteral("photoUrl"), QString())},
            {QStringLiteral("connectedAt"), m_callStarted.value(it.key().path())},
            {QStringLiteral("state"), state}});
        lookupCaller(number);
    }
    for (auto it = m_callStarted.begin(); it != m_callStarted.end();)
        if (!paths.contains(it.key())) it = m_callStarted.erase(it); else ++it;
    if (!calls.isEmpty()) {
        m_pendingNumber.clear(); m_dialSubmitted = false; m_callDeadline.stop();
    }
    const bool hadCalls = !m_calls.isEmpty();
    const bool changedState = gateway != m_gateway || calls != m_calls;
    if (gateway != m_gateway) {
        resetAudioPolicy();
        if (!m_gateway.isEmpty()) {
            ++m_generation;
            m_pendingNumber.clear(); m_callDeadline.stop(); m_dialSubmitted = false;
            m_callBusy = false;
            m_callError = hadCalls;
            if (hadCalls) m_callStatus = tr("Bluetooth calling disconnected. Check the call on your phone.");
        }
    }
    if (!hadCalls && !calls.isEmpty()) m_callError = false;
    m_gateway = gateway; m_calls = calls;
    if (changedState && !m_callError) {
        if (!gateway.isEmpty() && !m_callBusy) m_callStatus = tr("Bluetooth calling ready");
        if (gateway.isEmpty() && !m_callBusy) m_callStatus = tr("Connect your phone's Bluetooth call profile.");
    }
    if ((hadCalls && calls.isEmpty()) || gateway.isEmpty()) {
        resetAudioPolicy();
        if (hadCalls && calls.isEmpty()) { m_callerProfiles.clear(); m_callerLookups.clear(); }
        m_microphoneMuted = false;
        m_audioRequested = false;
        stopAudio();
    }
    if (changedState) emit changed();
    updateAudio();
    if (!m_pendingNumber.isEmpty() && !m_callBusy && !m_gateway.isEmpty()) dialPending();
}
void CommunicationController::refreshTelephony()
{
    if (m_telephonyRefreshing) return;
    m_telephonyRefreshing = true;
    const int generation = m_generation;
    request(m_session, Telephony, TelephonyRoot, Manager, QStringLiteral("GetManagedObjects"), {},
        [this, generation](const QDBusMessage &reply) {
            if (generation != m_generation) { m_telephonyRefreshing = false; return; }
            QString gateway;
            if (!failed(reply) && !reply.arguments().isEmpty()) {
                const auto objects = qdbus_cast<DBusObjects>(reply.arguments().first());
                for (auto it = objects.cbegin(); it != objects.cend(); ++it)
                    if (it.value().value(Gateway).value(QStringLiteral("Address")).toString()
                        .compare(m_address, Qt::CaseInsensitive) == 0 && !m_address.isEmpty()) gateway = it.key().path();
            }
            if (gateway.isEmpty()) {
                m_telephonyRefreshing = false;
                applyCallObjects({}, {});
                return;
            }
            request(m_session, Telephony, gateway, Manager, QStringLiteral("GetManagedObjects"), {},
                [this, gateway, generation](const QDBusMessage &callsReply) {
                    m_telephonyRefreshing = false;
                    if (generation != m_generation) return;
                    if (failed(callsReply)) {
                        m_callStatus = tr("Could not read call state: %1").arg(failure(callsReply));
                        emit changed();
                        return;
                    }
                    applyCallObjects(gateway, callsReply.arguments().isEmpty() ? DBusObjects()
                        : qdbus_cast<DBusObjects>(callsReply.arguments().first()));
                });
        });
}
void CommunicationController::connectCalls()
{
    const auto phone = selectedPhone();
    if (m_callBusy) return;
    if (phone.isEmpty()) {
        m_pendingNumber.clear(); m_callDeadline.stop(); m_callError = true;
        m_callStatus = tr("Select a paired phone in Bluetooth settings to make a call.");
        emit changed(); return;
    }
    if (!phone.value(QStringLiteral("calls")).toBool()) {
        m_pendingNumber.clear(); m_callDeadline.stop(); m_callError = true;
        m_callStatus = tr("This Bluetooth device does not support phone calls."); emit changed(); return;
    }
    m_callBusy = true;
    m_callError = false;
    m_callStatus = tr("Connecting Bluetooth calls…"); emit changed();
    const int generation = m_generation;
    request(m_system, Bluez, phone.value(QStringLiteral("path")).toString(),
        QStringLiteral("org.bluez.Device1"), QStringLiteral("ConnectProfile"), {Hfp},
        [this, generation](const QDBusMessage &reply) {
            if (generation != m_generation) return;
            m_callBusy = false;
            if (failed(reply)) { m_pendingNumber.clear(); m_callDeadline.stop(); m_callError = true; }
            m_callStatus = failed(reply) ? tr("Could not connect calls: %1").arg(failure(reply))
                : tr("Checking Bluetooth calling…");
            emit changed(); refresh();
        }, 25000);
}
QVariantMap CommunicationController::pendingCall() const
{
    if (m_pendingNumber.isEmpty()) return {};
    auto call = m_callerProfiles.value(m_pendingNumber);
    call.insert(QStringLiteral("number"), m_pendingNumber);
    call.insert(QStringLiteral("state"), m_dialSubmitted ? QStringLiteral("dialing") : QStringLiteral("connecting"));
    return call;
}
void CommunicationController::lookupCaller(const QString &number)
{
    const QString key = normalizedPhoneNumber(number);
    if (key.isEmpty() || m_callerLookups.contains(key)) return;
    m_callerLookups.insert(key);
    const int generation = m_generation;
    request(m_session, QStringLiteral("org.linkdeck.Service1"), QStringLiteral("/org/linkdeck/Service1"),
        QStringLiteral("org.linkdeck.Service1"), QStringLiteral("PhoneContactForNumber"), {key},
        [this, key, generation](const QDBusMessage &reply) {
            if (generation != m_generation || failed(reply) || reply.arguments().isEmpty()) return;
            const auto profile = qdbus_cast<QVariantMap>(reply.arguments().first());
            if (profile.isEmpty()) return;
            m_callerProfiles.insert(key, profile);
            emit changed(); refreshTelephony();
        });
}
void CommunicationController::dial(const QString &input, const QString &name, const QString &photoUrl)
{
    const QString number = normalizedPhoneNumber(input);
    if (m_callBusy || !m_pendingNumber.isEmpty() || !m_calls.isEmpty()) return;
    if (number.isEmpty()) {
        m_callError = true; m_callStatus = tr("Enter a valid phone number."); emit changed(); return;
    }
    m_callerProfiles.clear(); m_callerLookups.clear();
    if (!name.isEmpty()) m_callerProfiles.insert(number, {{QStringLiteral("name"), name}, {QStringLiteral("photoUrl"), photoUrl}});
    lookupCaller(number);
    m_pendingNumber = number; m_dialSubmitted = false; m_callError = false;
    m_callDeadline.start();
    if (m_gateway.isEmpty()) connectCalls(); else dialPending();
}
void CommunicationController::cancelPendingCall()
{
    if (m_dialSubmitted || m_pendingNumber.isEmpty()) return;
    m_pendingNumber.clear(); m_callDeadline.stop();
    m_callStatus = tr("Call canceled."); emit changed();
}
void CommunicationController::dialPending()
{
    if (m_dialSubmitted || m_pendingNumber.isEmpty() || m_gateway.isEmpty() || !m_calls.isEmpty()) return;
    m_dialSubmitted = true;
    m_callBusy = true; m_callStatus = tr("Starting call…"); emit changed();
    const int generation = m_generation;
    request(m_session, Telephony, m_gateway, Gateway, QStringLiteral("Dial"), {m_pendingNumber},
        [this, generation](const QDBusMessage &reply) {
            if (generation != m_generation) return;
            m_callBusy = false;
            if (failed(reply)) {
                m_pendingNumber.clear(); m_dialSubmitted = false; m_callDeadline.stop();
                m_callError = true; m_callStatus = tr("Call failed: %1").arg(failure(reply));
            } else { m_callStatus = tr("Dialing…"); m_audioRequested = true; }
            emit changed(); refreshTelephony();
        }, 20000);
}
void CommunicationController::callCommand(const QString &path, const QString &method)
{
    if (m_callBusy) return;
    bool found = false;
    for (const auto &call : m_calls) found |= call.toMap().value(QStringLiteral("path")).toString() == path;
    if (!found) return;
    m_callBusy = true; emit changed();
    const int generation = m_generation;
    request(m_session, Telephony, path, Call, method, {}, [this, method, generation](const QDBusMessage &reply) {
        if (generation != m_generation) return;
        m_callBusy = false;
        m_callError = failed(reply);
        if (failed(reply)) m_callStatus = tr("Call control failed: %1").arg(failure(reply));
        else if (method == QLatin1String("Answer")) m_audioRequested = true;
        emit changed(); refreshTelephony();
    });
}
void CommunicationController::answer(const QString &path) { callCommand(path, QStringLiteral("Answer")); }
void CommunicationController::hangup(const QString &path) { callCommand(path, QStringLiteral("Hangup")); }
void CommunicationController::setReduceOtherSounds(bool enabled)
{
    if (enabled == m_reduceOtherSounds) return;
    m_reduceOtherSounds = enabled;
    QSettings().setValue(QStringLiteral("Communication/reduceOtherSounds"), enabled);
    m_ducking.setActive(enabled && m_audioRequested && m_speaker.state() == QProcess::Running);
    emit changed();
}

void CommunicationController::stopAudio()
{
    m_ducking.setActive(false);
    ++m_audioGeneration;
    m_audioActivated = false;
    m_audioActivating = false;
    m_stoppingAudio = true;
    for (auto *process : {&m_audioDiscovery, &m_speaker, &m_microphone}) {
        if (process->state() == QProcess::NotRunning) continue;
        process->kill();
        process->waitForFinished(250);
    }
    m_stoppingAudio = false;
}
void CommunicationController::setMicrophoneMuted(bool muted)
{
    if (!m_audioRequested || m_calls.isEmpty() || muted == m_microphoneMuted) return;
    m_microphoneMuted = muted;
    if (muted && m_microphone.state() != QProcess::NotRunning) {
        m_microphone.kill(); m_microphone.waitForFinished(250);
    } else if (!muted && m_speaker.state() == QProcess::Running
        && m_microphone.state() == QProcess::NotRunning) m_microphone.start();
    m_audioStatus = muted ? tr("PC microphone muted")
        : m_speaker.state() == QProcess::Running && m_microphone.state() == QProcess::Running
            ? tr("PC microphone and speakers connected") : tr("Connecting PC microphone and speakers…");
    emit changed();
}
void CommunicationController::resetAudioPolicy()
{
    m_audioSwitching = false;
    m_releaseNodes.clear();
    if (m_audioRelease.state() != QProcess::NotRunning) {
        m_audioRelease.kill(); m_audioRelease.waitForFinished(250);
    }
    if (m_rejectSco && !m_gateway.isEmpty()) {
        auto message = QDBusMessage::createMethodCall(Telephony, m_gateway, Properties, QStringLiteral("Set"));
        message.setArguments({Transport, QStringLiteral("RejectSCO"), QVariant::fromValue(QDBusVariant(false))});
        m_session.asyncCall(message);
    }
    m_rejectSco = false;
}
void CommunicationController::setComputerAudio(bool enabled)
{
    if (m_calls.isEmpty() || m_audioSwitching) return;
    stopAudio();
    m_audioSwitching = true;
    m_audioRequested = enabled;
    m_audioStatus = enabled ? tr("Switching to PC audio…") : tr("Switching to phone…");
    const int generation = m_audioGeneration;
    request(m_session, Telephony, m_gateway, Properties, QStringLiteral("Set"),
        {Transport, QStringLiteral("RejectSCO"), QVariant::fromValue(QDBusVariant(!enabled))},
        [this, enabled, generation](const QDBusMessage &reply) {
            if (generation != m_audioGeneration) return;
            if (failed(reply)) {
                m_audioSwitching = false;
                m_audioStatus = tr("Audio switch unavailable. Choose the audio device on your phone.");
                emit changed(); return;
            }
            m_rejectSco = !enabled;
            if (enabled) { m_audioSwitching = false; updateAudio(); }
            else {
                const QString dump = QStandardPaths::findExecutable(QStringLiteral("pw-dump"));
                if (dump.isEmpty()) finishAudioSwitch();
                else {
                    m_audioDiscovery.start(dump, {});
                    QTimer::singleShot(3000, this, [this, generation]() {
                        if (generation == m_audioGeneration && m_audioDiscovery.state() != QProcess::NotRunning)
                            m_audioDiscovery.kill();
                    });
                }
            }
            emit changed();
        });
    emit changed();
}
void CommunicationController::releasePhoneAudio()
{
    if (!m_audioSwitching || m_audioRequested) return;
    if (m_releaseNodes.isEmpty()) { finishAudioSwitch(); return; }
    const QString cli = QStandardPaths::findExecutable(QStringLiteral("pw-cli"));
    if (cli.isEmpty()) { m_releaseNodes.clear(); finishAudioSwitch(); return; }
    m_audioRelease.start(cli, {QStringLiteral("send-command"), m_releaseNodes.takeFirst(), QStringLiteral("Suspend")});
    const int generation = m_audioGeneration;
    QTimer::singleShot(2000, this, [this, generation]() {
        if (generation == m_audioGeneration && m_audioRelease.state() != QProcess::NotRunning) m_audioRelease.kill();
    });
}
void CommunicationController::finishAudioSwitch(int attempt)
{
    if (!m_audioSwitching || m_audioRequested) return;
    const int generation = m_audioGeneration;
    request(m_session, Telephony, m_gateway, Properties, QStringLiteral("Get"),
        {Transport, QStringLiteral("State")}, [this, attempt, generation](const QDBusMessage &reply) {
            if (generation != m_audioGeneration || !m_audioSwitching) return;
            const QString state = !failed(reply) && !reply.arguments().isEmpty()
                ? qdbus_cast<QDBusVariant>(reply.arguments().first()).variant().toString() : QString();
            if (state == QLatin1String("idle")) {
                m_audioSwitching = false; m_audioStatus = tr("Call audio is on your phone");
            } else if (!failed(reply) && attempt < 5) {
                QTimer::singleShot(500, this, [this, generation, attempt]() {
                    if (generation == m_audioGeneration) finishAudioSwitch(attempt + 1);
                });
                return;
            } else {
                m_audioSwitching = false;
                m_audioStatus = tr("PC audio stopped. Select Phone in the phone's call-audio menu to finish switching.");
            }
            emit changed();
        });
}
void CommunicationController::updateAudio()
{
    bool active = false;
    for (const auto &call : m_calls) active |= call.toMap().value(QStringLiteral("state")).toString() == QLatin1String("active");
    if (!active) {
        if (m_audioActivated || m_audioActivating || m_audioDiscovery.state() != QProcess::NotRunning
            || m_speaker.state() != QProcess::NotRunning || m_microphone.state() != QProcess::NotRunning) stopAudio();
        return;
    }
    if (m_audioSwitching || !m_audioRequested || m_speaker.state() != QProcess::NotRunning
        || m_audioDiscovery.state() != QProcess::NotRunning) return;
    if (m_audioActivating) return;
    if (!m_audioActivated) {
        m_audioActivating = true;
        const int generation = m_audioGeneration;
        request(m_session, Telephony, m_gateway,
            QStringLiteral("org.pipewire.Telephony.AudioGatewayTransport1"), QStringLiteral("Activate"), {},
            [this, generation](const QDBusMessage &reply) {
                if (generation != m_audioGeneration) return;
                m_audioActivating = false;
                if (!m_audioRequested) return;
                if (failed(reply)) {
                    m_audioRequested = false;
                    m_audioStatus = tr("Bluetooth call audio could not connect: %1").arg(failure(reply));
                    emit changed();
                    return;
                }
                m_audioActivated = true;
                updateAudio();
            });
        return;
    }
    const QString executable = QStandardPaths::findExecutable(QStringLiteral("pw-dump"));
    if (executable.isEmpty()) { m_audioStatus = tr("Install pipewire-bin for PC call audio."); emit changed(); return; }
    m_audioDiscovery.start(executable, {});
    const int generation = m_audioGeneration;
    QTimer::singleShot(2000, &m_audioDiscovery, [this, generation]() {
        if (generation == m_audioGeneration && m_audioDiscovery.state() != QProcess::NotRunning) m_audioDiscovery.kill();
    });
}
void CommunicationController::closeMessageSession()
{
    ++m_messageGeneration;
    m_transferDeadline.stop(); m_transferRefreshing = false;
    if (!m_messageSession.isEmpty()) {
        auto message = QDBusMessage::createMethodCall(Obex, ObexRoot,
            QStringLiteral("org.bluez.obex.Client1"), QStringLiteral("RemoveSession"));
        message.setArguments({QVariant::fromValue(QDBusObjectPath(m_messageSession))});
        m_session.asyncCall(message);
    }
    m_messageSession.clear(); m_transferPath.clear();
    if (!m_outgoingPath.isEmpty()) QFile::remove(m_outgoingPath);
    m_outgoingPath.clear();
}
void CommunicationController::messageInterfacesRemoved(const QDBusObjectPath &path,
    const QStringList &interfaces)
{
    if (path.path() != m_messageSession || !interfaces.contains(QStringLiteral("org.bluez.obex.MessageAccess1"))) return;
    closeMessageSession();
    m_messageBusy = false;
    m_messageStatus = tr("Messaging disconnected. Check your phone before retrying a message.");
    emit changed();
}
void CommunicationController::connectMessages()
{
    if (m_messageBusy || m_address.isEmpty() || messageReady()) return;
    if (!selectedPhone().value(QStringLiteral("messages")).toBool()) {
        m_messageStatus = tr("This phone does not expose Bluetooth messaging."); emit changed(); return;
    }
    m_messageBusy = true;
    const int generation = ++m_messageGeneration;
    m_messageStatus = tr("Connecting messages. Allow message access on your phone if asked."); emit changed();
    request(m_session, Obex, ObexRoot, QStringLiteral("org.bluez.obex.Client1"),
        QStringLiteral("CreateSession"), {m_address, QVariantMap{{QStringLiteral("Target"), QStringLiteral("map")}}},
        [this, generation](const QDBusMessage &reply) {
            if (generation != m_messageGeneration) return;
            if (failed(reply) || reply.arguments().isEmpty()) {
                m_messageBusy = false;
                m_messageStatus = tr("Could not connect messaging: %1").arg(failure(reply)); emit changed(); return;
            }
            m_messageSession = qdbus_cast<QDBusObjectPath>(reply.arguments().first()).path();
            request(m_session, Obex, m_messageSession, QStringLiteral("org.bluez.obex.MessageAccess1"),
                QStringLiteral("SetFolder"), {QStringLiteral("telecom/msg")}, [this, generation](const QDBusMessage &folderReply) {
                    if (generation != m_messageGeneration) return;
                    m_messageBusy = false;
                    if (failed(folderReply)) {
                        closeMessageSession();
                        m_messageStatus = tr("Phone message access was not available: %1").arg(failure(folderReply));
                    } else m_messageStatus = tr("SMS ready. Messages are sent through the selected phone.");
                    emit changed();
                });
        }, 25000);
}
void CommunicationController::sendMessage(const QString &number, const QString &text)
{
    const QByteArray message = smsBMessage(number, text);
    if (!messageReady() || m_messageBusy || message.isEmpty() || !m_messagesDirectory.isValid()) return;
    QTemporaryFile file(m_messagesDirectory.filePath(QStringLiteral("message-XXXXXX.bmsg")));
    if (!file.open() || file.write(message) != message.size() || !file.flush()) {
        m_messageStatus = tr("Could not prepare this message."); emit changed(); return;
    }
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    file.setAutoRemove(false); m_outgoingPath = file.fileName(); file.close();
    m_messageBusy = true; m_messageStatus = tr("Sending SMS to phone…"); emit changed();
    const int generation = m_messageGeneration;
    m_transferDeadline.start();
    request(m_session, Obex, m_messageSession, QStringLiteral("org.bluez.obex.MessageAccess1"),
        QStringLiteral("PushMessage"), {m_outgoingPath, QStringLiteral("outbox"),
            QVariantMap{{QStringLiteral("Charset"), QStringLiteral("utf8")},
                {QStringLiteral("Transparent"), false}, {QStringLiteral("Retry"), false}}},
        [this, generation](const QDBusMessage &reply) {
            if (generation != m_messageGeneration) return;
            if (failed(reply) || reply.arguments().isEmpty()) {
                m_transferDeadline.stop();
                m_messageBusy = false;
                m_messageStatus = tr("Message submission failed: %1. Check your phone before retrying.").arg(failure(reply));
                QFile::remove(m_outgoingPath); m_outgoingPath.clear();
                emit changed(); return;
            }
            m_transferPath = qdbus_cast<QDBusObjectPath>(reply.arguments().first()).path();
            refreshTransfer();
        }, 25000);
}
void CommunicationController::refreshTransfer()
{
    if (m_transferPath.isEmpty() || m_transferRefreshing) return;
    m_transferRefreshing = true;
    const int generation = m_messageGeneration;
    request(m_session, Obex, m_transferPath, Properties, QStringLiteral("GetAll"),
        {QStringLiteral("org.bluez.obex.Transfer1")}, [this, generation](const QDBusMessage &reply) {
            if (generation != m_messageGeneration) return;
            m_transferRefreshing = false;
            const auto props = reply.arguments().isEmpty() ? QVariantMap()
                : qdbus_cast<QVariantMap>(reply.arguments().first());
            const QString state = props.value(QStringLiteral("Status")).toString();
            if (failed(reply) || state == QLatin1String("error") || state == QLatin1String("complete")) {
                m_transferDeadline.stop();
                m_messageBusy = false;
                const bool complete = !failed(reply) && state == QLatin1String("complete");
                m_messageStatus = complete ? tr("Submitted to your phone for delivery.")
                    : tr("Message transfer failed. Check your phone before trying again.");
                m_transferPath.clear(); QFile::remove(m_outgoingPath); m_outgoingPath.clear();
                emit changed();
                if (complete) emit messageSubmitted();
            }
        });
}
}
