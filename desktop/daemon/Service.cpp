#include "Service.h"

#include <QVariantMap>
#include <QHash>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QSaveFile>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QTimer>
#include <QStandardPaths>
#include <QDir>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QUrl>
#include <QUuid>
#include <algorithm>

namespace linkdeck {

Service::Service(DeviceRepository *repository, NetworkServer *network, QObject *parent)
    : QObject(parent), m_repository(repository), m_network(network)
{
    connect(m_network, &NetworkServer::devicesChanged, this, &Service::DevicesChanged);
    connect(m_network, &NetworkServer::pendingPairingChanged, this,
        &Service::PendingPairingChanged);
    connect(m_network, &NetworkServer::sharedItemsChanged, this,
        &Service::SharedItemsChanged);
    connect(m_network, &NetworkServer::outgoingSharesChanged, this,
        &Service::OutgoingSharesChanged);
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
        [this](const QString &app, const QString &title, const QString &body,
            const QByteArray &iconPng) {
            QString icon = QStringLiteral("phone");
            if (!iconPng.isEmpty() && m_notificationIcons.isValid()) {
                const QString path = m_notificationIcons.filePath(
                    QString::fromLatin1(QCryptographicHash::hash(iconPng,
                        QCryptographicHash::Sha256).toHex()) + QStringLiteral(".png"));
                if (!QFileInfo::exists(path)) {
                    QSaveFile file(path);
                    if (file.open(QIODevice::WriteOnly)) {
                        file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
                        if (file.write(iconPng) != iconPng.size() || !file.commit())
                            file.cancelWriting();
                    }
                }
                if (QFileInfo::exists(path))
                    icon = QUrl::fromLocalFile(path).toString();
                const auto files = QDir(m_notificationIcons.path()).entryInfoList(
                    QDir::Files, QDir::Time);
                for (int i = 128; i < files.size(); ++i)
                    QFile::remove(files[i].absoluteFilePath());
            }
            QDBusInterface notifier(QStringLiteral("org.freedesktop.Notifications"),
                QStringLiteral("/org/freedesktop/Notifications"),
                QStringLiteral("org.freedesktop.Notifications"),
                QDBusConnection::sessionBus());
            notifier.asyncCallWithArgumentList(QStringLiteral("Notify"), {
                app, 0u, icon, title.isEmpty() ? app : title,
                body.toHtmlEscaped(), QStringList{},
                QVariantMap{}, 5000});
        });
    connect(m_network, &NetworkServer::transfersChanged, this,
        &Service::TransfersChanged);
    connect(m_network, &NetworkServer::importsChanged, this,
        &Service::PhotosChanged);
    connect(m_network, &NetworkServer::selectedMediaChanged, this,
        &Service::SelectedMediaChanged);
    connect(m_network, &NetworkServer::phonePeopleChanged, this,
        &Service::PhonePeopleChanged);
    connect(m_network, &NetworkServer::outgoingFilesChanged, this,
        &Service::OutgoingFilesChanged);
    connect(m_network, &NetworkServer::outgoingFilesChanged, this,
        &Service::TransfersChanged);
}

void Service::setNetworkState(const QString &issue, const QString &detail)
{
    m_networkIssue = issue;
    // Keep the original D-Bus state values for older clients.
    m_state = issue.isEmpty() ? QStringLiteral("ready_to_pair") : QStringLiteral("keyring_blocked");
    m_detail = detail;
    emit StatusChanged();
}

bool Service::canRetryNetwork() const
{
    return !m_networkIssue.isEmpty() && !m_network->isListening();
}

void Service::RetryNetwork()
{
    if (!canRetryNetwork()) return;
    // Keyring lookups run a nested event loop. Mark this attempt before starting
    // it so a second request cannot start another lookup at the same time.
    m_networkIssue.clear();
    m_state = QStringLiteral("initializing");
    m_detail = QStringLiteral("Checking secure credential storage");
    emit StatusChanged();
    emit networkRetryRequested();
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
        {QStringLiteral("mutedNotificationApps"), m_repository->mutedNotificationApps()},
        {QStringLiteral("networkIssue"), m_networkIssue},
        {QStringLiteral("canRetryNetwork"), canRetryNetwork()},
        {QStringLiteral("port"), m_network->isListening() ? m_network->port() : 0},
    };
}

bool Service::CancelInvitation(const QString &token)
{
    return m_network->cancelInvitation(token);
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
            {QStringLiteral("phoneState"), m_network->phoneState(device.id)},
        });
    }
    return result;
}

QString Service::ControlPhone(const QString &deviceId, const QString &action, const QString &value)
{
    return m_network->queuePhoneControl(deviceId, action, value);
}

QVariantMap Service::ClipboardExchange(const QString &deviceId, const QString &token,
    const QString &action, const QString &text)
{
    return m_network->clipboardExchange(deviceId, token, action, text);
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

QString Service::QueueShare(const QString &deviceId, const QString &text)
{
    const QString value = text.trimmed();
    if (value.isEmpty() || value.toUtf8().size() > 16384)
        return {};
    bool trusted = false;
    for (const Device &device : m_repository->devices()) {
        if (device.id == deviceId) {
            trusted = true;
            break;
        }
    }
    if (!trusted)
        return {};
    static const QRegularExpression urlPattern(
        QStringLiteral("^https?://\\S+$"),
        QRegularExpression::CaseInsensitiveOption);
    const QString kind = urlPattern.match(value).hasMatch()
        ? QStringLiteral("url") : QStringLiteral("text");
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!m_repository->queueOutgoingShare({id, deviceId, kind, value, {}}))
        return {};
    emit OutgoingSharesChanged();
    return id;
}

QVariantList Service::OutgoingShares() const
{
    QVariantList result;
    for (const Device &device : m_repository->devices()) {
        for (const OutgoingShare &item : m_repository->outgoingShares(device.id, 20)) {
            result.append(QVariantMap{
                {QStringLiteral("id"), item.id},
                {QStringLiteral("deviceId"), item.deviceId},
                {QStringLiteral("deviceName"), device.name},
                {QStringLiteral("kind"), item.kind},
                {QStringLiteral("text"), item.text},
                {QStringLiteral("createdAt"), item.createdAt},
            });
        }
    }
    return result;
}

bool Service::ClearOutgoingShares()
{
    const bool cleared = m_repository->clearOutgoingShares();
    if (cleared)
        emit OutgoingSharesChanged();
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
            {QStringLiteral("dismissalToken"), item.dismissalToken()},
            {QStringLiteral("deviceId"), item.deviceId},
            {QStringLiteral("deviceName"), names.value(item.deviceId)},
            {QStringLiteral("sourceKey"), item.sourceKey},
            {QStringLiteral("packageName"), item.packageName},
            {QStringLiteral("app"), item.app},
            {QStringLiteral("title"), item.title},
            {QStringLiteral("body"), item.body},
            {QStringLiteral("postedAt"), item.postedAt},
            {QStringLiteral("removedAt"), item.removedAt},
            {QStringLiteral("actionsJson"), item.removedAt.isEmpty() ? item.actionsJson : QStringLiteral("[]")},
            {QStringLiteral("iconUrl"), item.appIconPng.isEmpty() ? QString()
                : QStringLiteral("data:image/png;base64,")
                    + QString::fromLatin1(item.appIconPng.toBase64())},
        });
    }
    return result;
}

bool Service::DismissNotifications(const QStringList &tokens)
{
    if (!m_repository->dismissNotifications(tokens)) return false;
    emit NotificationsChanged();
    return true;
}

bool Service::SetNotificationMuted(const QString &packageName, const QString &app, bool muted)
{
    if (!m_repository->setNotificationMuted(packageName, app, muted)) return false;
    emit StatusChanged();
    return true;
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

bool Service::DismissNotification(const QString &deviceId, const QString &sourceKey)
{
    const bool dismissed = m_repository->dismissNotification(deviceId, sourceKey);
    if (dismissed) emit NotificationsChanged();
    return dismissed;
}

bool Service::SetNotificationRetentionDays(int days)
{
    if (!m_repository->setNotificationRetentionDays(days))
        return false;
    emit NotificationRetentionChanged();
    emit NotificationsChanged();
    return true;
}

QVariantList Service::Transfers() const
{
    QVariantList result;
    QHash<QString, QVariantMap> live;
    for (const QVariant &value : m_network->transfers()) {
        const QVariantMap item = value.toMap();
        live.insert(item.value(QStringLiteral("id")).toString(), item);
    }
    QHash<QString, QString> names;
    for (const Device &device : m_repository->devices())
        names.insert(device.id, device.name);
    for (const TransferRecord &transfer : m_repository->transfers()) {
        QVariantMap item{
            {QStringLiteral("id"), transfer.id},
            {QStringLiteral("deviceId"), transfer.deviceId},
            {QStringLiteral("fileName"), transfer.fileName},
            {QStringLiteral("size"), transfer.size},
            {QStringLiteral("confirmedBytes"), transfer.confirmedBytes},
            {QStringLiteral("state"), transfer.state},
            {QStringLiteral("destination"), transfer.destination},
            {QStringLiteral("errorCode"), transfer.errorCode},
            {QStringLiteral("direction"), transfer.direction},
            {QStringLiteral("startedAt"), transfer.startedAt},
        };
        if (live.contains(transfer.id)) {
            const QVariantMap current = live.take(transfer.id);
            item.insert(QStringLiteral("state"), current.value(QStringLiteral("state")));
            item.insert(QStringLiteral("confirmedBytes"),
                current.value(QStringLiteral("confirmedBytes")));
            item.insert(QStringLiteral("purpose"),
                current.value(QStringLiteral("purpose")));
        }
        item.insert(QStringLiteral("deviceName"), names.value(transfer.deviceId));
        result.append(item);
    }
    for (QVariantMap item : live) {
        item.insert(QStringLiteral("deviceName"),
            names.value(item.value(QStringLiteral("deviceId")).toString()));
        result.append(item);
    }
    return result;
}

QString Service::TransferInbox() const
{
    const QString configured = m_repository->transferInboxOverride();
    if (!configured.isEmpty())
        return configured;
    QString downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (downloads.isEmpty())
        downloads = QDir::homePath() + QStringLiteral("/Downloads");
    return QDir(downloads).filePath(QStringLiteral("LinkDeck"));
}

bool Service::SetTransferInbox(const QString &path)
{
    QString canonical;
    if (!path.isEmpty()) {
        const QFileInfo info(path);
        if (path.size() > 2048 || !info.isAbsolute() || !info.isDir()
            || !info.isReadable() || !info.isWritable() || info.isSymLink())
            return false;
        canonical = info.canonicalFilePath();
        if (canonical.isEmpty() || canonical.size() > 2048)
            return false;
    }
    if (!m_repository->setTransferInboxOverride(canonical))
        return false;
    emit TransfersChanged();
    return true;
}

bool Service::ApproveTransfer(const QString &transferId)
{
    const auto offer = m_network->transferOffer(transferId);
    if (!offer)
        return false;
    if (offer->purpose != QLatin1String("photo"))
        return m_network->approveTransfer(transferId, TransferInbox());
    QString pictures = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    if (pictures.isEmpty())
        pictures = QDir::homePath() + QStringLiteral("/Pictures");
    const QDate date = QDate::fromString(offer->captureDate, QStringLiteral("yyyy-MM-dd"));
    const QString destination = QDir(pictures).filePath(
        QStringLiteral("LinkDeck/%1/%2").arg(date.toString(QStringLiteral("yyyy")),
            date.toString(QStringLiteral("MM"))));
    return m_network->approveTransfer(transferId, destination);
}

bool Service::StopIncomingFile(const QString &transferId)
{
    return m_network->stopIncomingFile(transferId);
}

void Service::RejectTransfer(const QString &transferId)
{
    m_network->rejectTransfer(transferId);
}

bool Service::ClearTransferHistory()
{
    const bool cleared = m_repository->clearTransferHistory();
    if (cleared)
        emit TransfersChanged();
    return cleared;
}

QString Service::RequestPhoneSync(const QString &deviceId)
{
    return m_network->queuePhoneControl(deviceId, QStringLiteral("sync"), QStringLiteral("all"));
}

QString Service::InvokeNotificationAction(const QString &deviceId, const QString &sourceKey,
    const QString &actionId, const QString &text)
{
    return m_network->queueNotificationAction(deviceId, sourceKey, actionId, text);
}

QVariantMap Service::PhotoFile(const QString &deviceId, const QString &assetId) const
{
    QVariantMap result{{QStringLiteral("state"), m_repository->selectedMediaImportState(deviceId, assetId)}};
    const QFileInfo file(m_repository->importedMediaPath(deviceId, assetId));
    if (!file.isFile() || file.isSymLink()) return result;
    const QString mime = QMimeDatabase().mimeTypeForFile(file, QMimeDatabase::MatchContent).name();
    if (mime.startsWith(QLatin1String("image/")) || mime.startsWith(QLatin1String("video/")))
        result.insert(QStringLiteral("path"), file.absoluteFilePath());
    return result;
}

QVariantList Service::Photos() const
{
    QVariantList result;
    QHash<QString, QString> names;
    for (const Device &device : m_repository->devices())
        names.insert(device.id, device.name);
    QMimeDatabase mimeDatabase;
    for (const ImportedMedia &media : m_repository->imports()) {
        const QFileInfo file(media.path);
        if (!file.isFile() || file.isSymLink())
            continue;
        const QString mime = mimeDatabase.mimeTypeForFile(file,
            QMimeDatabase::MatchContent).name();
        result.append(QVariantMap{
            {QStringLiteral("id"), media.assetId},
            {QStringLiteral("deviceId"), media.deviceId},
            {QStringLiteral("deviceName"), names.value(media.deviceId)},
            {QStringLiteral("fileName"), file.fileName()},
            {QStringLiteral("path"), media.path},
            {QStringLiteral("previewUrl"), QUrl::fromLocalFile(file.absoluteFilePath()).toString()},
            {QStringLiteral("isImage"), mime.startsWith(QLatin1String("image/"))},
            {QStringLiteral("isVideo"), mime.startsWith(QLatin1String("video/"))},
            {QStringLiteral("importedAt"), media.importedAt},
        });
    }
    return result;
}

QVariantList Service::SelectedMediaPage(int offset, int limit) const
{
    QVariantList result;
    if (offset < 0 || limit < 1 || limit > 50)
        return result;
    QHash<QString, QString> names;
    for (const Device &device : m_repository->devices())
        names.insert(device.id, device.name);
    for (const SelectedMedia &media : m_repository->selectedMedia(offset, limit)) {
        const QVariantMap preview = m_network->selectedMediaPreview(
            media.deviceId, media.assetId);
        result.append(QVariantMap{
            {QStringLiteral("id"), media.assetId},
            {QStringLiteral("deviceId"), media.deviceId},
            {QStringLiteral("deviceName"), names.value(media.deviceId)},
            {QStringLiteral("fileName"), media.fileName},
            {QStringLiteral("mime"), media.mime},
            {QStringLiteral("size"), media.size},
            {QStringLiteral("captureDate"), media.captureDate},
            {QStringLiteral("importState"), m_repository->selectedMediaImportState(
                media.deviceId, media.assetId)},
            {QStringLiteral("previewState"), preview.value(QStringLiteral("state")).toString()},
            {QStringLiteral("previewError"), preview.value(QStringLiteral("errorCode")).toString()},
            {QStringLiteral("previewUrl"), preview.value(QStringLiteral("url")).toString()},
            {QStringLiteral("isVideo"), media.mime.startsWith(QLatin1String("video/"))},
            {QStringLiteral("thumbnailUrl"), media.thumbnailJpeg.isEmpty() ? QString()
                : QStringLiteral("data:image/jpeg;base64,")
                    + QString::fromLatin1(media.thumbnailJpeg.toBase64())},
        });
    }
    return result;
}

QVariantList Service::PhoneContactsPage(int offset, int limit,
    const QString &search) const
{
    QVariantList result;
    QHash<QString, QString> names;
    for (const Device &device : m_repository->devices())
        names.insert(device.id, device.name);
    for (const PhoneContact &contact : m_repository->phoneContacts(offset, limit,
            search.left(100))) {
        result.append(QVariantMap{
            {QStringLiteral("id"), contact.id},
            {QStringLiteral("deviceId"), contact.deviceId},
            {QStringLiteral("deviceName"), names.value(contact.deviceId)},
            {QStringLiteral("name"), contact.name},
            {QStringLiteral("numbers"), contact.numbers},
            {QStringLiteral("photoUrl"), contact.photoPng.isEmpty() ? QString() : QStringLiteral("data:image/png;base64,") + QString::fromLatin1(contact.photoPng.toBase64())},
        });
    }
    return result;
}

QVariantList Service::DialerContacts(const QString &number) const
{
    return m_repository->dialerContacts(number);
}

QVariantMap Service::PhoneContactForNumber(const QString &number) const
{
    if (number.size() > 64) return {};
    const auto contact = m_repository->phoneContactForNumber(number);
    if (contact.id.isEmpty()) return {};
    return {{QStringLiteral("name"), contact.name},
        {QStringLiteral("photoUrl"), contact.photoPng.isEmpty() ? QString()
            : QStringLiteral("data:image/png;base64,") + QString::fromLatin1(contact.photoPng.toBase64())}};
}

QVariantList Service::RecentPhoneCalls() const
{
    QVariantList result;
    QHash<QString, QString> names;
    for (const Device &device : m_repository->devices())
        names.insert(device.id, device.name);
    for (const RecentPhoneCall &call : m_repository->recentPhoneCalls()) {
        result.append(QVariantMap{
            {QStringLiteral("id"), call.id},
            {QStringLiteral("deviceId"), call.deviceId},
            {QStringLiteral("deviceName"), names.value(call.deviceId)},
            {QStringLiteral("name"), call.name},
            {QStringLiteral("number"), call.number},
            {QStringLiteral("type"), call.type},
            {QStringLiteral("atMs"), call.atMs},
        });
    }
    return result;
}

bool Service::ClearSelectedMedia()
{
    return m_network->clearSelectedMedia();
}

QString Service::QueueSelectedMediaImport(const QString &deviceId,
    const QString &assetId)
{
    const QString requestId = m_repository->queueSelectedMediaImport(deviceId, assetId);
    if (!requestId.isEmpty())
        emit SelectedMediaChanged();
    return requestId;
}

QString Service::QueueSelectedMediaPreview(const QString &deviceId,
    const QString &assetId)
{
    return m_network->queueSelectedMediaPreview(deviceId, assetId);
}

QString Service::QueueFile(const QString &deviceId, const QString &path,
    qint64 size, const QString &sha256, qint64 modifiedMs)
{
    const QFileInfo info(path);
    const QString fileName = info.fileName();
    const QRegularExpression hashPattern(QStringLiteral("^[0-9a-f]{64}$"));
    if (m_repository->outgoingFiles(deviceId).size() >= 20)
        return {};
    bool trusted = false;
    for (const Device &device : m_repository->devices()) {
        if (device.id == deviceId) {
            trusted = true;
            break;
        }
    }
    if (!trusted || !info.isFile() || info.isSymLink() || !info.isReadable()
        || info.canonicalFilePath() != path || info.size() != size
        || size < 0 || size > 100000000000LL
        || info.lastModified().toMSecsSinceEpoch() != modifiedMs
        || !hashPattern.match(sha256).hasMatch()
        || fileName.isEmpty() || fileName == QLatin1String(".")
        || fileName == QLatin1String("..") || fileName.contains(QLatin1Char('\\'))
        || fileName.toUtf8().size() > 240
        || std::any_of(fileName.cbegin(), fileName.cend(), [](QChar ch) {
            return !ch.isPrint();
        }))
        return {};
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!m_repository->queueOutgoingFile({id, deviceId, path,
            fileName, size, sha256, modifiedMs, {}}))
        return {};
    emit OutgoingFilesChanged();
    emit TransfersChanged();
    return id;
}

QVariantList Service::OutgoingFiles() const
{
    QVariantList result;
    for (const Device &device : m_repository->devices()) {
        for (const OutgoingFile &file : m_repository->outgoingFiles(device.id)) {
            result.append(QVariantMap{
                {QStringLiteral("id"), file.id},
                {QStringLiteral("deviceId"), file.deviceId},
                {QStringLiteral("deviceName"), device.name},
                {QStringLiteral("fileName"), file.fileName},
                {QStringLiteral("size"), file.size},
                {QStringLiteral("sentBytes"), m_network->outgoingBytesSent(file)},
                {QStringLiteral("createdAt"), file.createdAt},
            });
        }
    }
    return result;
}

bool Service::CancelOutgoingFile(const QString &deviceId, const QString &fileId)
{
    return m_network->cancelOutgoingFile(deviceId, fileId);
}

bool Service::RevokeDevice(const QString &id)
{
    if (!m_repository->revokeDevice(id))
        return false;
    m_network->clearSelectedMedia(id);
    m_network->disconnectDevice(id);
    emit DevicesChanged();
    emit OutgoingFilesChanged();
    emit TransfersChanged();
    emit PhonePeopleChanged();
    return true;
}

void Service::Quit()
{
    QTimer::singleShot(0, QCoreApplication::instance(), &QCoreApplication::quit);
}

} // namespace linkdeck
