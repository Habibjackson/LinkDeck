#include "ServiceClient.h"
#include "TrayController.h"

#include <QApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQuickWindow>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setQuitOnLastWindowClosed(false);
    QCoreApplication::setOrganizationName(QStringLiteral("LinkDeck"));
    QCoreApplication::setApplicationName(QStringLiteral("LinkDeck"));

    QGuiApplication::setDesktopFileName(QStringLiteral("linkdeck"));
    QGuiApplication::setWindowIcon(QIcon(QStringLiteral(":/qt/qml/LinkDeck/qml/assets/linkdeck.svg")));

    auto bus = QDBusConnection::sessionBus();
    const auto name = QStringLiteral("org.linkdeck.Desktop1");
    const auto path = QStringLiteral("/org/linkdeck/Desktop1");
    const bool primary = bus.registerService(name);
    if (!primary && bus.isConnected()) {
        const auto open = QDBusMessage::createMethodCall(name, path, name, QStringLiteral("Open"));
        if (bus.call(open, QDBus::Block, 3000).type() == QDBusMessage::ReplyMessage)
            return 0;
    }

    QQmlApplicationEngine engine;
    engine.loadFromModule("LinkDeck", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;
    auto *client = engine.singletonInstance<linkdeck::ServiceClient *>("LinkDeck", "Service");
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    if (!window || !client)
        return 2;
    linkdeck::TrayController tray(*client, *window);
    if (primary)
        bus.registerObject(path, &tray, QDBusConnection::ExportScriptableSlots);
    return app.exec();
}
