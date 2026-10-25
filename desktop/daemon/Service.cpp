#include "Service.h"

#include <QVariantMap>
#include <QHash>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QTimer>

namespace linkdeck {

Service::Service(DeviceRepository *repository, NetworkServer *network, QObject *parent)
    : QObject(parent), m_repository(repository), m_network(network)
{
    connect(m_network, &NetworkServer::devicesChanged, this, &Service::DevicesChanged);
    connect(m_network, &NetworkServer::pendingPairingChanged, this,
        &Service::PendingPairingChanged);
    connect(m_network, &NetworkServer::sharedItemsChanged, this,
        &Service::SharedItemsChanged);
    connect(m_network, &NetworkServer::notificationsChanged, this,
        &Service::NotificationsChanged);
    connect(m_network, &NetworkServer::notificationsChanged, this,
        [this]() { m_repository->pruneNotificationHistory(); });
    connect(&m_retentionTimer, &QTimer::timeout, this, [this]() {
        if (m_repository->pruneNotificationHistory())
            emit NotificationsChanged();
    });
    m_repository->pruneNotificationHistory();
    m_retentionTimer.start(3600000);
    connect(m_network, &NetworkServer::notificationArrived, this,
        [](const QString &) {
            QDBusInterface notifier(QStringLiteral("org.freedesktop.Notifications"),
                QStringLiteral("/org/freedesktop/Notifications"),
                QStringLiteral("org.freedesktop.Notifications"),
                QDBusConnection::sessionBus());
            // The lock-screen and desktop environment may show alerts publicly.
            // Keep message content in the LinkDeck window by default.
            notifier.asyncCallWithArgumentList(QStringLiteral("Notify"), {
                QStringLiteral("LinkDeck"), 0u, QString(),
                QStringLiteral("New phone notification"),
                QStringLiteral("Open LinkDeck to view it"), QStringList{},
                QVariantMap{}, 5000});
        });
}

void Service::setNetworkState(bool ready, const QString &detail)
{
    m_state = ready ? QStringLiteral("ready_to_pair") : QStringLiteral("keyring_blocked");
    m_detail = detail;
    emit StatusChanged();
}

QString Service::Version() const
{
    return QStringLiteral("0.1.0");
}

QVariantMap Service::Status() const
{
    return {
        {QStringLiteral("state"), m_state},
        {QStringLiteral("detail"), m_detail},
        {QStringLiteral("deviceCount"), m_repository->devices().size()},
        {QStringLiteral("port"), m_network->isListening() ? m_network->port() : 0},
    };
}

QString Service::BeginPairing(const QString &endpointHost)
{
    return m_network->beginPairing(endpointHost);
}

QVariantMap Service::PendingPairing() const
{
    return m_network->pendingPairing();
}

bool Service::ApprovePairing(const QString &requestId)
{
    return m_network->approvePairing(requestId);
}

void Service::RejectPairing(const QString &requestId)
{
    m_network->rejectPairing(requestId);
}

QVariantList Service::Devices() const
{
    QVariantList result;
    for (const Device &device : m_repository->devices()) {
        result.append(QVariantMap{
            {QStringLiteral("id"), device.id},
            {QStringLiteral("name"), device.name},
            {QStringLiteral("platform"), device.platform},
            {QStringLiteral("lastSeen"), device.lastSeen},
            {QStringLiteral("online"), m_network->isConnected(device.id)},
        });
    }
    return result;
}

QVariantList Service::SharedItems() const
{
    QVariantList result;
    QHash<QString, QString> names;
    for (const Device &device : m_repository->devices())
        names.insert(device.id, device.name);
    for (const SharedItem &item : m_repository->sharedItems()) {
        result.append(QVariantMap{
            {QStringLiteral("id"), item.id},
            {QStringLiteral("deviceId"), item.deviceId},
            {QStringLiteral("deviceName"), names.value(item.deviceId)},
            {QStringLiteral("kind"), item.kind},
            {QStringLiteral("text"), item.text},
            {QStringLiteral("receivedAt"), item.receivedAt},
        });
    }
    return result;
}

bool Service::ClearSharedItems()
{
    const bool cleared = m_repository->clearSharedItems();
    if (cleared)
        emit SharedItemsChanged();
    return cleared;
}

QVariantList Service::Notifications() const
{
    QVariantList result;
    QHash<QString, QString> names;
    for (const Device &device : m_repository->devices())
        names.insert(device.id, device.name);
    for (const PhoneNotification &item : m_repository->notifications()) {
        result.append(QVariantMap{
            {QStringLiteral("deviceId"), item.deviceId},
            {QStringLiteral("deviceName"), names.value(item.deviceId)},
            {QStringLiteral("sourceKey"), item.sourceKey},
            {QStringLiteral("packageName"), item.packageName},
            {QStringLiteral("app"), item.app},
            {QStringLiteral("title"), item.title},
            {QStringLiteral("body"), item.body},
            {QStringLiteral("postedAt"), item.postedAt},
            {QStringLiteral("removedAt"), item.removedAt},
        });
    }
    return result;
}

bool Service::ClearNotifications()
{
    const bool cleared = m_repository->clearNotifications();
    if (cleared)
        emit NotificationsChanged();
    return cleared;
}

int Service::NotificationRetentionDays() const
{
    return m_repository->notificationRetentionDays();
}

bool Service::SetNotificationRetentionDays(int days)
{
    if (!m_repository->setNotificationRetentionDays(days))
        return false;
    emit NotificationRetentionChanged();
    emit NotificationsChanged();
    return true;
}

bool Service::RevokeDevice(const QString &id)
{
    if (!m_repository->revokeDevice(id))
        return false;
    m_network->disconnectDevice(id);
    emit DevicesChanged();
    return true;
}

void Service::Quit()
{
    QTimer::singleShot(0, QCoreApplication::instance(), &QCoreApplication::quit);
}

} // namespace linkdeck
