#include "QGCCheckBoxSliderTest.h"

#include <memory>

#include <QtQuick/QQuickItem>

#include "QGCPalette.h"

namespace {

constexpr const char* kSliderQml = R"(
import QtQuick
import QGroundControl.Controls

QGCCheckBoxSlider {}
)";

const QString kLongText = QStringLiteral("Ignore loss while flying an autonomous mission over the horizon");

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
    const auto slider = createQml<QQuickItem>(QByteArray(kSliderQml), {{QStringLiteral("text"), kLongText}});
    QVERIFY(slider);

    QQuickItem* const label = sliderLabel(slider.get());
    QVERIFY(label);
    QCOMPARE(slider->width(), slider->implicitWidth());
    QCOMPARE(label->property("lineCount").toInt(), 1);
}

void QGCCheckBoxSliderTest::_narrowLabelWrapsBesideIndicator_test()
{
    const auto slider = createQml<QQuickItem>(QByteArray(kSliderQml), {{QStringLiteral("text"), kLongText}});
    QVERIFY(slider);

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
    const auto slider = createQml<QQuickItem>(QByteArray(kSliderQml), {{QStringLiteral("text"), QString()}});
    QVERIFY(slider);

    QQuickItem* const label = sliderLabel(slider.get());
    QQuickItem* const indicator = sliderIndicator(slider.get());
    QVERIFY(label);
    QVERIFY(indicator);
    QVERIFY(!label->isVisible());
    QCOMPARE(slider->implicitWidth(), indicator->width());
}

void QGCCheckBoxSliderTest::_explicitTextColorReachesLabel_test()
{
    const auto slider = createQml<QQuickItem>(QByteArray(kSliderQml), {{QStringLiteral("text"), kLongText}});
    QVERIFY(slider);

    QQuickItem* const label = sliderLabel(slider.get());
    QVERIFY(label);
    const QColor explicitColor(128, 32, 64);
    slider->setProperty("textColor", explicitColor);
    QCOMPARE(label->property("color").value<QColor>(), explicitColor);
}

void QGCCheckBoxSliderTest::_defaultTextColorFollowsEnabledPalette_test()
{
    const auto slider = createQml<QQuickItem>(QByteArray(kSliderQml), {{QStringLiteral("text"), kLongText}});
    QVERIFY(slider);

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
