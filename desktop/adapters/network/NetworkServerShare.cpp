#include "NetworkServer.h"
#include "NetworkValidation.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QSslSocket>
#include <QUrl>
#include <utility>

namespace linkdeck {

// Live clipboard data never enters the persistent text-sharing queues.
QVariantMap NetworkServer::clipboardExchange(const QString &deviceId, const QString &token,
    const QString &action, const QString &text)
{
    if (token.isEmpty() || token.size() > 64 || deviceId.isEmpty() || text.toUtf8().size() > 16384)
        return {};
    if (action == QLatin1String("start")) {
        bool paired = false;
        for (const auto &device : m_repository->devices())
            if (device.id == deviceId) paired = true;
        if (!paired || !text.isEmpty()) return {};
        m_clipboard = {};
        m_clipboard.deviceId = deviceId;
        m_clipboard.token = token;
        m_clipboard.expiry.setRemainingTime(300000);
    } else {
        if (m_clipboard.token != token || m_clipboard.deviceId != deviceId) return {};
        if (action == QLatin1String("stop") || m_clipboard.expired()) {
            m_clipboard = {};
            return {};
        }
        if (action != QLatin1String("poll")) return {};
    }
    m_clipboard.desktopLease.setRemainingTime(6000);
    if (m_clipboard.phone && !text.isEmpty()) {
        m_clipboard.toDesktop.clear();
        m_clipboard.toPhone = text;
    }
    return {{QStringLiteral("active"), true}, {QStringLiteral("connected"), m_clipboard.phone != nullptr},
        {QStringLiteral("text"), std::exchange(m_clipboard.toDesktop, QString())}};
}

void NetworkServer::handleClipboard(QSslSocket *socket, Session &session, const protocol::Envelope &frame)
{
    if (!session.capabilities.contains(QStringLiteral("clipboard.exchange"))
        || m_clipboard.deviceId != session.deviceId || m_clipboard.expired()
        || (!session.clipboardToken.isEmpty() && session.clipboardToken != m_clipboard.token)
        || (m_clipboard.phone && m_clipboard.phone != socket)) {
        sendError(socket, frame.id, QStringLiteral("PERMISSION_DENIED"), QStringLiteral("Clipboard sync is off"));
        return;
    }
    const auto value = frame.body.value(QStringLiteral("text"));
    if (!value.isUndefined() && (!m_clipboard.phone || !value.isString()
            || value.toString().isEmpty() || value.toString().toUtf8().size() > 16384)) {
        sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"), QStringLiteral("Invalid clipboard update"));
        return;
    }
    session.clipboardToken = m_clipboard.token;
    m_clipboard.phone = socket;
    m_clipboard.phoneLease.setRemainingTime(6000);
    if (!value.isUndefined()) {
        m_clipboard.toPhone.clear();
        m_clipboard.toDesktop = value.toString();
    }
    respond(socket, frame.id, {{QStringLiteral("text"), std::exchange(m_clipboard.toPhone, QString())}});
}

void NetworkServer::handleShareText(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame)
{
    const QString kind = frame.body.value(QStringLiteral("contentType")).toString();
    const QString value = frame.body.value(QStringLiteral("text")).toString();
    const QUrl url(value);
    const bool isUrl = kind == QLatin1String("url");
    const bool webUrl = url.isValid() && (url.scheme() == QLatin1String("https")
        || url.scheme() == QLatin1String("http"));
    if ((kind != QLatin1String("text") && !isUrl) || value.isEmpty()
        || value.toUtf8().size() > 16384 || (isUrl && !webUrl)) {
        sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
            QStringLiteral("Invalid shared content"));
        return;
    }
    if (!m_repository->recordSharedText({frame.id, session.deviceId, kind, value, {}})) {
        sendError(socket, frame.id, QStringLiteral("RETRY_LATER"),
            QStringLiteral("Cannot save shared content"));
        return;
    }
    respond(socket, frame.id, {{QStringLiteral("itemId"), frame.id}});
    emit sharedItemsChanged();
}

void NetworkServer::handleOutgoingShareList(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame)
{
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
    respond(socket, frame.id, {{QStringLiteral("items"), items}});
}

void NetworkServer::handleOutgoingShareAck(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame)
{
    if (!session.capabilities.contains(QStringLiteral("share.receive"))) {
        sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
            QStringLiteral("This device cannot receive shares"));
        return;
    }
    const QString itemId = frame.body.value(QStringLiteral("itemId")).toString();
    if (!validation::isCanonicalUuid(itemId)) {
        sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
            QStringLiteral("Invalid shared item ID"));
        return;
    }
    if (!m_repository->acknowledgeOutgoingShare(session.deviceId, itemId)) {
        sendError(socket, frame.id, QStringLiteral("NOT_FOUND"),
            QStringLiteral("Shared item is unavailable"));
        return;
    }
    respond(socket, frame.id);
    emit outgoingSharesChanged();
}

} // namespace linkdeck
