#include "NetworkServer.h"
#include "NetworkValidation.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QSslSocket>
#include <QStringList>
#include <QUuid>

namespace linkdeck {

namespace {

// Copies the wallpaper fields into status. Returns false when they are invalid.
bool readWallpaper(const QJsonObject &body, QJsonObject *status)
{
    const auto wallpaperState = body.value(QStringLiteral("wallpaperState"));
    if (wallpaperState.isUndefined())
        return true;
    const QString state = wallpaperState.toString();
    const auto encoded = body.value(QStringLiteral("wallpaperJpeg"));
    bool valid = wallpaperState.isString() && QStringList{QStringLiteral("off"),
        QStringLiteral("permission"), QStringLiteral("ready"), QStringLiteral("live"),
        QStringLiteral("unavailable")}.contains(state);
    valid &= encoded.isString() && encoded.toString().size() <= 32768;
    QString url;
    if (state == QLatin1String("ready") && valid) {
        const QByteArray jpeg = QByteArray::fromBase64(encoded.toString().toLatin1(),
            QByteArray::AbortOnBase64DecodingErrors);
        valid = validation::isBoundedImage(jpeg, "jpeg", 24576, 256, 512);
        if (valid)
            url = QStringLiteral("data:image/jpeg;base64,") + QString::fromLatin1(jpeg.toBase64());
    } else {
        valid &= encoded.toString().isEmpty();
    }
    status->insert(QStringLiteral("wallpaperState"), state);
    status->insert(QStringLiteral("wallpaperUrl"), url);
    return valid;
}

// Validates a phone.status body and copies the accepted fields into status.
bool readPhoneStatus(const QJsonObject &body, QJsonObject *status)
{
    const QStringList flags{QStringLiteral("dnd"), QStringLiteral("dndOwned"),
        QStringLiteral("policyAccess"), QStringLiteral("mediaEnabled"),
        QStringLiteral("mediaAccess"), QStringLiteral("mediaActive"),
        QStringLiteral("mediaPlaying"), QStringLiteral("ringing")};
    bool valid = true;
    for (const QString &key : flags) {
        valid &= body.value(key).isBool();
        status->insert(key, body.value(key));
    }
    const auto battery = body.value(QStringLiteral("battery"));
    const QString sound = body.value(QStringLiteral("sound")).toString();
    valid &= battery.isDouble() && battery.toDouble() == battery.toInt(-2)
        && battery.toInt(-2) >= -1 && battery.toInt(-2) <= 100;
    valid &= QStringList{QStringLiteral("normal"), QStringLiteral("vibrate"),
        QStringLiteral("silent")}.contains(sound);
    status->insert(QStringLiteral("battery"), battery);
    status->insert(QStringLiteral("sound"), sound);
    for (const QString &key : {QStringLiteral("mediaTitle"), QStringLiteral("mediaArtist")}) {
        const auto text = body.value(key);
        valid &= text.isString() && text.toString().size() <= 160;
        status->insert(key, text);
    }
    const auto syncing = body.value(QStringLiteral("syncing"));
    if (!syncing.isUndefined()) {
        valid &= syncing.isBool();
        status->insert(QStringLiteral("syncing"), syncing);
    }
    const auto syncError = body.value(QStringLiteral("syncError"));
    if (!syncError.isUndefined()) {
        valid &= syncError.isString() && syncError.toString().size() <= 200;
        status->insert(QStringLiteral("syncError"), syncError);
    }
    const auto syncVersion = body.value(QStringLiteral("syncVersion"));
    if (!syncVersion.isUndefined()) {
        valid &= syncVersion.isString() && (syncVersion.toString().isEmpty()
            || !QUuid(syncVersion.toString()).isNull());
        status->insert(QStringLiteral("syncVersion"), syncVersion);
    }
    return readWallpaper(body, status) && valid;
}

} // namespace

void NetworkServer::handlePhoneRequest(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame)
{
    if (!session.capabilities.contains(QStringLiteral("phone.controls"))) {
        sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
            QStringLiteral("Phone controls unavailable"));
        return;
    }
    QJsonObject body;
    if (frame.operation == QLatin1String("phone.status")) {
        if (!handlePhoneStatus(socket, session, frame, &body))
            return;
    } else if (frame.operation == QLatin1String("phone.control.result")) {
        if (!handlePhoneControlResult(socket, session, frame))
            return;
    } else {
        sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
            QStringLiteral("Unknown phone operation"));
        return;
    }
    respond(socket, frame.id, body);
    emit devicesChanged();
}

bool NetworkServer::handlePhoneStatus(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame, QJsonObject *responseBody)
{
    QJsonObject status;
    if (!readPhoneStatus(frame.body, &status)) {
        sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
            QStringLiteral("Invalid phone state"));
        return false;
    }
    if (!m_repository->savePhoneStatus(session.deviceId, status.toVariantMap())) {
        sendError(socket, frame.id, QStringLiteral("RETRY_LATER"),
            QStringLiteral("Cannot save phone state"));
        return false;
    }
    session.lastPhoneStatus = m_clock.elapsed();
    m_repository->updateLastSeen(session.deviceId);
    // A queued control is handed to the phone once, with its next status report.
    QJsonArray commands;
    auto command = m_phoneCommands.find(session.deviceId);
    if (command != m_phoneCommands.end() && !command->delivered
        && m_clock.elapsed() - command->createdAt <= 15000) {
        commands.append(QJsonObject{{QStringLiteral("id"), command->id},
            {QStringLiteral("action"), command->action},
            {QStringLiteral("value"), command->value}});
        command->delivered = true;
    }
    responseBody->insert(QStringLiteral("commands"), commands);
    return true;
}

bool NetworkServer::handlePhoneControlResult(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame)
{
    const auto command = m_phoneCommands.constFind(session.deviceId);
    const auto error = frame.body.value(QStringLiteral("error"));
    if (command == m_phoneCommands.cend() || !command->delivered
        || command->id != frame.body.value(QStringLiteral("id")).toString()
        || !error.isString() || error.toString().size() > 200) {
        sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
            QStringLiteral("Unknown phone control"));
        return false;
    }
    m_phoneControlErrors[session.deviceId] = error.toString();
    m_phoneCommands.remove(session.deviceId);
    return true;
}

} // namespace linkdeck
