#include "SurveyComplexItemTest.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include <QtCore/QJsonArray>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtGui/QPolygonF>
#include <QtTest/QSignalSpy>

#include "CoordFixtures.h"
#include "FirmwarePlugin.h"
#include "FirmwarePluginManager.h"
#include "GeoFenceController.h"
#include "JsonParsing.h"
#include "MissionItem.h"
#include "MultiSignalSpy.h"
#include "PlanMasterController.h"
#include "PlanViewSettings.h"
#include "QGCFenceCircle.h"
#include "QGCFencePolygon.h"
#include "QGCGeo.h"
#include "SurveyComplexItem.h"
#include "TransectStyleComplexItem.h"

SurveyComplexItemTest::SurveyComplexItemTest()
{
    // We use a 100m by 100m square test polygon
    const double edgeDistance = 100;
    _polyVertices.append(TestFixtures::Coord::missionTestOrigin());
    _polyVertices.append(_polyVertices[0].atDistanceAndAzimuth(edgeDistance, 90));
    _polyVertices.append(_polyVertices[1].atDistanceAndAzimuth(edgeDistance, 180));
    _polyVertices.append(_polyVertices[2].atDistanceAndAzimuth(edgeDistance, -90.0));
}

void SurveyComplexItemTest::init()
{
    TransectStyleComplexItemTestBase::init();
    _surveyItem = new SurveyComplexItem(planController(), false /* flyView */, QString() /* kmlFile */);
    _mapPolygon = _surveyItem->surveyAreaPolygon();
    _mapPolygon->appendVertices(_polyVertices);
    QVERIFY(_surveyItem->cameraCalc()->isManualCamera());
    // Set grid spacing to match expected transect count
    double polyWidthDistance = _polyVertices[0].distanceTo(_polyVertices[1]);
    double polyHeightDistance = _polyVertices[0].distanceTo(_polyVertices[3]);
    _surveyItem->cameraCalc()->adjustedFootprintSide()->setRawValue((polyWidthDistance * 0.5) - 1.0);
    _surveyItem->cameraCalc()->adjustedFootprintFrontal()->setRawValue(polyHeightDistance * 0.25);
    _surveyItem->gridAngle()->setRawValue(0);
    int expectedTransectCount = _expectedTransectCount;
    QCOMPARE(_surveyItem->_transectCount(), expectedTransectCount);
    _surveyItem->setDirty(false);
    // It's important to check that the right signals are emitted at the right time since that drives ui change.
    // It's also important to check that things are not being over-signalled when they should not be, since that can
    // lead to incorrect ui or perf impact of uneeded signals propogating ui change.
    _multiSpy = std::make_unique<MultiSignalSpy>();
    QVERIFY(_multiSpy);
    QCOMPARE(_multiSpy->init(_surveyItem), true);
}

void SurveyComplexItemTest::cleanup()
{
    _multiSpy.reset();
    TransectStyleComplexItemTestBase::cleanup();
    // These items are deleted when planController() is deleted
    _surveyItem = nullptr;
}

void SurveyComplexItemTest::_testDirty()
{
    QVERIFY(!_surveyItem->dirty());
    _surveyItem->setDirty(false);
    QVERIFY(!_surveyItem->dirty());
    QVERIFY(_multiSpy->noneEmitted());
    _surveyItem->setDirty(true);
    QVERIFY(_surveyItem->dirty());
    QVERIFY(_multiSpy->onlyEmittedOnce("dirtyChanged"));
    QVERIFY(_multiSpy->argument<bool>("dirtyChanged"));
    _multiSpy->clearAllSignals();
    _surveyItem->setDirty(false);
    QVERIFY(!_surveyItem->dirty());
    QVERIFY(_multiSpy->onlyEmittedOnce("dirtyChanged"));
    _multiSpy->clearAllSignals();
    // These facts should set dirty when changed
    QList<Fact*> rgFacts;
    rgFacts << _surveyItem->gridAngle() << _surveyItem->flyAlternateTransects() << _surveyItem->splitConcavePolygons();
    for (Fact* fact : rgFacts) {
        qCDebug(UnitTestLog) << fact->name();
        QVERIFY(!_surveyItem->dirty());
        if (fact->typeIsBool()) {
            fact->setRawValue(!fact->rawValue().toBool());
        } else {
            fact->setRawValue(fact->rawValue().toDouble() + 1);
        }
        QVERIFY(_multiSpy->emittedOnce("dirtyChanged"));
        QVERIFY(_multiSpy->argument<bool>("dirtyChanged"));
        _surveyItem->setDirty(false);
        _multiSpy->clearAllSignals();
    }
    rgFacts.clear();
}

// Clamp expected grid angle from 0<->180. We don't care about opposite angles like 90/270
double SurveyComplexItemTest::_clampGridAngle180(double gridAngle)
{
    if (gridAngle >= 0.0) {
        if (gridAngle == 360.0) {
            gridAngle = 0.0;
        } else if (gridAngle >= 180.0) {
            gridAngle -= 180.0;
        }
    } else {
        if (gridAngle < -180.0) {
            gridAngle += 360.0;
        } else {
            gridAngle += 180.0;
        }
    }
    return gridAngle;
}

void SurveyComplexItemTest::_testGridAngle()
{
    for (double gridAngle = -360.0; gridAngle <= 360.0; gridAngle++) {
        _surveyItem->gridAngle()->setRawValue(gridAngle);
        QVariantList gridPoints = _surveyItem->visualTransectPoints();
        QGeoCoordinate firstTransectEntry = gridPoints[0].value<QGeoCoordinate>();
        QGeoCoordinate firstTransectExit = gridPoints[1].value<QGeoCoordinate>();
        double azimuth = firstTransectEntry.azimuthTo(firstTransectExit);
        // qCDebug(UnitTestLog) << gridAngle << azimuth << _clampGridAngle180(gridAngle) << _clampGridAngle180(azimuth);
        int clampGridAngle = qRound(_clampGridAngle180(gridAngle));
        int clampAzimuth = qRound(_clampGridAngle180(azimuth));
        QCOMPARE(clampGridAngle, clampAzimuth);
    }
}

void SurveyComplexItemTest::_testEntryLocation()
{
    for (double gridAngle = -360.0; gridAngle <= 360.0; gridAngle++) {
        _surveyItem->gridAngle()->setRawValue(gridAngle);
        // Validate that each entry location is unique
        QList<QGeoCoordinate> rgSeenEntryCoords;
        for (int rotateCount = 0; rotateCount < 3; rotateCount++) {
            _surveyItem->rotateEntryPoint();
            QVERIFY(!rgSeenEntryCoords.contains(_surveyItem->coordinate()));
            rgSeenEntryCoords << _surveyItem->coordinate();
        }
        _surveyItem->rotateEntryPoint();  // Rotate back for first entry point
        rgSeenEntryCoords.clear();
    }
}

void SurveyComplexItemTest::_testItemCount()
{
    struct TestCase_t
    {
        bool hoverAndCapture;
        bool triggerInTurnAround;
        bool refly90;
        bool hasTurnaround;
    };

    QList<TestCase_t> rgTestCases;
    for (int i = 0; i < 2; i++) {
        for (int j = 0; j < 2; j++) {
            for (int k = 0; k < 2; k++) {
                for (int l = 0; l < 2; l++) {
                    TestCase_t testCase;
                    testCase.hoverAndCapture = i;
                    testCase.triggerInTurnAround = j;
                    testCase.refly90 = k;
                    testCase.hasTurnaround = l;
                    rgTestCases.append(testCase);
                }
            }
        }
    }
    QList<MissionItem*> items;
    for (const TestCase_t& testCase : rgTestCases) {
        qCDebug(UnitTestLog) << "hoverAndCapture:triggerInTurnAround:refly90:hasTurnaround" << testCase.hoverAndCapture << testCase.triggerInTurnAround << testCase.refly90
                             << testCase.hasTurnaround;
        _surveyItem->hoverAndCapture()->setRawValue(testCase.hoverAndCapture);
        _surveyItem->cameraTriggerInTurnAround()->setRawValue(testCase.triggerInTurnAround);
        _surveyItem->refly90Degrees()->setRawValue(testCase.refly90);
        _surveyItem->turnAroundDistance()->setRawValue(testCase.hasTurnaround ? 50 : 0);
        _surveyItem->appendMissionItems(items, this);
        QCOMPARE(items.count() - 1, _surveyItem->lastSequenceNumber());
        items.clear();
    }
}

QList<MAV_CMD> SurveyComplexItemTest::_createExpectedCommands(bool hasTurnaround, bool useConditionGate)
{
    static const QList<MAV_CMD> singleFullTransect = {
        MAV_CMD_NAV_WAYPOINT,    // Turnaround
        MAV_CMD_CONDITION_GATE,  // Survey area entry edge
        MAV_CMD_DO_SET_CAM_TRIGG_DIST,
        MAV_CMD_CONDITION_GATE,  // Survey area exit edge
        MAV_CMD_DO_SET_CAM_TRIGG_DIST, MAV_CMD_NAV_WAYPOINT,
    };
    QList<MAV_CMD> singleTransect = singleFullTransect;
    QList<MAV_CMD> expectedCommands;
    if (!useConditionGate) {
        for (MAV_CMD& cmd : singleTransect) {
            cmd = cmd == MAV_CMD_CONDITION_GATE ? MAV_CMD_NAV_WAYPOINT : cmd;
        }
    }
    if (!hasTurnaround) {
        singleTransect.takeFirst();
        singleTransect.takeLast();
    }
    for (int i = 0; i < _expectedTransectCount; i++) {
        expectedCommands.append(singleTransect);
    }
    return expectedCommands;
}

void SurveyComplexItemTest::_testItemGenerationWorker(bool imagesInTurnaround, bool hasTurnaround, bool useConditionGate, const QList<MAV_CMD>& expectedCommands)
{
    qCDebug(UnitTestLog)
        << QStringLiteral("_testItemGenerationWorker imagesInTurnaround:%1 turnaround:%2 gate:%3").arg(imagesInTurnaround).arg(hasTurnaround).arg(useConditionGate);
    _surveyItem->turnAroundDistance()->setRawValue(hasTurnaround ? 50 : 0);
    _surveyItem->cameraTriggerInTurnAround()->setRawValue(imagesInTurnaround);
    _planViewSettings->useConditionGate()->setRawValue(useConditionGate);
    QList<MissionItem*> items;
    _surveyItem->appendMissionItems(items, this);
    QCOMPARE(items.count(), expectedCommands.count());
    for (int i = 0; i < expectedCommands.count(); i++) {
        int actualCommand = items[i]->command();
        int expectedCommand = expectedCommands[i];
        QCOMPARE(actualCommand, expectedCommand);
    }
}

void SurveyComplexItemTest::_testItemGeneration()
{
    // Test all the combinations of: cameraTriggerInTurnAround: false, hasTurnAround: *, useConditionGate: *
    struct TestCase_t
    {
        bool hasTurnaround;
        bool useConditionGate;
    };

    static const TestCase_t rgTestCases[] = {
        {false, false},
        {false, true},
        {true, false},
        {true, true},
    };
    for (const TestCase_t& testCase : rgTestCases) {
        _testItemGenerationWorker(
            false /* imagesInTurnaround */, testCase.hasTurnaround, testCase.useConditionGate, _createExpectedCommands(testCase.hasTurnaround, testCase.useConditionGate));
    }
    // Test cameraTriggerInTurnAround = true cases
    QList<MAV_CMD> imagesInTurnaroundWithTurnaroundDistanceCommands = {
        // Transect 1
        MAV_CMD_CONDITION_GATE,         // First turnaround
        MAV_CMD_DO_SET_CAM_TRIGG_DIST,
        MAV_CMD_CONDITION_GATE,         // Survey entry
        MAV_CMD_DO_SET_CAM_TRIGG_DIST,  // Survey entry also has trigger start
        MAV_CMD_NAV_WAYPOINT,           // Survey exit
        MAV_CMD_NAV_WAYPOINT,           // Turnaround
        // Transect 2
        MAV_CMD_NAV_WAYPOINT,           // Turnaround
        MAV_CMD_CONDITION_GATE,         // Survey entry
        MAV_CMD_DO_SET_CAM_TRIGG_DIST,  // Survey entry also has trigger start
        MAV_CMD_NAV_WAYPOINT,           // Survey exit
        MAV_CMD_CONDITION_GATE,         // Final turnaround
        MAV_CMD_DO_SET_CAM_TRIGG_DIST,
    };
    _testItemGenerationWorker(true /* imagesInTurnaround */, true /* hasTurnaround */, true /* useConditionGate */, imagesInTurnaroundWithTurnaroundDistanceCommands);
    // Switch to non CONDITION_GATE usage
    for (MAV_CMD& cmd : imagesInTurnaroundWithTurnaroundDistanceCommands) {
        cmd = cmd == MAV_CMD_CONDITION_GATE ? MAV_CMD_NAV_WAYPOINT : cmd;
    }
    _testItemGenerationWorker(true /* imagesInTurnaround */, true /* hasTurnaround */, false /* useConditionGate */, imagesInTurnaroundWithTurnaroundDistanceCommands);
    QList<MAV_CMD> imagesInTurnaroundWithoutTurnaroundDistanceCommands = {
        // Transect 1
        MAV_CMD_CONDITION_GATE,         // Survey entry
        MAV_CMD_DO_SET_CAM_TRIGG_DIST,  // Camera trigger start for entire survey
        MAV_CMD_NAV_WAYPOINT,           // Survey exit
        // Transect 2
        MAV_CMD_CONDITION_GATE,         // Survey entry
        MAV_CMD_DO_SET_CAM_TRIGG_DIST,  // Survey entry also has trigger start
        MAV_CMD_CONDITION_GATE,         // Survey exit
        MAV_CMD_DO_SET_CAM_TRIGG_DIST,  // Camera trigger stop for entire survey
    };
    _testItemGenerationWorker(true /* imagesInTurnaround */, false /* hasTurnaround */, true /* useConditionGate */, imagesInTurnaroundWithoutTurnaroundDistanceCommands);
    // Switch to non CONDITION_GATE usage
    for (MAV_CMD& cmd : imagesInTurnaroundWithoutTurnaroundDistanceCommands) {
        cmd = cmd == MAV_CMD_CONDITION_GATE ? MAV_CMD_NAV_WAYPOINT : cmd;
    }
    _testItemGenerationWorker(true /* imagesInTurnaround */, false /* hasTurnaround */, false /* useConditionGate */, imagesInTurnaroundWithoutTurnaroundDistanceCommands);
}

void SurveyComplexItemTest::_testHoverCaptureItemGeneration()
{
    static const QList<MAV_CMD> singleFullTransect = {
        MAV_CMD_NAV_WAYPOINT,  // Turnaround
        MAV_CMD_NAV_WAYPOINT,  // Survey area entry edge
        MAV_CMD_IMAGE_START_CAPTURE,
        MAV_CMD_NAV_WAYPOINT,  // Interior trigger
        MAV_CMD_IMAGE_START_CAPTURE,
        MAV_CMD_NAV_WAYPOINT,  // Interior trigger
        MAV_CMD_IMAGE_START_CAPTURE,
        MAV_CMD_NAV_WAYPOINT,  // Survey area exit edge
        MAV_CMD_IMAGE_START_CAPTURE,
        MAV_CMD_NAV_WAYPOINT,  // Turnaround
    };
    QList<MAV_CMD> expectedCommands;
    for (int i = 0; i < _expectedTransectCount; i++) {
        expectedCommands.append(singleFullTransect);
    }
    // Set trigger distance to generates two interior capture points
    double polyHeightDistance = _polyVertices[0].distanceTo(_polyVertices[3]);
    double triggerDistance = (polyHeightDistance / 3.0) + 1.0;
    _surveyItem->cameraCalc()->adjustedFootprintFrontal()->setRawValue(triggerDistance);
    _surveyItem->hoverAndCapture()->setRawValue(true);
    _testItemGenerationWorker(false /* imagesInTurnaround */, true /* hasTurnaround */, true /* useConditionGate */, expectedCommands);
    _testItemGenerationWorker(false /* imagesInTurnaround */, true /* hasTurnaround */, false /* useConditionGate */, expectedCommands);
}

void SurveyComplexItemTest::_testCameraShots()
{
    // Triggering starts and stops with an image, so each 100m transect is imaged at 0, 30, 60, 90 and 100m
    _surveyItem->cameraTriggerInTurnAround()->setRawValue(false);
    _surveyItem->cameraCalc()->adjustedFootprintFrontal()->setRawValue(30.0);
    const int expectedShots = _expectedTransectCount * 5;
    QCOMPARE(_surveyItem->cameraShots(), expectedShots);

    // A survey loaded from a plan without an image count counts images from its saved mission items, since
    // transects are not rebuilt while loading
    QJsonArray items;
    _surveyItem->save(items);
    QJsonObject surveyObject = items[0].toObject();
    QJsonObject transectObject = surveyObject[QStringLiteral("TransectStyleComplexItem")].toObject();
    QVERIFY(transectObject.contains(QStringLiteral("CameraShots")));
    transectObject[QStringLiteral("CameraShots")] = 0;
    surveyObject[QStringLiteral("TransectStyleComplexItem")] = transectObject;
    QString errorString;
    SurveyComplexItem* loadedItem = new SurveyComplexItem(planController(), false /* flyView */, QString() /* kmlFile */);
    QVERIFY(loadedItem->load(surveyObject, 10, errorString));
    QCOMPARE(loadedItem->cameraShots(), expectedShots);
    loadedItem->deleteLater();

    // Hover and capture images the survey entry, exit and each interior hover point
    _surveyItem->hoverAndCapture()->setRawValue(true);
    QList<MissionItem*> missionItems;
    _surveyItem->appendMissionItems(missionItems, this);
    const auto imageCount = std::count_if(missionItems.cbegin(), missionItems.cend(), [](const MissionItem* item) { return item->command() == MAV_CMD_IMAGE_START_CAPTURE; });
    QCOMPARE(_surveyItem->cameraShots(), static_cast<int>(imageCount));
    QCOMPARE(_surveyItem->cameraShots(), expectedShots);
}

void SurveyComplexItemTest::_testMaxTransectCount()
{
    ignoreLogMessage("Plan.SurveyComplexItem", QtWarningMsg, QRegularExpression("Transect spacing.*raised"));
    ignoreLogMessage("Plan.SurveyComplexItem", QtWarningMsg, QRegularExpression("Grid spacing 0 is invalid"));
    // Tiny spacing triggers the cap: transect count must not exceed maxTransectCount.
    // cameraShotsChanged is emitted at the end of every _rebuildTransects(); the rebuild
    // fires synchronously (direct connection) so the spy count is already 1 on return.
    {
        QSignalSpy rebuildSpy(_surveyItem, &TransectStyleComplexItem::cameraShotsChanged);
        _surveyItem->cameraCalc()->adjustedFootprintSide()->setRawValue(0.001);
        QCOMPARE(rebuildSpy.count(), 1);
        QVERIFY(_surveyItem->_transectCount() <= TransectStyleComplexItem::maxTransectCount);
        QVERIFY(_surveyItem->_transectCount() > 0);
    }

    // Zero spacing must not crash and must fall back to a single center transect.
    {
        QSignalSpy rebuildSpy(_surveyItem, &TransectStyleComplexItem::cameraShotsChanged);
        _surveyItem->cameraCalc()->adjustedFootprintSide()->setRawValue(0);
        QCOMPARE(rebuildSpy.count(), 1);
        QCOMPARE(_surveyItem->_transectCount(), 1);
    }
}

QPolygonF SurveyComplexItemTest::_concaveTestPolygon()
{
    // 100m square with a 20m wide, 60m deep notch cut into the north edge
    return {
        {0.0, 0.0}, {100.0, 0.0}, {100.0, 100.0}, {60.0, 100.0}, {60.0, 40.0}, {40.0, 40.0}, {40.0, 100.0}, {0.0, 100.0},
    };
}

void SurveyComplexItemTest::_setLocalSurveyPolygon(const QPolygonF& localPolygon)
{
    QList<QGeoCoordinate> coordinates;
    coordinates.reserve(localPolygon.size());
    for (const QPointF& point : localPolygon) {
        QGeoCoordinate coordinate;
        QGCGeo::convertNedToGeo(point.y(), point.x(), 0.0, TestFixtures::Coord::missionTestOrigin(), coordinate);
        coordinates.append(coordinate);
    }

    _mapPolygon->beginReset();
    _mapPolygon->clear();
    _mapPolygon->appendVertices(coordinates);
    _mapPolygon->endReset();
}

QPointF SurveyComplexItemTest::_toLocalPoint(const QGeoCoordinate& coordinate)
{
    double north = 0.0;
    double east = 0.0;
    double down = 0.0;
    QGCGeo::convertGeoToNed(coordinate, TestFixtures::Coord::missionTestOrigin(), north, east, down);
    return QPointF(east, north);
}

void SurveyComplexItemTest::_setupSplitConcaveSurvey()
{
    _setLocalSurveyPolygon(_concaveTestPolygon());
    _surveyItem->turnAroundDistance()->setRawValue(0.0);
    _surveyItem->hoverAndCapture()->setRawValue(false);
    _surveyItem->gridAngle()->setRawValue(90.0);
    _surveyItem->cameraCalc()->adjustedFootprintSide()->setRawValue(20.0);
    _surveyItem->splitConcavePolygons()->setRawValue(true);
}

void SurveyComplexItemTest::_testSplitConcavePolygon()
{
    const QPolygonF localPolygon = _concaveTestPolygon();
    _setupSplitConcaveSurvey();

    const auto allTransectMidpointsInside = [&localPolygon](const QVariantList& points) {
        if ((points.size() % 2) != 0) {
            return false;
        }

        for (qsizetype index = 0; index < points.size(); index += 2) {
            const QPointF first = _toLocalPoint(points[index].value<QGeoCoordinate>());
            const QPointF second = _toLocalPoint(points[index + 1].value<QGeoCoordinate>());
            if (!localPolygon.containsPoint((first + second) / 2.0, Qt::OddEvenFill)) {
                return false;
            }
        }
        return true;
    };

    _surveyItem->splitConcavePolygons()->setRawValue(false);
    const int joinedTransectCount = _surveyItem->_transectCount();
    QVERIFY(!allTransectMidpointsInside(_surveyItem->visualTransectPoints()));

    _surveyItem->splitConcavePolygons()->setRawValue(true);
    const int splitTransectCount = _surveyItem->_transectCount();
    QVERIFY(splitTransectCount > joinedTransectCount);

    for (int refly = 0; refly < 2; ++refly) {
        _surveyItem->refly90Degrees()->setRawValue(refly != 0);
        const int expectedTransectCount = _surveyItem->_transectCount();
        QVERIFY(expectedTransectCount >= splitTransectCount);
        for (int alternate = 0; alternate < 2; ++alternate) {
            _surveyItem->flyAlternateTransects()->setRawValue(alternate != 0);
            for (int entryLocation = 0; entryLocation < 4; ++entryLocation) {
                QCOMPARE(_surveyItem->_transectCount(), expectedTransectCount);
                QVERIFY(allTransectMidpointsInside(_surveyItem->visualTransectPoints()));
                _surveyItem->rotateEntryPoint();
            }
        }
    }

    _surveyItem->refly90Degrees()->setRawValue(false);
    _surveyItem->flyAlternateTransects()->setRawValue(false);
    ignoreLogMessage("Plan.SurveyComplexItem", QtWarningMsg, QRegularExpression("Transect spacing.*raised"));
    _surveyItem->cameraCalc()->adjustedFootprintSide()->setRawValue(0.001);
    const int cappedTransectCount = _surveyItem->_transectCount();
    QVERIFY(cappedTransectCount > 0);
    QVERIFY(cappedTransectCount <= TransectStyleComplexItem::maxTransectCount);

    // A comb with more teeth than maxTransectCount cannot be split within the limit by raising the spacing
    constexpr int combToothCount = TransectStyleComplexItem::maxTransectCount + 1;
    constexpr double combHeight = 3.0;
    constexpr double combNotchDepth = 1.0;
    const double combWidth = (2.0 * combToothCount) - 1.0;
    QPolygonF combPolygon = {{0.0, 0.0}, {combWidth, 0.0}, {combWidth, combHeight}};
    for (int toothIndex = combToothCount - 1; toothIndex >= 0; --toothIndex) {
        const double toothLeft = 2.0 * toothIndex;
        combPolygon.append(QPointF(toothLeft, combHeight));
        if (toothIndex > 0) {
            combPolygon.append(QPointF(toothLeft, combNotchDepth));
            combPolygon.append(QPointF(toothLeft - 1.0, combNotchDepth));
            combPolygon.append(QPointF(toothLeft - 1.0, combHeight));
        }
    }

    _surveyItem->cameraCalc()->adjustedFootprintSide()->setRawValue(1e9);
    ignoreLogMessage("Plan.SurveyComplexItem", QtWarningMsg, QRegularExpression("Unable to limit split transect count.*joining fragments"));
    _setLocalSurveyPolygon(combPolygon);
    const int fallbackTransectCount = _surveyItem->_transectCount();
    QVERIFY(fallbackTransectCount > 0);
    QVERIFY(fallbackTransectCount <= TransectStyleComplexItem::maxTransectCount);
}

void SurveyComplexItemTest::_testSplitConcaveTurnarounds()
{
    _setupSplitConcaveSurvey();
    _surveyItem->cameraTriggerInTurnAround()->setRawValue(false);
    _planViewSettings->useConditionGate()->setRawValue(false);
    // Turnarounds longer than half the 20m notch would overshoot the next fragment if added inside a sweep
    _surveyItem->turnAroundDistance()->setRawValue(30.0);

    QList<MissionItem*> items;
    _surveyItem->appendMissionItems(items, this);

    QList<QPointF> flightPath;
    int triggerStartCount = 0;
    int triggerStopCount = 0;
    for (const MissionItem* item : items) {
        if (item->command() == MAV_CMD_NAV_WAYPOINT) {
            flightPath.append(_toLocalPoint(QGeoCoordinate(item->param5(), item->param6())));
        } else if (item->command() == MAV_CMD_DO_SET_CAM_TRIGG_DIST) {
            if (item->param1() > 0) {
                triggerStartCount++;
            } else {
                triggerStopCount++;
            }
        }
    }

    // Camera triggering stops over every concave gap
    const int transectCount = _surveyItem->_transectCount();
    QCOMPARE(triggerStartCount, transectCount);
    QCOMPARE(triggerStopCount, transectCount);

    // Consecutive collinear legs must continue in the same direction. A reversal means a turnaround was
    // added inside a sweep and overshot the next fragment.
    int collinearLegCount = 0;
    for (qsizetype index = 2; index < flightPath.size(); ++index) {
        const QPointF firstLeg = flightPath[index - 1] - flightPath[index - 2];
        const QPointF secondLeg = flightPath[index] - flightPath[index - 1];
        const double firstLength = std::hypot(firstLeg.x(), firstLeg.y());
        const double secondLength = std::hypot(secondLeg.x(), secondLeg.y());
        if ((firstLength < 0.01) || (secondLength < 0.01)) {
            continue;
        }

        const double crossProduct = (firstLeg.x() * secondLeg.y()) - (firstLeg.y() * secondLeg.x());
        if (std::abs(crossProduct) <= (1e-3 * firstLength * secondLength)) {
            collinearLegCount++;
            const double dotProduct = (firstLeg.x() * secondLeg.x()) + (firstLeg.y() * secondLeg.y());
            QVERIFY2(dotProduct > 0.0, qPrintable(QStringLiteral("Flight path reverses at waypoint %1").arg(index - 1)));
        }
    }
    QVERIFY(collinearLegCount > 0);
}

void SurveyComplexItemTest::_testSplitConcaveVisualIndices()
{
    _setupSplitConcaveSurvey();
    _surveyItem->turnAroundDistance()->setRawValue(30.0);

    // Split fragments have no inner turnarounds, so transects no longer occupy a fixed number of visual points
    const QVariantList points = _surveyItem->visualTransectPoints();
    const QList<int> entryIndices = _surveyItem->visualTransectEntryIndices();
    const QList<int> exitIndices = _surveyItem->visualTransectExitIndices();
    QCOMPARE(entryIndices.size(), _surveyItem->_transectCount());
    QCOMPARE(exitIndices.size(), entryIndices.size());
    QVERIFY(points.size() != (entryIndices.size() * 4));
    QCOMPARE(entryIndices.first(), 1);
    QCOMPARE(exitIndices.last(), points.size() - 2);
    for (qsizetype index = 0; index < entryIndices.size(); ++index) {
        QVERIFY(entryIndices[index] < exitIndices[index]);
        if (index > 0) {
            QVERIFY(exitIndices[index - 1] < entryIndices[index]);
        }
    }

    // Items loaded from a plan file keep their saved visuals but have no transect structure until rebuilt
    QJsonArray items;
    _surveyItem->save(items);
    QString errorString;
    SurveyComplexItem* loadedItem = new SurveyComplexItem(planController(), false /* flyView */, QString() /* kmlFile */);
    QVERIFY(loadedItem->load(items[0].toObject(), 10, errorString));
    QCOMPARE(loadedItem->visualTransectPoints().size(), points.size());
    QVERIFY(loadedItem->visualTransectEntryIndices().isEmpty());
    loadedItem->deleteLater();
}

void SurveyComplexItemTest::_testSplitConcaveCameraShots()
{
    _setupSplitConcaveSurvey();
    _surveyItem->cameraTriggerInTurnAround()->setRawValue(false);

    const int shotsWithoutTurnarounds = _surveyItem->cameraShots();
    QVERIFY(shotsWithoutTurnarounds > 0);

    _surveyItem->turnAroundDistance()->setRawValue(30.0);
    QCOMPARE(_surveyItem->cameraShots(), shotsWithoutTurnarounds);
}

void SurveyComplexItemTest::_testSplitConcaveSaveLoad()
{
    _setupSplitConcaveSurvey();
    const int splitTransectCount = _surveyItem->_transectCount();

    QJsonArray items;
    _surveyItem->save(items);

    QString errorString;
    SurveyComplexItem* loadedItem = new SurveyComplexItem(planController(), false /* flyView */, QString() /* kmlFile */);
    QVERIFY(loadedItem->load(items[0].toObject(), 10, errorString));
    QVERIFY2(errorString.isEmpty(), qPrintable(errorString));
    QVERIFY(loadedItem->splitConcavePolygons()->rawValue().toBool());

    // Loaded items keep their saved mission items until edited, so force a rebuild before comparing transects
    loadedItem->gridAngle()->setRawValue(0.0);
    loadedItem->gridAngle()->setRawValue(90.0);
    QCOMPARE(loadedItem->_transectCount(), splitTransectCount);
    loadedItem->deleteLater();
}

void SurveyComplexItemTest::_testSplitConcaveLegacyLoad()
{
    _setupSplitConcaveSurvey();

    QJsonArray items;
    _surveyItem->save(items);
    QJsonObject version4Object = items[0].toObject();
    version4Object[JsonParsing::jsonVersionKey] = 4;
    version4Object.remove(QStringLiteral("splitConcavePolygons"));

    // New items start from the last used setting, which must not carry over to surveys saved before splitting existed
    QString errorString;
    SurveyComplexItem* loadedItem = new SurveyComplexItem(planController(), false /* flyView */, QString() /* kmlFile */);
    loadedItem->splitConcavePolygons()->setRawValue(true);
    QVERIFY(loadedItem->load(version4Object, 10, errorString));
    QVERIFY2(errorString.isEmpty(), qPrintable(errorString));
    QVERIFY(!loadedItem->splitConcavePolygons()->rawValue().toBool());
    loadedItem->deleteLater();
}

void SurveyComplexItemTest::_testConditionGateFirmwareSupport()
{
    // ArduPilot rejects MAV_CMD_CONDITION_GATE at mission upload, so the gate
    // setting must only make patterns use gates on PX4
    _planViewSettings->useConditionGate()->setRawValue(true);
    const auto restoreSetting = qScopeGuard([this] { _planViewSettings->useConditionGate()->setRawValue(false); });

    // No ArduPilot plugin exists for the generic vehicle type. Patterns ask the vehicle's own plugin about
    // VehicleClassGeneric, so each plugin is checked with both its own class and the generic one.
    static const QList<QGCMAVLink::VehicleClass_t> vehicleClasses = {
        QGCMAVLink::VehicleClassFixedWing, QGCMAVLink::VehicleClassMultiRotor, QGCMAVLink::VehicleClassVTOL, QGCMAVLink::VehicleClassRoverBoat, QGCMAVLink::VehicleClassSub,
    };
    for (const QGCMAVLink::VehicleClass_t vehicleClass : vehicleClasses) {
        const MAV_TYPE mavType = QGCMAVLink::vehicleClassToMavType(vehicleClass);
        const FirmwarePlugin* const apmPlugin = FirmwarePluginManager::instance()->firmwarePluginForAutopilot(MAV_AUTOPILOT_ARDUPILOTMEGA, mavType);
        const FirmwarePlugin* const px4Plugin = FirmwarePluginManager::instance()->firmwarePluginForAutopilot(MAV_AUTOPILOT_PX4, mavType);
        for (const QGCMAVLink::VehicleClass_t queryClass : {vehicleClass, QGCMAVLink::VehicleClassGeneric}) {
            QVERIFY(!apmPlugin->supportedMissionCommands(queryClass).contains(MAV_CMD_CONDITION_GATE));
            QVERIFY(px4Plugin->supportedMissionCommands(queryClass).contains(MAV_CMD_CONDITION_GATE));
        }
    }
}

namespace {

QGeoCoordinate surveyCoordinate(const QGeoCoordinate& origin, double east, double north)
{
    QGeoCoordinate coordinate;
    QGCGeo::convertNedToGeo(north, east, 0, origin, coordinate);
    return coordinate;
}

QList<QGeoCoordinate> obstacleVertices(const QGeoCoordinate& origin, const QRectF& bounds)
{
    return {surveyCoordinate(origin, bounds.left(), bounds.top()), surveyCoordinate(origin, bounds.right(), bounds.top()),
            surveyCoordinate(origin, bounds.right(), bounds.bottom()), surveyCoordinate(origin, bounds.left(), bounds.bottom())};
}

QPointF localSurveyPoint(const QGeoCoordinate& coordinate, const QGeoCoordinate& origin)
{
    double north, east, down;
    QGCGeo::convertGeoToNed(coordinate, origin, north, east, down);
    return QPointF(east, north);
}

double distanceToSurveySegment(const QPointF& point, const QLineF& segment)
{
    const QPointF direction = segment.p2() - segment.p1();
    const double lengthSquared = QPointF::dotProduct(direction, direction);
    const double t = lengthSquared > 0 ? std::clamp(QPointF::dotProduct(point - segment.p1(), direction) / lengthSquared, 0.0, 1.0) : 0;
    return QLineF(point, segment.pointAt(t)).length();
}

QList<QLineF> surveyCoverageSegments(const QList<MissionItem*>& items, const QGeoCoordinate& origin)
{
    QList<QLineF> segments;
    QPointF position;
    QPointF entry;
    bool capturing = false;
    for (const MissionItem* item : items) {
        if (item->command() == MAV_CMD_NAV_WAYPOINT || item->command() == MAV_CMD_CONDITION_GATE) {
            position = localSurveyPoint(QGeoCoordinate(item->param5(), item->param6()), origin);
        } else if (item->command() == MAV_CMD_DO_SET_CAM_TRIGG_DIST) {
            if (item->param1() > 0) {
                entry = position;
                capturing = true;
            } else if (capturing) {
                segments.append(QLineF(entry, position));
                capturing = false;
            }
        }
    }
    return segments;
}

}  // namespace

void SurveyComplexItemObstacleTest::init()
{
    TransectStyleComplexItemTestBase::init();
    const QGeoCoordinate origin = TestFixtures::Coord::missionTestOrigin();
    _polyVertices = {origin, surveyCoordinate(origin, 100, 0), surveyCoordinate(origin, 100, -100), surveyCoordinate(origin, 0, -100)};
    // Survey polygons persist latitude/longitude only.
    for (QGeoCoordinate& vertex : _polyVertices) {
        vertex.setAltitude(qQNaN());
    }
    _surveyItem = new SurveyComplexItem(planController(), false, QString());
    _surveyItem->turnAroundDistance()->setRawValue(0);
    _surveyItem->cameraCalc()->adjustedFootprintSide()->setRawValue(49);
    _surveyItem->cameraCalc()->adjustedFootprintFrontal()->setRawValue(25);
    _surveyItem->gridAngle()->setRawValue(0);
    _surveyItem->surveyAreaPolygon()->appendVertices(_polyVertices);
    QCOMPARE(_surveyItem->_transectCount(), 2);
    _surveyItem->setDirty(false);
}

void SurveyComplexItemObstacleTest::cleanup()
{
    TransectStyleComplexItemTestBase::cleanup();
    _surveyItem = nullptr;
}

void SurveyComplexItemObstacleTest::_testObstacleAvoidance_data()
{
    QTest::addColumn<bool>("circle");
    QTest::addColumn<bool>("hover");
    QTest::addColumn<bool>("refly");
    QTest::addColumn<double>("turnaround");
    QTest::addColumn<double>("angle");
    QTest::addColumn<bool>("imagesInTurnarounds");
    QTest::addColumn<bool>("alternate");
    QTest::newRow("polygon") << false << false << false << 0.0 << 0.0 << false << false;
    QTest::newRow("circle") << true << false << false << 0.0 << 0.0 << false << false;
    QTest::newRow("rotated-circle") << true << false << false << 0.0 << 33.0 << false << false;
    QTest::newRow("rotated-circle-117") << true << false << false << 0.0 << 117.0 << false << false;
    QTest::newRow("hover") << false << true << false << 0.0 << 33.0 << false << false;
    QTest::newRow("refly") << false << false << true << 0.0 << 0.0 << false << false;
    QTest::newRow("turnaround") << false << false << false << 25.0 << 90.0 << false << false;
    QTest::newRow("circle-refly-turnaround") << true << false << true << 25.0 << 33.0 << false << false;
    QTest::newRow("images-in-turnarounds") << true << false << false << 25.0 << 0.0 << true << false;
    QTest::newRow("alternate") << false << false << false << 25.0 << 0.0 << false << true;
}

void SurveyComplexItemObstacleTest::_testObstacleAvoidance()
{
    QFETCH(bool, circle);
    QFETCH(bool, hover);
    QFETCH(bool, refly);
    QFETCH(double, turnaround);
    QFETCH(double, angle);
    QFETCH(bool, imagesInTurnarounds);
    QFETCH(bool, alternate);
    _surveyItem->turnAroundDistance()->setRawValue(turnaround);
    _surveyItem->hoverAndCapture()->setRawValue(hover);
    _surveyItem->refly90Degrees()->setRawValue(refly);
    _surveyItem->gridAngle()->setRawValue(angle);
    _surveyItem->cameraCalc()->adjustedFootprintSide()->setRawValue(20.0);
    _surveyItem->cameraTriggerInTurnAround()->setRawValue(imagesInTurnarounds);
    _surveyItem->flyAlternateTransects()->setRawValue(alternate);
    const int originalTransects = _surveyItem->_transectCount();
    const QGeoCoordinate origin = _polyVertices.first();
    QList<MissionItem*> originalItems;
    if (!hover && !imagesInTurnarounds) {
        _surveyItem->appendMissionItems(originalItems, this);
    }
    const QList<QLineF> originalCoverage = surveyCoverageSegments(originalItems, origin);
    QPolygonF field;
    for (const QGeoCoordinate& vertex : _polyVertices) {
        double north, east, down;
        QGCGeo::convertGeoToNed(vertex, origin, north, east, down);
        field.append(QPointF(east, north));
    }
    const QGeoCoordinate center = surveyCoordinate(origin, 50, -50);
    GeoFenceController* fences = planController()->geoFenceController();
    if (circle) {
        fences->circles()->append(new QGCFenceCircle(center, 15, false, fences));
    } else {
        auto* polygon = new QGCFencePolygon(false, fences);
        polygon->appendVertices(obstacleVertices(origin, QRectF(35, -65, 30, 30)));
        fences->polygons()->append(polygon);
    }

    QVERIFY(_surveyItem->dirty());
    QCOMPARE(_surveyItem->readyForSaveState(), VisualMissionItem::ReadyForSave);
    QVERIFY(_surveyItem->_transectCount() > originalTransects);
    QList<MissionItem*> items;
    _surveyItem->setSequenceNumber(7);
    _surveyItem->appendMissionItems(items, this);
    QCOMPARE(_surveyItem->sequenceNumber() + items.count() - 1, _surveyItem->lastSequenceNumber());
    QList<QGeoCoordinate> waypoints;
    int captures = 0;
    double lastTriggerDistance = -1;
    bool capturing = false;
    int transitionWaypoints = 0;
    for (const MissionItem* item : items) {
        QVERIFY(item->command() != MAV_CMD_CONDITION_GATE);
        if (item->command() == MAV_CMD_NAV_WAYPOINT) {
            waypoints.append(QGeoCoordinate(item->param5(), item->param6()));
            if (!capturing) {
                ++transitionWaypoints;
            }
        } else if (item->command() == MAV_CMD_IMAGE_START_CAPTURE) {
            ++captures;
        } else if (item->command() == MAV_CMD_DO_SET_CAM_TRIGG_DIST) {
            lastTriggerDistance = item->param1();
            if (circle && !imagesInTurnarounds && lastTriggerDistance > 0) {
                QVERIFY2(transitionWaypoints <= 10, "Circle detour contains too many short waypoint segments");
            }
            capturing = lastTriggerDistance > 0;
            transitionWaypoints = 0;
        }
    }
    QVERIFY(waypoints.count() > 4);
    const QVariantList visualPoints = _surveyItem->visualTransectPoints();
    QCOMPARE(waypoints.count(), visualPoints.count());
    for (int i = 0; i < waypoints.count(); ++i) {
        const QGeoCoordinate visualPoint = visualPoints[i].value<QGeoCoordinate>();
        QCOMPARE(waypoints[i].latitude(), visualPoint.latitude());
        QCOMPARE(waypoints[i].longitude(), visualPoint.longitude());
    }
    if (hover) {
        QCOMPARE(captures, _surveyItem->cameraShots());
        QCOMPARE(_surveyItem->additionalTimeDelay(), captures * 4.0);
    } else {
        QCOMPARE(lastTriggerDistance, 0.0);
    }
    if (!originalCoverage.isEmpty()) {
        const QList<QLineF> coverage = surveyCoverageSegments(items, origin);
        int previousRow = 0;
        bool reflyStarted = false;
        for (const QLineF& segment : coverage) {
            int row = -1;
            for (int i = 0; i < originalCoverage.count(); ++i) {
                if (distanceToSurveySegment(segment.p1(), originalCoverage[i]) < 0.05 && distanceToSurveySegment(segment.p2(), originalCoverage[i]) < 0.05) {
                    row = i;
                    break;
                }
            }
            QVERIFY2(row >= 0, "Obstacle avoidance changes the survey coverage lines");
            if (alternate) {
                QVERIFY2(row >= previousRow, "Obstacle avoidance changes the alternate transect order");
                QVERIFY2(QPointF::dotProduct(segment.p2() - segment.p1(), originalCoverage[row].p2() - originalCoverage[row].p1()) > 0,
                         "A split alternate transect reverses the survey direction");
            }
            const QLineF& first = originalCoverage.first();
            const bool reflySegment = std::abs(QPointF::dotProduct(segment.p2() - segment.p1(), first.p2() - first.p1())) < 0.5 * segment.length() * first.length();
            QVERIFY2(!reflyStarted || reflySegment, "Primary and refly coverage sweeps are interleaved");
            reflyStarted = reflyStarted || reflySegment;
            previousRow = row;
        }
        // Independently sample the original coverage lines outside the expanded exclusions.
        for (const QLineF& original : originalCoverage) {
            const int steps = qMax(1, qCeil(original.length() / 0.25));
            for (int step = 0; step <= steps; ++step) {
                const QPointF point = original.pointAt(double(step) / steps);
                double boundaryDistance;
                if (circle) {
                    boundaryDistance = -std::numeric_limits<double>::infinity();
                    for (int side = 0; side < 8; ++side) {
                        const double normalAngle = (side * 45.0 - angle) * M_PI / 180;
                        const QPointF normal(std::cos(normalAngle), std::sin(normalAngle));
                        boundaryDistance = qMax(boundaryDistance, QPointF::dotProduct(point - QPointF(50, -50), normal) - 17.1);
                    }
                } else {
                    boundaryDistance = qMax(qMax(32.9 - point.x(), point.x() - 67.1), qMax(-67.1 - point.y(), point.y() + 32.9));
                }
                if (std::abs(boundaryDistance) < 0.05) {
                    continue;
                }
                int coveringSegments = 0;
                for (const QLineF& segment : coverage) {
                    const bool parallel = std::abs(QPointF::dotProduct(segment.p2() - segment.p1(), original.p2() - original.p1())) > 0.5 * segment.length() * original.length();
                    if (parallel && distanceToSurveySegment(point, segment) < 0.05) {
                        ++coveringSegments;
                    }
                }
                if (turnaround > 0 && boundaryDistance > 0 && boundaryDistance <= turnaround + 0.05) {
                    // A transect ends a turnaround distance short of the exclusion, measured along the transect
                    QCOMPARE_LE(coveringSegments, 1);
                    continue;
                }
                QCOMPARE(coveringSegments, boundaryDistance > 0 ? 1 : 0);
            }
        }
    }
    // Check the segments actually flown, including turns and transitions, independently of the planner.
    for (int i = 1; i < waypoints.count(); ++i) {
        const double distance = waypoints[i - 1].distanceTo(waypoints[i]);
        const double azimuth = waypoints[i - 1].azimuthTo(waypoints[i]);
        const int steps = qMax(1, qCeil(distance / 0.25));
        for (int step = 0; step <= steps; ++step) {
            const QGeoCoordinate point = waypoints[i - 1].atDistanceAndAzimuth(distance * step / steps, azimuth);
            double north, east, down;
            QGCGeo::convertGeoToNed(point, origin, north, east, down);
            if (turnaround == 0) {
                const QPointF localPoint(east, north);
                double edgeDistance = std::numeric_limits<double>::infinity();
                for (int edge = 0; edge < field.count(); ++edge) {
                    const QPointF start = field[edge];
                    const QPointF direction = field[(edge + 1) % field.count()] - start;
                    const double t = std::clamp(QPointF::dotProduct(localPoint - start, direction) / QPointF::dotProduct(direction, direction), 0.0, 1.0);
                    edgeDistance = qMin(edgeDistance, QLineF(localPoint, start + direction * t).length());
                }
                QVERIFY2(field.containsPoint(localPoint, Qt::OddEvenFill) || edgeDistance < 0.05, "Flight segment leaves the survey boundary");
            }
            if (circle) {
                QVERIFY2(point.distanceTo(center) >= 16.95, "Flight segment enters the circle clearance");
            } else {
                const double dx = qMax(qMax(35.0 - east, east - 65.0), 0.0);
                const double dy = qMax(qMax(-65.0 - north, north + 35.0), 0.0);
                QVERIFY2(std::hypot(dx, dy) >= 1.95, "Flight segment enters the polygon clearance");
            }
        }
    }
}

void SurveyComplexItemObstacleTest::_testObstacleRouteEfficiency_data()
{
    QTest::addColumn<int>("entryPoint");
    QTest::addColumn<double>("spacing");
    QTest::addColumn<double>("maximumDistance");
    for (int entry = 0; entry < 4; ++entry) {
        QTest::newRow(qPrintable(QStringLiteral("entry-%1").arg(entry))) << entry << 10.0 << 1100.0;
    }
    QTest::newRow("dense") << 0 << 1.0 << 10000.0;
}

void SurveyComplexItemObstacleTest::_testObstacleRouteEfficiency()
{
    QFETCH(int, entryPoint);
    QFETCH(double, spacing);
    QFETCH(double, maximumDistance);
    _surveyItem->cameraTriggerInTurnAround()->setRawValue(false);
    _surveyItem->hoverAndCapture()->setRawValue(false);
    _surveyItem->refly90Degrees()->setRawValue(false);
    _surveyItem->flyAlternateTransects()->setRawValue(false);
    _surveyItem->cameraCalc()->adjustedFootprintSide()->setRawValue(spacing);
    for (int entry = 0; entry < entryPoint; ++entry) {
        _surveyItem->rotateEntryPoint();
    }
    const QGeoCoordinate entry = _surveyItem->coordinate();
    const QGeoCoordinate exit = _surveyItem->exitCoordinate();
    const QGeoCoordinate origin = _polyVertices.first();
    QList<MissionItem*> originalItems;
    _surveyItem->appendMissionItems(originalItems, this);
    int segmentCount = 0;
    double expectedCoverage = 0;
    for (const QLineF& segment : surveyCoverageSegments(originalItems, origin)) {
        const bool crossesBarrier = segment.x1() > 7.9 && segment.x1() < 92.1;
        segmentCount += crossesBarrier ? 2 : 1;
        // The 20 m barrier plus clearance removes 24.2 m from each crossing line.
        expectedCoverage += segment.length() - (crossesBarrier ? 24.2 : 0);
    }
    GeoFenceController* fences = planController()->geoFenceController();
    auto* polygon = new QGCFencePolygon(false, fences);
    polygon->appendVertices(obstacleVertices(origin, QRectF(10, -60, 80, 20)));
    fences->polygons()->append(polygon);

    QCOMPARE(_surveyItem->readyForSaveState(), VisualMissionItem::ReadyForSave);
    QVERIFY(_surveyItem->coordinate().distanceTo(entry) < 0.01);
    QVERIFY(_surveyItem->exitCoordinate().distanceTo(exit) < 0.01);
    QList<MissionItem*> items;
    _surveyItem->appendMissionItems(items, this);
    const QList<QLineF> coverage = surveyCoverageSegments(items, origin);
    QCOMPARE(coverage.count(), segmentCount);
    double coverageLength = 0;
    for (const QLineF& segment : coverage) {
        coverageLength += segment.length();
    }
    QVERIFY(std::abs(coverageLength - expectedCoverage) < 0.05);
    double distance = 0;
    QGeoCoordinate previous;
    for (const MissionItem* item : items) {
        if (item->command() == MAV_CMD_NAV_WAYPOINT) {
            const QGeoCoordinate coordinate = item->coordinate();
            if (previous.isValid()) {
                distance += previous.distanceTo(coordinate);
                const QLineF flight(localSurveyPoint(previous, origin), localSurveyPoint(coordinate, origin));
                const int steps = qMax(1, qCeil(flight.length() / 0.25));
                for (int step = 0; step <= steps; ++step) {
                    const QPointF point = flight.pointAt(double(step) / steps);
                    const double dx = qMax(qMax(10.0 - point.x(), point.x() - 90.0), 0.0);
                    const double dy = qMax(qMax(-60.0 - point.y(), point.y() + 40.0), 0.0);
                    QVERIFY2(std::hypot(dx, dy) >= 1.95, "Optimized route enters the barrier clearance");
                    QVERIFY(point.x() >= -0.05 && point.x() <= 100.05);
                    QVERIFY(point.y() >= -100.05 && point.y() <= 0.05);
                }
            }
            previous = coordinate;
        }
    }
    QVERIFY2(distance < maximumDistance, qPrintable(QStringLiteral("Survey route is %1 m").arg(distance)));
}

void SurveyComplexItemObstacleTest::_testIgnoredObstacles_data()
{
    QTest::addColumn<bool>("circle");
    QTest::addColumn<bool>("inclusion");
    QTest::addColumn<int>("vertices");
    QTest::addColumn<bool>("validCenter");
    QTest::addColumn<double>("radius");
    QTest::newRow("inclusion-polygon") << false << true << 4 << true << 200.0;
    QTest::newRow("empty-polygon") << false << false << 0 << true << 200.0;
    QTest::newRow("one-vertex-polygon") << false << false << 1 << true << 200.0;
    QTest::newRow("two-vertex-polygon") << false << false << 2 << true << 200.0;
    QTest::newRow("inclusion-circle") << true << true << 0 << true << 200.0;
    QTest::newRow("invalid-center") << true << false << 0 << false << 200.0;
    QTest::newRow("zero-radius") << true << false << 0 << true << 0.0;
    QTest::newRow("negative-radius") << true << false << 0 << true << -10.0;
    QTest::newRow("nan-radius") << true << false << 0 << true << qQNaN();
    QTest::newRow("infinite-radius") << true << false << 0 << true << std::numeric_limits<double>::infinity();
}

void SurveyComplexItemObstacleTest::_testIgnoredObstacles()
{
    QFETCH(bool, circle);
    QFETCH(bool, inclusion);
    QFETCH(int, vertices);
    QFETCH(bool, validCenter);
    QFETCH(double, radius);
    const QGeoCoordinate origin = _polyVertices.first();
    GeoFenceController* fences = planController()->geoFenceController();
    fences->circles()->append(new QGCFenceCircle(surveyCoordinate(origin, 42, -50), 10, false, fences));
    const QVariantList originalPoints = _surveyItem->visualTransectPoints();
    QVERIFY(!originalPoints.isEmpty());

    if (circle) {
        const QGeoCoordinate center = validCenter ? surveyCoordinate(origin, 50, -50) : QGeoCoordinate();
        fences->circles()->append(new QGCFenceCircle(center, radius, inclusion, fences));
    } else {
        auto* polygon = new QGCFencePolygon(inclusion, fences);
        polygon->appendVertices(obstacleVertices(origin, QRectF(-10, -110, 120, 120)).mid(0, vertices));
        fences->polygons()->append(polygon);
    }

    QCOMPARE(_surveyItem->visualTransectPoints(), originalPoints);
    QCOMPARE(_surveyItem->readyForSaveState(), VisualMissionItem::ReadyForSave);
    QVERIFY(_surveyItem->obstacleError().isEmpty());
}

void SurveyComplexItemObstacleTest::_testObstacleSegmentLimit()
{
    _surveyItem->cameraCalc()->adjustedFootprintSide()->setRawValue(0.15);
    QVERIFY(_surveyItem->_transectCount() > TransectStyleComplexItem::maxTransectCount / 2);
    QVERIFY(_surveyItem->_transectCount() <= TransectStyleComplexItem::maxTransectCount);
    GeoFenceController* fences = planController()->geoFenceController();
    auto* polygon = new QGCFencePolygon(false, fences);
    polygon->appendVertices(obstacleVertices(_polyVertices.first(), QRectF(10, -60, 80, 20)));
    QSignalSpy errorSpy(_surveyItem, &SurveyComplexItem::obstacleErrorChanged);
    fences->polygons()->append(polygon);

    QCOMPARE(_surveyItem->readyForSaveState(), VisualMissionItem::NotReadyForSaveData);
    QVERIFY(_surveyItem->obstacleError().contains(QStringLiteral("too many survey segments")));
    QCOMPARE(errorSpy.count(), 1);
    QVERIFY(_surveyItem->visualTransectPoints().isEmpty());
    QList<MissionItem*> items;
    _surveyItem->appendMissionItems(items, this);
    QVERIFY(items.isEmpty());

    _surveyItem->cameraCalc()->adjustedFootprintSide()->setRawValue(10.0);
    QCOMPARE(_surveyItem->readyForSaveState(), VisualMissionItem::ReadyForSave);
    QVERIFY(_surveyItem->obstacleError().isEmpty());
    QCOMPARE(errorSpy.count(), 2);
    _surveyItem->appendMissionItems(items, this);
    QVERIFY(!items.isEmpty());
    QVERIFY(_surveyItem->_transectCount() <= TransectStyleComplexItem::maxTransectCount);
}

void SurveyComplexItemObstacleTest::_testTurnaroundDistanceKeptAtFences_data()
{
    QTest::addColumn<QRectF>("fence");
    QTest::addColumn<int>("expectedTransectCount");
    // The survey is 100m square, from (0, 0) to (100, -100), with two north-south transects
    QTest::newRow("fence-inside-survey") << QRectF(10, -60, 80, 20) << 4;
    QTest::newRow("fence-in-turnaround-area") << QRectF(10, 5, 80, 10) << 2;
    QTest::newRow("fence-over-survey-edge") << QRectF(10, -10, 80, 20) << 2;
    // The pieces between the fence and the survey edge are too short to fit a turnaround, so they are not flown
    QTest::newRow("fence-near-survey-edge") << QRectF(10, -20, 80, 10) << 2;
}

void SurveyComplexItemObstacleTest::_testTurnaroundDistanceKeptAtFences()
{
    QFETCH(QRectF, fence);
    QFETCH(int, expectedTransectCount);

    constexpr double turnaroundDistance = 25.0;
    _surveyItem->turnAroundDistance()->setRawValue(turnaroundDistance);
    GeoFenceController* const fences = planController()->geoFenceController();
    auto* const polygon = new QGCFencePolygon(false /* inclusion */, fences);
    polygon->appendVertices(obstacleVertices(_polyVertices.first(), fence));
    fences->polygons()->append(polygon);
    QVERIFY(_surveyItem->obstacleError().isEmpty());

    const QVariantList points = _surveyItem->visualTransectPoints();
    const QList<int> entryIndices = _surveyItem->visualTransectEntryIndices();
    const QList<int> exitIndices = _surveyItem->visualTransectExitIndices();
    QCOMPARE(entryIndices.count(), expectedTransectCount);
    QCOMPARE(exitIndices.count(), entryIndices.count());
    const auto point = [&points](int index) { return points[index].value<QGeoCoordinate>(); };
    for (int i = 0; i < entryIndices.count(); i++) {
        QVERIFY(entryIndices[i] > 0);
        QVERIFY(exitIndices[i] + 1 < points.count());
        QCOMPARE_LT(std::abs(point(entryIndices[i] - 1).distanceTo(point(entryIndices[i])) - turnaroundDistance), 0.1);
        QCOMPARE_LT(std::abs(point(exitIndices[i]).distanceTo(point(exitIndices[i] + 1)) - turnaroundDistance), 0.1);
    }
}

void SurveyComplexItemObstacleTest::_testHoverCaptureDelay_data()
{
    QTest::addColumn<bool>("obstacle");
    QTest::addColumn<bool>("hover");
    QTest::addColumn<double>("turnaround");
    QTest::addColumn<bool>("refly");
    QTest::newRow("continuous") << false << false << 0.0 << false;
    QTest::newRow("continuous-obstacle") << true << false << 25.0 << false;
    QTest::newRow("hover") << false << true << 0.0 << false;
    QTest::newRow("hover-turnaround") << false << true << 25.0 << false;
    QTest::newRow("hover-refly") << false << true << 0.0 << true;
    QTest::newRow("hover-obstacle") << true << true << 0.0 << false;
    QTest::newRow("hover-obstacle-turnaround") << true << true << 25.0 << false;
    QTest::newRow("hover-obstacle-refly") << true << true << 0.0 << true;
}

void SurveyComplexItemObstacleTest::_testHoverCaptureDelay()
{
    QFETCH(bool, obstacle);
    QFETCH(bool, hover);
    QFETCH(double, turnaround);
    QFETCH(bool, refly);
    _surveyItem->hoverAndCapture()->setRawValue(hover);
    _surveyItem->turnAroundDistance()->setRawValue(turnaround);
    _surveyItem->refly90Degrees()->setRawValue(refly);
    if (obstacle) {
        GeoFenceController* fences = planController()->geoFenceController();
        fences->circles()->append(new QGCFenceCircle(surveyCoordinate(_polyVertices.first(), 42, -50), 15, false, fences));
    }
    QCOMPARE(_surveyItem->readyForSaveState(), VisualMissionItem::ReadyForSave);
    QList<MissionItem*> items;
    _surveyItem->appendMissionItems(items, this);
    int captures = 0;
    double waypointDelay = 0;
    for (const MissionItem* item : items) {
        if (item->command() == MAV_CMD_IMAGE_START_CAPTURE) {
            ++captures;
        } else if (item->command() == MAV_CMD_NAV_WAYPOINT) {
            waypointDelay += item->param1();
        }
    }
    if (hover) {
        QVERIFY(captures > 0);
        QCOMPARE(waypointDelay, captures * 4.0);
    } else {
        QCOMPARE(captures, 0);
        QCOMPARE(waypointDelay, 0.0);
    }
    QCOMPARE(_surveyItem->additionalTimeDelay(), waypointDelay);
}

void SurveyComplexItemObstacleTest::_testObstacleChanges()
{
    _surveyItem->turnAroundDistance()->setRawValue(0);
    const QVariantList originalPoints = _surveyItem->visualTransectPoints();
    GeoFenceController* fences = planController()->geoFenceController();
    auto* polygon = new QGCFencePolygon(true, fences);
    polygon->appendVertices(obstacleVertices(_polyVertices.first(), QRectF(30, -65, 35, 30)));
    fences->polygons()->append(polygon);
    QCOMPARE(_surveyItem->visualTransectPoints(), originalPoints);

    polygon->setInclusion(false);
    QVERIFY(_surveyItem->visualTransectPoints() != originalPoints);
    // Changes must still rebuild after the fence and its model are already dirty.
    const QVariantList obstaclePoints = _surveyItem->visualTransectPoints();
    polygon->setCenter(surveyCoordinate(_polyVertices.first(), 50, -25));
    QTRY_VERIFY_WITH_TIMEOUT(_surveyItem->visualTransectPoints() != obstaclePoints, TestTimeout::shortMs());
    polygon->setInclusion(true);
    QCOMPARE(_surveyItem->visualTransectPoints(), originalPoints);
    polygon->setInclusion(false);
    fences->deletePolygon(0);
    QCOMPARE(_surveyItem->visualTransectPoints(), originalPoints);

    auto* circle = new QGCFenceCircle(surveyCoordinate(_polyVertices.first(), 42, -50), 10, false, fences);
    fences->circles()->append(circle);
    const QVariantList circlePoints = _surveyItem->visualTransectPoints();
    circle->radius()->setRawValue(20);
    QVERIFY(_surveyItem->visualTransectPoints() != circlePoints);
    circle->setCenter(surveyCoordinate(_polyVertices.first(), 500, -50));
    QCOMPARE(_surveyItem->visualTransectPoints(), originalPoints);
    fences->deleteCircle(0);
    QCOMPARE(_surveyItem->visualTransectPoints(), originalPoints);
}

void SurveyComplexItemObstacleTest::_testFenceDragRebuildsOnlyWhenDragEnds_data()
{
    QTest::addColumn<QString>("drag");
    QTest::newRow("polygon-vertex") << QStringLiteral("polygonVertex");
    QTest::newRow("circle-center") << QStringLiteral("circleCenter");
    QTest::newRow("circle-radius") << QStringLiteral("circleRadius");
}

void SurveyComplexItemObstacleTest::_testFenceDragRebuildsOnlyWhenDragEnds()
{
    QFETCH(QString, drag);

    const QGeoCoordinate origin = _polyVertices.first();
    GeoFenceController* const fences = planController()->geoFenceController();
    QGCFencePolygon* polygon = nullptr;
    QGCFenceCircle* circle = nullptr;
    if (drag == QStringLiteral("polygonVertex")) {
        polygon = new QGCFencePolygon(false /* inclusion */, fences);
        polygon->appendVertices(obstacleVertices(origin, QRectF(10, -60, 80, 20)));
        fences->polygons()->append(polygon);
    } else {
        circle = new QGCFenceCircle(surveyCoordinate(origin, 50, -50), 20, false /* inclusion */, fences);
        fences->circles()->append(circle);
    }
    const QVariantList pointsBeforeDrag = _surveyItem->visualTransectPoints();
    QSignalSpy rebuildSpy(_surveyItem, &TransectStyleComplexItem::visualTransectPointsChanged);

    // Each step of a drag moves the fence, which is too often to route the survey again
    if (polygon) {
        polygon->setVertexDrag(true);
        polygon->adjustVertex(0, surveyCoordinate(origin, 10, -30));
    } else {
        circle->setDragging(true);
        if (drag == QStringLiteral("circleCenter")) {
            circle->setCenter(surveyCoordinate(origin, 50, -30));
        } else {
            circle->radius()->setRawValue(35);
        }
    }
    QCoreApplication::processEvents();
    QCOMPARE(rebuildSpy.count(), 0);
    QCOMPARE(_surveyItem->visualTransectPoints(), pointsBeforeDrag);

    if (polygon) {
        polygon->setVertexDrag(false);
    } else {
        circle->setDragging(false);
    }
    QCOMPARE(rebuildSpy.count(), 1);
    QVERIFY(_surveyItem->visualTransectPoints() != pointsBeforeDrag);
}

void SurveyComplexItemObstacleTest::_testFenceOutOfReachDoesNotRebuild_data()
{
    QTest::addColumn<QString>("edit");
    QTest::newRow("far-exclusion-added") << QStringLiteral("addFarExclusion");
    QTest::newRow("far-exclusion-moved") << QStringLiteral("moveFarExclusion");
    QTest::newRow("inclusion-added-beside-exclusion-in-reach") << QStringLiteral("addInclusion");
}

void SurveyComplexItemObstacleTest::_testFenceOutOfReachDoesNotRebuild()
{
    QFETCH(QString, edit);

    const QGeoCoordinate origin = _polyVertices.first();
    GeoFenceController* const fences = planController()->geoFenceController();
    const auto addFence = [&](const QRectF& bounds, bool inclusion) {
        auto* const polygon = new QGCFencePolygon(inclusion, fences);
        polygon->appendVertices(obstacleVertices(origin, bounds));
        fences->polygons()->append(polygon);
        return polygon;
    };
    // The survey is 100m square, from (0, 0) to (100, -100)
    const QRectF farAway(1000, -1100, 50, 50);
    QGCFencePolygon* farFence = nullptr;
    if (edit == QStringLiteral("moveFarExclusion")) {
        farFence = addFence(farAway, false /* inclusion */);
    } else if (edit == QStringLiteral("addInclusion")) {
        addFence(QRectF(10, -60, 80, 20), false /* inclusion */);
    }
    _surveyItem->setDirty(false);
    QSignalSpy rebuildSpy(_surveyItem, &TransectStyleComplexItem::visualTransectPointsChanged);

    // A rebuild would discard the mission items of a survey loaded from a plan
    if (edit == QStringLiteral("addFarExclusion")) {
        addFence(farAway, false /* inclusion */);
    } else if (edit == QStringLiteral("moveFarExclusion")) {
        farFence->setCenter(surveyCoordinate(origin, 2000, -2000));
        QCoreApplication::processEvents();
    } else {
        addFence(QRectF(-500, -600, 1100, 1100), true /* inclusion */);
    }
    QCOMPARE(rebuildSpy.count(), 0);
    QVERIFY(!_surveyItem->dirty());
}

void SurveyComplexItemObstacleTest::_testClearanceKeptAtSharpFenceCorner_data()
{
    // The transects are 5m apart, so one of these tips has a transect passing within the clearance of it
    QTest::addColumn<double>("tipEast");
    for (const double tipEast : {19.0, 20.0, 21.0, 22.0, 23.0}) {
        QTest::addRow("tip-at-%d", int(tipEast)) << tipEast;
    }
}

void SurveyComplexItemObstacleTest::_testClearanceKeptAtSharpFenceCorner()
{
    QFETCH(double, tipEast);

    // A narrow triangle whose 11 degree tip points across the north-south transects
    const QGeoCoordinate origin = _polyVertices.first();
    const QPolygonF triangle{QPointF(tipEast, -50), QPointF(tipEast + 60, -44), QPointF(tipEast + 60, -56)};
    _surveyItem->cameraCalc()->adjustedFootprintSide()->setRawValue(5.0);
    GeoFenceController* const fences = planController()->geoFenceController();
    auto* const polygon = new QGCFencePolygon(false /* inclusion */, fences);
    for (const QPointF& vertex : triangle) {
        polygon->appendVertex(surveyCoordinate(origin, vertex.x(), vertex.y()));
    }
    fences->polygons()->append(polygon);
    QVERIFY(_surveyItem->obstacleError().isEmpty());

    const QVariantList points = _surveyItem->visualTransectPoints();
    QVERIFY(points.count() > 2);
    double closest = std::numeric_limits<double>::infinity();
    for (int i = 1; i < points.count(); i++) {
        const QLineF leg(localSurveyPoint(points[i - 1].value<QGeoCoordinate>(), origin), localSurveyPoint(points[i].value<QGeoCoordinate>(), origin));
        const int steps = qMax(1, qCeil(leg.length() / 0.25));
        for (int step = 0; step <= steps; step++) {
            const QPointF sample = leg.pointAt(double(step) / steps);
            QVERIFY2(!triangle.containsPoint(sample, Qt::OddEvenFill), "The flight path enters the exclusion fence");
            for (int edge = 0; edge < triangle.count(); edge++) {
                closest = qMin(closest, distanceToSurveySegment(sample, QLineF(triangle[edge], triangle[(edge + 1) % triangle.count()])));
            }
        }
    }
    QCOMPARE_GE(closest, 1.95);
}

void SurveyComplexItemObstacleTest::_testCameraOffOnlyOnDetourLegs_data()
{
    QTest::addColumn<double>("turnaround");
    QTest::newRow("no-turnarounds") << 0.0;
    QTest::newRow("turnarounds") << 25.0;
}

void SurveyComplexItemObstacleTest::_testCameraOffOnlyOnDetourLegs()
{
    QFETCH(double, turnaround);

    // Images in turnarounds keeps the camera on between transects, which a detour around a fence is not
    _surveyItem->turnAroundDistance()->setRawValue(turnaround);
    _surveyItem->cameraTriggerInTurnAround()->setRawValue(true);
    GeoFenceController* const fences = planController()->geoFenceController();
    auto* const polygon = new QGCFencePolygon(false /* inclusion */, fences);
    polygon->appendVertices(obstacleVertices(_polyVertices.first(), QRectF(10, -60, 80, 20)));
    fences->polygons()->append(polygon);
    QVERIFY(_surveyItem->obstacleError().isEmpty());

    // The points between the end of one transect, with its turnaround, and the start of the next are the detour
    const QVariantList points = _surveyItem->visualTransectPoints();
    const QList<int> entryIndices = _surveyItem->visualTransectEntryIndices();
    const QList<int> exitIndices = _surveyItem->visualTransectExitIndices();
    const int turnaroundPoints = turnaround > 0 ? 1 : 0;
    QList<bool> detourPoint(points.count(), false);
    int detourPointCount = 0;
    for (int i = 0; i + 1 < entryIndices.count(); i++) {
        for (int index = exitIndices[i] + turnaroundPoints + 1; index < entryIndices[i + 1] - turnaroundPoints; index++) {
            detourPoint[index] = true;
            detourPointCount++;
        }
    }
    QCOMPARE_GT(detourPointCount, 0);

    QList<MissionItem*> items;
    _surveyItem->appendMissionItems(items, this);
    QCOMPARE(_surveyItem->sequenceNumber() + items.count() - 1, _surveyItem->lastSequenceNumber());
    QList<bool> cameraOnAfterPoint;
    bool cameraOn = false;
    for (const MissionItem* item : items) {
        if (item->command() == MAV_CMD_NAV_WAYPOINT) {
            cameraOnAfterPoint.append(cameraOn);
        } else if (item->command() == MAV_CMD_DO_SET_CAM_TRIGG_DIST) {
            cameraOn = item->param1() > 0;
            QVERIFY(!cameraOnAfterPoint.isEmpty());
            cameraOnAfterPoint.last() = cameraOn;
        }
    }
    QCOMPARE(cameraOnAfterPoint.count(), points.count());

    double cameraOnDistance = 0;
    for (int index = 0; index + 1 < points.count(); index++) {
        const bool detourLeg = detourPoint[index] || detourPoint[index + 1];
        QVERIFY2(cameraOnAfterPoint[index] == !detourLeg,
                 qPrintable(QStringLiteral("Camera is %1 on the leg from point %2, which is %3 a detour")
                                .arg(cameraOnAfterPoint[index] ? QStringLiteral("on") : QStringLiteral("off"))
                                .arg(index)
                                .arg(detourLeg ? QStringLiteral("part of") : QStringLiteral("not"))));
        if (!detourLeg) {
            cameraOnDistance += points[index].value<QGeoCoordinate>().distanceTo(points[index + 1].value<QGeoCoordinate>());
        }
    }
    QVERIFY(!cameraOnAfterPoint.last());
    QCOMPARE_LE(std::abs(_surveyItem->cameraShots() - qCeil(cameraOnDistance / _surveyItem->triggerDistance())), 1);
}

void SurveyComplexItemObstacleTest::_testBlockedSurvey_data()
{
    QTest::addColumn<QRectF>("obstacle");
    QTest::addColumn<bool>("toInclusion");
    QTest::newRow("disconnected") << QRectF(48, -110, 4, 120) << false;
    QTest::newRow("fully-covered") << QRectF(-10, -110, 120, 120) << false;
    QTest::newRow("fully-covered-to-inclusion") << QRectF(-10, -110, 120, 120) << true;
}

void SurveyComplexItemObstacleTest::_testBlockedSurvey()
{
    QFETCH(QRectF, obstacle);
    QFETCH(bool, toInclusion);
    _surveyItem->turnAroundDistance()->setRawValue(0);
    GeoFenceController* fences = planController()->geoFenceController();
    auto* polygon = new QGCFencePolygon(false, fences);
    polygon->appendVertices(obstacleVertices(_polyVertices.first(), obstacle));
    fences->polygons()->append(polygon);
    QCOMPARE(_surveyItem->readyForSaveState(), VisualMissionItem::NotReadyForSaveData);
    QVERIFY(!_surveyItem->obstacleError().isEmpty());
    QVERIFY(_surveyItem->visualTransectPoints().isEmpty());
    QList<MissionItem*> items;
    _surveyItem->appendMissionItems(items, this);
    QVERIFY(items.isEmpty());
    if (toInclusion) {
        polygon->setInclusion(true);
    } else {
        fences->deletePolygon(0);
    }
    QCOMPARE(_surveyItem->readyForSaveState(), VisualMissionItem::ReadyForSave);
    QVERIFY(_surveyItem->obstacleError().isEmpty());
    QVERIFY(!_surveyItem->visualTransectPoints().isEmpty());
}

void SurveyComplexItemObstacleTest::_testObstacleLoad()
{
    _surveyItem->turnAroundDistance()->setRawValue(0);
    QJsonArray savedItems;
    _surveyItem->save(savedItems);
    QString error;
    SurveyComplexItem loaded(planController(), false, QString());
    QVERIFY2(loaded.load(savedItems.first().toObject(), 19, error), qPrintable(error));
    QList<MissionItem*> loadedItems;
    loaded.appendMissionItems(loadedItems, this);
    QVERIFY(!loadedItems.isEmpty());
    QCOMPARE(loadedItems.first()->sequenceNumber(), 19);
    const QVariantList savedPoints = loaded.visualTransectPoints();
    GeoFenceController* fences = planController()->geoFenceController();
    auto* polygon = new QGCFencePolygon(false, fences);
    polygon->appendVertices(obstacleVertices(_polyVertices.first(), QRectF(30, -65, 35, 30)));
    fences->polygons()->append(polygon);
    // A load keeps the saved transects, even when they cross an exclusion fence
    QVERIFY(_surveyItem->visualTransectPoints() != savedPoints);
    QVERIFY2(_surveyItem->load(savedItems.first().toObject(), 0, error), qPrintable(error));
    QCOMPARE(_surveyItem->visualTransectPoints(), savedPoints);
}

UT_REGISTER_TEST(SurveyComplexItemTest, TestLabel::Unit, TestLabel::MissionManager)
UT_REGISTER_TEST(SurveyComplexItemObstacleTest, TestLabel::Unit, TestLabel::MissionManager)
