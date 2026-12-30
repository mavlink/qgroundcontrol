#include "QGCComboBoxTest.h"

#include <QtQuick/QQuickItem>

namespace {

constexpr const char* kComboBoxQml = R"(
import QtQuick
import QGroundControl.Controls

QGCComboBox {
    x: 700
    y: 300
    width: 250
    model: ["one", "two", "three", "four", "five"]
}
)";

}  // namespace

void QGCComboBoxTest::_popupFollowsMovedControl_test_data()
{
    QTest::addColumn<QPointF>("position");
    QTest::addColumn<bool>("opensAbove");

    QTest::newRow("opens below") << QPointF(100, 10) << false;
    QTest::newRow("opens above at the bottom edge") << QPointF(100, 560) << true;
}

void QGCComboBoxTest::_popupFollowsMovedControl_test()
{
    QFETCH(QPointF, position);
    QFETCH(bool, opensAbove);

    QQuickItem* const comboBox = showQml(QByteArray(kComboBoxQml));
    QVERIFY(comboBox);
    auto* const popup = comboBox->property("popup").value<QObject*>();
    QVERIFY(popup);
    auto* const list = popup->property("contentItem").value<QQuickItem*>();
    QVERIFY(list);

    comboBox->setPosition(position);
    QVERIFY(QMetaObject::invokeMethod(popup, "open"));
    QTRY_VERIFY_WITH_TIMEOUT(popup->property("opened").toBool(), TestTimeout::shortMs());

    const QRectF listRect = list->mapRectToScene(QRectF(QPointF(), list->size()));
    QCOMPARE(listRect.left(), position.x());
    QCOMPARE(listRect.height(), list->implicitHeight());
    if (opensAbove) {
        QCOMPARE(listRect.bottom(), position.y());
    } else {
        QCOMPARE(listRect.top(), position.y() + comboBox->height());
    }
}

UT_REGISTER_TEST(QGCComboBoxTest)
