#include "ObjectListModelBaseTest.h"

#include "QmlObjectListModel.h"

void ObjectListModelBaseTest::_emptyModel()
{
    const QmlObjectListModel model;
    QCOMPARE(model.columnCount(), 1);
    QVERIFY(!model.hasChildren(QModelIndex()));
    QVERIFY(!model.index(0, 0).isValid());
}

/// A flat list has one column, and only its root has children
void ObjectListModelBaseTest::_flatList()
{
    QmlObjectListModel model;
    QObject a, b;
    model.append(&a);
    model.append(&b);

    QCOMPARE(model.columnCount(), 1);
    QVERIFY(model.hasChildren(QModelIndex()));
    for (int row = 0; row < 2; row++) {
        const QModelIndex index = model.index(row, 0);
        QVERIFY(index.isValid());
        QCOMPARE(index.row(), row);
        QCOMPARE(index.column(), 0);
        QVERIFY(!model.parent(index).isValid());
        QVERIFY(!model.hasChildren(index));
        QCOMPARE(model.columnCount(index), 1);
        QVERIFY(!model.index(0, 0, index).isValid());
    }

    QVERIFY(!model.index(-1, 0).isValid());
    QVERIFY(!model.index(2, 0).isValid());
    QVERIFY(!model.index(0, 1).isValid());
}

UT_REGISTER_TEST_LIGHTWEIGHT(ObjectListModelBaseTest, TestLabel::Unit)
