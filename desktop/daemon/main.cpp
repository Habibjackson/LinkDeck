#include "DeviceRepository.h"
#include "DiscoveryPublisher.h"
#include "IdentityVault.h"
#include "NetworkServer.h"
#include "SecretServiceStore.h"
#include "Service.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDir>
#include <QStandardPaths>
#include <QTextStream>
#include <QTimer>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("LinkDeck"));
    QCoreApplication::setApplicationName(QStringLiteral("linkdeckd"));

    const QString dataDirectory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    linkdeck::DeviceRepository repository(dataDirectory + QStringLiteral("/linkdeck.sqlite"));
    if (!repository.isOpen()) {
        QTextStream(stderr) << "Cannot open LinkDeck data store: " << repository.error() << '\n';
        return 1;
    }

    QDBusConnection bus = QDBusConnection::sessionBus();
    linkdeck::NetworkServer network(&repository);
    linkdeck::DiscoveryPublisher discovery;
    linkdeck::Service service(&repository, &network);
    if (!bus.registerService(QStringLiteral("org.linkdeck.Service1"))
        || !bus.registerObject(QStringLiteral("/org/linkdeck/Service1"), &service,
            QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals)) {
        QTextStream(stderr) << "Cannot register LinkDeck D-Bus service\n";
        return 2;
    }
    QTimer readinessRetry;
    readinessRetry.setSingleShot(true);
    readinessRetry.setInterval(30000);
    const auto startNetwork = [&service, &network, &discovery, &readinessRetry, &repository]() {
        readinessRetry.stop();
        linkdeck::SecretServiceStore secrets;
        const linkdeck::IdentityLoad identity = linkdeck::loadOrCreateDesktopIdentity(
            secrets, !repository.devices().isEmpty());
        if (!identity.identity)
            QTextStream(stderr) << "Desktop identity unavailable: " << identity.detail << '\n';
        else if (identity.created)
            QTextStream(stderr) << "Created a new desktop identity\n";
        QString error;
        bool overrideOkay = false;
        const QByteArray portOverride = qgetenv("LINKDECK_LISTEN_PORT");
        const uint overridePort = portOverride.toUInt(&overrideOkay);
        const quint16 port = overrideOkay && overridePort <= 65535
            ? quint16(overridePort) : quint16(24801);
        const bool ready = identity.identity && network.start(*identity.identity, &error, port);
        if (ready) {
            discovery.publish(network.port());
            service.setNetworkState({}, QStringLiteral("Ready for secure local pairing"));
            return;
        }
        if (identity.identity)
            service.setNetworkState(QStringLiteral("listener"), QStringLiteral("Cannot open secure network listener"));
        else if (identity.error == linkdeck::SecretError::NotFound)
            service.setNetworkState(QStringLiteral("identity"), identity.detail);
        else
            service.setNetworkState(QStringLiteral("keyring"), QStringLiteral("Secure credential storage is unavailable or locked"));
        readinessRetry.start();
    };
    QObject::connect(&readinessRetry, &QTimer::timeout, &service, &linkdeck::Service::RetryNetwork);
    QObject::connect(&service, &linkdeck::Service::networkRetryRequested, &app, startNetwork);
    QTimer::singleShot(0, &app, startNetwork);
    return app.exec();
}
