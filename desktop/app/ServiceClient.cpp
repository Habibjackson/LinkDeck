#include "ServiceClient.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QClipboard>
#include <QGuiApplication>
#include <QCryptographicHash>
#include <QFile>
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
}

ServiceClient::ServiceClient(QObject *parent)
    : QObject(parent)
    , m_devices(this)
    , m_watcher(QString::fromLatin1(ServiceName), QDBusConnection::sessionBus(),
          QDBusServiceWatcher::WatchForOwnerChange, this)
{
    connect(&m_watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
        [this](const QString &, const QString &, const QString &newOwner) {
            if (newOwner.isEmpty())
                setOffline();
            else
                refresh();
        });
    connect(&m_timer, &QTimer::timeout, this, &ServiceClient::refresh);
    QDBusConnection::sessionBus().connect(QString::fromLatin1(ServiceName),
        QString::fromLatin1(ObjectPath), QString::fromLatin1(ServiceName),
        QStringLiteral("SelectedMediaChanged"), this,
        SLOT(onSelectedMediaChanged()));
    m_invitationTimer.setSingleShot(true);
    connect(&m_invitationTimer, &QTimer::timeout, this, [this]() {
        m_invitation.clear();
        m_pairingError = QStringLiteral("Invitation expired. Create a new one.");
        emit pairingChanged();
    });
    m_timer.start(5000);
    refresh();
    refreshStartup();
}

bool ServiceClient::available() const { return m_available; }
QString ServiceClient::state() const { return m_state; }
QString ServiceClient::detail() const { return m_detail; }
int ServiceClient::deviceCount() const { return m_deviceCount; }
QAbstractItemModel *ServiceClient::devices() { return &m_devices; }
QString ServiceClient::invitation() const { return m_invitation; }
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
            QDBusInterface manager(QString::fromLatin1(SystemdName),
                QString::fromLatin1(SystemdPath),
                QString::fromLatin1(SystemdName) + QStringLiteral(".Manager"),
                QDBusConnection::sessionBus());
            auto *reload = new QDBusPendingCallWatcher(
                manager.asyncCall(QStringLiteral("Reload")), this);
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
    m_state = QStringLiteral("offline");
    m_detail = QStringLiteral("Background service is not running");
    m_deviceCount = 0;
    m_devices.replace({});
    m_invitation.clear();
    m_invitationTimer.stop();
    m_pendingPairing.clear();
    m_sharedItems.clear();
    m_outgoingShares.clear();
    m_shareStatus.clear();
    m_notifications.clear();
    m_transfers.clear();
    m_transferInbox.clear();
    m_inboxStatus.clear();
    m_photos.clear();
    m_selectedMedia.clear();
    m_selectedMediaHasMore = false;
    m_selectedMediaLoading = false;
    m_selectedMediaRefreshPending = false;
    m_photoImportStatus.clear();
    m_photoPreviewStatus.clear();
    m_outgoingFiles.clear();
    m_fileStatus.clear();
    emit stateChanged();
    emit pairingChanged();
    emit sharedItemsChanged();
    emit outgoingSharesChanged();
    emit notificationsChanged();
    emit transfersChanged();
    emit photosChanged();
    emit selectedMediaChanged();
    emit outgoingFilesChanged();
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
    fetchOutgoingFiles();
}

void ServiceClient::fetchOutgoingFiles()
{
    if (!m_available)
        return;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("OutgoingFiles")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        QDBusPendingReply<QVariantList> reply = *watcher;
        watcher->deleteLater();
        if (!reply.isError() && m_outgoingFiles != reply.value()) {
            m_outgoingFiles = reply.value();
            emit outgoingFilesChanged();
        }
    });
}

void ServiceClient::chooseFile(const QString &deviceId)
{
    if (!m_available || deviceId.isEmpty())
        return;
    const QString selected = QFileDialog::getOpenFileName(nullptr,
        QStringLiteral("Choose a file to send to your phone"));
    if (selected.isEmpty())
        return;
    m_fileStatus = QStringLiteral("Checking selected file…");
    emit outgoingFilesChanged();
    auto *watcher = new QFutureWatcher<QVariantMap>(this);
    connect(watcher, &QFutureWatcher<QVariantMap>::finished, this,
        [this, watcher, deviceId]() {
            const QVariantMap candidate = watcher->result();
            watcher->deleteLater();
            if (candidate.isEmpty()) {
                m_fileStatus = QStringLiteral("The selected file changed or cannot be read");
                emit outgoingFilesChanged();
                return;
            }
            QDBusInterface service(QString::fromLatin1(ServiceName),
                QString::fromLatin1(ObjectPath), QString::fromLatin1(ServiceName),
                QDBusConnection::sessionBus());
            auto *queued = new QDBusPendingCallWatcher(service.asyncCall(
                QStringLiteral("QueueFile"), deviceId,
                candidate.value(QStringLiteral("path")),
                candidate.value(QStringLiteral("size")),
                candidate.value(QStringLiteral("sha256")),
                candidate.value(QStringLiteral("modifiedMs"))), this);
            connect(queued, &QDBusPendingCallWatcher::finished, this,
                [this, queued]() {
                    QDBusPendingReply<QString> reply = *queued;
                    queued->deleteLater();
                    m_fileStatus = reply.isError() || reply.value().isEmpty()
                        ? QStringLiteral("Could not queue the selected file")
                        : QStringLiteral("File queued. Open LinkDeck on your phone to download it.");
                    emit outgoingFilesChanged();
                    fetchOutgoingFiles();
                });
        });
    watcher->setFuture(QtConcurrent::run([selected]() -> QVariantMap {
        const QFileInfo before(selected);
        if (!before.isFile() || !before.isReadable() || before.size() < 0
            || before.size() > 100000000000LL)
            return {};
        const QString path = before.canonicalFilePath();
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return {};
        QCryptographicHash hash(QCryptographicHash::Sha256);
        QByteArray buffer(1024 * 1024, Qt::Uninitialized);
        while (true) {
            const qint64 count = file.read(buffer.data(), buffer.size());
            if (count < 0)
                return {};
            if (count == 0)
                break;
            hash.addData(QByteArrayView(buffer.constData(), count));
        }
        file.close();
        const QFileInfo after(path);
        if (!after.isFile() || after.isSymLink()
            || after.size() != before.size()
            || after.lastModified() != before.lastModified())
            return {};
        return QVariantMap{
            {QStringLiteral("path"), path},
            {QStringLiteral("size"), before.size()},
            {QStringLiteral("sha256"), QString::fromLatin1(hash.result().toHex())},
            {QStringLiteral("modifiedMs"), before.lastModified().toMSecsSinceEpoch()},
        };
    }));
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
        watcher->deleteLater();
        fetchOutgoingFiles();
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
        if (!reply.isError() && m_photos != reply.value()) {
            m_photos = reply.value();
            emit photosChanged();
        }
    });
}

void ServiceClient::refreshSelectedMedia()
{
    if (m_selectedMediaLoading) {
        m_selectedMediaRefreshPending = true;
        return;
    }
    m_selectedMedia.clear();
    m_selectedMediaHasMore = false;
    emit selectedMediaChanged();
    loadMoreSelectedMedia();
}

void ServiceClient::onSelectedMediaChanged()
{
    refreshSelectedMedia();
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

void ServiceClient::queueSelectedMediaImport(const QString &deviceId,
    const QString &assetId)
{
    if (!m_available || deviceId.isEmpty() || assetId.isEmpty())
        return;
    m_photoImportStatus = QStringLiteral("Requesting original from phone…");
    emit selectedMediaChanged();
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(service.asyncCall(
        QStringLiteral("QueueSelectedMediaImport"), deviceId, assetId), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [this, watcher]() {
            QDBusPendingReply<QString> reply = *watcher;
            watcher->deleteLater();
            m_photoImportStatus = reply.isError() || reply.value().isEmpty()
                ? QStringLiteral("Could not request this original")
                : QStringLiteral("Waiting for the phone to send this original");
            emit selectedMediaChanged();
            refreshSelectedMedia();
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
    if (!m_available || m_selectedMediaLoading || m_selectedMedia.size() >= 500)
        return;
    m_selectedMediaLoading = true;
    const int offset = m_selectedMedia.size();
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(service.asyncCall(
        QStringLiteral("SelectedMediaPage"), offset, 50), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
        [this, watcher, offset]() {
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
            if (reply.isError() || offset != m_selectedMedia.size())
                return;
            m_selectedMedia.append(reply.value());
            m_selectedMediaHasMore = reply.value().size() == 50
                && m_selectedMedia.size() < 500;
            emit selectedMediaChanged();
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
        if (!reply.isError() && m_outgoingShares != reply.value()) {
            m_outgoingShares = reply.value();
            emit outgoingSharesChanged();
        }
    });
}

void ServiceClient::queueShare(const QString &deviceId, const QString &text)
{
    if (!m_available || deviceId.isEmpty() || text.trimmed().isEmpty())
        return;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("QueueShare"), deviceId, text), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        QDBusPendingReply<QString> reply = *watcher;
        watcher->deleteLater();
        m_shareStatus = reply.isError() || reply.value().isEmpty()
            ? QStringLiteral("Could not queue the share")
            : QStringLiteral("Queued for the phone. Open LinkDeck there to copy it.");
        emit outgoingSharesChanged();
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
    auto *transfersWatcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("Transfers")), this);
    connect(transfersWatcher, &QDBusPendingCallWatcher::finished, this,
        [this, transfersWatcher]() {
            QDBusPendingReply<QVariantList> reply = *transfersWatcher;
            transfersWatcher->deleteLater();
            if (!reply.isError() && m_transfers != reply.value()) {
                m_transfers = reply.value();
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
        if (!reply.isError() && m_notifications != reply.value()) {
            m_notifications = reply.value();
            emit notificationsChanged();
        }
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
        if (!reply.isError() && m_sharedItems != reply.value()) {
            m_sharedItems = reply.value();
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
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("PendingPairing")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        QDBusPendingReply<QVariantMap> reply = *watcher;
        watcher->deleteLater();
        if (!reply.isError() && m_pendingPairing != reply.value()) {
            m_pendingPairing = reply.value();
            emit pairingChanged();
        }
    });
}

void ServiceClient::beginPairing(const QString &endpointHost)
{
    if (!m_available)
        return;
    m_pairingError.clear();
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("BeginPairing"), endpointHost), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        QDBusPendingReply<QString> reply = *watcher;
        watcher->deleteLater();
        m_invitation = reply.isError() ? QString() : reply.value();
        if (m_invitation.isEmpty())
            m_pairingError = QStringLiteral("Could not create an invitation. Check the service and address.");
        else
            m_invitationTimer.start(120000);
        emit pairingChanged();
    });
}

void ServiceClient::approvePairing()
{
    const QString id = m_pendingPairing.value(QStringLiteral("requestId")).toString();
    if (!m_available || id.isEmpty())
        return;
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(
        service.asyncCall(QStringLiteral("ApprovePairing"), id), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        QDBusPendingReply<bool> reply = *watcher;
        watcher->deleteLater();
        if (reply.isError() || !reply.value())
            m_pairingError = QStringLiteral("Pairing approval failed or expired.");
        else
            m_invitation.clear();
        if (!reply.isError() && reply.value())
            m_invitationTimer.stop();
        m_pendingPairing.clear();
        emit pairingChanged();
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
    emit pairingChanged();
}

void ServiceClient::clearInvitation()
{
    m_invitation.clear();
    m_invitationTimer.stop();
    m_pairingError.clear();
    emit pairingChanged();
}

void ServiceClient::fetchStatus()
{
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(service.asyncCall(QStringLiteral("Status")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        QDBusPendingReply<QVariantMap> reply = *watcher;
        watcher->deleteLater();
        if (reply.isError()) {
            setOffline();
            return;
        }
        const QVariantMap status = reply.value();
        m_available = true;
        m_state = status.value(QStringLiteral("state")).toString();
        m_detail = status.value(QStringLiteral("detail")).toString();
        m_deviceCount = status.value(QStringLiteral("deviceCount")).toInt();
        emit stateChanged();
    });
}

void ServiceClient::fetchDevices()
{
    QDBusInterface service(QString::fromLatin1(ServiceName), QString::fromLatin1(ObjectPath),
        QString::fromLatin1(ServiceName), QDBusConnection::sessionBus());
    auto *watcher = new QDBusPendingCallWatcher(service.asyncCall(QStringLiteral("Devices")), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher]() {
        QDBusPendingReply<QVariantList> reply = *watcher;
        watcher->deleteLater();
        if (!reply.isError())
            m_devices.replace(reply.value());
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
