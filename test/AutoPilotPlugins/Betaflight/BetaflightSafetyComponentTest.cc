#include "BetaflightSafetyComponentTest.h"

#include <QtCore/QFile>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "AutoPilotPlugin.h"
#include "Fact.h"
#include "ParameterManager.h"
#include "Vehicle.h"
#include "VehicleComponent.h"

UT_REGISTER_TEST(BetaflightSafetyComponentTest, TestLabel::Integration, TestLabel::Vehicle)

VehicleComponent* BetaflightSafetyComponentTest::_safetyComponent() const
{
    for (const QVariant& componentVariant : vehicle()->autopilotPlugin()->vehicleComponents()) {
        VehicleComponent* const component = componentVariant.value<VehicleComponent*>();
        if (component->name() == QStringLiteral("Safety")) {
            return component;
        }
    }
    return nullptr;
}

void BetaflightSafetyComponentTest::_setupHasSafetyPage()
{
    QStringList names;
    for (const QVariant& componentVariant : vehicle()->autopilotPlugin()->vehicleComponents()) {
        names += componentVariant.value<VehicleComponent*>()->name();
    }
    QCOMPARE(names, QStringList({QStringLiteral("Safety"), QStringLiteral("Joystick")}));

    VehicleComponent* const safety = _safetyComponent();
    QVERIFY(safety);
    const QList<VehicleSummaryItem> items = safety->summaryItems();
    QCOMPARE(items.count(), 3);
    QCOMPARE(items[0].value, QStringLiteral("OFF"));
    QCOMPARE(items[0].state, VehicleSummaryItem::Muted);
    QCOMPARE(items[1].value, QStringLiteral("DISABLE"));
    QCOMPARE(items[1].state, VehicleSummaryItem::Muted);
    QCOMPARE(items[2].caption, QStringLiteral("Geofence"));
    QCOMPARE(items[2].value, QStringLiteral("Disabled"));
    QCOMPARE(items[2].state, VehicleSummaryItem::Muted);
}

void BetaflightSafetyComponentTest::_safetyPageProperties()
{
    VehicleComponent* const safety = _safetyComponent();
    QVERIFY(safety);
    QVERIFY(!safety->description().isEmpty());
    QVERIFY(QFile::exists(QLatin1Char(':') + safety->iconResource()));
    QVERIFY(safety->searchKeywords().contains(QStringLiteral("Failsafe")));
    QVERIFY(QFile::exists(safety->setupSource().toString().mid(3)));
    QVERIFY(!safety->requiresSetup());
    QVERIFY(safety->setupComplete());
    QVERIFY(safety->summaryQmlSource().isEmpty());
    QVERIFY(safety->allowSetupWhileArmed());
    QVERIFY(safety->allowSetupWhileFlying());
    QVERIFY(vehicle()->autopilotPlugin()->prerequisiteSetup(safety).isEmpty());
}

void BetaflightSafetyComponentTest::_summaryFollowsParameters()
{
    VehicleComponent* const safety = _safetyComponent();
    QVERIFY(safety);
    QSignalSpy changedSpy(safety, &VehicleComponent::summaryItemsChanged);
    QVERIFY(changedSpy.isValid());

    struct Change
    {
        const char* parameter;
        int value;
        int item;
        const char* expected;
    };

    constexpr Change changes[] = {
        {"GCS_FS_ACTION", 1, 0, "AUTO-LAND"},
        {"AP_RX_LOSS", 1, 1, "CONTINUE"},
        {"AP_MAX_DIST", 500, 2, "LAND"},
        {"AP_FENCE_ACTION", 1, 2, "RTH"},
    };
    for (const Change& change : changes) {
        changedSpy.clear();
        QVERIFY_NO_FAILURE(setVehicleParameter(vehicle()->parameterManager()->getParameter(ParameterManager::defaultComponentId, QLatin1String(change.parameter)), change.value));
        QCOMPARE(changedSpy.count(), 1);
        const VehicleSummaryItem item = safety->summaryItems().at(change.item);
        QCOMPARE(item.value, QLatin1String(change.expected));
        QCOMPARE(item.state, VehicleSummaryItem::Normal);
    }
}
