#include "PlanRallyUITest.h"

#include <algorithm>

#include <QtCore/QList>
#include <QtCore/QMetaObject>
#include <QtCore/QObject>
#include <QtCore/QVariant>
#include <QtCore/QVariantList>
#include <QtCore/QtNumeric>
#include <QtPositioning/QGeoCoordinate>
#include <QtQuick/QQuickItem>
#include <QtTest/QTest>

#include "AppSettings.h"
#include "Fact.h"
#include "GeoMapCamera.h"
#include "GeoMapItem.h"
#include "GeoMapProjectedPath.h"
#include "MissionController.h"
#include "PlanMasterController.h"
#include "QGCMAVLink.h"
#include "QGroundControlQmlGlobal.h"
#include "QmlObjectListModel.h"
#include "RallyPoint.h"
#include "RallyPointController.h"
#include "SettingsManager.h"

UT_REGISTER_TEST(PlanRallyUITest, TestLabel::Integration, TestLabel::MissionManager)

namespace {

using PlanPanelUI::enterInvalidValue;
using PlanPanelUI::findGeoMapItems;
using PlanPanelUI::mapScreenPoint;
using PlanPanelUI::restoreValidValue;

}  // namespace

void PlanRallyUITest::_testGeoMapRallyMarkerClickSelectsPoint()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());
    QVERIFY_NO_FAILURE(_setHome());

    RallyPointController* const rally = _planMasterController()->rallyPointController();
    QVERIFY2(rally->supported(), "Offline vehicle should support rally points");
    QVERIFY2(_selectTab(QStringLiteral("rally")), "Failed to open the Rally tab");
    _clickMap(0.3, 0.4);
    _clickMap(0.45, 0.6);
    QVERIFY2(waitForCondition([&] { return rally->points()->count() == 2; }, TestTimeout::mediumMs(), QStringLiteral("points added")), "Map clicks did not add rally points");
    QObject* const first = rally->points()->get(0);
    QCOMPARE(rally->currentRallyPoint(), rally->points()->get(1));

    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    const QPointF point = mapScreenPoint(map, first->property("coordinate").value<QGeoCoordinate>());
    QVERIFY2(QRectF(QPointF(0, 0), map->size()).contains(point), "The rally point is not on screen");
    QVERIFY2(clickItemFraction(QStringLiteral("planView_map"), point.x() / map->width(), point.y() / map->height()), "Failed to click the rally point marker");

    QVERIFY2(waitForCondition([&] { return rally->currentRallyPoint() == first; }, TestTimeout::mediumMs(), QStringLiteral("marker selects point")),
             "Clicking the rally point marker did not select the point");
    QCOMPARE(rally->points()->count(), 2);
}

void PlanRallyUITest::_testGeoMapRallyMarkerDragMovesOnlyTheCurrentPoint_data()
{
    QTest::addColumn<bool>("dragCurrentPoint");
    QTest::addColumn<QString>("tab");

    QTest::newRow("current point moves") << true << QStringLiteral("rally");
    QTest::newRow("other point pans the map") << false << QStringLiteral("rally");
    QTest::newRow("current point off the rally layer pans the map") << true << QStringLiteral("fence");
}

void PlanRallyUITest::_testGeoMapRallyMarkerDragMovesOnlyTheCurrentPoint()
{
    QFETCH(bool, dragCurrentPoint);
    QFETCH(QString, tab);
    const bool expectMove = dragCurrentPoint && (tab == QStringLiteral("rally"));

    QVERIFY_NO_FAILURE(_startPlanPanel());
    QVERIFY_NO_FAILURE(_setHome());

    RallyPointController* const rally = _planMasterController()->rallyPointController();
    QVERIFY2(rally->supported(), "Offline vehicle should support rally points");
    QVERIFY2(_selectTab(QStringLiteral("rally")), "Failed to open the Rally tab");
    _clickMap(0.3, 0.4);
    _clickMap(0.45, 0.6);
    QVERIFY2(waitForCondition([&] { return rally->points()->count() == 2; }, TestTimeout::mediumMs(), QStringLiteral("points added")), "Map clicks did not add rally points");
    if (tab != QStringLiteral("rally")) {
        QVERIFY2(_selectTab(tab), "Failed to open the tab");
    }

    QObject* const current = rally->currentRallyPoint();
    QObject* const target = dragCurrentPoint ? current : rally->points()->get(0);
    QVERIFY(target);
    QCOMPARE(target == current, dragCurrentPoint);

    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    const auto windowPoint = [&](const QGeoCoordinate& coordinate) { return map->mapToScene(mapScreenPoint(map, coordinate)).toPoint(); };
    const auto targetCoordinate = [&]() { return target->property("coordinate").value<QGeoCoordinate>(); };

    const QGeoCoordinate before = targetCoordinate();
    const QPoint start = windowPoint(before);
    QVERIFY2(map->contains(map->mapFromScene(start)), "The marker is not on screen");
    const QPoint delta(-70, 50);

    dragMouse(start, start + delta);

    if (expectMove) {
        QVERIFY2(waitForCondition([&] { return targetCoordinate().distanceTo(before) > 1.0; }, TestTimeout::mediumMs(), QStringLiteral("point moved")),
                 "Dragging the current point's marker did not move the point");
        // The marker ends up under the cursor, with the point's altitude untouched
        const QPoint end = windowPoint(targetCoordinate());
        QVERIFY2((end - (start + delta)).manhattanLength() <= 4,
                 qPrintable(
                     QStringLiteral("Marker ended at %1,%2 instead of under the cursor at %3,%4").arg(end.x()).arg(end.y()).arg(start.x() + delta.x()).arg(start.y() + delta.y())));
        QVERIFY(qFuzzyCompare(targetCoordinate().altitude(), before.altitude()));
        QCOMPARE(rally->currentRallyPoint(), target);
    } else {
        // The press went to the map gesture: the map followed the cursor and the point stayed put
        QVERIFY2(waitForCondition([&] { return (windowPoint(before) - start).manhattanLength() > 20; }, TestTimeout::mediumMs(), QStringLiteral("map panned")),
                 "Dragging a marker that is not draggable did not pan the map");
        QVERIFY2(targetCoordinate().distanceTo(before) < 0.01, "Dragging a non-current marker moved its point");
    }
    QCOMPARE(rally->points()->count(), 2);
}

void PlanRallyUITest::_testGeoMapRallyMarkerHeightFollowsFirmwareAndFrame_data()
{
    QTest::addColumn<int>("firmwareClass");
    QTest::addColumn<int>("frame");
    QTest::addColumn<double>("altitude");
    QTest::addColumn<bool>("onGround");

    // A PX4 rally altitude is the ground elevation, an ArduPilot one a flight altitude
    QTest::newRow("px4 point lies on the terrain") << int(QGCMAVLink::FirmwareClassPX4) << int(QGroundControlQmlGlobal::AltitudeFrameRelative) << 50.0 << true;
    QTest::newRow("ardupilot relative point floats above home") << int(QGCMAVLink::FirmwareClassArduPilot) << int(QGroundControlQmlGlobal::AltitudeFrameRelative) << 50.0 << false;
    QTest::newRow("ardupilot amsl point floats at its altitude")
        << int(QGCMAVLink::FirmwareClassArduPilot) << int(QGroundControlQmlGlobal::AltitudeFrameAbsolute) << 900.0 << false;
    QTest::newRow("ardupilot terrain point floats above the terrain")
        << int(QGCMAVLink::FirmwareClassArduPilot) << int(QGroundControlQmlGlobal::AltitudeFrameTerrain) << 50.0 << false;
}

void PlanRallyUITest::_testGeoMapRallyMarkerHeightFollowsFirmwareAndFrame()
{
    QFETCH(int, firmwareClass);
    QFETCH(int, frame);
    QFETCH(double, altitude);
    QFETCH(bool, onGround);

    if ((firmwareClass == QGCMAVLink::FirmwareClassArduPilot) && !apmFirmwareSupported()) {
        QSKIP("ArduPilot firmware support is not built");
    }
    Fact* const firmwareFact = SettingsManager::instance()->appSettings()->offlineEditingFirmwareClass();
    firmwareFact->setRawValue(firmwareClass);

    QQuickItem* marker = nullptr;
    QVERIFY_NO_FAILURE(_addGeoMapRallyPoint(marker));

    QCOMPARE(marker->property("groundMarker").toBool(), onGround);
    QCOMPARE(marker->property("altitudeMode").toInt(), int(onGround ? GeoMapItem::AltitudeMode::ClampToGround : GeoMapItem::AltitudeMode::Absolute));
    if (onGround) {
        return;
    }

    auto* const point = qobject_cast<RallyPoint*>(_planMasterController()->rallyPointController()->points()->get(0));
    QVERIFY(point);
    point->setAltitudeFrame(static_cast<QGroundControlQmlGlobal::AltitudeFrame>(frame));
    point->altitude()->setRawValue(altitude);

    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    QObject* const surfaceModel = map->property("surfaceModel").value<QObject*>();
    QVERIFY(surfaceModel);
    MissionController* const controller = _missionController();
    QVERIFY(controller);
    const auto expectedAltitude = [&]() {
        switch (frame) {
        case QGroundControlQmlGlobal::AltitudeFrameAbsolute:
            return altitude;
        case QGroundControlQmlGlobal::AltitudeFrameTerrain: {
            double terrainHeight = qQNaN();
            QMetaObject::invokeMethod(surfaceModel, "terrainHeightAt", Q_RETURN_ARG(double, terrainHeight), Q_ARG(QGeoCoordinate, point->coordinate()));
            return terrainHeight + altitude;
        }
        default:
            return controller->plannedHomePosition().altitude() + altitude;
        }
    };
    const auto markerAltitude = [&]() { return marker->property("coordinate").value<QGeoCoordinate>().altitude(); };
    QVERIFY2(waitForCondition([&] { return qAbs(markerAltitude() - expectedAltitude()) < 0.01; }, TestTimeout::mediumMs(), QStringLiteral("marker altitude")),
             qPrintable(QStringLiteral("Marker drawn at %1 m instead of %2 m").arg(markerAltitude()).arg(expectedAltitude())));
}

void PlanRallyUITest::_testGeoMapRallyGroundMarkingMatchesMarkerSize_data()
{
    QTest::addColumn<int>("firmwareClass");
    QTest::addColumn<QString>("markingName");
    QTest::addColumn<double>("altitude");  // NaN: the default altitude
    QTest::addColumn<double>("zoomLevel");

    QTest::newRow("px4 ground circle") << int(QGCMAVLink::FirmwareClassPX4) << QStringLiteral("geoMapGroundMarkerCircle") << qQNaN() << 15.0;
    QTest::newRow("ardupilot drop shadow") << int(QGCMAVLink::FirmwareClassArduPilot) << QStringLiteral("geoMapDropShadow") << qQNaN() << 15.0;
    // The shadow is much farther from the camera than the marker it belongs to
    QTest::newRow("ardupilot drop shadow under a high point close up") << int(QGCMAVLink::FirmwareClassArduPilot) << QStringLiteral("geoMapDropShadow") << 400.0 << 18.0;
}

void PlanRallyUITest::_testGeoMapRallyGroundMarkingMatchesMarkerSize()
{
    QFETCH(int, firmwareClass);
    QFETCH(QString, markingName);
    QFETCH(double, altitude);
    QFETCH(double, zoomLevel);

    if ((firmwareClass == QGCMAVLink::FirmwareClassArduPilot) && !apmFirmwareSupported()) {
        QSKIP("ArduPilot firmware support is not built");
    }
    Fact* const firmwareFact = SettingsManager::instance()->appSettings()->offlineEditingFirmwareClass();
    firmwareFact->setRawValue(firmwareClass);

    QQuickItem* marker = nullptr;
    QVERIFY_NO_FAILURE(_addGeoMapRallyPoint(marker));

    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    auto* const point = qobject_cast<RallyPoint*>(_planMasterController()->rallyPointController()->points()->get(0));
    QVERIFY(point);
    if (!qIsNaN(altitude)) {
        point->altitude()->setRawValue(altitude);
    }
    QVERIFY(map->setProperty("zoomLevel", zoomLevel));
    QVERIFY(map->setProperty("center", QVariant::fromValue(point->coordinate())));
    auto* const camera = map->findChild<GeoMapCamera*>(QStringLiteral("geoMapCamera"));
    QVERIFY2(camera, "GeoMapCamera not found");
    camera->setMode(GeoMapCamera::Mode::Mode3D);
    QVERIFY2(waitForCondition([&] { return qFuzzyCompare(camera->tilt(), GeoMapCamera::kDefault3DTilt); }, TestTimeout::mediumMs(), QStringLiteral("3D transition")),
             "The camera did not finish the transition to 3D");

    const QList<QQuickItem*> markings = findGeoMapItems(marker, markingName);
    QVERIFY2(!markings.isEmpty(), qPrintable(QStringLiteral("No %1 under the rally marker").arg(markingName)));
    auto* const path = markings.first()->findChild<GeoMapProjectedPath*>();
    QVERIFY(path);

    // Its across-the-view width is not foreshortened by the tilt, so it matches the marker diameter
    const auto markingWidth = [&]() {
        const QVariantList points = path->screenPoints();
        if (points.isEmpty()) {
            return 0.0;
        }
        qreal minX = points.first().toPointF().x();
        qreal maxX = minX;
        for (const QVariant& point : points) {
            minX = std::min(minX, point.toPointF().x());
            maxX = std::max(maxX, point.toPointF().x());
        }
        return maxX - minX;
    };
    const qreal markerSize = marker->property("_indicatorSize").toReal();
    QVERIFY(markerSize > 0);
    QVERIFY2(waitForCondition([&] { return qAbs(markingWidth() - markerSize) < markerSize * 0.1; }, TestTimeout::mediumMs(), QStringLiteral("marking size")),
             qPrintable(QStringLiteral("%1 is %2 px wide, the marker %3 px").arg(markingName).arg(markingWidth()).arg(markerSize)));
}

void PlanRallyUITest::_testRallyTabListsSelectsAndDeletesPoints()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());
    QVERIFY_NO_FAILURE(_setHome());

    RallyPointController* const rally = _planMasterController()->rallyPointController();
    QVERIFY2(rally->supported(), "Offline vehicle should support rally points");

    QVERIFY2(_selectTab(QStringLiteral("rally")), "Failed to open the Rally tab");
    QVERIFY_NO_FAILURE(verifyVisibility(QStringLiteral("planPanel_rallyInspector_title"), false, QStringLiteral("no inspector without points")));

    // Map clicks on the Rally tab add points and select the newest
    QVERIFY_NO_FAILURE(_clickMap(0.3, 0.4));
    QVERIFY_NO_FAILURE(_clickMap(0.3, 0.6));
    QVERIFY2(waitForCondition([&] { return rally->points()->count() == 2; }, TestTimeout::mediumMs(), QStringLiteral("points added")), "Map clicks did not add rally points");
    verifyVisibility(QStringLiteral("planPanel_rallyRow_0"), true, QStringLiteral("first row"));
    verifyVisibility(QStringLiteral("planPanel_rallyRow_1"), true, QStringLiteral("second row"));
    verifyProperty(QStringLiteral("planPanel_rallyRow_1"), "selected", true, QStringLiteral("newest point selected"));
    QVERIFY_NO_FAILURE(verifyText(QStringLiteral("planPanel_rallyInspector_title"), QStringLiteral("Rally Point 2"), QStringLiteral("newest title")));

    QVERIFY2(clickButton(QStringLiteral("planPanel_rallyRow_0")), "Failed to click the first row");
    QVERIFY2(waitForCondition([&] { return rally->currentRallyPoint() == rally->points()->get(0); }, TestTimeout::mediumMs(), QStringLiteral("row selects point")),
             "Clicking a rally row did not select the point");
    verifyProperty(QStringLiteral("planPanel_rallyRow_0"), "selected", true, QStringLiteral("clicked row selected"));
    verifyProperty(QStringLiteral("planPanel_rallyRow_1"), "selected", false, QStringLiteral("other row deselected"));
    QVERIFY_NO_FAILURE(verifyText(QStringLiteral("planPanel_rallyInspector_title"), QStringLiteral("Rally Point 1"), QStringLiteral("clicked title")));

    QVERIFY2(clickButton(QStringLiteral("planPanel_rallyInspector_delete")), "Failed to delete the point");
    QVERIFY2(waitForCondition([&] { return rally->points()->count() == 1; }, TestTimeout::mediumMs(), QStringLiteral("point deleted")), "Delete did not remove the rally point");
    QVERIFY2(waitForCondition([&] { return !findVisibleItem(_rootItem, QStringLiteral("planPanel_rallyRow_1"), 0); }, TestTimeout::mediumMs(), QStringLiteral("row removed")),
             "Deleted point still has a row");

    // The inspector closes when the last point goes
    QVERIFY2(clickButton(QStringLiteral("planPanel_rallyInspector_delete")), "Failed to delete the last point");
    QVERIFY2(waitForCondition([&] { return rally->points()->count() == 0; }, TestTimeout::mediumMs(), QStringLiteral("last point deleted")),
             "Delete did not remove the last rally point");
    verifyVisibility(QStringLiteral("planPanel_rallyInspector_title"), false, QStringLiteral("inspector closed"));
}

void PlanRallyUITest::_testRallyInspectorStepsInDrillIn()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());
    QVERIFY_NO_FAILURE(_setHome());

    RallyPointController* const rally = _planMasterController()->rallyPointController();
    QVERIFY2(_selectTab(QStringLiteral("rally")), "Failed to open the Rally tab");
    for (int i = 0; i < 3; i++) {
        QVERIFY_NO_FAILURE(_clickMap(0.25 + (0.05 * i), 0.3 + (0.1 * i)));
    }
    QVERIFY2(waitForCondition([&] { return rally->points()->count() == 3; }, TestTimeout::mediumMs(), QStringLiteral("points added")), "Map clicks did not add rally points");

    QQuickItem* const listInspector = findItem(_rootItem, QStringLiteral("planPanel_rallyListInspector"));
    QVERIFY(listInspector);
    listInspector->setProperty("layoutModeOverride", QStringLiteral("drillIn"));
    verifyVisibility(QStringLiteral("planPanel_rallyList"), true, QStringLiteral("list first in drill-in"));
    QVERIFY_NO_FAILURE(verifyVisibility(QStringLiteral("planPanel_rallyInspector_title"), false, QStringLiteral("inspector hidden in drill-in")));

    QVERIFY2(clickButton(QStringLiteral("planPanel_rallyRow_1")), "Failed to open the middle point");
    verifyText(QStringLiteral("planPanel_rallyInspector_title"), QStringLiteral("Rally Point 2"), QStringLiteral("middle point opened"));
    verifyVisibility(QStringLiteral("planPanel_rallyList"), false, QStringLiteral("list hidden while inspecting"));

    QVERIFY2(clickButton(QStringLiteral("planPanel_rallyInspector_next")), "Failed to step forward");
    verifyText(QStringLiteral("planPanel_rallyInspector_title"), QStringLiteral("Rally Point 3"), QStringLiteral("stepped forward"));
    verifyEnabled(QStringLiteral("planPanel_rallyInspector_next"), false, QStringLiteral("no point after the last"));
    QVERIFY2(clickButton(QStringLiteral("planPanel_rallyInspector_previous")), "Failed to step back");
    QVERIFY2(clickButton(QStringLiteral("planPanel_rallyInspector_previous")), "Failed to step back to the first");
    verifyText(QStringLiteral("planPanel_rallyInspector_title"), QStringLiteral("Rally Point 1"), QStringLiteral("stepped to first"));
    verifyEnabled(QStringLiteral("planPanel_rallyInspector_previous"), false, QStringLiteral("no point before the first"));
    QCOMPARE(rally->currentRallyPoint(), rally->points()->get(0));
    QVERIFY_NO_FAILURE();

    QVERIFY2(clickButton(QStringLiteral("planPanel_rallyInspector_back")), "Failed to go back");
    verifyVisibility(QStringLiteral("planPanel_rallyList"), true, QStringLiteral("list after back"));
    QVERIFY_NO_FAILURE(verifyVisibility(QStringLiteral("planPanel_rallyInspector_title"), false, QStringLiteral("inspector after back")));

    // An invalid field keeps the inspector open until it is corrected
    QVERIFY2(clickButton(QStringLiteral("planPanel_rallyRow_0")), "Failed to reopen the first point");
    verifyText(QStringLiteral("planPanel_rallyInspector_title"), QStringLiteral("Rally Point 1"), QStringLiteral("first point reopened"));
    verifyVisibility(QStringLiteral("rallyPointAltitudeField"), true, QStringLiteral("altitude field"));
    verifyVisibility(QStringLiteral("rallyPointAltitudeFrameCombo"), true, QStringLiteral("altitude frame selector"));
    verifyVisibility(QStringLiteral("rallyPointAltitudeHelp"), true, QStringLiteral("altitude help"));
    QQuickItem* const field = findItem(_rootItem, QStringLiteral("planPanel_rallyField_0"));
    QVERIFY(field);
    QObject* const textField = field->property("textField").value<QObject*>();
    QVERIFY(textField);
    QObject* const fact = textField->property("fact").value<QObject*>();
    QVERIFY(fact);
    const QVariant validText = fact->property("valueString");
    QVERIFY2(enterInvalidValue(textField), "Non-numeric value was accepted");

    QVERIFY2(clickButton(QStringLiteral("planPanel_rallyInspector_back")), "Failed to click Back");
    verifyVisibility(QStringLiteral("planPanel_rallyInspector_title"), true, QStringLiteral("back blocked by the invalid field"));
    QVERIFY2(clickButton(QStringLiteral("planPanel_rallyInspector_next")), "Failed to click Next");
    verifyText(QStringLiteral("planPanel_rallyInspector_title"), QStringLiteral("Rally Point 1"), QStringLiteral("step blocked by the invalid field"));
    QVERIFY_NO_FAILURE(_clickMap(0.3, 0.4));
    QCOMPARE(rally->currentRallyPoint(), rally->points()->get(0));
    QCOMPARE(rally->points()->count(), 3);
    listInspector->setProperty("layoutModeOverride", QStringLiteral("split"));
    listInspector->setProperty("layoutModeOverride", QStringLiteral("drillIn"));
    QVERIFY_NO_FAILURE(verifyVisibility(QStringLiteral("planPanel_rallyInspector_title"), true, QStringLiteral("inspector kept when entering drill-in")));

    QVERIFY(restoreValidValue(textField, validText));
    QVERIFY2(clickButton(QStringLiteral("planPanel_rallyInspector_back")), "Failed to go back after correcting");
    verifyVisibility(QStringLiteral("planPanel_rallyList"), true, QStringLiteral("list after correcting"));
}
