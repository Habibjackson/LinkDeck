#include "NetworkServer.h"

#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QSslSocket>
#include <QStandardPaths>
#include <QTimer>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace linkdeck {

namespace {

// Opens the queued file without following a final symlink and confirms the
// descriptor still refers to the file that was queued. Returns -1 otherwise.
int openUnchangedSource(const OutgoingFile &file)
{
    const QByteArray sourcePath = QFile::encodeName(file.path);
    const int descriptor = ::open(sourcePath.constData(),
        O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (descriptor < 0)
        return -1;
    struct stat openedInfo {};
    const QString openedPath
        = QFileInfo(QStringLiteral("/proc/self/fd/%1").arg(descriptor)).symLinkTarget();
    const bool unchanged = ::fstat(descriptor, &openedInfo) == 0
        && S_ISREG(openedInfo.st_mode) && openedInfo.st_size == file.size
        && qint64(openedInfo.st_mtim.tv_sec) * 1000
            + openedInfo.st_mtim.tv_nsec / 1000000 == file.modifiedMs
        && openedPath == file.path;
    if (!unchanged) {
        ::close(descriptor);
        return -1;
    }
    return descriptor;
}

} // namespace

void NetworkServer::handleOutgoingFileList(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame)
{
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
    respond(socket, frame.id, {{QStringLiteral("items"), items}});
}

void NetworkServer::handleOutgoingFileGet(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame)
{
    if (!session.capabilities.contains(QStringLiteral("transfer.receive"))) {
        sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
            QStringLiteral("This device cannot receive files"));
        return;
    }
    const QString fileId = frame.body.value(QStringLiteral("fileId")).toString();
    const auto file = m_repository->outgoingFile(session.deviceId, fileId);
    const QJsonValue offsetValue = frame.body.value(QStringLiteral("offset"));
    const double offsetNumber = offsetValue.toDouble(-1);
    if (!file || !offsetValue.isDouble() || offsetNumber < 0
        || offsetNumber > double(file->size)
        || offsetNumber != double(qint64(offsetNumber)) || session.outgoingSource) {
        sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
            QStringLiteral("Unknown file or invalid resume offset"));
        return;
    }
    int activeSenders = 0;
    for (const Session &active : std::as_const(m_sessions)) {
        if (active.outgoingSource)
            ++activeSenders;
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
    const int descriptor = openUnchangedSource(*file);
    if (descriptor < 0) {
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
    if (source->size() != file->size || !source->seek(qint64(offsetNumber))) {
        sendError(socket, frame.id, QStringLiteral("RETRY_LATER"),
            QStringLiteral("Cannot read desktop source"));
        return;
    }
    session.outgoingSource = source;
    session.outgoingFileId = fileId;
    session.outgoingRemaining = file->size - qint64(offsetNumber);
    respond(socket, frame.id, {{QStringLiteral("fileId"), fileId},
        {QStringLiteral("offset"), offsetNumber},
        {QStringLiteral("size"), double(file->size)},
        {QStringLiteral("sha256"), file->sha256}});
    QTimer::singleShot(0, this, [this, socket]() { pumpOutgoingFile(socket); });
}

void NetworkServer::handleOutgoingFileAck(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame)
{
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
    respond(socket, frame.id);
    emit outgoingFilesChanged();
}

bool NetworkServer::offerAllowed(const Session &session, const FileOffer &offer,
    double declaredSize, const QDate &captureDate) const
{
    if (!SafeFileReceiver::validOffer(offer) || declaredSize != double(offer.size))
        return false;
    // One offer per connection.
    if (!session.transferOffer.id.isEmpty())
        return false;
    const bool photo = offer.purpose == QLatin1String("photo");
    const bool preview = offer.purpose == QLatin1String("preview");
    if (photo && (!captureDate.isValid() || captureDate.year() < 2000
            || captureDate > QDate::currentDate().addDays(1)))
        return false;
    if (preview) {
        // A preview must answer the single request this desktop queued.
        return !offer.assetId.isEmpty()
            && session.capabilities.contains(QStringLiteral("media.preview"))
            && offer.size <= 64 * 1024 * 1024
            && m_preview && m_preview->deviceId == session.deviceId
            && m_preview->id == offer.id && m_preview->assetId == offer.assetId
            && m_preview->state == QLatin1String("queued")
            && m_repository->hasSelectedMedia(session.deviceId, offer.assetId);
    }
    // An asset-bound offer must be a photo this desktop asked to import.
    if (!offer.assetId.isEmpty())
        return photo && m_repository->isSelectedMediaImportRequested(session.deviceId,
            offer.id, offer.assetId);
    return true;
}

QString NetworkServer::automaticDestination(const FileOffer &offer,
    const QDate &captureDate) const
{
    if (offer.purpose == QLatin1String("preview"))
        return m_previewDirectory.path();
    QString pictures = m_selectedPhotoRoot.isEmpty()
        ? QStandardPaths::writableLocation(QStandardPaths::PicturesLocation)
        : m_selectedPhotoRoot;
    if (pictures.isEmpty())
        pictures = QDir::homePath() + QStringLiteral("/Pictures");
    return QDir(pictures).filePath(QStringLiteral("LinkDeck/%1/%2").arg(
        captureDate.toString(QStringLiteral("yyyy")),
        captureDate.toString(QStringLiteral("MM"))));
}

void NetworkServer::handleTransferOffer(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame)
{
    if (!session.capabilities.contains(QStringLiteral("transfer.send"))) {
        sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
            QStringLiteral("This device cannot send files"));
        return;
    }
    const QString transferId = frame.body.value(QStringLiteral("transferId")).toString();
    const QJsonValue sizeValue = frame.body.value(QStringLiteral("size"));
    const double size = sizeValue.toDouble(-1);
    const FileOffer offer{transferId,
        frame.body.value(QStringLiteral("fileName")).toString(),
        sizeValue.isDouble() && size >= 0 && size <= 100000000000.0 ? qint64(size) : -1,
        frame.body.value(QStringLiteral("sha256")).toString(), session.deviceId,
        frame.body.value(QStringLiteral("purpose")).toString(QStringLiteral("file")),
        frame.body.value(QStringLiteral("captureDate")).toString(),
        frame.body.value(QStringLiteral("assetId")).toString()};
    const QDate captureDate = QDate::fromString(offer.captureDate, QStringLiteral("yyyy-MM-dd"));
    if (!offerAllowed(session, offer, size, captureDate)) {
        sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
            QStringLiteral("Invalid file offer"));
        return;
    }
    const bool photo = offer.purpose == QLatin1String("photo");
    const bool preview = offer.purpose == QLatin1String("preview");
    if (photo && m_repository->hasImportedHash(offer.sha256)) {
        if (!offer.assetId.isEmpty()) {
            m_repository->updateSelectedMediaImport(session.deviceId, offer.id,
                QStringLiteral("failed"), QStringLiteral("CONFLICT"));
            emit selectedMediaChanged();
        }
        sendError(socket, frame.id, QStringLiteral("CONFLICT"),
            QStringLiteral("This photo was already imported"));
        return;
    }
    int activeCount = 0;
    for (const Session &active : std::as_const(m_sessions)) {
        if (active.transferAwaitingApproval || active.transferReceiving)
            ++activeCount;
    }
    if (activeCount >= 2 || m_pendingTransfers.contains(offer.id)) {
        sendError(socket, frame.id, QStringLiteral("BUSY"),
            QStringLiteral("Too many incoming file offers"));
        return;
    }
    for (const Session &active : std::as_const(m_sessions)) {
        if (active.transferOffer.id == offer.id) {
            sendError(socket, frame.id, QStringLiteral("CONFLICT"),
                QStringLiteral("Transfer ID is already in use"));
            return;
        }
    }
    // Previews stay out of the transfer history.
    const TransferOfferResult recorded = preview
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
    // Asset-bound offers answer a request made on this desktop, so they need
    // no second approval.
    if (offer.assetId.isEmpty())
        return;
    if (approveTransfer(offer.id, automaticDestination(offer, captureDate))) {
        if (preview)
            m_preview->state = QStringLiteral("processing");
        else
            m_repository->updateSelectedMediaImport(session.deviceId, offer.id,
                QStringLiteral("processing"));
        emit selectedMediaChanged();
    }
}

void NetworkServer::failVerifiedTransfer(Session &session, const QString &code)
{
    const FileOffer &offer = session.transferOffer;
    if (offer.purpose == QLatin1String("preview")) {
        if (m_preview && m_preview->id == offer.id) {
            m_preview->state = QStringLiteral("failed");
            m_preview->errorCode = code;
            emit selectedMediaChanged();
        }
    } else {
        m_repository->updateTransfer(offer.id, session.receiver->confirmedBytes(),
            QStringLiteral("failed"), {}, code);
    }
    if (offer.purpose == QLatin1String("photo") && !offer.assetId.isEmpty()) {
        m_repository->updateSelectedMediaImport(session.deviceId, offer.id,
            QStringLiteral("failed"), code);
        emit selectedMediaChanged();
    }
    session.transferReceiving = false;
}

void NetworkServer::handleTransferFinish(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame)
{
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
        if (code == QLatin1String("HASH_MISMATCH"))
            failVerifiedTransfer(session, code);
        sendError(socket, frame.id, code,
            QStringLiteral("Incoming file failed verification"));
        socket->disconnectFromHost();
        return;
    }
    const FileOffer &offer = session.transferOffer;
    respond(socket, frame.id,
        {{QStringLiteral("savedName"), QFileInfo(*published).fileName()}});
    if (offer.purpose == QLatin1String("preview")) {
        if (m_preview && m_preview->id == offer.id) {
            m_preview->state = QStringLiteral("completed");
            m_preview->path = *published;
            m_preview->errorCode.clear();
            emit selectedMediaChanged();
        } else {
            QFile::remove(*published);
        }
    } else {
        m_repository->updateTransfer(offer.id, offer.size, QStringLiteral("completed"),
            *published);
    }
    if (offer.purpose == QLatin1String("photo")) {
        m_repository->recordImport({session.deviceId,
            offer.assetId.isEmpty() ? offer.id : offer.assetId,
            offer.sha256, *published, {}});
        if (!offer.assetId.isEmpty()) {
            m_repository->updateSelectedMediaImport(session.deviceId, offer.id,
                QStringLiteral("completed"));
            emit selectedMediaChanged();
        }
        m_photoHashesInProgress.remove(offer.sha256);
        session.photoHashReserved = false;
        emit importsChanged();
    }
    session.transferReceiving = false;
    session.receiver.clear();
    emit transfersChanged();
    socket->disconnectFromHost();
}

} // namespace linkdeck
