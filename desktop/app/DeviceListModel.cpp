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
    };
}

void DeviceListModel::replace(const QVariantList &devices)
{
    beginResetModel();
    m_devices = devices;
    endResetModel();
}

} // namespace linkdeck
