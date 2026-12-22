#include "ADSBMapItemUnitsTest.h"

#include <memory>

#include <QtPositioning/QGeoCoordinate>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>

#include "RAIIFixtures.h"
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
    TestFixtures::SettingsFixture saved;
    saved.setFactValue(verticalUnitsFact, UnitsSettings::VerticalDistanceUnitsMeters);

    QQmlEngine engine;
    engine.addImportPath(QStringLiteral("qrc:/qml"));
    QQmlComponent component(&engine);
    component.setData(kGeoMapItemQml, QUrl());
    const QVariantMap properties = {
        {QStringLiteral("altitude"), 100.0},
        {QStringLiteral("callsign"), QStringLiteral("TEST")},
        {QStringLiteral("coordinate"), QVariant::fromValue(QGeoCoordinate(47.0, 8.0))},
        {QStringLiteral("scene"), QVariant::fromValue<QObject*>(nullptr)},
        {QStringLiteral("surfaceModel"), QVariant::fromValue<QObject*>(nullptr)},
    };
    const std::unique_ptr<QObject> item(component.createWithInitialProperties(properties));
    QVERIFY2(item, qPrintable(component.errorString()));

    QCOMPARE(labelText(item.get()), QStringLiteral("100 m\nTEST"));

    verticalUnitsFact->setRawValue(UnitsSettings::VerticalDistanceUnitsFeet);

    QCOMPARE(labelText(item.get()), QStringLiteral("328 ft\nTEST"));
}

UT_REGISTER_TEST(ADSBMapItemUnitsTest, TestLabel::Unit)
