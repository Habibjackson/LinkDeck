#include "NetworkServer.h"
#include "NetworkValidation.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QSslSocket>
#include <QTimeZone>
#include <QUuid>

namespace linkdeck {

namespace {

// Up to three actions, each with a unique UUID token, a label and a reply flag.
bool validActions(const QJsonValue &actionValue)
{
    const QJsonArray actions = actionValue.toArray();
    bool valid = actionValue.isUndefined() || (actionValue.isArray() && actions.size() <= 3);
    QSet<QString> actionIds;
    for (const auto &value : actions) {
        const auto action = value.toObject();
        const auto id = action.value(QStringLiteral("id")).toString();
        const auto label = action.value(QStringLiteral("label")).toString();
        valid &= value.isObject() && !QUuid(id).isNull() && !actionIds.contains(id)
            && !label.trimmed().isEmpty() && label.size() <= 80
            && action.value(QStringLiteral("reply")).isBool();
        actionIds.insert(id);
    }
    return valid;
}

bool validPackageName(const QString &packageName)
{
    static const QRegularExpression packagePattern(QStringLiteral("^[A-Za-z0-9_.]{1,256}$"));
    return packagePattern.match(packageName).hasMatch();
}

} // namespace

void NetworkServer::handleNotificationRequest(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame)
{
    if (!session.capabilities.contains(QStringLiteral("notifications.forward"))) {
        sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
            QStringLiteral("Notification forwarding is unavailable"));
        return;
    }
    if (frame.operation == QLatin1String("notification.snapshot.begin")) {
        session.snapshotOpen = true;
        session.snapshotId = frame.id;
        session.snapshotKeys.clear();
        respond(socket, frame.id, {{QStringLiteral("snapshotId"), frame.id}});
        return;
    }
    if (frame.operation == QLatin1String("notification.snapshot.end")) {
        handleNotificationSnapshotEnd(socket, session, frame);
        return;
    }
    const QString sourceKey = frame.body.value(QStringLiteral("sourceKey")).toString();
    if (sourceKey.isEmpty() || sourceKey.size() > 512) {
        sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
            QStringLiteral("Invalid notification key"));
        return;
    }
    if (frame.operation == QLatin1String("notification.remove")) {
        handleNotificationRemove(socket, session, frame, sourceKey);
        return;
    }
    if (frame.operation == QLatin1String("notification.upsert")) {
        handleNotificationUpsert(socket, session, frame, sourceKey);
        return;
    }
    sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
        QStringLiteral("Notification operation is unavailable"));
}

void NetworkServer::handleNotificationSnapshotEnd(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame)
{
    if (!session.snapshotOpen || frame.body.value(QStringLiteral("snapshotId"))
            .toString() != session.snapshotId) {
        sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
            QStringLiteral("No matching notification snapshot"));
        return;
    }
    if (!m_repository->removeNotificationsExcept(session.deviceId, session.snapshotKeys)) {
        sendError(socket, frame.id, QStringLiteral("RETRY_LATER"),
            QStringLiteral("Cannot reconcile notifications"));
        return;
    }
    session.snapshotOpen = false;
    session.snapshotId.clear();
    session.snapshotKeys.clear();
    respond(socket, frame.id);
    emit notificationsChanged();
}

void NetworkServer::handleNotificationRemove(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame, const QString &sourceKey)
{
    const auto changed = m_repository->removeNotification(session.deviceId, sourceKey);
    if (changed == NotificationWriteResult::Error) {
        sendError(socket, frame.id, QStringLiteral("RETRY_LATER"),
            QStringLiteral("Cannot update notification"));
        return;
    }
    session.snapshotKeys.remove(sourceKey);
    respond(socket, frame.id);
    if (changed == NotificationWriteResult::Changed)
        emit notificationsChanged();
}

void NetworkServer::handleNotificationUpsert(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame, const QString &sourceKey)
{
    const auto actionValue = frame.body.value(QStringLiteral("actions"));
    const QString actionsJson = QString::fromUtf8(
        QJsonDocument(actionValue.toArray()).toJson(QJsonDocument::Compact));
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
        validIcon = validation::isBoundedImage(appIcon, "png", 16384, 96, 96);
    }
    const QJsonValue timeValue = frame.body.value(QStringLiteral("postedAtMs"));
    const double postedAtMs = timeValue.toDouble(-1);
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    // Accept whole-millisecond times from 2000 until one day ahead of this clock.
    const bool validTime = timeValue.isDouble() && postedAtMs >= 946684800000.0
        && postedAtMs <= double(nowMs) + 86400000.0
        && postedAtMs == double(qint64(postedAtMs));
    const bool snapshotFull = session.snapshotOpen && session.snapshotKeys.size() >= 512
        && !session.snapshotKeys.contains(sourceKey);
    if (!validActions(actionValue) || actionsJson.size() > 4096 || !validIcon
        || !validPackageName(packageName) || app.isEmpty() || app.size() > 120
        || title.size() > 512 || body.size() > 2048 || !validTime || snapshotFull) {
        sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
            QStringLiteral("Invalid notification fields"));
        return;
    }
    const QString postedAt = QDateTime::fromMSecsSinceEpoch(qint64(postedAtMs),
        QTimeZone::UTC).toString(Qt::ISODateWithMs);
    bool newContent = false;
    const auto changed = m_repository->upsertNotification({session.deviceId,
        sourceKey, packageName, app, title, body, postedAt, {}, appIcon, actionsJson}, &newContent);
    if (changed == NotificationWriteResult::Error) {
        sendError(socket, frame.id, QStringLiteral("RETRY_LATER"),
            QStringLiteral("Cannot save notification"));
        return;
    }
    if (session.snapshotOpen)
        session.snapshotKeys.insert(sourceKey);
    respond(socket, frame.id);
    if (changed == NotificationWriteResult::Changed) {
        emit notificationsChanged();
        // A reconnect snapshot replays existing notifications, so it stays silent.
        if (!session.snapshotOpen && newContent && !m_repository->mutedNotificationApps().contains(packageName))
            emit notificationArrived(app, title, body, appIcon);
    }
}

} // namespace linkdeck
