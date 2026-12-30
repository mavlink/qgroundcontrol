#include "APMSummaryItemsTest.h"

#include <QtCore/QScopeGuard>
#include <QtCore/QVersionNumber>
#include <QtTest/QSignalSpy>

#include "AutoPilotPlugin.h"
#include "Fact.h"
#include "MockLink.h"
#include "ParameterManager.h"
#include "QGCApplication.h"
#include "SettingsManager.h"
#include "UnitsSettings.h"
#include "Vehicle.h"
#include "VehicleComponent.h"

UT_REGISTER_TEST(APMSummaryItemsTest)

QString APMSummaryItemsTest::_describe(const VehicleSummaryItem& item)
{
    static const QStringList stateNames{QStringLiteral("Normal"), QStringLiteral("Attention"), QStringLiteral("Muted")};
    return QStringLiteral("%1=%2:%3").arg(item.caption, item.value, stateNames.value(item.state));
}

VehicleComponent* APMSummaryItemsTest::_component(const QString& name) const
{
    for (const QVariant& variant : vehicle()->autopilotPlugin()->vehicleComponents()) {
        auto* const component = variant.value<VehicleComponent*>();
        if (component && component->name() == name) {
            return component;
        }
    }

    return nullptr;
}

// Only the captions in expectedItems are compared, so a row does not depend on rows it is not about. The vehicle starts
// with the ArduCopter MockLink parameters of the newest release, which has the ArduPilot 4.7 names (RTL_ALT_M,
// ARMING_SKIPCHK).
void APMSummaryItemsTest::_summaryItems_data()
{
    QTest::addColumn<QString>("component");
    QTest::addColumn<QVariantMap>("params");
    QTest::addColumn<QStringList>("expectedItems");

    QTest::newRow("failsafes/rcLossOff") << "Failsafes" << QVariantMap{{"FS_THR_ENABLE", 0}} << QStringList{"RC Loss=Disabled:Muted"};
    QTest::newRow("failsafes/rcLossLand") << "Failsafes" << QVariantMap{{"FS_THR_ENABLE", 3}} << QStringList{"RC Loss=Enabled always Land:Normal"};
    QTest::newRow("failsafes/fenceOff") << "Failsafes" << QVariantMap{{"FENCE_ENABLE", 0}, {"FENCE_AUTOENABLE", 0}} << QStringList{"Geofence=Disabled:Muted"};
    QTest::newRow("failsafes/fenceAutoEnabled") << "Failsafes" << QVariantMap{{"FENCE_ENABLE", 0}, {"FENCE_AUTOENABLE", 1}, {"FENCE_ACTION", 2}}
                                                << QStringList{"Geofence=Always Land:Normal"};
    QTest::newRow("failsafes/allArmingChecks") << "Failsafes" << QVariantMap{{"ARMING_SKIPCHK", 0}} << QStringList{"Arming Checks=All:Normal"};
    QTest::newRow("failsafes/skippedArmingCheck") << "Failsafes" << QVariantMap{{"ARMING_SKIPCHK", 4}} << QStringList{"Arming Checks=Some disabled:Attention"};

    QTest::newRow("battery/noCapacity") << "Battery" << QVariantMap{{"BATT_MONITOR", 4}, {"BATT_CAPACITY", 0}}
                                        << QStringList{"Monitor=Analog Voltage and Current:Normal", "Capacity=Not set:Attention"};

    QTest::newRow("returnLand/currentAltitude") << "Return & Land" << QVariantMap{{"RTL_ALT_M", 0}, {"RTL_ALT_FINAL_M", 0}}
                                                << QStringList{"Return Altitude=Current altitude:Normal", "At Home=Land:Normal"};

    QTest::newRow("collision/off") << "Collision" << QVariantMap{{"AVOID_ENABLE", 0}, {"PRX1_TYPE", 0}} << QStringList{"Avoidance=Disabled:Muted", "Proximity Sensor=None:Muted"};
    QTest::newRow("collision/fenceAndProximity") << "Collision" << QVariantMap{{"AVOID_ENABLE", 3}} << QStringList{"Avoidance=UseFence, UseProximitySensor:Normal"};

    QTest::newRow("esc/pwm") << "ESC" << QVariantMap{{"MOT_PWM_TYPE", 0}} << QStringList{"Output=Normal:Normal"};
    QTest::newRow("esc/dshot") << "ESC" << QVariantMap{{"MOT_PWM_TYPE", 6}, {"SERVO_DSHOT_ESC", 1}} << QStringList{"Output=DShot600:Normal", "DShot ESC=BLHeli32/Kiss/AM32:Normal"};

    QTest::newRow("logging/file") << "Logging" << QVariantMap{{"LOG_BACKEND_TYPE", 1}, {"LOG_DISARMED", 0}} << QStringList{"Backends=File:Normal", "While Disarmed=Disabled:Muted"};
    QTest::newRow("logging/fileAndMavlink") << "Logging" << QVariantMap{{"LOG_BACKEND_TYPE", 3}} << QStringList{"Backends=File, MAVLink:Normal"};
    QTest::newRow("logging/none") << "Logging" << QVariantMap{{"LOG_BACKEND_TYPE", 0}} << QStringList{"Backends=None:Attention"};

    QTest::newRow("tuning/defaults") << "Tuning" << QVariantMap{{"AUTOTUNE_AXES", 7}, {"TUNE", 0}}
                                     << QStringList{"AutoTune Axes=Roll, Pitch, Yaw:Normal", "Tuning Knob=None:Muted"};
    QTest::newRow("tuning/noAutoTune") << "Tuning" << QVariantMap{{"AUTOTUNE_AXES", 0}} << QStringList{"AutoTune Axes=None:Muted"};

    QTest::newRow("ports/unused") << "Ports" << QVariantMap{{"SERIAL1_PROTOCOL", -1}} << QStringList{"Serial 1=None:Muted"};
    QTest::newRow("ports/mavlink") << "Ports" << QVariantMap{{"SERIAL1_PROTOCOL", 2}} << QStringList{"Serial 1=MAVLink2:Normal"};
}

void APMSummaryItemsTest::_summaryItems()
{
    QFETCH(QString, component);
    QFETCH(QVariantMap, params);
    QFETCH(QStringList, expectedItems);

    _verifySummaryItems(component, params, expectedItems);
}

// Plane names its failsafes differently, and ArduPilot 4.5 and 4.6 use the names and units from before the 4.7 renames
void APMSummaryItemsTest::_summaryItemsOnOtherFirmware_data()
{
    QTest::addColumn<QString>("firmware");
    QTest::addColumn<QString>("component");
    QTest::addColumn<QVariantMap>("params");
    QTest::addColumn<QStringList>("expectedItems");

    QTest::newRow("plane/rcLossOff") << "Plane" << "Failsafes" << QVariantMap{{"THR_FAILSAFE", 0}} << QStringList{"RC Loss=Disabled:Muted"};
    QTest::newRow("plane/rcLossOn") << "Plane" << "Failsafes" << QVariantMap{{"THR_FAILSAFE", 1}} << QStringList{"RC Loss=Enabled:Normal"};
    QTest::newRow("plane/rcLossDetectOnly") << "Plane" << "Failsafes" << QVariantMap{{"THR_FAILSAFE", 2}} << QStringList{"RC Loss=EnabledNoFailsafe:Muted"};

    QTest::newRow("copter4.5/returnAltitude") << "Copter 4.5" << "Return & Land" << QVariantMap{{"RTL_ALT", 1500}, {"RTL_ALT_FINAL", 250}}
                                              << QStringList{"Return Altitude=15.0 m:Normal", "At Home=Hold at 2.5 m:Normal"};
    QTest::newRow("copter4.5/speeds") << "Copter 4.5" << "Flight Behavior" << QVariantMap{{"LOIT_SPEED", 1250}, {"WPNAV_SPEED", 1000}}
                                      << QStringList{"Loiter Speed=12.5 m/s:Normal", "Waypoint Speed=10.0 m/s:Normal"};
    QTest::newRow("copter4.5/leanAngle") << "Copter 4.5" << "Flight Behavior" << QVariantMap{{"ANGLE_MAX", 3000}} << QStringList{"Max Lean Angle=30 deg:Normal"};
}

void APMSummaryItemsTest::_summaryItemsOnOtherFirmware()
{
    QFETCH(QString, firmware);
    QFETCH(QString, component);
    QFETCH(QVariantMap, params);
    QFETCH(QStringList, expectedItems);

    std::function<MockLink*()> startMockLink;
    if (firmware == QStringLiteral("Plane")) {
        startMockLink = [] { return MockLink::startAPMArduPlaneMockLink(); };
    } else {
        startMockLink = [] {
            auto* const mockConfig = new MockConfiguration(QStringLiteral("ArduCopter 4.5 MockLink"));
            mockConfig->setFirmwareType(MAV_AUTOPILOT_ARDUPILOTMEGA);
            mockConfig->setVehicleType(MAV_TYPE_QUADROTOR);
            mockConfig->setFirmwareVersion(QVersionNumber(4, 5, 0));
            return MockLink::startMockLink(mockConfig);
        };
    }
    _disconnectMockLink();
    QVERIFY_NO_FAILURE(_connectMockLink(startMockLink));
    QVERIFY(waitForParametersReady());

    _verifySummaryItems(component, params, expectedItems);
}

void APMSummaryItemsTest::_verifySummaryItems(const QString& component, const QVariantMap& params, const QStringList& expectedItems)
{
    UnitsSettings* const unitsSettings = SettingsManager::instance()->unitsSettings();
    Fact* const horizontalUnits = unitsSettings->horizontalDistanceUnits();
    Fact* const verticalUnits = unitsSettings->verticalDistanceUnits();
    Fact* const speedUnits = unitsSettings->speedUnits();
    const QVariant savedHorizontalUnits = horizontalUnits->rawValue();
    const QVariant savedVerticalUnits = verticalUnits->rawValue();
    const QVariant savedSpeedUnits = speedUnits->rawValue();
    const auto restoreUnits = qScopeGuard([&]() {
        horizontalUnits->setRawValue(savedHorizontalUnits);
        verticalUnits->setRawValue(savedVerticalUnits);
        speedUnits->setRawValue(savedSpeedUnits);
    });
    horizontalUnits->setRawValue(UnitsSettings::HorizontalDistanceUnitsMeters);
    verticalUnits->setRawValue(UnitsSettings::VerticalDistanceUnitsMeters);
    speedUnits->setRawValue(UnitsSettings::SpeedUnitsMetersPerSecond);

    ParameterManager* const parameterManager = vehicle()->parameterManager();
    for (auto it = params.cbegin(); it != params.cend(); ++it) {
        QVERIFY2(parameterManager->parameterExists(ParameterManager::defaultComponentId, it.key()), qPrintable(it.key()));
        Fact* const fact = parameterManager->getParameter(ParameterManager::defaultComponentId, it.key());
        if (fact->rawValue() == it.value()) {
            continue;
        }
        // The test ends with no write in flight, which would fail once the link is gone
        QSignalSpy ackSpy(fact, &Fact::vehicleUpdated);
        QVERIFY(ackSpy.isValid());
        const bool rebootNotice = fact->vehicleRebootRequired();
        if (rebootNotice) {
            qgcApp()->resetRebootMessageDebounce();
            expectAppMessage(QRegularExpression(QStringLiteral("Vehicle reboot required for changes to take effect")));
        }
        fact->setRawValue(it.value());
        QVERIFY(ackSpy.wait(TestTimeout::mediumMs()));
        if (rebootNotice) {
            verifyExpectedLogMessage();
        }
    }

    VehicleComponent* const vehicleComponent = _component(component);
    QVERIFY2(vehicleComponent, qPrintable(component));

    QStringList expectedCaptions;
    for (const QString& item : expectedItems) {
        expectedCaptions.append(item.section(QLatin1Char('='), 0, 0));
    }
    QStringList actualItems;
    for (const VehicleSummaryItem& item : vehicleComponent->summaryItems()) {
        if (expectedCaptions.contains(item.caption)) {
            actualItems.append(_describe(item));
        }
    }

    QCOMPARE(actualItems, expectedItems);
}

// The Summary page binds to summaryItems, so a component has to announce each change to the values it shows
void APMSummaryItemsTest::_summaryItemsChangedWithParameter()
{
    VehicleComponent* const failsafes = _component(QStringLiteral("Failsafes"));
    QVERIFY(failsafes);
    QSignalSpy changedSpy(failsafes, &VehicleComponent::summaryItemsChanged);
    QVERIFY(changedSpy.isValid());

    Fact* const throttleFailsafe = vehicle()->parameterManager()->getParameter(ParameterManager::defaultComponentId, QStringLiteral("FS_THR_ENABLE"));
    QSignalSpy ackSpy(throttleFailsafe, &Fact::vehicleUpdated);
    QVERIFY(ackSpy.isValid());
    throttleFailsafe->setRawValue(throttleFailsafe->rawValue().toInt() == 1 ? 3 : 1);

    QCOMPARE(changedSpy.count(), 1);
    QVERIFY(ackSpy.wait(TestTimeout::mediumMs()));
}
