#include "NetworkServer.h"
#include "NetworkValidation.h"

#include <QDate>
#include <QJsonArray>
#include <QJsonObject>
#include <QSslSocket>
#include <QUuid>

#include <algorithm>

namespace linkdeck {

namespace {

bool validMediaFileName(const QString &name)
{
    return !name.isEmpty() && name != QLatin1String(".") && name != QLatin1String("..")
        && name.toUtf8().size() <= 240 && !name.contains(QLatin1Char('/'))
        && !name.contains(QLatin1Char('\\'))
        && std::all_of(name.cbegin(), name.cend(), [](QChar ch) { return ch.isPrint(); });
}

bool validMediaMime(const QString &mime)
{
    return (mime.startsWith(QLatin1String("image/")) || mime.startsWith(QLatin1String("video/")))
        && mime.size() <= 80;
}

} // namespace

void NetworkServer::handleMediaCatalogBegin(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame)
{
    if (!session.capabilities.contains(QStringLiteral("media.selected"))) {
        sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
            QStringLiteral("Phone media browsing is unavailable"));
        return;
    }
    session.mediaSnapshotId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    session.mediaUpdates = 0;
    respond(socket, frame.id, {{QStringLiteral("snapshotId"), session.mediaSnapshotId}});
}

void NetworkServer::handleMediaCatalogEnd(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame)
{
    if (session.mediaSnapshotId.isEmpty() || frame.body.value(
            QStringLiteral("snapshotId")).toString() != session.mediaSnapshotId) {
        sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
            QStringLiteral("Unknown media snapshot"));
        return;
    }
    if (!m_repository->finishSelectedMediaSnapshot(session.deviceId, session.mediaSnapshotId)) {
        sendError(socket, frame.id, QStringLiteral("RETRY_LATER"),
            QStringLiteral("Cannot finish media snapshot"));
        return;
    }
    session.mediaSnapshotId.clear();
    respond(socket, frame.id);
    emit selectedMediaChanged();
}

void NetworkServer::handleMediaCatalogClear(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame)
{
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
    respond(socket, frame.id);
}

void NetworkServer::handleMediaCatalogUpsert(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame)
{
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
    const bool validThumbnail = encoded.isEmpty()
        || validation::isBoundedImage(thumbnail, "jpeg", 32768, 320, 320);
    const bool validSize = sizeValue.isDouble() && size >= 0 && size <= 100000000000.0
        && size == double(qint64(size));
    const bool validDate = captureDate.isEmpty()
        || QDate::fromString(captureDate, Qt::ISODate).isValid();
    if (!validation::isCanonicalUuid(assetId) || !validMediaFileName(name)
        || !validMediaMime(mime) || !validSize || !validDate || !validThumbnail) {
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
    respond(socket, frame.id);
    // Inside a snapshot the gallery refreshes every 25 items instead of per item.
    if (session.mediaSnapshotId.isEmpty() || ++session.mediaUpdates % 25 == 0)
        emit selectedMediaChanged();
}

void NetworkServer::handleMediaImportList(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame)
{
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
    respond(socket, frame.id, {{QStringLiteral("requests"), requests}});
}

void NetworkServer::handleMediaImportFail(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame)
{
    if (!session.capabilities.contains(QStringLiteral("media.selected"))) {
        sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
            QStringLiteral("Selected media import is unavailable"));
        return;
    }
    const QString id = frame.body.value(QStringLiteral("id")).toString();
    const QString code = frame.body.value(QStringLiteral("code")).toString();
    if ((code != QLatin1String("NOT_FOUND") && code != QLatin1String("PERMISSION_DENIED"))
        || !m_repository->failQueuedSelectedMediaImport(session.deviceId, id, code)) {
        sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
            QStringLiteral("Unknown selected media import"));
        return;
    }
    respond(socket, frame.id);
    emit selectedMediaChanged();
}

void NetworkServer::handleMediaPreviewList(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame)
{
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
    respond(socket, frame.id, {{QStringLiteral("requests"), requests}});
}

void NetworkServer::handleMediaPreviewFail(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame)
{
    if (!session.capabilities.contains(QStringLiteral("media.selected"))
        || !session.capabilities.contains(QStringLiteral("media.preview"))) {
        sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
            QStringLiteral("Selected media preview is unavailable"));
        return;
    }
    const QString id = frame.body.value(QStringLiteral("id")).toString();
    const QString code = frame.body.value(QStringLiteral("code")).toString();
    const bool knownCode = code == QLatin1String("NOT_FOUND")
        || code == QLatin1String("PERMISSION_DENIED") || code == QLatin1String("SIZE_LIMIT");
    if (!m_preview || m_preview->deviceId != session.deviceId || m_preview->id != id
        || m_preview->state != QLatin1String("queued") || !knownCode) {
        sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
            QStringLiteral("Unknown selected media preview"));
        return;
    }
    m_preview->state = QStringLiteral("failed");
    m_preview->errorCode = code;
    respond(socket, frame.id);
    emit selectedMediaChanged();
}

} // namespace linkdeck
