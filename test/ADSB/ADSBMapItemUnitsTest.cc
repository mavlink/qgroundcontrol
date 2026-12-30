#include "ADSBMapItemUnitsTest.h"

#include <memory>

#include <QtPositioning/QGeoCoordinate>

#include "SettingsManager.h"
#include "UnitsSettings.h"

namespace {

constexpr const char* kGeoMapItemQml = R"(
import QtQuick
import QGroundControl.GeoMap

GeoMapADSBVehicleItem {}
)";

QString labelText(QObject* item)
{
    const QObject* const label = item->findChild<QObject*>(QStringLiteral("adsbAltitudeLabel"));
    return label ? label->property("text").toString() : QString();
}

}  // namespace

void ADSBMapItemUnitsTest::_altitudeLabelFollowsUnitsChange()
{
    Fact* const verticalUnitsFact = SettingsManager::instance()->unitsSettings()->verticalDistanceUnits();
    verticalUnitsFact->setRawValue(UnitsSettings::VerticalDistanceUnitsMeters);

    const QVariantMap properties = {
        {QStringLiteral("altitude"), 100.0},
        {QStringLiteral("callsign"), QStringLiteral("TEST")},
        {QStringLiteral("coordinate"), QVariant::fromValue(QGeoCoordinate(47.0, 8.0))},
        {QStringLiteral("scene"), QVariant::fromValue<QObject*>(nullptr)},
        {QStringLiteral("surfaceModel"), QVariant::fromValue<QObject*>(nullptr)},
    };
    const auto item = createQml(QByteArray(kGeoMapItemQml), properties);
    QVERIFY(item);

    QCOMPARE(labelText(item.get()), QStringLiteral("100 m\nTEST"));

    verticalUnitsFact->setRawValue(UnitsSettings::VerticalDistanceUnitsFeet);

    QCOMPARE(labelText(item.get()), QStringLiteral("328 ft\nTEST"));
}

UT_REGISTER_TEST(ADSBMapItemUnitsTest)
