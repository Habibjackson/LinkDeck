#include "NetworkServer.h"
#include "NetworkValidation.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QSslSocket>
#include <QUrl>

namespace linkdeck {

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
