#include "PlanTerrainStatusUITest.h"

#include <algorithm>
#include <utility>

#include <QtCore/QRegularExpression>
#include <QtCore/QUrl>
#include <QtGui/QAccessible>
#include <QtGui/QColor>
#include <QtPositioning/QGeoCoordinate>
#include <QtQml/QJSValue>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>

#include "AppSettings.h"
#include "Fact.h"
#include "FlightPathSegment.h"
#include "GeoMapCamera.h"
#include "LandingComplexItem.h"
#include "MissionController.h"
#include "MissionSight.h"
#include "PlanViewSettings.h"
#include "QGCFileDialogController.h"
#include "QGCMAVLink.h"
#include "QGCMapPolygon.h"
#include "QGCPalette.h"
#include "QGroundControlQmlGlobal.h"
#include "QmlObjectListModel.h"
#include "SettingsManager.h"
#include "SimpleMissionItem.h"
#include "SurveyComplexItem.h"
#include "TerrainProfile.h"
#include "TerrainTest.h"
#include "UnitsSettings.h"
#include "VisualMissionItem.h"

UT_REGISTER_TEST(PlanTerrainStatusUITest)

namespace {

constexpr double kLegLength = 1000;
const QString kPanel = QStringLiteral("terrainStatus_chart");
const QString kHitHeadline = QStringLiteral("terrainStatus_headline_hit");
const QString kFitButton = QStringLiteral("terrainStatus_fitButton");

bool hasFillColor(const QObject* visuals, QColor color)
{
    color.setAlphaF(0.5F);
    const QList<QObject*> children = visuals->findChildren<QObject*>();
    return std::ranges::any_of(children, [&](const QObject* child) { return child->property("fillColor").value<QColor>().rgba() == color.rgba(); });
}

}  // namespace

void PlanTerrainStatusUITest::_loadHillMission()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());
    QVERIFY_NO_FAILURE(_setHomeAndOpenMission());

    MissionController* const controller = planView().missionController();
    const QGeoCoordinate start = TerrainTest::hillRegion().center().atDistanceAndAzimuth(kLegLength * 1.5, 270);
    for (int i = 0; i < 4; i++) {
        auto* const waypoint = qobject_cast<SimpleMissionItem*>(controller->insertSimpleMissionItem(start.atDistanceAndAzimuth(kLegLength * i, 90), -1));
        QVERIFY(waypoint);
        waypoint->setAltitudeFrame(QGroundControlQmlGlobal::AltitudeFrameAbsolute);
        waypoint->altitude()->setRawValue(100);
    }

    TerrainProfile* const profile = controller->terrainProfile();
    QVERIFY(profile);
    QVERIFY2(waitForCondition([&] { return !profile->loading() && (profile->places().count() == 1); }, TestTimeout::longMs(), QStringLiteral("hill found")),
             "The mission does not hit the hill");
    QVERIFY(findVisibleItem(_rootItem, kPanel));
}

QGeoCoordinate PlanTerrainStatusUITest::_cursorOnMap()
{
    const QQuickItem* const cursor = findItem(_rootItem, QStringLiteral("planView_terrainCursor"));
    return cursor ? cursor->property("coordinate").value<QGeoCoordinate>() : QGeoCoordinate();
}

void PlanTerrainStatusUITest::_openMonumentValleyPlan(const QString& name)
{
    if (!_rootItem) {
        QVERIFY_NO_FAILURE(_startPlanPanel());
    }

    QGCFileDialogController::setTestNextFileForAccept(QStringLiteral(":/unittest/manualTestPlans/Monument-Valley-%1.plan").arg(name));
    QVERIFY(clickButton(QStringLiteral("planToolbar_openButton")));

    // The terrain height at home can arrive after the legs' own. It moves home, so the legs from and to home look up
    // their terrain again. They do so at once, while the profile only follows them after a delay.
    MissionController* const controller = planView().missionController();
    const auto settled = [this, controller] {
        const VisualMissionItem* const home = controller->visualItems()->value<VisualMissionItem*>(0);
        const QmlObjectListModel* const segments = controller->simpleFlightPathSegments();
        for (int i = 0; i < segments->count(); i++) {
            if (segments->value<FlightPathSegment*>(i)->terrainQueryPending()) {
                return false;
            }
        }
        return home && !qIsNaN(home->terrainAltitude()) && _profile()->hasTerrain() && !_profile()->loading() && (_profile()->missingDistance() == 0);
    };
    QVERIFY2(waitForCondition(settled, TestTimeout::longMs(), QStringLiteral("terrain settled")), "The terrain of the plan did not settle");
}

TerrainProfile* PlanTerrainStatusUITest::_profile()
{
    return planView().missionController()->terrainProfile();
}

QStringList PlanTerrainStatusUITest::_headlineKinds()
{
    QStringList kinds;
    for (const QString& kind :
         {QStringLiteral("loading"), QStringLiteral("hit"), QStringLiteral("low"), QStringLiteral("info"), QStringLiteral("clear"), QStringLiteral("missing")}) {
        if (!_headlineText(kind).isEmpty()) {
            kinds.append(kind);
        }
    }
    return kinds;
}

QString PlanTerrainStatusUITest::_headlineText(const QString& kind)
{
    const QQuickItem* const label = findItem(_rootItem, QStringLiteral("terrainStatus_headlineText_") + kind);
    return (label && label->isVisible()) ? label->property("text").toString() : QString();
}

QList<QPair<QGeoCoordinate, QGeoCoordinate>> PlanTerrainStatusUITest::_coloredSegments(TerrainClearance::Level level)
{
    QList<QPair<QGeoCoordinate, QGeoCoordinate>> segments;
    const auto addSegments = [&](const QVariantList& coordinates, const auto& isColored) {
        for (qsizetype i = 1; i < coordinates.count(); i++) {
            const auto from = coordinates[i - 1].value<QGeoCoordinate>();
            const auto to = coordinates[i].value<QGeoCoordinate>();
            if (from.isValid() && to.isValid() && isColored(i - 1) && isColored(i)) {
                segments.append({from, to});
            }
        }
    };

    const bool hit = level == TerrainClearance::Level::Hit;
    if (QQuickItem* const missionPath = findItem(_rootItem, QStringLiteral("geoMapMissionPath"))) {
        QVariant path;
        QMetaObject::invokeMethod(missionPath, "_expandedPath", Q_RETURN_ARG(QVariant, path));
        if (path.metaType() == QMetaType::fromType<QJSValue>()) {
            path = path.value<QJSValue>().toVariant();
        }
        const QVariantList highlights = path.toMap()[QStringLiteral("highlights")].toList();
        addSegments(path.toMap()[QStringLiteral("coordinates")].toList(), [&](qsizetype i) { return highlights[i].toInt() == (hit ? 1 : 2); });
    }
    if (const QQuickItem* const patternPath = findItem(_rootItem, hit ? QStringLiteral("planView_patternHitPath") : QStringLiteral("planView_patternLowPath"))) {
        addSegments(patternPath->property("coordinates").toList(), [](qsizetype) { return true; });
    }
    return segments;
}

void PlanTerrainStatusUITest::_headlineStepsThroughThePlaces()
{
    QVERIFY_NO_FAILURE(_openMonumentValleyPlan(QStringLiteral("terrain-clearance")));
    QVERIFY(!_cursorOnMap().isValid());
    // Room for both parts of the headline
    _window->resize(1600, _window->height());

    const QQuickItem* const chart = findVisibleItem(_rootItem, kPanel);
    const QQuickItem* const chartCursor = findItem(_rootItem, QStringLiteral("terrainStatus_cursorLine"));
    QVERIFY(chart && chartCursor);
    const PlanViewItems::GeoMap map = planView().geoMap();
    QVERIFY(map.camera);

    for (const bool hit : {true, false}) {
        QVariantList places = _profile()->places();
        places.removeIf([hit](const QVariant& place) { return place.toMap()[QStringLiteral("hit")].toBool() != hit; });
        QCOMPARE_GE(places.count(), 2);

        // After the last one it starts over
        places.append(places.first());
        const QString headline = hit ? kHitHeadline : QStringLiteral("terrainStatus_headline_low");
        for (qsizetype i = 0; i < places.count(); i++) {
            const double distance = places[i].toMap()[QStringLiteral("lowestDistance")].toDouble();
            const QGeoCoordinate expected = _profile()->at(distance)[QStringLiteral("coordinate")].value<QGeoCoordinate>();
            if (i == 1) {
                // As a screen reader does it. There is no QAccessibleInterface in the test window.
                const QQuickItem* const part = findVisibleItem(_rootItem, headline);
                QVERIFY(part);
                const QObjectList& children = part->children();
                const auto accessible = std::ranges::find_if(children, [](const QObject* child) { return child->inherits("QQuickAccessibleAttached"); });
                QVERIFY(accessible != children.cend());
                QCOMPARE((*accessible)->property("role").toInt(), static_cast<int>(QAccessible::Button));
                QCOMPARE((*accessible)->property("name").toString(), _headlineText(hit ? QStringLiteral("hit") : QStringLiteral("low")));
                QVERIFY(QMetaObject::invokeMethod(*accessible, "pressAction"));
            } else {
                QVERIFY(clickButton(headline));
            }
            QTRY_VERIFY_WITH_TIMEOUT(_cursorOnMap().isValid() && (_cursorOnMap().distanceTo(expected) < 1), TestTimeout::mediumMs());
            QTRY_COMPARE_LT_WITH_TIMEOUT(map.camera->center().distanceTo(expected), 50., TestTimeout::mediumMs());
            QVERIFY(chartCursor->isVisible());
            QCOMPARE_LT(qAbs(chartCursor->x() - (distance / _profile()->totalDistance() * chart->width())), 2.);
        }
    }
}

void PlanTerrainStatusUITest::_openedSurveyIsInView_data()
{
    QTest::addColumn<bool>("in3D");
    QTest::newRow("2D") << false;
    QTest::newRow("3D") << true;
}

void PlanTerrainStatusUITest::_openedSurveyIsInView()
{
    QFETCH(const bool, in3D);

    QVERIFY_NO_FAILURE(_startPlanPanel());
    const PlanViewItems::GeoMap map = planView().geoMap();
    QVERIFY(map.map && map.camera);
    if (in3D) {
        QVERIFY_NO_FAILURE(_switchTo3D(map.map, map.camera));
    }
    QVERIFY_NO_FAILURE(_openMonumentValleyPlan(QStringLiteral("survey-clearance")));

    auto* const survey = planView().missionController()->visualItems()->value<SurveyComplexItem*>(2);
    QVERIFY(survey);
    const QList<QGeoCoordinate> corners = survey->surveyAreaPolygon()->coordinateList();
    QCOMPARE_GE(corners.count(), 3);
    QTRY_VERIFY_WITH_TIMEOUT(
        std::ranges::all_of(corners,
                            [&](const QGeoCoordinate& corner) {
                                return map.map->property("centerViewport").toRectF().adjusted(-2, -2, 2, 2).contains(PlanPanelUI::mapScreenPoint(map.map, corner));
                            }),
        TestTimeout::mediumMs());
}

void PlanTerrainStatusUITest::_mapIsColoredWhereThePlacesAre_data()
{
    QTest::addColumn<QString>("plan");
    QTest::newRow("legs between waypoints") << QStringLiteral("terrain-clearance");
    QTest::newRow("legs of a survey") << QStringLiteral("survey-clearance");
}

void PlanTerrainStatusUITest::_mapIsColoredWhereThePlacesAre()
{
    QFETCH(const QString, plan);

    QVERIFY_NO_FAILURE(_openMonumentValleyPlan(plan));

    for (const TerrainClearance::Level level : {TerrainClearance::Level::Hit, TerrainClearance::Level::Low}) {
        double expectedLength = 0;
        for (const TerrainClearance::Stretch& stretch : _profile()->result().stretches) {
            expectedLength += (stretch.level == level) ? (stretch.end - stretch.begin) : 0;
        }
        QCOMPARE_GT(expectedLength, 0.);
        const auto coloredLength = [&] {
            double length = 0;
            for (const auto& [from, to] : _coloredSegments(level)) {
                length += from.distanceTo(to);
            }
            return length;
        };
        QTRY_COMPARE_LT_WITH_TIMEOUT(qAbs(coloredLength() - expectedLength), expectedLength * 0.01, TestTimeout::mediumMs());

        const auto segments = _coloredSegments(level);
        for (const QVariant& place : _profile()->places()) {
            const QVariantMap placeMap = place.toMap();
            if (placeMap[QStringLiteral("hit")].toBool() != (level == TerrainClearance::Level::Hit)) {
                continue;
            }
            const QGeoCoordinate lowest = _profile()->at(placeMap[QStringLiteral("lowestDistance")].toDouble())[QStringLiteral("coordinate")].value<QGeoCoordinate>();
            QVERIFY2(std::ranges::any_of(segments,
                                         [&](const auto& segment) {
                                             const auto& [from, to] = segment;
                                             return (from.distanceTo(lowest) + lowest.distanceTo(to) - from.distanceTo(to)) < 0.1;
                                         }),
                     qPrintable(placeMap[QStringLiteral("location")].toString()));
        }
    }
}

void PlanTerrainStatusUITest::_flyViewChecksTheSameLegs_data()
{
    QTest::addColumn<QString>("vehicleType");
    QTest::addColumn<bool>("landingPattern");
    QTest::addColumn<QStringList>("expectedHits");

    QTest::newRow("multirotor") << QStringLiteral("multiRotor") << false << QStringList{QStringLiteral("to 4")};
    QTest::newRow("fixed wing") << QStringLiteral("fixedWing") << false << QStringList{QStringLiteral("to 4")};
    QTest::newRow("submarine") << QStringLiteral("sub") << false << QStringList();
    QTest::newRow("landing pattern") << QStringLiteral("fixedWing") << true << QStringList{QStringLiteral("to 4"), QStringLiteral("to 6"), QStringLiteral("to 7")};
}

void PlanTerrainStatusUITest::_flyViewChecksTheSameLegs()
{
    QFETCH(const QString, vehicleType);
    QFETCH(const bool, landingPattern);
    QFETCH(const QStringList, expectedHits);

    if (!apmFirmwareSupported()) {
        QSKIP("ArduPilot firmware support is not built");
    }
    // Its takeoff has no coordinate, so a fixed wing climbs on the leg to the first waypoint
    PlanPanelUI::setOfflineVehicle(QGCMAVLink::FirmwareClassArduPilot, landingPattern ? QGCMAVLink::VehicleClassFixedWing : QGCMAVLink::VehicleClassMultiRotor);
    QVERIFY_NO_FAILURE(_loadHillMission());

    // The hill is between waypoints 3 and 4, and on the way back. Home is a little lower than its terrain.
    MissionController* const controller = planView().missionController();
    QGeoCoordinate home = TerrainTest::hillRegion().center().atDistanceAndAzimuth(kLegLength * 1.8, 270);
    home.setAltitude(UnitTestTerrainData::heightAt(home) - 1);
    controller->setHomePosition(home);
    QVERIFY(controller->insertTakeoffItem(home, 1));
    if (landingPattern) {
        // The whole way from the last waypoint to the pattern is inside the hill, and shorter than what a landing may ignore
        const QGeoCoordinate hill = TerrainTest::hillRegion().center();
        QVERIFY(controller->insertSimpleMissionItem(hill.atDistanceAndAzimuth(6, 90), -1));
        auto* const landing = qobject_cast<LandingComplexItem*>(controller->insertLandItem(home, controller->visualItems()->count()));
        QVERIFY(landing);
        landing->setFinalApproachCoordinate(hill);
    } else {
        QVERIFY(controller->insertLandItem(home, controller->visualItems()->count()));
    }

    QQuickItem* const missionPath = findItem(_rootItem, QStringLiteral("geoMapMissionPath"));
    QVERIFY(missionPath);
    const auto setVehicleType = [&](const QString& type) { return missionPath->setProperty("vehicle", QVariantMap{{type, true}}); };
    const auto hits = [&] {
        QVariant collisions;
        QMetaObject::invokeMethod(missionPath, "_computeLegCollisions", Q_RETURN_ARG(QVariant, collisions));
        if (collisions.metaType() == QMetaType::fromType<QJSValue>()) {
            collisions = collisions.value<QJSValue>().toVariant();
        }
        const QVariantList points = missionPath->property("_routePoints").toList();
        QStringList found;
        for (qsizetype i = 0; i < collisions.toList().count(); i++) {
            if (collisions.toList()[i].toBool()) {
                const auto* const item = points[i].toMap()[QStringLiteral("item")].value<VisualMissionItem*>();
                found.append(item ? QStringLiteral("to %1").arg(item->sequenceNumber()) : QStringLiteral("return"));
            }
        }
        return found;
    };

    // The Fly View has no profile, and checks the legs against the terrain of the map, which is only loaded in view
    const PlanViewItems::GeoMap map = planView().geoMap();
    QVERIFY(map.camera);
    map.camera->setCenter(TerrainTest::hillRegion().center());
    map.camera->setDistance(kLegLength * 5);
    QVERIFY(missionPath->setProperty("terrainProfile", QVariant::fromValue(nullptr)));
    QVERIFY(setVehicleType(QStringLiteral("multiRotor")));
    QTRY_VERIFY2_WITH_TIMEOUT(hits().contains(QStringLiteral("to 4")), qPrintable(hits().join(QStringLiteral(", "))), TestTimeout::mediumMs());
    QVERIFY(setVehicleType(vehicleType));
    QTRY_COMPARE_WITH_TIMEOUT(hits().join(QStringLiteral(", ")), expectedHits.join(QStringLiteral(", ")), TestTimeout::mediumMs());
}

void PlanTerrainStatusUITest::_editsAreFollowed()
{
    QVERIFY_NO_FAILURE(_loadHillMission());

    const QGeoCoordinate hill = TerrainTest::hillRegion().center();
    auto* const second = planView().missionController()->visualItems()->value<SimpleMissionItem*>(2);
    auto* const third = planView().missionController()->visualItems()->value<SimpleMissionItem*>(3);
    QVERIFY(second && third);
    const auto marksHit = [&] { return (_headlineKinds() == QStringList{QStringLiteral("hit")}) && !_coloredSegments(TerrainClearance::Level::Hit).isEmpty(); };
    const auto marksNothing = [&] {
        return (_headlineKinds() == QStringList{QStringLiteral("clear")}) && _coloredSegments(TerrainClearance::Level::Hit).isEmpty() &&
            _coloredSegments(TerrainClearance::Level::Low).isEmpty();
    };
    const auto lowest = [&] { return _profile()->lowest()[QStringLiteral("lowest")].toDouble(); };
    QTRY_VERIFY_WITH_TIMEOUT(marksHit(), TestTimeout::mediumMs());

    second->altitude()->setRawValue(500);
    third->altitude()->setRawValue(500);
    QTRY_VERIFY_WITH_TIMEOUT(marksNothing(), TestTimeout::mediumMs());

    // Halfway down where it crosses the top of the hill
    third->altitude()->setRawValue(100);
    QTRY_VERIFY_WITH_TIMEOUT(marksHit(), TestTimeout::mediumMs());
    QCOMPARE_LT(lowest(), 300 - UnitTestTerrainData::HillRegion::radiusMts + 5);

    // Around the hill
    third->setCoordinate(hill.atDistanceAndAzimuth(1000, 180));
    QTRY_VERIFY_WITH_TIMEOUT(marksNothing(), TestTimeout::mediumMs());
}

void PlanTerrainStatusUITest::_sightKeepsTheTerrainWarningInBothViews()
{
    QVERIFY_NO_FAILURE(_loadHillMission());
    QGeoCoordinate home = TerrainTest::hillRegion().center().atDistanceAndAzimuth(kLegLength * 1.5, 270);
    home.setAltitude(UnitTestTerrainData::Flat10Region::amslElevation);
    planView().missionController()->setHomePosition(home);

    const auto warns = [this] { return _headlineKinds().contains(QStringLiteral("hit")) && !_coloredSegments(TerrainClearance::Level::Hit).isEmpty(); };
    QTRY_VERIFY_WITH_TIMEOUT(warns(), TestTimeout::longMs());
    const auto hit = _coloredSegments(TerrainClearance::Level::Hit);
    QQuickItem* const chart = findVisibleItem(_rootItem, kPanel);
    QVERIFY(chart);
    MissionSight* const sight = chart->property("missionSight").value<MissionSight*>();
    QVERIFY(sight);
    QVERIFY(clickButton(QStringLiteral("planView_sightButton")));
    QTRY_VERIFY_WITH_TIMEOUT(!sight->busy() && (sight->hiddenDistance() > 0), TestTimeout::longMs());

    Fact* const showProfile = SettingsManager::instance()->planViewSettings()->terrainStatusShowProfile();
    for (const bool altitudes : {true, false}) {
        showProfile->setRawValue(altitudes);
        QTRY_COMPARE_WITH_TIMEOUT(chart->property("showAltitudes").toBool(), altitudes, TestTimeout::mediumMs());
        QVERIFY(warns());
        QCOMPARE(_coloredSegments(TerrainClearance::Level::Hit), hit);
    }
    QVERIFY(clickButton(QStringLiteral("planView_sightButton")));
    QVERIFY(!sight->enabled());
    QVERIFY(warns());
    QCOMPARE(_coloredSegments(TerrainClearance::Level::Hit), hit);
}

void PlanTerrainStatusUITest::_roverHasNoClearance()
{
    QVERIFY_NO_FAILURE(_openMonumentValleyPlan(QStringLiteral("rover")));

    QVERIFY(findVisibleItem(_rootItem, kPanel));
    QCOMPARE(_headlineKinds(), QStringList());
    const QQuickItem* const viewBar = findItem(_rootItem, QStringLiteral("terrainStatus_viewBar"));
    QVERIFY(viewBar);
    QVERIFY(!viewBar->isVisible());
}

void PlanTerrainStatusUITest::_unitsAreFollowed()
{
    UnitsSettings* const units = SettingsManager::instance()->unitsSettings();
    units->horizontalDistanceUnits()->setRawValue(UnitsSettings::HorizontalDistanceUnitsMeters);
    units->verticalDistanceUnits()->setRawValue(UnitsSettings::VerticalDistanceUnitsMeters);
    QVERIFY_NO_FAILURE(_loadHillMission());

    const QQuickItem* const chart = findVisibleItem(_rootItem, kPanel);
    QVERIFY(chart);
    // The last value on each axis has the unit
    const auto axisUnits = [&] {
        static const QRegularExpression valueWithUnit(QStringLiteral("^-?[0-9.]+ ([a-z]+)$"));
        QStringList found;
        for (const QQuickItem* const axis : chart->parentItem()->childItems()) {
            for (const QQuickItem* const label : axis->childItems()) {
                const QRegularExpressionMatch match = valueWithUnit.match(label->property("text").toString());
                if (match.hasMatch()) {
                    found.append(match.captured(1));
                }
            }
        }
        found.sort();
        return found;
    };
    const auto depthInHeadline = [&] {
        static const QRegularExpression depth(QStringLiteral("([0-9]+ [a-z]+) below ground"));
        return depth.match(_headlineText(QStringLiteral("hit"))).captured(1);
    };
    QTRY_COMPARE_WITH_TIMEOUT(depthInHeadline(), QStringLiteral("260 m"), TestTimeout::mediumMs());
    QTRY_COMPARE_WITH_TIMEOUT(axisUnits(), (QStringList{QStringLiteral("km"), QStringLiteral("m")}), TestTimeout::mediumMs());

    units->horizontalDistanceUnits()->setRawValue(UnitsSettings::HorizontalDistanceUnitsFeet);
    units->verticalDistanceUnits()->setRawValue(UnitsSettings::VerticalDistanceUnitsFeet);
    QTRY_COMPARE_WITH_TIMEOUT(depthInHeadline(), QStringLiteral("853 ft"), TestTimeout::mediumMs());
    QTRY_COMPARE_WITH_TIMEOUT(axisUnits(), (QStringList{QStringLiteral("ft"), QStringLiteral("ft")}), TestTimeout::mediumMs());
}

void PlanTerrainStatusUITest::_missingTerrainIsNeverClear()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());
    // Room for both parts of the headline in full, also with a wider fallback font
    QVERIFY(setWindowWidth(1600));
    QVERIFY_NO_FAILURE(_setHomeAndOpenMission());

    // Terrain data ends at a latitude of 85 degrees
    MissionController* const controller = planView().missionController();
    const auto addWaypoint = [&](double latitude) {
        auto* const waypoint = qobject_cast<SimpleMissionItem*>(controller->insertSimpleMissionItem(QGeoCoordinate(latitude, 10), 1));
        QVERIFY(waypoint);
        waypoint->setAltitudeFrame(QGroundControlQmlGlobal::AltitudeFrameAbsolute);
        waypoint->altitude()->setRawValue(100);
    };
    QVERIFY_NO_FAILURE(addWaypoint(86.01));
    QVERIFY_NO_FAILURE(addWaypoint(86));
    QTRY_COMPARE_WITH_TIMEOUT(_headlineKinds(), QStringList{QStringLiteral("missing")}, TestTimeout::mediumMs());
    QCOMPARE(_headlineText(QStringLiteral("missing")), QStringLiteral("No terrain data"));
    QVERIFY(findVisibleItem(_rootItem, QStringLiteral("terrainStatus_noTerrain")));

    // What is known is high enough
    QVERIFY_NO_FAILURE(addWaypoint(84.9));
    QVERIFY_NO_FAILURE(addWaypoint(84.89));
    QTRY_COMPARE_WITH_TIMEOUT(_headlineKinds(), (QStringList{QStringLiteral("info"), QStringLiteral("missing")}), TestTimeout::mediumMs());
    QVERIFY(_headlineText(QStringLiteral("missing")).startsWith(QStringLiteral("Terrain missing for")));

    // In the long unit, as the axis
    Fact* const distanceUnits = SettingsManager::instance()->unitsSettings()->horizontalDistanceUnits();
    for (const auto& [units, name] : {std::pair(UnitsSettings::HorizontalDistanceUnitsFeet, " mi"), std::pair(UnitsSettings::HorizontalDistanceUnitsMeters, " km")}) {
        distanceUnits->setRawValue(units);
        QTRY_VERIFY_WITH_TIMEOUT(_headlineText(QStringLiteral("missing")).endsWith(QLatin1String(name)), TestTimeout::mediumMs());
    }
}

void PlanTerrainStatusUITest::_patternAreaKeepsItsColor_data()
{
    QTest::addColumn<QString>("itemName");
    QTest::addColumn<QString>("polygonProperty");
    QTest::addColumn<QString>("visualsName");

    QTest::newRow("survey") << QStringLiteral("Survey") << QStringLiteral("surveyAreaPolygon") << QStringLiteral("geoMapTransectStyleVisuals");
    QTest::newRow("structure scan") << QStringLiteral("Structure Scan") << QStringLiteral("structurePolygon") << QStringLiteral("geoMapStructureScanVisual");
}

void PlanTerrainStatusUITest::_patternAreaKeepsItsColor()
{
    QFETCH(const QString, itemName);
    QFETCH(const QString, polygonProperty);
    QFETCH(const QString, visualsName);

    QVERIFY_NO_FAILURE(_loadHillMission());

    const QGeoCoordinate hill = TerrainTest::hillRegion().center();
    const VisualMissionItem* const item = planView().missionController()->insertComplexMissionItem(itemName, hill, -1);
    QVERIFY(item);
    auto* const polygon = item->property(qPrintable(polygonProperty)).value<QGCMapPolygon*>();
    QVERIFY(polygon);
    PlanPanelUI::setSquareArea(polygon, hill, 200);
    QTRY_VERIFY_WITH_TIMEOUT(polygon->showAltColor(), TestTimeout::longMs());

    QQuickItem* const plan = findVisibleItem(_rootItem, QStringLiteral("mainView_plan"));
    QVERIFY(plan);
    // The asynchronous loader exposes the item before onLoaded binds Plan View's collision policy.
    QQuickItem* visuals = nullptr;
    QTRY_VERIFY_WITH_TIMEOUT((visuals = findItem(plan, visualsName)) && (visuals->property("areaShowsTerrainCollision") == QVariant(false)), TestTimeout::mediumMs());
    QGCPalette palette;
    QVERIFY(hasFillColor(visuals, palette.surveyPolygonInterior()));
    QVERIFY(!hasFillColor(visuals, palette.surveyPolygonTerrainCollision()));

    // As in the Fly View, which doesn't mark the stretches
    QVERIFY(visuals->setProperty("areaShowsTerrainCollision", true));
    QVERIFY(hasFillColor(visuals, palette.surveyPolygonTerrainCollision()));
}

void PlanTerrainStatusUITest::_glideSlopeKeepsItsColor()
{
    PlanPanelUI::setOfflineVehicle(QGCMAVLink::FirmwareClassPX4, QGCMAVLink::VehicleClassFixedWing);
    QVERIFY_NO_FAILURE(_loadHillMission());

    // The approach goes through the hill
    const QGeoCoordinate hill = TerrainTest::hillRegion().center();
    MissionController* const controller = planView().missionController();
    auto* const landing = qobject_cast<LandingComplexItem*>(controller->insertLandItem(hill.atDistanceAndAzimuth(kLegLength, 90), controller->visualItems()->count()));
    QVERIFY(landing);
    landing->setFinalApproachCoordinate(hill.atDistanceAndAzimuth(kLegLength, 270));
    QTRY_VERIFY_WITH_TIMEOUT(landing->property("terrainCollision").toBool(), TestTimeout::longMs());

    const QQuickItem* glideSlope = nullptr;
    QTRY_VERIFY_WITH_TIMEOUT((glideSlope = findItem(_rootItem, QStringLiteral("geoMapGlideSlope"))), TestTimeout::mediumMs());
    QGCPalette palette;
    QVERIFY(!hasFillColor(glideSlope, palette.mapTerrainClearanceHit()));

    // As in the Fly View, which doesn't mark the stretches
    QVERIFY(glideSlope->parentItem()->setProperty("areaShowsTerrainCollision", true));
    QVERIFY(hasFillColor(glideSlope, palette.mapTerrainClearanceHit()));
}

void PlanTerrainStatusUITest::_closedPanelWarns()
{
    QVERIFY_NO_FAILURE(_loadHillMission());

    SettingsManager::instance()->planViewSettings()->showMissionItemStatus()->setRawValue(false);
    const QString statsButton = QStringLiteral("planToolStrip_statsButton");
    QQuickItem* const button = findVisibleItem(_rootItem, statsButton);
    QVERIFY(button);
    const auto warns = [&] { return button->property("imageSource").toUrl().toString().contains(QStringLiteral("Yield")); };
    QVERIFY(warns());

    // High enough to clear the hill
    MissionController* const controller = planView().missionController();
    for (int i = 1; i < controller->visualItems()->count(); i++) {
        controller->visualItems()->value<SimpleMissionItem*>(i)->altitude()->setRawValue(500);
    }
    QVERIFY2(waitForCondition([&] { return !warns(); }, TestTimeout::mediumMs(), QStringLiteral("warning gone")), "The button still warns about a mission which is clear");

    QVERIFY(clickButton(statsButton));
    QVERIFY(findVisibleItem(_rootItem, kPanel));
}

void PlanTerrainStatusUITest::_waypointRowSelects()
{
    QVERIFY_NO_FAILURE(_loadHillMission());

    MissionController* const controller = planView().missionController();
    controller->setCurrentPlanViewSeqNum(1, true);
    // Nearer to waypoint 3, at two thirds of the way, than to any other
    QVERIFY(clickItemFraction(QStringLiteral("terrainStatus_waypointRow"), 0.6, 0.5));
    QTRY_COMPARE_WITH_TIMEOUT(controller->currentPlanViewSeqNum(), 3, TestTimeout::mediumMs());
}

void PlanTerrainStatusUITest::_zoomedChartFollowsTheSelection()
{
    QVERIFY_NO_FAILURE(_loadHillMission());

    MissionController* const controller = planView().missionController();
    controller->setCurrentPlanViewSeqNum(1, true);
    QQuickItem* const chart = findVisibleItem(_rootItem, kPanel);
    QVERIFY(chart);
    const auto viewBegin = [&] { return chart->property("viewBegin").toDouble(); };
    const auto viewEnd = [&] { return chart->property("viewEnd").toDouble(); };
    QVERIFY(!findItem(_rootItem, kFitButton)->isVisible());

    // At the left edge, which stays where it is
    const QPointF leftEdge = chart->mapToScene(QPointF(1, chart->height() / 2));
    for (int i = 0; i < 10; i++) {
        QTest::wheelEvent(_window, leftEdge, QPoint(0, 120));
    }
    QTRY_VERIFY_WITH_TIMEOUT(viewEnd() < kLegLength, TestTimeout::mediumMs());

    controller->setCurrentPlanViewSeqNum(3, true);
    QTRY_VERIFY_WITH_TIMEOUT((viewBegin() < kLegLength * 2) && (viewEnd() > kLegLength * 2), TestTimeout::mediumMs());

    QVERIFY(clickButton(kFitButton));
    QTRY_COMPARE_WITH_TIMEOUT(viewBegin(), 0., TestTimeout::mediumMs());
    QCOMPARE_GT(viewEnd(), kLegLength * 2.9);
}

void PlanTerrainStatusUITest::_dragScrollsTheZoomedChart()
{
    QVERIFY_NO_FAILURE(_loadHillMission());

    QQuickItem* const chart = findVisibleItem(_rootItem, kPanel);
    QVERIFY(chart);
    const PlanViewItems::GeoMap map = planView().geoMap();
    QVERIFY(map.camera);
    const QGeoCoordinate mapCenter = map.camera->center();
    const auto viewBegin = [&] { return chart->property("viewBegin").toDouble(); };
    const auto viewEnd = [&] { return chart->property("viewEnd").toDouble(); };
    const QPoint right = chart->mapToScene(QPointF(chart->width() * 0.75, chart->height() / 2)).toPoint();
    const QPoint left = chart->mapToScene(QPointF(chart->width() * 0.25, chart->height() / 2)).toPoint();

    // Nothing to scroll to with the whole mission in view
    dragMouse(right, left);
    QCOMPARE(viewBegin(), 0.);
    QCOMPARE_LT(map.camera->center().distanceTo(mapCenter), 1.);

    for (int i = 0; i < 5; i++) {
        QTest::wheelEvent(_window, chart->mapToScene(QPointF(1, chart->height() / 2)), QPoint(0, 120));
    }
    QTRY_VERIFY_WITH_TIMEOUT(viewEnd() < kLegLength * 2, TestTimeout::mediumMs());
    const double viewLength = viewEnd() - viewBegin();

    dragMouse(right, left);
    QCOMPARE_LT(map.camera->center().distanceTo(mapCenter), 1.);
    QCOMPARE_LT(qAbs(viewBegin() - (viewLength / 2)), viewLength * 0.05);
    QCOMPARE_LT(qAbs(viewEnd() - viewBegin() - viewLength), 1.);
}

void PlanTerrainStatusUITest::_cursorFollowsTheMouse()
{
    QVERIFY_NO_FAILURE(_loadHillMission());

    const QQuickItem* const chart = findVisibleItem(_rootItem, kPanel);
    QVERIFY(chart);
    const TerrainProfile* const profile = planView().missionController()->terrainProfile();
    const auto pointAt = [&](double fraction) { return chart->mapToScene(QPointF(chart->width() * fraction, chart->height() / 2)).toPoint(); };
    const auto cursorIsAt = [&](double fraction) {
        const QGeoCoordinate expected = profile->at(profile->totalDistance() * fraction)[QStringLiteral("coordinate")].value<QGeoCoordinate>();
        return _cursorOnMap().isValid() && (_cursorOnMap().distanceTo(expected) < profile->totalDistance() * 0.01);
    };

    for (const double fraction : {0.3, 0.5, 0.8}) {
        QTest::mouseMove(_window, pointAt(fraction));
        QTRY_VERIFY2_WITH_TIMEOUT(cursorIsAt(fraction), qPrintable(QString::number(fraction)), TestTimeout::shortMs());
    }

    // A click doesn't stop it
    QTest::mouseClick(_window, Qt::LeftButton, {}, pointAt(0.8));
    QTest::mouseMove(_window, pointAt(0.4));
    QTRY_VERIFY_WITH_TIMEOUT(cursorIsAt(0.4), TestTimeout::shortMs());

    QTest::mouseMove(_window, pointAt(0.4) - QPoint(0, 400));
    QTRY_VERIFY_WITH_TIMEOUT(!_cursorOnMap().isValid(), TestTimeout::shortMs());
}

void PlanTerrainStatusUITest::_clickOnTheChartSelects()
{
    QVERIFY_NO_FAILURE(_loadHillMission());

    MissionController* const controller = planView().missionController();
    controller->setCurrentPlanViewSeqNum(1, true);
    // Nearer to waypoint 3, at two thirds of the way, than to any other
    QVERIFY(clickItemFraction(kPanel, 0.6, 0.5));
    QTRY_COMPARE_WITH_TIMEOUT(controller->currentPlanViewSeqNum(), 3, TestTimeout::mediumMs());

    // A drag is no click, wherever it ends
    const QQuickItem* const chart = findVisibleItem(_rootItem, kPanel);
    QVERIFY(chart);
    dragMouse(chart->mapToScene(QPointF(chart->width() * 0.6, chart->height() / 2)).toPoint(), chart->mapToScene(QPointF(5, chart->height() / 2)).toPoint());
    QCOMPARE(controller->currentPlanViewSeqNum(), 3);
}

void PlanTerrainStatusUITest::_resizeLeavesTheMapAlone()
{
    QVERIFY_NO_FAILURE(_loadHillMission());

    const QQuickItem* const handle = findVisibleItem(_rootItem, QStringLiteral("terrainStatus_resizeHandle"));
    const QQuickItem* const chart = findVisibleItem(_rootItem, kPanel);
    QVERIFY(handle && chart);
    const PlanViewItems::GeoMap map = planView().geoMap();
    QVERIFY(map.camera);
    const QGeoCoordinate mapCenter = map.camera->center();
    const double height = chart->height();
    const QPoint start = handle->mapToScene(QPointF(handle->width() / 2, handle->height() / 2)).toPoint();

    dragMouse(start, start - QPoint(0, 80));
    QTRY_COMPARE_LT_WITH_TIMEOUT(qAbs(chart->height() - height - 80), 5., TestTimeout::mediumMs());
    QCOMPARE_LT(map.camera->center().distanceTo(mapCenter), 1.);
}

void PlanTerrainStatusUITest::_touchesLeaveTheMapAlone()
{
    QVERIFY_NO_FAILURE(_loadHillMission());

    MissionController* const controller = planView().missionController();
    controller->setCurrentPlanViewSeqNum(1, true);
    const QQuickItem* const chart = findVisibleItem(_rootItem, kPanel);
    QVERIFY(chart);
    const PlanViewItems::GeoMap map = planView().geoMap();
    QVERIFY(map.camera);
    const QGeoCoordinate mapCenter = map.camera->center();
    const double mapDistance = map.camera->distance();
    const auto viewLength = [&] { return chart->property("viewEnd").toDouble() - chart->property("viewBegin").toDouble(); };
    const double missionLength = viewLength();
    const auto pointAt = [&](double fraction) { return chart->mapToScene(QPointF(chart->width() * fraction, chart->height() / 2)).toPoint(); };
    QPointingDevice* const touchScreen = QTest::createTouchDevice();

    // One finger moves the cursor
    {
        QTest::QTouchEventSequence touch = QTest::touchEvent(_window, touchScreen, false);
        touch.press(0, pointAt(0.2)).commit();
        for (int i = 1; i <= 6; i++) {
            touch.move(0, pointAt(0.2 + (i * 0.05))).commit();
        }
        touch.release(0, pointAt(0.5)).commit();
    }
    const auto cursorIsAt = [&](double fraction) {
        const QGeoCoordinate expected = controller->terrainProfile()->at(missionLength * fraction)[QStringLiteral("coordinate")].value<QGeoCoordinate>();
        return _cursorOnMap().isValid() && (_cursorOnMap().distanceTo(expected) < missionLength * 0.02);
    };
    QTRY_VERIFY_WITH_TIMEOUT(cursorIsAt(0.5), TestTimeout::mediumMs());
    QCOMPARE(viewLength(), missionLength);
    QCOMPARE(controller->currentPlanViewSeqNum(), 1);

    // Straight down is a drag too, not a tap
    {
        QTest::QTouchEventSequence touch = QTest::touchEvent(_window, touchScreen, false);
        touch.press(0, pointAt(0.8)).commit();
        for (int i = 1; i <= 4; i++) {
            touch.move(0, pointAt(0.8) + QPoint(0, i * 10)).commit();
        }
        touch.release(0, pointAt(0.8) + QPoint(0, 40)).commit();
    }
    QTRY_VERIFY_WITH_TIMEOUT(cursorIsAt(0.8), TestTimeout::mediumMs());
    QCOMPARE(controller->currentPlanViewSeqNum(), 1);

    // Two fingers zoom and move the chart, also when one is above the other
    const auto moveFingers = [&](QPoint offset, QPoint firstStep, QPoint secondStep) {
        constexpr int kSteps = 25;
        const QPoint first = pointAt(0.5) - offset;
        const QPoint second = pointAt(0.5) + offset;
        QTest::QTouchEventSequence touch = QTest::touchEvent(_window, touchScreen, false);
        touch.press(0, first).commit();
        touch.stationary(0).press(1, second).commit();
        for (int i = 1; i <= kSteps; i++) {
            touch.move(0, first + (firstStep * i)).move(1, second + (secondStep * i)).commit();
        }
        touch.release(0, first + (firstStep * kSteps)).commit();
        touch.release(1, second + (secondStep * kSteps)).commit();
    };
    for (const QPoint direction : {QPoint(1, 0), QPoint(0, 1)}) {
        const double length = viewLength();
        moveFingers(direction * 20, direction * -1, direction);
        QTRY_COMPARE_LT_WITH_TIMEOUT(viewLength(), length * 0.6, TestTimeout::mediumMs());

        const double zoomedBegin = chart->property("viewBegin").toDouble();
        const double zoomedLength = viewLength();
        moveFingers(direction * 20, QPoint(-4, 0), QPoint(-4, 0));
        const double moved = zoomedLength * 100 / chart->width();
        QTRY_COMPARE_LT_WITH_TIMEOUT(qAbs(chart->property("viewBegin").toDouble() - zoomedBegin - moved), moved * 0.1, TestTimeout::mediumMs());
        QCOMPARE_LT(qAbs(viewLength() - zoomedLength), zoomedLength * 0.02);
        QCOMPARE(controller->currentPlanViewSeqNum(), 1);
    }

    QCOMPARE_LT(map.camera->center().distanceTo(mapCenter), 1.);
    QCOMPARE(map.camera->distance(), mapDistance);

    // A tap selects like a click. Only the leg from waypoint 2 to 3 is in view now
    QTest::touchEvent(_window, touchScreen).press(0, pointAt(0.8));
    QTest::touchEvent(_window, touchScreen).release(0, pointAt(0.8));
    QTRY_COMPARE_WITH_TIMEOUT(controller->currentPlanViewSeqNum(), 3, TestTimeout::mediumMs());
}
