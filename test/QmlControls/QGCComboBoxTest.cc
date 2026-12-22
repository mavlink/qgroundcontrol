#include "QGCComboBoxTest.h"

#include <memory>

#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>

#include "ColoredSvgImageProvider.h"

namespace {

constexpr const char* kWindowQml = R"(
import QtQuick
import QGroundControl.Controls

Window {
    width: 800
    height: 600

    QGCComboBox {
        objectName: "comboBox"
        x: 700
        y: 300
        width: 250
        model: ["one", "two", "three", "four", "five"]
    }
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

    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/qml"));
    engine.addImageProvider(QLatin1String(ColoredSvgImageProvider::ProviderId), new ColoredSvgImageProvider());
    QQmlComponent component(&engine);
    component.setData(kWindowQml, QUrl());
    const std::unique_ptr<QObject> root(component.create());
    auto* const window = qobject_cast<QQuickWindow*>(root.get());
    QVERIFY2(window, qPrintable(component.errorString()));
    auto* const comboBox = window->findChild<QQuickItem*>(QStringLiteral("comboBox"));
    QVERIFY(comboBox);
    auto* const popup = comboBox->property("popup").value<QObject*>();
    QVERIFY(popup);
    auto* const list = popup->property("contentItem").value<QQuickItem*>();
    QVERIFY(list);

    window->show();
    QVERIFY(QTest::qWaitForWindowExposed(window));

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

UT_REGISTER_TEST(QGCComboBoxTest, TestLabel::Unit)
