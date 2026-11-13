#pragma once

#include <QAbstractListModel>
#include <QQmlEngine>
#include <QVariantList>

namespace linkdeck {
// Reconcile snapshots without replacing delegates, their focus, or the viewport.
class SnapshotListModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QVariantList items READ items WRITE setItems NOTIFY itemsChanged)
    Q_PROPERTY(QStringList keyRoles READ keyRoles WRITE setKeyRoles NOTIFY keyRolesChanged)
public:
    explicit SnapshotListModel(QObject *parent = nullptr) : QAbstractListModel(parent) {}
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    QVariantList items() const { return m_items; }
    QStringList keyRoles() const { return m_keyRoles; }
    void setItems(const QVariantList &items);
    void setKeyRoles(const QStringList &roles);
signals:
    void itemsChanged();
    void keyRolesChanged();
private:
    QString key(const QVariant &item) const;
    QVariantList m_items;
    QStringList m_keys;
    QStringList m_keyRoles {QStringLiteral("deviceId"), QStringLiteral("id")};
};
}
