#include "MissionCommandTreeEditorTest.h"

#include <memory>
#include <utility>

#include <QtCore/QRegularExpression>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>

#include "AppSettings.h"
#include "FirmwarePlugin.h"
#include "FirmwarePluginManager.h"
#include "PlanMasterController.h"
#include "QGCCorePlugin.h"
#include "SettingsManager.h"
#include "SimpleMissionItem.h"

void MissionCommandTreeEditorTest::initTestCase()
{
    UnitTest::initTestCase();
    _engine = QGCCorePlugin::instance()->createQmlApplicationEngine(this);
    QVERIFY(_engine);
}

void MissionCommandTreeEditorTest::cleanupTestCase()
{
    if (_engine) {
        QGCCorePlugin::instance()->destroyQmlApplicationEngine(_engine);
        _engine = nullptr;
    }
    UnitTest::cleanupTestCase();
}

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

    AppSettings* const appSettings = SettingsManager::instance()->appSettings();
    appSettings->offlineEditingFirmwareClass()->setRawValue(firmwareClass);
    appSettings->offlineEditingVehicleClass()->setRawValue(vehicleClass);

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

    QQmlContext context(_engine->rootContext());
    context.setContextProperty(QStringLiteral("planMasterController"), &masterController);
    context.setContextProperty(QStringLiteral("missionItems"), missionItems);
    QQmlComponent component(_engine, QUrl(QStringLiteral("qrc:/qml/MissionCommandTreeEditorTestWindow.qml")));
    const std::unique_ptr<QObject> window(component.create(&context));
    QVERIFY2(window, qPrintable(component.errorString()));
    QTRY_COMPARE_WITH_TIMEOUT(window->property("loadedEditorCount").toInt(), missionItems.size(), TestTimeout::mediumMs());
}

UT_REGISTER_TEST(MissionCommandTreeEditorTest)
