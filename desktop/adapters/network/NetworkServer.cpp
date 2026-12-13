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
        if (!m_clipboard.token.isEmpty() && m_clipboard.expired()) m_clipboard = {};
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

bool NetworkServer::cancelInvitation(const QString &token)
{
    // Closing an older window must never invalidate a newer invitation.
    if (m_token.isEmpty() || token != QString::fromLatin1(m_token.toBase64(
            QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)))
        return false;
    if (m_pendingSocket)
        rejectPairing(m_pendingRequestId);
    else
        clearInvitation();
    return true;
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
    if (m_clipboard.deviceId == deviceId) m_clipboard = {};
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

bool NetworkServer::stopIncomingFile(const QString &transferId)
{
    if (transferId.isEmpty()) return false;
    for (auto it = m_sessions.cbegin(); it != m_sessions.cend(); ++it) {
        if (it->transferReceiving && it->transferOffer.id == transferId
            && it->transferOffer.purpose != QLatin1String("photo")
            && it->transferOffer.purpose != QLatin1String("preview")) {
            // Use the disconnect path to retain the verified resume offset.
            it.key()->abort();
            return true;
        }
    }
    return false;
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

qint64 NetworkServer::outgoingBytesSent(const OutgoingFile &file) const
{
    for (auto it = m_sessions.cbegin(); it != m_sessions.cend(); ++it) {
        if (it->deviceId == file.deviceId && it->outgoingFileId == file.id && it->outgoingSource)
            return qMax<qint64>(0, file.size - it->outgoingRemaining - it.key()->bytesToWrite());
    }
    return -1;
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
            if (m_clipboard.phone == socket) m_clipboard = {};
            const Session closed = m_sessions.value(socket);
            const QString deviceId = closed.deviceId;
            const QString transferId = closed.transferOffer.id;
            if (m_pendingSocket == socket)
                clearInvitation();
            if (!transferId.isEmpty())
                m_pendingTransfers.remove(transferId);
            if (closed.photoHashReserved)
                m_photoHashesInProgress.remove(closed.transferOffer.sha256);
            if (closed.transferAwaitingApproval || closed.transferReceiving) {
                if (closed.transferOffer.purpose == QLatin1String("preview")) {
                    if (m_preview && m_preview->id == transferId) {
                        m_preview->state = QStringLiteral("queued");
                        emit selectedMediaChanged();
                    }
                } else {
                    m_repository->updateTransfer(transferId, closed.receiver
                        ? closed.receiver->confirmedBytes() : 0,
                        QStringLiteral("interrupted"));
                }
                if (closed.transferOffer.purpose == QLatin1String("photo")
                    && !closed.transferOffer.assetId.isEmpty()) {
                    m_repository->updateSelectedMediaImport(closed.deviceId, transferId,
                        QStringLiteral("queued"));
                    emit selectedMediaChanged();
                }
            }
            m_sessions.remove(socket);
            if (closed.lastPhoneStatus >= 0 && !phoneState(deviceId).value(QStringLiteral("controlsReady")).toBool()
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

NetworkServer::RequestHandler NetworkServer::requestHandler(const QString &operation)
{
    static const QHash<QString, RequestHandler> handlers{
        {QStringLiteral("session.ping"), &NetworkServer::handleSessionPing},
        {QStringLiteral("media.catalog.begin"), &NetworkServer::handleMediaCatalogBegin},
        {QStringLiteral("media.catalog.end"), &NetworkServer::handleMediaCatalogEnd},
        {QStringLiteral("media.catalog.clear"), &NetworkServer::handleMediaCatalogClear},
        {QStringLiteral("media.catalog.upsert"), &NetworkServer::handleMediaCatalogUpsert},
        {QStringLiteral("media.import.list"), &NetworkServer::handleMediaImportList},
        {QStringLiteral("media.import.fail"), &NetworkServer::handleMediaImportFail},
        {QStringLiteral("media.preview.list"), &NetworkServer::handleMediaPreviewList},
        {QStringLiteral("media.preview.fail"), &NetworkServer::handleMediaPreviewFail},
        {QStringLiteral("people.contacts.begin"), &NetworkServer::handleContactsBegin},
        {QStringLiteral("people.contacts.batch"), &NetworkServer::handleContactsBatch},
        {QStringLiteral("people.contacts.end"), &NetworkServer::handleContactsEnd},
        {QStringLiteral("people.contacts.clear"), &NetworkServer::handleContactsClear},
        {QStringLiteral("people.calls.replace"), &NetworkServer::handleCallsReplace},
        {QStringLiteral("transfer.outgoing.list"), &NetworkServer::handleOutgoingFileList},
        {QStringLiteral("transfer.outgoing.get"), &NetworkServer::handleOutgoingFileGet},
        {QStringLiteral("transfer.outgoing.ack"), &NetworkServer::handleOutgoingFileAck},
        {QStringLiteral("transfer.offer"), &NetworkServer::handleTransferOffer},
        {QStringLiteral("transfer.finish"), &NetworkServer::handleTransferFinish},
        {QStringLiteral("clipboard.exchange"), &NetworkServer::handleClipboard},
        {QStringLiteral("share.text"), &NetworkServer::handleShareText},
        {QStringLiteral("share.outgoing.list"), &NetworkServer::handleOutgoingShareList},
        {QStringLiteral("share.outgoing.ack"), &NetworkServer::handleOutgoingShareAck},
    };
    // Each of these families validates its own operation names so that an
    // unknown member reports the family's error instead of a generic one.
    if (operation.startsWith(QLatin1String("phone.")))
        return &NetworkServer::handlePhoneRequest;
    if (operation.startsWith(QLatin1String("notification.")))
        return &NetworkServer::handleNotificationRequest;
    return handlers.value(operation, nullptr);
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
    const bool request = frame.kind == QLatin1String("request");
    if (!session.helloReceived && request && frame.operation == QLatin1String("pair.begin")) {
        handlePairBegin(socket, frame);
        return;
    }
    if (!session.authenticated) {
        sendError(socket, frame.id, QStringLiteral("UNAUTHORIZED"),
            QStringLiteral("Pairing invitation is unavailable. Create a new one on the desktop."));
        socket->disconnectFromHost();
        return;
    }
    if (session.helloReceived && request) {
        if (const RequestHandler handler = requestHandler(frame.operation)) {
            (this->*handler)(socket, session, frame);
            return;
        }
    }
    if (frame.kind != QLatin1String("hello") || session.helloReceived) {
        sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
            QStringLiteral("Operation is not supported"));
        return;
    }
    handleHello(socket, session, frame);
}

void NetworkServer::handlePairBegin(QSslSocket *socket, const protocol::Envelope &frame)
{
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
}

void NetworkServer::handleHello(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame)
{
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
        {QStringLiteral("capabilities"), QJsonArray{
            QStringLiteral("phone.controls"), QStringLiteral("phone.sync"),
            QStringLiteral("clipboard.exchange"), QStringLiteral("notifications.actions"), QStringLiteral("share.text"),
            QStringLiteral("share.receive"), QStringLiteral("notifications.forward"),
            QStringLiteral("transfer.receive"), QStringLiteral("media.selected"),
            QStringLiteral("media.preview"), QStringLiteral("people.contacts"),
            QStringLiteral("people.calls")}}};
    send(socket, hello);
    emit devicesChanged();
}

void NetworkServer::handleSessionPing(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame)
{
    m_repository->updateLastSeen(session.deviceId);
    respond(socket, frame.id);
}

void NetworkServer::respond(QSslSocket *socket, const QString &requestId,
    const QJsonObject &body)
{
    protocol::Envelope response;
    response.kind = QStringLiteral("response");
    response.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    response.requestId = requestId;
    response.body = body;
    send(socket, response);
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
