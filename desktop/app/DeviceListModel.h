#pragma once

#include <QAbstractListModel>
#include <QVariantList>

namespace linkdeck {

class DeviceListModel final : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role { IdRole = Qt::UserRole + 1, NameRole, PlatformRole, LastSeenRole,
        OnlineRole, PhoneStateRole };
    explicit DeviceListModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    void replace(const QVariantList &devices);

private:
    QVariantList m_devices;
};

} // namespace linkdeck
