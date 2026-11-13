#include "DeviceListModel.h"

namespace linkdeck {

DeviceListModel::DeviceListModel(QObject *parent) : QAbstractListModel(parent) {}

int DeviceListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_devices.size();
}

QVariant DeviceListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_devices.size())
        return {};
    const QVariantMap map = m_devices.at(index.row()).toMap();
    switch (role) {
    case IdRole: return map.value(QStringLiteral("id"));
    case NameRole: return map.value(QStringLiteral("name"));
    case PlatformRole: return map.value(QStringLiteral("platform"));
    case LastSeenRole: return map.value(QStringLiteral("lastSeen"));
    case OnlineRole: return map.value(QStringLiteral("online"));
    case PhoneStateRole: return map.value(QStringLiteral("phoneState"));
    default: return {};
    }
}

QHash<int, QByteArray> DeviceListModel::roleNames() const
{
    return {
        {IdRole, "deviceId"},
        {NameRole, "deviceName"},
        {PlatformRole, "platform"},
        {LastSeenRole, "lastSeen"},
        {OnlineRole, "online"},
        {PhoneStateRole, "phoneState"},
    };
}

void DeviceListModel::replace(const QVariantList &devices)
{
    if (m_devices == devices) return;
    bool sameRows = m_devices.size() == devices.size();
    for (int i = 0; sameRows && i < devices.size(); ++i)
        sameRows = m_devices.at(i).toMap().value(QStringLiteral("id"))
            == devices.at(i).toMap().value(QStringLiteral("id"));
    if (!sameRows) {
        beginResetModel();
        m_devices = devices;
        endResetModel();
        return;
    }
    for (int i = 0; i < devices.size(); ++i) {
        if (m_devices.at(i) == devices.at(i)) continue;
        m_devices[i] = devices.at(i);
        emit dataChanged(index(i), index(i));
    }
}

} // namespace linkdeck
