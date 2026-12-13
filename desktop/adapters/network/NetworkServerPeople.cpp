#include "NetworkServer.h"
#include "NetworkValidation.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSslSocket>
#include <QUuid>

#include <optional>

namespace linkdeck {

namespace {

// Android row identifiers are decimal numbers.
bool validRowId(const QString &id)
{
    static const QRegularExpression numericId(QStringLiteral("^[0-9]{1,20}$"));
    return numericId.match(id).hasMatch();
}

struct ParsedContact {
    PhoneContact contact;
    QString error;
};

// Returns the contact, or the reason the item was rejected.
ParsedContact parseContact(const QString &deviceId, const QJsonValue &value)
{
    const QJsonObject item = value.toObject();
    const QString id = item.value(QStringLiteral("id")).toString();
    const QString name = item.value(QStringLiteral("name")).toString();
    const QJsonValue numbersValue = item.value(QStringLiteral("numbers"));
    if (!value.isObject() || !validRowId(id) || name.isEmpty() || name.size() > 256
        || name.toUtf8().size() > 1024 || !numbersValue.isArray()
        || numbersValue.toArray().size() > 10)
        return {{}, QStringLiteral("Invalid contact")};
    QStringList numbers;
    for (const QJsonValue &number : numbersValue.toArray()) {
        if (!number.isString() || number.toString().isEmpty() || number.toString().size() > 64)
            return {{}, QStringLiteral("Invalid phone number")};
        numbers.append(number.toString());
    }
    const auto photoValue = item.value(QStringLiteral("photoPng"));
    const QString encodedPhoto = photoValue.toString();
    QByteArray photo;
    bool validPhoto = photoValue.isUndefined() || (photoValue.isString() && encodedPhoto.isEmpty());
    if (photoValue.isString() && !encodedPhoto.isEmpty() && encodedPhoto.size() <= 43692) {
        photo = QByteArray::fromBase64(encodedPhoto.toLatin1(),
            QByteArray::AbortOnBase64DecodingErrors);
        validPhoto = validation::isBoundedImage(photo, "png", 32768, 192, 192);
    }
    if (!validPhoto)
        return {{}, QStringLiteral("Invalid contact photo")};
    return {{deviceId, id, name, numbers, photo}, {}};
}

std::optional<RecentPhoneCall> parseCall(const QString &deviceId, const QJsonValue &value)
{
    const QJsonObject item = value.toObject();
    const QString id = item.value(QStringLiteral("id")).toString();
    const QString name = item.value(QStringLiteral("name")).toString();
    const QString number = item.value(QStringLiteral("number")).toString();
    const QString type = item.value(QStringLiteral("type")).toString();
    const QJsonValue atValue = item.value(QStringLiteral("atMs"));
    const double atMs = atValue.toDouble(-1);
    const bool knownType = type == QLatin1String("incoming") || type == QLatin1String("outgoing")
        || type == QLatin1String("missed") || type == QLatin1String("other");
    if (!value.isObject() || !validRowId(id) || name.size() > 256 || number.size() > 64
        || !knownType || !atValue.isDouble() || atMs < 0 || atMs > 9007199254740991.0
        || atMs != double(qint64(atMs)))
        return std::nullopt;
    return RecentPhoneCall{deviceId, id, name, number, type, qint64(atMs)};
}

} // namespace

void NetworkServer::handleContactsBegin(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame)
{
    if (!session.capabilities.contains(QStringLiteral("people.contacts"))) {
        sendError(socket, frame.id, QStringLiteral("CAPABILITY_UNAVAILABLE"),
            QStringLiteral("Phone contacts are unavailable"));
        return;
    }
    session.contactsSnapshotId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    respond(socket, frame.id, {{QStringLiteral("snapshotId"), session.contactsSnapshotId}});
}

void NetworkServer::handleContactsBatch(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame)
{
    const QJsonValue itemsValue = frame.body.value(QStringLiteral("items"));
    if (session.contactsSnapshotId.isEmpty() || frame.body.value(
            QStringLiteral("snapshotId")).toString() != session.contactsSnapshotId
        || !itemsValue.isArray() || itemsValue.toArray().size() > 20) {
        sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
            QStringLiteral("Invalid contact batch"));
        return;
    }
    QList<PhoneContact> contacts;
    for (const QJsonValue &value : itemsValue.toArray()) {
        const ParsedContact parsed = parseContact(session.deviceId, value);
        if (!parsed.error.isEmpty()) {
            sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"), parsed.error);
            return;
        }
        contacts.append(parsed.contact);
    }
    if (!m_repository->upsertPhoneContacts(session.deviceId, session.contactsSnapshotId,
            contacts)) {
        sendError(socket, frame.id, QStringLiteral("RETRY_LATER"),
            QStringLiteral("Cannot save contacts"));
        return;
    }
    respond(socket, frame.id);
}

void NetworkServer::handleContactsEnd(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame)
{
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
    respond(socket, frame.id);
    emit phonePeopleChanged();
}

void NetworkServer::handleContactsClear(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame)
{
    if (!session.capabilities.contains(QStringLiteral("people.contacts"))
        || !m_repository->clearPhoneContacts(session.deviceId)) {
        sendError(socket, frame.id, QStringLiteral("RETRY_LATER"),
            QStringLiteral("Cannot clear contacts"));
        return;
    }
    session.contactsSnapshotId.clear();
    respond(socket, frame.id);
    emit phonePeopleChanged();
}

void NetworkServer::handleCallsReplace(QSslSocket *socket, Session &session,
    const protocol::Envelope &frame)
{
    const QJsonValue itemsValue = frame.body.value(QStringLiteral("items"));
    if (!session.capabilities.contains(QStringLiteral("people.calls"))
        || !itemsValue.isArray() || itemsValue.toArray().size() > 100) {
        sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
            QStringLiteral("Invalid recent calls"));
        return;
    }
    QList<RecentPhoneCall> calls;
    for (const QJsonValue &value : itemsValue.toArray()) {
        const auto call = parseCall(session.deviceId, value);
        if (!call) {
            sendError(socket, frame.id, QStringLiteral("INVALID_REQUEST"),
                QStringLiteral("Invalid call record"));
            return;
        }
        calls.append(*call);
    }
    if (!m_repository->replaceRecentPhoneCalls(session.deviceId, calls)) {
        sendError(socket, frame.id, QStringLiteral("RETRY_LATER"),
            QStringLiteral("Cannot save recent calls"));
        return;
    }
    respond(socket, frame.id);
    emit phonePeopleChanged();
}

} // namespace linkdeck
