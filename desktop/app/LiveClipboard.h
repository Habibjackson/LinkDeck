#pragma once

#include <QDeadlineTimer>
#include <QObject>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

namespace linkdeck {

class LiveClipboard : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active NOTIFY changed)
    Q_PROPERTY(bool connected READ connected NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QStringList history READ history NOTIFY changed)
    Q_PROPERTY(int secondsLeft READ secondsLeft NOTIFY changed)

public:
    explicit LiveClipboard(QObject *parent = nullptr);
    ~LiveClipboard() override;
    bool active() const { return !m_token.isEmpty(); }
    bool connected() const { return m_connected; }
    QString status() const { return m_status; }
    QStringList history() const { return m_history; }
    int secondsLeft() const { return active() ? int((m_expiry.remainingTime() + 999) / 1000) : 0; }
    Q_INVOKABLE void start(const QString &deviceId);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void clearHistory();
    Q_INVOKABLE void copy(int index);

signals:
    void changed();

private:
    void poll(const QString &action);
    void clipboardChanged();
    void remember(const QString &text);
    void write(const QString &text);

    QString m_deviceId, m_token, m_status, m_pending, m_lastWritten;
    QStringList m_history;
    bool m_connected = false;
    bool m_inFlight = false;
    QTimer m_timer;
    QDeadlineTimer m_expiry;
};

} // namespace linkdeck
