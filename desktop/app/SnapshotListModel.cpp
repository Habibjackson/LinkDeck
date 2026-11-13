#include "SnapshotListModel.h"
#include <QSet>

namespace linkdeck {
int SnapshotListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_items.size());
}

QVariant SnapshotListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size()
        || role != Qt::UserRole) return {};
    return m_items[index.row()];
}

QHash<int, QByteArray> SnapshotListModel::roleNames() const
{
    return {{Qt::UserRole, "modelData"}};
}

QString SnapshotListModel::key(const QVariant &item) const
{
    QString result;
    const auto map = item.toMap();
    for (const auto &role : m_keyRoles) {
        const auto part = map.value(role).toString();
        result += QString::number(part.size()) + QLatin1Char(':') + part;
    }
    return result;
}

void SnapshotListModel::setKeyRoles(const QStringList &roles)
{
    if (m_keyRoles == roles || roles.isEmpty()) return;
    m_keyRoles = roles;
    m_keys.clear();
    for (const auto &item : m_items) m_keys.append(key(item));
    emit keyRolesChanged();
}

void SnapshotListModel::setItems(const QVariantList &items)
{
    if (items == m_items) return;
    QStringList keys;
    QSet<QString> retained;
    for (const auto &item : items) {
        const auto id = key(item);
        if (retained.contains(id)) {
            qWarning("SnapshotListModel: duplicate identity; keeping the last valid snapshot");
            return;
        }
        keys.append(id);
        retained.insert(id);
    }
    for (int i = int(m_items.size()) - 1; i >= 0; --i) {
        if (retained.contains(m_keys[i])) continue;
        beginRemoveRows({}, i, i);
        m_items.removeAt(i); m_keys.removeAt(i);
        endRemoveRows();
    }
    for (int i = 0; i < items.size(); ++i) {
        if (i >= m_keys.size() || m_keys[i] != keys[i]) {
            const int old = int(m_keys.indexOf(keys[i], i));
            if (old >= 0) {
                beginMoveRows({}, old, old, {}, i);
                m_items.move(old, i); m_keys.move(old, i);
                endMoveRows();
            } else {
                beginInsertRows({}, i, i);
                m_items.insert(i, items[i]); m_keys.insert(i, keys[i]);
                endInsertRows();
            }
        }
        if (m_items[i] != items[i]) {
            m_items[i] = items[i];
            emit dataChanged(index(i), index(i), {Qt::UserRole});
        }
    }
    emit itemsChanged();
}
}
