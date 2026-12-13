#pragma once
#include "../adapters/audio/CallDucking.h"
#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QDBusPendingCall>
#include <QDBusMessage>
#include <QElapsedTimer>
#include <QMap>
#include <QObject>
#include <QProcess>
#include <QSet>
#include <QTemporaryDir>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include <functional>

namespace linkdeck {
using DBusInterfaces = QMap<QString, QVariantMap>;
using DBusObjects = QMap<QDBusObjectPath, DBusInterfaces>;

class CommunicationController final : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(Communication)
    QML_SINGLETON
    Q_PROPERTY(QVariantList phones READ phones NOTIFY changed)
    Q_PROPERTY(QString phoneAddress READ phoneAddress NOTIFY changed)
    Q_PROPERTY(QString phoneName READ phoneName NOTIFY changed)
    Q_PROPERTY(bool callReady READ callReady NOTIFY changed)
    Q_PROPERTY(bool callBusy READ callBusy NOTIFY changed)
    Q_PROPERTY(QString callStatus READ callStatus NOTIFY changed)
    Q_PROPERTY(QVariantList calls READ calls NOTIFY changed)
    Q_PROPERTY(bool messageReady READ messageReady NOTIFY changed)
    Q_PROPERTY(bool messageBusy READ messageBusy NOTIFY changed)
    Q_PROPERTY(QString messageStatus READ messageStatus NOTIFY changed)
    Q_PROPERTY(bool audioEnabled READ audioEnabled NOTIFY changed)
    Q_PROPERTY(QString audioStatus READ audioStatus NOTIFY changed)
    Q_PROPERTY(QString mediaAudioStatus READ mediaAudioStatus NOTIFY changed)
    Q_PROPERTY(bool reduceOtherSounds READ reduceOtherSounds WRITE setReduceOtherSounds NOTIFY changed)
    Q_PROPERTY(bool microphoneMuted READ microphoneMuted NOTIFY changed)
    Q_PROPERTY(bool audioSwitching READ audioSwitching NOTIFY changed)
    Q_PROPERTY(QVariantMap pendingCall READ pendingCall NOTIFY changed)
    Q_PROPERTY(bool callError READ callError NOTIFY changed)
public:
    explicit CommunicationController(QObject *parent = nullptr);
    CommunicationController(const QDBusConnection &session, const QDBusConnection &system,
        QObject *parent = nullptr);
    ~CommunicationController() override;
    QVariantList phones() const { return m_phones; }
    QString phoneAddress() const { return m_address; }
    QString phoneName() const;
    bool callReady() const { return !m_gateway.isEmpty(); }
    bool callBusy() const { return m_callBusy; }
    QString callStatus() const { return m_callStatus; }
    QVariantList calls() const { return m_calls; }
    bool messageReady() const { return !m_messageSession.isEmpty(); }
    bool messageBusy() const { return m_messageBusy; }
    QString messageStatus() const { return m_messageStatus; }
    bool audioEnabled() const { return m_audioRequested; }
    QString audioStatus() const { return m_audioStatus; }
    QString mediaAudioStatus() const { return m_mediaAudioStatus; }
    bool reduceOtherSounds() const { return m_reduceOtherSounds; }
    void setReduceOtherSounds(bool enabled);
    bool microphoneMuted() const { return m_microphoneMuted; }
    bool audioSwitching() const { return m_audioSwitching; }
    QVariantMap pendingCall() const;
    bool callError() const { return m_callError; }
    Q_INVOKABLE void selectPhone(const QString &address);
    Q_INVOKABLE void connectCalls();
    Q_INVOKABLE void dial(const QString &number, const QString &name = {}, const QString &photoUrl = {});
    Q_INVOKABLE void cancelPendingCall();
    Q_INVOKABLE void answer(const QString &path);
    Q_INVOKABLE void hangup(const QString &path);
    Q_INVOKABLE void setComputerAudio(bool enabled);
    Q_INVOKABLE void setMicrophoneMuted(bool muted);
    Q_INVOKABLE void connectMessages();
    Q_INVOKABLE void sendMessage(const QString &number, const QString &text);
public slots:
    void refresh();
signals:
    void changed();
    void messageSubmitted();
private slots:
    void messageInterfacesRemoved(const QDBusObjectPath &path, const QStringList &interfaces);
    void scheduleBluetoothRefresh();
private:
    using ReplyHandler = std::function<void(const QDBusMessage &)>;
    void request(const QDBusConnection &bus, const QString &service, const QString &path,
        const QString &interface, const QString &method, const QVariantList &args,
        ReplyHandler handler, int timeout = 10000);
    void refreshTelephony();
    void refreshBluetooth();
    void enforceCallsOnlyAudio(const DBusObjects &objects);
    void resetMediaAudioPolicy();
    void applyCallObjects(const QString &gateway, const DBusObjects &objects);
    void refreshTransfer();
    void callCommand(const QString &path, const QString &method);
    void closeMessageSession();
    void stopAudio();
    void updateAudio();
    void dialPending();
    void lookupCaller(const QString &number);
    void finishAudioSwitch(int attempt = 0);
    void releasePhoneAudio();
    void resetAudioPolicy();
    QVariantMap selectedPhone() const;
    QDBusConnection m_session;
    QDBusConnection m_system;
    QTimer m_refreshTimer;
    QTimer m_bluetoothRefreshTimer;
    QElapsedTimer m_mediaRetryTimer;
    QTimer m_transferDeadline;
    QTimer m_callDeadline;
    QVariantList m_phones;
    QVariantList m_calls;
    QString m_address;
    QString m_gateway;
    QString m_callStatus;
    QString m_messageStatus;
    QString m_audioStatus;
    QString m_mediaAudioStatus;
    QString m_messageSession;
    QString m_transferPath;
    QString m_outgoingPath;
    QTemporaryDir m_messagesDirectory;
    CallDucking m_ducking;
    bool m_reduceOtherSounds = true;
    QProcess m_audioDiscovery;
    QProcess m_speaker;
    QProcess m_microphone;
    QProcess m_audioRelease;
    QStringList m_phoneNodeIds;
    QStringList m_releaseNodes;
    QString m_pendingNumber;
    QHash<QString, QVariantMap> m_callerProfiles;
    QSet<QString> m_callerLookups;
    QHash<QString, qint64> m_callStarted;
    bool m_microphoneMuted = false;
    bool m_audioSwitching = false;
    bool m_rejectSco = false;
    bool m_dialSubmitted = false;
    bool m_callError = false;
    int m_audioGeneration = 0;
    bool m_refreshing = false;
    bool m_bluetoothRefreshPending = false;
    bool m_mediaAudioConnected = false;
    bool m_mediaDisconnecting = false;
    int m_mediaPolicyGeneration = 0;
    bool m_telephonyRefreshing = false;
    bool m_transferRefreshing = false;
    bool m_callBusy = false;
    bool m_messageBusy = false;
    bool m_audioRequested = false;
    bool m_stoppingAudio = false;
    bool m_audioActivating = false;
    bool m_audioActivated = false;
    int m_generation = 0;
    int m_messageGeneration = 0;
};
}
Q_DECLARE_METATYPE(linkdeck::DBusInterfaces)
Q_DECLARE_METATYPE(linkdeck::DBusObjects)
