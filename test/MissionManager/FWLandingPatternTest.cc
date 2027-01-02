#include "FWLandingPatternTest.h"

#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <QtCore/QtMath>

#include "CameraSectionTest.h"
#include "FixedWingLandingComplexItem.h"
#include "Fixtures/TestFixtures.h"
#include "MissionItem.h"
#include "QmlObjectListModel.h"
#include "SimpleMissionItem.h"

using namespace TestFixtures;

void FWLandingPatternTest::init()
{
    VisualMissionItemTest::init();
    _fwItem = new FixedWingLandingComplexItem(planController(), false /* flyView */);
    MultiSignalSpy* viSpyRaw = nullptr;
    _createSpy(_fwItem, &viSpyRaw);
    _viSpy.reset(viSpyRaw);
    // Start in a clean state
    QVERIFY(!_fwItem->dirty());
    _fwItem->setLandingCoordinate(Coord::seattle());
    _fwItem->setDirty(false);
    QVERIFY(!_fwItem->dirty());
    _viSpy->clearAllSignals();
    _validStopVideoItem = CameraSectionTest::createValidStopVideoItem(planController());
    _validStopDistanceItem = CameraSectionTest::createValidStopDistanceItem(planController());
    _validStopTimeItem = CameraSectionTest::createValidStopTimeItem(planController());
}

void FWLandingPatternTest::cleanup()
{
    _viSpy.reset();
    VisualMissionItemTest::cleanup();
    // These items go away when planController() goes away
    _fwItem = nullptr;
    _validStopVideoItem = nullptr;
    _validStopDistanceItem = nullptr;
    _validStopTimeItem = nullptr;
}

void FWLandingPatternTest::_testDefaults()
{
    QCOMPARE(_fwItem->stopTakingPhotos()->rawValue().toBool(), true);
    QCOMPARE(_fwItem->stopTakingVideo()->rawValue().toBool(), true);
}

void FWLandingPatternTest::_testDirty()
{
    _fwItem->setDirty(true);
    QVERIFY(_fwItem->dirty());
    QVERIFY(_viSpy->onlyEmittedOnce("dirtyChanged"));
    QVERIFY(_viSpy->argument<bool>("dirtyChanged"));
    _fwItem->setDirty(false);
    _viSpy->clearAllSignals();
    // These facts should set dirty when changed
    QList<Fact*> rgFacts;
    rgFacts << _fwItem->glideSlope() << _fwItem->valueSetIsDistance();
    for (Fact* fact : rgFacts) {
        qCDebug(UnitTestLog) << fact->name();
        QVERIFY(!_fwItem->dirty());
        changeFactValue(fact);
        QVERIFY(_viSpy->emittedOnce("dirtyChanged"));
        QVERIFY(_viSpy->argument<bool>("dirtyChanged"));
        _fwItem->setDirty(false);
        _viSpy->clearAllSignals();
    }
    rgFacts.clear();
}

void FWLandingPatternTest::_testSaveLoad_data()
{
    QTest::addColumn<double>("approachAltitude");
    QTest::addColumn<double>("glideSlope");

    QTest::newRow("default") << 40.0 << 6.0;
    // At the default glide slope this descent is too short for the minimum distance
    QTest::newRow("small descent at a shallow glide slope") << 0.5 << 1.0;
}

void FWLandingPatternTest::_testSaveLoad()
{
    QFETCH(double, approachAltitude);
    QFETCH(double, glideSlope);
    _fwItem->glideSlope()->setRawValue(glideSlope);
    _fwItem->finalApproachAltitude()->setRawValue(approachAltitude);

    QJsonArray items;
    _fwItem->save(items);
    QString errorString;
    FixedWingLandingComplexItem* newItem = new FixedWingLandingComplexItem(planController(), false /* flyView */);
    bool success = newItem->load(items[0].toObject(), 10, errorString);
    if (!success) {
        qCDebug(UnitTestLog) << errorString;
    }
    QVERIFY(success);
    QVERIFY(errorString.isEmpty());
    _validateItem(newItem);
    newItem->deleteLater();
}

void FWLandingPatternTest::_testScanForItems()
{
    QFETCH(double, approachAltitude);
    QFETCH(double, glideSlope);
    _fwItem->glideSlope()->setRawValue(glideSlope);
    _fwItem->finalApproachAltitude()->setRawValue(approachAltitude);

    QList<MissionItem*> missionItems;
    _fwItem->appendMissionItems(missionItems, this);
    QmlObjectListModel visualItems;
    for (const MissionItem* missionItem : missionItems) {
        SimpleMissionItem* const simpleItem = new SimpleMissionItem(planController(), false /* flyView */, false /* forLoad */);
        simpleItem->missionItem() = *missionItem;
        visualItems.append(simpleItem);
    }

    QVERIFY(FixedWingLandingComplexItem::scanForItems(&visualItems, false /* flyView */, planController()));
    QCOMPARE(visualItems.count(), 1);
    _validateItem(visualItems.value<FixedWingLandingComplexItem*>(0));
}

void FWLandingPatternTest::_testAltitudeChangeKeepsTheSelectedValue_data()
{
    QTest::addColumn<bool>("valueSetIsDistance");
    QTest::addColumn<double>("approachAltitude");
    QTest::addColumn<double>("landingAltitude");

    // The pattern starts with a 40 m descent
    QTest::newRow("glide slope, approach altitude") << false << 80.0 << 0.0;
    QTest::newRow("glide slope, landing altitude") << false << 40.0 << 20.0;
    QTest::newRow("distance, approach altitude") << true << 80.0 << 0.0;
    QTest::newRow("distance, landing altitude") << true << 40.0 << 20.0;
}

void FWLandingPatternTest::_testAltitudeChangeKeepsTheSelectedValue()
{
    QFETCH(bool, valueSetIsDistance);
    QFETCH(double, approachAltitude);
    QFETCH(double, landingAltitude);

    constexpr double glideSlope = 5.0;
    _fwItem->valueSetIsDistance()->setRawValue(valueSetIsDistance);
    _fwItem->finalApproachAltitude()->setRawValue(40.0);
    _fwItem->landingAltitude()->setRawValue(0.0);
    _fwItem->glideSlope()->setRawValue(glideSlope);
    const double distance = _fwItem->landingDistance()->rawValue().toDouble();
    const double heading = _fwItem->landingHeading()->rawValue().toDouble();

    _fwItem->finalApproachAltitude()->setRawValue(approachAltitude);
    _fwItem->landingAltitude()->setRawValue(landingAltitude);

    const double descent = approachAltitude - landingAltitude;
    const double expectedDistance = valueSetIsDistance ? distance : descent / qTan(qDegreesToRadians(glideSlope));
    const double expectedGlideSlope = valueSetIsDistance ? qRadiansToDegrees(qAtan(descent / distance)) : glideSlope;
    QCOMPARE_LT(qAbs(_fwItem->landingDistance()->rawValue().toDouble() - expectedDistance), 0.1);
    QCOMPARE_LT(qAbs(_fwItem->glideSlope()->rawValue().toDouble() - expectedGlideSlope), 0.001);
    // The approach point on the map moves with the distance, in the same direction
    QCOMPARE_LT(qAbs(_fwItem->landingCoordinate().distanceTo(_fwItem->slopeStartCoordinate()) - expectedDistance), 0.1);
    QCOMPARE_LT(qAbs(_fwItem->landingHeading()->rawValue().toDouble() - heading), 0.01);
}

void FWLandingPatternTest::_testUnusableDescentKeepsTheGlideSlope_data()
{
    QTest::addColumn<double>("landingAltitude");

    // The approach is at 40 m
    QTest::newRow("distance below its minimum") << 39.5;
    QTest::newRow("landing at the approach altitude") << 40.0;
    QTest::newRow("landing above approach") << 60.0;
}

void FWLandingPatternTest::_testUnusableDescentKeepsTheGlideSlope()
{
    QFETCH(double, landingAltitude);

    constexpr double glideSlope = 5.0;
    _fwItem->valueSetIsDistance()->setRawValue(false);
    _fwItem->finalApproachAltitude()->setRawValue(40.0);
    _fwItem->landingAltitude()->setRawValue(0.0);
    _fwItem->glideSlope()->setRawValue(glideSlope);
    const double distance = _fwItem->landingDistance()->rawValue().toDouble();
    const auto hasValues = [this](double expectedGlideSlope, double expectedDistance) {
        return qAbs(_fwItem->glideSlope()->rawValue().toDouble() - expectedGlideSlope) < 0.001 && qAbs(_fwItem->landingDistance()->rawValue().toDouble() - expectedDistance) < 0.1;
    };

    _fwItem->landingAltitude()->setRawValue(landingAltitude);
    QVERIFY(hasValues(glideSlope, distance));

    // Moving the pattern does not change the glide slope either
    _fwItem->turnFinalApproachTowards(_fwItem->landingCoordinate().atDistanceAndAzimuth(1000.0, 75.0));
    QVERIFY(hasValues(glideSlope, distance));
    _fwItem->setCoordinate(_fwItem->landingCoordinate().atDistanceAndAzimuth(100.0, 30.0));
    QVERIFY(hasValues(glideSlope, distance));
    _fwItem->landingHeading()->setRawValue(120.0);
    QVERIFY(hasValues(glideSlope, distance));

    constexpr double newGlideSlope = 4.0;
    _fwItem->glideSlope()->setRawValue(newGlideSlope);
    QVERIFY(hasValues(newGlideSlope, distance));

    // The next usable descent is flown at the glide slope the user chose
    _fwItem->finalApproachAltitude()->setRawValue(landingAltitude + 80.0);
    QVERIFY(hasValues(newGlideSlope, 80.0 / qTan(qDegreesToRadians(newGlideSlope))));
}

void FWLandingPatternTest::_testSelectingDistanceShowsTheActualGlideSlope()
{
    _fwItem->valueSetIsDistance()->setRawValue(false);
    _fwItem->finalApproachAltitude()->setRawValue(40.0);
    _fwItem->landingAltitude()->setRawValue(60.0);
    const double distance = _fwItem->landingDistance()->rawValue().toDouble();

    _fwItem->valueSetIsDistance()->setRawValue(true);

    QCOMPARE(_fwItem->landingDistance()->rawValue().toDouble(), distance);
    QCOMPARE_LT(qAbs(_fwItem->glideSlope()->rawValue().toDouble() - qRadiansToDegrees(qAtan(-20.0 / distance))), 0.001);
}

void FWLandingPatternTest::_validateItem(FixedWingLandingComplexItem* newItem)
{
    QVERIFY(newItem);
    QCOMPARE_LT(qAbs(newItem->glideSlope()->rawValue().toDouble() - _fwItem->glideSlope()->rawValue().toDouble()), 0.01);
    QCOMPARE_LT(qAbs(newItem->landingDistance()->rawValue().toDouble() - _fwItem->landingDistance()->rawValue().toDouble()), 0.1);
    QCOMPARE(newItem->valueSetIsDistance()->rawValue().toBool(), _fwItem->valueSetIsDistance()->rawValue().toBool());
}

UT_REGISTER_TEST(FWLandingPatternTest)
