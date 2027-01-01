#include "TerrainProfileTest.h"

#include <utility>

#include <QtGui/QColor>
#include <QtGui/QImage>
#include <QtGui/QPainter>

#include "Fact.h"
#include "FlightPathSegment.h"
#include "MissionController.h"
#include "MissionItem.h"
#include "MissionSettingsItem.h"
#include "PlanMasterController.h"
#include "PlanViewSettings.h"
#include "QGroundControlQmlGlobal.h"
#include "QmlObjectListModel.h"
#include "SettingsManager.h"
#include "SimpleMissionItem.h"
#include "StructureScanComplexItem.h"
#include "SurveyComplexItem.h"
#include "TerrainProfile.h"
#include "TerrainProfileChart.h"
#include "TerrainTest.h"

namespace {

using Frame = QGroundControlQmlGlobal;

struct ExpectedPlace
{
    bool hit;
    QString location;
    double lowest;
};

constexpr double kFlat = UnitTestTerrainData::Flat10Region::amslElevation;

/// "hit between 1 and 2, low in Survey"
QString describePlaces(const TerrainProfile* profile)
{
    QStringList parts;
    for (const QVariant& place : profile->places()) {
        const QVariantMap map = place.toMap();
        parts.append((map[QStringLiteral("hit")].toBool() ? QStringLiteral("hit ") : QStringLiteral("low ")) + map[QStringLiteral("location")].toString());
    }
    return parts.join(QStringLiteral(", "));
}

}  // namespace

SimpleMissionItem* TerrainProfileTest::_addWaypoint(const QGeoCoordinate& coordinate, double altitude, int altitudeFrame)
{
    auto* const waypoint = qobject_cast<SimpleMissionItem*>(_missionController->insertSimpleMissionItem(coordinate, -1));
    if (waypoint) {
        waypoint->setAltitudeFrame(static_cast<Frame::AltitudeFrame>(altitudeFrame));
        waypoint->altitude()->setRawValue(altitude);
    }
    return waypoint;
}

TerrainProfile* TerrainProfileTest::_profile() const
{
    return _missionController->terrainProfile();
}

bool TerrainProfileTest::_waitForProfile(double totalDistance)
{
    return QTest::qWaitFor([&] { return (qAbs(_profile()->totalDistance() - totalDistance) < 1.0) && !_profile()->loading(); }, TestTimeout::longMs());
}

void TerrainProfileTest::_openMonumentValleyPlan(const QString& name)
{
    _initForFirmwareType(MAV_AUTOPILOT_ARDUPILOTMEGA);
    _masterController->loadFromFile(QStringLiteral(":/unittest/manualTestPlans/Monument-Valley-%1.plan").arg(name));
    QTRY_VERIFY_WITH_TIMEOUT(_profile()->hasTerrain() && !_profile()->loading() && (_profile()->missingDistance() == 0), TestTimeout::longMs());
}

void TerrainProfileTest::_ridgeBetweenTwoWaypointsIsAHit()
{
    _initForFirmwareType(MAV_AUTOPILOT_PX4);

    // Both waypoints are 90 m above the ground, on either side of a hill 360 m high
    const QGeoCoordinate hill = TerrainTest::hillRegion().center();
    SimpleMissionItem* const first = _addWaypoint(hill.atDistanceAndAzimuth(1000, 270), 100, Frame::AltitudeFrameAbsolute);
    QVERIFY(first);
    QVERIFY(_addWaypoint(hill.atDistanceAndAzimuth(1000, 90), 100, Frame::AltitudeFrameAbsolute));
    QVERIFY(_waitForProfile(2000));

    QTRY_COMPARE_WITH_TIMEOUT(describePlaces(_profile()), QStringLiteral("hit between 1 and 2"), TestTimeout::mediumMs());
    const QVariantMap place = _profile()->places().first().toMap();
    QCOMPARE_LT(qAbs(place[QStringLiteral("lowest")].toDouble() + 260), 5.);
    QCOMPARE_LT(qAbs(place[QStringLiteral("lowestDistance")].toDouble() - 1000), 30.);

    const QVariantMap top = _profile()->at(1000);
    QCOMPARE_LT(top[QStringLiteral("coordinate")].value<QGeoCoordinate>().distanceTo(hill), 5.);
    QCOMPARE(top[QStringLiteral("flightAlt")].toDouble(), 100.);
    QVERIFY(_profile()->at(2100).isEmpty());

    // The map colors the leg from the same result
    const QVariantList stretches = _profile()->legStretches(first);
    QVERIFY(!stretches.isEmpty());
    const double begin = stretches.first().toMap()[QStringLiteral("begin")].toDouble() * 2000;
    QCOMPARE_LT(qAbs(begin - place[QStringLiteral("begin")].toDouble()), 1.);
}

void TerrainProfileTest::_minimumClearanceSettingDecidesWhatIsLow()
{
    _initForFirmwareType(MAV_AUTOPILOT_PX4);

    const QGeoCoordinate start = TerrainTest::flat10Region().center();
    QVERIFY(_addWaypoint(start, kFlat + 30, Frame::AltitudeFrameAbsolute));
    QVERIFY(_addWaypoint(start.atDistanceAndAzimuth(500, 0), kFlat + 30, Frame::AltitudeFrameAbsolute));
    QVERIFY(_waitForProfile(500));

    QTRY_COMPARE_WITH_TIMEOUT(_profile()->lowest()[QStringLiteral("lowest")].toDouble(), 30., TestTimeout::mediumMs());
    QCOMPARE(describePlaces(_profile()), QString());

    SettingsManager::instance()->planViewSettings()->minimumTerrainClearance()->setRawValue(50);
    QTRY_COMPARE_WITH_TIMEOUT(describePlaces(_profile()), QStringLiteral("low between 1 and 2"), TestTimeout::mediumMs());
}

void TerrainProfileTest::_descentInPlaceIsFound_data()
{
    QTest::addColumn<double>("height");
    QTest::addColumn<bool>("hit");
    QTest::newRow("low") << 10. << false;
    QTest::newRow("hit") << -5. << true;
}

void TerrainProfileTest::_descentInPlaceIsFound()
{
    QFETCH(double, height);
    QFETCH(bool, hit);

    _initForFirmwareType(MAV_AUTOPILOT_PX4);

    const QGeoCoordinate start = TerrainTest::flat10Region().center();
    const QGeoCoordinate descent = start.atDistanceAndAzimuth(500, 0);
    QVERIFY(_addWaypoint(start, kFlat + 50, Frame::AltitudeFrameAbsolute));
    SimpleMissionItem* const above = _addWaypoint(descent, kFlat + 50, Frame::AltitudeFrameAbsolute);
    QVERIFY(above);
    QVERIFY(_addWaypoint(descent, kFlat + height, Frame::AltitudeFrameAbsolute));
    QVERIFY(_addWaypoint(start.atDistanceAndAzimuth(1000, 0), kFlat + 50, Frame::AltitudeFrameAbsolute));
    QVERIFY(_waitForProfile(1000));

    QTRY_COMPARE_WITH_TIMEOUT(describePlaces(_profile()), (hit ? QStringLiteral("hit") : QStringLiteral("low")) + QStringLiteral(" between 2 and 3"), TestTimeout::mediumMs());
    const QVariantMap place = _profile()->places().first().toMap();
    QCOMPARE(place[QStringLiteral("lowest")].toDouble(), height);
    const QVariantMap lowest = _profile()->at(place[QStringLiteral("lowestDistance")].toDouble());
    QCOMPARE(lowest[QStringLiteral("clearance")].toDouble(), height);
    QCOMPARE(lowest[QStringLiteral("coordinate")].value<QGeoCoordinate>().altitude(), kFlat + height);

    const QVariantList stretches = _profile()->legStretches(above);
    QCOMPARE(stretches.count(), 1);
    QCOMPARE(stretches.first().toMap(), (QVariantMap{{QStringLiteral("begin"), 0.}, {QStringLiteral("end"), 1.}, {QStringLiteral("hit"), hit}}));
}

void TerrainProfileTest::_verticalLegsOfAPatternAreMarked()
{
    _initForFirmwareType(MAV_AUTOPILOT_PX4);

    const QGeoCoordinate center = TerrainTest::flat10Region().center();
    _missionController->setHomePosition(QGeoCoordinate(center.latitude(), center.longitude(), kFlat));
    auto* const scan = qobject_cast<StructureScanComplexItem*>(_missionController->insertComplexMissionItem(StructureScanComplexItem::canonicalName, center, 1));
    QVERIFY(scan);
    scan->structurePolygon()->clear();
    scan->structurePolygon()->appendVertices(QList<QGeoCoordinate>{
        center.atDistanceAndAzimuth(50, 315), center.atDistanceAndAzimuth(50, 45), center.atDistanceAndAzimuth(50, 135), center.atDistanceAndAzimuth(50, 225)});
    // One layer, 5 m above the ground, which is entered from 50 m and left to there
    scan->cameraCalc()->adjustedFootprintFrontal()->setRawValue(10);
    scan->structureHeight()->setRawValue(10);
    scan->entranceAlt()->setRawValue(50);

    const auto verticalPieces = [this] {
        QStringList pieces;
        const QVariantList path = _profile()->patternLowPath();
        for (qsizetype i = 1; i < path.count(); i++) {
            const auto from = path[i - 1].value<QGeoCoordinate>();
            const auto to = path[i].value<QGeoCoordinate>();
            if (from.isValid() && to.isValid() && (from.distanceTo(to) < 0.01) && (from.altitude() != to.altitude())) {
                pieces.append(QStringLiteral("%1-%2").arg(from.altitude() - kFlat).arg(to.altitude() - kFlat));
            }
        }
        return pieces.join(QStringLiteral(", "));
    };
    QTRY_COMPARE_WITH_TIMEOUT(verticalPieces(), QStringLiteral("50-5, 5-50"), TestTimeout::mediumMs());
    QVERIFY(_profile()->patternHitPath().isEmpty());
}

void TerrainProfileTest::_checksDependOnTheLeg_data()
{
    QTest::addColumn<int>("lastCommand");
    QTest::addColumn<double>("lastHeight");
    QTest::addColumn<int>("frame");
    QTest::addColumn<QString>("places");

    QTest::newRow("waypoint") << int(MAV_CMD_NAV_WAYPOINT) << 5. << int(Frame::AltitudeFrameRelative) << "low between 2 and 3";
    QTest::newRow("waypoint on the ground") << int(MAV_CMD_NAV_WAYPOINT) << -5. << int(Frame::AltitudeFrameRelative) << "hit between 2 and 3";
    QTest::newRow("following the terrain") << int(MAV_CMD_NAV_WAYPOINT) << 5. << int(Frame::AltitudeFrameTerrain) << "low between 2 and 3";
    QTest::newRow("landing") << int(MAV_CMD_NAV_LAND) << 0. << int(Frame::AltitudeFrameRelative) << "";
    QTest::newRow("return to launch") << int(MAV_CMD_NAV_RETURN_TO_LAUNCH) << 0. << int(Frame::AltitudeFrameRelative) << "";
}

void TerrainProfileTest::_checksDependOnTheLeg()
{
    QFETCH(int, lastCommand);
    QFETCH(double, lastHeight);
    QFETCH(int, frame);
    QFETCH(QString, places);

    // A fixed wing takes off from the ground and returns down to it
    _initForVehicleType(MAV_AUTOPILOT_ARDUPILOTMEGA, MAV_TYPE_FIXED_WING);

    const QGeoCoordinate home = TerrainTest::flat10Region().center();
    _missionController->setHomePosition(QGeoCoordinate(home.latitude(), home.longitude(), kFlat));
    QVERIFY(_missionController->insertTakeoffItem(home.atDistanceAndAzimuth(300, 0), 1));
    QVERIFY(_addWaypoint(home.atDistanceAndAzimuth(600, 0), 50, Frame::AltitudeFrameRelative));
    SimpleMissionItem* const last = _addWaypoint(home.atDistanceAndAzimuth(900, 0), lastHeight, frame);
    QVERIFY(last);
    last->setCommand(static_cast<MAV_CMD>(lastCommand));
    last->altitude()->setRawValue(lastHeight);

    QTRY_VERIFY_WITH_TIMEOUT(!_profile()->loading() && (_profile()->waypoints().count() >= 3), TestTimeout::longMs());
    QTRY_COMPARE_WITH_TIMEOUT(_profile()->missingDistance(), 0., TestTimeout::longMs());
    QTRY_COMPARE_WITH_TIMEOUT(describePlaces(_profile()), places, TestTimeout::mediumMs());

    // The legs themselves judge hits by the same rule
    bool collision = false;
    for (int i = 0; i < _missionController->visualItems()->count(); i++) {
        const FlightPathSegment* const segment = _missionController->visualItems()->value<VisualMissionItem*>(i)->simpleFlightPathSegment();
        collision |= segment && segment->terrainCollision();
    }
    QCOMPARE(collision, places.startsWith(QStringLiteral("hit")));
}

void TerrainProfileTest::_returnIsNotCheckedBehindAnUnfinishedSurvey()
{
    // A fixed wing returns down to the ground
    _initForVehicleType(MAV_AUTOPILOT_ARDUPILOTMEGA, MAV_TYPE_FIXED_WING);

    const QGeoCoordinate home = TerrainTest::flat10Region().center();
    _missionController->setHomePosition(QGeoCoordinate(home.latitude(), home.longitude(), kFlat));
    QVERIFY(_addWaypoint(home.atDistanceAndAzimuth(300, 0), 50, Frame::AltitudeFrameRelative));
    SimpleMissionItem* const returnItem = _addWaypoint(home, 0, Frame::AltitudeFrameRelative);
    QVERIFY(returnItem);
    returnItem->setCommand(MAV_CMD_NAV_RETURN_TO_LAUNCH);
    const auto* const survey = qobject_cast<SurveyComplexItem*>(_missionController->insertComplexMissionItem(SurveyComplexItem::canonicalName, home, 2));
    QVERIFY(survey);
    QVERIFY(survey->isIncomplete());

    QVERIFY(_waitForProfile(300));
    QTRY_VERIFY_WITH_TIMEOUT(_profile()->hasTerrain(), TestTimeout::mediumMs());
    QCOMPARE(describePlaces(_profile()), QString());
    QVERIFY(!_profile()->at(150)[QStringLiteral("checked")].toBool());
}

void TerrainProfileTest::_surveyLegsAreChecked()
{
    _initForFirmwareType(MAV_AUTOPILOT_PX4);

    const QGeoCoordinate center = TerrainTest::flat10Region().center();
    _missionController->setHomePosition(QGeoCoordinate(center.latitude(), center.longitude(), kFlat));
    auto* const survey = qobject_cast<SurveyComplexItem*>(_missionController->insertComplexMissionItem(SurveyComplexItem::canonicalName, center, 1));
    QVERIFY(survey);
    survey->surveyAreaPolygon()->appendVertices(QList<QGeoCoordinate>{
        center.atDistanceAndAzimuth(200, 315), center.atDistanceAndAzimuth(200, 45), center.atDistanceAndAzimuth(200, 135), center.atDistanceAndAzimuth(200, 225)});
    survey->cameraCalc()->distanceToSurface()->setRawValue(12);

    QTRY_COMPARE_WITH_TIMEOUT(describePlaces(_profile()), QStringLiteral("low in Survey"), TestTimeout::longMs());
    QVERIFY(!_profile()->patternLowPath().isEmpty());
    QVERIFY(_profile()->patternHitPath().isEmpty());

    const QVariantMap waypoint = _profile()->waypoints().last().toMap();
    QCOMPARE(waypoint[QStringLiteral("patternName")].toString(), survey->patternName());
    QCOMPARE(waypoint[QStringLiteral("end")].toDouble(), _profile()->totalDistance());
}

void TerrainProfileTest::_terrainFrameSurveyIsMeasuredFromTheTerrain_data()
{
    QTest::addColumn<bool>("opened");
    QTest::newRow("drawn") << false;
    QTest::newRow("opened from a file") << true;
}

void TerrainProfileTest::_terrainFrameSurveyIsMeasuredFromTheTerrain()
{
    QFETCH(bool, opened);

    _initForFirmwareType(MAV_AUTOPILOT_ARDUPILOTMEGA);

    // The slope makes the terrain under the entry and the exit differ
    constexpr double height = 30;
    const QGeoCoordinate center = TerrainTest::linearSlopeRegion().center();
    _missionController->setHomePosition(QGeoCoordinate(center.latitude(), center.longitude(), UnitTestTerrainData::heightAt(center)));
    QVERIFY(_addWaypoint(center.atDistanceAndAzimuth(600, 0), height, Frame::AltitudeFrameTerrain));
    auto* survey = qobject_cast<SurveyComplexItem*>(_missionController->insertComplexMissionItem(SurveyComplexItem::canonicalName, center, 2));
    QVERIFY(survey);
    survey->surveyAreaPolygon()->appendVertices(QList<QGeoCoordinate>{
        center.atDistanceAndAzimuth(200, 315), center.atDistanceAndAzimuth(200, 45), center.atDistanceAndAzimuth(200, 135), center.atDistanceAndAzimuth(200, 225)});
    survey->cameraCalc()->setDistanceMode(Frame::AltitudeFrameTerrain);
    survey->cameraCalc()->distanceToSurface()->setRawValue(height);

    if (opened) {
        const QString planFile = tempFilePath(QStringLiteral("terrain-frame-survey.plan"));
        QVERIFY(_masterController->saveToFile(planFile));
        _masterController->loadFromFile(planFile);
        survey = _missionController->visualItems()->value<SurveyComplexItem*>(2);
        QVERIFY(survey);
    }

    QTRY_VERIFY_WITH_TIMEOUT(!qIsNaN(survey->amslEntryAlt()) && !qIsNaN(survey->amslExitAlt()), TestTimeout::mediumMs());
    QCOMPARE_LT(qAbs(survey->amslEntryAlt() - UnitTestTerrainData::heightAt(survey->entryCoordinate()) - height), 5.);
    QCOMPARE_LT(qAbs(survey->amslExitAlt() - UnitTestTerrainData::heightAt(survey->exitCoordinate()) - height), 5.);

    QTRY_COMPARE_WITH_TIMEOUT(survey->flightPathSegments()->count(), survey->visualTransectPoints().count() - 1, TestTimeout::mediumMs());
    QTRY_VERIFY_WITH_TIMEOUT(!_profile()->loading() && (_profile()->missingDistance() == 0) && !_profile()->lowest().isEmpty(), TestTimeout::longMs());
    QCOMPARE(describePlaces(_profile()), QString());
    QCOMPARE_LT(qAbs(_profile()->lowest()[QStringLiteral("lowest")].toDouble() - height), 1.);

    // The vehicle is still sent heights above the terrain
    QObject itemParent;
    QList<MissionItem*> missionItems;
    survey->appendMissionItems(missionItems, &itemParent);
    QVERIFY(!missionItems.isEmpty());
    for (const MissionItem* const missionItem : std::as_const(missionItems)) {
        if (missionItem->command() == MAV_CMD_NAV_WAYPOINT) {
            QCOMPARE(missionItem->frame(), MAV_FRAME_GLOBAL_TERRAIN_ALT);
            QCOMPARE(missionItem->param7(), height);
        }
    }
}

void TerrainProfileTest::_terrainFrameSurveyIsReachedOverTheTerrain()
{
    _initForFirmwareType(MAV_AUTOPILOT_ARDUPILOTMEGA);

    // A hill 360 m high is between the waypoint and the survey
    const QGeoCoordinate hill = TerrainTest::hillRegion().center();
    const QGeoCoordinate center = hill.atDistanceAndAzimuth(1000, 90);
    _missionController->setHomePosition(QGeoCoordinate(center.latitude(), center.longitude(), UnitTestTerrainData::heightAt(center)));
    QVERIFY(_addWaypoint(hill.atDistanceAndAzimuth(1000, 270), 50, Frame::AltitudeFrameRelative));
    auto* const survey = qobject_cast<SurveyComplexItem*>(_missionController->insertComplexMissionItem(SurveyComplexItem::canonicalName, center, 2));
    QVERIFY(survey);
    survey->surveyAreaPolygon()->appendVertices(QList<QGeoCoordinate>{
        center.atDistanceAndAzimuth(200, 315), center.atDistanceAndAzimuth(200, 45), center.atDistanceAndAzimuth(200, 135), center.atDistanceAndAzimuth(200, 225)});
    survey->cameraCalc()->setDistanceMode(Frame::AltitudeFrameRelative);
    survey->cameraCalc()->distanceToSurface()->setRawValue(50);
    QTRY_COMPARE_WITH_TIMEOUT(describePlaces(_profile()), QStringLiteral("hit between 1 and 2"), TestTimeout::longMs());

    survey->cameraCalc()->setDistanceMode(Frame::AltitudeFrameTerrain);
    QTRY_VERIFY_WITH_TIMEOUT(_profile()->places().isEmpty() && !_profile()->loading() && (_profile()->missingDistance() == 0), TestTimeout::longMs());
}

void TerrainProfileTest::_landingPatternIsApproachedInTheAir()
{
    _initForVehicleType(MAV_AUTOPILOT_PX4, MAV_TYPE_FIXED_WING);

    // The approach starts 5 m above the ground: too low on the way there, while the way down from it isn't
    const QGeoCoordinate home = TerrainTest::flat10Region().center();
    _missionController->setHomePosition(QGeoCoordinate(home.latitude(), home.longitude(), kFlat));
    QVERIFY(_addWaypoint(home.atDistanceAndAzimuth(300, 0), 50, Frame::AltitudeFrameRelative));
    VisualMissionItem* const landing = _missionController->insertLandItem(home.atDistanceAndAzimuth(1500, 0), 2);
    QVERIFY(landing);
    landing->applyNewAltitude(5);

    QTRY_COMPARE_WITH_TIMEOUT(describePlaces(_profile()), QStringLiteral("low between 1 and 2"), TestTimeout::mediumMs());
}

// Expected of the published terrain by a Python script which reads the tiles and the plans without QGC
void TerrainProfileTest::_plansOverMonumentValley_data()
{
    QTest::addColumn<bool>("clearanceSupported");
    QTest::addColumn<double>("lowest");
    QTest::addColumn<QList<ExpectedPlace>>("expectedPlaces");

    QTest::newRow("terrain-clearance")
        << true << -120.5
        << QList<ExpectedPlace>{
               {true, "between 3 and 4", -120.5},
               {true, "between 8 and 9", -23.4},
               {false, "between 5 and 6", 12.1},
               {false, "between 6 and 7", 18.1},
           };
    QTest::newRow("survey-clearance")
        << true << -146.9
        << QList<ExpectedPlace>{
               {true, "in Survey", -146.9},
               {true, "in Survey", -129.6},
               {true, "in Survey", -78.4},
               {true, "in Survey", -19.1},
               {false, "in Survey", 10.1},
               {false, "in Survey", 12.0},
               {false, "between Takeoff and 2", 13.4},
               {false, "in Survey", 14.1},
               {false, "between Takeoff and 2", 17.8},
           };
    QTest::newRow("corridor") << true << -18.7 << QList<ExpectedPlace>{{true, "in Corridor Scan", -18.7}};
    QTest::newRow("structure-scan") << true << -12.8
                                    << QList<ExpectedPlace>{
                                           {true, "in Structure Scan", -12.8},
                                           {true, "in Structure Scan", -10.6},
                                           {true, "in Structure Scan", -3.7},
                                       };
    QTest::newRow("terrain-following")
        << true << 15.0
        << QList<ExpectedPlace>{
               // Begins on the leg into the survey, which comes down to the 15 m it is flown at
               {false, "in Survey", 15.0},
               {false, "between Home and 2", 15.4},
           };
    QTest::newRow("fixed-wing-landing") << true << 56.3 << QList<ExpectedPlace>{};
    QTest::newRow("rover") << false << qQNaN() << QList<ExpectedPlace>{};
    QTest::newRow("120-waypoints")
        << true << -12.9
        << QList<ExpectedPlace>{
               {true, "between 118 and 119", -12.9},
               {true, "between 64 and 65", -5.3},
               {false, "between 82 and 83", 2.3},
               {false, "between 119 and 120", 18.2},
           };
}

void TerrainProfileTest::_plansOverMonumentValley()
{
    QFETCH(bool, clearanceSupported);
    QFETCH(double, lowest);
    QFETCH(QList<ExpectedPlace>, expectedPlaces);

    // The profile samples the terrain further apart than the script did
    constexpr double tolerance = 1.5;

    QVERIFY_NO_FAILURE(_openMonumentValleyPlan(QString::fromLatin1(QTest::currentDataTag())));
    QCOMPARE(_profile()->clearanceSupported(), clearanceSupported);
    if (clearanceSupported) {
        QCOMPARE_LT(qAbs(_profile()->lowest()[QStringLiteral("lowest")].toDouble() - lowest), tolerance);
    }

    QVariantList places = _profile()->places();
    // Whether a place which is barely low is found depends on where the samples are
    places.removeIf([this](const QVariant& place) { return place.toMap()[QStringLiteral("lowest")].toDouble() > (_profile()->minimumClearance() - 1); });
    QVERIFY2(places.count() == expectedPlaces.count(), qPrintable(describePlaces(_profile())));
    for (qsizetype i = 0; i < places.count(); i++) {
        const QVariantMap place = places[i].toMap();
        QCOMPARE(place[QStringLiteral("location")].toString(), expectedPlaces[i].location);
        QCOMPARE(place[QStringLiteral("hit")].toBool(), expectedPlaces[i].hit);
        QCOMPARE_LT(qAbs(place[QStringLiteral("lowest")].toDouble() - expectedPlaces[i].lowest), tolerance);
    }

    QVERIFY2(!_masterController->dirtyForSave(), "The plan is changed by opening it");
}

void TerrainProfileTest::_surveyHeightChangeIsFollowed()
{
    QVERIFY_NO_FAILURE(_openMonumentValleyPlan(QStringLiteral("terrain-following")));

    auto* const survey = _missionController->visualItems()->value<SurveyComplexItem*>(3);
    QVERIFY(survey);
    const auto lowestInSurvey = [&] {
        double lowest = qInf();
        for (const TerrainProfile::Leg& leg : _profile()->legs()) {
            if (leg.insidePattern && (leg.fromItem == survey)) {
                for (const TerrainClearance::Sample& sample : leg.samples) {
                    lowest = qMin(lowest, sample.clearance());
                }
            }
        }
        return lowest;
    };
    QCOMPARE_LT(qAbs(lowestInSurvey() - 15), 1.);

    for (const double height : {40., 8.}) {
        survey->cameraCalc()->distanceToSurface()->setRawValue(height);
        QTRY_COMPARE_LT_WITH_TIMEOUT(qAbs(lowestInSurvey() - height), 1., TestTimeout::mediumMs());
        QTRY_VERIFY_WITH_TIMEOUT(!_profile()->loading() && (_profile()->missingDistance() == 0), TestTimeout::mediumMs());
    }
}

void TerrainProfileTest::_vehiclesWhichDontFlyHaveNoClearance_data()
{
    QTest::addColumn<int>("vehicleType");
    QTest::addColumn<bool>("hasPath");

    QTest::newRow("rover") << int(MAV_TYPE_GROUND_ROVER) << false;
    QTest::newRow("submarine") << int(MAV_TYPE_SUBMARINE) << true;
}

void TerrainProfileTest::_vehiclesWhichDontFlyHaveNoClearance()
{
    QFETCH(int, vehicleType);
    QFETCH(bool, hasPath);

    _initForVehicleType(MAV_AUTOPILOT_ARDUPILOTMEGA, static_cast<MAV_TYPE>(vehicleType));

    const QGeoCoordinate start = TerrainTest::flat10Region().center();
    QVERIFY(_addWaypoint(start, 0, Frame::AltitudeFrameAbsolute));
    QVERIFY(_addWaypoint(start.atDistanceAndAzimuth(500, 0), 0, Frame::AltitudeFrameAbsolute));

    // A rover's path starts at home, which adds to its length
    QTRY_VERIFY_WITH_TIMEOUT(_profile()->hasTerrain() && !_profile()->loading() && (_profile()->totalDistance() > 499), TestTimeout::longMs());
    QVERIFY(!_profile()->clearanceSupported());
    QCOMPARE(describePlaces(_profile()), QString());
    QCOMPARE(!qIsNaN(_profile()->at(_profile()->totalDistance() - 250)[QStringLiteral("flightAlt")].toDouble()), hasPath);
}

void TerrainProfileTest::_failedTerrainQueryIsMissingNotLoading()
{
    _initForFirmwareType(MAV_AUTOPILOT_PX4);

    // Beyond the latitude which the terrain data covers
    const QGeoCoordinate start(87, 10);
    QVERIFY(_addWaypoint(start, 100, Frame::AltitudeFrameAbsolute));
    QVERIFY(_addWaypoint(start.atDistanceAndAzimuth(500, 90), 100, Frame::AltitudeFrameAbsolute));
    QVERIFY(_waitForProfile(500));

    QTRY_COMPARE_WITH_TIMEOUT(_profile()->missingDistance(), _profile()->totalDistance(), TestTimeout::mediumMs());
    QVERIFY(!_profile()->hasTerrain());
    QVERIFY(_profile()->lowest().isEmpty());
}

void TerrainProfileTest::_unknownClearanceIsHatched_data()
{
    QTest::addColumn<bool>("terrainKnown");
    QTest::addColumn<bool>("showAltitudes");
    QTest::newRow("no terrain, clearance") << false << false;
    QTest::newRow("no terrain, altitudes") << false << true;
    QTest::newRow("no path altitude, clearance") << true << false;
    QTest::newRow("no path altitude, altitudes") << true << true;
}

void TerrainProfileTest::_unknownClearanceIsHatched()
{
    QFETCH(bool, terrainKnown);
    QFETCH(bool, showAltitudes);

    _initForFirmwareType(MAV_AUTOPILOT_PX4);

    // From 85.02 degrees the second leg goes beyond the latitude which the terrain data covers
    const QGeoCoordinate start(terrainKnown ? 80 : 85.02, 10);
    QVERIFY(_addWaypoint(start, 100, Frame::AltitudeFrameAbsolute));
    SimpleMissionItem* const second = _addWaypoint(start.atDistanceAndAzimuth(2000, 0), 100, Frame::AltitudeFrameAbsolute);
    QVERIFY(second);
    QVERIFY(_addWaypoint(start.atDistanceAndAzimuth(4000, 0), 100, Frame::AltitudeFrameAbsolute));
    QVERIFY(_waitForProfile(4000));
    if (terrainKnown) {
        QTRY_COMPARE_WITH_TIMEOUT(_profile()->missingDistance(), 0., TestTimeout::mediumMs());
        second->simpleFlightPathSegment()->setCoord1AMSLAlt(qQNaN());
    }
    QTRY_COMPARE_LT_WITH_TIMEOUT(qAbs(_profile()->missingDistance() - 2000), 1., TestTimeout::mediumMs());

    const QColor hatching(Qt::magenta);
    const QColor ground(Qt::green);
    TerrainProfileChart chart;
    chart.setSize(QSizeF(400, 100));
    chart.setTerrainProfile(_profile());
    chart.setProperty("showAltitudes", showAltitudes);
    chart.setProperty("viewEnd", _profile()->totalDistance());
    chart.setProperty("uncheckedColor", hatching);
    chart.setProperty("groundColor", ground);

    QImage image(chart.size().toSize(), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    chart.paint(&painter);
    painter.end();

    const auto columnHas = [&image](int x, const QColor& color) {
        for (int y = 0; y < image.height(); y++) {
            if (image.pixelColor(x, y) == color) {
                return true;
            }
        }
        return false;
    };
    // Without the edge between the legs, which may be blended
    for (int x = 0; x < image.width(); x++) {
        if (qAbs(x - (image.width() / 2)) > 2) {
            const bool missing = x > (image.width() / 2);
            QVERIFY2(columnHas(x, hatching) == missing, qPrintable(QString::number(x)));
            QVERIFY2(columnHas(x, ground) == (!missing || (terrainKnown && showAltitudes)), qPrintable(QString::number(x)));
        }
    }
}

void TerrainProfileTest::_flyViewHasNoProfile()
{
    PlanMasterController flyViewController;
    flyViewController.setFlyView(true);
    flyViewController.start();
    QVERIFY(!flyViewController.missionController()->terrainProfile());
}

UT_REGISTER_TEST(TerrainProfileTest)
