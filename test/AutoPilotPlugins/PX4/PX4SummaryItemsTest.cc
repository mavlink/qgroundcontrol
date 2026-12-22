#include "PX4SummaryItemsTest.h"

#include <QtTest/QSignalSpy>

#include "AutoPilotPlugin.h"
#include "Fact.h"
#include "ParameterManager.h"
#include "QGCApplication.h"
#include "RAIIFixtures.h"
#include "SettingsManager.h"
#include "UnitsSettings.h"
#include "Vehicle.h"
#include "VehicleComponent.h"

UT_REGISTER_TEST(PX4SummaryItemsTest, TestLabel::Integration, TestLabel::Vehicle)

/// Expected "caption=value:state" items keyed by component name. Named so QFETCH can take it.
using PX4SummaryItemsByComponent = QMap<QString, QStringList>;

namespace {

QString describe(const VehicleSummaryItem& item)
{
    static const QStringList stateNames{QStringLiteral("Normal"), QStringLiteral("Attention"), QStringLiteral("Muted")};
    return QStringLiteral("%1=%2:%3").arg(item.caption, item.value, stateNames.value(item.state));
}

}  // namespace

VehicleComponent* PX4SummaryItemsTest::_component(const QString& name) const
{
    for (const QVariant& variant : vehicle()->autopilotPlugin()->vehicleComponents()) {
        auto* const component = variant.value<VehicleComponent*>();
        if (component && component->name() == name) {
            return component;
        }
    }

    return nullptr;
}

// Only the captions in expectedItems are compared, so a row does not depend on rows it is not about, such as the
// firmware version MockLink reports. The vehicle starts with the PX4MockLink parameters: calibrated sensors, no RC
// mapping and RC input optional (COM_RC_IN_MODE 1), a 4S battery, and mode selection, boot mode and collision
// prevention off. Each row connects a vehicle, so a row covers one state of as many components as it can.
void PX4SummaryItemsTest::_summaryItems_data()
{
    QTest::addColumn<QVariantMap>("params");
    QTest::addColumn<PX4SummaryItemsByComponent>("expectedItems");

    // MockLink has the PX4 v1.18 DShot parameters: no DSHOT_BIDIR_EN or MOT_POLE_COUNT, a pole count per motor
    QTest::newRow("defaults")
        << QVariantMap{}
        << PX4SummaryItemsByComponent{
               {"Collision", {"Collision Prevention=Disabled:Muted"}},
               {"Return & Land", {"RTL Climb To=30.0 m:Normal", "RTL, Then=Land immediately:Normal"}},
               {"Sensors", {"Compass 0=Ready:Normal", "Compass 1=Ready:Normal", "Gyro=Ready:Normal", "Accelerometer=Ready:Normal"}},
               {"Radio", {"Roll=Setup required:Muted", "Aux1=Disabled:Muted"}},
               {"Battery", {"Battery Full=4.05 V:Normal", "Battery Empty=3.60 V:Normal", "Number of Cells=4:Normal"}},
               {"Flight Modes", {"Mode selection=Not assigned:Muted"}},
               {"ESC", {"Output=PWM:Normal"}},
           };
    QTest::newRow("set up differently")
        << QVariantMap{{"CP_DIST", 5},      {"RTL_LAND_DELAY", 20},        {"CAL_MAG0_ID", 0},   {"CAL_MAG1_ID", 0},
                       {"CAL_GYRO0_ID", 0}, {"COM_RC_IN_MODE", 0},         {"RC_MAP_PITCH", 2},  {"SYS_AUTOSTART", 0},
                       {"BAT1_N_CELLS", 0}, {"RC_MAP_FLTM_BTN", 0b110000}, {"PWM_MAIN_TIM0", -3}}
        << PX4SummaryItemsByComponent{
               {"Collision", {"Collision Prevention=5.000 m:Normal"}},
               {"Return & Land", {"RTL Climb To=30.0 m:Normal", "RTL, Then=Loiter and land after specified time:Normal", "Loiter Alt=10.0 m:Normal", "Land Delay=20.0 s:Normal"}},
               {"Sensors", {"Compass 0=Setup required:Attention", "Gyro=Setup required:Attention", "Accelerometer=Ready:Normal"}},
               {"Radio", {"Roll=Setup required:Attention", "Pitch=2:Normal", "Aux1=Disabled:Muted"}},
               {"Airframe", {"System ID=1:Normal", "Airframe type=Setup required:Attention", "Vehicle=Setup required:Attention"}},
               {"Battery", {"Number of Cells=0:Attention"}},
               {"Flight Modes", {"Mode selection=Buttons on Ch 5, Ch 6:Normal"}},
               {"ESC", {"Output=DShot:Normal", "Bidirectional DShot=Disabled:Muted", "Motor Poles=14:Normal"}},
           };
    QTest::newRow("second battery disabled")
        << QVariantMap{{"RTL_LAND_DELAY", -1}, {"BAT2_SOURCE", -1}, {"RC_MAP_FLTM_BTN", 1}, {"COM_FLTMODE2", 100}, {"PWM_MAIN_TIM0", -6}, {"DSHOT_MOT_POL2", 12}}
        << PX4SummaryItemsByComponent{
               {"Return & Land", {"RTL, Then=Loiter and do not land:Normal", "Loiter Alt=10.0 m:Normal"}},
               {"Battery", {"Battery Full=4.05 V:Normal", "Battery Empty=3.60 V:Normal", "Number of Cells=4:Normal"}},
               {"Flight Modes", {"Flight Mode 2=External Mode 1 (not running):Normal"}},
               {"ESC", {"Output=DShot:Normal", "Bidirectional DShot=Enabled:Normal", "Motor Poles=Mixed:Normal"}},
           };
    QTest::newRow("second battery disabled, CAN filtered")
        << QVariantMap{{"BAT2_SOURCE", -1}, {"UAVCAN_ENABLE", 2}, {"UAVCAN_SUB_BAT", 2}}
        << PX4SummaryItemsByComponent{
               {"Battery", {"Full=4.05 V:Normal", "Empty=3.60 V:Normal", "Number of Cells=4:Normal", "Full=N/A:Muted", "Empty=N/A:Muted", "Number of Cells=N/A:Muted"}},
           };
}

void PX4SummaryItemsTest::_summaryItems()
{
    QFETCH(QVariantMap, params);
    QFETCH(PX4SummaryItemsByComponent, expectedItems);

    UnitsSettings* const unitsSettings = SettingsManager::instance()->unitsSettings();
    TestFixtures::SettingsFixture saved;
    saved.setFactValue(unitsSettings->horizontalDistanceUnits(), UnitsSettings::HorizontalDistanceUnitsMeters);
    saved.setFactValue(unitsSettings->verticalDistanceUnits(), UnitsSettings::VerticalDistanceUnitsMeters);

    ParameterManager* const parameterManager = vehicle()->parameterManager();
    for (auto it = params.cbegin(); it != params.cend(); ++it) {
        // PX4 only streams the parameters it uses, such as the second battery's, so ask for the others
        if (!parameterManager->parameterExists(ParameterManager::defaultComponentId, it.key())) {
            parameterManager->refreshParameter(ParameterManager::defaultComponentId, it.key(), false);
            QTRY_VERIFY_WITH_TIMEOUT(parameterManager->parameterExists(ParameterManager::defaultComponentId, it.key()), TestTimeout::mediumMs());
        }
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

    for (const auto& [component, expected] : expectedItems.asKeyValueRange()) {
        const VehicleComponent* const vehicleComponent = _component(component);
        QVERIFY2(vehicleComponent, qPrintable(component));

        QStringList expectedCaptions;
        for (const QString& item : expected) {
            expectedCaptions.append(item.section(QLatin1Char('='), 0, 0));
        }
        QStringList actualItems;
        for (const VehicleSummaryItem& item : vehicleComponent->summaryItems()) {
            if (expectedCaptions.contains(item.caption)) {
                actualItems.append(describe(item));
            }
        }
        QVERIFY2(actualItems == expected, qPrintable(QStringLiteral("%1: %2").arg(component, actualItems.join(QStringLiteral(", ")))));
    }
}

// The Summary page binds to summaryItems, so a component has to announce each change to the values it shows
void PX4SummaryItemsTest::_summaryItemsChangedWithParameter()
{
    VehicleComponent* const collision = _component(QStringLiteral("Collision"));
    QVERIFY(collision);
    QSignalSpy changedSpy(collision, &VehicleComponent::summaryItemsChanged);
    QVERIFY(changedSpy.isValid());

    Fact* const distance = vehicle()->parameterManager()->getParameter(ParameterManager::defaultComponentId, QStringLiteral("CP_DIST"));
    QSignalSpy ackSpy(distance, &Fact::vehicleUpdated);
    QVERIFY(ackSpy.isValid());
    distance->setRawValue(7);

    QCOMPARE(changedSpy.count(), 1);
    QVERIFY(ackSpy.wait(TestTimeout::mediumMs()));
}

// PX4 only streams the parameters of the batteries it uses, so battery parameters can arrive after the first download
void PX4SummaryItemsTest::_summaryItemsChangedWhenBatteryFactAdded()
{
    VehicleComponent* const battery = _component(QStringLiteral("Battery"));
    QVERIFY(battery);
    QSignalSpy changedSpy(battery, &VehicleComponent::summaryItemsChanged);
    QSignalSpy setupSpy(battery, &VehicleComponent::setupCompleteChanged);
    QVERIFY(changedSpy.isValid());
    QVERIFY(setupSpy.isValid());

    ParameterManager* const parameterManager = vehicle()->parameterManager();
    Fact* const source = parameterManager->getParameter(ParameterManager::defaultComponentId, QStringLiteral("BAT1_SOURCE"));
    emit parameterManager->factAdded(vehicle()->defaultComponentId(), source);

    QVERIFY(changedSpy.count() >= 1);
    QVERIFY(setupSpy.count() >= 1);
}

// The Summary page lists the components that require setup, and Radio only does when RC input is not optional
void PX4SummaryItemsTest::_requiresSetupChangedWithParameter()
{
    VehicleComponent* const radio = _component(QStringLiteral("Radio"));
    QVERIFY(radio);
    QVERIFY(!radio->requiresSetup());
    QSignalSpy changedSpy(radio, &VehicleComponent::requiresSetupChanged);
    QVERIFY(changedSpy.isValid());

    ParameterManager* const parameterManager = vehicle()->parameterManager();
    Fact* const rcInputMode = parameterManager->getParameter(ParameterManager::defaultComponentId, QStringLiteral("COM_RC_IN_MODE"));
    QSignalSpy ackSpy(rcInputMode, &Fact::vehicleUpdated);
    QVERIFY(ackSpy.isValid());
    const bool rebootNotice = rcInputMode->vehicleRebootRequired();
    if (rebootNotice) {
        qgcApp()->resetRebootMessageDebounce();
        expectAppMessage(QRegularExpression(QStringLiteral("Vehicle reboot required for changes to take effect")));
    }
    rcInputMode->setRawValue(0);

    QCOMPARE(changedSpy.count(), 1);
    QVERIFY(radio->requiresSetup());
    QVERIFY(ackSpy.wait(TestTimeout::mediumMs()));
    if (rebootNotice) {
        verifyExpectedLogMessage();
    }
}
