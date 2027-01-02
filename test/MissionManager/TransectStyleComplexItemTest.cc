#include "TransectStyleComplexItemTest.h"

#include <QtCore/QCoreApplication>
#include <QtTest/QSignalSpy>

#include "FlightPathSegment.h"
#include "MissionController.h"
#include "PlanMasterController.h"
#include "QGroundControlQmlGlobal.h"
#include "QmlObjectListModel.h"
#include "TerrainElevation.h"
#include "TerrainTest.h"

void TransectStyleComplexItemTest::init()
{
    TransectStyleComplexItemTestBase::init();
    _transectStyleItem = new TestTransectStyleItem(planController());
    _transectStyleItem->cameraTriggerInTurnAround()->setRawValue(false);
    _transectStyleItem->cameraCalc()->setCameraBrand(CameraCalc::canonicalManualCameraName());
    _transectStyleItem->cameraCalc()->valueSetIsDistance()->setRawValue(true);
    _transectStyleItem->cameraCalc()->distanceToSurface()->setRawValue(100);
    _transectStyleItem->setDirty(false);
    _multiSpy = std::make_unique<MultiSignalSpy>();
    QVERIFY(_multiSpy->init(_transectStyleItem));
}

void TransectStyleComplexItemTest::cleanup()
{
    _multiSpy.reset();
    TransectStyleComplexItemTestBase::cleanup();
    // These items are deleted when planController() is deleted
    _transectStyleItem = nullptr;
}

void TransectStyleComplexItemTest::_testDirty()
{
    QVERIFY(!_transectStyleItem->dirty());
    _transectStyleItem->setDirty(false);
    QVERIFY(!_transectStyleItem->dirty());
    QVERIFY(_multiSpy->noneEmitted());
    _transectStyleItem->setDirty(true);
    QVERIFY(_transectStyleItem->dirty());
    QVERIFY(_multiSpy->onlyEmittedOnce("dirtyChanged"));
    QVERIFY(_multiSpy->argument<bool>("dirtyChanged"));
    _multiSpy->clearAllSignals();
    _transectStyleItem->setDirty(false);
    QVERIFY(!_transectStyleItem->dirty());
    QVERIFY(_multiSpy->onlyEmittedOnce("dirtyChanged"));
    _multiSpy->clearAllSignals();
    // These facts should set dirty when changed
    QList<Fact*> rgFacts;
    rgFacts << _transectStyleItem->turnAroundDistance() << _transectStyleItem->cameraTriggerInTurnAround() << _transectStyleItem->hoverAndCapture()
            << _transectStyleItem->refly90Degrees();
    for (Fact* fact : rgFacts) {
        qCDebug(UnitTestLog) << fact->name();
        QVERIFY(!_transectStyleItem->dirty());
        changeFactValue(fact);
        QVERIFY(_multiSpy->emittedOnce("dirtyChanged"));
        _transectStyleItem->setDirty(false);
        _multiSpy->clearAllSignals();
    }
    rgFacts.clear();
    _transectStyleItem->adjustSurveyAreaPolygon();
    QVERIFY_TRUE_WAIT(_transectStyleItem->dirty(), TestTimeout::mediumMs());
    _transectStyleItem->setDirty(false);
    QVERIFY(!_transectStyleItem->surveyAreaPolygon()->dirty());
    _multiSpy->clearAllSignals();
    changeFactValue(_transectStyleItem->cameraCalc()->distanceToSurface());
    QVERIFY(_transectStyleItem->dirty());
    _transectStyleItem->setDirty(false);
    QVERIFY(!_transectStyleItem->cameraCalc()->dirty());
    _multiSpy->clearAllSignals();
}

void TransectStyleComplexItemTest::_testRebuildTransects()
{
    _transectStyleItem->cameraCalc()->setCameraBrand(CameraCalc::xlatCustomCameraName());
    // Changing the survey polygon should trigger:
    //  _rebuildTransects calls
    //  coveredAreaChanged signal
    //  lastSequenceNumberChanged signal
    _transectStyleItem->adjustSurveyAreaPolygon();
    QVERIFY_TRUE_WAIT(_transectStyleItem->rebuildTransectsPhase1Called, TestTimeout::mediumMs());
    QVERIFY_TRUE_WAIT(_transectStyleItem->recalcCameraShotsCalled, TestTimeout::mediumMs());
    QVERIFY_TRUE_WAIT(_multiSpy->emitted("coveredAreaChanged", "lastSequenceNumberChanged"), TestTimeout::mediumMs());
    _transectStyleItem->rebuildTransectsPhase1Called = false;
    _transectStyleItem->recalcCameraShotsCalled = false;
    _transectStyleItem->recalcComplexDistanceCalled = false;
    _transectStyleItem->setDirty(false);
    _multiSpy->clearAllSignals();
    // Changes to these facts should trigger:
    //  _rebuildTransects calls
    //  lastSequenceNumberChanged signal
    QList<Fact*> rgFacts;
    rgFacts << _transectStyleItem->turnAroundDistance() << _transectStyleItem->cameraTriggerInTurnAround() << _transectStyleItem->hoverAndCapture()
            << _transectStyleItem->refly90Degrees() << _transectStyleItem->cameraCalc()->frontalOverlap() << _transectStyleItem->cameraCalc()->sideOverlap();
    for (Fact* fact : rgFacts) {
        qCDebug(UnitTestLog) << fact->name();
        changeFactValue(fact);
        QVERIFY(_transectStyleItem->rebuildTransectsPhase1Called);
        QVERIFY(_transectStyleItem->recalcCameraShotsCalled);
        QVERIFY(_multiSpy->emitted("lastSequenceNumberChanged"));
        _transectStyleItem->setDirty(false);
        _multiSpy->clearAllSignals();
        _transectStyleItem->rebuildTransectsPhase1Called = false;
        _transectStyleItem->recalcCameraShotsCalled = false;
        _transectStyleItem->recalcComplexDistanceCalled = false;
    }
    rgFacts.clear();
    _transectStyleItem->cameraCalc()->valueSetIsDistance()->setRawValue(false);
    _transectStyleItem->rebuildTransectsPhase1Called = false;
    _transectStyleItem->recalcCameraShotsCalled = false;
    _transectStyleItem->recalcComplexDistanceCalled = false;
    changeFactValue(_transectStyleItem->cameraCalc()->imageDensity());
    QVERIFY(_transectStyleItem->rebuildTransectsPhase1Called);
    QVERIFY(_transectStyleItem->recalcCameraShotsCalled);
    QVERIFY(_multiSpy->emitted("lastSequenceNumberChanged"));
    _multiSpy->clearAllSignals();
    _transectStyleItem->cameraCalc()->valueSetIsDistance()->setRawValue(true);
    _transectStyleItem->rebuildTransectsPhase1Called = false;
    _transectStyleItem->recalcCameraShotsCalled = false;
    _transectStyleItem->recalcComplexDistanceCalled = false;
    changeFactValue(_transectStyleItem->cameraCalc()->distanceToSurface());
    QVERIFY(_transectStyleItem->rebuildTransectsPhase1Called);
    QVERIFY(_transectStyleItem->recalcCameraShotsCalled);
    QVERIFY(_multiSpy->emitted("lastSequenceNumberChanged"));
    _multiSpy->clearAllSignals();
}

void TransectStyleComplexItemTest::_repeatedUpdatesRebuildFlightPathOnce()
{
    QCoreApplication::sendPostedEvents(_transectStyleItem, QEvent::MetaCall);
    QSignalSpy rebuiltSpy(_transectStyleItem->flightPathSegments(), &QmlObjectListModel::modelReset);
    QVERIFY(rebuiltSpy.isValid());

    for (int i = 0; i < 3; i++) {
        emit _transectStyleItem->_updateFlightPathSegmentsSignal();
    }
    QCoreApplication::sendPostedEvents(_transectStyleItem, QEvent::MetaCall);

    QCOMPARE(rebuiltSpy.count(), 1);
}

void TransectStyleComplexItemTest::_testDistanceSignalling()
{
    _transectStyleItem->adjustSurveyAreaPolygon();
    QVERIFY_TRUE_WAIT(_multiSpy->emitted("complexDistanceChanged", "greatestDistanceToChanged"), TestTimeout::mediumMs());
    _transectStyleItem->setDirty(false);
    _multiSpy->clearAllSignals();
    QList<Fact*> rgFacts;
    rgFacts << _transectStyleItem->turnAroundDistance() << _transectStyleItem->hoverAndCapture() << _transectStyleItem->refly90Degrees();
    for (Fact* fact : rgFacts) {
        qCDebug(UnitTestLog) << fact->name();
        changeFactValue(fact);
        QVERIFY(_multiSpy->emitted("complexDistanceChanged", "greatestDistanceToChanged"));
        _transectStyleItem->setDirty(false);
        _multiSpy->clearAllSignals();
    }
    rgFacts.clear();
}

void TransectStyleComplexItemTest::_testAltitudes()
{
    _transectStyleItem->cameraCalc()->distanceToSurface()->setRawValue(50);
    _transectStyleItem->cameraCalc()->adjustedFootprintFrontal()->setRawValue(10);
    _transectStyleItem->cameraCalc()->adjustedFootprintSide()->setRawValue(10);
    qCDebug(UnitTestLog) << _transectStyleItem->_transectCount();
    QList<MissionItem*> rgItems;
    _transectStyleItem->appendMissionItems(rgItems, this);
    for (const MissionItem* missionItem : rgItems) {
        if (missionItem->command() == MAV_CMD_NAV_WAYPOINT) {
            qCDebug(UnitTestLog) << missionItem->param7();
        }
    }
}

void TransectStyleComplexItemTest::_testStaleTerrainAnswerIsIgnored()
{
    _transectStyleItem->cameraCalc()->setDistanceMode(QGroundControlQmlGlobal::AltitudeFrameCalcAboveTerrain);
    _transectStyleItem->adjustSurveyAreaPolygon();
    _transectStyleItem->terrainAnswerFailed();
    QCOMPARE(_transectStyleItem->readyForSaveState(), VisualMissionItem::NotReadyForSaveTerrain);

    QSignalSpy modeReadySpy(_transectStyleItem, &VisualMissionItem::readyForSaveStateChanged);
    _transectStyleItem->cameraCalc()->setDistanceMode(QGroundControlQmlGlobal::AltitudeFrameRelative);
    QCOMPARE(_transectStyleItem->readyForSaveState(), VisualMissionItem::ReadyForSave);
    QVERIFY(!modeReadySpy.isEmpty());
    _transectStyleItem->cameraCalc()->setDistanceMode(QGroundControlQmlGlobal::AltitudeFrameCalcAboveTerrain);

    const TerrainPathHeights::Segment segmentHeights{.heights = {10.0, 10.0}};
    _transectStyleItem->terrainAnswerArrived({segmentHeights});
    QCOMPARE(_transectStyleItem->readyForSaveState(), VisualMissionItem::ReadyForSave);
    QSignalSpy readySpy(_transectStyleItem, &VisualMissionItem::readyForSaveStateChanged);
    _transectStyleItem->terrainAnswerArrived({segmentHeights, segmentHeights, segmentHeights});
    QCOMPARE(_transectStyleItem->readyForSaveState(), VisualMissionItem::ReadyForSave);
    QCOMPARE(readySpy.count(), 0);

    _transectStyleItem->cameraCalc()->setDistanceMode(QGroundControlQmlGlobal::AltitudeFrameTerrain);
    _transectStyleItem->adjustSurveyAreaPolygon();
    _transectStyleItem->terrainAnswerArrived({segmentHeights});
    QVERIFY(qIsNaN(_transectStyleItem->amslEntryAlt()));

    _transectStyleItem->cameraCalc()->setDistanceMode(QGroundControlQmlGlobal::AltitudeFrameCalcAboveTerrain);
    _transectStyleItem->surveyAreaPolygon()->clear();
    _transectStyleItem->terrainAnswerFailed();
    QCOMPARE(_transectStyleItem->_transectCount(), 0);
    _transectStyleItem->terrainAnswerArrived({segmentHeights});
    QCOMPARE(_transectStyleItem->terrainSegmentCount(), 0);
}

void TransectStyleComplexItemTest::_terrainRebuildCancelsOldPath_data()
{
    QTest::addColumn<bool>("outsideCoverage");
    QTest::newRow("old path succeeds") << false;
    QTest::newRow("old path fails") << true;
}

void TransectStyleComplexItemTest::_terrainRebuildCancelsOldPath()
{
    QFETCH(bool, outsideCoverage);

    const auto square = [](const QGeoCoordinate& origin) {
        return QList<QGeoCoordinate>{origin, origin.atDistanceAndAzimuth(100, 90), origin.atDistanceAndAzimuth(140, 135), origin.atDistanceAndAzimuth(100, 180)};
    };
    const QGeoCoordinate oldOrigin = outsideCoverage ? QGeoCoordinate(86.0, 10.0) : UnitTestTerrainData::flat10Region.center();
    const QList<QGeoCoordinate> oldPath = square(oldOrigin);
    _transectStyleItem->cameraCalc()->setDistanceMode(QGroundControlQmlGlobal::AltitudeFrameCalcAboveTerrain);
    _transectStyleItem->surveyAreaPolygon()->setPath(oldPath);

    if (!outsideCoverage) {
        std::optional<TerrainPathHeights> warmed;
        const TerrainRequest request =
            TerrainElevation::instance()->requestPathHeights({oldPath.first(), oldPath.at(2)}, this, [&warmed](const TerrainPathHeights& result) { warmed = result; });
        QTRY_VERIFY_WITH_TIMEOUT(warmed.has_value(), TestTimeout::mediumMs());
        QVERIFY(warmed->ok());
    }

    QVERIFY(QMetaObject::invokeMethod(_transectStyleItem, "_reallyQueryTransectsPathHeightInfo"));
    _transectStyleItem->surveyAreaPolygon()->setPath(square(QGeoCoordinate(0.005, 0.005)));
    const TerrainPathHeights::Segment currentSegment{.distanceBetween = 100.0, .heights = {100.0, 100.0}};
    _transectStyleItem->terrainAnswerArrived({currentSegment});
    QCOMPARE(_transectStyleItem->readyForSaveState(), VisualMissionItem::ReadyForSave);
    const double currentAltitude = _transectStyleItem->amslEntryAlt();
    QVERIFY(!qIsNaN(currentAltitude));

    QCoreApplication::sendPostedEvents(TerrainElevation::instance(), QEvent::MetaCall);
    QCOMPARE(_transectStyleItem->readyForSaveState(), VisualMissionItem::ReadyForSave);
    QCOMPARE(_transectStyleItem->amslEntryAlt(), currentAltitude);
}

void TransectStyleComplexItemTest::_amslAltitudeIsUnknownWithoutTerrainHeights_data()
{
    QTest::addColumn<int>("distanceMode");
    QTest::addColumn<bool>("known");

    QTest::newRow("absolute") << static_cast<int>(QGroundControlQmlGlobal::AltitudeFrameAbsolute) << true;
    // The vehicle follows the terrain: the plan only has the height above it, which is not an AMSL altitude
    QTest::newRow("terrain frame") << static_cast<int>(QGroundControlQmlGlobal::AltitudeFrameTerrain) << false;
}

void TransectStyleComplexItemTest::_amslAltitudeIsUnknownWithoutTerrainHeights()
{
    QFETCH(int, distanceMode);
    QFETCH(bool, known);

    _transectStyleItem->cameraCalc()->distanceToSurface()->setRawValue(50);
    _transectStyleItem->cameraCalc()->setDistanceMode(static_cast<QGroundControlQmlGlobal::AltitudeFrame>(distanceMode));
    _transectStyleItem->adjustSurveyAreaPolygon();
    QVERIFY(_transectStyleItem->visualTransectPoints().count() >= 2);

    if (known) {
        QCOMPARE(_transectStyleItem->amslEntryAlt(), 50.0);
        QCOMPARE(_transectStyleItem->amslExitAlt(), 50.0);
    } else {
        QVERIFY2(qIsNaN(_transectStyleItem->amslEntryAlt()), qPrintable(QStringLiteral("entry at %1").arg(_transectStyleItem->amslEntryAlt())));
        QVERIFY2(qIsNaN(_transectStyleItem->amslExitAlt()), qPrintable(QStringLiteral("exit at %1").arg(_transectStyleItem->amslExitAlt())));
    }
}

void TransectStyleComplexItemTest::_movingHomeKeepsTheAltitudesAboveTerrain()
{
    const QmlObjectListModel* const segments = _transectStyleItem->flightPathSegments();
    const auto climb = [segments] {
        const FlightPathSegment* const segment = segments->isEmpty() ? nullptr : segments->value<FlightPathSegment*>(0);
        return segment ? (segment->coord2AMSLAlt() - segment->coord1AMSLAlt()) : 0.0;
    };

    // The transect ends 100 m further east, where the ground is about 15 m higher
    _transectStyleItem->cameraCalc()->setDistanceMode(QGroundControlQmlGlobal::AltitudeFrameCalcAboveTerrain);
    QTRY_VERIFY_WITH_TIMEOUT(climb() > 5.0, TestTimeout::mediumMs());
    missionController()->setHomePosition(UnitTestTerrainData::flat10Region.center());
    QVERIFY(climb() > 5.0);
}

void TransectStyleComplexItemTest::_boundingCubeHoldsTransects_data()
{
    QTest::addColumn<QGeoCoordinate>("southWest");

    QTest::newRow("awayFromAntimeridian") << UnitTestTerrainData::linearSlopeRegion.center();
    // The survey area is 100m wide from 50m west of the line (mavlink/qgroundcontrol#15551)
    QTest::newRow("acrossAntimeridian") << QGeoCoordinate(-17.0, 179.9995);
}

void TransectStyleComplexItemTest::_boundingCubeHoldsTransects()
{
    QFETCH(QGeoCoordinate, southWest);

    const QGeoCoordinate northWest = southWest.atDistanceAndAzimuth(100.0, 0.0);
    QGCMapPolygon* const surveyArea = _transectStyleItem->surveyAreaPolygon();
    surveyArea->clear();
    surveyArea->appendVertices({
        southWest,
        northWest,
        northWest.atDistanceAndAzimuth(100.0, 90.0),
        southWest.atDistanceAndAzimuth(100.0, 90.0),
    });
    const QVariantList transectPoints = _transectStyleItem->visualTransectPoints();
    QCOMPARE_GE(transectPoints.count(), 2);

    // From its west edge eastward the cube is as wide as the transects, not the rest of the way around the world
    const QGCGeoBoundingCube* const cube = _transectStyleItem->boundingCube();
    QVERIFY(cube->isValid());
    const auto degreesEastOfWestEdge = [cube](double longitude) {
        const double degrees = longitude - cube->pointNW.longitude();
        return (degrees < 0.0) ? (degrees + 360.0) : degrees;
    };
    const double width = degreesEastOfWestEdge(cube->pointSE.longitude());
    QCOMPARE_LT(width, 0.01);
    for (const QVariant& point : transectPoints) {
        const QGeoCoordinate coordinate = point.value<QGeoCoordinate>();
        QCOMPARE_LE(degreesEastOfWestEdge(coordinate.longitude()), width);
        QCOMPARE_LE(coordinate.latitude(), cube->pointNW.latitude());
        QCOMPARE_GE(coordinate.latitude(), cube->pointSE.latitude());
    }
}

TestTransectStyleItem::TestTransectStyleItem(PlanMasterController* masterController)
    : TransectStyleComplexItem(masterController, false /* flyView */, QStringLiteral("UnitTestTransect"))
    , rebuildTransectsPhase1Called(false)
    , recalcComplexDistanceCalled(false)
    , recalcCameraShotsCalled(false)
{
    // We use a 100m by 100m square test polygon
    const double edgeDistance = 100;
    surveyAreaPolygon()->appendVertex(UnitTestTerrainData::linearSlopeRegion.center());
    surveyAreaPolygon()->appendVertex(surveyAreaPolygon()->vertexCoordinate(0).atDistanceAndAzimuth(edgeDistance, 90));
    surveyAreaPolygon()->appendVertex(surveyAreaPolygon()->vertexCoordinate(1).atDistanceAndAzimuth(edgeDistance, 180));
    surveyAreaPolygon()->appendVertex(surveyAreaPolygon()->vertexCoordinate(2).atDistanceAndAzimuth(edgeDistance, -90.0));
}

void TestTransectStyleItem::_rebuildTransectsPhase1()
{
    rebuildTransectsPhase1Called = true;
    _transects.clear();
    if (_surveyAreaPolygon.count() < 3) {
        return;
    }
    _transects.append(QList<TransectStyleComplexItem::CoordInfo_t>{
        {surveyAreaPolygon()->vertexCoordinate(0), CoordTypeSurveyEntry}, {surveyAreaPolygon()->vertexCoordinate(2), CoordTypeSurveyExit}});
}

void TestTransectStyleItem::_recalcCameraShots()
{
    recalcCameraShotsCalled = true;
}

void TestTransectStyleItem::adjustSurveyAreaPolygon()
{
    QGeoCoordinate vertex = surveyAreaPolygon()->vertexCoordinate(0);
    vertex.setLatitude(vertex.latitude() + 1);
    surveyAreaPolygon()->adjustVertex(0, vertex);
}

UT_REGISTER_TEST(TransectStyleComplexItemTest)
