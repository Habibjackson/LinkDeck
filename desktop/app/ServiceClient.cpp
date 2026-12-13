#include "ServiceClient.h"
#include "../core/ContactMatching.h"
#include "../core/OutgoingSource.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusArgument>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QClipboard>
#include <QGuiApplication>
#include <QDesktopServices>
#include <QDateTime>
#include <QUrl>
#include <QCryptographicHash>
#include <QFile>
#include <QSet>
#include <algorithm>
#include <QSaveFile>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QtConcurrent>

namespace linkdeck {
namespace {
constexpr auto ServiceName = "org.linkdeck.Service1";
constexpr auto ObjectPath = "/org/linkdeck/Service1";
constexpr auto SystemdName = "org.freedesktop.systemd1";
constexpr auto SystemdPath = "/org/freedesktop/systemd1";
constexpr auto UserUnit = "linkdeckd.service";

QVariantMap decodedMap(QVariant value)
{
    if (value.metaType() == QMetaType::fromType<QDBusVariant>())
        value = value.value<QDBusVariant>().variant();
    QVariantMap result = value.metaType() == QMetaType::fromType<QDBusArgument>()
        ? qdbus_cast<QVariantMap>(value.value<QDBusArgument>()) : value.toMap();
    if (result.contains(QStringLiteral("phoneState")))
        result[QStringLiteral("phoneState")] = decodedMap(result.value(QStringLiteral("phoneState")));
    return result;
}

QVariantList decodedMaps(const QVariantList &items)
{
    QVariantList result;
    result.reserve(items.size());
    for (QVariant value : items) {
        result.append(decodedMap(value));
    }
    return result;
}
}

ServiceClient::ServiceClient(QObject *parent)
    : QObject(parent)
    , m_devices(this)
    , m_watcher(QString::fromLatin1(ServiceName), QDBusConnection::sessionBus(),
          QDBusServiceWatcher::WatchForOwnerChange, this)
{
    m_galleryRefreshTimer.setSingleShot(true);
    m_galleryRefreshTimer.setInterval(400);
    connect(&m_galleryRefreshTimer, &QTimer::timeout, this, &ServiceClient::refreshSelectedMedia);
    m_photoOpenTimer.setInterval(750);
    connect(&m_photoOpenTimer, &QTimer::timeout, this, &ServiceClient::checkPhotoFile);
    m_cachePath = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)
        + QStringLiteral("/last-phone-state.json");
    restoreCache();
    m_dialerSearchTimer.setSingleShot(true);
    m_dialerSearchTimer.setInterval(160);
    connect(&m_dialerSearchTimer, &QTimer::timeout, this, [this]() {
        if (!m_available || dialerDigits(m_dialerQuery).size() < 2) return;
        const auto request = m_dialerRequest;
        const auto epoch = m_serviceEpoch;
        QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
            QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
        auto *watcher = new QDBusPendingCallWatcher(service.asyncCall(QStringLiteral("DialerContacts"), m_dialerQuery), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, request, epoch]() {
            QDBusPendingReply<QVariantList> reply = *watcher;
            watcher->deleteLater();
            if (request != m_dialerRequest || epoch != m_serviceEpoch || !m_available || reply.isError()) return;
            m_dialerMatches = decodedMaps(reply.value());
            emit dialerMatchesChanged();
        });
    });
    connect(this, &ServiceClient::phonePeopleChanged, this, [this]() {
        if (!m_dialerQuery.isEmpty()) findDialerContacts(m_dialerQuery);
    });
    connect(&m_cacheTimer, &QTimer::timeout, this, &ServiceClient::saveCache);
    m_cacheTimer.start(30000);
    m_serviceStartTimeout.setSingleShot(true);
    connect(&m_serviceStartTimeout, &QTimer::timeout, this, &ServiceClient::checkConnection);
    QDBusConnection::sessionBus().connect(QString::fromLatin1(ServiceName),
        QString::fromLatin1(ObjectPath), QString::fromLatin1(ServiceName),
        QStringLiteral("StatusChanged"), this, SLOT(fetchStatus()));
    QDBusConnection::sessionBus().connect(QString::fromLatin1(ServiceName),
        QString::fromLatin1(ObjectPath), QString::fromLatin1(ServiceName),
        QStringLiteral("DevicesChanged"), this, SLOT(onDevicesChanged()));
    QDBusConnection::sessionBus().connect(QString::fromLatin1(ServiceName),
        QString::fromLatin1(ObjectPath), QString::fromLatin1(ServiceName),
        QStringLiteral("PendingPairingChanged"), this, SLOT(fetchPendingPairing()));
    connect(&m_watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
        [this](const QString &, const QString &, const QString &newOwner) {
            ++m_serviceEpoch;
            m_statusLoading = false;
            m_devicesLoading = false;
            if (newOwner.isEmpty()) {
                setOffline();
                finishConnectionCheck();
            } else {
                if (m_serviceStartTimeout.isActive()) {
                    m_serviceStartTimeout.stop();
                    m_checkRequested = true;
                }
                refresh();
            }
        });
    connect(&m_timer, &QTimer::timeout, this, &ServiceClient::refresh);
    QDBusConnection::sessionBus().connect(QString::fromLatin1(ServiceName),
        QString::fromLatin1(ObjectPath), QString::fromLatin1(ServiceName),
        QStringLiteral("SelectedMediaChanged"), this,
        SLOT(onSelectedMediaChanged()));
    QDBusConnection::sessionBus().connect(QString::fromLatin1(ServiceName),
        QString::fromLatin1(ObjectPath), QString::fromLatin1(ServiceName),
        QStringLiteral("PhonePeopleChanged"), this,
        SLOT(onPhonePeopleChanged()));
    m_invitationTimer.setSingleShot(true);
    connect(&m_invitationTimer, &QTimer::timeout, this, [this]() {
        m_invitation.clear();
        m_pairingError = QStringLiteral("Invitation expired. Create a new one.");
        emit pairingChanged();
    });
    m_progressClock.start();
    auto *incoming = new QTimer(this);
    incoming->setInterval(1000);
    connect(incoming, &QTimer::timeout, this, &ServiceClient::fetchTransfers);
    connect(this, &ServiceClient::transfersChanged, incoming, [this, incoming]() {
        const bool receiving = std::any_of(m_transfers.cbegin(), m_transfers.cend(), [](const QVariant &item) {
            return item.toMap().value("state") == "receiving";
        });
        if (!m_available || !receiving) incoming->stop();
        else if (!incoming->isActive()) incoming->start();
    });
    auto *progress = new QTimer(this);
    progress->setInterval(1000);
    connect(progress, &QTimer::timeout, this, &ServiceClient::fetchOutgoingFiles);
    connect(this, &ServiceClient::outgoingFilesChanged, progress, [this, progress]() {
        if (!m_available || m_outgoingFiles.isEmpty())
            progress->stop();
        else if (!progress->isActive())
            progress->start();
    });
    m_timer.start(5000);
    refresh();
    refreshStartup();
}

ServiceClient::~ServiceClient() { m_hash.cancel(); saveCache(); }

void ServiceClient::restoreCache()
{
    QFile file(m_cachePath);
    if (!file.open(QIODevice::ReadOnly) || file.size() > 32 * 1024 * 1024) return;
    const auto data = QJsonDocument::fromJson(file.readAll()).object().toVariantMap();
    if (data.value(QStringLiteral("version")).toInt() != 1) return;
    m_deviceInfo = data.value(QStringLiteral("devices")).toList();
    m_selectedMedia = data.value(QStringLiteral("media")).toList();
    m_cachedPhoneContacts = data.value(QStringLiteral("contacts")).toList();
    m_phoneContacts = m_cachedPhoneContacts;
    m_recentPhoneCalls = data.value(QStringLiteral("calls")).toList();
    m_notifications = data.value(QStringLiteral("notifications")).toList();
    m_photos = data.value(QStringLiteral("photos")).toList();
    m_sharedItems = data.value(QStringLiteral("sharedItems")).toList();
    setOffline();
}

void ServiceClient::saveCache()
{
    const QVariantMap data{{QStringLiteral("version"), 1}, {QStringLiteral("devices"), m_deviceInfo},
        {QStringLiteral("media"), m_selectedMedia}, {QStringLiteral("contacts"), m_cachedPhoneContacts},
        {QStringLiteral("calls"), m_recentPhoneCalls}, {QStringLiteral("notifications"), m_notifications},
        {QStringLiteral("photos"), m_photos}, {QStringLiteral("sharedItems"), m_sharedItems}};
    const QByteArray bytes = QJsonDocument(QJsonObject::fromVariantMap(data)).toJson(QJsonDocument::Compact);
    if (bytes.size() > 32 * 1024 * 1024) return;
    const QString directory = QFileInfo(m_cachePath).absolutePath();
    if (!QDir().mkpath(directory)) return;
    QFile::setPermissions(directory, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    QSaveFile file(m_cachePath);
    if (!file.open(QIODevice::WriteOnly)) return;
    file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    if (file.write(bytes) == bytes.size()) file.commit();
}

void ServiceClient::onDevicesChanged() { fetchDevices(); }

void ServiceClient::controlPhone(const QString &deviceId, const QString &action, const QString &value)
{
    if (!m_available || deviceId.isEmpty()) return;
    m_phoneControlStatus = QStringLiteral("Waiting for your phone…");
    emit stateChanged();
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("ControlPhone"), deviceId, action, value), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        QDBusPendingReply<QString> reply = *watcher;
        watcher->deleteLater();
        m_phoneControlStatus = reply.isError() ? QStringLiteral("Could not reach your phone.") : reply.value();
        emit stateChanged();
        fetchDevices();
    });
}

bool ServiceClient::available() const { return m_available; }
QString ServiceClient::state() const { return m_state; }
QString ServiceClient::detail() const { return m_detail; }
int ServiceClient::deviceCount() const { return m_deviceCount; }
QAbstractItemModel *ServiceClient::devices() { return &m_devices; }
QString ServiceClient::invitation() const { return m_invitation; }
QString ServiceClient::manualPairingCode() const
{
    return QJsonDocument::fromJson(m_invitation.toUtf8()).object()
        .value(QStringLiteral("manualCode")).toString();
}

void ServiceClient::copyPairingCode() const
{
    const QString code = manualPairingCode();
    if (!code.isEmpty())
        QGuiApplication::clipboard()->setText(code);
}
QVariantMap ServiceClient::pendingPairing() const { return m_pendingPairing; }
QString ServiceClient::pairingError() const { return m_pairingError; }
QVariantList ServiceClient::sharedItems() const { return m_sharedItems; }
QVariantList ServiceClient::outgoingShares() const { return m_outgoingShares; }
QString ServiceClient::shareStatus() const { return m_shareStatus; }
QVariantList ServiceClient::notifications() const { return m_notifications; }
int ServiceClient::notificationRetentionDays() const { return m_notificationRetentionDays; }
QVariantList ServiceClient::transfers() const { return m_transfers; }
QString ServiceClient::transferInbox() const { return m_transferInbox; }
QString ServiceClient::inboxStatus() const { return m_inboxStatus; }
QVariantList ServiceClient::photos() const { return m_photos; }
QVariantList ServiceClient::selectedMedia() const { return m_selectedMedia; }
QVariantList ServiceClient::phoneContacts() const {
    if (m_available) return m_phoneContacts;
    QVariantList result;
    for (const QVariant &value : m_cachedPhoneContacts) {
        const auto entry = value.toMap();
        if (m_contactSearch.isEmpty() || entry.value(QStringLiteral("name")).toString().contains(m_contactSearch, Qt::CaseInsensitive)
            || entry.value(QStringLiteral("numbers")).toStringList().join(QString()).contains(m_contactSearch)) result.append(value);
    }
    return result;
}
void ServiceClient::findDialerContacts(const QString &number)
{
    ++m_dialerRequest;
    m_dialerSearchTimer.stop();
    m_dialerQuery = number.left(80);
    m_dialerMatches = m_available ? QVariantList() : dialerSuggestions(m_cachedPhoneContacts, m_dialerQuery);
    emit dialerMatchesChanged();
    if (m_available && dialerDigits(m_dialerQuery).size() >= 2) m_dialerSearchTimer.start();
}

bool ServiceClient::phoneContactsHasMore() const { return m_phoneContactsHasMore; }
QVariantList ServiceClient::recentPhoneCalls() const { return m_recentPhoneCalls; }
bool ServiceClient::selectedMediaHasMore() const { return m_selectedMediaHasMore; }
QString ServiceClient::photoPreviewStatus() const { return m_photoPreviewStatus; }
QString ServiceClient::photoImportStatus() const { return m_photoImportStatus; }
QVariantList ServiceClient::outgoingFiles() const { return m_outgoingFiles; }
QString ServiceClient::fileStatus() const { return m_fileStatus; }
bool ServiceClient::startupAvailable() const { return m_startupAvailable; }
bool ServiceClient::startupEnabled() const { return m_startupEnabled; }
bool ServiceClient::startupBusy() const { return m_startupBusy; }
QString ServiceClient::startupStatus() const { return m_startupStatus; }

void ServiceClient::refreshStartup()
{
    if (m_startupBusy)
        return;
    QDBusInterface manager(QString::fromLatin1(SystemdName),
        QString::fromLatin1(SystemdPath), QString::fromLatin1(SystemdName) +
            QStringLiteral(".Manager"), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(manager.asyncCall(
        QStringLiteral("GetUnitFileState"), QString::fromLatin1(UserUnit)), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [this, watcher]() {
            QDBusPendingReply<QString> reply = *watcher;
            watcher->deleteLater();
            const QString state = reply.isError() ? QString() : reply.value();
            m_startupAvailable = state == QLatin1String("enabled")
                || state == QLatin1String("disabled")
                || state == QLatin1String("enabled-runtime")
                || state == QLatin1String("linked");
            m_startupEnabled = state == QLatin1String("enabled")
                || state == QLatin1String("enabled-runtime");
            m_startupStatus = !m_startupAvailable
                ? QStringLiteral("Startup control is unavailable. Install the desktop package or check the user service.")
                : m_startupEnabled
                    ? QStringLiteral("The background service starts at login.")
                    : QStringLiteral("The service starts when LinkDeck opens.");
            emit startupChanged();
        });
}

void ServiceClient::setStartupEnabled(bool enabled)
{
    if (!m_startupAvailable || m_startupBusy || enabled == m_startupEnabled)
        return;
    m_startupBusy = true;
    m_startupStatus = QStringLiteral("Updating startup setting…");
    emit startupChanged();
    QDBusInterface manager(QString::fromLatin1(SystemdName),
        QString::fromLatin1(SystemdPath), QString::fromLatin1(SystemdName) +
            QStringLiteral(".Manager"), QDBusConnection::sessionBus());
    const QDBusPendingCall call = enabled
        ? manager.asyncCall(QStringLiteral("EnableUnitFiles"),
            QStringList{QString::fromLatin1(UserUnit)}, false, false)
        : manager.asyncCall(QStringLiteral("DisableUnitFiles"),
            QStringList{QString::fromLatin1(UserUnit)}, false);
    auto *watcher = new QDBusPendingCallWatcher(call, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [this, watcher]() {
            const QDBusMessage reply = watcher->reply();
            watcher->deleteLater();
            if (reply.type() == QDBusMessage::ErrorMessage) {
                m_startupBusy = false;
                m_startupStatus = QStringLiteral("Could not update the startup setting.");
                emit startupChanged();
                return;
            }
            QDBusInterface reloadManager(QString::fromLatin1(SystemdName),
                QString::fromLatin1(SystemdPath),
                QString::fromLatin1(SystemdName) + QStringLiteral(".Manager"),
                QDBusConnection::sessionBus());
            auto *reload = new QDBusPendingCallWatcher(
                reloadManager.asyncCall(QStringLiteral("Reload")), this);
            connect(reload, &QDBusPendingCallWatcher::finished, this,
                [this, reload]() {
                    const bool failed = reload->reply().type()
                        == QDBusMessage::ErrorMessage;
                    reload->deleteLater();
                    m_startupBusy = false;
                    if (failed) {
                        m_startupStatus = QStringLiteral(
                            "Startup changed, but systemd could not reload. Reopen LinkDeck to check it.");
                        emit startupChanged();
                    } else {
                        refreshStartup();
                    }
                });
        });
}

void ServiceClient::setOffline()
{
    m_available = false;
    m_devicesCurrent = false;
    m_listeningPort = -1;
    m_networkIssue.clear();
    m_canRetryNetwork = false;
    m_state = QStringLiteral("offline");
    m_detail = QStringLiteral("Background service is not running");
    for (QVariant &value : m_deviceInfo) {
        auto device = value.toMap();
        device[QStringLiteral("online")] = false;
        auto state = device.value(QStringLiteral("phoneState")).toMap();
        state[QStringLiteral("controlsReady")] = false;
        state[QStringLiteral("pending")] = false;
        device[QStringLiteral("phoneState")] = state;
        value = device;
    }
    m_deviceCount = m_deviceInfo.size();
    m_devices.replace(m_deviceInfo);
    m_invitation.clear();
    m_invitationTimer.stop();
    m_pendingPairing.clear();
    m_uploads.clear();
    m_downloads.clear();
    m_phoneControlStatus.clear();
    emit stateChanged();
    emit pairingChanged();
    emit sharedItemsChanged();
    emit outgoingSharesChanged();
    emit notificationsChanged();
    emit transfersChanged();
    emit photosChanged();
    emit selectedMediaChanged();
    emit phonePeopleChanged();
    emit outgoingFilesChanged();
}

void ServiceClient::checkConnection()
{
    if (m_recoveryPending || m_serviceStartTimeout.isActive()) return;
    m_checkRequested = true;
    fetchStatus();
    fetchDevices();
}

void ServiceClient::recoverConnection()
{
    if (m_checkRequested || m_recoveryPending || m_serviceStartTimeout.isActive()) return;
    const bool start = !m_available;
    const bool canRecover = start ? m_startupAvailable : m_canRetryNetwork;
    if (!canRecover) {
        checkConnection();
        return;
    }

    auto request = start
        ? QDBusMessage::createMethodCall(QString::fromLatin1(SystemdName),
            QString::fromLatin1(SystemdPath), QStringLiteral("org.freedesktop.systemd1.Manager"),
            QStringLiteral("StartUnit"))
        : QDBusMessage::createMethodCall(QString::fromLatin1(ServiceName),
            QString::fromLatin1(ObjectPath), QString::fromLatin1(ServiceName),
            QStringLiteral("RetryNetwork"));
    if (start)
        request << QString::fromLatin1(UserUnit) << QStringLiteral("fail");
    else
        request.setAutoStartService(false);

    m_recoveryPending = true;
    const auto epoch = m_serviceEpoch;
    auto *watcher = new QDBusPendingCallWatcher(
        QDBusConnection::sessionBus().asyncCall(request, start ? 3000 : 30000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, start, epoch]() {
        watcher->deleteLater();
        m_recoveryPending = false;
        // StartUnit only queues a job. Wait for the daemon to own its bus name.
        if (start && !watcher->isError() && epoch == m_serviceEpoch && !m_available)
            m_serviceStartTimeout.start(5000);
        else
            checkConnection();
    });
}

void ServiceClient::finishConnectionCheck()
{
    if (!m_checkRequested || m_statusLoading || m_devicesLoading) return;
    m_checkRequested = false;
    emit connectionChecked();
}

void ServiceClient::refresh()
{
    fetchStatus();
    fetchDevices();
    fetchPendingPairing();
    fetchSharedItems();
    fetchOutgoingShares();
    fetchNotifications();
    fetchNotificationRetention();
    fetchTransfers();
    fetchPhotos();
    if (m_selectedMedia.isEmpty() && !m_selectedMediaLoading)
        loadMoreSelectedMedia();
    if (m_phoneContacts.isEmpty() && !m_phoneContactsLoading)
        loadMorePhoneContacts();
    fetchRecentPhoneCalls();
    fetchOutgoingFiles();
}

void ServiceClient::measureTransfers(QVariantList &items, bool outgoing)
{
    const auto now = m_progressClock.elapsed();
    auto &previous = outgoing ? m_uploads : m_downloads;
    QHash<QString, Sample> active;
    for (auto &value : items) {
        auto item = value.toMap();
        if (!outgoing && item.value("state") != "receiving") continue;
        const qint64 bytes = outgoing ? item.value("sentBytes", -1).toLongLong()
                                      : item.value("confirmedBytes").toLongLong();
        if (bytes < 0) continue;
        const QString id = item.value("id").toString();
        auto sample = previous.value(id, Sample{bytes, now, 0});
        const auto elapsed = now - sample.time;
        // Full refreshes can arrive between ticks. Ignore very short intervals
        // and reset estimates after a restart, stall or computer sleep.
        if (bytes < sample.bytes || elapsed > 5000) {
            sample = {bytes, now, 0};
        } else if (elapsed >= 700) {
            sample = {bytes, now, (bytes - sample.bytes) * 1000 / elapsed};
        }
        active.insert(id, sample);
        if (sample.rate > 0 && bytes < item.value("size").toLongLong()) {
            item.insert("bytesPerSecond", sample.rate);
            value = item;
        }
    }
    previous.swap(active);
}

void ServiceClient::fetchOutgoingFiles()
{
    if (!m_available)
        return;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    const quint64 epoch = m_serviceEpoch;
    auto *watcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("OutgoingFiles")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, epoch]() {
        QDBusPendingReply<QVariantList> reply = *watcher;
        watcher->deleteLater();
        if (reply.isError() || !m_available || epoch != m_serviceEpoch) return;
        QVariantList items = decodedMaps(reply.value());
        measureTransfers(items, true);
        if (m_outgoingFiles != items) {
            if (items.size() < m_outgoingFiles.size()) fetchTransfers();
            m_outgoingFiles = items;
            if (items.isEmpty()) m_fileStatus.clear();
            emit outgoingFilesChanged();
        }
    });
}

void ServiceClient::chooseFiles()
{
    if (preparingFiles()) return;
    const auto paths = QFileDialog::getOpenFileNames(nullptr, tr("Choose files to send"), {}, {},
        nullptr, QFileDialog::DontResolveSymlinks);
    QList<QUrl> urls;
    for (const auto &path : paths) urls.append(QUrl::fromLocalFile(path));
    if (!urls.isEmpty()) addFiles(urls);
}

void ServiceClient::addFiles(const QList<QUrl> &urls)
{
    if (preparingFiles()) return;
    QSet<QString> seen;
    for (const auto &item : std::as_const(m_selectedFiles))
        seen.insert(item.toMap().value(QStringLiteral("path")).toString());
    int skipped = 0;
    int duplicates = 0;
    bool full = false;
    for (const auto &url : urls) {
        if (m_selectedFiles.size() >= 20) {
            full = true;
            break;
        }
        if (!url.isLocalFile() || !url.host().isEmpty() || !QDir::isAbsolutePath(url.toLocalFile())) {
            ++skipped;
            continue;
        }
        const QFileInfo info(url.toLocalFile());
        const QString name = info.fileName();
        const QString path = info.canonicalFilePath();
        if (path.isEmpty() || !info.isFile() || info.isSymLink() || !info.isReadable()
            || info.size() < 0 || info.size() > 100000000000LL || name.toUtf8().size() > 240
            || name.contains(QLatin1Char('\\')) || info.lastModified().toMSecsSinceEpoch() <= 0
            || std::any_of(name.cbegin(), name.cend(), [](QChar ch) { return !ch.isPrint(); })) {
            ++skipped;
            continue;
        }
        if (seen.contains(path)) {
            ++duplicates;
            continue;
        }
        seen.insert(path);
        m_selectedFiles.append(QVariantMap{{QStringLiteral("path"), path},
            {QStringLiteral("name"), name}, {QStringLiteral("size"), info.size()},
            {QStringLiteral("modifiedMs"), info.lastModified().toMSecsSinceEpoch()}});
    }
    QStringList notes;
    if (skipped) notes << tr("Skipped %1 unsupported items. Choose readable local files up to 100 GB.").arg(skipped);
    if (duplicates) notes << tr("Duplicates skipped: %1.").arg(duplicates);
    if (full) notes << tr("Only the first 20 files were added.");
    m_selectionMessage = notes.join(QLatin1Char(' '));
    emit fileSelectionChanged();
}

void ServiceClient::resetFiles()
{
    if (preparingFiles()) return;
    m_selectedFiles.clear();
    m_selectionMessage.clear();
    emit fileSelectionChanged();
}

void ServiceClient::removeFile(int index)
{
    if (preparingFiles() || index < 0 || index >= m_selectedFiles.size()) return;
    m_selectedFiles.removeAt(index);
    m_selectionMessage.clear();
    emit fileSelectionChanged();
}

void ServiceClient::queueFiles(const QString &deviceId)
{
    if (preparingFiles() || m_selectedFiles.isEmpty() || deviceId.isEmpty() || !m_available)
        return;
    const auto matches = [&deviceId](const QVariant &entry) {
        return entry.toMap().value(QStringLiteral("id")).toString() == deviceId;
    };
    if (std::none_of(m_deviceInfo.cbegin(), m_deviceInfo.cend(), matches)) return;
    m_fileTarget = deviceId;
    m_batchSize = int(m_selectedFiles.size());
    m_stopFiles = false;
    m_fileStatus.clear();
    emit outgoingFilesChanged();
    prepareNextFile();
}

void ServiceClient::stopPreparingFiles()
{
    if (!preparingFiles()) return;
    m_stopFiles = true;
    m_hash.cancel();
}

void ServiceClient::finishFileBatch(const QString &error)
{
    m_fileTarget.clear();
    const int done = m_batchSize - int(m_selectedFiles.size());
    m_selectionMessage = error.isEmpty() ? QString() : tr("%1 of %2 queued. %3").arg(done).arg(m_batchSize).arg(error);
    if (done > 0) {
        m_fileStatus = done == 1 ? tr("File queued. Open LinkDeck on your phone to save it.")
            : tr("%1 files queued. Open LinkDeck on your phone to save them.").arg(done);
        emit outgoingFilesChanged();
    }
    fetchOutgoingFiles();
    fetchTransfers();
    emit fileSelectionChanged();
    if (m_selectedFiles.isEmpty()) emit filesQueued();
}

void ServiceClient::prepareNextFile()
{
    if (m_selectedFiles.isEmpty()) return finishFileBatch({});
    if (m_stopFiles) return finishFileBatch(tr("Stopped. Review the remaining files."));
    if (!m_available) return finishFileBatch(tr("Desktop service unavailable."));
    const auto file = m_selectedFiles.first().toMap();
    const QString path = file.value(QStringLiteral("path")).toString();
    const auto size = file.value(QStringLiteral("size")).toLongLong();
    const auto modified = file.value(QStringLiteral("modifiedMs")).toLongLong();
    m_selectionMessage = tr("Checking file %1 of %2").arg(m_batchSize - m_selectedFiles.size() + 1).arg(m_batchSize);
    m_fileProgress = 0;
    emit fileProgressChanged();
    emit fileSelectionChanged();
    auto *watcher = new QFutureWatcher<QByteArray>(this);
    connect(watcher, &QFutureWatcher<QByteArray>::progressValueChanged, this, [this](int progress) {
        m_fileProgress = progress;
        emit fileProgressChanged();
    });
    connect(watcher, &QFutureWatcher<QByteArray>::finished, this, [this, watcher, path, size, modified]() {
        watcher->deleteLater();
        if (m_stopFiles || !m_available) return prepareNextFile();
        if (!watcher->future().resultCount())
            return finishFileBatch(tr("The first file changed or cannot be read. Remove it and select it again."));
        QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
            QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
        auto *queued = new QDBusPendingCallWatcher(service.asyncCall(QStringLiteral("QueueFile"),
            m_fileTarget, path, size, QString::fromLatin1(watcher->result()), modified), this);
        connect(queued, &QDBusPendingCallWatcher::finished, this, [this, queued]() {
            QDBusPendingReply<QString> reply = *queued;
            queued->deleteLater();
            if (reply.isError() || reply.value().isEmpty())
                return finishFileBatch(tr("Couldn’t queue the first file. Check the phone queue and try again."));
            m_retrySources.insert(reply.value(), new QVariantMap(m_selectedFiles.first().toMap()));
            m_selectedFiles.removeFirst();
            prepareNextFile();
        });
    });
    m_hash = QtConcurrent::run([path, size, modified](QPromise<QByteArray> &promise) {
        promise.setProgressRange(0, 100);
        const int fd = openUnchangedSource(path, size, modified);
        if (fd < 0) return;
        QFile source;
        if (!source.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
            ::close(fd);
            return;
        }
        QCryptographicHash hash(QCryptographicHash::Sha256);
        QByteArray buffer(1024 * 1024, Qt::Uninitialized);
        qint64 read = 0;
        while (read < size) {
            if (promise.isCanceled()) return;
            const auto count = source.read(buffer.data(), qMin<qint64>(buffer.size(), size - read));
            if (count <= 0) return;
            hash.addData(QByteArrayView(buffer.constData(), count));
            read += count;
            promise.setProgressValue(int(100 * read / size));
        }
        if (source.size() == size && source.fileTime(QFileDevice::FileModificationTime).toMSecsSinceEpoch() == modified)
            promise.addResult(hash.result().toHex());
    });
    watcher->setFuture(m_hash);
}

void ServiceClient::reviewRetry(const QString &id)
{
    if (preparingFiles() || !m_selectedFiles.isEmpty()) return;
    const auto *file = m_retrySources.object(id);
    if (file) {
        // Keep the original size and mtime for the normal queue-time checks.
        m_selectedFiles.append(*file);
        emit fileSelectionChanged();
    }
}

void ServiceClient::cancelOutgoingFile(const QString &deviceId, const QString &fileId)
{
    if (!m_available || deviceId.isEmpty() || fileId.isEmpty())
        return;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(service.asyncCall(
        QStringLiteral("CancelOutgoingFile"), deviceId, fileId), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        QDBusPendingReply<bool> reply = *watcher;
        watcher->deleteLater();
        m_fileStatus = reply.value() ? QString() : tr("Couldn’t cancel the file. Check its latest status.");
        emit outgoingFilesChanged();
        fetchOutgoingFiles();
        fetchTransfers();
    });
}

void ServiceClient::fetchPhotos()
{
    if (!m_available)
        return;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("Photos")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        QDBusPendingReply<QVariantList> reply = *watcher;
        watcher->deleteLater();
        const QVariantList items = decodedMaps(reply.value());
        if (!reply.isError() && m_photos != items) {
            m_photos = items;
            emit photosChanged();
        }
    });
}

void ServiceClient::refreshSelectedMedia()
{
    if (!m_available) return;
    if (m_selectedMediaLoading) {
        m_selectedMediaRefreshPending = true;
        return;
    }
    m_selectedMediaReplacing = true;
    m_selectedMediaRefreshTarget = std::max(50, int(m_selectedMedia.size()));
    m_selectedMediaRefreshBuffer.clear();
    loadMoreSelectedMedia();
}

void ServiceClient::onSelectedMediaChanged()
{
    if (!m_galleryRefreshTimer.isActive()) m_galleryRefreshTimer.start();
}

void ServiceClient::onPhonePeopleChanged()
{
    refreshPhonePeople();
}

// Keep global lookups independent of the Contacts pane's filter and paging.
void ServiceClient::lookupSearchContacts(const QString &query)
{
    const auto request = ++m_searchRequest;
    const auto term = query.trimmed().left(100);
    if (term.isEmpty()) return;
    if (!m_available) {
        emit searchContactsReady(m_cachedPhoneContacts);
        return;
    }
    const auto epoch = m_serviceEpoch;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(service.asyncCall(
        QStringLiteral("PhoneContactsPage"), 0, 30, term), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, request, epoch]() {
        QDBusPendingReply<QVariantList> reply = *watcher;
        watcher->deleteLater();
        if (request != m_searchRequest || epoch != m_serviceEpoch) return;
        emit searchContactsReady(reply.isError() ? m_cachedPhoneContacts : decodedMaps(reply.value()));
    });
}

void ServiceClient::searchPhoneContacts(const QString &search)
{
    const QString value = search.trimmed().left(100);
    if (m_contactSearch == value) return;
    m_contactSearch = value;
    refreshPhonePeople();
}

void ServiceClient::refreshPhonePeople()
{
    if (!m_available) { emit phonePeopleChanged(); return; }
    fetchRecentPhoneCalls();
    if (m_phoneContactsLoading) {
        m_phoneContactsRefreshPending = true;
        return;
    }
    m_phoneContactsReplacing = true;
    m_phoneContactsRefreshTarget = m_contactSearch == m_loadedContactSearch ? std::max(100, int(m_phoneContacts.size())) : 100;
    m_phoneContactsRefreshBuffer.clear();
    loadMorePhoneContacts();
}

void ServiceClient::loadMorePhoneContacts()
{
    if (!m_available || m_phoneContactsLoading) return;
    m_phoneContactsLoading = true;
    const bool replacing = m_phoneContactsReplacing;
    const int offset = replacing ? m_phoneContactsRefreshBuffer.size() : m_phoneContacts.size();
    const QString search = m_contactSearch;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(service.asyncCall(
        QStringLiteral("PhoneContactsPage"), offset, 100, search), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [this, watcher, offset, search, replacing]() {
            QDBusPendingReply<QVariantList> reply = *watcher;
            watcher->deleteLater();
            m_phoneContactsLoading = false;
            if (m_phoneContactsRefreshPending || search != m_contactSearch) {
                m_phoneContactsRefreshPending = false;
                refreshPhonePeople();
                return;
            }
            if (!m_available || reply.isError() || (!replacing && offset != m_phoneContacts.size()))
                return;
            const auto items = decodedMaps(reply.value());
            const bool more = items.size() == 100;
            bool changed = false;
            if (replacing) {
                m_phoneContactsRefreshBuffer.append(items);
                if (more && m_phoneContactsRefreshBuffer.size() < m_phoneContactsRefreshTarget) {
                    loadMorePhoneContacts(); return;
                }
                changed = m_phoneContacts != m_phoneContactsRefreshBuffer || m_phoneContactsHasMore != more;
                m_phoneContacts = m_phoneContactsRefreshBuffer;
                m_phoneContactsRefreshBuffer.clear();
                m_loadedContactSearch = search;
                m_phoneContactsReplacing = false;
            } else {
                changed = !items.isEmpty() || m_phoneContactsHasMore != more;
                m_phoneContacts.append(items);
            }
            if (search.isEmpty()) m_cachedPhoneContacts = m_phoneContacts;
            m_phoneContactsHasMore = more;
            if (changed) emit phonePeopleChanged();
        });
}

void ServiceClient::fetchRecentPhoneCalls()
{
    if (!m_available) return;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("RecentPhoneCalls")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [this, watcher]() {
            QDBusPendingReply<QVariantList> reply = *watcher;
            watcher->deleteLater();
            const QVariantList items = decodedMaps(reply.value());
            if (!reply.isError() && m_recentPhoneCalls != items) {
                m_recentPhoneCalls = items;
                emit phonePeopleChanged();
            }
        });
}

void ServiceClient::clearSelectedMedia()
{
    if (!m_available)
        return;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("ClearSelectedMedia")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [this, watcher]() {
            QDBusPendingReply<bool> reply = *watcher;
            watcher->deleteLater();
            if (!reply.isError() && reply.value())
                refreshSelectedMedia();
        });
}

void ServiceClient::syncPhone(const QString &deviceId)
{
    refresh();
    if (!m_available || deviceId.isEmpty()) {
        m_syncStatus = QStringLiteral("Open LinkDeck on your phone to reconnect."); emit stateChanged(); return;
    }
    m_syncDevice = deviceId;
    m_syncDeadline = QDateTime::currentMSecsSinceEpoch() + 120000;
    for (const auto &item : m_deviceInfo) {
        const auto device = item.toMap();
        if (device.value(QStringLiteral("id")).toString() == deviceId) m_syncVersion = device.value(QStringLiteral("phoneState")).toMap().value(QStringLiteral("syncVersion")).toString();
    }
    m_syncStatus = QStringLiteral("Requesting a fresh sync…"); emit stateChanged();
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath), QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(service.asyncCall(QStringLiteral("RequestPhoneSync"), deviceId), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        QDBusPendingReply<QString> reply = *watcher; watcher->deleteLater();
        if (reply.isError() || !reply.value().isEmpty()) m_syncDevice.clear();
        m_syncStatus = reply.isError() ? QStringLiteral("Could not reach your phone. Open LinkDeck there and try again.")
            : reply.value().isEmpty() ? QStringLiteral("Sync requested. Your phone will update shortly.") : reply.value();
        emit stateChanged();
    });
}

void ServiceClient::invokeNotificationAction(const QString &deviceId, const QString &sourceKey,
    const QString &actionId, const QString &text)
{
    if (!m_available || text.size() > 2000) return;
    m_notificationActionKey = deviceId + QLatin1Char('/') + sourceKey;
    m_notificationActionStatus = QStringLiteral("Sending to phone…"); emit notificationsChanged();
    const auto key = m_notificationActionKey;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath), QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(service.asyncCall(QStringLiteral("InvokeNotificationAction"), deviceId, sourceKey, actionId, text), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, key]() {
        QDBusPendingReply<QString> reply = *watcher; watcher->deleteLater();
        if (m_notificationActionKey != key) return;
        m_notificationActionStatus = reply.isError() ? QStringLiteral("Could not reach your phone. Check the notification before trying again.")
            : reply.value().isEmpty() ? QStringLiteral("Sent to phone") : reply.value();
        emit notificationsChanged();
    });
}

void ServiceClient::openPhonePhoto(const QString &deviceId, const QString &assetId)
{
    if (deviceId.isEmpty() || assetId.isEmpty()) return;
    ++m_openPhotoRequest;
    m_openPhotoDevice = deviceId; m_openPhotoAsset = assetId;
    m_photoRequested = false; m_photoFileLoading = false;
    m_openPhotoDeadline = QDateTime::currentMSecsSinceEpoch() + 300000;
    m_photoImportStatus = QStringLiteral("Opening original in your image viewer…");
    emit selectedMediaChanged(); m_photoOpenTimer.start(); checkPhotoFile();
}

void ServiceClient::finishPhotoOpen(const QString &status)
{
    ++m_openPhotoRequest;
    m_openPhotoAsset.clear(); m_openPhotoDevice.clear(); m_photoFileLoading = false;
    m_photoOpenTimer.stop(); m_photoImportStatus = status; emit selectedMediaChanged();
}

void ServiceClient::cancelPhotoOpen() { finishPhotoOpen({}); }

void ServiceClient::checkPhotoFile()
{
    if (m_openPhotoAsset.isEmpty() || m_photoFileLoading) return;
    if (!m_available) { finishPhotoOpen(QStringLiteral("The desktop connection is unavailable. Try again when connected.")); return; }
    if (QDateTime::currentMSecsSinceEpoch() > m_openPhotoDeadline) { finishPhotoOpen(QStringLiteral("The photo is taking longer than expected. Try opening it again.")); return; }
    m_photoFileLoading = true;
    const auto generation = m_openPhotoRequest;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath), QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(service.asyncCall(QStringLiteral("PhotoFile"), m_openPhotoDevice, m_openPhotoAsset), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, generation]() {
        QDBusPendingReply<QVariantMap> reply = *watcher; watcher->deleteLater();
        if (generation != m_openPhotoRequest) return;
        m_photoFileLoading = false;
        if (reply.isError()) { finishPhotoOpen(QStringLiteral("Could not open this photo. Try again when connected.")); return; }
        const auto result = decodedMap(reply.value());
        const QString path = result.value(QStringLiteral("path")).toString();
        if (!path.isEmpty()) {
            const bool opened = QDesktopServices::openUrl(QUrl::fromLocalFile(path));
            finishPhotoOpen(opened ? QString() : QStringLiteral("No image viewer could open this file.")); return;
        }
        if (!m_photoRequested) {
            bool online = false;
            for (const auto &value : m_deviceInfo) {
                const auto device = value.toMap();
                if (device.value(QStringLiteral("id")).toString() == m_openPhotoDevice) online = device.value(QStringLiteral("online")).toBool();
            }
            if (!online) { finishPhotoOpen(QStringLiteral("Connect your phone to open the original photo.")); return; }
            m_photoRequested = true;
            m_photoImportStatus = QStringLiteral("Getting the original from your phone…"); emit selectedMediaChanged();
            QDBusInterface importService(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath), QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
            auto *request = new QDBusPendingCallWatcher(importService.asyncCall(QStringLiteral("QueueSelectedMediaImport"), m_openPhotoDevice, m_openPhotoAsset), this);
            connect(request, &QDBusPendingCallWatcher::finished, this, [this, request, generation]() {
                QDBusPendingReply<QString> queued = *request; request->deleteLater();
                if (generation == m_openPhotoRequest && (queued.isError() || queued.value().isEmpty())) finishPhotoOpen(QStringLiteral("Could not request this photo. Check photo access on your phone."));
            });
        } else if (result.value(QStringLiteral("state")) == QLatin1String("failed")) {
            finishPhotoOpen(QStringLiteral("This photo could not be read. Check photo access on your phone."));
        }
    });
}

void ServiceClient::queueSelectedMediaImport(const QString &deviceId,
    const QString &assetId)
{
    if (!m_available || deviceId.isEmpty() || assetId.isEmpty()) {
        emit photoImportRequested(deviceId, assetId, false);
        return;
    }
    auto bus = QDBusConnection::sessionBus();
    auto message = QDBusMessage::createMethodCall(QString::fromLatin1(ServiceName),
        QString::fromLatin1(ObjectPath), QString::fromLatin1(ServiceName),
        QStringLiteral("QueueSelectedMediaImport"));
    message << deviceId << assetId;
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(message), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, deviceId, assetId]() {
        QDBusPendingReply<QString> reply = *watcher;
        watcher->deleteLater();
        emit photoImportRequested(deviceId, assetId, !reply.isError() && !reply.value().isEmpty());
        onSelectedMediaChanged();
    });
}

void ServiceClient::queueSelectedMediaPreview(const QString &deviceId,
    const QString &assetId)
{
    if (!m_available || deviceId.isEmpty() || assetId.isEmpty())
        return;
    m_photoPreviewStatus.clear();
    emit selectedMediaChanged();
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(service.asyncCall(
        QStringLiteral("QueueSelectedMediaPreview"), deviceId, assetId), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [this, watcher]() {
            QDBusPendingReply<QString> reply = *watcher;
            watcher->deleteLater();
            m_photoPreviewStatus = reply.isError() || reply.value().isEmpty()
                ? QStringLiteral("Could not request preview (only images up to 64 MiB are supported)")
                : QString();
            emit selectedMediaChanged();
            refreshSelectedMedia();
        });
}

void ServiceClient::loadMoreSelectedMedia()
{
    if (!m_available || m_selectedMediaLoading)
        return;
    m_selectedMediaLoading = true;
    const bool replacing = m_selectedMediaReplacing;
    const int offset = replacing ? m_selectedMediaRefreshBuffer.size() : m_selectedMedia.size();
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(service.asyncCall(
        QStringLiteral("SelectedMediaPage"), offset, 50), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [this, watcher, offset, replacing]() {
            QDBusPendingReply<QVariantList> reply = *watcher;
            watcher->deleteLater();
            m_selectedMediaLoading = false;
            if (m_selectedMediaRefreshPending) {
                m_selectedMediaRefreshPending = false;
                refreshSelectedMedia();
                return;
            }
            if (!m_available)
                return;
            if (reply.isError() || (!replacing && offset != m_selectedMedia.size()))
                return;
            const auto items = decodedMaps(reply.value());
            const bool more = items.size() == 50;
            if (replacing) {
                m_selectedMediaRefreshBuffer.append(items);
                if (more && m_selectedMediaRefreshBuffer.size() < m_selectedMediaRefreshTarget) {
                    loadMoreSelectedMedia(); return;
                }
                const bool changed = m_selectedMedia != m_selectedMediaRefreshBuffer || m_selectedMediaHasMore != more;
                m_selectedMedia = m_selectedMediaRefreshBuffer;
                m_selectedMediaRefreshBuffer.clear();
                m_selectedMediaReplacing = false;
                m_selectedMediaHasMore = more;
                if (changed) emit selectedMediaChanged();
            } else {
                m_selectedMedia.append(items);
                m_selectedMediaHasMore = more;
                emit selectedMediaChanged();
            }
        });
}

void ServiceClient::fetchOutgoingShares()
{
    if (!m_available)
        return;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("OutgoingShares")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        QDBusPendingReply<QVariantList> reply = *watcher;
        watcher->deleteLater();
        const QVariantList items = decodedMaps(reply.value());
        if (!reply.isError() && m_outgoingShares != items) {
            m_outgoingShares = items;
            emit outgoingSharesChanged();
        }
    });
}

void ServiceClient::queueShare(const QString &deviceId, const QString &text)
{
    const QString value = text.trimmed();
    if (!m_available || deviceId.isEmpty() || value.isEmpty() || value.toUtf8().size() > 16384) {
        m_shareStatus = !m_available ? tr("Desktop service unavailable")
                                    : tr("Choose a phone and enter up to 16 KiB of text.");
        emit outgoingSharesChanged();
        emit shareQueued(false);
        return;
    }
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("QueueShare"), deviceId, text), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        QDBusPendingReply<QString> reply = *watcher;
        watcher->deleteLater();
        const bool success = !reply.isError() && !reply.value().isEmpty();
        m_shareStatus = success ? tr("Queued. On Android, open Transfers → Receive to copy it.")
                                : tr("Could not queue the share. Try again.");
        emit outgoingSharesChanged();
        emit shareQueued(success);
        fetchOutgoingShares();
    });
}

void ServiceClient::clearOutgoingShares()
{
    if (!m_available)
        return;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("ClearOutgoingShares")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        watcher->deleteLater();
        fetchOutgoingShares();
    });
}

void ServiceClient::fetchTransfers()
{
    if (!m_available)
        return;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    const quint64 epoch = m_serviceEpoch;
    auto *transfersWatcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("Transfers")), this);
    connect(transfersWatcher, &QDBusPendingCallWatcher::finished, this,
        [this, transfersWatcher, epoch]() {
            QDBusPendingReply<QVariantList> reply = *transfersWatcher;
            transfersWatcher->deleteLater();
            if (reply.isError() || !m_available || epoch != m_serviceEpoch) return;
            QVariantList items = decodedMaps(reply.value());
            measureTransfers(items, false);
            if (m_transfers != items) {
                m_transfers = items;
                emit transfersChanged();
            }
        });
    auto *inboxWatcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("TransferInbox")), this);
    connect(inboxWatcher, &QDBusPendingCallWatcher::finished, this,
        [this, inboxWatcher]() {
            QDBusPendingReply<QString> reply = *inboxWatcher;
            inboxWatcher->deleteLater();
            if (!reply.isError() && m_transferInbox != reply.value()) {
                m_transferInbox = reply.value();
                emit transfersChanged();
            }
        });
}

void ServiceClient::chooseTransferInbox()
{
    if (!m_available)
        return;
    const QString selected = QFileDialog::getExistingDirectory(nullptr,
        QStringLiteral("Choose incoming file folder"), m_transferInbox);
    if (!selected.isEmpty())
        updateTransferInbox(selected);
}

void ServiceClient::resetTransferInbox()
{
    if (m_available)
        updateTransferInbox({});
}

void ServiceClient::updateTransferInbox(const QString &path)
{
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("SetTransferInbox"), path), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        QDBusPendingReply<bool> reply = *watcher;
        watcher->deleteLater();
        m_inboxStatus = reply.isError() || !reply.value()
            ? QStringLiteral("Could not use that incoming file folder")
            : QStringLiteral("Incoming file folder updated");
        emit transfersChanged();
        if (!reply.isError() && reply.value())
            fetchTransfers();
    });
}

void ServiceClient::approveTransfer(const QString &id)
{
    if (!m_available || id.isEmpty())
        return;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("ApproveTransfer"), id), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        watcher->deleteLater();
        fetchTransfers();
    });
}

void ServiceClient::stopIncomingFile(const QString &id)
{
    if (!m_available || id.isEmpty()) return;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    service.asyncCall(QStringLiteral("StopIncomingFile"), id);
    fetchTransfers();
}

void ServiceClient::rejectTransfer(const QString &id)
{
    if (!m_available || id.isEmpty())
        return;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    service.asyncCall(QStringLiteral("RejectTransfer"), id);
    fetchTransfers();
}

void ServiceClient::clearTransferHistory()
{
    if (!m_available)
        return;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("ClearTransferHistory")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        QDBusPendingReply<bool> reply = *watcher;
        if (reply.value()) {
            for (const auto &value : m_transfers) {
                const auto item = value.toMap();
                if (item.value("state") != "queued") m_retrySources.remove(item.value("id").toString());
            }
        }
        watcher->deleteLater();
        fetchTransfers();
    });
}

void ServiceClient::fetchNotificationRetention()
{
    if (!m_available)
        return;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("NotificationRetentionDays")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        QDBusPendingReply<int> reply = *watcher;
        watcher->deleteLater();
        if (!reply.isError() && m_notificationRetentionDays != reply.value()) {
            m_notificationRetentionDays = reply.value();
            emit notificationRetentionChanged();
        }
    });
}

void ServiceClient::setNotificationRetentionDays(int days)
{
    if (!m_available || (days != 0 && days != 7 && days != 30))
        return;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("SetNotificationRetentionDays"), days), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        watcher->deleteLater();
        fetchNotificationRetention();
        fetchNotifications();
    });
}

void ServiceClient::fetchNotifications()
{
    if (!m_available)
        return;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("Notifications")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        QDBusPendingReply<QVariantList> reply = *watcher;
        watcher->deleteLater();
        const QVariantList items = decodedMaps(reply.value());
        if (!reply.isError() && m_notifications != items) {
            m_notifications = items;
            emit notificationsChanged();
        }
    });
}

void ServiceClient::setNotificationMuted(const QString &packageName, const QString &app, bool muted)
{
    updateNotifications(QStringLiteral("SetNotificationMuted"), {packageName, app, muted});
}

void ServiceClient::dismissNotifications(const QStringList &tokens)
{
    updateNotifications(QStringLiteral("DismissNotifications"), {QVariant(tokens)});
}

void ServiceClient::updateNotifications(const QString &method, const QVariantList &arguments)
{
    if (!m_available) {
        emit notificationUpdateFinished(false);
        return;
    }
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(service.asyncCallWithArgumentList(method, arguments), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        QDBusPendingReply<bool> reply = *watcher;
        watcher->deleteLater();
        fetchStatus();
        fetchNotifications();
        emit notificationUpdateFinished(!reply.isError() && reply.value());
    });
}

void ServiceClient::clearNotifications()
{
    if (!m_available)
        return;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("ClearNotifications")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        watcher->deleteLater();
        fetchNotifications();
    });
}

void ServiceClient::dismissNotification(const QString &deviceId, const QString &sourceKey)
{
    if (!m_available) return;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(service.asyncCall(
        QStringLiteral("DismissNotification"), deviceId, sourceKey), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        watcher->deleteLater();
        fetchNotifications();
    });
}

void ServiceClient::fetchSharedItems()
{
    if (!m_available)
        return;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("SharedItems")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        QDBusPendingReply<QVariantList> reply = *watcher;
        watcher->deleteLater();
        const QVariantList items = decodedMaps(reply.value());
        if (!reply.isError() && m_sharedItems != items) {
            m_sharedItems = items;
            emit sharedItemsChanged();
        }
    });
}

void ServiceClient::clearSharedItems()
{
    if (!m_available)
        return;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("ClearSharedItems")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        watcher->deleteLater();
        fetchSharedItems();
    });
}

void ServiceClient::copyText(const QString &text)
{
    if (text.size() <= 16384)
        QGuiApplication::clipboard()->setText(text);
}

void ServiceClient::fetchPendingPairing()
{
    if (!m_available)
        return;
    const quint64 epoch = m_serviceEpoch;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("PendingPairing")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, epoch]() {
        QDBusPendingReply<QVariantMap> reply = *watcher;
        watcher->deleteLater();
        if (epoch == m_serviceEpoch && !reply.isError() && m_pendingPairing != reply.value()) {
            m_pendingPairing = reply.value();
            if (m_pendingPairing.isEmpty()) {
                m_invitation.clear();
                m_invitationTimer.stop();
            }
            emit pairingChanged();
        }
    });
}

void ServiceClient::beginPairing(const QString &endpointHost)
{
    if (!m_available)
        return;
    if (!m_pendingPairing.isEmpty()) {
        m_pairingError = QStringLiteral("Approve or reject the waiting phone first.");
        emit pairingChanged();
        return;
    }
    const quint64 epoch = m_serviceEpoch;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("BeginPairing"), endpointHost), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, epoch]() {
        QDBusPendingReply<QString> reply = *watcher;
        watcher->deleteLater();
        if (epoch != m_serviceEpoch) return;
        if (reply.isError() || reply.value().isEmpty()) {
            m_pairingError = QStringLiteral("Could not create an invitation. Check the service and address.");
        } else {
            m_invitation = reply.value();
            m_pairingError.clear();
            m_invitationTimer.start(120000);
        }
        emit pairingChanged();
    });
}

void ServiceClient::approvePairing()
{
    const QString id = m_pendingPairing.value(QStringLiteral("requestId")).toString();
    if (!m_available || id.isEmpty())
        return;
    const quint64 epoch = m_serviceEpoch;
    const QString invitation = m_invitation;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("ApprovePairing"), id), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, epoch, invitation]() {
        QDBusPendingReply<bool> reply = *watcher;
        watcher->deleteLater();
        if (epoch != m_serviceEpoch) return;
        if (reply.isError() || !reply.value()) {
            m_pairingError = QStringLiteral("Pairing approval failed or expired.");
            emit pairingChanged();
        } else if (m_invitation == invitation) {
            clearInvitation();
        }
        refresh();
    });
}

void ServiceClient::rejectPairing()
{
    const QString id = m_pendingPairing.value(QStringLiteral("requestId")).toString();
    if (!m_available || id.isEmpty())
        return;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    service.asyncCall(QStringLiteral("RejectPairing"), id);
    m_pendingPairing.clear();
    clearInvitation();
}

void ServiceClient::clearInvitation()
{
    if (m_available && !m_invitation.isEmpty() && m_pendingPairing.isEmpty()) {
        auto cancel = QDBusMessage::createMethodCall(QString::fromLatin1(ServiceName),
            QString::fromLatin1(ObjectPath), QString::fromLatin1(ServiceName), QStringLiteral("CancelInvitation"));
        cancel << QJsonDocument::fromJson(m_invitation.toUtf8()).object().value("token").toString();
        QDBusConnection::sessionBus().call(cancel, QDBus::NoBlock);
    }
    m_invitation.clear();
    m_invitationTimer.stop();
    m_pairingError.clear();
    emit pairingChanged();
}

void ServiceClient::fetchStatus()
{
    // A network retry can finish while the previous status is still in flight.
    if (m_statusLoading) {
        m_statusQueued = true;
        return;
    }
    m_statusQueued = false;
    m_statusLoading = true;
    const quint64 epoch = m_serviceEpoch;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    service.setTimeout(3000);
    auto *watcher = new QDBusPendingCallWatcher(service.asyncCall(QStringLiteral("Status")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, epoch]() {
        QDBusPendingReply<QVariantMap> reply = *watcher;
        watcher->deleteLater();
        if (epoch != m_serviceEpoch) return;
        m_statusLoading = false;
        if (m_statusQueued) {
            fetchStatus();
            return;
        }
        if (reply.isError()) {
            setOffline();
            finishConnectionCheck();
            return;
        }
        const QVariantMap status = reply.value();
        const bool recovered = !m_available;
        m_available = true;
        m_listeningPort = status.value(QStringLiteral("port"), -1).toInt();
        m_mutedNotificationApps = decodedMap(status.value(QStringLiteral("mutedNotificationApps")));
        m_networkIssue = status.value(QStringLiteral("networkIssue")).toString();
        m_canRetryNetwork = status.value(QStringLiteral("canRetryNetwork")).toBool();
        m_state = status.value(QStringLiteral("state")).toString();
        m_detail = status.value(QStringLiteral("detail")).toString();
        if (recovered) {
            refreshSelectedMedia();
            refreshPhonePeople();
            QTimer::singleShot(0, this, &ServiceClient::refresh);
        }
        emit stateChanged();
        finishConnectionCheck();
    });
}

void ServiceClient::fetchDevices()
{
    if (m_devicesLoading) return;
    m_devicesLoading = true;
    const quint64 epoch = m_serviceEpoch;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    service.setTimeout(3000);
    auto *watcher = new QDBusPendingCallWatcher(service.asyncCall(QStringLiteral("Devices")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, epoch]() {
        QDBusPendingReply<QVariantList> reply = *watcher;
        watcher->deleteLater();
        if (epoch != m_serviceEpoch) return;
        m_devicesLoading = false;
        m_devicesCurrent = !reply.isError();
        if (m_devicesCurrent) {
            const QVariantList devices = decodedMaps(reply.value());
            QSet<QString> retained;
            for (const QVariant &value : devices) retained.insert(value.toMap().value(QStringLiteral("id")).toString());
            QSet<QString> removed;
            for (const QVariant &value : m_deviceInfo) {
                const auto id = value.toMap().value(QStringLiteral("id")).toString();
                if (!retained.contains(id)) removed.insert(id);
            }
            m_deviceInfo = devices;
            for (const auto &value : devices) {
                const auto device = value.toMap();
                const auto id = device.value(QStringLiteral("id")).toString();
                const auto state = device.value(QStringLiteral("phoneState")).toMap();
                if (id == m_syncDevice) {
                    const auto version = state.value(QStringLiteral("syncVersion")).toString();
                    if (device.value(QStringLiteral("online")).toBool() && state.value(QStringLiteral("syncing")).toBool()) {
                        m_syncDeadline = QDateTime::currentMSecsSinceEpoch() + 120000;
                        m_syncStatus = QStringLiteral("Syncing your phone…");
                    }
                    if (!version.isEmpty() && version != m_syncVersion && !state.value(QStringLiteral("syncing")).toBool()) {
                        m_syncStatus = state.value(QStringLiteral("syncError")).toString();
                        if (m_syncStatus.isEmpty()) m_syncStatus = QStringLiteral("Up to date");
                        m_syncDevice.clear();
                    } else if (QDateTime::currentMSecsSinceEpoch() > m_syncDeadline) {
                        m_syncStatus = QStringLiteral("Your phone hasn't finished syncing. Check LinkDeck on your phone.");
                        m_syncDevice.clear();
                    }
                }
                if (m_notificationActionKey.startsWith(id + QLatin1Char('/')) && m_notificationActionStatus == QLatin1String("Sent to phone") && !state.value(QStringLiteral("pending")).toBool()) {
                    m_notificationActionStatus = state.value(QStringLiteral("controlError")).toString();
                    if (m_notificationActionStatus.isEmpty()) m_notificationActionStatus = QStringLiteral("Action completed");
                    emit notificationsChanged();
                }
            }
            if (!removed.isEmpty()) {
                const auto prune = [&removed](QVariantList &items) {
                    items.erase(std::remove_if(items.begin(), items.end(), [&removed](const QVariant &item) {
                        return removed.contains(item.toMap().value(QStringLiteral("deviceId")).toString());
                    }), items.end());
                };
                prune(m_selectedMedia); prune(m_phoneContacts); prune(m_cachedPhoneContacts);
                prune(m_recentPhoneCalls); prune(m_notifications); prune(m_photos); prune(m_sharedItems);
                emit selectedMediaChanged(); emit phonePeopleChanged(); emit notificationsChanged();
                emit photosChanged(); emit sharedItemsChanged();
                saveCache();
            }
            m_deviceCount = m_deviceInfo.size();
            m_devices.replace(m_deviceInfo);
        }
        emit stateChanged();
        finishConnectionCheck();
    });
}

void ServiceClient::revokeDevice(const QString &id)
{
    if (!m_available || id.isEmpty())
        return;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("RevokeDevice"), id), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        watcher->deleteLater();
        refresh();
        refreshPhonePeople();
        refreshSelectedMedia();
    });
}

void ServiceClient::quitAll()
{
    if (m_available) {
        QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
            QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
        service.asyncCall(QStringLiteral("Quit"));
    }
    QCoreApplication::quit();
}

} // namespace linkdeck
