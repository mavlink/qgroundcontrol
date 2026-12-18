#include "LandingComplexItemTest.h"

#include "AppSettings.h"
#include "CameraSection.h"
#include "CameraSectionTest.h"
#include "Fixtures/TestFixtures.h"
#include "JsonParsing.h"
#include "MultiSignalSpy.h"
#include "PlanMasterController.h"
#include "QGCMAVLink.h"
#include "QGCMath.h"
#include "QmlObjectListModel.h"
#include "SettingsManager.h"
#include "SimpleMissionItem.h"
#include "Vehicle.h"

using namespace TestFixtures;

namespace {

// Tolerance for coordinate comparison after float-precision round trips through mission items
// 1e-5 degrees ≈ 1 meter, which accommodates float precision loss in param5/param6
constexpr double kCoordTolerance = 1e-5;

bool fuzzyCompareLatLon(const QGeoCoordinate& coord1, const QGeoCoordinate& coord2)
{
    return QGC::fuzzyCompare(coord1.latitude(), coord2.latitude(), kCoordTolerance) && QGC::fuzzyCompare(coord1.longitude(), coord2.longitude(), kCoordTolerance);
}

}  // namespace

const char* SimpleLandingComplexItem::settingsGroup = "SimpleLandingComplexItemUnitTest";
const char* SimpleLandingComplexItem::jsonComplexItemTypeValue = "utSimpleLandingPattern";

void LandingComplexItemTest::init()
{
    VisualMissionItemTest::init();
    _item = new SimpleLandingComplexItem(planController(), false /* flyView */);
    // Start in a clean state
    QVERIFY(!_item->dirty());
    _item->setLandingCoordinate(Coord::seattle());
    _item->setDirty(false);
    QVERIFY(!_item->dirty());
    VisualMissionItemTest::_createSpy(_item, &_viMultiSpy);
    _multiSpy = std::make_unique<MultiSignalSpy>();
    QCOMPARE(_multiSpy->init(_item), true);
    _validStopVideoItem = CameraSectionTest::createValidStopVideoItem(planController());
    _validStopDistanceItem = CameraSectionTest::createValidStopDistanceItem(planController());
    _validStopTimeItem = CameraSectionTest::createValidStopTimeItem(planController());
}

void LandingComplexItemTest::cleanup()
{
    _multiSpy.reset();
    VisualMissionItemTest::cleanup();
    // These items go away when planController() is deleted
    _item = nullptr;
    _validStopVideoItem = nullptr;
    _validStopDistanceItem = nullptr;
    _validStopTimeItem = nullptr;
}

void LandingComplexItemTest::_testDirty()
{
    QVERIFY(!_item->dirty());
    _item->setDirty(true);
    QVERIFY(_item->dirty());
    QVERIFY(_viMultiSpy->onlyEmittedOnce("dirtyChanged"));
    QVERIFY(_viMultiSpy->argument<bool>("dirtyChanged"));
    _item->setDirty(false);
    _viMultiSpy->clearAllSignals();
    // These facts should set dirty when changed
    QList<Fact*> rgFacts;
    rgFacts << _item->finalApproachAltitude() << _item->useDoChangeSpeed() << _item->finalApproachSpeed() << _item->landingHeading() << _item->loiterRadius()
            << _item->loiterClockwise() << _item->landingAltitude() << _item->landingDistance() << _item->useLoiterToAlt() << _item->stopTakingPhotos() << _item->stopTakingVideo();
    for (Fact* fact : rgFacts) {
        qCDebug(UnitTestLog) << fact->name();
        QVERIFY(!_item->dirty());
        changeFactValue(fact);
        QVERIFY(_viMultiSpy->emittedOnce("dirtyChanged"));
        QVERIFY(_viMultiSpy->argument<bool>("dirtyChanged"));
        _item->setDirty(false);
        _viMultiSpy->clearAllSignals();
    }
    // These bool properties should set dirty when changed
    QList<const char*> rgBoolNames;
    rgBoolNames << "altitudesAreRelative";
    const QMetaObject* metaObject = _item->metaObject();
    for (const char* boolName : rgBoolNames) {
        qCDebug(UnitTestLog) << boolName;
        QVERIFY(!_item->dirty());
        QMetaProperty boolProp = metaObject->property(metaObject->indexOfProperty(boolName));
        QVERIFY(boolProp.write(_item, !boolProp.read(_item).toBool()));
        QVERIFY(_viMultiSpy->emittedOnce("dirtyChanged"));
        QVERIFY(_viMultiSpy->argument<bool>("dirtyChanged"));
        _item->setDirty(false);
        _viMultiSpy->clearAllSignals();
    }
    // These coordinates should set dirty when changed
    QVERIFY(!_item->dirty());
    _item->setFinalApproachCoordinate(changeCoordinateValue(_item->finalApproachCoordinate()));
    QVERIFY(_viMultiSpy->emittedOnce("dirtyChanged"));
    QVERIFY(_viMultiSpy->argument<bool>("dirtyChanged"));
    _item->setDirty(false);
    _viMultiSpy->clearAllSignals();
    QVERIFY(!_item->dirty());
    _item->setLandingCoordinate(changeCoordinateValue(_item->landingCoordinate()));
    QVERIFY(_viMultiSpy->emittedOnce("dirtyChanged"));
    QVERIFY(_viMultiSpy->argument<bool>("dirtyChanged"));
    _item->setDirty(false);
    _viMultiSpy->clearAllSignals();
}

void LandingComplexItemTest::_testTurnFinalApproachKeepsItsDistance_data()
{
    QTest::addColumn<double>("targetAzimuth");
    QTest::addColumn<double>("targetDistance");

    // The target only gives the direction: how far away it is does not matter
    QTest::newRow("target beyond the approach point") << 75.0 << 5000.0;
    QTest::newRow("target short of the approach point") << 200.0 << 20.0;
    QTest::newRow("target west of north") << 350.0 << 800.0;
}

void LandingComplexItemTest::_testTurnFinalApproachKeepsItsDistance()
{
    QFETCH(double, targetAzimuth);
    QFETCH(double, targetDistance);

    const QGeoCoordinate landing = _item->landingCoordinate();
    const double distanceBefore = landing.distanceTo(_item->finalApproachCoordinate());
    QCOMPARE_GT(distanceBefore, 1.0);

    _item->turnFinalApproachTowards(landing.atDistanceAndAzimuth(targetDistance, targetAzimuth));

    QCOMPARE(_item->landingCoordinate(), landing);
    QCOMPARE_LT(qAbs(landing.distanceTo(_item->finalApproachCoordinate()) - distanceBefore), 0.01);
    QCOMPARE_LT(qAbs(landing.azimuthTo(_item->finalApproachCoordinate()) - targetAzimuth), 0.01);
    QVERIFY(_item->dirty());

    // No direction to turn to
    const QGeoCoordinate approach = _item->finalApproachCoordinate();
    _item->turnFinalApproachTowards(QGeoCoordinate());
    QCOMPARE(_item->finalApproachCoordinate(), approach);
}

void LandingComplexItemTest::_testRadiusChangeKeepsTheGlideSlopeStart_data()
{
    QTest::addColumn<double>("newRadius");
    QTest::addColumn<bool>("pastOldLoiterDistance");

    QTest::newRow("step within the old loiter distance") << 85.0 << false;
    // Further than the loiter point was from the landing point
    QTest::newRow("jump past the old loiter distance") << 150.0 << true;
}

void LandingComplexItemTest::_testRadiusChangeKeepsTheGlideSlopeStart()
{
    QFETCH(double, newRadius);
    QFETCH(bool, pastOldLoiterDistance);

    // A short approach: the loiter point is not much further from the landing point than its radius
    constexpr double oldRadius = 80.0;
    _item->useLoiterToAlt()->setRawValue(true);
    _item->landingDistance()->setRawValue(50.0);
    _item->loiterRadius()->setRawValue(oldRadius);
    const QGeoCoordinate slopeStart = _item->slopeStartCoordinate();
    const double heading = _item->landingHeading()->rawValue().toDouble();
    QCOMPARE_LT(qAbs(slopeStart.distanceTo(_item->finalApproachCoordinate()) - oldRadius), 0.1);
    QCOMPARE(newRadius > _item->landingCoordinate().distanceTo(_item->finalApproachCoordinate()), pastOldLoiterDistance);

    _item->loiterRadius()->setRawValue(newRadius);

    // The loiter point moves away from the start of the glide slope, which the circle still touches
    QCOMPARE_LT(_item->slopeStartCoordinate().distanceTo(slopeStart), 0.01);
    QCOMPARE(_item->landingHeading()->rawValue().toDouble(), heading);
    QCOMPARE_LT(qAbs(slopeStart.distanceTo(_item->finalApproachCoordinate()) - newRadius), 0.1);
}

void LandingComplexItemTest::_testItemCount()
{
    QList<MissionItem*> items;

    struct TestCase_s
    {
        bool stopTakingPhotos;
        bool stopTakingVideo;
    } rgTestCases[] = {
        {false, false},
        {false, true},
        {true, false},
        {true, true},
    };

    for (size_t i = 0; i < std::size(rgTestCases); i++) {
        TestCase_s& testCase = rgTestCases[i];
        _item->stopTakingPhotos()->setRawValue(testCase.stopTakingPhotos);
        _item->stopTakingVideo()->setRawValue(testCase.stopTakingVideo);
        _item->appendMissionItems(items, this);
        QCOMPARE(items.count(),
                 3 + (testCase.stopTakingPhotos * CameraSection::stopTakingPhotosCommandCount()) + (testCase.stopTakingVideo * CameraSection::stopTakingVideoCommandCount()));
        QCOMPARE(items.count() - 1, _item->lastSequenceNumber());
        items.clear();
    }
}

void LandingComplexItemTest::_testAppendSectionItems()
{
    QList<MissionItem*> rgMissionItems;

    struct TestCase_s
    {
        bool stopTakingPhotos;
        bool stopTakingVideo;
        bool useLoiterToAlt;
    } rgTestCases[] = {
        {false, false, false}, {false, false, true}, {false, true, false}, {false, true, true}, {true, false, false}, {true, false, true}, {true, true, false}, {true, true, true},
    };

    for (size_t i = 0; i < std::size(rgTestCases); i++) {
        TestCase_s& testCase = rgTestCases[i];
        qCDebug(UnitTestLog) << "stopTakingPhotos" << testCase.stopTakingPhotos << "stopTakingVideo" << testCase.stopTakingVideo << "useLoiterToAlt" << testCase.useLoiterToAlt;
        _item->stopTakingPhotos()->setRawValue(testCase.stopTakingPhotos);
        _item->stopTakingVideo()->setRawValue(testCase.stopTakingVideo);
        _item->useLoiterToAlt()->setRawValue(testCase.useLoiterToAlt);
        _item->appendMissionItems(rgMissionItems, this);
        // First item should be DO_LAND_START always
        QCOMPARE(rgMissionItems[0]->command(), MAV_CMD_DO_LAND_START);
        // Next come stop photo/video
        // Convert to simple visual items for verification
        QmlObjectListModel* simpleItems = new QmlObjectListModel(this);
        for (MissionItem* item : rgMissionItems) {
            SimpleMissionItem* simpleItem = new SimpleMissionItem(planController(), false /* flyView */, false /* forLoad */);
            simpleItem->missionItem() = *item;
            simpleItems->append(simpleItem);
        }
        // Validate stop commands
        QCOMPARE(CameraSection::scanStopTakingPhotos(simpleItems, 1, false /* removeScannedItems */), testCase.stopTakingPhotos);
        QCOMPARE(
            CameraSection::scanStopTakingVideo(simpleItems, 1 + (testCase.stopTakingPhotos ? CameraSection::stopTakingPhotosCommandCount() : 0), false /* removeScannedItems */),
            testCase.stopTakingVideo);
        // Lastly is final approach item and land
        int finalApproachIndex =
            1 + (testCase.stopTakingPhotos ? CameraSection::stopTakingPhotosCommandCount() : 0) + (testCase.stopTakingVideo ? CameraSection::stopTakingVideoCommandCount() : 0);
        QCOMPARE(rgMissionItems[finalApproachIndex]->command(), testCase.useLoiterToAlt ? MAV_CMD_NAV_LOITER_TO_ALT : MAV_CMD_NAV_WAYPOINT);
        qCDebug(UnitTestLog) << rgMissionItems[finalApproachIndex + 1]->command();
        QCOMPARE(rgMissionItems[finalApproachIndex + 1]->command(), MAV_CMD_NAV_LAND);
        simpleItems->deleteLater();
        rgMissionItems.clear();
    }
}

void LandingComplexItemTest::_testScanForItems()
{
    QList<MissionItem*> rgMissionItems;

    struct TestCase_s
    {
        bool stopTakingPhotos;
        bool stopTakingVideo;
        bool useLoiterToAlt;
    } rgTestCases[] = {
        {false, false, false}, {false, false, true}, {false, true, false}, {false, true, true}, {true, false, false}, {true, false, true}, {true, true, false}, {true, true, true},
    };

    for (size_t i = 0; i < std::size(rgTestCases); i++) {
        TestCase_s& testCase = rgTestCases[i];
        qCDebug(UnitTestLog) << "stopTakingPhotos" << testCase.stopTakingPhotos << "stopTakingVideo" << testCase.stopTakingVideo << "useLoiterToAlt" << testCase.useLoiterToAlt;
        _item->stopTakingPhotos()->setRawValue(testCase.stopTakingPhotos);
        _item->stopTakingVideo()->setRawValue(testCase.stopTakingVideo);
        _item->useLoiterToAlt()->setRawValue(testCase.useLoiterToAlt);
        _item->appendMissionItems(rgMissionItems, this);
        // Convert to simple visual items for _scan
        QmlObjectListModel* visualItems = new QmlObjectListModel(this);
        for (MissionItem* item : rgMissionItems) {
            SimpleMissionItem* simpleItem = new SimpleMissionItem(planController(), false /* flyView */, false /* forLoad */);
            simpleItem->missionItem() = *item;
            visualItems->append(simpleItem);
        }
        QVERIFY(LandingComplexItem::_scanForItems(
            visualItems, false /* flyView */, planController(), &SimpleLandingComplexItem::_isValidLandItem, &SimpleLandingComplexItem::_createItem));
        QCOMPARE(visualItems->count(), 1);
        SimpleLandingComplexItem* scannedItem = visualItems->value<SimpleLandingComplexItem*>(0);
        QVERIFY(scannedItem);
        _validateItem(scannedItem, _item);
        visualItems->deleteLater();
        rgMissionItems.clear();
    }
}

void LandingComplexItemTest::_testDoLandStartCoordinates_data()
{
    QTest::addColumn<int>("firmwareType");
    QTest::addColumn<int>("majorVersion");
    QTest::addColumn<int>("minorVersion");
    QTest::addColumn<int>("patchVersion");
    QTest::addColumn<bool>("expectCoordinates");

    constexpr int apm = MAV_AUTOPILOT_ARDUPILOTMEGA;
    constexpr int notSet = Vehicle::versionNotSetValue;
    QTest::newRow("ArduPilot 4.1.5") << apm << 4 << 1 << 5 << true;
    QTest::newRow("ArduPilot 4.2.0") << apm << 4 << 2 << 0 << false;
    QTest::newRow("ArduPilot 4.5.7") << apm << 4 << 5 << 7 << false;
    // Offline planning does not know the version
    QTest::newRow("ArduPilot version not set") << apm << notSet << notSet << notSet << true;
    // PX4 metadata says DO_LAND_START has no coordinate
    QTest::newRow("PX4") << static_cast<int>(MAV_AUTOPILOT_PX4) << 1 << 15 << 0 << false;
}

void LandingComplexItemTest::_testDoLandStartCoordinates()
{
    QFETCH(int, firmwareType);
    QFETCH(int, majorVersion);
    QFETCH(int, minorVersion);
    QFETCH(int, patchVersion);
    QFETCH(bool, expectCoordinates);

    _setOfflineFirmware(static_cast<MAV_AUTOPILOT>(firmwareType), majorVersion, minorVersion, patchVersion);

    const std::unique_ptr<MissionItem> doLandStart(_item->_createDoLandStartItem(0 /* seqNum */, nullptr /* parent */));
    QCOMPARE(doLandStart->command(), MAV_CMD_DO_LAND_START);
    if (expectCoordinates) {
        QCOMPARE(doLandStart->frame(), _item->altitudesAreRelative() ? MAV_FRAME_GLOBAL_RELATIVE_ALT : MAV_FRAME_GLOBAL);
        QVERIFY(fuzzyCompareLatLon(QGeoCoordinate(doLandStart->param5(), doLandStart->param6()), _item->finalApproachCoordinate()));
        QCOMPARE(doLandStart->param7(), _item->finalApproachAltitude()->rawValue().toDouble());
    } else {
        QCOMPARE(doLandStart->frame(), MAV_FRAME_MISSION);
        QCOMPARE(doLandStart->param5(), 0.0);
        QCOMPARE(doLandStart->param6(), 0.0);
        QCOMPARE(doLandStart->param7(), 0.0);
    }
}

void LandingComplexItemTest::_testScanForItemsAcceptsDoLandStartCoordinates_data()
{
    QTest::addColumn<int>("majorVersion");
    QTest::addColumn<int>("minorVersion");
    QTest::addColumn<int>("patchVersion");
    QTest::addColumn<bool>("expectCoordinates");

    QTest::newRow("ArduPilot 4.1 matching final approach coordinate") << 4 << 1 << 5 << true;
    QTest::newRow("ArduPilot 4.5 zero coordinate") << 4 << 5 << 7 << false;
}

void LandingComplexItemTest::_testScanForItemsAcceptsDoLandStartCoordinates()
{
    QFETCH(int, majorVersion);
    QFETCH(int, minorVersion);
    QFETCH(int, patchVersion);
    QFETCH(bool, expectCoordinates);

    _setOfflineFirmware(MAV_AUTOPILOT_ARDUPILOTMEGA, majorVersion, minorVersion, patchVersion);
    QList<MissionItem*> rgMissionItems;
    _item->appendMissionItems(rgMissionItems, this);
    MissionItem* doLandStart = rgMissionItems.first();
    QCOMPARE(doLandStart->command(), MAV_CMD_DO_LAND_START);
    if (expectCoordinates) {
        QVERIFY(doLandStart->param5() != 0.0 && doLandStart->param6() != 0.0 && doLandStart->param7() != 0.0);
    } else {
        QCOMPARE(doLandStart->param5(), 0.0);
        QCOMPARE(doLandStart->param6(), 0.0);
        QCOMPARE(doLandStart->param7(), 0.0);
    }

    QmlObjectListModel* visualItems = _createVisualItems(rgMissionItems);
    QVERIFY(
        LandingComplexItem::_scanForItems(visualItems, false /* flyView */, planController(), &SimpleLandingComplexItem::_isValidLandItem, &SimpleLandingComplexItem::_createItem));
    QCOMPARE(visualItems->count(), 1);
    SimpleLandingComplexItem* scannedItem = visualItems->value<SimpleLandingComplexItem*>(0);
    _validateItem(scannedItem, _item);

    // Re-export the scanned pattern and confirm DO_LAND_START coordinates round-trip intact
    QList<MissionItem*> reexportedItems;
    scannedItem->appendMissionItems(reexportedItems, this);
    QCOMPARE(reexportedItems.count(), rgMissionItems.count());
    const MissionItem* reexportedDoLandStart = reexportedItems.first();
    QCOMPARE(reexportedDoLandStart->command(), MAV_CMD_DO_LAND_START);
    QCOMPARE(reexportedDoLandStart->frame(), doLandStart->frame());
    QVERIFY(fuzzyCompareLatLon(QGeoCoordinate(reexportedDoLandStart->param5(), reexportedDoLandStart->param6()), QGeoCoordinate(doLandStart->param5(), doLandStart->param6())));
    QCOMPARE(reexportedDoLandStart->param7(), doLandStart->param7());
    visualItems->deleteLater();
}

void LandingComplexItemTest::_testScanForItemsPreservesDistinctDoLandStartCoordinates_data()
{
    QTest::addColumn<QString>("mismatchKind");

    QTest::newRow("distinct selection lat/lon") << QStringLiteral("latlon");
    QTest::newRow("different altitude") << QStringLiteral("alt");
    QTest::newRow("different frame") << QStringLiteral("frame");
    QTest::newRow("NaN latitude") << QStringLiteral("nan");
}

void LandingComplexItemTest::_testScanForItemsPreservesDistinctDoLandStartCoordinates()
{
    QFETCH(QString, mismatchKind);

    _setOfflineFirmware(MAV_AUTOPILOT_ARDUPILOTMEGA, 4, 1, 5);
    QList<MissionItem*> rgMissionItems;
    _item->appendMissionItems(rgMissionItems, this);
    MissionItem* doLandStart = rgMissionItems.first();
    QCOMPARE(doLandStart->command(), MAV_CMD_DO_LAND_START);

    if (mismatchKind == QStringLiteral("latlon")) {
        const QGeoCoordinate selection = _item->landingCoordinate().atDistanceAndAzimuth(1000, 90);
        doLandStart->setParam5(selection.latitude());
        doLandStart->setParam6(selection.longitude());
    } else if (mismatchKind == QStringLiteral("alt")) {
        doLandStart->setParam7(doLandStart->param7() + 50.0);
    } else if (mismatchKind == QStringLiteral("frame")) {
        doLandStart->setFrame(doLandStart->frame() == MAV_FRAME_GLOBAL ? MAV_FRAME_GLOBAL_RELATIVE_ALT : MAV_FRAME_GLOBAL);
    } else {
        doLandStart->setParam5(qQNaN());
    }

    QmlObjectListModel* visualItems = _createVisualItems(rgMissionItems);
    QVERIFY(!LandingComplexItem::_scanForItems(
        visualItems, false /* flyView */, planController(), &SimpleLandingComplexItem::_isValidLandItem, &SimpleLandingComplexItem::_createItem));
    QCOMPARE(visualItems->count(), rgMissionItems.count());

    // Original DO_LAND_START item must remain untouched as a simple item
    const MissionItem& preserved = visualItems->value<SimpleMissionItem*>(0)->missionItem();
    QCOMPARE(preserved.command(), MAV_CMD_DO_LAND_START);
    QCOMPARE(preserved.frame(), doLandStart->frame());
    if (mismatchKind == QStringLiteral("nan")) {
        QVERIFY(qIsNaN(preserved.param5()));
    } else {
        QCOMPARE(preserved.param5(), doLandStart->param5());
    }
    QCOMPARE(preserved.param6(), doLandStart->param6());
    QCOMPARE(preserved.param7(), doLandStart->param7());
    visualItems->deleteLater();
}

void LandingComplexItemTest::_testSaveLoad()
{
    QString errorString;
    QJsonObject saveObject = _item->_save();
    saveObject[JsonParsing::jsonVersionKey] = 1;
    saveObject[VisualMissionItem::jsonTypeKey] = VisualMissionItem::jsonTypeComplexItemValue;
    saveObject[ComplexMissionItem::jsonComplexItemTypeKey] = SimpleLandingComplexItem::jsonComplexItemTypeValue;
    // Test useDeprecatedRelAltKeys = false
    SimpleLandingComplexItem* newItem = new SimpleLandingComplexItem(planController(), false /* flyView */);
    bool loadSuccess = newItem->_load(saveObject, 0 /* sequenceNumber */, SimpleLandingComplexItem::jsonComplexItemTypeValue, false /* useDeprecatedRelAltKeys */, errorString);
    if (!loadSuccess) {
        qCDebug(UnitTestLog) << "_load failed" << errorString;
    }
    QVERIFY(loadSuccess);
    QVERIFY(errorString.isEmpty());
    _validateItem(newItem, _item);
    newItem->deleteLater();
    // Test useDeprecatedRelAltKeys = true
    bool relAlt = saveObject[LandingComplexItem::_jsonAltitudesAreRelativeKey].toBool();
    saveObject[LandingComplexItem::_jsonDeprecatedLoiterAltitudeRelativeKey] = relAlt;
    saveObject[LandingComplexItem::_jsonDeprecatedLandingAltitudeRelativeKey] = relAlt;
    saveObject.remove(LandingComplexItem::_jsonAltitudesAreRelativeKey);
    newItem = new SimpleLandingComplexItem(planController(), false /* flyView */);
    loadSuccess = newItem->_load(saveObject, 0 /* sequenceNumber */, SimpleLandingComplexItem::jsonComplexItemTypeValue, true /* useDeprecatedRelAltKeys */, errorString);
    if (!loadSuccess) {
        qCDebug(UnitTestLog) << "_load failed" << errorString;
    }
    QVERIFY(loadSuccess);
    QVERIFY(errorString.isEmpty());
    _validateItem(newItem, _item);
    newItem->deleteLater();
    // Test for _jsonDeprecatedLoiterCoordinateKey support
    saveObject = _item->_save();
    saveObject[JsonParsing::jsonVersionKey] = 1;
    saveObject[VisualMissionItem::jsonTypeKey] = VisualMissionItem::jsonTypeComplexItemValue;
    saveObject[ComplexMissionItem::jsonComplexItemTypeKey] = SimpleLandingComplexItem::jsonComplexItemTypeValue;
    saveObject[LandingComplexItem::_jsonDeprecatedLoiterCoordinateKey] = saveObject[LandingComplexItem::_jsonFinalApproachCoordinateKey];
    saveObject.remove(LandingComplexItem::_jsonFinalApproachCoordinateKey);
    newItem = new SimpleLandingComplexItem(planController(), false /* flyView */);
    loadSuccess = newItem->_load(saveObject, 0 /* sequenceNumber */, SimpleLandingComplexItem::jsonComplexItemTypeValue, false /* useDeprecatedRelAltKeys */, errorString);
    if (!loadSuccess) {
        qCDebug(UnitTestLog) << "_load failed" << errorString;
    }
    QVERIFY(loadSuccess);
    QVERIFY(errorString.isEmpty());
    _validateItem(newItem, _item);
    newItem->deleteLater();
}

void LandingComplexItemTest::_validateItem(LandingComplexItem* actualItem, LandingComplexItem* expectedItem)
{
    QVERIFY(actualItem);
    QCOMPARE(actualItem->stopTakingPhotos()->rawValue().toBool(), expectedItem->stopTakingPhotos()->rawValue().toBool());
    QCOMPARE(actualItem->stopTakingVideo()->rawValue().toBool(), expectedItem->stopTakingVideo()->rawValue().toBool());
    QCOMPARE(actualItem->useLoiterToAlt()->rawValue().toBool(), expectedItem->useLoiterToAlt()->rawValue().toBool());
    QCOMPARE(actualItem->finalApproachAltitude()->rawValue().toInt(), expectedItem->finalApproachAltitude()->rawValue().toInt());
    QCOMPARE(actualItem->useDoChangeSpeed()->rawValue().toBool(), expectedItem->useDoChangeSpeed()->rawValue().toBool());
    QCOMPARE(actualItem->finalApproachSpeed()->rawValue().toInt(), expectedItem->finalApproachSpeed()->rawValue().toInt());
    QCOMPARE(actualItem->landingAltitude()->rawValue().toInt(), expectedItem->landingAltitude()->rawValue().toInt());
    QCOMPARE(actualItem->landingHeading()->rawValue().toInt(), expectedItem->landingHeading()->rawValue().toInt());
    QCOMPARE(actualItem->landingDistance()->rawValue().toInt(), expectedItem->landingDistance()->rawValue().toInt());
    QCOMPARE(actualItem->altitudesAreRelative(), expectedItem->altitudesAreRelative());
    QCOMPARE(actualItem->landingCoordSet(), expectedItem->landingCoordSet());
    QVERIFY(fuzzyCompareLatLon(actualItem->finalApproachCoordinate(), expectedItem->finalApproachCoordinate()));
    QVERIFY(fuzzyCompareLatLon(actualItem->landingCoordinate(), expectedItem->landingCoordinate()));
    if (actualItem->useLoiterToAlt()->rawValue().toBool()) {
        QVERIFY(fuzzyCompareLatLon(actualItem->slopeStartCoordinate(), expectedItem->slopeStartCoordinate()));
        QCOMPARE(actualItem->loiterRadius()->rawValue().toInt(), expectedItem->loiterRadius()->rawValue().toInt());
        QCOMPARE(actualItem->loiterClockwise()->rawValue().toBool(), expectedItem->loiterClockwise()->rawValue().toBool());
    }
}

void LandingComplexItemTest::_setOfflineFirmware(MAV_AUTOPILOT firmwareType, int majorVersion, int minorVersion, int patchVersion)
{
    SettingsManager::instance()->appSettings()->offlineEditingFirmwareClass()->setRawValue(QGCMAVLink::firmwareClass(firmwareType));
    planController()->managerVehicle()->setFirmwareVersion(majorVersion, minorVersion, patchVersion);
}

QmlObjectListModel* LandingComplexItemTest::_createVisualItems(const QList<MissionItem*>& missionItems)
{
    QmlObjectListModel* visualItems = new QmlObjectListModel(this);
    for (const MissionItem* missionItem : missionItems) {
        SimpleMissionItem* simpleItem = new SimpleMissionItem(planController(), false /* flyView */, false /* forLoad */);
        simpleItem->missionItem() = *missionItem;
        visualItems->append(simpleItem);
    }
    return visualItems;
}

SimpleLandingComplexItem::SimpleLandingComplexItem(PlanMasterController* masterController, bool flyView)
    : LandingComplexItem(masterController, flyView)
    , _metaDataMap(FactMetaData::createMapFromJsonFile(QStringLiteral(":/json/VTOLLandingPattern.FactMetaData.json"), this))
    , _landingDistanceFact(settingsGroup, _metaDataMap[finalApproachToLandDistanceName])
    , _finalApproachAltitudeFact(settingsGroup, _metaDataMap[finalApproachAltitudeName])
    , _useDoChangeSpeedFact(settingsGroup, _metaDataMap[useDoChangeSpeedName])
    , _finalApproachSpeedFact(settingsGroup, _metaDataMap[finalApproachSpeedName])
    , _loiterRadiusFact(settingsGroup, _metaDataMap[loiterRadiusName])
    , _loiterClockwiseFact(settingsGroup, _metaDataMap[loiterClockwiseName])
    , _landingHeadingFact(settingsGroup, _metaDataMap[landingHeadingName])
    , _landingAltitudeFact(settingsGroup, _metaDataMap[landingAltitudeName])
    , _useLoiterToAltFact(settingsGroup, _metaDataMap[useLoiterToAltName])
    , _stopTakingPhotosFact(settingsGroup, _metaDataMap[stopTakingPhotosName])
    , _stopTakingVideoFact(settingsGroup, _metaDataMap[stopTakingVideoName])
{
    _isIncomplete = false;
    _init();
    _recalcFromHeadingAndDistanceChange();
    setDirty(false);
}

MissionItem* SimpleLandingComplexItem::_createLandItem(int seqNum, bool altRel, double lat, double lon, double alt, QObject* parent)
{
    return new MissionItem(seqNum, MAV_CMD_NAV_LAND, altRel ? MAV_FRAME_GLOBAL_RELATIVE_ALT : MAV_FRAME_GLOBAL, 0.0, 0.0, 0.0, 0.0, lat, lon, alt,
                           true,   // autoContinue
                           false,  // isCurrentItem
                           parent);
}

bool SimpleLandingComplexItem::_isValidLandItem(const MissionItem& missionItem)
{
    if (missionItem.command() != MAV_CMD_NAV_LAND || !(missionItem.frame() == MAV_FRAME_GLOBAL_RELATIVE_ALT || missionItem.frame() == MAV_FRAME_GLOBAL) ||
        missionItem.param1() != 0 || missionItem.param2() != 0 || missionItem.param3() != 0 || missionItem.param4() != 0 || qIsNaN(missionItem.param5()) ||
        qIsNaN(missionItem.param6()) || qIsNaN(missionItem.param7())) {
        return false;
    } else {
        return true;
    }
}

// Never call this method directly. If you want to update the flight segments you emit _updateFlightPathSegmentsSignal()
void SimpleLandingComplexItem::_updateFlightPathSegmentsDontCallDirectly()
{
    if (_cTerrainCollisionSegments != 0) {
        _cTerrainCollisionSegments = 0;
        emit terrainCollisionChanged(false);
    }
    _flightPathSegments.beginResetModel();
    _flightPathSegments.clearAndDeleteContents();
    if (useLoiterToAlt()->rawValue().toBool()) {
        _appendFlightPathSegment(FlightPathSegment::SegmentTypeGeneric, finalApproachCoordinate(), amslEntryAlt(), slopeStartCoordinate(),
                                 amslEntryAlt());  // Best we can do to simulate loiter circle terrain profile
        _appendFlightPathSegment(FlightPathSegment::SegmentTypeLand, slopeStartCoordinate(), amslEntryAlt(), landingCoordinate(), amslExitAlt());
    } else {
        _appendFlightPathSegment(FlightPathSegment::SegmentTypeLand, finalApproachCoordinate(), amslEntryAlt(), landingCoordinate(), amslExitAlt());
    }
    _flightPathSegments.endResetModel();
    if (_cTerrainCollisionSegments != 0) {
        emit terrainCollisionChanged(true);
    }
    _masterController->missionController()->recalcTerrainProfile();
}

UT_REGISTER_TEST(LandingComplexItemTest, TestLabel::Unit, TestLabel::MissionManager)
