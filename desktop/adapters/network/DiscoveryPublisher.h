#pragma once

#include <QDBusServiceWatcher>
#include <QObject>

namespace linkdeck {

/** Advertises only a candidate endpoint; the TLS certificate decides trust. */
class DiscoveryPublisher final : public QObject {
    Q_OBJECT
public:
    explicit DiscoveryPublisher(QObject *parent = nullptr);
    ~DiscoveryPublisher() override;
    void publish(quint16 port);
    bool isPublished() const;

private:
    void registerWithAvahi();
    void freeGroup();

    QDBusServiceWatcher m_watcher;
    QString m_groupPath;
    QString m_instanceName;
    quint16 m_port = 0;
};

} // namespace linkdeck
