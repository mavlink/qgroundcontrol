#include "ScaleBarUnitsTest.h"

#include <memory>

#include "SettingsManager.h"
#include "UnitsSettings.h"

namespace {

constexpr const char* kMapScaleQml = R"(
import QtQuick
import QtPositioning
import QGroundControl.FlightMap

MapScale {
    mapControl: Item {
        property real zoomLevel: 15
        property bool isSatelliteMap: false
        function toCoordinate(point, clipToViewPort) { return QtPositioning.coordinate(0, point.x * 0.0001) }
    }
}
)";

}  // namespace

void ScaleBarUnitsTest::_scaleTextFollowsUnitsChange()
{
    Fact* const horizontalUnitsFact = SettingsManager::instance()->unitsSettings()->horizontalDistanceUnits();
    horizontalUnitsFact->setRawValue(UnitsSettings::HorizontalDistanceUnitsMeters);

    const auto item = createQml(QByteArray(kMapScaleQml));
    QVERIFY(item);

    const QObject* const scaleText = item->findChild<QObject*>(QStringLiteral("scaleText"));
    QVERIFY(scaleText);
    const QString metersText = scaleText->property("text").toString();
    QVERIFY2(metersText != QStringLiteral("0 m") && metersText.endsWith(QStringLiteral(" m")), qPrintable(metersText));

    horizontalUnitsFact->setRawValue(UnitsSettings::HorizontalDistanceUnitsFeet);

    const QString feetText = scaleText->property("text").toString();
    QVERIFY2(feetText.endsWith(QStringLiteral(" ft")), qPrintable(feetText));
}

UT_REGISTER_TEST(ScaleBarUnitsTest)
