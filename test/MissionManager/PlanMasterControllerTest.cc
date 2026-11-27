#include "PlanMasterControllerTest.h"

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>
#include <QtCore/QTemporaryDir>
#include <QtTest/QSignalSpy>

#include "AppSettings.h"
#include "FileFixtures.h"
#include "GeoFenceController.h"
#include "MissionController.h"
#include "MissionManager.h"
#include "MultiSignalSpy.h"
#include "MultiVehicleManager.h"
#include "PlanMasterController.h"
#include "QGCFormat.h"
#include "QGCMapCircle.h"
#include "QGCMapPolygon.h"
#include "QGroundControlQmlGlobal.h"
#include "QmlObjectListModel.h"
#include "RallyPoint.h"
#include "RallyPointController.h"
#include "RallyPointManager.h"
#include "SettingsManager.h"
#include "SimpleMissionItem.h"
#include "SurveyPlanCreator.h"
#include "TakeoffMissionItem.h"
#include "Vehicle.h"
#include "VisualMissionItem.h"

void PlanMasterControllerTest::init()
{
    UnitTest::init();
    MultiVehicleManager::instance()->init();
    _masterController = new PlanMasterController(this);
    _masterController->setFlyView(false);
    _masterController->start();
}

void PlanMasterControllerTest::cleanup()
{
    delete _masterController;
    _masterController = nullptr;
    _disconnectMockLink();
    UnitTest::cleanup();
}

void PlanMasterControllerTest::_testMissionPlannerFileLoad()
{
    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    QCOMPARE(_masterController->missionController()->visualItems()->count(), 6);
}

void PlanMasterControllerTest::_testManualTestPlansLoad_data()
{
    QTest::addColumn<QString>("planPath");

    const QDir plansDir(QStringLiteral(":/unittest/manualTestPlans"));
    const QStringList planFiles = plansDir.entryList({QStringLiteral("*.plan")}, QDir::Files);
    QVERIFY(!planFiles.isEmpty());
    for (const QString& planFile : planFiles) {
        QTest::newRow(qPrintable(planFile)) << plansDir.filePath(planFile);
    }
}

// test/plans are hand-loaded for manual testing, so they must stay loadable
void PlanMasterControllerTest::_testManualTestPlansLoad()
{
    QFETCH(QString, planPath);

    _masterController->loadFromFile(planPath);

    QCOMPARE(_masterController->currentPlanFile(), planPath);
    QVERIFY(_masterController->missionController()->visualItems()->count() > 1);
}

void PlanMasterControllerTest::_testTakeoffTextFileLoad_data()
{
    QTest::addColumn<int>("firmwareClass");
    QTest::addColumn<int>("vehicleClass");
    QTest::addColumn<int>("takeoffCommand");

    QTest::newRow("ArduPilot takeoff")
        << int(QGCMAVLink::FirmwareClassArduPilot) << int(QGCMAVLink::VehicleClassMultiRotor) << int(MAV_CMD_NAV_TAKEOFF);
    QTest::newRow("PX4 VTOL multicopter takeoff")
        << int(QGCMAVLink::FirmwareClassPX4) << int(QGCMAVLink::VehicleClassVTOL) << int(MAV_CMD_NAV_TAKEOFF);
    QTest::newRow("PX4 VTOL takeoff")
        << int(QGCMAVLink::FirmwareClassPX4) << int(QGCMAVLink::VehicleClassVTOL) << int(MAV_CMD_NAV_VTOL_TAKEOFF);
}

void PlanMasterControllerTest::_testTakeoffTextFileLoad()
{
    QFETCH(int, firmwareClass);
    QFETCH(int, vehicleClass);
    QFETCH(int, takeoffCommand);

    // Plain-text mission file with home position, takeoff and one waypoint (#13167)
    const QByteArray takeoffMission = QByteArray(
        "QGC WPL 110\r\n"
        "0\t1\t0\t16\t0\t0\t0\t0\t34.577822\t-112.469101\t584.380005\t1\r\n"
        "1\t0\t3\t") + QByteArray::number(takeoffCommand) + QByteArray(
        "\t20.000000\t0.000000\t0.000000\t0.000000\t0.000000\t0.000000\t30.000000\t1\r\n"
        "2\t0\t3\t16\t0.000000\t0.000000\t0.000000\t0.000000\t34.469587\t-112.534801\t90.000000\t1\r\n");

    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString filename = tempDir.filePath(QStringLiteral("TakeoffMission.waypoints"));
    QFile file(filename);
    // No QIODevice::Text: write the CRLF line endings verbatim on all platforms to match
    // the original repro file from the issue.
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.write(takeoffMission) != -1);
    file.close();

    SettingsManager::instance()->appSettings()->offlineEditingFirmwareClass()->setRawValue(firmwareClass);
    SettingsManager::instance()->appSettings()->offlineEditingVehicleClass()->setRawValue(vehicleClass);

    _masterController->loadFromFile(filename);

    QmlObjectListModel* visualItems = _masterController->missionController()->visualItems();
    QCOMPARE(visualItems->count(), 3); // Mission settings, takeoff, waypoint

    // The original bug caused the takeoff item to consume the following waypoint line,
    // resulting in a single takeoff item carrying the waypoint's values.
    TakeoffMissionItem* takeoffItem = visualItems->value<TakeoffMissionItem*>(1);
    QVERIFY(takeoffItem);
    QCOMPARE(static_cast<MAV_CMD>(takeoffItem->command()), static_cast<MAV_CMD>(takeoffCommand));
    QCOMPARE(takeoffItem->missionItem().param7(), 30.0);

    SimpleMissionItem* waypointItem = visualItems->value<SimpleMissionItem*>(2);
    QVERIFY(waypointItem);
    QVERIFY(!waypointItem->isTakeoffItem());
    QCOMPARE(static_cast<MAV_CMD>(waypointItem->command()), MAV_CMD_NAV_WAYPOINT);
    QCOMPARE(waypointItem->missionItem().param7(), 90.0);
}

void PlanMasterControllerTest::_testActiveVehicleChanged()
{
    // The test emits missionManager->error() twice to verify signal propagation.
    // Each emission triggers a showAppMessage debug log via PlanMasterController and a Vehicle warning.
    ignoreLogMessage("API.QGCApplication.AppMessage", QtDebugMsg,
                     QRegularExpression("Mission transfer failed"));
    ignoreLogMessage("Vehicle.Vehicle", QtWarningMsg, QRegularExpression("Mission transfer failed"));
    // There was a defect where the PlanMasterController would, upon a new active vehicle,
    // overzelously disconnect all subscribers interested in the outgoing active vechicle.
    Vehicle* outgoingManagerVehicle = _masterController->managerVehicle();
    // spyMissionManager emulates a subscriber that should not be disconnected when
    // the active vehicle changes
    MultiSignalSpy spyMissionManager;
    spyMissionManager.init(outgoingManagerVehicle->missionManager());
    MultiSignalSpy spyMasterController;
    spyMasterController.init(_masterController);
    // Since MissionManager works with actual vehicles (which we don't have in the test cycle)
    // we have to be a bit creative emulating a signal emitted by a MissionManager.
    emit outgoingManagerVehicle->missionManager()->error(0, "");
    QVERIFY(spyMissionManager.onlyEmittedOnce("error"));
    spyMissionManager.clearSignal("error");
    QVERIFY(spyMissionManager.noneEmitted());

    _connectMockLink(MAV_AUTOPILOT_PX4);
    QVERIFY(spyMasterController.emittedOnce("managerVehicleChanged"));

    emit outgoingManagerVehicle->missionManager()->error(0, "");
    // This signal was affected by the defect - it wouldn't reach the subscriber. Here
    // we make sure it does.
    QVERIFY(spyMissionManager.onlyEmittedOnce("error"));
}

void PlanMasterControllerTest::_testDirtyFlagsMatrix_data()
{
    // Dirty-state transition matrix ("unchanged" means preserve prior value):
    //
    // | State \ Action | Upload OK | Clear | SaveDirty=true | Load plan | Save file OK | Clear save-dirty | Download w/ items | Download empty |
    // |----------------|-----------|-------|----------------|-----------|--------------|------------------|-------------------|----------------|
    // | dirtyForSave   | unchanged | false | true           | false     | false        | false            | false             | false          |
    // | dirtyForUpload | false     | false | true           | true      | unchanged    | unchanged        | false             | false          |

    // Data columns:
    //  - scenario: DirtyScenario enum value selecting which action path to execute
    //  - initialDirtyForSave: initial dirtyForSave state before action (DirtyStateTrue/False)
    //  - initialDirtyForUpload: initial dirtyForUpload state before action (DirtyStateTrue/False)
    //  - expectedDirtyForSave: expected final dirtyForSave state (DirtyState)
    //  - expectedDirtyForUpload: expected final dirtyForUpload state (DirtyState)

    QTest::addColumn<int>("scenario");
    QTest::addColumn<int>("initialDirtyForSave");
    QTest::addColumn<int>("initialDirtyForUpload");
    QTest::addColumn<int>("expectedDirtyForSave");
    QTest::addColumn<int>("expectedDirtyForUpload");

    struct ScenarioExpectation {
        DirtyScenario scenario;
        const char* name;
        DirtyState expectedDirtyForSave;
        DirtyState expectedDirtyForUpload;
    };

    const QList<ScenarioExpectation> scenarioExpectations = {
        {UploadPreservesSaveDirty, "upload completion keeps save dirty", DirtyStateUnchanged, DirtyStateFalse},
        {UploadFalseOnPlanClear, "upload false on clear", DirtyStateFalse, DirtyStateFalse},
        {UploadTrueWhenSaveTrue, "upload true when save true", DirtyStateTrue, DirtyStateTrue},
        {UploadTrueOnNewPlanLoad, "upload true on new plan load", DirtyStateFalse, DirtyStateTrue},
        {SaveToFilePreservesUploadDirty, "saveToFile keeps upload dirty", DirtyStateFalse, DirtyStateUnchanged},
        {SaveFalseOnSuccessfulLoad, "save false on successful load", DirtyStateFalse, DirtyStateTrue},
        {ClearSaveDirtyPreservesUpload, "clear save dirty keeps upload", DirtyStateFalse, DirtyStateUnchanged},
        {DownloadWithItemsNotDirtyForSave, "download with items stays clean", DirtyStateFalse, DirtyStateFalse},
        {DownloadEmptyNotDirtyForSave, "download empty keeps save clean", DirtyStateFalse, DirtyStateFalse},
    };

    const QList<DirtyState> initialStates = {
        DirtyStateFalse,
        DirtyStateTrue,
    };

    for (const ScenarioExpectation& expectation : scenarioExpectations) {
        for (const DirtyState initialDirtyForSave : initialStates) {
            for (const DirtyState initialDirtyForUpload : initialStates) {
                DirtyState expectedDirtyForSave = expectation.expectedDirtyForSave;
                DirtyState expectedDirtyForUpload = expectation.expectedDirtyForUpload;

                if ((expectation.scenario == UploadTrueWhenSaveTrue) && (initialDirtyForSave == DirtyStateTrue)) {
                    // _setDirtyForSave(true) only drives dirtyForUpload when dirtyForSave transitions false->true.
                    // If dirtyForSave already starts true, dirtyForUpload is preserved.
                    expectedDirtyForUpload = DirtyStateUnchanged;
                }

                const QString rowName = QStringLiteral("%1 [init save=%2 upload=%3]")
                                            .arg(expectation.name)
                                            .arg(initialDirtyForSave == DirtyStateTrue ? QStringLiteral("true") : QStringLiteral("false"))
                                            .arg(initialDirtyForUpload == DirtyStateTrue ? QStringLiteral("true") : QStringLiteral("false"));
                QTest::newRow(rowName.toLatin1().constData())
                    << +expectation.scenario
                    << +initialDirtyForSave
                    << +initialDirtyForUpload
                    << +expectedDirtyForSave
                    << +expectedDirtyForUpload;
            }
        }
    }
}

void PlanMasterControllerTest::_testDirtyFlagsMatrix()
{
    QFETCH(int, scenario);
    QFETCH(int, initialDirtyForSave);
    QFETCH(int, initialDirtyForUpload);
    QFETCH(int, expectedDirtyForSave);
    QFETCH(int, expectedDirtyForUpload);

    QVERIFY(initialDirtyForSave != DirtyStateUnchanged);
    QVERIFY(initialDirtyForUpload != DirtyStateUnchanged);

    // Pre-load items for scenarios that need containsItems() == true
    if (scenario == DownloadWithItemsNotDirtyForSave) {
        _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    }

    const auto dirtyStateToBool = [](int state) -> bool {
        switch (state) {
        case DirtyStateFalse:
            return false;
        case DirtyStateTrue:
            return true;
        default:
            Q_ASSERT(false); // Invalid test data
            return false;
        }
    };

    _masterController->_setDirtyForSaveUnitTest(dirtyStateToBool(initialDirtyForSave));
    _masterController->_setDirtyForUploadUnitTest(dirtyStateToBool(initialDirtyForUpload));

    const bool initialDirtyForSaveBool = _masterController->dirtyForSave();
    const bool initialDirtyForUploadBool = _masterController->dirtyForUpload();

    QSignalSpy dirtyForSaveChangedSpy(_masterController, &PlanMasterController::dirtyForSaveChanged);
    QSignalSpy dirtyForUploadChangedSpy(_masterController, &PlanMasterController::dirtyForUploadChanged);

    switch (scenario) {
        case UploadPreservesSaveDirty:
            _masterController->_sendSequence = PlanMasterController::SyncSequence::RallyPoints;
            _masterController->_sendRallyPointsComplete();
            break;
        case UploadFalseOnPlanClear:
            _masterController->removeAll();
            break;
        case UploadTrueWhenSaveTrue:
            _masterController->_setDirtyForSave(true);
            break;
        case UploadTrueOnNewPlanLoad:
            _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
            break;
        case SaveToFilePreservesUploadDirty: {
            const QString saveFile = QDir::temp().filePath(
                QStringLiteral("qgc_planmaster_test_%1.plan").arg(QDateTime::currentMSecsSinceEpoch()));
            QVERIFY(_masterController->saveToFile(saveFile));
            QFile::remove(saveFile);
            break;
        }
        case SaveFalseOnSuccessfulLoad:
            _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
            break;
        case ClearSaveDirtyPreservesUpload:
            _masterController->_setDirtyForSave(false);
            break;
        case DownloadWithItemsNotDirtyForSave: {
            QVERIFY(_masterController->containsItems());
            _masterController->_loadSequence = PlanMasterController::SyncSequence::RallyPoints;
            _masterController->_loadRallyPointsComplete();
            break;
        }
        case DownloadEmptyNotDirtyForSave: {
            QVERIFY(!_masterController->containsItems());
            _masterController->_loadSequence = PlanMasterController::SyncSequence::RallyPoints;
            _masterController->_loadRallyPointsComplete();
            break;
        }
    }

    const auto resolveExpected = [](int expectedState, bool unchangedValue) -> bool {
        switch (expectedState) {
        case DirtyStateFalse:
            return false;
        case DirtyStateTrue:
            return true;
        case DirtyStateUnchanged:
            return unchangedValue;
        }
        return unchangedValue;
    };

    const bool expectedDirtyForSaveBool = resolveExpected(expectedDirtyForSave, initialDirtyForSaveBool);
    const bool expectedDirtyForUploadBool = resolveExpected(expectedDirtyForUpload, initialDirtyForUploadBool);
    const int expectedDirtyForSaveSignalCount = (expectedDirtyForSaveBool != initialDirtyForSaveBool) ? 1 : 0;
    const int expectedDirtyForUploadSignalCount = (expectedDirtyForUploadBool != initialDirtyForUploadBool) ? 1 : 0;

    QCOMPARE(_masterController->dirtyForSave(), expectedDirtyForSaveBool);
    QCOMPARE(_masterController->dirtyForUpload(), expectedDirtyForUploadBool);

    QCOMPARE(dirtyForSaveChangedSpy.count(), expectedDirtyForSaveSignalCount);
    QCOMPARE(dirtyForUploadChangedSpy.count(), expectedDirtyForUploadSignalCount);

    if (dirtyForSaveChangedSpy.count() > 0) {
        const QList<QVariant>& args = dirtyForSaveChangedSpy.at(dirtyForSaveChangedSpy.count() - 1);
        QCOMPARE(args.count(), 1);
        QCOMPARE(args.first().toBool(), _masterController->dirtyForSave());
    }

    if (dirtyForUploadChangedSpy.count() > 0) {
        const QList<QVariant>& args = dirtyForUploadChangedSpy.at(dirtyForUploadChangedSpy.count() - 1);
        QCOMPARE(args.count(), 1);
        QCOMPARE(args.first().toBool(), _masterController->dirtyForUpload());
    }
}

void PlanMasterControllerTest::_testFileAssociationSetOnLoad()
{
    QSignalSpy currentFileSpy(_masterController, &PlanMasterController::currentPlanFileChanged);

    // Before load, file association should be empty
    QVERIFY(_masterController->currentPlanFile().isEmpty());
    QVERIFY(_masterController->currentPlanFileName().isEmpty());

    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");

    // After successful load, the file association should be set
    QVERIFY(!_masterController->currentPlanFile().isEmpty());
    QCOMPARE(_masterController->currentPlanFileName(), QStringLiteral("MissionPlanner"));
    QVERIFY(currentFileSpy.count() >= 1);
}

void PlanMasterControllerTest::_testFailedLoadClearsFileAssociation()
{
    struct MalformedFileCase {
        const char* fileName;
        const char* contents;
    };
    const QList<MalformedFileCase> malformedCases = {
        { "Malformed.waypoints", "not a mission file" }, // Text parse failure
        { "Malformed.plan",      "{ not valid json" },   // JSON validation failure
    };

    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    for (const MalformedFileCase& malformedCase : malformedCases) {
        const QString context = QString::fromLatin1(malformedCase.fileName);

        _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
        QVERIFY2(!_masterController->currentPlanFile().isEmpty(), qPrintable(context));

        const QString malformedPath = tempDir.filePath(context);
        QFile malformedFile(malformedPath);
        QVERIFY2(malformedFile.open(QIODevice::WriteOnly), qPrintable(context));
        QVERIFY2(malformedFile.write(malformedCase.contents) != -1, qPrintable(context));
        malformedFile.close();

        // A failed load clears the file association
        expectLogMessage("API.QGCApplication.AppMessage", QtDebugMsg,
                         QRegularExpression("Error loading Plan file"));
        _masterController->loadFromFile(malformedPath);
        verifyExpectedLogMessage();

        QVERIFY2(_masterController->currentPlanFile().isEmpty(), qPrintable(context));
        QVERIFY2(_masterController->currentPlanFileName().isEmpty(), qPrintable(context));
    }
}

void PlanMasterControllerTest::_testPlanFileReadAsIs_data()
{
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<bool>("overLimit");
    QTest::addColumn<QString>("refusal");

    const QByteArray plan = TestFixtures::readFile(QStringLiteral(":/unittest/SectionTest.plan"));
    QTest::newRow("plain") << plan << false << QString();
    QTest::newRow("gzip") << TestFixtures::gzipMember(plan) << false << QStringLiteral("The content is compressed");
    QTest::newRow("over-limit") << plan << true
                                << QStringLiteral("The file is larger than %1")
                                       .arg(QGC::bigSizeToString(PlanMasterController::kMaxPlanFileBytes));
}

void PlanMasterControllerTest::_testPlanFileReadAsIs()
{
    QFETCH(QByteArray, content);
    QFETCH(bool, overLimit);
    QFETCH(QString, refusal);

    QVERIFY(!content.isEmpty());
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    // A file name may hold what looks like a placeholder of the message
    const QString planPath = tempDir.filePath(QStringLiteral("ReadAsIs%1%2.plan"));
    QVERIFY(TestFixtures::writeFile(planPath, content));
    // Sparse where the file system allows it: the plan is refused for its size, before it is read
    if (overLimit) {
        QVERIFY(QFile::resize(planPath, PlanMasterController::kMaxPlanFileBytes + 1));
    }

    if (refusal.isEmpty()) {
        _masterController->loadFromFile(planPath);
        QCOMPARE(_masterController->currentPlanFile(), planPath);
        return;
    }

    // The file is named once, as it is, by the plan loader, and the reason follows
    expectLogMessage(
        "API.QGCApplication.AppMessage", QtDebugMsg,
        QRegularExpression(QStringLiteral("Error loading Plan file \\(") + QRegularExpression::escape(planPath) +
                           QStringLiteral("\\)\\. ") + QRegularExpression::escape(refusal)));
    _masterController->loadFromFile(planPath);
    verifyExpectedLogMessage();
    QVERIFY(_masterController->currentPlanFile().isEmpty());
}

// A file that cannot be written is named as it is, also when its name holds what looks like a placeholder
void PlanMasterControllerTest::_testSaveErrorNamesFile()
{
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString planPath = tempDir.filePath(QStringLiteral("missing/Plan%1.plan"));
    const QString kmlPath = tempDir.filePath(QStringLiteral("missing/Plan%1.kml"));

    expectLogMessage("API.QGCApplication.AppMessage", QtDebugMsg,
                     QRegularExpression(QStringLiteral("Plan save error ") + QRegularExpression::escape(planPath) +
                                        QStringLiteral(" : [^%]")));
    QVERIFY(!_masterController->saveToFile(planPath));
    verifyExpectedLogMessage();

    expectLogMessage("API.QGCApplication.AppMessage", QtDebugMsg,
                     QRegularExpression(QStringLiteral("KML save error ") + QRegularExpression::escape(kmlPath) +
                                        QStringLiteral(" : [^%]")));
    _masterController->saveToKml(kmlPath);
    verifyExpectedLogMessage();
}

void PlanMasterControllerTest::_testDownloadClearsFileAssociation()
{
    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    QVERIFY(!_masterController->currentPlanFile().isEmpty());

    // Download completion replaces editor contents with the vehicle's plan, so the
    // previous file association no longer describes what is in the editor
    _masterController->_loadSequence = PlanMasterController::SyncSequence::RallyPoints;
    _masterController->_loadRallyPointsComplete();

    QVERIFY(_masterController->currentPlanFile().isEmpty());
    QVERIFY(_masterController->currentPlanFileName().isEmpty());
    QVERIFY(!_masterController->dirtyForSave());
    QVERIFY(!_masterController->dirtyForUpload());
}

void PlanMasterControllerTest::_testBackgroundSyncPreservesFileAssociation()
{
    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    QVERIFY(!_masterController->currentPlanFile().isEmpty());
    _masterController->_setDirtyForSaveUnitTest(true);

    // Manager loadComplete also fires for the automatic download at vehicle connect. When no
    // download was requested the editor contents are preserved, so the file association and
    // dirty state must survive.
    _masterController->_loadRallyPointsComplete();

    QVERIFY(!_masterController->currentPlanFile().isEmpty());
    QCOMPARE(_masterController->currentPlanFileName(), QStringLiteral("MissionPlanner"));
    QVERIFY(_masterController->dirtyForSave());
}

void PlanMasterControllerTest::_testUnrequestedSendCompletePreservesDirtyForUpload()
{
    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    QVERIFY(_masterController->dirtyForUpload());

    // Manager sendComplete can fire for sends this controller did not request (Fly view and
    // Plan view controllers share the same vehicle managers), so dirtyForUpload must survive.
    _masterController->_sendRallyPointsComplete();

    QVERIFY(_masterController->dirtyForUpload());
}

void PlanMasterControllerTest::_testStaleInitialPlanLoadRallyCompletePreservesPlan()
{
    // A rally-unsupported vehicle never emits rally loadComplete during initial connect, so the
    // sequence can still be InitialPlanLoad long after the download. A later unrelated rally
    // completion must not clear a newly opened plan.
    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    QVERIFY(!_masterController->currentPlanFile().isEmpty());

    _masterController->_loadSequence = PlanMasterController::SyncSequence::InitialPlanLoad;
    _masterController->_loadRallyPointsComplete();

    QVERIFY(!_masterController->currentPlanFile().isEmpty());
    QCOMPARE(_masterController->currentPlanFileName(), QStringLiteral("MissionPlanner"));
}

void PlanMasterControllerTest::_testShowPlanFromVehicleClearsFileAssociation()
{
    _connectMockLink(MAV_AUTOPILOT_PX4);
    QTRY_VERIFY_WITH_TIMEOUT(_masterController->managerVehicle()->initialPlanRequestComplete(), 10000);

    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    QVERIFY(!_masterController->currentPlanFile().isEmpty());

    // Showing the vehicle's plan replaces the editor contents, so the previous file
    // association no longer describes them
    _masterController->showPlanFromManagerVehicle();

    QVERIFY(_masterController->currentPlanFile().isEmpty());
    QVERIFY(!_masterController->dirtyForSave());
}

void PlanMasterControllerTest::_testFileAssociationClearedOnRemoveAll()
{
    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    QVERIFY(!_masterController->currentPlanFile().isEmpty());

    QSignalSpy currentFileSpy(_masterController, &PlanMasterController::currentPlanFileChanged);

    _masterController->removeAll();

    QVERIFY(_masterController->currentPlanFile().isEmpty());
    QVERIFY(_masterController->currentPlanFileName().isEmpty());
    QVERIFY(currentFileSpy.count() >= 1);
}

void PlanMasterControllerTest::_testFileAssociationClearedOnRemoveAllFromVehicle()
{
    _connectMockLink(MAV_AUTOPILOT_PX4);

    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    QVERIFY(!_masterController->currentPlanFile().isEmpty());

    QSignalSpy currentFileSpy(_masterController, &PlanMasterController::currentPlanFileChanged);

    _masterController->removeAllFromVehicle();

    QVERIFY(_masterController->currentPlanFile().isEmpty());
    QVERIFY(_masterController->currentPlanFileName().isEmpty());
    QVERIFY(currentFileSpy.count() >= 1);
}

void PlanMasterControllerTest::_testSaveUpdatesFileName()
{
    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    QCOMPARE(_masterController->currentPlanFileName(), QStringLiteral("MissionPlanner"));

    // Save to a completely different path
    const QString saveFile = QDir::temp().filePath(
        QStringLiteral("qgc_planmaster_rename_%1.plan").arg(QDateTime::currentMSecsSinceEpoch()));
    QVERIFY(_masterController->saveToFile(saveFile));

    // Name should now reflect the new file base name
    QCOMPARE(_masterController->currentPlanFileName(), QFileInfo(saveFile).completeBaseName());

    // Clean up
    QFile::remove(saveFile);
}

void PlanMasterControllerTest::_testTemplateModeHidesTemplatesOnPlanCreatorSelection()
{
    // Initial state: empty plan → templates shown
    QVERIFY(_masterController->showCreateFromTemplate());

    QSignalSpy spyShow(_masterController, &PlanMasterController::showCreateFromTemplateChanged);

    // User selects a plan creator (e.g. Survey) — adds items to the plan
    SurveyPlanCreator creator(_masterController);
    creator.createPlan(QGeoCoordinate(47.0, -122.0));

    QVERIFY(_masterController->containsItems());
    QVERIFY(!_masterController->showCreateFromTemplate());
    QCOMPARE(spyShow.count(), 1);
}

void PlanMasterControllerTest::_testTemplateModeHidesTemplatesOnFileLoad()
{
    // Initial state: empty plan, not manual creation → templates shown
    QVERIFY(_masterController->showCreateFromTemplate());

    QSignalSpy spyShow(_masterController, &PlanMasterController::showCreateFromTemplateChanged);

    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");

    QVERIFY(_masterController->containsItems());
    QVERIFY(!_masterController->showCreateFromTemplate());
    QCOMPARE(spyShow.count(), 1);
}

void PlanMasterControllerTest::_testTemplateModeRestoredOnRemoveAll()
{
    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    QVERIFY(!_masterController->showCreateFromTemplate());

    QSignalSpy spyShow(_masterController, &PlanMasterController::showCreateFromTemplateChanged);

    _masterController->removeAll();

    QVERIFY(!_masterController->containsItems());
    QVERIFY(_masterController->showCreateFromTemplate());
    QCOMPARE(spyShow.count(), 1);
}

void PlanMasterControllerTest::_testTemplateModeRestoredOnIndividualItemRemoval()
{
    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    QVERIFY(!_masterController->showCreateFromTemplate());

    QSignalSpy spyShow(_masterController, &PlanMasterController::showCreateFromTemplateChanged);

    _masterController->missionController()->removeAll();
    _masterController->geoFenceController()->removeAll();
    _masterController->rallyPointController()->removeAll();

    QVERIFY(!_masterController->containsItems());
    QVERIFY(_masterController->showCreateFromTemplate());
    QCOMPARE(spyShow.count(), 1);
}

void PlanMasterControllerTest::_testManualCreationHidesTemplates()
{
    // Initial state: empty plan → templates shown
    QVERIFY(_masterController->showCreateFromTemplate());
    QVERIFY(!_masterController->userSelectedManualCreation());

    QSignalSpy spyShow(_masterController, &PlanMasterController::showCreateFromTemplateChanged);
    QSignalSpy spyManual(_masterController, &PlanMasterController::userSelectedManualCreationChanged);

    // User clicks "No Template" — hides templates even though plan is empty
    _masterController->setUserSelectedManualCreation(true);

    QVERIFY(_masterController->userSelectedManualCreation());
    QVERIFY(!_masterController->showCreateFromTemplate());
    QCOMPARE(spyShow.count(), 1);
    QCOMPARE(spyManual.count(), 1);

    // Setting the same value again should not re-emit
    _masterController->setUserSelectedManualCreation(true);
    QCOMPARE(spyShow.count(), 1);
    QCOMPARE(spyManual.count(), 1);
}

void PlanMasterControllerTest::_testManualCreationRestoredOnRemoveAll()
{
    _masterController->setUserSelectedManualCreation(true);
    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    QVERIFY(!_masterController->showCreateFromTemplate());

    QSignalSpy spyShow(_masterController, &PlanMasterController::showCreateFromTemplateChanged);
    QSignalSpy spyManual(_masterController, &PlanMasterController::userSelectedManualCreationChanged);

    _masterController->removeAll();

    QVERIFY(!_masterController->containsItems());
    QVERIFY(!_masterController->userSelectedManualCreation());
    QVERIFY(_masterController->showCreateFromTemplate());
    QCOMPARE(spyShow.count(), 1);
    QCOMPARE(spyManual.count(), 1);
}

void PlanMasterControllerTest::_testManualCreationRestoredOnIndividualItemRemoval()
{
    _masterController->setUserSelectedManualCreation(true);
    _masterController->loadFromFile(":/unittest/MissionPlanner.waypoints");
    QVERIFY(!_masterController->showCreateFromTemplate());

    QSignalSpy spyShow(_masterController, &PlanMasterController::showCreateFromTemplateChanged);
    QSignalSpy spyManual(_masterController, &PlanMasterController::userSelectedManualCreationChanged);

    _masterController->missionController()->removeAll();
    _masterController->geoFenceController()->removeAll();
    _masterController->rallyPointController()->removeAll();

    QVERIFY(!_masterController->containsItems());
    QVERIFY(!_masterController->userSelectedManualCreation());
    QVERIFY(_masterController->showCreateFromTemplate());
    QCOMPARE(spyShow.count(), 1);
    QCOMPARE(spyManual.count(), 1);
}

void PlanMasterControllerTest::_testPlanCreatorsFiltered()
{
    // MultiRotor supports StructureScan — expect all 4 creators
    PlanMasterController multiRotorController(MAV_AUTOPILOT_PX4, MAV_TYPE_QUADROTOR);
    multiRotorController.setFlyView(false);
    multiRotorController.start();
    QVERIFY(multiRotorController.planCreators() != nullptr);
    const int multiRotorCount = multiRotorController.planCreators()->count();
    QVERIFY(multiRotorCount > 0);

    // FixedWing does not support StructureScan — expect one fewer creator
    PlanMasterController fixedWingController(MAV_AUTOPILOT_PX4, MAV_TYPE_FIXED_WING);
    fixedWingController.setFlyView(false);
    fixedWingController.start();
    QVERIFY(fixedWingController.planCreators() != nullptr);
    const int fixedWingCount = fixedWingController.planCreators()->count();
    QVERIFY(fixedWingCount > 0);

    QCOMPARE(fixedWingCount, multiRotorCount - 1);
}

void PlanMasterControllerTest::_testEditMarksDirtyForSave_data()
{
    QTest::addColumn<bool>("reloadAfterSave");
    QTest::addColumn<QString>("editTarget");

    for (const bool reload : {false, true}) {
        for (const QString& target :
             {QStringLiteral("waypoint"), QStringLiteral("fencePolygon"), QStringLiteral("fenceCircle"),
              QStringLiteral("rallyPoint"), QStringLiteral("rallyPointFact")}) {
            QTest::newRow(qPrintable(QStringLiteral("%1, %2").arg(reload ? "after load" : "after save", target)))
                << reload << target;
        }
    }
}

void PlanMasterControllerTest::_testEditMarksDirtyForSave()
{
    QFETCH(bool, reloadAfterSave);
    QFETCH(QString, editTarget);

    const QGeoCoordinate center(47.3977, 8.5456);
    MissionController* const missionController = _masterController->missionController();
    GeoFenceController* const geoFenceController = _masterController->geoFenceController();
    RallyPointController* const rallyPointController = _masterController->rallyPointController();
    missionController->setHomePosition(center);
    QVERIFY(missionController->insertSimpleMissionItem(center.atDistanceAndAzimuth(200, 0), 1, false));
    geoFenceController->addInclusionPolygon(center.atDistanceAndAzimuth(500, 315),
                                            center.atDistanceAndAzimuth(500, 135));
    geoFenceController->addInclusionCircle(center.atDistanceAndAzimuth(300, 315),
                                           center.atDistanceAndAzimuth(300, 135));
    rallyPointController->addPoint(center.atDistanceAndAzimuth(100, 180));
    QVERIFY(_masterController->dirtyForSave());

    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString planFile = tempDir.filePath(QStringLiteral("edit.plan"));
    QVERIFY(_masterController->saveToFile(planFile));
    if (reloadAfterSave) {
        _masterController->removeAll();
        _masterController->loadFromFile(planFile);
        QCOMPARE(missionController->visualItems()->count(), 2);
        QCOMPARE(geoFenceController->polygons()->count(), 1);
        QCOMPARE(geoFenceController->circles()->count(), 1);
        QCOMPARE(rallyPointController->points()->count(), 1);
    }
    QVERIFY(!_masterController->dirtyForSave());

    if (editTarget == QStringLiteral("waypoint")) {
        SimpleMissionItem* const waypoint = missionController->visualItems()->value<SimpleMissionItem*>(1);
        QVERIFY(waypoint);
        waypoint->altitude()->setRawValue(waypoint->altitude()->rawValue().toDouble() + 10);
    } else if (editTarget == QStringLiteral("fencePolygon")) {
        QGCMapPolygon* const polygon = geoFenceController->polygons()->value<QGCMapPolygon*>(0);
        QVERIFY(polygon);
        polygon->adjustVertex(0, polygon->vertexCoordinate(0).atDistanceAndAzimuth(50, 0));
    } else if (editTarget == QStringLiteral("fenceCircle")) {
        QGCMapCircle* const circle = geoFenceController->circles()->value<QGCMapCircle*>(0);
        QVERIFY(circle);
        circle->radius()->setRawValue(circle->radius()->rawValue().toDouble() + 50);
    } else if (editTarget == QStringLiteral("rallyPointFact")) {
        // The rally point editor writes these Facts directly
        RallyPoint* const rallyPoint = rallyPointController->points()->value<RallyPoint*>(0);
        QVERIFY(rallyPoint);
        Fact* const altitudeFact = rallyPoint->altitude();
        altitudeFact->setRawValue(altitudeFact->rawValue().toDouble() + 10);
    } else {
        RallyPoint* const rallyPoint = rallyPointController->points()->value<RallyPoint*>(0);
        QVERIFY(rallyPoint);
        rallyPoint->setCoordinate(rallyPoint->coordinate().atDistanceAndAzimuth(50, 0));
    }

    QVERIFY(_masterController->dirtyForSave());
}

void PlanMasterControllerTest::_testRallyPointFileFrames_data()
{
    QTest::addColumn<QByteArray>("json");
    QTest::addColumn<bool>("expectLoaded");
    QTest::addColumn<QList<int>>("expectedFrames");

    const int relative = QGroundControlQmlGlobal::AltitudeFrameRelative;
    const int absolute = QGroundControlQmlGlobal::AltitudeFrameAbsolute;
    const int terrain = QGroundControlQmlGlobal::AltitudeFrameTerrain;

    // Frames are stored as MAV_FRAME numbers: 0 global (AMSL), 3 global relative alt, 10 global terrain alt
    QTest::newRow("version 3 keeps each frame") << QByteArray(R"({"version":3,"points":[
               {"coordinate":[47.1,8.1,10],"frame":3},
               {"coordinate":[47.2,8.2,500],"frame":0},
               {"coordinate":[47.3,8.3,20],"frame":10}]})")
                                                << true << QList<int>{relative, absolute, terrain};
    QTest::newRow("version 2 has no frames so it is relative")
        << QByteArray(R"({"version":2,"points":[[47.1,8.1,10],[47.2,8.2,20]]})") << true
        << QList<int>{relative, relative};
    QTest::newRow("version 3 unsupported frame")
        << QByteArray(R"({"version":3,"points":[{"coordinate":[47.1,8.1,10],"frame":1}]})") << false << QList<int>{};
    QTest::newRow("version 3 missing frame")
        << QByteArray(R"({"version":3,"points":[{"coordinate":[47.1,8.1,10]}]})") << false << QList<int>{};
    QTest::newRow("version 3 point is not an object")
        << QByteArray(R"({"version":3,"points":[[47.1,8.1,10]]})") << false << QList<int>{};
    QTest::newRow("newer version") << QByteArray(R"({"version":4,"points":[]})") << false << QList<int>{};
}

void PlanMasterControllerTest::_testRallyPointFileFrames()
{
    QFETCH(QByteArray, json);
    QFETCH(bool, expectLoaded);
    QFETCH(QList<int>, expectedFrames);

    RallyPointController* const rallyPointController = _masterController->rallyPointController();
    QString errorString;

    QCOMPARE(rallyPointController->load(QJsonDocument::fromJson(json).object(), errorString), expectLoaded);
    QCOMPARE(errorString.isEmpty(), expectLoaded);
    if (!expectLoaded) {
        return;
    }

    QCOMPARE(rallyPointController->points()->count(), expectedFrames.count());
    for (int i = 0; i < expectedFrames.count(); i++) {
        const RallyPoint* const rallyPoint = rallyPointController->points()->value<RallyPoint*>(i);
        QVERIFY(rallyPoint);
        QCOMPARE(int(rallyPoint->altitudeFrame()), expectedFrames[i]);
    }
}

void PlanMasterControllerTest::_testRallyPointFramesSurviveSave()
{
    RallyPointController* const rallyPointController = _masterController->rallyPointController();
    rallyPointController->points()->append(new RallyPoint(
        QGeoCoordinate(47.1, 8.1, 10), QGroundControlQmlGlobal::AltitudeFrameRelative, rallyPointController));
    rallyPointController->points()->append(new RallyPoint(
        QGeoCoordinate(47.2, 8.2, 500), QGroundControlQmlGlobal::AltitudeFrameAbsolute, rallyPointController));

    QJsonObject json;
    rallyPointController->save(json);
    QString errorString;
    QVERIFY2(rallyPointController->load(json, errorString), qPrintable(errorString));

    QCOMPARE(rallyPointController->points()->count(), 2);
    const RallyPoint* const relativePoint = rallyPointController->points()->value<RallyPoint*>(0);
    const RallyPoint* const absolutePoint = rallyPointController->points()->value<RallyPoint*>(1);
    QCOMPARE(int(relativePoint->altitudeFrame()), int(QGroundControlQmlGlobal::AltitudeFrameRelative));
    QCOMPARE(relativePoint->coordinate().altitude(), 10.0);
    QCOMPARE(int(absolutePoint->altitudeFrame()), int(QGroundControlQmlGlobal::AltitudeFrameAbsolute));
    QCOMPARE(absolutePoint->coordinate().altitude(), 500.0);
}

void PlanMasterControllerTest::_testRallyPointDefaultAltitude_data()
{
    QTest::addColumn<int>("firmwareType");
    QTest::addColumn<double>("expectedFirstAltitude");
    QTest::addColumn<double>("expectedAltitude");
    QTest::addColumn<int>("expectedFrame");

    const double missionAltitude =
        SettingsManager::instance()->appSettings()->defaultMissionItemAltitude()->rawValue().toDouble();

    // ArduPilot altitudes are flight altitudes: the first point uses the default mission altitude and the next
    // point starts from the previous one
    QTest::newRow("ArduPilot first point uses the default mission altitude, then copies the previous")
        << int(MAV_AUTOPILOT_ARDUPILOTMEGA) << missionAltitude << 77.0
        << int(QGroundControlQmlGlobal::AltitudeFrameAbsolute);
    // PX4 altitudes are ground heights that differ per point, so the previous value must not be reused
    QTest::newRow("PX4 starts every point from the default")
        << int(MAV_AUTOPILOT_PX4) << RallyPoint::getDefaultFactAltitude() << RallyPoint::getDefaultFactAltitude()
        << int(QGroundControlQmlGlobal::AltitudeFrameRelative);
}

void PlanMasterControllerTest::_testRallyPointDefaultAltitude()
{
    QFETCH(int, firmwareType);
    QFETCH(double, expectedFirstAltitude);
    QFETCH(double, expectedAltitude);
    QFETCH(int, expectedFrame);

    PlanMasterController* const masterController =
        new PlanMasterController(static_cast<MAV_AUTOPILOT>(firmwareType), MAV_TYPE_QUADROTOR, this);
    RallyPointController* const rallyPointController = masterController->rallyPointController();
    const QGeoCoordinate coordinate(47.3977, 8.5456);

    rallyPointController->addPoint(coordinate);
    RallyPoint* const firstPoint = rallyPointController->points()->value<RallyPoint*>(0);
    QVERIFY(firstPoint);
    QCOMPARE(firstPoint->coordinate().altitude(), expectedFirstAltitude);
    firstPoint->setAltitudeFrame(QGroundControlQmlGlobal::AltitudeFrameAbsolute);
    firstPoint->setCoordinate(QGeoCoordinate(coordinate.latitude(), coordinate.longitude(), 77.0));

    rallyPointController->addPoint(coordinate.atDistanceAndAzimuth(100, 0));

    const RallyPoint* const secondPoint = rallyPointController->points()->value<RallyPoint*>(1);
    QVERIFY(secondPoint);
    QCOMPARE(secondPoint->coordinate().altitude(), expectedAltitude);
    QCOMPARE(int(secondPoint->altitudeFrame()), expectedFrame);

    delete masterController;
}

void PlanMasterControllerTest::_testRallyPointFramesSurviveVehicleRoundTrip()
{
    _connectMockLink(MAV_AUTOPILOT_PX4);
    QTRY_VERIFY_WITH_TIMEOUT(_vehicle->initialPlanRequestComplete(), 10000);

    RallyPointManager* const rallyPointManager = _vehicle->rallyPointManager();
    QSignalSpy sendSpy(rallyPointManager, &RallyPointManager::sendComplete);
    QSignalSpy loadSpy(rallyPointManager, &RallyPointManager::loadComplete);

    const QList<RallyPointData> sentPoints = {
        {QGeoCoordinate(47.1, 8.1, 10), MAV_FRAME_GLOBAL_RELATIVE_ALT},
        {QGeoCoordinate(47.2, 8.2, 500), MAV_FRAME_GLOBAL},
    };
    rallyPointManager->sendToVehicle(sentPoints);
    QTRY_COMPARE_WITH_TIMEOUT(sendSpy.count(), 1, 10000);
    QVERIFY(!sendSpy.first().at(0).toBool());

    loadSpy.clear();
    rallyPointManager->loadFromVehicle();
    QTRY_VERIFY_WITH_TIMEOUT(!loadSpy.isEmpty(), 10000);

    const QList<RallyPointData> loadedPoints = rallyPointManager->points();
    QCOMPARE(loadedPoints.count(), sentPoints.count());
    for (int i = 0; i < sentPoints.count(); i++) {
        QCOMPARE(loadedPoints[i].coordinate.altitude(), sentPoints[i].coordinate.altitude());
        QCOMPARE(int(loadedPoints[i].frame), int(sentPoints[i].frame));
    }
}

void PlanMasterControllerTest::_testPendingRallyTerrainBlocksSaveAndUpload()
{
    RallyPointController* const rallyPointController = _masterController->rallyPointController();
    QCOMPARE(_masterController->readyForSaveState(), int(VisualMissionItem::ReadyForSave));

    rallyPointController->addPoint(QGeoCoordinate(47.3977, 8.5456));
    RallyPoint* const rallyPoint = rallyPointController->points()->value<RallyPoint*>(0);
    QVERIFY(rallyPoint);
    rallyPoint->useTerrainAltitude();
    QCOMPARE(_masterController->readyForSaveState(), int(VisualMissionItem::NotReadyForSaveTerrain));

    rallyPoint->altitude()->setRawValue(50.0);
    QCOMPARE(_masterController->readyForSaveState(), int(VisualMissionItem::ReadyForSave));
}

void PlanMasterControllerTest::_testFencePolygonTraceBlocksSaveAndUpload()
{
    const QGeoCoordinate center(47.3977, 8.5456);
    GeoFenceController* const geoFenceController = _masterController->geoFenceController();
    geoFenceController->addInclusionPolygon(center.atDistanceAndAzimuth(500, 315),
                                            center.atDistanceAndAzimuth(500, 135));
    QCOMPARE(_masterController->readyForSaveState(), int(VisualMissionItem::ReadyForSave));

    // Tracing starts by clearing the polygon, so a save or upload meanwhile would drop the fence
    QGCMapPolygon* const polygon = geoFenceController->polygons()->value<QGCMapPolygon*>(0);
    QVERIFY(polygon);
    polygon->setTraceMode(true);
    QCOMPARE(_masterController->readyForSaveState(), int(VisualMissionItem::NotReadyForSaveData));

    polygon->setTraceMode(false);
    QCOMPARE(_masterController->readyForSaveState(), int(VisualMissionItem::ReadyForSave));
}

#include "UnitTest.h"

UT_REGISTER_TEST(PlanMasterControllerTest, TestLabel::Integration, TestLabel::MissionManager)
