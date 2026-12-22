#include "QGCCheckBoxSliderTest.h"

#include <memory>

#include <QtQml/QQmlComponent>
#include <QtQuick/QQuickItem>

#include "QGCPalette.h"

namespace {

constexpr const char* kSliderQml = R"(
import QtQuick
import QGroundControl.Controls

QGCCheckBoxSlider {}
)";

const QString kLongText = QStringLiteral("Ignore loss while flying an autonomous mission over the horizon");

std::unique_ptr<QQuickItem> createSlider(const QString& text, QString& error)
{
    QQmlComponent component(UnitTest::sharedQmlEngine());
    component.setData(kSliderQml, QUrl());
    std::unique_ptr<QObject> object(component.createWithInitialProperties({{QStringLiteral("text"), text}}));
    error = component.errorString();

    auto* const item = qobject_cast<QQuickItem*>(object.get());
    if (!item) {
        if (object) {
            error = QStringLiteral("Root object is not a QQuickItem");
        }
        return {};
    }
    (void) object.release();
    return std::unique_ptr<QQuickItem>(item);
}

QQuickItem* sliderLabel(const QQuickItem* slider)
{
    return slider->findChild<QQuickItem*>(QStringLiteral("checkBoxSlider_label"));
}

QQuickItem* sliderIndicator(const QQuickItem* slider)
{
    return slider->findChild<QQuickItem*>(QStringLiteral("checkBoxSlider_indicator"));
}

}  // namespace

void QGCCheckBoxSliderTest::_unconstrainedLabelStaysOnOneLine_test()
{
    QString error;
    const auto slider = createSlider(kLongText, error);
    QVERIFY2(slider, qPrintable(error));

    QQuickItem* const label = sliderLabel(slider.get());
    QVERIFY(label);
    QCOMPARE(slider->width(), slider->implicitWidth());
    QCOMPARE(label->property("lineCount").toInt(), 1);
}

void QGCCheckBoxSliderTest::_narrowLabelWrapsBesideIndicator_test()
{
    QString error;
    const auto slider = createSlider(kLongText, error);
    QVERIFY2(slider, qPrintable(error));

    QQuickItem* const label = sliderLabel(slider.get());
    QQuickItem* const indicator = sliderIndicator(slider.get());
    QVERIFY(label);
    QVERIFY(indicator);
    const qreal singleLineWidth = slider->implicitWidth();
    const qreal singleLineHeight = slider->implicitHeight();

    slider->setWidth(singleLineWidth / 3);

    QVERIFY(label->property("lineCount").toInt() > 1);
    QVERIFY(label->x() + label->width() <= indicator->x());
    QVERIFY(slider->implicitHeight() > singleLineHeight);
    QCOMPARE(slider->implicitWidth(), singleLineWidth);
}

void QGCCheckBoxSliderTest::_noTextIsIndicatorOnly_test()
{
    QString error;
    const auto slider = createSlider(QString(), error);
    QVERIFY2(slider, qPrintable(error));

    QQuickItem* const label = sliderLabel(slider.get());
    QQuickItem* const indicator = sliderIndicator(slider.get());
    QVERIFY(label);
    QVERIFY(indicator);
    QVERIFY(!label->isVisible());
    QCOMPARE(slider->implicitWidth(), indicator->width());
}

void QGCCheckBoxSliderTest::_explicitTextColorReachesLabel_test()
{
    QString error;
    const auto slider = createSlider(kLongText, error);
    QVERIFY2(slider, qPrintable(error));

    QQuickItem* const label = sliderLabel(slider.get());
    QVERIFY(label);
    const QColor explicitColor(128, 32, 64);
    slider->setProperty("textColor", explicitColor);
    QCOMPARE(label->property("color").value<QColor>(), explicitColor);
}

void QGCCheckBoxSliderTest::_defaultTextColorFollowsEnabledPalette_test()
{
    QString error;
    const auto slider = createSlider(kLongText, error);
    QVERIFY2(slider, qPrintable(error));

    QQuickItem* const label = sliderLabel(slider.get());
    QVERIFY(label);
    QGCPalette enabledPalette;
    enabledPalette.setColorGroupEnabled(true);
    QCOMPARE(label->property("color").value<QColor>(), enabledPalette.textPrimary());

    slider->setProperty("enabled", false);
    QGCPalette disabledPalette;
    disabledPalette.setColorGroupEnabled(false);
    QTRY_COMPARE(label->property("color").value<QColor>(), disabledPalette.textPrimary());
}

UT_REGISTER_TEST(QGCCheckBoxSliderTest)
