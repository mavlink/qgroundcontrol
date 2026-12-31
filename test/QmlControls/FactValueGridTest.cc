#include "FactValueGridTest.h"

#include <QtCore/QScopeGuard>

#include "AppSettings.h"
#include "FactValueGrid.h"
#include "InstrumentValueData.h"
#include "MultiVehicleManager.h"
#include "QGCMAVLink.h"
#include "QmlObjectListModel.h"
#include "SettingsManager.h"
#include "Vehicle.h"

void FactValueGridTest::_defaultLayout_data()
{
    QTest::addColumn<QGCMAVLink::VehicleClass_t>("vehicleClass");
    QTest::addColumn<bool>("card");
    QTest::addColumn<QStringList>("facts");

    const QStringList bar{"AltitudeRelative", "DistanceToHome", "ClimbRate", "GroundSpeed"};
    const QStringList flight{"FlightTime", "FlightDistance"};
    const QStringList airspeedCard{"AltitudeRelative", "AirSpeed"};
    QTest::newRow("multirotor bar") << QGCMAVLink::VehicleClassMultiRotor << false << (bar + flight);
    QTest::newRow("fixed-wing bar") << QGCMAVLink::VehicleClassFixedWing << false << (bar + QStringList{"AirSpeed", "ThrottlePct"} + flight);
    QTest::newRow("multirotor card") << QGCMAVLink::VehicleClassMultiRotor << true << QStringList{"AltitudeRelative", "GroundSpeed"};
    QTest::newRow("VTOL card") << QGCMAVLink::VehicleClassVTOL << true << airspeedCard;
    QTest::newRow("airship card") << QGCMAVLink::VehicleClassAirship << true << airspeedCard;
}

void FactValueGridTest::_defaultLayout()
{
    QFETCH(QGCMAVLink::VehicleClass_t, vehicleClass);
    QFETCH(bool, card);
    QFETCH(QStringList, facts);

    auto* const vehicles = MultiVehicleManager::instance();
    vehicles->init();
    Fact* const setting = SettingsManager::instance()->appSettings()->offlineEditingVehicleClass();
    const auto restore = qScopeGuard([setting, original = setting->rawValue()] { setting->setRawValue(original); });
    setting->setRawValue(vehicleClass);

    FactValueGrid grid;
    QVERIFY(grid.setProperty("settingsGroup", QStringLiteral("FactValueGridTest")));
    if (card) {
        QVERIFY(grid.setProperty("specificVehicleForCard", QVariant::fromValue(vehicles->offlineEditingVehicle())));
    }
    grid.componentComplete();
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    QCOMPARE(grid.fontSize(), FactValueGrid::DefaultFontSize);
#else
    QCOMPARE(grid.fontSize(), FactValueGrid::MediumFontSize);
#endif
    QStringList actual;
    for (int col = 0; col < grid.columns()->count(); ++col) {
        const auto* const column = grid.columns()->value<QmlObjectListModel*>(col);
        QCOMPARE(column->count(), card ? 1 : 2);
        for (int row = 0; row < column->count(); ++row) {
            const auto* const value = column->value<InstrumentValueData*>(row);
            QVERIFY(value->fact());
            actual.append(value->factName());
            QCOMPARE(value->showUnits(), value->factName() != QStringLiteral("FlightTime"));
            if (value->factName() == QStringLiteral("AirSpeed")) {
                QCOMPARE(value->text(), QStringLiteral("AirSpd"));
            } else if (value->factName() == QStringLiteral("ThrottlePct")) {
                QCOMPARE(value->text(), QStringLiteral("Thr"));
            } else {
                QVERIFY(!value->icon().isEmpty());
            }
        }
    }
    QCOMPARE(actual, facts);
}

UT_REGISTER_TEST(FactValueGridTest)
