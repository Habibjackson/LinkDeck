#include "LiveClipboard.h"

#include <QClipboard>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QGuiApplication>
#include <QMimeData>
#include <QUuid>
#include <utility>

namespace linkdeck {

LiveClipboard::LiveClipboard(QObject *parent) : QObject(parent)
{
    connect(&m_timer, &QTimer::timeout, this, [this]() {
        if (m_expiry.hasExpired()) {
            stop();
            return;
        }
        poll(QStringLiteral("poll"));
    });
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, &LiveClipboard::clipboardChanged);
}

LiveClipboard::~LiveClipboard()
{
    if (active()) stop();
}

void LiveClipboard::start(const QString &deviceId)
{
    if (active() || deviceId.isEmpty()) return;
    m_deviceId = deviceId;
    m_token = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_expiry.setRemainingTime(300000);
    m_status.clear();
    m_timer.start(1000);
    emit changed();
    poll(QStringLiteral("start"));
}

void LiveClipboard::stop()
{
    if (active()) poll(QStringLiteral("stop"));
    m_timer.stop();
    m_token.clear();
    m_deviceId.clear();
    m_pending.clear();
    m_lastWritten.clear();
    m_history.clear();
    m_status.clear();
    m_inFlight = m_connected = false;
    emit changed();
}

void LiveClipboard::clearHistory()
{
    m_history.clear();
    emit changed();
}

void LiveClipboard::remember(const QString &text)
{
    m_history.removeAll(text);
    m_history.prepend(text);
    if (m_history.size() > 10) m_history.removeLast();
}

void LiveClipboard::write(const QString &text)
{
    m_lastWritten = text;
    QGuiApplication::clipboard()->setText(text);
}

void LiveClipboard::copy(int index)
{
    if (index < 0 || index >= m_history.size()) return;
    write(m_history.at(index));
    m_status = tr("Copied on this PC");
    emit changed();
}

void LiveClipboard::clipboardChanged()
{
    if (!m_connected || m_expiry.hasExpired()) return;
    const auto *data = QGuiApplication::clipboard()->mimeData();
    m_pending.clear();
    if (!data || !data->hasText() || data->hasUrls() || data->hasImage()
        || data->hasFormat(QStringLiteral("application/x-kde-passwordManagerHint"))
        || data->hasFormat(QStringLiteral("x-kde-passwordManagerHint"))
        || data->hasFormat(QStringLiteral("application/x-qt-avoid-clipboard-history"))) return;
    const QString text = data->text();
    if (text == std::exchange(m_lastWritten, QString()) || text.trimmed().isEmpty()) return;
    if (text.toUtf8().size() > 16384) {
        m_status = tr("Skipped text larger than 16 KiB");
    } else {
        m_pending = text;
        remember(text);
        m_status = tr("New text copied on this PC");
    }
    emit changed();
}

void LiveClipboard::poll(const QString &action)
{
    const bool stopping = action == QLatin1String("stop");
    if (m_inFlight && !stopping) return;
    auto call = QDBusMessage::createMethodCall(QStringLiteral("org.linkdeck.Service1"),
        QStringLiteral("/org/linkdeck/Service1"), QStringLiteral("org.linkdeck.Service1"),
        QStringLiteral("ClipboardExchange"));
    call << m_deviceId << m_token << action << (stopping ? QString() : std::exchange(m_pending, QString()));
    auto bus = QDBusConnection::sessionBus();
    if (stopping) {
        bus.call(call, QDBus::NoBlock);
        return;
    }
    m_inFlight = true;
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(call, 3000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, token = m_token]() {
        QDBusPendingReply<QVariantMap> reply = *watcher;
        watcher->deleteLater();
        if (token != m_token) return;
        m_inFlight = false;
        if (reply.isError() || !reply.value().value(QStringLiteral("active")).toBool() || m_expiry.hasExpired()) {
            stop();
            m_status = tr("Sync ended. Start again on both devices to reconnect.");
            emit changed();
            return;
        }
        m_connected = reply.value().value(QStringLiteral("connected")).toBool();
        const QString text = reply.value().value(QStringLiteral("text")).toString();
        if (m_connected && m_pending.isEmpty() && !text.isEmpty() && text.toUtf8().size() <= 16384) {
            write(text);
            remember(text);
            m_status = tr("Copied from your phone");
        }
        emit changed();
    });
}

} // namespace linkdeck
