#include "PlanGeoMapUITest.h"

#include <algorithm>
#include <cmath>
#include <functional>

#include <QtCore/QList>
#include <QtCore/QMetaObject>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QSharedPointer>
#include <QtCore/QVariant>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>
#include <QtCore/QtMath>
#include <QtCore/QtNumeric>
#include <QtGui/QColor>
#include <QtGui/QImage>
#include <QtPositioning/QGeoCoordinate>
#include <QtQml/QJSValue>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickItemGrabResult>
#include <QtQuick/QQuickWindow>
#include <QtQuickTest/quicktest.h>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "AppSettings.h"
#include "BaseClasses/TerrainTest.h"
#include "CameraSection.h"
#include "Fact.h"
#include "FlightPathGeometry.h"
#include "FlightPathSegment.h"
#include "GeoMapCamera.h"
#include "LandingComplexItem.h"
#include "MapPositionTracker.h"
#include "MissionController.h"
#include "MissionSight.h"
#include "MockLink.h"
#include "PlanMasterController.h"
#include "PlanViewSettings.h"
#include "QGCMAVLink.h"
#include "QGCMapCircle.h"
#include "QGroundControlQmlGlobal.h"
#include "QmlObjectListModel.h"
#include "RallyPoint.h"
#include "RallyPointController.h"
#include "SettingsManager.h"
#include "SimpleMissionItem.h"
#include "UnitsSettings.h"
#include "Vehicle.h"
#include "VisualMissionItem.h"

UT_REGISTER_TEST(PlanGeoMapUITest)

namespace {

using PlanPanelUI::enterInvalidValue;
using PlanPanelUI::findFactTextField;
using PlanPanelUI::findGeoMapItems;
using PlanPanelUI::itemWindowCenter;
using PlanPanelUI::kInspectorTitle;
using PlanPanelUI::kWaypointButton;
using PlanPanelUI::mapScreenPoint;
using PlanPanelUI::restoreValidValue;
using PlanPanelUI::setOfflineVehicle;

const char* kHomeMarker = "planView_homeMarker";
const char* kCircleRadiusHandle = "geoMapCircleRadiusHandle";
const char* kCircleRotationIndicator = "geoMapCircleRotationIndicator";
const char* kSightButton = "planView_sightButton";
const char* kSightObserverButton = "planView_sightObserverButton";
const char* kSightObserverPin = "planView_sightObserverPin";
const char* kSightPanel = "planView_sightPanel";
const char* kSightHiddenLabel = "planView_sightHiddenLabel";
const char* kSightHiddenRibbon = "planView_sightHiddenRibbon";
const char* kSightClimbLabel = "planView_sightClimbLabel";
const char* kSightMessageLabel = "planView_sightMessageLabel";
const char* kSightUncheckedLabel = "planView_sightUncheckedLabel";

// The home pin stands on its tip, under the marker of a takeoff from home: a point in its head, clear of that marker
constexpr qreal kHomeMarkerHeadFractionY = 0.25;

PlanViewSettings* planViewSettings()
{
    return SettingsManager::instance()->planViewSettings();
}

void addMarkerDragColumns()
{
    QTest::addColumn<QString>("marker");
    QTest::addColumn<bool>("dragCurrentItem");
    QTest::addColumn<QString>("tab");
    QTest::addColumn<int>("modifier");
    QTest::addColumn<bool>("vehicleHome");
}

QList<QQuickItem*> findGeoMapWaypointMarkers(QQuickItem* parent)
{
    return findGeoMapItems(parent, QStringLiteral("geoMapWaypointMarker"));
}

/// Text of the marker of \a item on the GeoMap \a map; empty while the marker is not loaded
QString geoMapMarkerLabelText(QQuickItem* map, const QObject* item)
{
    for (QQuickItem* const marker : findGeoMapWaypointMarkers(map)) {
        if (marker->property("item").value<QObject*>() == item) {
            const QObject* const label = marker->findChild<QObject*>(QStringLiteral("geoMapWaypointMarkerLabel"));
            return label ? label->property("text").toString() : QString();
        }
    }
    return QString();
}

/// A place given in meters from the middle of the hill of the test terrain, which is the upper half of a sphere
QGeoCoordinate nearHill(double east, double north)
{
    return UnitTestTerrainData::hillRegion.center().atDistanceAndAzimuth(north, 0).atDistanceAndAzimuth(east, 90);
}

/// A takeoff, a leg past the hill in full view of the home position, and a leg behind the hill. 5242 m, 100 m above home.
bool insertMissionBehindHill(MissionController* controller)
{
    const bool pastHill = controller->insertTakeoffItem(controller->plannedHomePosition(), 1) && controller->insertSimpleMissionItem(nearHill(-1060, 1500), 2);
    return pastHill && controller->insertSimpleMissionItem(nearHill(1000, 1500), 3);
}

/// Waits until the leg behind the hill is found to be hidden: 731 m on both sides of its middle, where the line to it from
/// the eyes of somebody at home touches the sphere. The checked points are 19 m apart, so either end can be off by that much.
bool waitForHiddenLeg(const MissionSight* sight)
{
    const auto isHidden = [sight] { return !sight->busy() && (qAbs(sight->hiddenDistance() - 1463.0) <= 40.0); };
    return UnitTest::waitForCondition(isHidden, TestTimeout::longMs(), QStringLiteral("leg behind the hill hidden"));
}

/// Raises the mission of insertMissionBehindHill() to so many meters below the altitude from which all of it is in sight
bool raiseMission(MissionController* controller, const MissionSight* sight, double belowSight)
{
    for (int i = 1; i <= 3; i++) {
        Fact* const altitude = controller->visualItems()->value<SimpleMissionItem*>(i)->altitude();
        altitude->setRawValue(altitude->rawValue().toDouble() + sight->climbNeeded() - belowSight);
    }
    const auto isRaised = [sight, belowSight] { return !sight->busy() && (qAbs(sight->climbNeeded() - qMax(0.0, belowSight)) < 0.4); };
    return UnitTest::waitForCondition(isRaised, TestTimeout::longMs(), QStringLiteral("mission raised"));
}

/// Waits until a terrain profile shows what is hidden, the magenta line and the shaded area, or does not. In other units
/// than those of the chart the area would be a third as wide.
bool verifyProfile(QQuickItem* profile, bool hiddenShown)
{
    const auto showsHidden = [profile, hiddenShown] {
        const QSharedPointer<QQuickItemGrabResult> result = profile->grabToImage();
        if (!result || !QSignalSpy(result.get(), &QQuickItemGrabResult::ready).wait(TestTimeout::shortMs())) {
            return false;
        }
        // The chart has a transparent background. Its fill and line have the same RGB but different opacity.
        const QImage image = result->image().convertToFormat(QImage::Format_ARGB32_Premultiplied);
        if (image.isNull()) {
            return false;
        }
        int linePixels = 0;
        int areaPixels = 0;
        for (int y = 0; y < image.height(); y++) {
            for (int x = 0; x < image.width(); x++) {
                const QRgb pixel = image.pixel(x, y);
                const int magenta = qMin(qRed(pixel), qBlue(pixel)) - qGreen(pixel);
                linePixels += (magenta >= 130) ? 1 : 0;
                areaPixels += ((magenta >= 30) && (magenta < 100)) ? 1 : 0;
            }
        }
        const double pixels = image.width() * image.height();
        return ((linePixels / pixels > 0.005) == hiddenShown) && ((areaPixels / pixels > 0.1) == hiddenShown);
    };
    return UnitTest::waitForCondition(showsHidden, TestTimeout::longMs(), QStringLiteral("hidden stretch in the profile: %1").arg(hiddenShown));
}

}  // namespace

void PlanGeoMapUITest::_testGeoMapMarkerClickSelectsItem_data()
{
    QTest::addColumn<int>("itemIndex");
    QTest::addColumn<bool>("arduCopter");
    QTest::addColumn<bool>("fixedWing");

    QTest::newRow("mission item") << 1 << false << false;
    QTest::newRow("home") << 0 << false << false;
    // An ArduCopter takeoff climbs over the launch position and has no coordinate of its own
    QTest::newRow("takeoff without a coordinate") << 1 << true << false;
    // A fixed wing takeoff is its climb out point, which starts away from the launch position
    QTest::newRow("fixed wing takeoff away from the launch position") << 1 << false << true;
}

void PlanGeoMapUITest::_testGeoMapMarkerClickSelectsItem()
{
    QFETCH(int, itemIndex);
    QFETCH(bool, arduCopter);
    QFETCH(bool, fixedWing);

    if (arduCopter && !apmFirmwareSupported()) {
        QSKIP("ArduPilot firmware support is not built");
    }
    if (arduCopter) {
        setOfflineVehicle(QGCMAVLink::FirmwareClassArduPilot, QGCMAVLink::VehicleClassMultiRotor);
    } else if (fixedWing) {
        setOfflineVehicle(QGCMAVLink::FirmwareClassPX4, QGCMAVLink::VehicleClassFixedWing);
    }

    QVERIFY_NO_FAILURE(_startPlanPanel());

    QVERIFY_NO_FAILURE(_buildMission(2));
    // Disarm the Waypoint tool so a marker click can only select
    QVERIFY2(clickButton(QLatin1String(kWaypointButton)), "Failed to disarm the Waypoint tool");

    MissionController* const controller = planView().missionController();
    QVERIFY(controller);
    const int itemCount = controller->visualItems()->count();
    VisualMissionItem* const target = controller->visualItems()->value<VisualMissionItem*>(itemIndex);
    QVERIFY(target);
    QVERIFY2(controller->currentPlanViewItem() != target, "The target item must start unselected");
    QCOMPARE(target->specifiesCoordinate(), !arduCopter);
    // Without a coordinate the item is shown where the vehicle launches from
    const QGeoCoordinate shownAt = arduCopter ? controller->plannedHomePosition() : target->coordinate();
    if (fixedWing) {
        QVERIFY2(shownAt.isValid(), "The takeoff has no climb out point");
        QCOMPARE_GT(shownAt.distanceTo(controller->plannedHomePosition()), 1.0);
    }

    if (itemIndex != 0) {
        // A marker shows the first letter of the item's abbreviation, or its sequence number when it has none
        QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
        QVERIFY(map);
        VisualMissionItem* const waypoint = controller->visualItems()->value<VisualMissionItem*>(itemCount - 1);
        QVERIFY(waitForCondition([&] { return !geoMapMarkerLabelText(map, waypoint).isEmpty(); }, TestTimeout::mediumMs(), QStringLiteral("markers")));
        QCOMPARE(geoMapMarkerLabelText(map, target), QStringLiteral("T"));
        QCOMPARE(geoMapMarkerLabelText(map, waypoint), QString::number(waypoint->sequenceNumber()));
    }

    if (itemIndex == 0) {
        QVERIFY2(clickItemFraction(QLatin1String(kHomeMarker), 0.5, kHomeMarkerHeadFractionY), "Failed to click the home marker");
    } else {
        QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
        QVERIFY(map);
        QVariant screenPoint;
        QVERIFY(QMetaObject::invokeMethod(map, "fromCoordinate", Q_RETURN_ARG(QVariant, screenPoint), Q_ARG(QVariant, QVariant::fromValue(shownAt)), Q_ARG(QVariant, false)));
        const QPointF point = screenPoint.toPointF();
        QVERIFY2(QRectF(QPointF(0, 0), map->size()).contains(point), "The target item is not on screen");
        QVERIFY2(clickItemFraction(QStringLiteral("planView_map"), point.x() / map->width(), point.y() / map->height()), "Failed to click the item marker");
    }

    QVERIFY2(waitForCondition([&] { return controller->currentPlanViewItem() == target; }, TestTimeout::mediumMs(), QStringLiteral("marker selects item")),
             "Clicking the item marker did not select the item");
    QCOMPARE(controller->visualItems()->count(), itemCount);
    verifyText(QString::fromLatin1(kInspectorTitle), target->commandName(), QStringLiteral("inspector title"));
}

// The marker of a waypoint the mission has a gimbal yaw at shows which way the gimbal points there
void PlanGeoMapUITest::_testGeoMapWaypointMarkerShowsMissionGimbalYaw()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());
    QVERIFY_NO_FAILURE(_buildMission(2));

    MissionController* const controller = planView().missionController();
    QVERIFY(controller);
    const auto [map, camera] = planView().geoMap();
    QVERIFY_NO_FAILURE();
    auto* const waypoint = controller->visualItems()->value<SimpleMissionItem*>(controller->visualItems()->count() - 1);
    QVERIFY(waypoint);

    const auto gimbalYawIndicator = [&]() -> QQuickItem* {
        for (QQuickItem* const marker : findGeoMapWaypointMarkers(map)) {
            if (marker->property("item").value<QObject*>() == waypoint) {
                return marker->findChild<QQuickItem*>(QStringLiteral("geoMapWaypointGimbalYaw"));
            }
        }
        return nullptr;
    };
    QVERIFY2(waitForCondition([&] { return gimbalYawIndicator() && isItemLoaded(gimbalYawIndicator()); }, TestTimeout::mediumMs(), QStringLiteral("marker loaded")),
             "The waypoint marker has no gimbal yaw indicator");
    QVERIFY(qIsNaN(waypoint->missionGimbalYaw()));
    QVERIFY2(!gimbalYawIndicator()->isVisible(), "A waypoint without a gimbal yaw shows one");

    constexpr double gimbalYaw = 90.0;
    waypoint->cameraSection()->setSpecifyGimbal(true);
    waypoint->cameraSection()->gimbalYaw()->setRawValue(gimbalYaw);
    QVERIFY2(waitForCondition([&] { return qFuzzyCompare(waypoint->missionGimbalYaw(), gimbalYaw); }, TestTimeout::mediumMs(), QStringLiteral("mission gimbal yaw")),
             "The mission has no gimbal yaw at the waypoint");
    QVERIFY2(waitForCondition([&] { return gimbalYawIndicator()->isVisible(); }, TestTimeout::mediumMs(), QStringLiteral("gimbal yaw shown")),
             "The waypoint marker does not show the gimbal yaw");

    // Relative to the vehicle's yaw there, and turned with the map
    const auto turnedTo = [&](double degrees) { return qAbs(std::remainder(gimbalYawIndicator()->rotation() - degrees, 360.0)) < 0.01; };
    const double bearing = waypoint->missionVehicleYaw() + gimbalYaw;
    QVERIFY2(
        turnedTo(bearing + camera->heading()), qPrintable(QStringLiteral("The gimbal yaw is drawn at %1 for a bearing of %2").arg(gimbalYawIndicator()->rotation()).arg(bearing)));
    const double headingBefore = camera->heading();
    camera->setHeading(headingBefore + 30.0);
    QVERIFY2(waitForCondition([&] { return turnedTo(bearing + camera->heading()); }, TestTimeout::mediumMs(), QStringLiteral("turned with the map")),
             "The gimbal yaw did not turn with the map");
    QVERIFY(!qFuzzyCompare(camera->heading() + 1, headingBefore + 1));
}

void PlanGeoMapUITest::_testGeoMapMarkerDragMovesOnlyTheCurrentItem_data()
{
    addMarkerDragColumns();

    QTest::newRow("current item moves") << QStringLiteral("item") << true << QStringLiteral("mission") << int(Qt::NoModifier) << false;
    QTest::newRow("other item pans the map") << QStringLiteral("item") << false << QStringLiteral("mission") << int(Qt::NoModifier) << false;
    QTest::newRow("current item off the mission layer pans the map") << QStringLiteral("item") << true << QStringLiteral("fence") << int(Qt::NoModifier) << false;
    QTest::newRow("shift drag of the current item orbits the map") << QStringLiteral("item") << true << QStringLiteral("mission") << int(Qt::ShiftModifier) << false;
    QTest::newRow("control drag of the current item looks around") << QStringLiteral("item") << true << QStringLiteral("mission") << int(Qt::ControlModifier) << false;
    // An ArduCopter takeoff climbs over the launch position and has no coordinate of its own
    QTest::newRow("selected takeoff without a coordinate moves the launch position")
        << QStringLiteral("launchTakeoff") << true << QStringLiteral("mission") << int(Qt::NoModifier) << false;
    QTest::newRow("vehicle-linked takeoff pans the map") << QStringLiteral("linkedTakeoff") << true << QStringLiteral("mission") << int(Qt::NoModifier) << true;
}

void PlanGeoMapUITest::_testGeoMapMarkerDragMovesOnlyTheCurrentItem()
{
    _dragMarker(/*homeMarker=*/false);
}

void PlanGeoMapUITest::_testGeoMapHomeMarkerDrag_data()
{
    addMarkerDragColumns();

    QTest::newRow("selected home moves") << QStringLiteral("home") << true << QStringLiteral("mission") << int(Qt::NoModifier) << false;
    QTest::newRow("unselected home pans the map") << QStringLiteral("home") << false << QStringLiteral("mission") << int(Qt::NoModifier) << false;
    // Home is placed on the Plan tab, where no item is selected on the map
    QTest::newRow("home on the plan layer moves") << QStringLiteral("home") << false << QStringLiteral("plan") << int(Qt::NoModifier) << false;
    // A fixed wing takeoff is its climb out point, away from the launch position that the home marker shows
    QTest::newRow("home moves while a takeoff away from it is selected")
        << QStringLiteral("homeAwayFromTakeoff") << true << QStringLiteral("mission") << int(Qt::NoModifier) << false;
    // The takeoff marker moves both
    QTest::newRow("home under the selected takeoff pans the map") << QStringLiteral("homeUnderTakeoff") << true << QStringLiteral("mission") << int(Qt::NoModifier) << false;
    QTest::newRow("vehicle home on plan layer pans the map") << QStringLiteral("home") << false << QStringLiteral("plan") << int(Qt::NoModifier) << true;
    QTest::newRow("vehicle home selected on mission layer pans the map") << QStringLiteral("home") << true << QStringLiteral("mission") << int(Qt::NoModifier) << true;
}

void PlanGeoMapUITest::_testGeoMapHomeMarkerDrag()
{
    _dragMarker(/*homeMarker=*/true);
}

void PlanGeoMapUITest::_dragMarker(bool homeMarker)
{
    QFETCH(QString, marker);
    QFETCH(bool, dragCurrentItem);
    QFETCH(QString, tab);
    QFETCH(int, modifier);
    QFETCH(bool, vehicleHome);
    const auto modifiers = Qt::KeyboardModifiers(modifier);
    const bool homeAwayFromTakeoff = marker == QStringLiteral("homeAwayFromTakeoff");
    const bool homeUnderTakeoff = marker == QStringLiteral("homeUnderTakeoff");
    // The home marker is dragged while the takeoff is the selected item
    const bool takeoffSelected = homeAwayFromTakeoff || homeUnderTakeoff;
    const bool launchTakeoff = marker == QStringLiteral("launchTakeoff");
    const bool linkedTakeoff = marker == QStringLiteral("linkedTakeoff");
    const bool homeOnPlanLayer = homeMarker && (tab == QStringLiteral("plan"));
    const bool expectMove = (homeOnPlanLayer || (dragCurrentItem && (tab == QStringLiteral("mission")))) && !modifiers && !homeUnderTakeoff && !vehicleHome;

    if (launchTakeoff && !apmFirmwareSupported()) {
        QSKIP("ArduPilot firmware support is not built");
    }
    if (launchTakeoff) {
        setOfflineVehicle(QGCMAVLink::FirmwareClassArduPilot, QGCMAVLink::VehicleClassMultiRotor);
    } else if (homeAwayFromTakeoff) {
        setOfflineVehicle(QGCMAVLink::FirmwareClassPX4, QGCMAVLink::VehicleClassFixedWing);
    }

    QVERIFY_NO_FAILURE(_startPlanPanel());

    QVERIFY_NO_FAILURE(_buildMission(2));
    // Disarm the Waypoint tool so a marker press can only select or drag
    QVERIFY2(clickButton(QLatin1String(kWaypointButton)), "Failed to disarm the Waypoint tool");
    if (tab != QStringLiteral("mission")) {
        QVERIFY2(planView().selectTab(tab), "Failed to open the tab");
    }

    MissionController* const controller = planView().missionController();
    QVERIFY(controller);
    const int itemCount = controller->visualItems()->count();
    VisualMissionItem* target = controller->currentPlanViewItem();
    if (homeMarker) {
        target = controller->visualItems()->value<VisualMissionItem*>(0);
    } else if (launchTakeoff || linkedTakeoff) {
        target = controller->visualItems()->value<VisualMissionItem*>(1);
    } else if (!dragCurrentItem) {
        target = controller->visualItems()->value<VisualMissionItem*>(itemCount - 2);
    }
    QVERIFY(target);
    VisualMissionItem* const takeoff = controller->visualItems()->value<VisualMissionItem*>(1);
    VisualMissionItem* const selected = takeoffSelected ? takeoff : target;
    if (dragCurrentItem) {
        controller->setCurrentPlanViewSeqNum(selected->sequenceNumber(), true /* force */);
    }
    VisualMissionItem* const current = controller->currentPlanViewItem();
    QCOMPARE(selected == current, dragCurrentItem);
    if (takeoffSelected) {
        QCOMPARE(takeoff->property("launchTakeoffAtSameLocation").toBool(), homeUnderTakeoff);
    }
    if (homeAwayFromTakeoff) {
        // Clear of the home marker, which the takeoff marker at its first climb out point stands over
        takeoff->setCoordinate(controller->plannedHomePosition().atDistanceAndAzimuth(400, 0));
    }
    QCOMPARE(target->specifiesCoordinate(), !launchTakeoff);
    // The home and takeoff altitudes follow the ground under the launch position
    const bool movesLaunchPosition = homeMarker || launchTakeoff;
    // Without a coordinate the item is shown where the vehicle launches from
    const auto markerCoordinate = [&] { return launchTakeoff ? controller->plannedHomePosition() : target->coordinate(); };

    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    const auto windowPoint = [map](const QGeoCoordinate& coordinate) { return map->mapToScene(mapScreenPoint(map, coordinate)).toPoint(); };

    // Request terrain before the debounce timer fires. Its answer would overwrite the altitude used to detect a reset during the drag.
    constexpr double homeAltitudeBefore = 123.0;
    auto* const homeItem = controller->visualItems()->value<VisualMissionItem*>(0);
    QVERIFY(homeItem);
    QVERIFY(QMetaObject::invokeMethod(homeItem, "_reallyUpdateTerrainAltitude"));
    QVERIFY(waitForCondition([&] { return !qIsNaN(homeItem->terrainAltitude()); }, TestTimeout::mediumMs(), QStringLiteral("terrain altitude of home")));
    auto* const homeAltitudeFact = homeItem->property("plannedHomePositionAltitude").value<Fact*>();
    QVERIFY(homeAltitudeFact);
    homeAltitudeFact->setRawValue(homeAltitudeBefore);
    QCOMPARE(controller->plannedHomePosition().altitude(), homeAltitudeBefore);

    Vehicle* const vehicle = planView().planMasterController()->managerVehicle();
    QVERIFY(vehicle);
    const auto underwayGuard = qScopeGuard([vehicle, vehicleHome] {
        if (vehicleHome) {
            vehicle->_setUnderway(false);
        }
    });
    if (vehicleHome) {
        QGeoCoordinate home = controller->plannedHomePosition();
        vehicle->_setHomePosition(home);
        vehicle->_setUnderway(true);
        QVERIFY(controller->homePositionFromVehicle());
    }

    if (!homeMarker) {
        QVERIFY_TRUE_WAIT(!geoMapMarkerLabelText(map, target).isEmpty(), TestTimeout::mediumMs());
    }
    const QGeoCoordinate before = markerCoordinate();
    const double altitudeBefore = target->property("amslEntryAlt").toDouble();
    const QPoint start = windowPoint(before);
    QVERIFY2(map->contains(map->mapFromScene(start)), "The marker is not on screen");
    const QPoint delta(-70, 50);
    // As after a save: only the drag can mark the plan as changed
    controller->setDirty(false);
    // The home altitude as the drag first moves home, before a terrain query for the new position can answer
    double homeAltitudeOnMove = qQNaN();
    bool homeMoved = false;
    const auto altitudeConnection = connect(controller, &MissionController::plannedHomePositionChanged, controller, [&] {
        if (!homeMoved) {
            homeMoved = true;
            homeAltitudeOnMove = controller->plannedHomePosition().altitude();
        }
    });
    const auto altitudeGuard = qScopeGuard([&] { disconnect(altitudeConnection); });
    QPoint press = start;
    if (homeMarker) {
        QQuickItem* const pin = findVisibleItem(_rootItem, QLatin1String(kHomeMarker));
        QVERIFY2(pin, "The home marker is not shown");
        press = pin->mapToScene(QPointF(pin->width() / 2, pin->height() * kHomeMarkerHeadFractionY)).toPoint();
    }

    dragMouse(press, press + delta, Qt::LeftButton, modifiers);

    if (expectMove) {
        QVERIFY2(waitForCondition([&] { return markerCoordinate().distanceTo(before) > 1.0; }, TestTimeout::mediumMs(), QStringLiteral("item moved")),
                 "Dragging the current item's marker did not move the item");
        // The marker follows the cursor from where it was grabbed, so the item moves as far as the cursor did, with
        // its altitude untouched
        const QPoint end = windowPoint(markerCoordinate());
        QVERIFY2(
            (end - (start + delta)).manhattanLength() <= 4,
            qPrintable(
                QStringLiteral("Item ended at %1,%2 instead of the drag distance away at %3,%4").arg(end.x()).arg(end.y()).arg(start.x() + delta.x()).arg(start.y() + delta.y())));
        if (!movesLaunchPosition) {
            QVERIFY(qFuzzyCompare(target->property("amslEntryAlt").toDouble(), altitudeBefore));
        }
        // A drag of the launch position only moves it horizontally: it keeps the home altitude
        if (movesLaunchPosition) {
            QVERIFY(homeMoved);
            QCOMPARE(homeAltitudeOnMove, homeAltitudeBefore);
        }
        QVERIFY2(controller->dirty(), "The drag did not mark the plan as changed");
        QCOMPARE(controller->currentPlanViewItem(), current);
    } else {
        // The press went to the map gesture: the map followed the cursor and the item stayed put
        if (!modifiers) {
            QVERIFY2(waitForCondition([&] { return (windowPoint(before) - start).manhattanLength() > 20; }, TestTimeout::mediumMs(), QStringLiteral("map panned")),
                     "Dragging another item's marker did not pan the map");
        }
        QVERIFY2(markerCoordinate().distanceTo(before) < 0.01, "Dragging a non-current marker moved its item");
        QVERIFY2(!controller->dirty(), "A drag that moved nothing marked the plan as changed");
    }
    QCOMPARE(controller->visualItems()->count(), itemCount);

    if (vehicleHome) {
        vehicle->_setUnderway(false);
        QVERIFY(!controller->homePositionFromVehicle());
        const QGeoCoordinate unlockedBefore = markerCoordinate();
        QPoint unlockedPress = windowPoint(unlockedBefore);
        if (homeMarker) {
            QQuickItem* const pin = findVisibleItem(_rootItem, QLatin1String(kHomeMarker));
            QVERIFY(pin);
            unlockedPress = pin->mapToScene(QPointF(pin->width() / 2, pin->height() * kHomeMarkerHeadFractionY)).toPoint();
        }
        dragMouse(unlockedPress, unlockedPress + delta, Qt::LeftButton);
        QVERIFY2(waitForCondition([&] { return markerCoordinate().distanceTo(unlockedBefore) > 1.0; }, TestTimeout::mediumMs(), QStringLiteral("unlocked item moved")),
                 "Home or takeoff remained locked after the vehicle stopped");
    }
}

void PlanGeoMapUITest::_testGeoMapLandingPatternDragMovesLandingAndTurnsApproach_data()
{
    QTest::addColumn<bool>("dragLandingPoint");
    QTest::addColumn<bool>("selected");

    QTest::newRow("landing point moves the pattern") << true << true;
    QTest::newRow("approach point turns about the landing point") << false << true;
    QTest::newRow("unselected pattern pans the map") << true << false;
}

void PlanGeoMapUITest::_testGeoMapLandingPatternDragMovesLandingAndTurnsApproach()
{
    QFETCH(bool, dragLandingPoint);
    QFETCH(bool, selected);

    QVERIFY_NO_FAILURE(_startPlanPanel());

    QVERIFY_NO_FAILURE(_buildMission(1));
    // Disarm the Waypoint tool so a marker press can only select or drag
    QVERIFY2(clickButton(QLatin1String(kWaypointButton)), "Failed to disarm the Waypoint tool");

    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    const QGeoCoordinate mapCenter = map->property("center").value<QGeoCoordinate>();

    MissionController* const controller = planView().missionController();
    QVERIFY(controller);
    const int itemCount = controller->visualItems()->count();
    auto* const pattern =
        qobject_cast<LandingComplexItem*>(controller->insertComplexMissionItem(QStringLiteral("Fixed Wing Landing"), mapCenter, itemCount, selected /* makeCurrentItem */));
    QVERIFY(pattern);
    QCOMPARE(pattern->isCurrentItem(), selected);
    pattern->setLandingCoordinate(mapCenter.atDistanceAndAzimuth(150, 135));
    QVERIFY(pattern->landingCoordSet());

    const auto windowPoint = [map](const QGeoCoordinate& coordinate) { return map->mapToScene(mapScreenPoint(map, coordinate)).toPoint(); };
    const auto approachDistance = [&] { return pattern->landingCoordinate().distanceTo(pattern->finalApproachCoordinate()); };
    const auto approachAzimuth = [&] { return pattern->landingCoordinate().azimuthTo(pattern->finalApproachCoordinate()); };
    const auto azimuthDifference = [](double first, double second) { return qAbs(std::remainder(first - second, 360.0)); };

    const QGeoCoordinate landingBefore = pattern->landingCoordinate();
    const QGeoCoordinate approachBefore = pattern->finalApproachCoordinate();
    const double distanceBefore = approachDistance();
    const double azimuthBefore = approachAzimuth();
    const QPoint start = windowPoint(dragLandingPoint ? landingBefore : approachBefore);
    QVERIFY2(map->contains(map->mapFromScene(start)), "The marker is not on screen");
    QVERIFY2(waitForCondition(
                 [&] {
                     const auto labels = findGeoMapItems(map, QStringLiteral("geoMapMissionLabel"));
                     return std::any_of(labels.cbegin(), labels.cend(), [&](QQuickItem* label) {
                         const QPointF center = label->mapToScene(QPointF(label->width() / 2, label->height() / 2));
                         return label->isVisible() && ((center.toPoint() - start).manhattanLength() <= 2) && isItemLoaded(label);
                     });
                 },
                 TestTimeout::mediumMs(), QStringLiteral("landing pattern marker")),
             "The landing pattern marker is not shown");
    // Across the approach direction, so that the approach point has to turn to follow
    const QPoint delta(-90, -60);
    // As after a save: only the drag can mark the plan as changed
    controller->setDirty(false);

    dragMouse(start, start + delta);

    if (!selected) {
        QVERIFY2(waitForCondition([&] { return (windowPoint(landingBefore) - start).manhattanLength() > 20; }, TestTimeout::mediumMs(), QStringLiteral("map panned")),
                 "Dragging the marker of an unselected landing pattern did not pan the map");
        QCOMPARE(pattern->landingCoordinate(), landingBefore);
        QCOMPARE(pattern->finalApproachCoordinate(), approachBefore);
        QVERIFY2(!controller->dirty(), "A drag that moved nothing marked the plan as changed");
        return;
    }

    if (dragLandingPoint) {
        // The whole pattern follows the landing point
        QVERIFY2(waitForCondition([&] { return (windowPoint(pattern->landingCoordinate()) - (start + delta)).manhattanLength() <= 4; }, TestTimeout::mediumMs(),
                                  QStringLiteral("landing point dragged")),
                 "Dragging the landing point did not move it under the cursor");
        QCOMPARE_LT(azimuthDifference(approachAzimuth(), azimuthBefore), 0.1);
    } else {
        // The approach point only turns about the landing point, towards the cursor
        QVariant cursor;
        QVERIFY(QMetaObject::invokeMethod(
            map, "toCoordinate", Q_RETURN_ARG(QVariant, cursor), Q_ARG(QVariant, QVariant::fromValue(map->mapFromScene(start + delta))), Q_ARG(QVariant, false)));
        const double cursorAzimuth = landingBefore.azimuthTo(cursor.value<QGeoCoordinate>());
        QCOMPARE_GT(azimuthDifference(cursorAzimuth, azimuthBefore), 5.0);
        QVERIFY2(waitForCondition([&] { return azimuthDifference(approachAzimuth(), cursorAzimuth) < 1.0; }, TestTimeout::mediumMs(), QStringLiteral("approach point turned")),
                 "Dragging the approach point did not turn it towards the cursor");
        QCOMPARE_LT(pattern->landingCoordinate().distanceTo(landingBefore), 0.01);
    }
    QCOMPARE_LT(qAbs(approachDistance() - distanceBefore), 0.5);
    QVERIFY2(controller->dirty(), "The drag did not mark the plan as changed");
    QCOMPARE(controller->visualItems()->count(), itemCount + 1);
}

void PlanGeoMapUITest::_testGeoMapLoiterCircleEditsTheSelectedItem()
{
    // Only a vehicle that flies forward circles a loiter point
    setOfflineVehicle(QGCMAVLink::FirmwareClassPX4, QGCMAVLink::VehicleClassFixedWing);

    QVERIFY_NO_FAILURE(_startPlanPanel());

    QVERIFY_NO_FAILURE(_buildMission(1));
    // Disarm the Waypoint tool so a press on the map adds nothing
    QVERIFY2(clickButton(QLatin1String(kWaypointButton)), "Failed to disarm the Waypoint tool");

    MissionController* const controller = planView().missionController();
    QVERIFY(controller);
    const int itemCount = controller->visualItems()->count();
    auto* const loiter = controller->visualItems()->value<SimpleMissionItem*>(itemCount - 1);
    QVERIFY(loiter);
    QCOMPARE(controller->currentPlanViewItem(), loiter);

    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    const auto visibleItem = [&](const QString& objectName) { return findVisibleItem(map, objectName, 0); };
    const QString radiusHandleName = QLatin1String(kCircleRadiusHandle);
    const QString rotationIndicatorName = QLatin1String(kCircleRotationIndicator);

    QVERIFY2(!visibleItem(rotationIndicatorName), "A waypoint must not show a loiter circle");

    // The item holds the direction as the sign of its radius: counter-clockwise, as a loaded plan can be
    constexpr double radiusBefore = 80.0;
    loiter->setCommand(MAV_CMD_NAV_LOITER_UNLIM);
    loiter->setRadius(-radiusBefore);
    QVERIFY(loiter->showLoiterRadius());
    QVERIFY2(waitForCondition([&] { return visibleItem(radiusHandleName) != nullptr; }, TestTimeout::mediumMs(), QStringLiteral("radius handle")),
             "The selected loiter item shows no radius handle");
    QQuickItem* const circleVisuals = visibleItem(QStringLiteral("geoMapWaypointLoiterCircle"));
    QVERIFY(circleVisuals);
    auto* const circle = qobject_cast<QGCMapCircle*>(circleVisuals->property("mapCircle").value<QObject*>());
    QVERIFY(circle);
    QCOMPARE(circle->radius()->rawValue().toDouble(), radiusBefore);
    QVERIFY2(!circle->clockwiseRotation(), "The circle of a negative radius is not drawn counter-clockwise");
    // A loiter item is marked by the first letter of its abbreviation
    QQuickItem* loiterMarker = nullptr;
    for (QQuickItem* const marker : findGeoMapWaypointMarkers(map)) {
        if (marker->property("item").value<QObject*>() == loiter) {
            loiterMarker = marker;
        }
    }
    QVERIFY(loiterMarker);
    QCOMPARE(geoMapMarkerLabelText(map, loiter), QStringLiteral("L"));
    controller->setDirty(false);

    // Drag the handle, which is drawn due east of the item, to where the handle of a larger circle is drawn
    constexpr double radiusAfter = 150.0;
    const QPoint start = itemWindowCenter(visibleItem(radiusHandleName));
    const QPoint end = map->mapToScene(mapScreenPoint(map, loiter->coordinate().atDistanceAndAzimuth(radiusAfter, 90))).toPoint();
    QVERIFY2(map->contains(map->mapFromScene(end)), "The larger circle is not on screen");
    QCOMPARE_GT(end.x() - start.x(), 10);
    // Ground distance of the two pixels the ends of a drag are rounded by
    const double tolerance = 2.0 * (radiusAfter - radiusBefore) / (end.x() - start.x());
    dragMouse(start, end);
    QVERIFY2(waitForCondition([&] { return qAbs(loiter->loiterRadius() + radiusAfter) < tolerance; }, TestTimeout::mediumMs(), QStringLiteral("radius dragged")),
             qPrintable(QStringLiteral("Dragging the radius handle left the radius at %1").arg(loiter->loiterRadius())));
    QVERIFY2(controller->dirty(), "The drag did not mark the plan as changed");

    // The drag kept the direction, which the arrow reverses
    const double draggedRadius = loiter->loiterRadius();
    QQuickItem* const arrow = visibleItem(rotationIndicatorName);
    QVERIFY2(arrow, "The loiter circle shows no direction arrow");
    QTest::mouseClick(_window, Qt::LeftButton, Qt::NoModifier, itemWindowCenter(arrow));
    QVERIFY2(waitForCondition([&] { return qFuzzyCompare(loiter->loiterRadius(), -draggedRadius); }, TestTimeout::mediumMs(), QStringLiteral("direction flipped")),
             "Clicking the direction arrow did not reverse the loiter direction");

    // A handle dragged onto the loiter point leaves a radius: none would lose the direction, which is its sign
    dragMouse(itemWindowCenter(visibleItem(radiusHandleName)), itemWindowCenter(loiterMarker));
    QVERIFY2(waitForCondition([&] { return loiter->loiterRadius() != -draggedRadius; }, TestTimeout::mediumMs(), QStringLiteral("radius dragged to the loiter point")),
             "Dragging the radius handle to the loiter point did not change the radius");
    QCOMPARE(loiter->loiterRadius(), 1.0);
    loiter->setRadius(-draggedRadius);

    // Another item selected: the circle stays, without its handle and with arrows that no longer take clicks
    controller->setCurrentPlanViewSeqNum(0, true /* force */);
    QVERIFY2(waitForCondition([&] { return !visibleItem(radiusHandleName); }, TestTimeout::mediumMs(), QStringLiteral("radius handle hidden")),
             "The radius handle of an unselected loiter item is still shown");
    QVERIFY2(visibleItem(rotationIndicatorName), "The loiter circle of an unselected item is not shown");
    QTest::mouseClick(_window, Qt::LeftButton, Qt::NoModifier, itemWindowCenter(arrow));
    QCOMPARE(loiter->loiterRadius(), -draggedRadius);
    QCOMPARE(controller->visualItems()->count(), itemCount);

    // Zoomed far out the takeoff marker stands for both items, and the circle stays
    map->setProperty("zoomLevel", 3.0);
    QVERIFY2(waitForCondition([&] { return loiterMarker->property("collapsed").toBool(); }, TestTimeout::mediumMs(), QStringLiteral("markers grouped")),
             "The loiter marker did not join the overlap group of the takeoff marker");
    QVERIFY2(visibleItem(QStringLiteral("geoMapWaypointLoiterCircle")), "The loiter circle is hidden with its collapsed marker");
}

void PlanGeoMapUITest::_testGeoMapLandingLoiterCircleEditsTheSelectedPattern()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());

    QVERIFY_NO_FAILURE(_buildMission(1));
    // Disarm the Waypoint tool so a press on the map adds nothing
    QVERIFY2(clickButton(QLatin1String(kWaypointButton)), "Failed to disarm the Waypoint tool");

    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    const QGeoCoordinate mapCenter = map->property("center").value<QGeoCoordinate>();

    MissionController* const controller = planView().missionController();
    QVERIFY(controller);
    const int itemCount = controller->visualItems()->count();
    auto* const pattern =
        qobject_cast<LandingComplexItem*>(controller->insertComplexMissionItem(QStringLiteral("Fixed Wing Landing"), mapCenter, itemCount, true /* makeCurrentItem */));
    QVERIFY(pattern);
    QVERIFY(pattern->isCurrentItem());
    constexpr double radiusBefore = 80.0;
    pattern->useLoiterToAlt()->setRawValue(true);
    pattern->loiterRadius()->setRawValue(radiusBefore);
    pattern->loiterClockwise()->setRawValue(true);
    pattern->setLandingCoordinate(mapCenter.atDistanceAndAzimuth(150, 135));
    QVERIFY(pattern->landingCoordSet());

    const auto visibleItem = [&](const QString& objectName) { return findVisibleItem(map, objectName, 0); };
    const QString radiusHandleName = QLatin1String(kCircleRadiusHandle);
    const QString rotationIndicatorName = QLatin1String(kCircleRotationIndicator);
    QQuickItem* const radiusHandle = findVisibleItem(map, radiusHandleName);
    QVERIFY2(radiusHandle, "The loiter circle of the selected landing pattern shows no radius handle");
    QVERIFY(waitForItemReady(radiusHandle, radiusHandleName));
    controller->setDirty(false);

    // A radius change keeps the point the glide slope starts at and moves the loiter point, so the handle is across
    // the circle from that point. Drag it to where the handle of a larger circle is drawn, and then off to the side:
    // the handle only moves along the diameter.
    constexpr double radiusAfter = 150.0;
    const QGeoCoordinate slopeStart = pattern->slopeStartCoordinate();
    const double diameterAzimuth = slopeStart.azimuthTo(pattern->finalApproachCoordinate());
    const auto windowPoint = [map](const QGeoCoordinate& coordinate) { return map->mapToScene(mapScreenPoint(map, coordinate)).toPoint(); };
    const QGeoCoordinate handleBefore = slopeStart.atDistanceAndAzimuth(2 * radiusBefore, diameterAzimuth);
    const QGeoCoordinate handleAfter = slopeStart.atDistanceAndAzimuth(2 * radiusAfter, diameterAzimuth);
    const QPoint start = itemWindowCenter(visibleItem(radiusHandleName));
    QVERIFY2((start - windowPoint(handleBefore)).manhattanLength() <= 4, "The radius handle is not across the circle from the start of the glide slope");
    const QPoint end = windowPoint(handleAfter.atDistanceAndAzimuth(60, diameterAzimuth + 90));
    QVERIFY2(map->contains(map->mapFromScene(end)), "The drag ends off screen");
    // Ground distance of the two pixels the ends of a drag are rounded by
    const QPoint handleTravel = windowPoint(handleAfter) - windowPoint(handleBefore);
    QCOMPARE_GT(handleTravel.manhattanLength(), 10);
    const double tolerance = 2.0 * (2 * (radiusAfter - radiusBefore)) / std::hypot(handleTravel.x(), handleTravel.y());
    dragMouse(start, end);
    QVERIFY2(
        waitForCondition([&] { return qAbs(pattern->loiterRadius()->rawValue().toDouble() - radiusAfter) < tolerance; }, TestTimeout::mediumMs(), QStringLiteral("radius dragged")),
        qPrintable(QStringLiteral("Dragging the radius handle left the radius at %1").arg(pattern->loiterRadius()->rawValue().toDouble())));
    QCOMPARE_LT(pattern->slopeStartCoordinate().distanceTo(slopeStart), 0.01);
    QVERIFY2((itemWindowCenter(visibleItem(radiusHandleName)) - windowPoint(handleAfter)).manhattanLength() <= 4,
             "The radius handle did not stay on the diameter through the start of the glide slope");
    QVERIFY2(controller->dirty(), "The drag did not mark the plan as changed");

    // A handle dragged past the start of the glide slope stops at the smallest radius the pattern allows
    const double minimumRadius = pattern->loiterRadius()->rawMin().toDouble();
    QCOMPARE_GT(minimumRadius, 0.0);
    const QPoint pastSlopeStart = windowPoint(slopeStart.atDistanceAndAzimuth(100, diameterAzimuth + 180));
    QVERIFY2(map->contains(map->mapFromScene(pastSlopeStart)), "The drag ends off screen");
    dragMouse(itemWindowCenter(visibleItem(radiusHandleName)), pastSlopeStart);
    QVERIFY2(waitForCondition([&] { return pattern->loiterRadius()->rawValue().toDouble() < radiusBefore; }, TestTimeout::mediumMs(),
                              QStringLiteral("radius dragged past the glide slope start")),
             "Dragging the radius handle past the start of the glide slope did not shrink the circle");
    QCOMPARE(pattern->loiterRadius()->rawValue().toDouble(), minimumRadius);
    pattern->loiterRadius()->setRawValue(radiusAfter);

    QQuickItem* const arrow = visibleItem(rotationIndicatorName);
    QVERIFY2(arrow, "The loiter circle shows no direction arrow");
    QTest::mouseClick(_window, Qt::LeftButton, Qt::NoModifier, itemWindowCenter(arrow));
    QVERIFY2(waitForCondition([&] { return !pattern->loiterClockwise()->rawValue().toBool(); }, TestTimeout::mediumMs(), QStringLiteral("direction flipped")),
             "Clicking the direction arrow did not reverse the loiter direction");

    // Another item selected: the circle stays, without its handle and with arrows that no longer take clicks
    const double draggedRadius = pattern->loiterRadius()->rawValue().toDouble();
    controller->setCurrentPlanViewSeqNum(0, true /* force */);
    QVERIFY2(waitForCondition([&] { return !visibleItem(radiusHandleName); }, TestTimeout::mediumMs(), QStringLiteral("radius handle hidden")),
             "The radius handle of an unselected landing pattern is still shown");
    QVERIFY2(visibleItem(rotationIndicatorName), "The loiter circle of an unselected landing pattern is not shown");
    QTest::mouseClick(_window, Qt::LeftButton, Qt::NoModifier, itemWindowCenter(arrow));
    QVERIFY(!pattern->loiterClockwise()->rawValue().toBool());
    QCOMPARE(pattern->loiterRadius()->rawValue().toDouble(), draggedRadius);

    // Without a loiter the pattern has no circle
    pattern->useLoiterToAlt()->setRawValue(false);
    QVERIFY2(waitForCondition([&] { return !visibleItem(rotationIndicatorName); }, TestTimeout::mediumMs(), QStringLiteral("circle hidden")),
             "A landing pattern without a loiter still shows a loiter circle");
}

void PlanGeoMapUITest::_testSplitIndicatorInsertsWaypointOnTheCurrentLeg_data()
{
    QTest::addColumn<bool>("invalidEditorValue");
    QTest::addColumn<bool>("steepLegIn3D");

    QTest::newRow("level leg") << false << false;
    // Inserting switches the item being edited, which an invalid value in its editor blocks
    QTest::newRow("invalid value in the editor") << true << false;
    // A climb has no length on the ground, but is long on screen in a tilted view
    QTest::newRow("steep leg in 3D") << false << true;
}

void PlanGeoMapUITest::_testSplitIndicatorInsertsWaypointOnTheCurrentLeg()
{
    QFETCH(bool, invalidEditorValue);
    QFETCH(bool, steepLegIn3D);

    QVERIFY_NO_FAILURE(_startPlanPanel());

    QVERIFY_NO_FAILURE(_buildMission(2));
    // Disarm the Waypoint tool so that only the split indicator can insert an item
    QVERIFY2(clickButton(QLatin1String(kWaypointButton)), "Failed to disarm the Waypoint tool");

    MissionController* const controller = planView().missionController();
    QVERIFY(controller);
    const int itemCount = controller->visualItems()->count();
    VisualMissionItem* const current = controller->currentPlanViewItem();
    QCOMPARE(current, controller->visualItems()->value<VisualMissionItem*>(itemCount - 1));
    const auto* const segment = controller->property("splitSegment").value<FlightPathSegment*>();
    QVERIFY2(segment, "The leg arriving at the current item is not the split segment");
    const QGeoCoordinate midpoint = segment->midpoint();
    QVERIFY(midpoint.isValid());

    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    const QString indicatorName = QStringLiteral("geoMapMissionSplitIndicator");
    QVERIFY2(waitForCondition(
                 [&] {
                     const auto indicators = findGeoMapItems(map, indicatorName);
                     return !indicators.isEmpty() && indicators.first()->isVisible();
                 },
                 TestTimeout::mediumMs(), QStringLiteral("split indicator shown")),
             "The split indicator is not shown on the current leg");

    QQuickItem* const indicator = findGeoMapItems(map, indicatorName).first();
    const QGeoCoordinate shownAt = indicator->property("coordinate").value<QGeoCoordinate>();
    QVERIFY2(shownAt.distanceTo(midpoint) < 1.0, "The split indicator is not in the middle of the leg");
    if (steepLegIn3D) {
        const auto indicatorVisible = [&] { return findGeoMapItems(map, indicatorName).first()->isVisible(); };
        // The current item climbs 400 m straight up from the previous one: the leg is a point on a top-down map
        auto* const previous = controller->visualItems()->value<SimpleMissionItem*>(itemCount - 2);
        auto* const climbTo = qobject_cast<SimpleMissionItem*>(current);
        QVERIFY(previous && climbTo);
        climbTo->altitude()->setRawValue(previous->altitude()->rawValue().toDouble() + 400.0);
        climbTo->setCoordinate(previous->coordinate());
        QVERIFY2(waitForCondition([&] { return !indicatorVisible(); }, TestTimeout::mediumMs(), QStringLiteral("split indicator hidden")),
                 "The split indicator shows on a leg with no length on screen");

        auto* const camera = map->findChild<GeoMapCamera*>(QStringLiteral("geoMapCamera"));
        QVERIFY2(camera, "GeoMapCamera not found");
        QVERIFY_NO_FAILURE(_switchTo3D(map, camera));
        QVERIFY2(waitForCondition(indicatorVisible, TestTimeout::mediumMs(), QStringLiteral("split indicator shown in 3D")),
                 "The split indicator is not shown on a climb that is long on screen in 3D");

        // Halfway up the climb, clear of the markers at its two ends
        const auto* const climb = controller->property("splitSegment").value<FlightPathSegment*>();
        QVERIFY(climb);
        QVERIFY(qAbs(climb->coord2AMSLAlt() - climb->coord1AMSLAlt() - 400.0) < 0.01);
        const double shownAltitude = findGeoMapItems(map, indicatorName).first()->property("coordinate").value<QGeoCoordinate>().altitude();
        QVERIFY2(
            qAbs(shownAltitude - (climb->coord1AMSLAlt() + 200.0)) < 0.01,
            qPrintable(QStringLiteral("The split indicator is at %1 m on a climb from %2 m to %3 m").arg(shownAltitude).arg(climb->coord1AMSLAlt()).arg(climb->coord2AMSLAlt())));
        return;
    }
    if (invalidEditorValue) {
        QQuickItem* editorField = nullptr;
        QVERIFY2(waitForCondition(
                     [&] {
                         editorField = findFactTextField(findVisibleItem(_rootItem, QStringLiteral("planPanel_inspectorEditor"), 0));
                         return editorField != nullptr;
                     },
                     TestTimeout::mediumMs(), QStringLiteral("editor field")),
                 "The item editor shows no Fact text field");
        const QVariant validValue = editorField->property("fact").value<QObject*>()->property("valueString");
        QVERIFY2(enterInvalidValue(editorField), "Non-numeric value was accepted");
        QVERIFY2(clickButton(indicatorName), "Failed to click the split indicator");
        QCOMPARE(controller->visualItems()->count(), itemCount);
        QCOMPARE(controller->currentPlanViewItem(), current);
        QVERIFY(restoreValidValue(editorField, validValue));
        return;
    }
    QVERIFY2(clickButton(indicatorName), "Failed to click the split indicator");

    QVERIFY2(waitForCondition([&] { return controller->visualItems()->count() == itemCount + 1; }, TestTimeout::mediumMs(), QStringLiteral("waypoint inserted")),
             "Clicking the split indicator did not insert a waypoint");
    // The new waypoint is in the middle of the leg, before the item the leg arrived at, and is the one being edited
    VisualMissionItem* const inserted = controller->visualItems()->value<VisualMissionItem*>(itemCount - 1);
    QVERIFY(inserted);
    QCOMPARE(controller->visualItems()->value<VisualMissionItem*>(itemCount), current);
    QVERIFY2(
        inserted->coordinate().distanceTo(midpoint) < 1.0, qPrintable(QStringLiteral("Inserted %1 m from the middle of the leg").arg(inserted->coordinate().distanceTo(midpoint))));
    QCOMPARE(controller->currentPlanViewItem(), inserted);
}

void PlanGeoMapUITest::_testGeoMapTerrainRelativeDragKeepsTheMarkerUnderTheCursor_data()
{
    QTest::addColumn<bool>("rallyPoint");

    QTest::newRow("waypoint") << false;
    QTest::newRow("ardupilot terrain rally point") << true;
}

void PlanGeoMapUITest::_testGeoMapTerrainRelativeDragKeepsTheMarkerUnderTheCursor()
{
    QFETCH(bool, rallyPoint);

    if (rallyPoint && !apmFirmwareSupported()) {
        QSKIP("ArduPilot firmware support is not built");
    }
    Fact* const firmwareFact = SettingsManager::instance()->appSettings()->offlineEditingFirmwareClass();

    // A terrain-relative marker stands at its height above the terrain, which changes as it is dragged
    QQuickItem* map = nullptr;
    VisualMissionItem* waypoint = nullptr;
    std::function<QGeoCoordinate()> targetCoordinate;
    std::function<QQuickItem*()> findMarker;
    if (rallyPoint) {
        firmwareFact->setRawValue(QGCMAVLink::FirmwareClassArduPilot);
        QQuickItem* rallyMarker = nullptr;
        QVERIFY_NO_FAILURE(_addGeoMapRallyPoint(rallyMarker));
        auto* const point = qobject_cast<RallyPoint*>(planView().planMasterController()->rallyPointController()->points()->get(0));
        QVERIFY(point);
        point->setAltitudeFrame(QGroundControlQmlGlobal::AltitudeFrameTerrain);
        point->altitude()->setRawValue(50.0);
        targetCoordinate = [point] { return point->coordinate(); };
        findMarker = [rallyMarker] { return rallyMarker; };
    } else {
        QVERIFY_NO_FAILURE(_startPlanPanel());
        MissionController* const controller = planView().missionController();
        QVERIFY(controller);
        controller->setGlobalAltitudeFrame(QGroundControlQmlGlobal::AltitudeFrameCalcAboveTerrain);
        QVERIFY_NO_FAILURE(_buildMission(2));
        // Disarm the Waypoint tool so a marker press can only select or drag
        QVERIFY2(clickButton(QLatin1String(kWaypointButton)), "Failed to disarm the Waypoint tool");
        VisualMissionItem* const target = controller->currentPlanViewItem();
        QVERIFY(target);
        waypoint = target;
        targetCoordinate = [target] { return target->coordinate(); };
        findMarker = [&map, target]() -> QQuickItem* {
            for (QQuickItem* const marker : findGeoMapWaypointMarkers(map)) {
                if (marker->property("item").value<QObject*>() == target) {
                    return marker;
                }
            }
            return nullptr;
        };
    }

    map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    auto* const camera = map->findChild<GeoMapCamera*>(QStringLiteral("geoMapCamera"));
    QVERIFY2(camera, "GeoMapCamera not found");

    // Tilted, close up and on terrain that rises 200 m, around the marker being dragged
    QObject* const surfaceModel = map->property("surfaceModel").value<QObject*>();
    QVERIFY(surfaceModel);
    QVERIFY(surfaceModel->setProperty("debugHills", true));
    QVERIFY(map->setProperty("zoomLevel", 17.0));
    QVERIFY(map->setProperty("center", QVariant::fromValue(targetCoordinate())));
    QVERIFY_NO_FAILURE(_switchTo3D(map, camera));

    const auto markerPoint = [&]() {
        QQuickItem* const marker = findMarker();
        return marker ? marker->mapToScene(QPointF(marker->width() / 2, marker->height() / 2)).toPoint() : QPoint(-1, -1);
    };
    // The rebuilt surface takes a moment to be there for the pick to find
    QVERIFY2(waitForCondition(
                 [&] {
                     const QPoint point = markerPoint();
                     return map->contains(map->mapFromScene(point));
                 },
                 TestTimeout::mediumMs(), QStringLiteral("marker on screen")),
             "The marker is not on screen");

    const QGeoCoordinate before = targetCoordinate();
    const QPoint start = markerPoint();
    const QPoint delta(-160, 110);
    QTest::mousePress(_window, Qt::LeftButton, Qt::NoModifier, start);
    // One big step, so the marker's new height has to come from the pick and not from following the cursor
    QTest::mouseMove(_window, start + delta);
    QTest::mouseRelease(_window, Qt::LeftButton, Qt::NoModifier, start + delta);

    QVERIFY2(waitForCondition([&] { return targetCoordinate().distanceTo(before) > 1.0; }, TestTimeout::mediumMs(), QStringLiteral("marker moved")),
             "Dragging the current marker did not move it");
    // Half a second after it moves, a waypoint asks QGC's terrain query for its altitude. The unit test terrain
    // answering it has no debug hills and would take the marker off them, so that answer is dropped: the marker
    // is checked where the drag left it, at its height above the hills. The marker is usually there before an
    // answer arrives, so the slot is looked up first: the invoke alone would rarely notice that it is gone
    QVERIFY2(!waypoint || waypoint->metaObject()->indexOfSlot("_terrainHeightsReceived(TerrainHeights)") != -1,
             "VisualMissionItem has no _terrainHeightsReceived(TerrainHeights) slot to drop the terrain answer");
    QPoint end;
    bool terrainAnswerDropped = true;
    const auto markerUnderCursor = [&] {
        if (waypoint && !qIsNaN(waypoint->amslEntryAlt())) {
            terrainAnswerDropped = QMetaObject::invokeMethod(waypoint, "_terrainHeightsReceived", Q_ARG(TerrainHeights, TerrainHeights()));
        }
        end = markerPoint();
        // A failed invoke ends the wait: it is reported below
        return !terrainAnswerDropped || (end - (start + delta)).manhattanLength() <= 6;
    };
    QVERIFY2(
        waitForCondition(markerUnderCursor, TestTimeout::mediumMs(), QStringLiteral("marker under the cursor")),
        qPrintable(QStringLiteral("Marker ended at %1,%2 instead of under the cursor at %3,%4").arg(end.x()).arg(end.y()).arg(start.x() + delta.x()).arg(start.y() + delta.y())));
    QVERIFY2(terrainAnswerDropped, "VisualMissionItem::_terrainHeightsReceived(TerrainHeights) could not be invoked");
}

void PlanGeoMapUITest::_testGeoMapMarkerShowsWhileTerrainAltitudePending()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());

    MissionController* const controller = planView().missionController();
    QVERIFY(controller);
    // Calculated above terrain altitudes have no AMSL altitude until a terrain query answers
    controller->setGlobalAltitudeFrame(QGroundControlQmlGlobal::AltitudeFrameCalcAboveTerrain);
    QVERIFY_NO_FAILURE(_buildMission(2));

    VisualMissionItem* const waypoint = controller->visualItems()->value<VisualMissionItem*>(controller->visualItems()->count() - 1);
    QVERIFY(waypoint);
    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);

    const std::function<QQuickItem*(QQuickItem*)> findMarker = [&](QQuickItem* parent) -> QQuickItem* {
        const auto children = parent->childItems();
        for (QQuickItem* const child : children) {
            if (child->objectName() == QStringLiteral("geoMapWaypointMarker") && child->property("item").value<QObject*>() == waypoint) {
                return child;
            }
            if (QQuickItem* const found = findMarker(child)) {
                return found;
            }
        }
        return nullptr;
    };
    QQuickItem* marker = nullptr;
    QVERIFY2(waitForCondition([&] { return (marker = findMarker(map)) != nullptr; }, TestTimeout::mediumMs(), QStringLiteral("waypoint marker created")),
             "No marker was created for the waypoint");

    // The direction arrows show once every altitude of their segment is known, and not while one is pending
    const auto arrowsVisible = [&](bool visible) {
        const auto arrows = findGeoMapItems(map, QStringLiteral("geoMapDirectionArrow"));
        return !arrows.isEmpty() && std::all_of(arrows.cbegin(), arrows.cend(), [&](QQuickItem* arrow) { return arrow->isVisible() == visible; });
    };
    QVERIFY2(waitForCondition([&] { return !qIsNaN(waypoint->property("amslEntryAlt").toDouble()) && arrowsVisible(true); }, TestTimeout::longMs(),
                              QStringLiteral("direction arrows with known altitudes")),
             "The direction arrows are not shown once the terrain altitudes are known");

    // Back to waiting on the terrain query
    QVERIFY(QMetaObject::invokeMethod(waypoint, "_terrainHeightsReceived", Q_ARG(TerrainHeights, TerrainHeights())));
    QVERIFY2(qIsNaN(waypoint->property("amslEntryAlt").toDouble()), "The waypoint must be waiting on terrain data");
    QVERIFY2(waitForCondition([&] { return arrowsVisible(false); }, TestTimeout::mediumMs(), QStringLiteral("direction arrows hidden")),
             "The direction arrows are not hidden while a terrain altitude is pending");

    // Without an altitude the marker would sit at sea level, below the terrain surface, until the query answers
    QObject* const surfaceModel = marker->property("surfaceModel").value<QObject*>();
    QVERIFY(surfaceModel);
    const auto markerStandsOnTerrain = [&] {
        const QGeoCoordinate coordinate = marker->property("coordinate").value<QGeoCoordinate>();
        if (qIsNaN(coordinate.altitude())) {
            return false;
        }
        double terrainHeight = qQNaN();
        const bool queried = QMetaObject::invokeMethod(surfaceModel, "terrainHeightAt", Q_RETURN_ARG(double, terrainHeight), Q_ARG(QGeoCoordinate, coordinate));
        return queried && (coordinate.altitude() - terrainHeight) >= 1.0;
    };
    QVERIFY2(markerStandsOnTerrain(), "The waypoint marker is not drawn on the terrain while its altitude is pending");

    // Terrain tiles that arrive while the query is still pending lift the marker and the route with the terrain
    QVERIFY(surfaceModel->setProperty("debugHills", true));
    const QGeoCoordinate waypointCoordinate = waypoint->coordinate();
    const auto terrainHeightAt = [&](const QGeoCoordinate& coordinate) {
        double terrainHeight = qQNaN();
        QMetaObject::invokeMethod(surfaceModel, "terrainHeightAt", Q_RETURN_ARG(double, terrainHeight), Q_ARG(QGeoCoordinate, coordinate));
        return terrainHeight;
    };
    QVERIFY2(waitForCondition([&] { return terrainHeightAt(waypointCoordinate) >= 5.0; }, TestTimeout::mediumMs(), QStringLiteral("hills under the waypoint")),
             "The debug hills did not raise the terrain under the waypoint");
    const double heightAboveTerrain = qvariant_cast<Fact*>(waypoint->property("altitude"))->rawValue().toDouble();
    const auto standsAboveTerrain = [&](const QGeoCoordinate& coordinate, double bias) {
        return qAbs(coordinate.altitude() + bias - terrainHeightAt(coordinate) - heightAboveTerrain) < 0.5;
    };
    QVERIFY2(waitForCondition([&] { return standsAboveTerrain(marker->property("coordinate").value<QGeoCoordinate>(), 0); }, TestTimeout::mediumMs(),
                              QStringLiteral("marker follows the terrain")),
             "The waypoint marker did not follow the terrain that arrived while its altitude is pending");

    QQuickItem* const missionPath = findVisibleItem(_rootItem, QStringLiteral("geoMapMissionPath"));
    QVERIFY(missionPath);
    const auto routeFollowsTerrain = [&] {
        const QVariantList points = missionPath->property("_routePoints").toList();
        const double bias = missionPath->property("homeTerrainBias").toDouble();
        for (const QVariant& point : points) {
            const QVariantMap pointMap = point.toMap();
            const QGeoCoordinate coordinate = pointMap.value(QStringLiteral("coordinate")).value<QGeoCoordinate>();
            if (pointMap.value(QStringLiteral("pendingAmsl")).toBool() && coordinate.distanceTo(waypointCoordinate) < 1.0) {
                return standsAboveTerrain(coordinate, bias);
            }
        }
        return false;
    };
    QVERIFY2(waitForCondition(routeFollowsTerrain, TestTimeout::mediumMs(), QStringLiteral("route follows the terrain")),
             "The mission route did not follow the terrain that arrived while an altitude is pending");
}

void PlanGeoMapUITest::_testGeoMapMissionPathReturnsToPlannedHome()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());

    QVERIFY_NO_FAILURE(_buildMission(1));

    MissionController* const controller = planView().missionController();
    QVERIFY(controller);
    const int itemCount = controller->visualItems()->count();
    const QGeoCoordinate lastWaypoint = controller->visualItems()->value<VisualMissionItem*>(itemCount - 1)->coordinate();
    QVERIFY(controller->insertLandItem(lastWaypoint, itemCount));
    const QGeoCoordinate plannedHome = controller->plannedHomePosition();
    QVERIFY(plannedHome.isValid());

    QQuickItem* const missionPath = findVisibleItem(_rootItem, QStringLiteral("geoMapMissionPath"));
    QVERIFY(missionPath);
    const auto routeEnd = [&] {
        const QVariantList points = missionPath->property("_routePoints").toList();
        return points.isEmpty() ? QGeoCoordinate() : points.last().toMap().value(QStringLiteral("coordinate")).value<QGeoCoordinate>();
    };
    // The offline editing vehicle has no home position of its own, only the planned one
    QVERIFY2(waitForCondition([&] { return routeEnd().isValid() && routeEnd().distanceTo(plannedHome) < 0.5; }, TestTimeout::mediumMs(), QStringLiteral("route returns home")),
             "The route of a mission ending in Return does not go back to the planned home");

    // A multirotor flies home level and descends over it
    QVERIFY(planView().planMasterController()->controllerVehicle()->multiRotor());
    const QVariantList points = missionPath->property("_routePoints").toList();
    QVERIFY(points.count() >= 3);
    const auto coordinateAt = [&](qsizetype index) { return points[index].toMap().value(QStringLiteral("coordinate")).value<QGeoCoordinate>(); };
    const QGeoCoordinate level = coordinateAt(points.count() - 2);
    QVERIFY2(level.distanceTo(plannedHome) < 0.5, "The return leg does not end over the planned home");
    QCOMPARE(level.altitude(), coordinateAt(points.count() - 3).altitude());
}

void PlanGeoMapUITest::_testGeoMapMissionPathClimbsOverHome()
{
    if (!apmFirmwareSupported()) {
        QSKIP("ArduPilot firmware support is not built");
    }
    Fact* const firmwareFact = SettingsManager::instance()->appSettings()->offlineEditingFirmwareClass();
    firmwareFact->setRawValue(QGCMAVLink::FirmwareClassArduPilot);

    QVERIFY_NO_FAILURE(_startPlanPanel());

    QVERIFY_NO_FAILURE(_buildMission(1));

    // An ArduPilot takeoff has no coordinate, so the route climbs straight up over home to the takeoff altitude
    MissionController* const controller = planView().missionController();
    QVERIFY(controller);
    VisualMissionItem* const takeoff = controller->visualItems()->value<VisualMissionItem*>(1);
    QVERIFY(takeoff);
    QVERIFY(takeoff->isTakeoffItem());
    QVERIFY(!takeoff->specifiesCoordinate());
    const QGeoCoordinate plannedHome = controller->plannedHomePosition();
    QVERIFY(plannedHome.isValid());

    QQuickItem* const missionPath = findVisibleItem(_rootItem, QStringLiteral("geoMapMissionPath"));
    QVERIFY(missionPath);
    const auto climbsOverHome = [&] {
        const QVariantList points = missionPath->property("_routePoints").toList();
        if (points.count() < 3) {
            return false;
        }
        const QGeoCoordinate ground = points[0].toMap().value(QStringLiteral("coordinate")).value<QGeoCoordinate>();
        const QGeoCoordinate top = points[1].toMap().value(QStringLiteral("coordinate")).value<QGeoCoordinate>();
        return (ground.distanceTo(plannedHome) < 0.5) && (top.distanceTo(plannedHome) < 0.5) && (qAbs(top.altitude() - takeoff->amslExitAlt()) < 0.01);
    };
    QVERIFY2(waitForCondition(climbsOverHome, TestTimeout::mediumMs(), QStringLiteral("climb over home")), "The route does not climb over home to the takeoff altitude");
}

void PlanGeoMapUITest::_testGeoMapMissionPathDropsTheCurveOfADeletedSpline()
{
    if (!apmFirmwareSupported()) {
        QSKIP("ArduPilot firmware support is not built");
    }
    Fact* const firmwareFact = SettingsManager::instance()->appSettings()->offlineEditingFirmwareClass();
    firmwareFact->setRawValue(QGCMAVLink::FirmwareClassArduPilot);

    QVERIFY_NO_FAILURE(_startPlanPanel());

    QVERIFY_NO_FAILURE(_buildMission(3));

    // home(0) takeoff(1) wp(2) spline(3) wp(4)
    MissionController* const controller = planView().missionController();
    QVERIFY(controller);
    VisualMissionItem* const waypoint = controller->visualItems()->value<VisualMissionItem*>(2);
    auto* const spline = controller->visualItems()->value<SimpleMissionItem*>(3);
    QVERIFY(waypoint);
    QVERIFY(spline);
    spline->setCommand(MAV_CMD_NAV_SPLINE_WAYPOINT);

    QQuickItem* const missionPath = findVisibleItem(_rootItem, QStringLiteral("geoMapMissionPath"));
    QVERIFY(missionPath);
    auto* const geometry = qobject_cast<FlightPathGeometry*>(missionPath->property("_geometry").value<QObject*>());
    QVERIFY(geometry);
    const auto drawnPointCount = [&] { return geometry->property("pointCount").toInt(); };
    const auto expectedPointCount = [&] {
        QVariant path;
        QMetaObject::invokeMethod(missionPath, "_expandedPath", Q_RETURN_ARG(QVariant, path));
        if (path.metaType() == QMetaType::fromType<QJSValue>()) {
            path = path.value<QJSValue>().toVariant();
        }
        return static_cast<int>(path.toMap().value(QStringLiteral("coordinates")).toList().count());
    };
    const auto routePointCount = [&] { return static_cast<int>(missionPath->property("_routePoints").toList().count()); };
    QVERIFY2(waitForCondition(
                 [&] { return !controller->splinePathFrom(waypoint).isEmpty() && (expectedPointCount() > routePointCount()) && (drawnPointCount() == expectedPointCount()); },
                 TestTimeout::mediumMs(), QStringLiteral("curve drawn")),
             "The spline leg is not drawn as a curve");

    // The path is redrawn before the segments catch up with the deletion: it must not draw the old curve meanwhile
    int mostDrawnPoints = 0;
    const QMetaObject::Connection drawnConnection =
        connect(geometry, &FlightPathGeometry::pointCountChanged, this, [&] { mostDrawnPoints = std::max(mostDrawnPoints, drawnPointCount()); });
    const auto disconnectGuard = qScopeGuard([=] { disconnect(drawnConnection); });

    // The leg from the waypoint now ends at a plain waypoint, so it is straight
    controller->removeVisualItem(3);
    QVERIFY2(waitForCondition([&] { return controller->splinePathFrom(waypoint).isEmpty(); }, TestTimeout::mediumMs(), QStringLiteral("segments rebuilt")),
             "The leg from the waypoint still has spline samples");
    QVERIFY2(waitForCondition([&] { return drawnPointCount() == expectedPointCount(); }, TestTimeout::mediumMs(), QStringLiteral("straight leg drawn")),
             qPrintable(QStringLiteral("The route draws %1 points instead of %2").arg(drawnPointCount()).arg(expectedPointCount())));
    QCOMPARE(expectedPointCount(), routePointCount());
    QVERIFY2(mostDrawnPoints <= drawnPointCount(), qPrintable(QStringLiteral("The deleted spline's curve was drawn with %1 points").arg(mostDrawnPoints)));
}

void PlanGeoMapUITest::_testGeoMapDimsMissionOutsideTheMissionLayer()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());

    QVERIFY_NO_FAILURE(_buildMission(1));

    const auto [map, camera] = planView().geoMap();
    QVERIFY_NO_FAILURE();
    QQuickItem* const missionPath = findVisibleItem(_rootItem, QStringLiteral("geoMapMissionPath"));
    QVERIFY(missionPath);

    // The 3D nodes do not follow the item opacity the 2D content is dimmed with
    const auto nodeOpacity = [](QQuickItem* item) {
        QObject* const node = item->property("node3D").value<QObject*>();
        return node ? node->property("opacity").toReal() : qQNaN();
    };
    QVERIFY_NO_FAILURE(_switchTo3D(map, camera));
    // The crossfade settles on 1 asymptotically
    const auto allMarkersAt = [&](double opacity) {
        const auto markers = findGeoMapWaypointMarkers(map);
        return !markers.isEmpty() && std::all_of(markers.cbegin(), markers.cend(), [&](QQuickItem* marker) { return qAbs(nodeOpacity(marker) - opacity) < 0.01; });
    };
    QVERIFY2(waitForCondition([&] { return allMarkersAt(1.0); }, TestTimeout::mediumMs(), QStringLiteral("opaque 3D markers")),
             "The 3D markers must be opaque while the mission is edited");
    QCOMPARE(nodeOpacity(missionPath), 1.0);

    QVERIFY2(planView().selectTab(QStringLiteral("fence")), "Failed to open the Fence tab");
    QVERIFY2(waitForCondition([&] { return qFuzzyCompare(nodeOpacity(missionPath), 0.5); }, TestTimeout::mediumMs(), QStringLiteral("dimmed route")),
             "The 3D route is not dimmed outside the mission layer");
    QVERIFY2(waitForCondition([&] { return allMarkersAt(0.5); }, TestTimeout::mediumMs(), QStringLiteral("dimmed 3D markers")),
             "The 3D markers are not dimmed outside the mission layer");
}

void PlanGeoMapUITest::_testGeoMapControlsReceiveClicksOverMissionMarkers()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());

    QVERIFY_NO_FAILURE(_buildMission(2));
    // Disarm the Waypoint tool so a click can only select
    QVERIFY2(clickButton(QLatin1String(kWaypointButton)), "Failed to disarm the Waypoint tool");

    MissionController* const controller = planView().missionController();
    QVERIFY(controller);
    VisualMissionItem* const current = controller->currentPlanViewItem();
    VisualMissionItem* const target = controller->visualItems()->value<VisualMissionItem*>(1);
    QVERIFY(target && target != current);

    const auto [map, camera] = planView().geoMap();
    QVERIFY_NO_FAILURE();
    QQuickItem* const button = findVisibleItem(_rootItem, QStringLiteral("geoMapModeButton"));
    QVERIFY(button);

    // A waypoint marker panned under the camera control
    const QPointF buttonCenter = map->mapFromScene(button->mapToScene(QPointF(button->width() / 2, button->height() / 2)));
    QVariant coordinate;
    QVERIFY(QMetaObject::invokeMethod(map, "toCoordinate", Q_RETURN_ARG(QVariant, coordinate), Q_ARG(QVariant, QVariant::fromValue(buttonCenter)), Q_ARG(QVariant, false)));
    QVERIFY(coordinate.value<QGeoCoordinate>().isValid());
    target->setCoordinate(coordinate.value<QGeoCoordinate>());
    const auto markerIsUnderButton = [&] {
        for (QQuickItem* const marker : findGeoMapWaypointMarkers(map)) {
            if (marker->property("item").value<QObject*>() == target) {
                const QPointF center = marker->mapToScene(QPointF(marker->width() / 2, marker->height() / 2));
                return (center - button->mapToScene(QPointF(button->width() / 2, button->height() / 2))).manhattanLength() < 4;
            }
        }
        return false;
    };
    QVERIFY2(
        waitForCondition(markerIsUnderButton, TestTimeout::mediumMs(), QStringLiteral("marker under the control")), "The waypoint marker did not move under the camera control");

    QVERIFY2(clickButton(QStringLiteral("geoMapModeButton")), "Failed to click the 2D/3D button");
    QVERIFY2(waitForCondition([&] { return camera->mode() == GeoMapCamera::Mode::Mode3D; }, TestTimeout::mediumMs(), QStringLiteral("3D mode")),
             "The marker under the 2D/3D button took its click");
    QCOMPARE(controller->currentPlanViewItem(), current);
}

void PlanGeoMapUITest::_testGeoMapDoesNotRecenterOnOffscreenVehicleInPlanView()
{
    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [this](QPointer<MockLink>, Vehicle*) {
                        QVERIFY_NO_FAILURE(_openPlanView());

                        const auto [map, camera] = planView().geoMap();
                        QVERIFY_NO_FAILURE();
                        auto* const tracker = waitForMapVehiclePosition(map);
                        QVERIFY(tracker);

                        // Editing the plan away from the vehicle: the map stays where the user put it
                        QSignalSpy recenterSpy(tracker, &MapPositionTracker::recenterVehicleTo);
                        QVERIFY(recenterSpy.isValid());
                        QGeoCoordinate away = tracker->vehicleCoordinate();
                        away.setLatitude(away.latitude() + 0.5);
                        camera->setCenter(away);
                        QVERIFY2(!recenterSpy.wait(2000), "The Plan map was recentered on the vehicle that left the viewport");
                        QVERIFY(camera->center().distanceTo(away) < 1000.0);
                    });
}

void PlanGeoMapUITest::_testGeoMapMarkerClickOutsideTheMissionLayerReachesTheMap()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());

    QVERIFY_NO_FAILURE(_buildMission(1));

    MissionController* const controller = planView().missionController();
    PlanMasterController* const master = planView().planMasterController();
    QVERIFY(controller && master);
    RallyPointController* const rally = master->rallyPointController();
    QVERIFY2(rally->supported(), "Offline vehicle should support rally points");
    VisualMissionItem* const target = controller->visualItems()->value<VisualMissionItem*>(controller->visualItems()->count() - 1);
    QVERIFY(target);

    QVERIFY2(planView().selectTab(QStringLiteral("rally")), "Failed to open the Rally tab");
    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    QVariant screenPoint;
    QVERIFY(
        QMetaObject::invokeMethod(map, "fromCoordinate", Q_RETURN_ARG(QVariant, screenPoint), Q_ARG(QVariant, QVariant::fromValue(target->coordinate())), Q_ARG(QVariant, false)));
    const QPointF point = screenPoint.toPointF();
    QVERIFY2(QRectF(QPointF(0, 0), map->size()).contains(point), "The waypoint is not on screen");

    // The click belongs to the map, which adds the rally point, and not to the dimmed marker under it
    const int rallyPointCount = rally->points()->count();
    QVERIFY2(clickItemFraction(QStringLiteral("planView_map"), point.x() / map->width(), point.y() / map->height()), "Failed to click the map");
    QVERIFY2(waitForCondition([&] { return rally->points()->count() == rallyPointCount + 1; }, TestTimeout::mediumMs(), QStringLiteral("rally point added")),
             "The click on a dimmed marker did not reach the map");
    QCOMPARE(planView().currentTab(), QStringLiteral("rally"));
}

void PlanGeoMapUITest::_testGeoMapDimsLandingPatternOutsideTheMissionLayer()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());

    QVERIFY_NO_FAILURE(_buildMission(1));

    MissionController* const controller = planView().missionController();
    QVERIFY(controller);
    const int itemCount = controller->visualItems()->count();
    QVERIFY(
        controller->insertComplexMissionItem(QStringLiteral("Fixed Wing Landing"), controller->visualItems()->value<VisualMissionItem*>(itemCount - 1)->coordinate(), itemCount));

    const auto [map, camera] = planView().geoMap();
    QVERIFY_NO_FAILURE();
    QVERIFY_NO_FAILURE(_switchTo3D(map, camera));

    // The landing pattern's markers show the sequence numbers of its items; the fence and rally labels show none
    const auto labelsAt = [&](double opacity) {
        QList<QQuickItem*> labels;
        for (QQuickItem* const label : findGeoMapItems(map, QStringLiteral("geoMapMissionLabel"))) {
            if (label->property("index").toInt() >= 0) {
                labels.append(label);
            }
        }
        return !labels.isEmpty() && std::all_of(labels.cbegin(), labels.cend(), [&](QQuickItem* label) {
            QObject* const node = label->property("node3D").value<QObject*>();
            return node && qAbs(node->property("opacity").toReal() - opacity) < 0.01;
        });
    };
    QVERIFY2(waitForCondition([&] { return labelsAt(1.0); }, TestTimeout::mediumMs(), QStringLiteral("opaque 3D landing markers")),
             "The landing pattern markers must be opaque while the mission is edited");
    QVERIFY2(planView().selectTab(QStringLiteral("fence")), "Failed to open the Fence tab");
    QVERIFY2(waitForCondition([&] { return labelsAt(0.5); }, TestTimeout::mediumMs(), QStringLiteral("dimmed 3D landing markers")),
             "The landing pattern markers are not dimmed outside the mission layer");
}

void PlanGeoMapUITest::_testGeoMapModeButtonTogglesCameraMode()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());

    const auto [map, camera] = planView().geoMap();
    QVERIFY_NO_FAILURE();
    QCOMPARE(camera->mode(), GeoMapCamera::Mode::Mode2D);

    const QString modeButton = QStringLiteral("geoMapModeButton");
    verifyText(modeButton, QStringLiteral("3D"), QStringLiteral("button offers 3D from 2D"));
    QVERIFY2(clickButton(modeButton), "Failed to click the 2D/3D button");
    QVERIFY2(waitForCondition([&] { return camera->mode() == GeoMapCamera::Mode::Mode3D; }, TestTimeout::mediumMs(), QStringLiteral("3D mode")),
             "The 2D/3D button did not switch the Plan map to 3D");
    verifyText(modeButton, QStringLiteral("2D"), QStringLiteral("button offers 2D from 3D"));

    QVERIFY2(clickButton(modeButton), "Failed to click the 2D/3D button back");
    QVERIFY2(waitForCondition([&] { return camera->mode() == GeoMapCamera::Mode::Mode2D; }, TestTimeout::mediumMs(), QStringLiteral("2D mode")),
             "The 2D/3D button did not switch the Plan map back to 2D");
}

void PlanGeoMapUITest::_testGeoMapCameraModeAndTiltRestoredAtStartup_data()
{
    QTest::addColumn<GeoMapCamera::Mode>("savedMode");
    QTest::addColumn<double>("expectedTilt");

    // A tilt other than the mode's default, which the mode transition animation would replace
    QTest::addRow("3D keeps the saved tilt") << GeoMapCamera::Mode::Mode3D << 30.0;
    QTest::addRow("2D stays top-down") << GeoMapCamera::Mode::Mode2D << 0.0;
}

void PlanGeoMapUITest::_testGeoMapCameraModeAndTiltRestoredAtStartup()
{
    QFETCH(GeoMapCamera::Mode, savedMode);
    QFETCH(double, expectedTilt);

    planViewSettings()->geoMapCameraMode()->setRawValue(static_cast<int>(savedMode));
    planViewSettings()->geoMapCameraTilt()->setRawValue(30.0);

    QVERIFY_NO_FAILURE(_startPlanPanel());

    const auto [map, camera] = planView().geoMap();
    QVERIFY_NO_FAILURE();

    // A mode transition left running would land on the mode's default tilt here
    QVERIFY(QMetaObject::invokeMethod(map, "completeCameraAnimations"));
    QCOMPARE(camera->mode(), savedMode);
    QCOMPARE(camera->tilt(), expectedTilt);
}

void PlanGeoMapUITest::_testGeoMapCameraModeAndTiltSavedOnceSettled()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());

    const auto [map, camera] = planView().geoMap();
    QVERIFY_NO_FAILURE();
    Fact* const modeFact = planViewSettings()->geoMapCameraMode();
    Fact* const tiltFact = planViewSettings()->geoMapCameraTilt();
    constexpr int kMode3D = static_cast<int>(GeoMapCamera::Mode::Mode3D);
    QCOMPARE(modeFact->rawValue().toInt(), static_cast<int>(GeoMapCamera::Mode::Mode2D));

    QVERIFY2(clickButton(QStringLiteral("geoMapModeButton")), "Failed to click the 2D/3D button");
    const int saveDelayMs = map->property("cameraViewSaveDelayMs").toInt();
    QCOMPARE_GT(saveDelayMs, 0);
    QVERIFY2(waitForCondition([&] { return modeFact->rawValue().toInt() == kMode3D; }, saveDelayMs + 3000, QStringLiteral("mode saved")),
             "The 3D mode the Plan map was switched to was not saved");
    QCOMPARE(tiltFact->rawValue().toDouble(), GeoMapCamera::kDefault3DTilt);

    // A change still waiting to be saved is not lost when the UI closes
    constexpr double kClosingTilt = 40.0;
    camera->setTilt(kClosingTilt);
    stopUI();
    QCOMPARE(tiltFact->rawValue().toDouble(), kClosingTilt);
}

void PlanGeoMapUITest::_openMissionTabAtHill(MissionSight*& sight)
{
    SettingsManager::instance()->appSettings()->defaultMissionItemAltitude()->setRawValue(100.0);
    QVERIFY_NO_FAILURE(_startPlanPanel());

    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    // West of the map center, as the panel covers the east of the map
    QVERIFY(map->setProperty("zoomLevel", 13.5));
    QVERIFY(map->setProperty("center", QVariant::fromValue(nearHill(900, 0))));

    MissionController* const controller = planView().missionController();
    QVERIFY(controller);
    controller->setHomePosition(nearHill(0, -1500));
    // The altitudes of the mission build on it
    QVERIFY(waitForCondition([&] { return controller->plannedHomePosition().altitude() == UnitTestTerrainData::Flat10Region::amslElevation; }, TestTimeout::longMs(),
                             QStringLiteral("home altitude from the terrain")));
    QVERIFY2(planView().selectTab(QStringLiteral("mission")), "Failed to open the Mission tab");

    QQuickItem* const plan = findVisibleItem(_rootItem, QStringLiteral("mainView_plan"));
    QVERIFY(plan);
    sight = plan->findChild<MissionSight*>();
    QVERIFY2(sight, "The Plan view has no MissionSight");
}

void PlanGeoMapUITest::_testLineOfSightShowsWhatTheTerrainHides()
{
    MissionSight* sight = nullptr;
    QVERIFY_NO_FAILURE(_openMissionTabAtHill(sight));
    QVERIFY(!sight->enabled());
    QVERIFY(verifyVisibility(QLatin1String(kSightPanel), false, QStringLiteral("before it is switched on")));
    QVERIFY2(clickButton(QLatin1String(kSightButton)), "Failed to switch the line of sight on");
    QVERIFY(verifyText(QLatin1String(kSightMessageLabel), QStringLiteral("Add waypoints to see what the terrain hides."), QStringLiteral("without a mission")));

    QVERIFY(insertMissionBehindHill(planView().missionController()));
    QVERIFY(waitForHiddenLeg(sight));
    const QString behindHill = QStringLiteral("behind the hill");
    const QString noteLabel = QStringLiteral("planView_sightNoteLabel");
    const QString limitsLabel = QStringLiteral("planView_sightLimitsLabel");
    QVERIFY(verifyText(noteLabel, QStringLiteral("Trees and buildings near you can hide much more, so look around on site."), behindHill));
    QVERIFY(verifyText(limitsLabel, QStringLiteral("Radio quality, how far you can see and height limits are not checked."), behindHill));
    QVERIFY(verifyVisibility(QLatin1String(kSightMessageLabel), false, behindHill));
    QVERIFY(verifyVisibility(QLatin1String(kSightHiddenRibbon), true, behindHill));

    // Lengths and heights have units of their own. 27.6% are hidden, by the terrain alone.
    planViewSettings()->terrainStatusShowProfile()->setRawValue(true);
    QQuickItem* const profile = findVisibleItem(_rootItem, QStringLiteral("terrainStatus_chart"));
    QVERIFY(profile);
    QTRY_VERIFY_WITH_TIMEOUT(profile->property("showAltitudes").toBool(), TestTimeout::mediumMs());
    UnitsSettings* const unitsSettings = SettingsManager::instance()->unitsSettings();
    unitsSettings->horizontalDistanceUnits()->setRawValue(UnitsSettings::HorizontalDistanceUnitsMeters);
    unitsSettings->verticalDistanceUnits()->setRawValue(UnitsSettings::VerticalDistanceUnitsFeet);
    const QString hiddenMeters = QStringLiteral("Hidden from Home: at least 27% (%1 m)").arg(qFloor(sight->hiddenDistance()));
    QVERIFY(verifyText(QLatin1String(kSightHiddenLabel), hiddenMeters, QStringLiteral("lengths in meters")));
    QVERIFY(verifyText(QLatin1String(kSightClimbLabel), QStringLiteral("Climb needed: more than 393 ft"), QStringLiteral("heights in feet")));
    QVERIFY(verifyProfile(profile, true));
    unitsSettings->horizontalDistanceUnits()->setRawValue(UnitsSettings::HorizontalDistanceUnitsFeet);
    unitsSettings->verticalDistanceUnits()->setRawValue(UnitsSettings::VerticalDistanceUnitsMeters);
    const QString hiddenFeet = QStringLiteral("Hidden from Home: at least 27% (%1 ft)").arg(qFloor(sight->hiddenDistance() / 0.3048));
    QVERIFY(verifyText(QLatin1String(kSightHiddenLabel), hiddenFeet, QStringLiteral("lengths in feet")));
    QVERIFY(verifyText(QLatin1String(kSightClimbLabel), QStringLiteral("Climb needed: more than 120 m"), QStringLiteral("heights in meters")));
    QVERIFY(verifyProfile(profile, true));

    QVERIFY(raiseMission(planView().missionController(), sight, 49.5));
    QVERIFY(verifyText(QLatin1String(kSightClimbLabel), QStringLiteral("Climb needed: at least 50 m"), QStringLiteral("a little too low")));
    QVERIFY(raiseMission(planView().missionController(), sight, -10));
    QVERIFY(verifyText(QLatin1String(kSightHiddenLabel), QStringLiteral("Only the terrain was checked. It hides nothing from Home."), QStringLiteral("in sight")));
    QVERIFY(verifyVisibility(QLatin1String(kSightClimbLabel), false, QStringLiteral("in sight")));
    QVERIFY(verifyVisibility(QLatin1String(kSightHiddenRibbon), false, QStringLiteral("in sight")));

    planViewSettings()->sightObserverHeight()->setRawValue(50.0);
    QCOMPARE(sight->observerHeight(), 50.0);

    QVERIFY2(clickButton(QLatin1String(kSightButton)), "Failed to switch the line of sight off");
    QVERIFY(verifyVisibility(QLatin1String(kSightPanel), false, QStringLiteral("switched off")));
    QVERIFY(verifyProfile(profile, false));
}

void PlanGeoMapUITest::_testObserverPinMovesIndependentlyOfHome()
{
    MissionSight* sight = nullptr;
    QVERIFY_NO_FAILURE(_openMissionTabAtHill(sight));
    MissionController* const controller = planView().missionController();
    QVERIFY(insertMissionBehindHill(controller));
    QVERIFY(clickButton(QLatin1String(kSightButton)));
    QVERIFY(waitForHiddenLeg(sight));
    const QGeoCoordinate home = controller->plannedHomePosition();
    QVERIFY(clickButton(QLatin1String(kSightObserverButton)));
    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QQuickItem* const pin = findVisibleItem(_rootItem, QLatin1String(kSightObserverPin));
    QVERIFY(map && pin && waitForItemReady(pin, QLatin1String(kSightObserverPin)));

    // The eye hangs below the same point as Home. Drag it to the west of the hill.
    const QGeoCoordinate west = nearHill(-1500, 0);
    const QPoint press = pin->mapToScene(QPointF(pin->width() / 2, pin->height() * kHomeMarkerHeadFractionY)).toPoint();
    dragMouse(press, press + (mapScreenPoint(map, west) - mapScreenPoint(map, home)).toPoint());
    QTRY_VERIFY_WITH_TIMEOUT(sight->observer().isValid() && !sight->busy() && (sight->hiddenFraction() == 0.), TestTimeout::mediumMs());
    QCOMPARE_LT(sight->observer().distanceTo(west), 50.);
    QCOMPARE(controller->plannedHomePosition(), home);
    QVERIFY(verifyText(QLatin1String(kSightHiddenLabel), QStringLiteral("Only the terrain was checked. It hides nothing from the observer."), QStringLiteral("from the west")));

    sight->setObserver(nearHill(0, 2000));
    QVERIFY(verifyText(QStringLiteral("planView_sightHomeLabel"), QStringLiteral("Home is not in sight"), QStringLiteral("across the hill")));
    QVERIFY(clickButton(QLatin1String(kSightButton)));
    QVERIFY(verifyVisibility(QLatin1String(kSightObserverPin), false, QStringLiteral("check off")));
    QVERIFY(clickButton(QLatin1String(kSightButton)));
    QVERIFY(verifyVisibility(QLatin1String(kSightObserverPin), true, QStringLiteral("same plan")));

    // An unavailable result must not disable the way back.
    sight->setObserver(nearHill(0, 2000000));
    QTRY_COMPARE_WITH_TIMEOUT(sight->status(), MissionSight::Status::TooLarge, TestTimeout::mediumMs());
    QVERIFY(clickButton(QLatin1String(kSightObserverButton)));
    QVERIFY(waitForHiddenLeg(sight));
    QVERIFY(!sight->observer().isValid());
    QVERIFY(verifyVisibility(QLatin1String(kSightObserverPin), false, QStringLiteral("back at Home")));
}

void PlanGeoMapUITest::_testObserverPinComesIntoView()
{
    MissionSight* sight = nullptr;
    QVERIFY_NO_FAILURE(_openMissionTabAtHill(sight));
    QVERIFY(insertMissionBehindHill(planView().missionController()));
    QVERIFY(clickButton(QLatin1String(kSightButton)));
    QVERIFY(waitForHiddenLeg(sight));
    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    QVERIFY(map->setProperty("center", QVariant::fromValue(nearHill(20000, 0))));
    QVERIFY(clickButton(QLatin1String(kSightObserverButton)));
    const auto inView = [this, map] {
        const QQuickItem* const pin = findVisibleItem(_rootItem, QLatin1String(kSightObserverPin));
        return pin && map->property("centerViewport").toRectF().contains(pin->mapRectToItem(map, pin->boundingRect()));
    };
    QTRY_VERIFY_WITH_TIMEOUT(inView(), TestTimeout::mediumMs());
}

void PlanGeoMapUITest::_testLineOfSightPutsTheUncheckedPartFirst_data()
{
    QTest::addColumn<double>("unknownDistance");
    QTest::addColumn<QString>("uncheckedText");
    QTest::addColumn<bool>("firstBesideHidden");

    // Beside 5242 m that are known
    QTest::newRow("small part") << 200.0 << QStringLiteral("Not checked: 4%") << false;
    QTest::newRow("large part") << 2200.0 << QStringLiteral("Not checked: 30%") << true;
}

// Without it the result would look like that of the whole mission. That matters most when nothing is hidden.
void PlanGeoMapUITest::_testLineOfSightPutsTheUncheckedPartFirst()
{
    QFETCH(const double, unknownDistance);
    QFETCH(const QString, uncheckedText);
    QFETCH(const bool, firstBesideHidden);

    MissionSight* sight = nullptr;
    QVERIFY_NO_FAILURE(_openMissionTabAtHill(sight));
    QVERIFY(insertMissionBehindHill(planView().missionController()));
    // The altitude of a fourth waypoint waits for terrain, which leaves the way to it unknown
    QVERIFY(planView().missionController()->insertSimpleMissionItem(nearHill(1000 + unknownDistance, 1500), 4));
    auto* const waypoint = planView().missionController()->visualItems()->value<SimpleMissionItem*>(4);
    waypoint->setAltitudeFrame(QGroundControlQmlGlobal::AltitudeFrameCalcAboveTerrain);
    QVERIFY(waitForCondition([&] { return !qIsNaN(waypoint->amslEntryAlt()); }, TestTimeout::longMs(), QStringLiteral("altitude above the terrain")));
    QVERIFY(QMetaObject::invokeMethod(waypoint, "_terrainHeightsReceived", Q_ARG(TerrainHeights, TerrainHeights())));
    QVERIFY(qIsNaN(waypoint->amslEntryAlt()));

    // Once both are in view and laid out
    const auto isUncheckedFirst = [this] {
        const QPointF unchecked = findVisibleItem(_rootItem, QLatin1String(kSightUncheckedLabel))->mapToScene(QPointF(0, 0));
        const QPointF hidden = findVisibleItem(_rootItem, QLatin1String(kSightHiddenLabel))->mapToScene(QPointF(0, 0));
        return (unchecked.y() < hidden.y()) || ((unchecked.y() == hidden.y()) && (unchecked.x() < hidden.x()));
    };

    QVERIFY2(clickButton(QLatin1String(kSightButton)), "Failed to switch the line of sight on");
    QVERIFY(waitForHiddenLeg(sight));
    QVERIFY(verifyText(QLatin1String(kSightUncheckedLabel), uncheckedText, QStringLiteral("a part hidden")));
    QVERIFY(QQuickTest::qWaitForPolish(_window, TestTimeout::mediumMs()));
    QCOMPARE(isUncheckedFirst(), firstBesideHidden);

    QVERIFY(raiseMission(planView().missionController(), sight, -10));
    QVERIFY(verifyText(QLatin1String(kSightHiddenLabel), QStringLiteral("Terrain hides nothing of the rest"), QStringLiteral("nothing hidden")));
    QVERIFY(verifyText(QLatin1String(kSightUncheckedLabel), uncheckedText, QStringLiteral("nothing hidden")));
    QVERIFY(QQuickTest::qWaitForPolish(_window, TestTimeout::mediumMs()));
    QVERIFY(isUncheckedFirst());
}

// Otherwise a second tap would reach the map, and add a waypoint while that tool is on
void PlanGeoMapUITest::_testLineOfSightButtonStaysUnderTheFinger()
{
    MissionSight* sight = nullptr;
    QVERIFY_NO_FAILURE(_openMissionTabAtHill(sight));
    QVERIFY(insertMissionBehindHill(planView().missionController()));
    QQuickItem* const button = findVisibleItem(_rootItem, QLatin1String(kSightButton));
    const QQuickItem* const profile = findVisibleItem(_rootItem, QStringLiteral("planView_terrainStatus"));
    const QQuickItem* const lowestTool = findVisibleItem(_rootItem, QStringLiteral("planToolStrip_landButton"));
    QVERIFY(button && profile && lowestTool);
    QVERIFY(QQuickTest::qWaitForPolish(_window, TestTimeout::mediumMs()));

    // A window with less room between the tools and the terrain profile than the panel takes
    const qreal room = profile->mapToScene(QPointF(0, 0)).y() - lowestTool->mapToScene(QPointF(0, lowestTool->height())).y();
    const int windowHeight = qRound(_window->height() - room + (button->height() / 2.0));
    _window->resize(_window->width(), windowHeight);
    QTRY_COMPARE_WITH_TIMEOUT(_rootItem->height(), windowHeight, TestTimeout::shortMs());
    QVERIFY(waitForItemReady(button, QLatin1String(kSightButton)));

    const QPoint finger = button->mapToScene(QPointF(button->width() / 2.0, button->height() / 2.0)).toPoint();
    QTest::mouseClick(_window, Qt::LeftButton, Qt::NoModifier, finger);
    QVERIFY(sight->enabled());
    QVERIFY(waitForHiddenLeg(sight));
    QVERIFY(verifyVisibility(QLatin1String(kSightHiddenLabel), true, QStringLiteral("switched on")));
    QVERIFY(QQuickTest::qWaitForPolish(_window, TestTimeout::mediumMs()));
    QTest::mouseClick(_window, Qt::LeftButton, Qt::NoModifier, finger);
    QVERIFY2(!sight->enabled(), "The button moved away");
}

void PlanGeoMapUITest::_testLineOfSightIsForVehiclesThatFly()
{
    MissionSight* sight = nullptr;
    QVERIFY_NO_FAILURE(_openMissionTabAtHill(sight));
    QVERIFY2(clickButton(QLatin1String(kSightButton)), "Failed to switch the line of sight on");
    QVERIFY(sight->enabled());

    Fact* const vehicleClass = SettingsManager::instance()->appSettings()->offlineEditingVehicleClass();
    for (const auto groundOrWater : {QGCMAVLink::VehicleClassRoverBoat, QGCMAVLink::VehicleClassSub}) {
        const QString context = QGCMAVLink::vehicleClassToUserVisibleString(groundOrWater);
        vehicleClass->setRawValue(groundOrWater);
        QVERIFY(verifyVisibility(QLatin1String(kSightButton), false, context));
        QVERIFY(verifyVisibility(QLatin1String(kSightPanel), false, context));
        QVERIFY2(!sight->enabled(), qPrintable(context));
    }
    vehicleClass->setRawValue(QGCMAVLink::VehicleClassMultiRotor);
    QVERIFY(verifyVisibility(QLatin1String(kSightButton), true, QStringLiteral("multicopter")));
}
