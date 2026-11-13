#include "ServiceClient.h"

#include <QAction>
#include <QApplication>
#include <QIcon>
#include <QMenu>
#include <QPainter>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QSystemTrayIcon>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setQuitOnLastWindowClosed(false);
    QCoreApplication::setOrganizationName(QStringLiteral("LinkDeck"));
    QCoreApplication::setApplicationName(QStringLiteral("LinkDeck"));

    QQmlApplicationEngine engine;
    engine.loadFromModule("LinkDeck", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;
    auto *client = engine.singletonInstance<linkdeck::ServiceClient *>("LinkDeck", "Service");
    auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    if (!window || !client)
        return 2;
    window->setProperty("trayAvailable", QSystemTrayIcon::isSystemTrayAvailable());

    QSystemTrayIcon tray;
    QMenu menu;
    QAction *openAction = menu.addAction(QObject::tr("Open LinkDeck"));
    QAction *quitAction = menu.addAction(QObject::tr("Quit LinkDeck"));
    QObject::connect(openAction, &QAction::triggered, window, [window]() {
        window->show();
        window->raise();
        window->requestActivate();
    });
    QObject::connect(quitAction, &QAction::triggered, client, &linkdeck::ServiceClient::quitAll);
    QObject::connect(&tray, &QSystemTrayIcon::activated, window,
        [window](QSystemTrayIcon::ActivationReason reason) {
            if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
                window->show();
                window->raise();
                window->requestActivate();
            }
        });
    QPixmap pixmap(64, 64);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(QStringLiteral("#49bda6")));
    painter.drawRoundedRect(QRectF(4, 4, 56, 56), 15, 15);
    painter.setBrush(QColor(QStringLiteral("#143039")));
    painter.drawRoundedRect(QRectF(18, 13, 28, 38), 5, 5);
    painter.setBrush(QColor(QStringLiteral("#49bda6")));
    painter.drawEllipse(QPointF(32, 44), 2, 2);
    painter.end();
    tray.setIcon(QIcon(pixmap));
    tray.setContextMenu(&menu);
    tray.setToolTip(QObject::tr("LinkDeck"));
    if (QSystemTrayIcon::isSystemTrayAvailable())
        tray.show();

    return app.exec();
}
