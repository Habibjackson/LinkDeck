#pragma once

#include <QMenu>
#include <QSystemTrayIcon>

class QQuickWindow;

namespace linkdeck {

class ServiceClient;

class TrayController final : public QSystemTrayIcon {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.linkdeck.Desktop1")

public:
    TrayController(ServiceClient &client, QQuickWindow &window);
    ~TrayController() override;

public slots:
    Q_SCRIPTABLE void Open();

private:
    void refresh();
    void checkHost();
    void navigate(const QString &action);
    void updateControls(const QVariantList &devices);

    ServiceClient &m_client;
    QQuickWindow &m_window;
    QMenu m_menu;
    QAction *m_status;
    QAction *m_send;
    QAction *m_share;
    QAction *m_transfers;
    QAction *m_settings;
    QAction *m_controlsEnd;
    struct Controls {
        QString id;
        QAction *ring;
        QAction *sync;
    };
    QList<Controls> m_controls;
    int m_iconState = -1;
};

} // namespace linkdeck
