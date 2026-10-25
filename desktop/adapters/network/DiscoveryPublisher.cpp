#include "DiscoveryPublisher.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusReply>
#include <QDebug>
#include <QUuid>

namespace linkdeck {
namespace {
constexpr auto AvahiName = "org.freedesktop.Avahi";
constexpr auto ServerInterface = "org.freedesktop.Avahi.Server";
constexpr auto GroupInterface = "org.freedesktop.Avahi.EntryGroup";
}

DiscoveryPublisher::DiscoveryPublisher(QObject *parent)
    : QObject(parent)
    , m_watcher(QString::fromLatin1(AvahiName), QDBusConnection::systemBus(),
          QDBusServiceWatcher::WatchForOwnerChange, this)
    , m_instanceName(QStringLiteral("LinkDeck-")
          + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8))
{
    connect(&m_watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
        [this](const QString &, const QString &, const QString &newOwner) {
            m_groupPath.clear();
            if (!newOwner.isEmpty() && m_port != 0)
                registerWithAvahi();
        });
}

DiscoveryPublisher::~DiscoveryPublisher() { freeGroup(); }

void DiscoveryPublisher::publish(quint16 port)
{
    if (port == m_port && !m_groupPath.isEmpty())
        return;
    freeGroup();
    m_port = port;
    if (m_port != 0)
        registerWithAvahi();
}

bool DiscoveryPublisher::isPublished() const { return !m_groupPath.isEmpty(); }

void DiscoveryPublisher::registerWithAvahi()
{
    QDBusInterface server(QString::fromLatin1(AvahiName), QStringLiteral("/"),
        QString::fromLatin1(ServerInterface), QDBusConnection::systemBus());
    QDBusReply<QDBusObjectPath> created = server.call(QStringLiteral("EntryGroupNew"));
    if (!created.isValid()) {
        qWarning() << "LinkDeck discovery unavailable:" << created.error().name();
        return; // Android can use the manual address invitation.
    }
    m_groupPath = created.value().path();
    QDBusInterface group(QString::fromLatin1(AvahiName), m_groupPath,
        QString::fromLatin1(GroupInterface), QDBusConnection::systemBus());
    qDBusRegisterMetaType<QList<QByteArray>>();
    const QList<QByteArray> txt{QByteArrayLiteral("v=1")};
    const QDBusMessage added = group.call(QStringLiteral("AddService"),
        -1, -1, uint(0), m_instanceName, QStringLiteral("_linkdeck._tcp"),
        QString(), QString(), QVariant::fromValue(m_port), QVariant::fromValue(txt));
    if (added.type() == QDBusMessage::ErrorMessage) {
        qWarning() << "LinkDeck discovery registration failed:" << added.errorName()
                   << added.errorMessage();
        freeGroup();
        return;
    }
    const QDBusMessage committed = group.call(QStringLiteral("Commit"));
    if (committed.type() == QDBusMessage::ErrorMessage) {
        qWarning() << "LinkDeck discovery commit failed:" << committed.errorName();
        freeGroup();
    }
}

void DiscoveryPublisher::freeGroup()
{
    if (m_groupPath.isEmpty())
        return;
    QDBusInterface group(QString::fromLatin1(AvahiName), m_groupPath,
        QString::fromLatin1(GroupInterface), QDBusConnection::systemBus());
    group.call(QStringLiteral("Free"));
    m_groupPath.clear();
}

} // namespace linkdeck
