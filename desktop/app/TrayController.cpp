#include "TrayController.h"
#include "ServiceClient.h"

#include <QAction>
#include <QPainter>
#include <QQuickWindow>
#include <QTimer>

namespace linkdeck {
namespace {
enum IconState { Offline, Connected, Approval };

QIcon phoneIcon(IconState state)
{
    QPixmap pixmap(64, 64);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    const QColor ink(QStringLiteral("#102d42"));
    const QColor fill(state == Approval ? QStringLiteral("#ffcc77")
        : state == Connected ? QStringLiteral("#4cc2ff") : QStringLiteral("#bcc5cd"));
    painter.setPen(Qt::NoPen);
    painter.setBrush(fill);
    painter.drawRoundedRect(QRectF(3, 3, 58, 58), 15, 15);
    painter.setBrush(ink);
    painter.drawRoundedRect(QRectF(17, 10, 30, 44), 6, 6);
    painter.setPen(QPen(fill, 5, Qt::SolidLine, Qt::RoundCap));
    if (state == Approval) {
        painter.drawLine(32, 19, 32, 33);
        painter.drawPoint(32, 43);
    } else if (state == Connected) {
        painter.drawLine(26, 46, 38, 46);
    } else {
        painter.drawLine(17, 48, 47, 16);
    }
    painter.end();
    return QIcon(pixmap);
}

QString menuName(const QVariantMap &device)
{
    return device.value(QStringLiteral("name")).toString().simplified()
        .left(40).replace(QLatin1String("&"), QLatin1String("&&"));
}
} // namespace

TrayController::TrayController(ServiceClient &client, QQuickWindow &window)
    : m_client(client), m_window(window)
{
    m_status = m_menu.addAction(QString());
    m_status->setEnabled(false);
    m_menu.addAction(tr("Open LinkDeck"), this, &TrayController::Open);
    m_menu.addSeparator();
    const auto add = [this](const QString &title, const QString &action) {
        auto *item = m_menu.addAction(title, this, [this, action] { navigate(action); });
        item->setObjectName(action);
        return item;
    };
    m_send = add(tr("Send file…"), QStringLiteral("send"));
    m_share = add(tr("Text and links…"), QStringLiteral("share"));
    m_transfers = add(tr("Transfers"), QStringLiteral("transfers"));
    m_menu.addSeparator();
    m_controlsEnd = m_menu.addSeparator();
    m_settings = add(tr("Settings"), QStringLiteral("settings"));
    m_menu.addAction(tr("Quit LinkDeck"), &client, &ServiceClient::quitAll);
    setContextMenu(&m_menu);
    connect(this, &QSystemTrayIcon::activated, this, [this](ActivationReason reason) {
        if (reason == Trigger || reason == DoubleClick)
            Open();
    });
    connect(&client, &ServiceClient::stateChanged, this, &TrayController::refresh);
    connect(&client, &ServiceClient::transfersChanged, this, &TrayController::refresh);
    connect(&m_menu, &QMenu::aboutToShow, this, &TrayController::refresh);
    refresh();
    checkHost();
    // A desktop shell can restart or gain a tray host after LinkDeck starts.
    auto *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &TrayController::checkHost);
    timer->start(3000);
}

TrayController::~TrayController()
{
    hide();
    setContextMenu(nullptr);
}

void TrayController::checkHost()
{
    const bool available = isSystemTrayAvailable();
    if (isVisible() == available) return;
    setVisible(available);
    m_window.setProperty("trayAvailable", available);
    if (!available && !m_window.isVisible())
        Open();
}

void TrayController::Open()
{
    m_window.setWindowStates(m_window.windowStates() & ~Qt::WindowMinimized);
    m_window.show();
    m_window.raise();
    m_window.requestActivate();
}

void TrayController::navigate(const QString &action)
{
    Open();
    QMetaObject::invokeMethod(&m_window, "trayAction", Q_ARG(QString, action));
}

void TrayController::refresh()
{
    const auto devices = m_client.deviceInfo();
    const bool available = m_client.available();
    const bool paired = !devices.isEmpty();
    int online = 0;
    for (const auto &value : devices)
        if (available && value.toMap().value(QStringLiteral("online")).toBool()) ++online;

    QString status;
    if (!available) {
        status = tr("Desktop service unavailable");
    } else if (!paired) {
        status = tr("No paired phone");
    } else if (devices.size() > 1) {
        status = tr("%1 of %2 phones connected").arg(online).arg(devices.size());
    } else {
        const auto phone = devices.first().toMap();
        const auto state = phone.value(QStringLiteral("phoneState")).toMap();
        const int battery = state.value(QStringLiteral("battery"), -1).toInt();
        status = menuName(phone) + (online ? tr(" · Connected") : tr(" · Offline"));
        if (online && battery >= 0 && battery <= 100)
            status += tr(" · %1% battery").arg(battery);
    }
    int pending = 0;
    if (available && paired) {
        const auto transfers = m_client.transfers();
        for (const auto &value : transfers)
            if (value.toMap().value(QStringLiteral("state")) == QLatin1String("awaiting_approval"))
                ++pending;
    }
    const auto state = pending ? Approval : online ? Connected : Offline;
    if (state != m_iconState) {
        m_iconState = state;
        setIcon(phoneIcon(state));
    }
    m_status->setText(status);
    QString tooltip = tr("LinkDeck") + QLatin1Char('\n') + status.replace(QLatin1String("&&"), QLatin1String("&"));
    if (pending) tooltip += QLatin1Char('\n') + tr("Awaiting approval: %1").arg(pending);
    if (toolTip() != tooltip) setToolTip(tooltip);
    m_send->setEnabled(available && paired);
    m_share->setEnabled(paired);
    m_transfers->setEnabled(paired);
    m_transfers->setText(pending ? tr("Review transfers (%1)").arg(pending) : tr("Transfers"));
    m_settings->setText(paired ? tr("Settings") : tr("Pair a phone…"));
    m_controlsEnd->setVisible(paired);
    updateControls(devices);
}

void TrayController::updateControls(const QVariantList &devices)
{
    // Preserve menu actions across heartbeats. Bind each command to a stable phone ID.
    QStringList ids;
    for (const auto &value : devices)
        ids.append(value.toMap().value(QStringLiteral("id")).toString());
    QStringList previous;
    for (const auto &control : std::as_const(m_controls)) previous.append(control.id);
    if (ids != previous) {
        for (const auto &control : std::as_const(m_controls)) {
            delete control.sync;
            delete control.ring;
        }
        m_controls.clear();
        for (const auto &id : std::as_const(ids)) {
            auto *sync = new QAction(&m_menu);
            auto *ring = new QAction(&m_menu);
            sync->setObjectName(QStringLiteral("sync"));
            ring->setObjectName(QStringLiteral("ring"));
            m_menu.insertAction(m_controlsEnd, sync);
            m_menu.insertAction(m_controlsEnd, ring);
            connect(sync, &QAction::triggered, this, [this, id] { m_client.syncPhone(id); });
            connect(ring, &QAction::triggered, this, [this, id, ring] {
                m_client.controlPhone(id, QStringLiteral("ring"), ring->data().toString());
            });
            m_controls.append({id, ring, sync});
        }
    }
    for (qsizetype i = 0; i < devices.size(); ++i) {
        const auto device = devices.at(i).toMap();
        const auto state = device.value(QStringLiteral("phoneState")).toMap();
        const bool online = m_client.available() && device.value(QStringLiteral("online")).toBool();
        const bool ringing = state.value(QStringLiteral("ringing")).toBool();
        const bool syncing = state.value(QStringLiteral("syncing")).toBool();
        const auto &control = m_controls.at(i);
        const QString suffix = devices.size() > 1 ? QStringLiteral(" · ") + menuName(device) : QString();
        control.sync->setText((syncing && online ? tr("Syncing…") : tr("Sync phone")) + suffix);
        control.sync->setEnabled(online && !syncing);
        control.ring->setText((ringing && online ? tr("Stop ringing") : tr("Ring phone")) + suffix);
        control.ring->setData(ringing ? QStringLiteral("off") : QStringLiteral("on"));
        control.ring->setEnabled(online && state.value(QStringLiteral("controlsReady")).toBool()
            && !state.value(QStringLiteral("pending")).toBool());
    }
}
} // namespace linkdeck
