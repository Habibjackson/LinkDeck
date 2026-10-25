#include "NetworkServer.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkInterface>
#include <QRegularExpression>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslError>
#include <QSslKey>
#include <QSslSocket>
#include <QTimer>
#include <QTimeZone>
#include <QUrl>
#include <QUuid>

#include <openssl/crypto.h>
#include <openssl/rand.h>

namespace linkdeck {

NetworkServer::NetworkServer(DeviceRepository *repository, QObject *parent)
    : QObject(parent), m_repository(repository)
{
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
    for (const Session &session : m_sessions) {
        if (session.deviceId == deviceId && session.authenticated && session.helloReceived)
            return true;
    }
    return false;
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
    m_expiresAt = QDateTime::currentDateTimeUtc().addSecs(120);
    const QJsonObject invitation{
        {QStringLiteral("v"), 1},
        {QStringLiteral("host"), host},
        {QStringLiteral("port"), int(m_server.serverPort())},
        {QStringLiteral("certificateSha256"), m_certificateSha256},
        {QStringLiteral("token"),
            QString::fromLatin1(m_token.toBase64(QByteArray::Base64UrlEncoding
                | QByteArray::OmitTrailingEquals))},
        {QStringLiteral("expiresAt"), m_expiresAt.toString(Qt::ISODateWithMs)},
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
    m_expiresAt = {};
    m_pendingSocket = nullptr;
    m_pendingRequestId.clear();
    m_pendingName.clear();
    m_pendingPlatform.clear();
    emit pendingPairingChanged();
}

bool NetworkServer::approvePairing(const QString &requestId)
{
    if (!m_pendingSocket || requestId != m_pendingRequestId
        || QDateTime::currentDateTimeUtc() >= m_expiresAt) {
        return false;
    }
    QSslSocket *socket = m_pendingSocket;
    Session &session = m_sessions[socket];
    const QString deviceId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!m_repository->addDevice({deviceId, m_pendingName, m_pendingPlatform,
            session.fingerprint, {}})) {
        sendError(socket, requestId, QStringLiteral("CONFLICT"),
            QStringLiteral("Cannot save trusted device"));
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

void NetworkServer::onConnectionAvailable()
{
    while (m_server.hasPendingConnections()) {
        auto *socket = qobject_cast<QSslSocket *>(m_server.nextPendingConnection());
        if (!socket)
            continue;
        if (m_sessions.size() >= 16 || socket->peerCertificate().isNull()) {
            socket->abort();
            socket->deleteLater();
            continue;
        }
        Session session;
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
        connect(socket, &QSslSocket::disconnected, this, [this, socket]() {
            const QString deviceId = m_sessions.value(socket).deviceId;
            if (m_pendingSocket == socket)
                clearInvitation();
            m_sessions.remove(socket);
            if (!deviceId.isEmpty())
                emit devicesChanged();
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
        QVector<protocol::Envelope> frames;
        QString error;
        if (!it->decoder.feed(socket->read(64 * 1024), &frames, &error)) {
            socket->abort();
            return;
        }
        for (const protocol::Envelope &frame : frames) {
            if (!m_sessions.contains(socket))
                return;
            handleFrame(socket, frame);
            if (socket->state() == QAbstractSocket::UnconnectedState)
                return;
        }
    }
}

void NetworkServer::handleFrame(QSslSocket *socket, const protocol::Envelope &frame)
{
    auto it = m_sessions.find(socket);
    if (it == m_sessions.end())
        return;
    Session &session = it.value();
    if (frame.major != 1 || frame.minor > 0) {
        sendError(socket, frame.id, QStringLiteral("UNSUPPORTED_VERSION"),
            QStringLiteral("No compatible protocol version"));
        socket->disconnectFromHost();
        return;
    }
    if (!session.authenticated) {
        if (frame.kind != QLatin1String("request")
            || frame.operation != QLatin1String("pair.begin") || m_token.size() != 16
            || m_pendingSocket || QDateTime::currentDateTimeUtc() >= m_expiresAt) {
            sendError(socket, frame.id, QStringLiteral("UNAUTHORIZED"),
                QStringLiteral("Pairing invitation is unavailable"));
            socket->disconnectFromHost();
            return;
        }
        const QString encodedToken = frame.body.value(QStringLiteral("token")).toString();
        const QByteArray submitted = QByteArray::fromBase64(encodedToken.toLatin1(),
            QByteArray::Base64UrlEncoding | QByteArray::AbortOnBase64DecodingErrors);
        const QString name = frame.body.value(QStringLiteral("name")).toString();
        const QString platform = frame.body.value(QStringLiteral("platform")).toString();
        if (submitted.size() != 16 || CRYPTO_memcmp(submitted.constData(),
                m_token.constData(), 16) != 0 || name.isEmpty() || name.size() > 80
            || (platform != QLatin1String("android") && platform != QLatin1String("ios"))) {
            sendError(socket, frame.id, QStringLiteral("UNAUTHORIZED"),
                QStringLiteral("Invalid pairing invitation"));
            socket->disconnectFromHost();
            return;
        }
        m_pendingSocket = socket;
        m_pendingRequestId = frame.id;
        m_pendingName = name;
        m_pendingPlatform = platform;
        emit pendingPairingChanged();
        QTimer::singleShot(120000, socket, [this, socket]() {
            if (m_pendingSocket == socket) {
                sendError(socket, m_pendingRequestId, QStringLiteral("RETRY_LATER"),
                    QStringLiteral("Pairing approval expired"));
                clearInvitation();
                socket->disconnectFromHost();
            }
        });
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
            const QString packageName = frame.body.value(QStringLiteral("packageName")).toString();
            const QString app = frame.body.value(QStringLiteral("app")).toString();
            const QString title = frame.body.value(QStringLiteral("title")).toString();
            const QString body = frame.body.value(QStringLiteral("body")).toString();
            const QJsonValue timeValue = frame.body.value(QStringLiteral("postedAtMs"));
            const double postedAtMs = timeValue.toDouble(-1);
            const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
            static const QRegularExpression packagePattern(
                QStringLiteral("^[A-Za-z0-9_.]{1,256}$"));
            if (!packagePattern.match(packageName).hasMatch() || app.isEmpty()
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
                sourceKey, packageName, app, title, body, postedAt, {}});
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
                    emit notificationArrived(app);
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
        {QStringLiteral("capabilities"), QJsonArray{QStringLiteral("share.text"),
            QStringLiteral("notifications.forward")}}};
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
