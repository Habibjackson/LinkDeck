#include "NetworkServer.h"

#include <QCryptographicHash>
#include <QBuffer>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QImageReader>
#include <QNetworkInterface>
#include <QRegularExpression>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslError>
#include <QSslKey>
#include <QSslSocket>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <QStorageInfo>
#include <QStandardPaths>
#include <QTimer>
#include <QTimeZone>
#include <QUrl>
#include <QUuid>

#include <openssl/crypto.h>
#include <openssl/rand.h>

#include <algorithm>

namespace linkdeck {

NetworkServer::NetworkServer(DeviceRepository *repository, QObject *parent,
    const QString &selectedPhotoRoot)
    : QObject(parent), m_repository(repository), m_selectedPhotoRoot(selectedPhotoRoot)
{
    m_clock.start();
    connect(&m_presenceTimer, &QTimer::timeout, this, [this]() {
        for (QSslSocket *socket : m_sessions.keys()) {
            const auto session = m_sessions.value(socket);
            if (socket != m_pendingSocket && m_clock.elapsed() - session.lastActivity > 65000
                && !session.transferReceiving && !session.outgoingSource) socket->abort();
        }
        emit devicesChanged();
        for (const auto &id : m_phoneCommands.keys()) {
            if (m_clock.elapsed() - m_phoneCommands.value(id).createdAt > 15000) {
                m_phoneCommands.remove(id);
                m_phoneControlErrors[id] = QStringLiteral("The phone did not respond. Reconnect and try again.");
                emit devicesChanged();
            }
        }
    });
    m_presenceTimer.start(2000);
    m_server.setMaxPendingConnections(16);
    m_server.setHandshakeTimeout(5000);
    connect(&m_server, &QSslServer::pendingConnectionAvailable,
        this, &NetworkServer::onConnectionAvailable);
    connect(&m_server, &QSslServer::sslErrors, this,
        [](QSslSocket *socket, const QList<QSslError> &errors) {
            if (socket->peerCertificate().isNull()) {
                socket->abort();
                return;
            }
            for (const QSslError &error : errors) {
                if (error.error() != QSslError::SelfSignedCertificate
                    && error.error() != QSslError::CertificateUntrusted
                    && error.error() != QSslError::UnableToGetLocalIssuerCertificate) {
                    socket->abort();
                    return;
                }
            }
            // Device certificates are self-signed. The certificate fingerprint
            // is pinned against the trusted registry or a one-time invitation
            // before any request is admitted below.
            socket->ignoreSslErrors(errors);
        });
}

NetworkServer::~NetworkServer()
{
    // The SSL server owns accepted sockets. Their disconnected handlers must
    // stop referring to m_sessions before its member storage is destroyed.
    for (QSslSocket *socket : m_sessions.keys()) {
        QObject::disconnect(socket, nullptr, this, nullptr);
        socket->abort();
    }
    m_sessions.clear();
    m_pendingTransfers.clear();
    m_photoHashesInProgress.clear();
    m_server.close();
}

bool NetworkServer::start(const DesktopIdentity &identity, QString *error, quint16 listenPort)
{
    if (m_server.isListening())
        return true;
    const QSslCertificate certificate(identity.certificatePem);
    const QSslKey key(identity.privateKeyPem, QSsl::Ec);
    if (certificate.isNull() || key.isNull()
        || certificate.digest(QCryptographicHash::Sha256).toHex()
            != identity.certificateSha256.toLatin1()) {
        if (error)
            *error = QStringLiteral("TLS identity is invalid");
        return false;
    }
    QSslConfiguration configuration = QSslConfiguration::defaultConfiguration();
    configuration.setLocalCertificate(certificate);
    configuration.setPrivateKey(key);
    configuration.setProtocol(QSsl::TlsV1_3);
    configuration.setPeerVerifyMode(QSslSocket::QueryPeer);
    m_server.setSslConfiguration(configuration);
    if (!m_server.listen(QHostAddress::AnyIPv4, listenPort)) {
        if (error)
            *error = m_server.errorString();
        return false;
    }
    m_certificateSha256 = identity.certificateSha256;
    return true;
}

bool NetworkServer::isListening() const { return m_server.isListening(); }
quint16 NetworkServer::port() const { return m_server.serverPort(); }
bool NetworkServer::isConnected(const QString &deviceId) const
{
    const bool hasPhoneState = !m_repository->phoneStatus(deviceId).isEmpty();
    for (const Session &session : m_sessions) {
        if (session.deviceId != deviceId || !session.authenticated || !session.helloReceived) continue;
        if (hasPhoneState || session.capabilities.contains(QStringLiteral("phone.controls"))) {
            if (session.lastPhoneStatus >= 0 && m_clock.elapsed() - session.lastPhoneStatus < 15000) return true;
        } else if (m_clock.elapsed() - session.lastActivity <= 65000) return true;
    }
    return false;
}

QVariantMap NetworkServer::phoneState(const QString &deviceId) const
{
    QVariantMap state = m_repository->phoneStatus(deviceId);
    bool ready = false;
    for (const Session &session : m_sessions) {
        if (session.deviceId == deviceId && session.authenticated && session.helloReceived
            && session.lastPhoneStatus >= 0 && m_clock.elapsed() - session.lastPhoneStatus < 15000)
            ready = true;
    }
    bool reconnecting = false;
    bool syncSupported = false;
    bool actionsSupported = false;
    for (const Session &session : m_sessions) {
        if (session.deviceId != deviceId || !session.authenticated || !session.helloReceived) continue;
        if (session.capabilities.contains(QStringLiteral("phone.controls"))) {
            reconnecting = true;
            syncSupported |= session.capabilities.contains(QStringLiteral("phone.sync"));
            actionsSupported |= session.capabilities.contains(QStringLiteral("notifications.actions"));
        }
    }
    state.insert(QStringLiteral("connection"), ready ? QStringLiteral("connected") : reconnecting ? QStringLiteral("reconnecting") : QStringLiteral("offline"));
    state.insert(QStringLiteral("syncSupported"), syncSupported);
    state.insert(QStringLiteral("actionsSupported"), ready && actionsSupported);
    state.insert(QStringLiteral("controlsReady"), ready);
    state.insert(QStringLiteral("pending"), m_phoneCommands.contains(deviceId));
    state.insert(QStringLiteral("controlError"), m_phoneControlErrors.value(deviceId));
    return state;
}

QString NetworkServer::queuePhoneControl(const QString &deviceId, const QString &action,
    const QString &value)
{
    const bool valid = (action == QLatin1String("sync") && value == QLatin1String("all")) || ((action == QLatin1String("dnd") || action == QLatin1String("media")
        || action == QLatin1String("ring")) && (value == QLatin1String("on") || value == QLatin1String("off")))
        || (action == QLatin1String("sound") && QStringList{QStringLiteral("normal"),
            QStringLiteral("vibrate"), QStringLiteral("silent")}.contains(value))
        || (action == QLatin1String("playback") && QStringList{QStringLiteral("play"),
            QStringLiteral("pause"), QStringLiteral("next"), QStringLiteral("previous")}.contains(value));
    if (!valid) return QStringLiteral("Unknown phone control.");
    if (action == QLatin1String("sync") && !phoneState(deviceId).value(QStringLiteral("syncSupported")).toBool())
        return QStringLiteral("Open the updated LinkDeck app on your phone to sync.");
    if (!phoneState(deviceId).value(QStringLiteral("controlsReady")).toBool())
        return QStringLiteral("Reconnect LinkDeck on your phone to use these controls.");
    if (m_phoneCommands.contains(deviceId)) return QStringLiteral("Waiting for your phone to confirm the last change.");
    m_phoneControlErrors.remove(deviceId);
    m_phoneCommands.insert(deviceId, {QUuid::createUuid().toString(QUuid::WithoutBraces),
        action, value, m_clock.elapsed(), false});
    emit devicesChanged();
    return {};
}

QString NetworkServer::queueNotificationAction(const QString &deviceId, const QString &sourceKey,
    const QString &actionId, const QString &text)
{
    if (text.size() > 2000 || sourceKey.isEmpty() || sourceKey.size() > 512 || QUuid(actionId).isNull())
        return QStringLiteral("This notification action is unavailable.");
    if (!phoneState(deviceId).value(QStringLiteral("actionsSupported")).toBool())
        return QStringLiteral("Connect your phone to use notification actions.");
    if (m_phoneCommands.contains(deviceId)) return QStringLiteral("Waiting for your phone to finish the previous action.");
    bool found = false;
    for (const auto &notice : m_repository->notifications(500)) {
        if (notice.deviceId != deviceId || notice.sourceKey != sourceKey || !notice.removedAt.isEmpty()) continue;
        for (const auto &value : QJsonDocument::fromJson(notice.actionsJson.toUtf8()).array()) {
            const auto action = value.toObject();
            if (action.value(QStringLiteral("id")).toString() == actionId
                && (action.value(QStringLiteral("reply")).toBool() ? !text.trimmed().isEmpty() : text.isEmpty())) found = true;
        }
    }
    if (!found) return QStringLiteral("This notification has changed. Refresh and try again.");
    const QJsonObject request{{QStringLiteral("sourceKey"), sourceKey}, {QStringLiteral("actionId"), actionId}, {QStringLiteral("text"), text}};
    m_phoneControlErrors.remove(deviceId);
    m_phoneCommands.insert(deviceId, {QUuid::createUuid().toString(QUuid::WithoutBraces), QStringLiteral("notification"),
        QString::fromUtf8(QJsonDocument(request).toJson(QJsonDocument::Compact)), m_clock.elapsed(), false});
    emit devicesChanged();
    return {};
}

QString NetworkServer::suggestedHost()
{
    for (const QNetworkInterface &network : QNetworkInterface::allInterfaces()) {
        if (!(network.flags() & QNetworkInterface::IsUp)
            || (network.flags() & QNetworkInterface::IsLoopBack))
            continue;
        for (const QNetworkAddressEntry &entry : network.addressEntries()) {
            const QHostAddress address = entry.ip();
            if (address.protocol() == QAbstractSocket::IPv4Protocol
                && !address.isLoopback() && !address.isLinkLocal())
                return address.toString();
        }
    }
    return {};
}

static QString manualPairingCode(const QString &fingerprint, const QByteArray &token)
{
    constexpr char alphabet[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
    // Pack an 80-bit certificate pin and a 40-bit invitation secret into 24 symbols.
    const QByteArray bytes = QByteArray::fromHex(fingerprint.toLatin1()).left(10) + token.left(5);
    QByteArray code;
    for (qsizetype offset = 0; offset < bytes.size(); offset += 5) {
        quint64 block = 0;
        for (qsizetype index = offset; index < offset + 5; ++index)
            block = (block << 8) | static_cast<unsigned char>(bytes.at(index));
        for (int shift = 35; shift >= 0; shift -= 5) {
            if (code.size() % 5 == 4)
                code.append('-');
            code.append(alphabet[(block >> shift) & 31]);
        }
    }
    return QString::fromLatin1(code);
}

QString NetworkServer::beginPairing(const QString &endpointHost)
{
    if (!m_server.isListening() || m_pendingSocket)
        return {};
    const QString host = endpointHost.isEmpty() ? suggestedHost() : endpointHost;
    static const QRegularExpression hostPattern(QStringLiteral("^[A-Za-z0-9.:-]{1,253}$"));
    if (!hostPattern.match(host).hasMatch())
        return {};
    QByteArray token(16, Qt::Uninitialized);
    if (RAND_bytes(reinterpret_cast<unsigned char *>(token.data()), int(token.size())) != 1)
        return {};
    m_token = token;
    constexpr int invitationLifetimeMs = 120000;
    m_invitationDeadline = QDeadlineTimer(invitationLifetimeMs, Qt::PreciseTimer);
    const auto expiresAt = QDateTime::currentDateTimeUtc().addMSecs(invitationLifetimeMs);
    const QJsonObject invitation{
        {QStringLiteral("v"), 1},
        {QStringLiteral("host"), host},
        {QStringLiteral("port"), int(m_server.serverPort())},
        {QStringLiteral("certificateSha256"), m_certificateSha256},
        {QStringLiteral("manualCode"), manualPairingCode(m_certificateSha256, m_token)},
        {QStringLiteral("token"),
            QString::fromLatin1(m_token.toBase64(QByteArray::Base64UrlEncoding
                | QByteArray::OmitTrailingEquals))},
        {QStringLiteral("expiresAt"), expiresAt.toString(Qt::ISODateWithMs)},
    };
    return QString::fromUtf8(QJsonDocument(invitation).toJson(QJsonDocument::Compact));
}

QVariantMap NetworkServer::pendingPairing() const
{
    if (!m_pendingSocket)
        return {};
    return {{QStringLiteral("requestId"), m_pendingRequestId},
        {QStringLiteral("name"), m_pendingName},
        {QStringLiteral("platform"), m_pendingPlatform},
        {QStringLiteral("fingerprint"), m_sessions.value(m_pendingSocket).fingerprint}};
}

void NetworkServer::clearInvitation()
{
    m_token.fill('\0');
    m_token.clear();
    m_invitationDeadline = {};
    m_pendingSocket = nullptr;
    m_pendingRequestId.clear();
    m_pendingName.clear();
    m_pendingPlatform.clear();
    emit pendingPairingChanged();
}

bool NetworkServer::approvePairing(const QString &requestId)
{
    if (!m_pendingSocket || requestId != m_pendingRequestId
        || m_invitationDeadline.hasExpired()) {
        return false;
    }
    QSslSocket *socket = m_pendingSocket;
    Session &session = m_sessions[socket];
    const bool alreadyTrusted = session.authenticated && !session.deviceId.isEmpty();
    const QString deviceId = alreadyTrusted ? session.deviceId
        : QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!alreadyTrusted && !m_repository->addDevice({deviceId, m_pendingName,
            m_pendingPlatform, session.fingerprint, {}})) {
        sendError(socket, requestId, QStringLiteral("CONFLICT"),
            QStringLiteral("Cannot save trusted device"));
        clearInvitation();
        socket->disconnectFromHost();
        return false;
    }
    session.deviceId = deviceId;
    session.authenticated = true;
    protocol::Envelope response;
    response.kind = QStringLiteral("response");
    response.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    response.requestId = requestId;
    response.body = {{QStringLiteral("deviceId"), deviceId},
        {QStringLiteral("capabilities"), QJsonArray{}}};
    send(socket, response);
    clearInvitation();
    emit devicesChanged();
    return true;
}

void NetworkServer::rejectPairing(const QString &requestId)
{
    if (!m_pendingSocket || requestId != m_pendingRequestId)
        return;
    QSslSocket *socket = m_pendingSocket;
    sendError(socket, requestId, QStringLiteral("PERMISSION_DENIED"),
        QStringLiteral("Pairing was declined"));
    clearInvitation();
    socket->disconnectFromHost();
}

void NetworkServer::disconnectDevice(const QString &deviceId)
{
    QList<QSslSocket *> matches;
    for (auto it = m_sessions.begin(); it != m_sessions.end(); ++it) {
        if (it.value().deviceId == deviceId)
            matches.append(it.key());
    }
    for (QSslSocket *socket : matches)
        socket->abort();
}

QVariantList NetworkServer::transfers() const
{
    QVariantList result;
    for (const Session &session : m_sessions) {
        if (!session.transferAwaitingApproval && !session.transferReceiving)
            continue;
        result.append(QVariantMap{
            {QStringLiteral("id"), session.transferOffer.id},
            {QStringLiteral("deviceId"), session.deviceId},
            {QStringLiteral("fileName"), session.transferOffer.fileName},
            {QStringLiteral("purpose"), session.transferOffer.purpose},
            {QStringLiteral("size"), session.transferOffer.size},
            {QStringLiteral("confirmedBytes"), session.receiver
                ? session.receiver->confirmedBytes() : 0},
            {QStringLiteral("state"), session.transferAwaitingApproval
                ? QStringLiteral("awaiting_approval") : QStringLiteral("receiving")},
        });
    }
    return result;
}

std::optional<FileOffer> NetworkServer::transferOffer(const QString &transferId) const
{
    QSslSocket *socket = m_pendingTransfers.value(transferId);
    if (!socket || !m_sessions.contains(socket))
        return std::nullopt;
    return m_sessions.value(socket).transferOffer;
}

bool NetworkServer::approveTransfer(const QString &transferId,
    const QString &destinationDirectory)
{
    QSslSocket *socket = m_pendingTransfers.value(transferId);
    auto it = m_sessions.find(socket);
    if (!socket || it == m_sessions.end() || !it->transferAwaitingApproval)
        return false;
    Session &session = it.value();
    const auto failApproval = [this, socket, &session, transferId](
        const QString &code, const QString &message) {
        if (session.transferOffer.purpose == QLatin1String("preview")) {
            if (m_preview && m_preview->id == transferId) {
                m_preview->state = QStringLiteral("failed");
                m_preview->errorCode = code;
                emit selectedMediaChanged();
            }
        } else {
            m_repository->updateTransfer(transferId, 0,
                QStringLiteral("failed"), {}, code);
        }
        if (session.transferOffer.purpose == QLatin1String("photo")
            && !session.transferOffer.assetId.isEmpty()) {
            m_repository->updateSelectedMediaImport(session.deviceId, transferId,
                QStringLiteral("failed"), code);
            emit selectedMediaChanged();
        }
        m_pendingTransfers.remove(transferId);
        session.transferAwaitingApproval = false;
        sendError(socket, session.transferRequestId, code, message);
        emit transfersChanged();
        socket->disconnectFromHost();
        return false;
    };
    if (session.transferOffer.purpose == QLatin1String("photo")) {
        if (m_repository->hasImportedHash(session.transferOffer.sha256)
            || m_photoHashesInProgress.contains(session.transferOffer.sha256)) {
            return failApproval(QStringLiteral("CONFLICT"),
                QStringLiteral("This photo was already imported"));
        }
    }
    const bool directoryExisted = QFileInfo(destinationDirectory).exists();
    if (!QDir().mkpath(destinationDirectory)) {
        return failApproval(QStringLiteral("RETRY_LATER"),
            QStringLiteral("Cannot create the destination folder"));
    }
    if (!directoryExisted && !QFile::setPermissions(destinationDirectory,
            QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner)) {
        return failApproval(QStringLiteral("RETRY_LATER"),
            QStringLiteral("Cannot secure the destination folder"));
    }
    const auto receiver = QSharedPointer<SafeFileReceiver>::create();
    if (!receiver->accept(session.transferOffer, destinationDirectory)) {
        return failApproval(QStringLiteral("RETRY_LATER"),
            QStringLiteral("Cannot open a safe destination"));
    }
    const QStorageInfo storage(destinationDirectory);
    const qint64 remaining = session.transferOffer.size - receiver->confirmedBytes();
    if (!storage.isValid() || !storage.isReady() || storage.bytesAvailable() < remaining) {
        if (session.transferOffer.purpose == QLatin1String("preview"))
            receiver->cancel();
        return failApproval(QStringLiteral("SIZE_LIMIT"),
            QStringLiteral("Not enough space for this file"));
    }
    if (session.transferOffer.purpose != QLatin1String("preview")
        && !m_repository->updateTransfer(transferId, receiver->confirmedBytes(),
            QStringLiteral("receiving"), destinationDirectory)) {
        return failApproval(QStringLiteral("RETRY_LATER"),
            QStringLiteral("Cannot save transfer state"));
    }
    m_pendingTransfers.remove(transferId);
    session.transferAwaitingApproval = false;
    session.transferReceiving = true;
    session.receiver = receiver;
    session.lastCheckpoint = receiver->confirmedBytes();
    if (session.transferOffer.purpose == QLatin1String("photo")) {
        m_photoHashesInProgress.insert(session.transferOffer.sha256);
        session.photoHashReserved = true;
    }
    socket->setReadBufferSize(1024 * 1024);
    protocol::Envelope response;
    response.kind = QStringLiteral("response");
    response.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    response.requestId = session.transferRequestId;
    response.body = {{QStringLiteral("offset"), double(receiver->confirmedBytes())}};
    send(socket, response);
    emit transfersChanged();
    return true;
}

void NetworkServer::rejectTransfer(const QString &transferId)
{
    QSslSocket *socket = m_pendingTransfers.take(transferId);
    if (!socket || !m_sessions.contains(socket))
        return;
    Session &session = m_sessions[socket];
    if (session.transferOffer.purpose == QLatin1String("preview")) {
        if (m_preview && m_preview->id == transferId) {
            m_preview->state = QStringLiteral("failed");
            m_preview->errorCode = QStringLiteral("RETRY_LATER");
            emit selectedMediaChanged();
        }
    } else {
        m_repository->updateTransfer(transferId, 0, QStringLiteral("declined"));
    }
    sendError(socket, session.transferRequestId, QStringLiteral("PERMISSION_DENIED"),
        QStringLiteral("Incoming file was declined"));
    session.transferAwaitingApproval = false;
    emit transfersChanged();
    socket->disconnectFromHost();
}

bool NetworkServer::cancelOutgoingFile(const QString &deviceId, const QString &fileId)
{
    if (!m_repository->removeOutgoingFile(deviceId, fileId,
            QStringLiteral("declined")))
        return false;
    QList<QSslSocket *> activeSockets;
    for (auto it = m_sessions.begin(); it != m_sessions.end(); ++it) {
        if (it->deviceId == deviceId && it->outgoingFileId == fileId)
            activeSockets.append(it.key());
    }
    for (QSslSocket *socket : activeSockets)
        socket->abort();
    emit outgoingFilesChanged();
    return true;
}

QString NetworkServer::queueSelectedMediaPreview(const QString &deviceId,
    const QString &assetId)
{
    const auto media = m_repository->selectedMediaById(deviceId, assetId);
    if (!media || !media->mime.startsWith(QLatin1String("image/"))
        || media->size > 64 * 1024 * 1024 || !m_previewDirectory.isValid())
        return {};
    bool connected = false;
    bool capable = false;
    for (const Session &session : m_sessions) {
        if (session.deviceId != deviceId || !session.helloReceived)
            continue;
        connected = true;
        capable |= session.capabilities.contains(QStringLiteral("media.preview"));
    }
    if (connected && !capable)
        return {};
    if (m_preview && (m_preview->state == QLatin1String("queued")
            || m_preview->state == QLatin1String("processing")))
        return m_preview->deviceId == deviceId && m_preview->assetId == assetId
            ? m_preview->id : QString();
    if (m_preview && m_preview->state == QLatin1String("completed")
        && m_preview->deviceId == deviceId && m_preview->assetId == assetId
        && QFileInfo::exists(m_preview->path))
        return m_preview->id;
    clearPreview();
    if (!QFile::setPermissions(m_previewDirectory.path(),
            QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner))
        return {};
    m_preview = PreviewRequest{QUuid::createUuid().toString(QUuid::WithoutBraces),
        deviceId, assetId, QStringLiteral("queued"), {}, {}};
    const QString requestId = m_preview->id;
    QTimer::singleShot(10 * 60 * 1000, this, [this, requestId]() {
        if (!m_preview || m_preview->id != requestId
            || m_preview->state == QLatin1String("failed"))
            return;
        QList<QSslSocket *> activeSockets;
        for (auto it = m_sessions.begin(); it != m_sessions.end(); ++it) {
            if (it->transferOffer.id != requestId)
                continue;
            if (it->receiver)
                it->receiver->cancel();
            it->transferAwaitingApproval = false;
            it->transferReceiving = false;
            m_pendingTransfers.remove(requestId);
            activeSockets.append(it.key());
        }
        for (QSslSocket *socket : activeSockets)
            socket->abort();
        PreviewRequest expired = *m_preview;
        clearPreview();
        expired.state = QStringLiteral("failed");
        expired.path.clear();
        expired.errorCode = QStringLiteral("RETRY_LATER");
        m_preview = expired;
        emit selectedMediaChanged();
        emit transfersChanged();
    });
    emit selectedMediaChanged();
    return requestId;
}

QVariantMap NetworkServer::selectedMediaPreview(const QString &deviceId,
    const QString &assetId) const
{
    if (!m_preview || m_preview->deviceId != deviceId
        || m_preview->assetId != assetId)
        return {};
    return {{QStringLiteral("state"), m_preview->state},
        {QStringLiteral("errorCode"), m_preview->errorCode},
        {QStringLiteral("url"), m_preview->state == QLatin1String("completed")
            && QFileInfo::exists(m_preview->path)
                ? QUrl::fromLocalFile(m_preview->path).toString() : QString()}};
}

void NetworkServer::clearPreview()
{
    if (m_preview && !m_preview->path.isEmpty())
        QFile::remove(m_preview->path);
    QDir directory(m_previewDirectory.path());
    for (const QFileInfo &entry : directory.entryInfoList(
            QDir::Files | QDir::NoDotAndDotDot | QDir::Hidden))
        QFile::remove(entry.absoluteFilePath());
    m_preview.reset();
}

bool NetworkServer::clearSelectedMedia(const QString &deviceId)
{
    QList<QSslSocket *> active;
    for (auto it = m_sessions.begin(); it != m_sessions.end(); ++it) {
        if ((it->transferReceiving || it->transferAwaitingApproval)
            && !it->transferOffer.assetId.isEmpty()
            && (deviceId.isEmpty() || it->deviceId == deviceId))
            active.append(it.key());
    }
    for (QSslSocket *socket : active) {
        Session &session = m_sessions[socket];
        if (session.receiver)
            session.receiver->cancel();
        session.transferAwaitingApproval = false;
        session.transferReceiving = false;
        m_pendingTransfers.remove(session.transferOffer.id);
        if (session.transferOffer.purpose != QLatin1String("preview"))
            m_repository->updateTransfer(session.transferOffer.id, 0,
                QStringLiteral("declined"));
        socket->abort();
    }
    if (m_preview && (deviceId.isEmpty() || m_preview->deviceId == deviceId))
        clearPreview();
    const bool cleared = deviceId.isEmpty()
        ? m_repository->clearAllSelectedMedia()
        : m_repository->clearSelectedMedia(deviceId);
    if (cleared) {
        emit selectedMediaChanged();
        if (!active.isEmpty())
            emit transfersChanged();
    }
    return cleared;
}

void NetworkServer::onConnectionAvailable()
{
    while (m_server.hasPendingConnections()) {
        auto *socket = qobject_cast<QSslSocket *>(m_server.nextPendingConnection());
        if (!socket)
            continue;
        socket->setSocketOption(QAbstractSocket::LowDelayOption, 1);
        if (m_sessions.size() >= 16 || socket->peerCertificate().isNull()) {
            socket->abort();
            socket->deleteLater();
            continue;
        }
        Session session;
        session.lastActivity = m_clock.elapsed();
        session.fingerprint = QString::fromLatin1(
            socket->peerCertificate().digest(QCryptographicHash::Sha256).toHex());
        if (const auto trusted = m_repository->deviceByFingerprint(session.fingerprint)) {
            session.authenticated = true;
            session.deviceId = trusted->id;
        }
        m_sessions.insert(socket, session);
        socket->setReadBufferSize(protocol::MaxControlBytes + 4);
        connect(socket, &QSslSocket::readyRead, this,
            [this, socket]() { onReadyRead(socket); });
        connect(socket, &QSslSocket::bytesWritten, this,
            [this, socket](qint64) { pumpOutgoingFile(socket); });
        connect(socket, &QSslSocket::disconnected, this, [this, socket]() {
            const Session session = m_sessions.value(socket);
            const QString deviceId = session.deviceId;
            const QString transferId = session.transferOffer.id;
            if (m_pendingSocket == socket)
                clearInvitation();
            if (!transferId.isEmpty())
                m_pendingTransfers.remove(transferId);
            if (session.photoHashReserved)
                m_photoHashesInProgress.remove(session.transferOffer.sha256);
            if (session.transferAwaitingApproval || session.transferReceiving) {
                if (session.transferOffer.purpose == QLatin1String("preview")) {
                    if (m_preview && m_preview->id == transferId) {
                        m_preview->state = QStringLiteral("queued");
                        emit selectedMediaChanged();
                    }
                } else {
                    m_repository->updateTransfer(transferId, session.receiver
                        ? session.receiver->confirmedBytes() : 0,
                        QStringLiteral("interrupted"));
                }
                if (session.transferOffer.purpose == QLatin1String("photo")
                    && !session.transferOffer.assetId.isEmpty()) {
                    m_repository->updateSelectedMediaImport(session.deviceId, transferId,
                        QStringLiteral("queued"));
                    emit selectedMediaChanged();
                }
            }
            m_sessions.remove(socket);
            if (session.lastPhoneStatus >= 0 && !phoneState(deviceId).value(QStringLiteral("controlsReady")).toBool()
                && m_phoneCommands.remove(deviceId)) {
                m_phoneControlErrors[deviceId] = QStringLiteral("The phone disconnected before confirming the change.");
            }
            if (!deviceId.isEmpty())
                emit devicesChanged();
            if (!transferId.isEmpty())
                emit transfersChanged();
            socket->deleteLater();
        });
        QTimer::singleShot(10000, socket, [this, socket]() {
            if (m_sessions.contains(socket) && !m_sessions.value(socket).authenticated
                && socket != m_pendingSocket) {
                socket->abort();
            }
        });
        if (socket->bytesAvailable() > 0)
            onReadyRead(socket);
    }
}

void NetworkServer::onReadyRead(QSslSocket *socket)
{
    while (socket->bytesAvailable() > 0) {
        auto it = m_sessions.find(socket);
        if (it == m_sessions.end())
            return;
        if (it->outgoingSource) {
            socket->abort();
            return;
        }
        if (it->transferReceiving && it->receiver
            && it->receiver->confirmedBytes() < it->transferOffer.size) {
            const qint64 remaining = it->transferOffer.size
                - it->receiver->confirmedBytes();
            const QByteArray chunk = socket->read(std::min<qint64>({remaining,
                1024 * 1024, socket->bytesAvailable()}));
            if (chunk.isEmpty() || !it->receiver->append(
                    it->receiver->confirmedBytes(), chunk)) {
                sendError(socket, it->transferRequestId, QStringLiteral("RETRY_LATER"),
                    QStringLiteral("Cannot write incoming file"));
                socket->disconnectFromHost();
                return;
            }
            const qint64 confirmed = it->receiver->confirmedBytes();
            if (confirmed - it->lastCheckpoint >= 4 * 1024 * 1024
                || confirmed == it->transferOffer.size) {
                if (it->transferOffer.purpose != QLatin1String("preview")
                    && !m_repository->updateTransfer(it->transferOffer.id, confirmed,
                        QStringLiteral("receiving"))) {
                    sendError(socket, it->transferRequestId,
                        QStringLiteral("RETRY_LATER"),
                        QStringLiteral("Cannot checkpoint incoming file"));
                    socket->disconnectFromHost();
                    return;
                }
                it->lastCheckpoint = confirmed;
            }
            emit transfersChanged();
            continue;
        }
        QVector<protocol::Envelope> frames;
        QString error;
        if (!it->decoder.feed(socket->read(64 * 1024), &frames, &error)) {
            socket->abort();
            return;
        }
        for (const protocol::Envelope &frame : frames) {
            if (!m_sessions.contains(socket))
                return;
            if (m_sessions.value(socket).outgoingSource) {
                socket->abort();
                return;
            }
            handleFrame(socket, frame);
            if (socket->state() == QAbstractSocket::UnconnectedState)
                return;
        }
    }
}

void NetworkServer::pumpOutgoingFile(QSslSocket *socket)
{
    auto it = m_sessions.find(socket);
    if (it == m_sessions.end() || !it->outgoingSource)
        return;
    while (it->outgoingRemaining > 0 && socket->bytesToWrite() < 2 * 1024 * 1024) {
        const QByteArray chunk = it->outgoingSource->read(
            std::min<qint64>(it->outgoingRemaining, 1024 * 1024));
        if (chunk.isEmpty() || socket->write(chunk) != chunk.size()) {
            socket->abort();
            return;
        }
        it->outgoingRemaining -= chunk.size();
    }
    if (it->outgoingRemaining == 0 && socket->bytesToWrite() == 0) {
        it->outgoingSource.clear();
        socket->disconnectFromHost();
    }
}

void NetworkServer::handleFrame(QSslSocket *socket, const protocol::Envelope &frame)
{
    auto it = m_sessions.find(socket);
    if (it == m_sessions.end())
        return;
    Session &session = it.value();
    session.lastActivity = m_clock.elapsed();
    if (frame.major != 1 || frame.minor > 0) {
        sendError(socket, frame.id, QStringLiteral("UNSUPPORTED_VERSION"),
            QStringLiteral("No compatible protocol version"));
        socket->disconnectFromHost();
        return;
    }
    if (!session.helloReceived && frame.kind == QLatin1String("request")
        && frame.operation == QLatin1String("pair.begin")) {
        const qint64 remaining = m_invitationDeadline.remainingTime();
        if (m_token.size() != 16 || remaining <= 0 || m_pendingSocket) {
            sendError(socket, frame.id, QStringLiteral("UNAUTHORIZED"), m_pendingSocket
                    ? QStringLiteral("A phone is already waiting for approval on the desktop.")
                    : QStringLiteral("Pairing invitation is unavailable. Create a new one on the desktop."));
            socket->disconnectFromHost();
            return;
        }
        const bool manual = frame.body.contains(QStringLiteral("manualToken"));
        const QString encodedToken = frame.body.value(manual ? QStringLiteral("manualToken")
                                                           : QStringLiteral("token")).toString();
        const QByteArray submitted = QByteArray::fromBase64(encodedToken.toLatin1(),
            QByteArray::Base64UrlEncoding | QByteArray::AbortOnBase64DecodingErrors);
        const qsizetype tokenSize = manual ? 5 : m_token.size();
        const QString name = frame.body.value(QStringLiteral("name")).toString();
        const QString platform = frame.body.value(QStringLiteral("platform")).toString();
        if (submitted.size() != tokenSize || (manual && frame.body.contains(QStringLiteral("token")))
            || CRYPTO_memcmp(submitted.constData(), m_token.constData(), size_t(tokenSize)) != 0
            || name.isEmpty() || name.size() > 80
            || (platform != QLatin1String("android") && platform != QLatin1String("ios"))) {
            sendError(socket, frame.id, QStringLiteral("UNAUTHORIZED"),
                QStringLiteral("Invalid pairing invitation. Use the latest invitation shown on the desktop."));
            socket->disconnectFromHost();
            return;
        }
        m_pendingSocket = socket;
        m_pendingRequestId = frame.id;
        m_pendingName = name;
        m_pendingPlatform = platform;
        emit pendingPairingChanged();
        QTimer::singleShot(int(remaining), Qt::PreciseTimer, socket, [this, socket]() {
            if (m_pendingSocket == socket) {
                sendError(socket, m_pendingRequestId, QStringLiteral("RETRY_LATER"),
                    QStringLiteral("Pairing approval expired. Create a new invitation on the desktop."));
                clearInvitation();
                socket->disconnectFromHost();
            }
        });
        return;
    }
    if (!session.authenticated) {
        sendError(socket, frame.id, QStringLiteral("UNAUTHORIZED"),
            QStringLiteral("Pairing invitation is unavailable. Create a new one on the desktop."));
        socket->disconnectFromHost();
        return;
    }
    if (session.helloReceived && frame.kind == QLatin1String("request")
        && frame.operation.startsWith(QLatin1String("phone."))) {
        if (!session.capabilities.contains(QStringLiteral("phone.controls"))) {
            sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"), QStringLiteral("Phone controls unavailable"));
            return;
        }
        QJsonObject body;
        if (frame.operation == QLatin1String("phone.status")) {
            QJsonObject status;
            const QStringList flags{QStringLiteral("dnd"), QStringLiteral("dndOwned"),
                QStringLiteral("policyAccess"), QStringLiteral("mediaEnabled"), QStringLiteral("mediaAccess"),
                QStringLiteral("mediaActive"), QStringLiteral("mediaPlaying"), QStringLiteral("ringing")};
            bool valid = true;
            for (const QString &key : flags) {
                valid &= frame.body.value(key).isBool();
                status.insert(key, frame.body.value(key));
            }
            const auto battery = frame.body.value(QStringLiteral("battery"));
            const QString sound = frame.body.value(QStringLiteral("sound")).toString();
            valid &= battery.isDouble() && battery.toDouble() == battery.toInt(-2)
                && battery.toInt(-2) >= -1 && battery.toInt(-2) <= 100;
            valid &= QStringList{QStringLiteral("normal"), QStringLiteral("vibrate"), QStringLiteral("silent")}.contains(sound);
            status.insert(QStringLiteral("battery"), battery);
            status.insert(QStringLiteral("sound"), sound);
            for (const QString &key : {QStringLiteral("mediaTitle"), QStringLiteral("mediaArtist")}) {
                const auto text = frame.body.value(key);
                valid &= text.isString() && text.toString().size() <= 160;
                status.insert(key, text);
            }
            for (const auto &key : {QStringLiteral("syncing"), QStringLiteral("syncError")}) {
                const auto value = frame.body.value(key);
                if (value.isUndefined()) continue;
                valid &= key == QLatin1String("syncing") ? value.isBool() : value.isString() && value.toString().size() <= 200;
                status.insert(key, value);
            }
            const auto syncVersion = frame.body.value(QStringLiteral("syncVersion"));
            if (!syncVersion.isUndefined()) {
                valid &= syncVersion.isString() && (syncVersion.toString().isEmpty() || !QUuid(syncVersion.toString()).isNull());
                status.insert(QStringLiteral("syncVersion"), syncVersion);
            }
            const auto wallpaperState = frame.body.value(QStringLiteral("wallpaperState"));
            if (!wallpaperState.isUndefined()) {
                const QString state = wallpaperState.toString();
                const auto encoded = frame.body.value(QStringLiteral("wallpaperJpeg"));
                valid &= wallpaperState.isString() && QStringList{QStringLiteral("off"), QStringLiteral("permission"),
                    QStringLiteral("ready"), QStringLiteral("live"), QStringLiteral("unavailable")}.contains(state);
                valid &= encoded.isString() && encoded.toString().size() <= 32768;
                QString url;
                if (state == QLatin1String("ready") && valid) {
                    const QByteArray jpeg = QByteArray::fromBase64(encoded.toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
                    QBuffer buffer; buffer.setData(jpeg); buffer.open(QIODevice::ReadOnly);
                    QImageReader reader(&buffer, "jpeg");
                    const auto size = reader.size();
                    valid &= !jpeg.isEmpty() && jpeg.size() <= 24576 && size.width() > 0 && size.height() > 0
                        && size.width() <= 256 && size.height() <= 512;
                    if (valid) valid &= !reader.read().isNull();
                    if (valid) url = QStringLiteral("data:image/jpeg;base64,") + QString::fromLatin1(jpeg.toBase64());
                } else valid &= encoded.toString().isEmpty();
                status.insert(QStringLiteral("wallpaperState"), state);
                status.insert(QStringLiteral("wallpaperUrl"), url);
            }
            if (!valid) {
                sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"), QStringLiteral("Invalid phone state"));
                return;
            }
            if (!m_repository->savePhoneStatus(session.deviceId, status.toVariantMap())) {
                sendError(socket, frame.id, QStringLiteral("RETRY_LATER"), QStringLiteral("Cannot save phone state"));
                return;
            }
            session.lastPhoneStatus = m_clock.elapsed();
            m_repository->updateLastSeen(session.deviceId);
            QJsonArray commands;
            auto command = m_phoneCommands.find(session.deviceId);
            if (command != m_phoneCommands.end() && !command->delivered
                && m_clock.elapsed() - command->createdAt <= 15000) {
                commands.append(QJsonObject{{QStringLiteral("id"), command->id},
                    {QStringLiteral("action"), command->action}, {QStringLiteral("value"), command->value}});
                command->delivered = true;
            }
            body.insert(QStringLiteral("commands"), commands);
        } else if (frame.operation == QLatin1String("phone.control.result")) {
            const auto command = m_phoneCommands.constFind(session.deviceId);
            if (command == m_phoneCommands.cend() || !command->delivered
                || command->id != frame.body.value(QStringLiteral("id")).toString()
                || !frame.body.value(QStringLiteral("error")).isString()
                || frame.body.value(QStringLiteral("error")).toString().size() > 200) {
                sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"), QStringLiteral("Unknown phone control"));
                return;
            }
            m_phoneControlErrors[session.deviceId] = frame.body.value(QStringLiteral("error")).toString();
            m_phoneCommands.remove(session.deviceId);
        } else {
            sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"), QStringLiteral("Unknown phone operation"));
            return;
        }
        protocol::Envelope response;
        response.kind = QStringLiteral("response");
        response.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        response.requestId = frame.id;
        response.body = body;
        send(socket, response);
        emit devicesChanged();
        return;
    }
    if (session.helloReceived && frame.kind == QLatin1String("request")
        && frame.operation == QLatin1String("session.ping")) {
        m_repository->updateLastSeen(session.deviceId);
        protocol::Envelope response;
        response.kind = QStringLiteral("response");
        response.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        response.requestId = frame.id;
        send(socket, response);
        return;
    }
    const auto acknowledge = [this, socket, &frame](const QJsonObject &body = {}) {
        protocol::Envelope response;
        response.kind = QStringLiteral("response");
        response.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        response.requestId = frame.id;
        response.body = body;
        send(socket, response);
    };
    if (session.helloReceived && frame.kind == QLatin1String("request")
        && frame.operation == QLatin1String("media.catalog.begin")) {
        if (!session.capabilities.contains(QStringLiteral("media.selected"))) {
            sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
                QStringLiteral("Phone media browsing is unavailable"));
            return;
        }
        session.mediaSnapshotId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        session.mediaUpdates = 0;
        acknowledge({{QStringLiteral("snapshotId"), session.mediaSnapshotId}});
        return;
    }
    if (session.helloReceived && frame.kind == QLatin1String("request")
        && frame.operation == QLatin1String("media.catalog.end")) {
        if (session.mediaSnapshotId.isEmpty() || frame.body.value(
                QStringLiteral("snapshotId")).toString() != session.mediaSnapshotId) {
            sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
                QStringLiteral("Unknown media snapshot"));
            return;
        }
        if (!m_repository->finishSelectedMediaSnapshot(session.deviceId,
                session.mediaSnapshotId)) {
            sendError(socket, frame.id, QStringLiteral("RETRY_LATER"),
                QStringLiteral("Cannot finish media snapshot"));
            return;
        }
        session.mediaSnapshotId.clear();
        acknowledge();
        emit selectedMediaChanged();
        return;
    }
    if (session.helloReceived && frame.kind == QLatin1String("request")
        && frame.operation == QLatin1String("media.catalog.clear")) {
        if (!session.capabilities.contains(QStringLiteral("media.selected"))) {
            sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
                QStringLiteral("Selected media browsing is unavailable"));
            return;
        }
        if (!clearSelectedMedia(session.deviceId)) {
            sendError(socket, frame.id, QStringLiteral("RETRY_LATER"),
                QStringLiteral("Cannot clear selected media"));
            return;
        }
        session.mediaSnapshotId.clear();
        protocol::Envelope response;
        response.kind = QStringLiteral("response");
        response.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        response.requestId = frame.id;
        send(socket, response);
        return;
    }
    if (session.helloReceived && frame.kind == QLatin1String("request")
        && frame.operation == QLatin1String("media.catalog.upsert")) {
        if (!session.capabilities.contains(QStringLiteral("media.selected"))) {
            sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
                QStringLiteral("Selected media browsing is unavailable"));
            return;
        }
        const QString assetId = frame.body.value(QStringLiteral("assetId")).toString();
        const QString name = frame.body.value(QStringLiteral("fileName")).toString();
        const QString mime = frame.body.value(QStringLiteral("mime")).toString();
        const QJsonValue sizeValue = frame.body.value(QStringLiteral("size"));
        const double size = sizeValue.toDouble(-1);
        const QString captureDate = frame.body.value(QStringLiteral("captureDate")).toString();
        const QByteArray encoded = frame.body.value(QStringLiteral("thumbnailJpeg"))
            .toString().toLatin1();
        const QByteArray thumbnail = QByteArray::fromBase64(encoded,
            QByteArray::AbortOnBase64DecodingErrors);
        const QDate date = QDate::fromString(captureDate, Qt::ISODate);
        const bool validName = !name.isEmpty() && name != QLatin1String(".")
            && name != QLatin1String("..") && name.toUtf8().size() <= 240
            && !name.contains(QLatin1Char('/')) && !name.contains(QLatin1Char('\\'))
            && std::all_of(name.cbegin(), name.cend(), [](QChar ch) {
                return ch.isPrint();
            });
        bool validThumbnail = encoded.isEmpty();
        if (!encoded.isEmpty() && thumbnail.size() <= 32768 && !thumbnail.isEmpty()) {
            QBuffer buffer;
            buffer.setData(thumbnail);
            buffer.open(QIODevice::ReadOnly);
            QImageReader reader(&buffer, "jpeg");
            const QSize dimensions = reader.size();
            validThumbnail = dimensions.isValid() && dimensions.width() <= 320
                && dimensions.height() <= 320 && !reader.read().isNull();
        }
        if (QUuid::fromString(assetId).toString(QUuid::WithoutBraces) != assetId
            || !validName || !(mime.startsWith(QLatin1String("image/"))
                || mime.startsWith(QLatin1String("video/")))
            || mime.size() > 80 || !sizeValue.isDouble() || size < 0
            || size > 100000000000.0 || size != double(qint64(size))
            || (!captureDate.isEmpty() && !date.isValid())
            || !validThumbnail) {
            sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
                QStringLiteral("Invalid selected media metadata"));
            return;
        }
        if (!m_repository->upsertSelectedMedia({session.deviceId, assetId,
                name, mime, qint64(size), captureDate, thumbnail, {}},
                session.mediaSnapshotId)) {
            sendError(socket, frame.id, QStringLiteral("RETRY_LATER"),
                QStringLiteral("Cannot save selected media"));
            return;
        }
        protocol::Envelope response;
        response.kind = QStringLiteral("response");
        response.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        response.requestId = frame.id;
        send(socket, response);
        if (session.mediaSnapshotId.isEmpty() || ++session.mediaUpdates % 25 == 0) emit selectedMediaChanged();
        return;
    }
    if (session.helloReceived && frame.kind == QLatin1String("request")
        && frame.operation == QLatin1String("people.contacts.begin")) {
        if (!session.capabilities.contains(QStringLiteral("people.contacts"))) {
            sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
                QStringLiteral("Phone contacts are unavailable"));
            return;
        }
        session.contactsSnapshotId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        acknowledge({{QStringLiteral("snapshotId"), session.contactsSnapshotId}});
        return;
    }
    if (session.helloReceived && frame.kind == QLatin1String("request")
        && frame.operation == QLatin1String("people.contacts.batch")) {
        const QJsonValue itemsValue = frame.body.value(QStringLiteral("items"));
        if (session.contactsSnapshotId.isEmpty() || frame.body.value(
                QStringLiteral("snapshotId")).toString() != session.contactsSnapshotId
            || !itemsValue.isArray() || itemsValue.toArray().size() > 20) {
            sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
                QStringLiteral("Invalid contact batch"));
            return;
        }
        static const QRegularExpression numericId(QStringLiteral("^[0-9]{1,20}$"));
        QList<PhoneContact> contacts;
        for (const QJsonValue &value : itemsValue.toArray()) {
            const QJsonObject item = value.toObject();
            const QString id = item.value(QStringLiteral("id")).toString();
            const QString name = item.value(QStringLiteral("name")).toString();
            const QJsonValue numbersValue = item.value(QStringLiteral("numbers"));
            if (!value.isObject() || !numericId.match(id).hasMatch()
                || name.isEmpty() || name.size() > 256 || name.toUtf8().size() > 1024
                || !numbersValue.isArray() || numbersValue.toArray().size() > 10) {
                sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
                    QStringLiteral("Invalid contact"));
                return;
            }
            QStringList numbers;
            for (const QJsonValue &number : numbersValue.toArray()) {
                if (!number.isString() || number.toString().isEmpty()
                    || number.toString().size() > 64) {
                    sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
                        QStringLiteral("Invalid phone number"));
                    return;
                }
                numbers.append(number.toString());
            }
            const auto photoValue = item.value(QStringLiteral("photoPng"));
            const QString encodedPhoto = photoValue.toString();
            QByteArray photo;
            bool validPhoto = photoValue.isUndefined() || (photoValue.isString() && encodedPhoto.isEmpty());
            if (photoValue.isString() && !encodedPhoto.isEmpty() && encodedPhoto.size() <= 43692) {
                photo = QByteArray::fromBase64(encodedPhoto.toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
                QBuffer buffer(&photo);
                buffer.open(QIODevice::ReadOnly);
                QImageReader reader(&buffer, "png");
                const QSize size = reader.size();
                validPhoto = !photo.isEmpty() && photo.size() <= 32768
                    && size.width() > 0 && size.height() > 0 && size.width() <= 192 && size.height() <= 192
                    && !reader.read().isNull();
            }
            if (!validPhoto) {
                sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"), QStringLiteral("Invalid contact photo"));
                return;
            }
            contacts.append({session.deviceId, id, name, numbers, photo});
        }
        if (!m_repository->upsertPhoneContacts(session.deviceId,
                session.contactsSnapshotId, contacts)) {
            sendError(socket, frame.id, QStringLiteral("RETRY_LATER"),
                QStringLiteral("Cannot save contacts"));
            return;
        }
        acknowledge();
        return;
    }
    if (session.helloReceived && frame.kind == QLatin1String("request")
        && frame.operation == QLatin1String("people.contacts.end")) {
        if (session.contactsSnapshotId.isEmpty() || frame.body.value(
                QStringLiteral("snapshotId")).toString() != session.contactsSnapshotId) {
            sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
                QStringLiteral("Unknown contact snapshot"));
            return;
        }
        if (!m_repository->finishPhoneContactsSnapshot(session.deviceId,
                session.contactsSnapshotId)) {
            sendError(socket, frame.id, QStringLiteral("RETRY_LATER"),
                QStringLiteral("Cannot finish contact snapshot"));
            return;
        }
        session.contactsSnapshotId.clear();
        acknowledge();
        emit phonePeopleChanged();
        return;
    }
    if (session.helloReceived && frame.kind == QLatin1String("request")
        && frame.operation == QLatin1String("people.contacts.clear")) {
        if (!session.capabilities.contains(QStringLiteral("people.contacts"))
            || !m_repository->clearPhoneContacts(session.deviceId)) {
            sendError(socket, frame.id, QStringLiteral("RETRY_LATER"),
                QStringLiteral("Cannot clear contacts"));
            return;
        }
        session.contactsSnapshotId.clear();
        acknowledge();
        emit phonePeopleChanged();
        return;
    }
    if (session.helloReceived && frame.kind == QLatin1String("request")
        && frame.operation == QLatin1String("people.calls.replace")) {
        const QJsonValue itemsValue = frame.body.value(QStringLiteral("items"));
        if (!session.capabilities.contains(QStringLiteral("people.calls"))
            || !itemsValue.isArray() || itemsValue.toArray().size() > 100) {
            sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
                QStringLiteral("Invalid recent calls"));
            return;
        }
        static const QRegularExpression numericId(QStringLiteral("^[0-9]{1,20}$"));
        QList<RecentPhoneCall> calls;
        for (const QJsonValue &value : itemsValue.toArray()) {
            const QJsonObject item = value.toObject();
            const QString id = item.value(QStringLiteral("id")).toString();
            const QString name = item.value(QStringLiteral("name")).toString();
            const QString number = item.value(QStringLiteral("number")).toString();
            const QString type = item.value(QStringLiteral("type")).toString();
            const QJsonValue atValue = item.value(QStringLiteral("atMs"));
            const double atMs = atValue.toDouble(-1);
            if (!value.isObject() || !numericId.match(id).hasMatch()
                || name.size() > 256 || number.size() > 64
                || (type != QLatin1String("incoming")
                    && type != QLatin1String("outgoing")
                    && type != QLatin1String("missed")
                    && type != QLatin1String("other"))
                || !atValue.isDouble() || atMs < 0 || atMs > 9007199254740991.0
                || atMs != double(qint64(atMs))) {
                sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
                    QStringLiteral("Invalid call record"));
                return;
            }
            calls.append({session.deviceId, id, name, number, type, qint64(atMs)});
        }
        if (!m_repository->replaceRecentPhoneCalls(session.deviceId, calls)) {
            sendError(socket, frame.id, QStringLiteral("RETRY_LATER"),
                QStringLiteral("Cannot save recent calls"));
            return;
        }
        acknowledge();
        emit phonePeopleChanged();
        return;
    }
    if (session.helloReceived && frame.kind == QLatin1String("request")
        && frame.operation == QLatin1String("media.import.list")) {
        if (!session.capabilities.contains(QStringLiteral("media.selected"))
            || !session.capabilities.contains(QStringLiteral("transfer.send"))) {
            sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
                QStringLiteral("Selected media import is unavailable"));
            return;
        }
        QJsonArray requests;
        for (const SelectedMediaImportRequest &item
            : m_repository->selectedMediaImportRequests(session.deviceId)) {
            requests.append(QJsonObject{{QStringLiteral("id"), item.id},
                {QStringLiteral("assetId"), item.assetId}});
        }
        protocol::Envelope response;
        response.kind = QStringLiteral("response");
        response.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        response.requestId = frame.id;
        response.body = {{QStringLiteral("requests"), requests}};
        send(socket, response);
        return;
    }
    if (session.helloReceived && frame.kind == QLatin1String("request")
        && frame.operation == QLatin1String("media.import.fail")) {
        if (!session.capabilities.contains(QStringLiteral("media.selected"))) {
            sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
                QStringLiteral("Selected media import is unavailable"));
            return;
        }
        const QString id = frame.body.value(QStringLiteral("id")).toString();
        const QString code = frame.body.value(QStringLiteral("code")).toString();
        if ((code != QLatin1String("NOT_FOUND")
                && code != QLatin1String("PERMISSION_DENIED"))
            || !m_repository->failQueuedSelectedMediaImport(session.deviceId, id,
                code)) {
            sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
                QStringLiteral("Unknown selected media import"));
            return;
        }
        protocol::Envelope response;
        response.kind = QStringLiteral("response");
        response.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        response.requestId = frame.id;
        send(socket, response);
        emit selectedMediaChanged();
        return;
    }
    if (session.helloReceived && frame.kind == QLatin1String("request")
        && frame.operation == QLatin1String("media.preview.list")) {
        if (!session.capabilities.contains(QStringLiteral("media.selected"))
            || !session.capabilities.contains(QStringLiteral("transfer.send"))
            || !session.capabilities.contains(QStringLiteral("media.preview"))) {
            sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
                QStringLiteral("Selected media preview is unavailable"));
            return;
        }
        QJsonArray requests;
        if (m_preview && m_preview->deviceId == session.deviceId
            && m_preview->state == QLatin1String("queued")) {
            requests.append(QJsonObject{{QStringLiteral("id"), m_preview->id},
                {QStringLiteral("assetId"), m_preview->assetId}});
        }
        protocol::Envelope response;
        response.kind = QStringLiteral("response");
        response.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        response.requestId = frame.id;
        response.body = {{QStringLiteral("requests"), requests}};
        send(socket, response);
        return;
    }
    if (session.helloReceived && frame.kind == QLatin1String("request")
        && frame.operation == QLatin1String("media.preview.fail")) {
        if (!session.capabilities.contains(QStringLiteral("media.selected"))
            || !session.capabilities.contains(QStringLiteral("media.preview"))) {
            sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
                QStringLiteral("Selected media preview is unavailable"));
            return;
        }
        const QString id = frame.body.value(QStringLiteral("id")).toString();
        const QString code = frame.body.value(QStringLiteral("code")).toString();
        if (!m_preview || m_preview->deviceId != session.deviceId
            || m_preview->id != id || m_preview->state != QLatin1String("queued")
            || (code != QLatin1String("NOT_FOUND")
                && code != QLatin1String("PERMISSION_DENIED")
                && code != QLatin1String("SIZE_LIMIT"))) {
            sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
                QStringLiteral("Unknown selected media preview"));
            return;
        }
        m_preview->state = QStringLiteral("failed");
        m_preview->errorCode = code;
        protocol::Envelope response;
        response.kind = QStringLiteral("response");
        response.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        response.requestId = frame.id;
        send(socket, response);
        emit selectedMediaChanged();
        return;
    }
    if (session.helloReceived && frame.kind == QLatin1String("request")
        && frame.operation == QLatin1String("transfer.outgoing.list")) {
        if (!session.capabilities.contains(QStringLiteral("transfer.receive"))) {
            sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
                QStringLiteral("This device cannot receive files"));
            return;
        }
        QJsonArray items;
        for (const OutgoingFile &file : m_repository->outgoingFiles(session.deviceId)) {
            items.append(QJsonObject{
                {QStringLiteral("id"), file.id},
                {QStringLiteral("fileName"), file.fileName},
                {QStringLiteral("size"), double(file.size)},
                {QStringLiteral("sha256"), file.sha256}});
        }
        protocol::Envelope response;
        response.kind = QStringLiteral("response");
        response.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        response.requestId = frame.id;
        response.body = {{QStringLiteral("items"), items}};
        send(socket, response);
        return;
    }
    if (session.helloReceived && frame.kind == QLatin1String("request")
        && frame.operation == QLatin1String("transfer.outgoing.get")) {
        if (!session.capabilities.contains(QStringLiteral("transfer.receive"))) {
            sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
                QStringLiteral("This device cannot receive files"));
            return;
        }
        const QString fileId = frame.body.value(QStringLiteral("fileId")).toString();
        const auto file = m_repository->outgoingFile(session.deviceId, fileId);
        const QJsonValue offsetValue = frame.body.value(QStringLiteral("offset"));
        const double offsetNumber = offsetValue.toDouble(-1);
        int activeSenders = 0;
        for (const Session &active : m_sessions) {
            if (active.outgoingSource)
                ++activeSenders;
        }
        if (!file || !offsetValue.isDouble() || offsetNumber < 0
            || offsetNumber > double(file->size)
            || offsetNumber != double(qint64(offsetNumber)) || session.outgoingSource) {
            sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
                QStringLiteral("Unknown file or invalid resume offset"));
            return;
        }
        if (activeSenders >= 2) {
            sendError(socket, frame.id, QStringLiteral("BUSY"),
                QStringLiteral("Too many active outgoing transfers"));
            return;
        }
        const QFileInfo info(file->path);
        if (!info.isFile() || info.isSymLink() || !info.isReadable()
            || info.size() != file->size
            || info.lastModified().toMSecsSinceEpoch() != file->modifiedMs) {
            sendError(socket, frame.id, QStringLiteral("CONFLICT"),
                QStringLiteral("Desktop source changed; queue it again"));
            return;
        }
        const QByteArray sourcePath = QFile::encodeName(file->path);
        const int descriptor = ::open(sourcePath.constData(),
            O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
        struct stat openedInfo {};
        const QString openedPath = descriptor >= 0
            ? QFileInfo(QStringLiteral("/proc/self/fd/%1").arg(descriptor)).symLinkTarget()
            : QString();
        const bool unchanged = descriptor >= 0 && ::fstat(descriptor, &openedInfo) == 0
            && S_ISREG(openedInfo.st_mode) && openedInfo.st_size == file->size
            && qint64(openedInfo.st_mtim.tv_sec) * 1000
                + openedInfo.st_mtim.tv_nsec / 1000000 == file->modifiedMs
            && openedPath == file->path;
        if (!unchanged) {
            if (descriptor >= 0)
                ::close(descriptor);
            sendError(socket, frame.id, QStringLiteral("CONFLICT"),
                QStringLiteral("Desktop source changed; queue it again"));
            return;
        }
        const auto source = QSharedPointer<QFile>::create(file->path);
        if (!source->open(descriptor, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
            ::close(descriptor);
            sendError(socket, frame.id, QStringLiteral("RETRY_LATER"),
                QStringLiteral("Cannot read desktop source"));
            return;
        }
        if (source->size() != file->size
            || !source->seek(qint64(offsetNumber))) {
            sendError(socket, frame.id, QStringLiteral("RETRY_LATER"),
                QStringLiteral("Cannot read desktop source"));
            return;
        }
        session.outgoingSource = source;
        session.outgoingFileId = fileId;
        session.outgoingRemaining = file->size - qint64(offsetNumber);
        protocol::Envelope response;
        response.kind = QStringLiteral("response");
        response.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        response.requestId = frame.id;
        response.body = {{QStringLiteral("fileId"), fileId},
            {QStringLiteral("offset"), offsetNumber},
            {QStringLiteral("size"), double(file->size)},
            {QStringLiteral("sha256"), file->sha256}};
        send(socket, response);
        QTimer::singleShot(0, this, [this, socket]() { pumpOutgoingFile(socket); });
        return;
    }
    if (session.helloReceived && frame.kind == QLatin1String("request")
        && frame.operation == QLatin1String("transfer.outgoing.ack")) {
        if (!session.capabilities.contains(QStringLiteral("transfer.receive"))) {
            sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
                QStringLiteral("This device cannot receive files"));
            return;
        }
        const QString fileId = frame.body.value(QStringLiteral("fileId")).toString();
        if (!m_repository->removeOutgoingFile(session.deviceId, fileId)) {
            sendError(socket, frame.id, QStringLiteral("NOT_FOUND"),
                QStringLiteral("Queued file is unavailable"));
            return;
        }
        protocol::Envelope response;
        response.kind = QStringLiteral("response");
        response.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        response.requestId = frame.id;
        send(socket, response);
        emit outgoingFilesChanged();
        return;
    }
    if (session.helloReceived && frame.kind == QLatin1String("request")
        && frame.operation == QLatin1String("transfer.offer")) {
        if (!session.capabilities.contains(QStringLiteral("transfer.send"))) {
            sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
                QStringLiteral("This device cannot send files"));
            return;
        }
        const QString transferId = frame.body.value(QStringLiteral("transferId")).toString();
        const QJsonValue sizeValue = frame.body.value(QStringLiteral("size"));
        const double size = sizeValue.toDouble(-1);
        FileOffer offer{transferId,
            frame.body.value(QStringLiteral("fileName")).toString(),
            sizeValue.isDouble() && size >= 0 && size <= 100000000000.0
                ? qint64(size) : -1,
            frame.body.value(QStringLiteral("sha256")).toString(), session.deviceId,
            frame.body.value(QStringLiteral("purpose")).toString(QStringLiteral("file")),
            frame.body.value(QStringLiteral("captureDate")).toString(),
            frame.body.value(QStringLiteral("assetId")).toString()};
        const QDate captureDate = QDate::fromString(offer.captureDate,
            QStringLiteral("yyyy-MM-dd"));
        int activeCount = 0;
        for (const Session &active : m_sessions) {
            if (active.transferAwaitingApproval || active.transferReceiving)
                ++activeCount;
        }
        if (!SafeFileReceiver::validOffer(offer) || size != double(offer.size)
            || (offer.purpose == QLatin1String("photo")
                && (!captureDate.isValid() || captureDate.year() < 2000
                    || captureDate > QDate::currentDate().addDays(1)))
            || (offer.purpose == QLatin1String("preview")
                && (!session.capabilities.contains(QStringLiteral("media.preview"))
                    || offer.size > 64 * 1024 * 1024
                    || !m_preview || m_preview->deviceId != session.deviceId
                    || m_preview->id != offer.id
                    || m_preview->assetId != offer.assetId
                    || m_preview->state != QLatin1String("queued")
                    || !m_repository->hasSelectedMedia(session.deviceId,
                        offer.assetId)))
            || !session.transferOffer.id.isEmpty()
            || (!offer.assetId.isEmpty()
                && offer.purpose != QLatin1String("preview")
                && (offer.purpose != QLatin1String("photo")
                    || !m_repository->isSelectedMediaImportRequested(session.deviceId,
                        offer.id, offer.assetId)))
            || (offer.purpose == QLatin1String("preview")
                && offer.assetId.isEmpty())) {
            sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
                QStringLiteral("Invalid file offer"));
            return;
        }
        if (offer.purpose == QLatin1String("photo")
            && m_repository->hasImportedHash(offer.sha256)) {
            if (!offer.assetId.isEmpty()) {
                m_repository->updateSelectedMediaImport(session.deviceId, offer.id,
                    QStringLiteral("failed"), QStringLiteral("CONFLICT"));
                emit selectedMediaChanged();
            }
            sendError(socket, frame.id, QStringLiteral("CONFLICT"),
                QStringLiteral("This photo was already imported"));
            return;
        }
        if (activeCount >= 2 || m_pendingTransfers.contains(offer.id)) {
            sendError(socket, frame.id, QStringLiteral("BUSY"),
                QStringLiteral("Too many incoming file offers"));
            return;
        }
        for (const Session &active : m_sessions) {
            if (active.transferOffer.id == offer.id) {
                sendError(socket, frame.id, QStringLiteral("CONFLICT"),
                    QStringLiteral("Transfer ID is already in use"));
                return;
            }
        }
        const TransferOfferResult recorded = offer.purpose == QLatin1String("preview")
            ? TransferOfferResult::Accepted
            : m_repository->recordIncomingOffer(
                {offer.id, session.deviceId, offer.fileName, offer.size, offer.sha256});
        if (recorded != TransferOfferResult::Accepted) {
            sendError(socket, frame.id,
                recorded == TransferOfferResult::Error
                    ? QStringLiteral("RETRY_LATER") : QStringLiteral("CONFLICT"),
                recorded == TransferOfferResult::AlreadyCompleted
                    ? QStringLiteral("Transfer already completed")
                    : QStringLiteral("Transfer cannot be accepted"));
            return;
        }
        session.transferOffer = offer;
        session.transferRequestId = frame.id;
        session.transferAwaitingApproval = true;
        m_pendingTransfers.insert(offer.id, socket);
        emit transfersChanged();
        QTimer::singleShot(120000, socket, [this, transferId, socket]() {
            if (m_pendingTransfers.value(transferId) == socket)
                rejectTransfer(transferId);
        });
        if (!offer.assetId.isEmpty()) {
            QString destination;
            if (offer.purpose == QLatin1String("preview")) {
                destination = m_previewDirectory.path();
            } else {
                QString pictures = m_selectedPhotoRoot.isEmpty()
                    ? QStandardPaths::writableLocation(QStandardPaths::PicturesLocation)
                    : m_selectedPhotoRoot;
                if (pictures.isEmpty())
                    pictures = QDir::homePath() + QStringLiteral("/Pictures");
                destination = QDir(pictures).filePath(
                    QStringLiteral("LinkDeck/%1/%2").arg(
                        captureDate.toString(QStringLiteral("yyyy")),
                        captureDate.toString(QStringLiteral("MM"))));
            }
            if (approveTransfer(offer.id, destination)) {
                if (offer.purpose == QLatin1String("preview"))
                    m_preview->state = QStringLiteral("processing");
                else
                    m_repository->updateSelectedMediaImport(session.deviceId, offer.id,
                        QStringLiteral("processing"));
                emit selectedMediaChanged();
            }
        }
        return;
    }
    if (session.helloReceived && frame.kind == QLatin1String("request")
        && frame.operation == QLatin1String("transfer.finish")) {
        if (!session.transferReceiving || !session.receiver
            || frame.body.value(QStringLiteral("transferId")).toString()
                != session.transferOffer.id
            || session.receiver->confirmedBytes() != session.transferOffer.size) {
            sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
                QStringLiteral("Transfer is incomplete or unknown"));
            return;
        }
        const auto published = session.receiver->finish();
        if (!published) {
            const QString code = session.receiver->error()
                == SafeFileReceiver::Error::HashMismatch
                ? QStringLiteral("HASH_MISMATCH") : QStringLiteral("RETRY_LATER");
            if (code == QLatin1String("HASH_MISMATCH")) {
                if (session.transferOffer.purpose == QLatin1String("preview")) {
                    if (m_preview && m_preview->id == session.transferOffer.id) {
                        m_preview->state = QStringLiteral("failed");
                        m_preview->errorCode = code;
                        emit selectedMediaChanged();
                    }
                } else {
                    m_repository->updateTransfer(session.transferOffer.id,
                        session.receiver->confirmedBytes(), QStringLiteral("failed"), {}, code);
                }
                if (session.transferOffer.purpose == QLatin1String("photo")
                    && !session.transferOffer.assetId.isEmpty()) {
                    m_repository->updateSelectedMediaImport(session.deviceId,
                        session.transferOffer.id, QStringLiteral("failed"), code);
                    emit selectedMediaChanged();
                }
                session.transferReceiving = false;
            }
            sendError(socket, frame.id, code,
                QStringLiteral("Incoming file failed verification"));
            socket->disconnectFromHost();
            return;
        }
        protocol::Envelope response;
        response.kind = QStringLiteral("response");
        response.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        response.requestId = frame.id;
        response.body = {{QStringLiteral("savedName"), QFileInfo(*published).fileName()}};
        send(socket, response);
        if (session.transferOffer.purpose == QLatin1String("preview")) {
            if (m_preview && m_preview->id == session.transferOffer.id) {
                m_preview->state = QStringLiteral("completed");
                m_preview->path = *published;
                m_preview->errorCode.clear();
                emit selectedMediaChanged();
            } else {
                QFile::remove(*published);
            }
        } else {
            m_repository->updateTransfer(session.transferOffer.id,
                session.transferOffer.size, QStringLiteral("completed"), *published);
        }
        if (session.transferOffer.purpose == QLatin1String("photo")) {
            m_repository->recordImport({session.deviceId,
                session.transferOffer.assetId.isEmpty() ? session.transferOffer.id
                    : session.transferOffer.assetId,
                session.transferOffer.sha256, *published, {}});
            if (!session.transferOffer.assetId.isEmpty()) {
                m_repository->updateSelectedMediaImport(session.deviceId,
                    session.transferOffer.id, QStringLiteral("completed"));
                emit selectedMediaChanged();
            }
            m_photoHashesInProgress.remove(session.transferOffer.sha256);
            session.photoHashReserved = false;
            emit importsChanged();
        }
        session.transferReceiving = false;
        session.receiver.clear();
        emit transfersChanged();
        socket->disconnectFromHost();
        return;
    }
    if (session.helloReceived && frame.kind == QLatin1String("request")
        && frame.operation == QLatin1String("share.text")) {
        const QString kind = frame.body.value(QStringLiteral("contentType")).toString();
        const QString value = frame.body.value(QStringLiteral("text")).toString();
        const QUrl url(value);
        if ((kind != QLatin1String("text") && kind != QLatin1String("url"))
            || value.isEmpty() || value.toUtf8().size() > 16384
            || (kind == QLatin1String("url")
                && (!url.isValid() || (url.scheme() != QLatin1String("https")
                    && url.scheme() != QLatin1String("http"))))) {
            sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
                QStringLiteral("Invalid shared content"));
            return;
        }
        if (!m_repository->recordSharedText({frame.id, session.deviceId, kind, value, {}})) {
            sendError(socket, frame.id, QStringLiteral("RETRY_LATER"),
                QStringLiteral("Cannot save shared content"));
            return;
        }
        protocol::Envelope response;
        response.kind = QStringLiteral("response");
        response.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        response.requestId = frame.id;
        response.body = {{QStringLiteral("itemId"), frame.id}};
        send(socket, response);
        emit sharedItemsChanged();
        return;
    }
    if (session.helloReceived && frame.kind == QLatin1String("request")
        && frame.operation == QLatin1String("share.outgoing.list")) {
        if (!session.capabilities.contains(QStringLiteral("share.receive"))) {
            sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
                QStringLiteral("This device cannot receive shares"));
            return;
        }
        QJsonArray items;
        for (const OutgoingShare &item : m_repository->outgoingShares(session.deviceId)) {
            items.append(QJsonObject{
                {QStringLiteral("id"), item.id},
                {QStringLiteral("kind"), item.kind},
                {QStringLiteral("text"), item.text},
            });
        }
        protocol::Envelope response;
        response.kind = QStringLiteral("response");
        response.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        response.requestId = frame.id;
        response.body = {{QStringLiteral("items"), items}};
        send(socket, response);
        return;
    }
    if (session.helloReceived && frame.kind == QLatin1String("request")
        && frame.operation == QLatin1String("share.outgoing.ack")) {
        if (!session.capabilities.contains(QStringLiteral("share.receive"))) {
            sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
                QStringLiteral("This device cannot receive shares"));
            return;
        }
        const QString itemId = frame.body.value(QStringLiteral("itemId")).toString();
        if (QUuid::fromString(itemId).toString(QUuid::WithoutBraces) != itemId) {
            sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
                QStringLiteral("Invalid shared item ID"));
            return;
        }
        if (!m_repository->acknowledgeOutgoingShare(session.deviceId, itemId)) {
            sendError(socket, frame.id, QStringLiteral("NOT_FOUND"),
                QStringLiteral("Shared item is unavailable"));
            return;
        }
        protocol::Envelope response;
        response.kind = QStringLiteral("response");
        response.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        response.requestId = frame.id;
        send(socket, response);
        emit outgoingSharesChanged();
        return;
    }
    if (session.helloReceived && frame.kind == QLatin1String("request")
        && frame.operation.startsWith(QLatin1String("notification."))) {
        if (!session.capabilities.contains(QStringLiteral("notifications.forward"))) {
            sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
                QStringLiteral("Notification forwarding is unavailable"));
            return;
        }
        const auto reply = [this, socket, &frame](const QJsonObject &body = {}) {
            protocol::Envelope response;
            response.kind = QStringLiteral("response");
            response.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            response.requestId = frame.id;
            response.body = body;
            send(socket, response);
        };
        if (frame.operation == QLatin1String("notification.snapshot.begin")) {
            session.snapshotOpen = true;
            session.snapshotId = frame.id;
            session.snapshotKeys.clear();
            reply({{QStringLiteral("snapshotId"), frame.id}});
            return;
        }
        if (frame.operation == QLatin1String("notification.snapshot.end")) {
            if (!session.snapshotOpen || frame.body.value(QStringLiteral("snapshotId"))
                    .toString() != session.snapshotId) {
                sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
                    QStringLiteral("No matching notification snapshot"));
                return;
            }
            if (!m_repository->removeNotificationsExcept(session.deviceId,
                    session.snapshotKeys)) {
                sendError(socket, frame.id, QStringLiteral("RETRY_LATER"),
                    QStringLiteral("Cannot reconcile notifications"));
                return;
            }
            session.snapshotOpen = false;
            session.snapshotId.clear();
            session.snapshotKeys.clear();
            reply();
            emit notificationsChanged();
            return;
        }
        const QString sourceKey = frame.body.value(QStringLiteral("sourceKey")).toString();
        if (sourceKey.isEmpty() || sourceKey.size() > 512) {
            sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
                QStringLiteral("Invalid notification key"));
            return;
        }
        if (frame.operation == QLatin1String("notification.remove")) {
            const auto changed = m_repository->removeNotification(session.deviceId, sourceKey);
            if (changed == NotificationWriteResult::Error) {
                sendError(socket, frame.id, QStringLiteral("RETRY_LATER"),
                    QStringLiteral("Cannot update notification"));
                return;
            }
            session.snapshotKeys.remove(sourceKey);
            reply();
            if (changed == NotificationWriteResult::Changed)
                emit notificationsChanged();
            return;
        }
        if (frame.operation == QLatin1String("notification.upsert")) {
            const auto actionValue = frame.body.value(QStringLiteral("actions"));
            const auto actions = actionValue.toArray();
            bool validActions = actionValue.isUndefined() || (actionValue.isArray() && actions.size() <= 3);
            QSet<QString> actionIds;
            for (const auto &value : actions) {
                const auto action = value.toObject();
                const auto id = action.value(QStringLiteral("id")).toString();
                const auto label = action.value(QStringLiteral("label")).toString();
                validActions &= value.isObject() && !QUuid(id).isNull() && !actionIds.contains(id)
                    && !label.trimmed().isEmpty() && label.size() <= 80 && action.value(QStringLiteral("reply")).isBool();
                actionIds.insert(id);
            }
            const QString actionsJson = QString::fromUtf8(QJsonDocument(actions).toJson(QJsonDocument::Compact));
            const QString packageName = frame.body.value(QStringLiteral("packageName")).toString();
            const QString app = frame.body.value(QStringLiteral("app")).toString();
            const QString title = frame.body.value(QStringLiteral("title")).toString();
            const QString body = frame.body.value(QStringLiteral("body")).toString();
            const QString encodedIcon = frame.body.value(QStringLiteral("appIconPng")).toString();
            QByteArray appIcon;
            bool validIcon = encodedIcon.isEmpty();
            if (!encodedIcon.isEmpty() && encodedIcon.size() <= 21848) {
                appIcon = QByteArray::fromBase64(encodedIcon.toLatin1(),
                    QByteArray::AbortOnBase64DecodingErrors);
                QBuffer buffer(&appIcon);
                buffer.open(QIODevice::ReadOnly);
                QImageReader reader(&buffer, "png");
                const QSize size = reader.size();
                validIcon = !appIcon.isEmpty() && appIcon.size() <= 16384
                    && size.width() > 0 && size.height() > 0
                    && size.width() <= 96 && size.height() <= 96
                    && !reader.read().isNull();
            }
            const QJsonValue timeValue = frame.body.value(QStringLiteral("postedAtMs"));
            const double postedAtMs = timeValue.toDouble(-1);
            const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
            static const QRegularExpression packagePattern(
                QStringLiteral("^[A-Za-z0-9_.]{1,256}$"));
            if (!validActions || actionsJson.size() > 4096 || !validIcon || !packagePattern.match(packageName).hasMatch() || app.isEmpty()
                || app.size() > 120 || title.size() > 512 || body.size() > 2048
                || !timeValue.isDouble() || postedAtMs < 946684800000.0
                || postedAtMs > nowMs + 86400000.0
                || postedAtMs != qint64(postedAtMs)
                || (session.snapshotOpen && session.snapshotKeys.size() >= 512
                    && !session.snapshotKeys.contains(sourceKey))) {
                sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
                    QStringLiteral("Invalid notification fields"));
                return;
            }
            const QString postedAt = QDateTime::fromMSecsSinceEpoch(qint64(postedAtMs),
                QTimeZone::UTC).toString(Qt::ISODateWithMs);
            const auto changed = m_repository->upsertNotification({session.deviceId,
                sourceKey, packageName, app, title, body, postedAt, {}, appIcon, actionsJson});
            if (changed == NotificationWriteResult::Error) {
                sendError(socket, frame.id, QStringLiteral("RETRY_LATER"),
                    QStringLiteral("Cannot save notification"));
                return;
            }
            if (session.snapshotOpen)
                session.snapshotKeys.insert(sourceKey);
            reply();
            if (changed == NotificationWriteResult::Changed) {
                emit notificationsChanged();
                if (!session.snapshotOpen)
                    emit notificationArrived(app, title, body, appIcon);
            }
            return;
        }
        sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
            QStringLiteral("Notification operation is unavailable"));
        return;
    }
    if (frame.kind != QLatin1String("hello") || session.helloReceived) {
        sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
            QStringLiteral("Operation is not supported"));
        return;
    }
    const QJsonValue capabilitiesValue = frame.body.value(QStringLiteral("capabilities"));
    if (!capabilitiesValue.isUndefined()) {
        if (!capabilitiesValue.isArray() || capabilitiesValue.toArray().size() > 32) {
            sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
                QStringLiteral("Invalid capabilities"));
            return;
        }
        for (const QJsonValue &value : capabilitiesValue.toArray()) {
            if (!value.isString() || value.toString().size() > 64) {
                sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
                    QStringLiteral("Invalid capability"));
                return;
            }
            session.capabilities.insert(value.toString());
        }
    }
    session.helloReceived = true;
    m_repository->updateLastSeen(session.deviceId);
    protocol::Envelope hello;
    hello.kind = QStringLiteral("hello");
    hello.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    hello.body = {{QStringLiteral("deviceId"), session.deviceId},
        {QStringLiteral("capabilities"), QJsonArray{QStringLiteral("phone.controls"), QStringLiteral("phone.sync"), QStringLiteral("notifications.actions"), QStringLiteral("share.text"),
            QStringLiteral("share.receive"),
            QStringLiteral("notifications.forward"),
            QStringLiteral("transfer.receive"),
            QStringLiteral("media.selected"), QStringLiteral("media.preview"),
            QStringLiteral("people.contacts"), QStringLiteral("people.calls")}}};
    send(socket, hello);
    emit devicesChanged();
}

void NetworkServer::send(QSslSocket *socket, const protocol::Envelope &frame)
{
    const QByteArray bytes = protocol::encodeFrame(frame);
    if (bytes.isEmpty()) {
        socket->abort();
        return;
    }
    qsizetype offset = 0;
    while (offset < bytes.size()) {
        const qint64 written = socket->write(bytes.constData() + offset, bytes.size() - offset);
        if (written <= 0) {
            socket->abort();
            return;
        }
        offset += written;
    }
}

void NetworkServer::sendError(QSslSocket *socket, const QString &requestId,
    const QString &code, const QString &message)
{
    if (requestId.isEmpty())
        return;
    protocol::Envelope error;
    error.kind = QStringLiteral("error");
    error.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    error.requestId = requestId;
    error.body = {{QStringLiteral("code"), code}, {QStringLiteral("message"), message}};
    send(socket, error);
}

} // namespace linkdeck
