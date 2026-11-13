#include "SnapshotListModel.h"
#include <QAbstractItemModelTester>
#include <QPersistentModelIndex>
#include <QSignalSpy>
#include <QTest>
using namespace linkdeck;

static QVariant row(const QString &id, const QString &text = {}, const QString &device = "phone")
{
    return QVariantMap{{"deviceId", device}, {"id", id}, {"text", text}};
}
class SnapshotListTest : public QObject {
    Q_OBJECT
private slots:
    void retainsIdentityDuringInsertUpdateMoveAndRemove() {
        SnapshotListModel model;
        QAbstractItemModelTester contracts(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        model.setItems({row("a"), row("b"), row("c")});
        QPersistentModelIndex selected(model.index(1));
        QSignalSpy resets(&model, &QAbstractItemModel::modelReset);
        QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
        model.setItems({row("new"), row("a"), row("b", "updated"), row("c")});
        QCOMPARE(selected.row(), 2);
        QCOMPARE(selected.data(Qt::UserRole).toMap().value("text").toString(), "updated");
        QCOMPARE(changed.count(), 1);
        model.setItems({row("b", "updated"), row("c"), row("a")});
        QCOMPARE(selected.row(), 0);
        QCOMPARE(resets.count(), 0);
        model.setItems({row("c")});
        QVERIFY(!selected.isValid());
    }
    void unchangedSnapshotsAndDeviceScopedKeys() {
        SnapshotListModel model;
        const QVariantList items{row("same", "one", "phone1"), row("same", "two", "phone2")};
        model.setItems(items);
        QSignalSpy changes(&model, &SnapshotListModel::itemsChanged);
        QSignalSpy resets(&model, &QAbstractItemModel::modelReset);
        model.setItems(items);
        QCOMPARE(changes.count(), 0);
        QCOMPARE(model.rowCount(), 2);
        model.setItems({items[1], items[0]});
        QCOMPARE(model.items(), QVariantList({items[1], items[0]}));
        QCOMPARE(resets.count(), 0);
    }
};
QTEST_GUILESS_MAIN(SnapshotListTest)
#include "test_snapshot_list.moc"
