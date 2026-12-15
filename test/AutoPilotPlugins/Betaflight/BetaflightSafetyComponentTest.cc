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

    Fact* const gcsAction = vehicle()->parameterManager()->getParameter(ParameterManager::defaultComponentId, QStringLiteral("GCS_FS_ACTION"));
    QSignalSpy ackSpy(gcsAction, &Fact::vehicleUpdated);
    QVERIFY(ackSpy.isValid());
    gcsAction->setRawValue(1);

    QCOMPARE(changedSpy.count(), 1);
    const QList<VehicleSummaryItem> items = safety->summaryItems();
    QCOMPARE(items[0].value, QStringLiteral("AUTO-LAND"));
    QCOMPARE(items[0].state, VehicleSummaryItem::Normal);
    QVERIFY(ackSpy.wait(TestTimeout::mediumMs()));

    ParameterManager* const parameterManager = vehicle()->parameterManager();
    Fact* const rxLoss = parameterManager->getParameter(ParameterManager::defaultComponentId, QStringLiteral("AP_RX_LOSS"));
    QSignalSpy rxAckSpy(rxLoss, &Fact::vehicleUpdated);
    QVERIFY(rxAckSpy.isValid());
    rxLoss->setRawValue(1);

    QCOMPARE(changedSpy.count(), 2);
    const QList<VehicleSummaryItem> rxItems = safety->summaryItems();
    QCOMPARE(rxItems[1].value, QStringLiteral("CONTINUE"));
    QCOMPARE(rxItems[1].state, VehicleSummaryItem::Normal);
    QVERIFY(rxAckSpy.wait(TestTimeout::mediumMs()));

    Fact* const fenceDistance = parameterManager->getParameter(ParameterManager::defaultComponentId, QStringLiteral("AP_MAX_DIST"));
    QSignalSpy fenceDistanceAckSpy(fenceDistance, &Fact::vehicleUpdated);
    QVERIFY(fenceDistanceAckSpy.isValid());
    fenceDistance->setRawValue(500);

    QCOMPARE(changedSpy.count(), 3);
    const QList<VehicleSummaryItem> enabledFenceItems = safety->summaryItems();
    QCOMPARE(enabledFenceItems[2].value, QStringLiteral("LAND"));
    QCOMPARE(enabledFenceItems[2].state, VehicleSummaryItem::Normal);
    QVERIFY(fenceDistanceAckSpy.wait(TestTimeout::mediumMs()));

    Fact* const fenceAction = parameterManager->getParameter(ParameterManager::defaultComponentId, QStringLiteral("AP_FENCE_ACTION"));
    QSignalSpy fenceActionAckSpy(fenceAction, &Fact::vehicleUpdated);
    QVERIFY(fenceActionAckSpy.isValid());
    fenceAction->setRawValue(1);

    QCOMPARE(changedSpy.count(), 4);
    const QList<VehicleSummaryItem> returnFenceItems = safety->summaryItems();
    QCOMPARE(returnFenceItems[2].value, QStringLiteral("RTH"));
    QCOMPARE(returnFenceItems[2].state, VehicleSummaryItem::Normal);
    QVERIFY(fenceActionAckSpy.wait(TestTimeout::mediumMs()));
}
