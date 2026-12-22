#include "MissionCommandTreeEditorTest.h"

#include <utility>

#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>

#include "AppSettings.h"
#include "FirmwarePlugin.h"
#include "FirmwarePluginManager.h"
#include "Fixtures/RAIIFixtures.h"
#include "PlanMasterController.h"
#include "QGCCorePlugin.h"
#include "SettingsManager.h"
#include "SimpleMissionItem.h"

void MissionCommandTreeEditorTest::_testEditors_data()
{
    QTest::addColumn<QGCMAVLinkTypes::FirmwareClass_t>("firmwareClass");
    QTest::addColumn<QGCMAVLinkTypes::VehicleClass_t>("vehicleClass");

    for (const QGCMAVLink::FirmwareClass_t firmwareClass : QGCMAVLink::allFirmwareClasses()) {
        for (const QGCMAVLink::VehicleClass_t vehicleClass : QGCMAVLink::allVehicleClasses()) {
            QTest::addRow("%s %s", qPrintable(QGCMAVLink::firmwareClassToString(firmwareClass)), qPrintable(QGCMAVLink::vehicleClassToUserVisibleString(vehicleClass)))
                << firmwareClass << vehicleClass;
        }
    }
}

void MissionCommandTreeEditorTest::_testEditors()
{
    // RTL_CONE_SLOPE has an invalid enum value of 0 in ArduPilot metadata; skip warning is expected.
    ignoreLogMessage("FirmwarePlugin.ParameterMetaData", QtWarningMsg, QRegularExpression("Skipping invalid enum value"));
    QFETCH(QGCMAVLinkTypes::FirmwareClass_t, firmwareClass);
    QFETCH(QGCMAVLinkTypes::VehicleClass_t, vehicleClass);

    TestFixtures::SettingsFixture saved;
    AppSettings* const appSettings = SettingsManager::instance()->appSettings();
    saved.setFactValue(appSettings->offlineEditingFirmwareClass(), firmwareClass);
    saved.setFactValue(appSettings->offlineEditingVehicleClass(), vehicleClass);

    PlanMasterController masterController;
    FirmwarePluginManager* const pluginManager = FirmwarePluginManager::instance();
    const MAV_TYPE vehicleType = QGCMAVLink::vehicleClassToMavType(vehicleClass);
    QList<MAV_CMD> commands = pluginManager->firmwarePluginForAutopilot(QGCMAVLink::firmwareClassToAutopilot(firmwareClass), vehicleType)->supportedMissionCommands(vehicleClass);
    if (commands.isEmpty()) {
        commands =
            pluginManager->firmwarePluginForAutopilot(QGCMAVLink::firmwareClassToAutopilot(QGCMAVLink::FirmwareClassPX4), vehicleType)->supportedMissionCommands(vehicleClass);
    }
    QVERIFY(!commands.isEmpty());

    QVariantList missionItems;
    for (const MAV_CMD command : std::as_const(commands)) {
        SimpleMissionItem* const simpleItem = new SimpleMissionItem(&masterController, false /* flyView */, false /* forLoad */);
        simpleItem->setCommand(command);
        missionItems.append(QVariant::fromValue(simpleItem));
    }

    QQmlApplicationEngine* const qmlAppEngine = QGCCorePlugin::instance()->createQmlApplicationEngine(this);
    const auto destroyEngine = qScopeGuard([qmlAppEngine]() { QGCCorePlugin::instance()->destroyQmlApplicationEngine(qmlAppEngine); });
    qmlAppEngine->rootContext()->setContextProperty("planMasterController", &masterController);
    qmlAppEngine->rootContext()->setContextProperty("missionItems", missionItems);
    qmlAppEngine->load(QUrl(QStringLiteral("qrc:/qml/MissionCommandTreeEditorTestWindow.qml")));
    QCOMPARE(qmlAppEngine->rootObjects().size(), 1);
    QTRY_COMPARE_WITH_TIMEOUT(qmlAppEngine->rootObjects().constFirst()->property("loadedEditorCount").toInt(), missionItems.size(), TestTimeout::mediumMs());
}

UT_REGISTER_TEST(MissionCommandTreeEditorTest, TestLabel::Integration, TestLabel::MissionManager)
