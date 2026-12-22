#include "PlanComplexItemUITest.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <QtCore/QList>
#include <QtCore/QMap>
#include <QtCore/QMetaObject>
#include <QtCore/QObject>
#include <QtCore/QVariant>
#include <QtCore/QVariantList>
#include <QtCore/QtNumeric>
#include <QtPositioning/QGeoCoordinate>
#include <QtQml/QJSValue>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>

#include "CameraCalc.h"
#include "CorridorScanComplexItem.h"
#include "DrapedPolygonGeometry.h"
#include "Fact.h"
#include "FlightPathGeometry.h"
#include "GeoMapCamera.h"
#include "GeoMapProjectedPath.h"
#include "GeoScene.h"
#include "MissionController.h"
#include "MissionItem.h"
#include "QGCMapPolygon.h"
#include "QGroundControlQmlGlobal.h"
#include "QmlObjectListModel.h"
#include "StructureScanComplexItem.h"
#include "SurfacePatchModel.h"
#include "TileMath.h"
#include "TransectStyleComplexItem.h"
#include "VisualMissionItem.h"

UT_REGISTER_TEST(PlanComplexItemUITest, TestLabel::Integration, TestLabel::MissionManager)

namespace {

using PlanPanelUI::findGeoMapItems;
using PlanPanelUI::itemWindowCenter;
using PlanPanelUI::kWaypointButton;
using PlanPanelUI::setSquareArea;

const char* kTransectVisuals = "geoMapTransectStyleVisuals";
const char* kStructureScanVisuals = "geoMapStructureScanVisual";
const char* kPolygonToolbar = "geoMapPolygonToolbar";
const char* kPolygonVertexHandle = "geoMapPolygonVertexHandle";
const char* kPolylineToolbar = "geoMapPolylineToolbar";
const char* kPolylineVertexHandle = "geoMapPolylineVertexHandle";

/// The visible GeoMapMissionLabel of \a map that shows \a index; null if none
QQuickItem* visibleGeoMapMissionLabel(QQuickItem* map, int index)
{
    for (QQuickItem* const label : findGeoMapItems(map, QStringLiteral("geoMapMissionLabel"))) {
        if (label->isVisible() && label->property("index").toInt() == index) {
            return label;
        }
    }
    return nullptr;
}

int visibleGeoMapItemCount(QQuickItem* map, const QString& objectName)
{
    QList<QQuickItem*> items = findGeoMapItems(map, objectName);
    items.removeIf([](QQuickItem* item) { return !item->isVisible(); });
    return items.count();
}

}  // namespace

void PlanComplexItemUITest::_addGeoMapComplexItem(const QString& itemName, VisualMissionItem*& item, const QString& visualsObjectName)
{
    QVERIFY_NO_FAILURE(_startPlanPanel());

    QVERIFY_NO_FAILURE(_buildMission(1));

    MissionController* const controller = _missionController();
    QVERIFY(controller);
    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    item = controller->insertComplexMissionItem(itemName, map->property("center").value<QGeoCoordinate>(), controller->visualItems()->count(), true /* makeCurrentItem */);
    QVERIFY2(item, qPrintable(QStringLiteral("The %1 was not inserted").arg(itemName)));
    QVERIFY2(waitForCondition(
                 [&] {
                     const auto visuals = findGeoMapItems(map, visualsObjectName);
                     return !visuals.isEmpty() && isItemLoaded(visuals.first());
                 },
                 TestTimeout::mediumMs(), QStringLiteral("item visuals")),
             qPrintable(QStringLiteral("The %1 has no visuals on the GeoMap").arg(itemName)));
}

void PlanComplexItemUITest::_addGeoMapSurvey(TransectStyleComplexItem*& survey)
{
    VisualMissionItem* item = nullptr;
    QVERIFY_NO_FAILURE(_addGeoMapComplexItem(QStringLiteral("Survey"), item, QLatin1String(kTransectVisuals)));
    survey = qobject_cast<TransectStyleComplexItem*>(item);
    QVERIFY2(survey, "The Survey is not a transect style item");
}

void PlanComplexItemUITest::_testGeoMapItemPolygonIsEditedOnlyWhileCurrent_data()
{
    QTest::addColumn<QString>("itemName");
    QTest::addColumn<QString>("polygonProperty");
    QTest::addColumn<QString>("visualsName");

    QTest::newRow("survey area") << QStringLiteral("Survey") << QStringLiteral("surveyAreaPolygon") << QString::fromLatin1(kTransectVisuals);
    QTest::newRow("structure polygon") << QStringLiteral("Structure Scan") << QStringLiteral("structurePolygon") << QString::fromLatin1(kStructureScanVisuals);
}

void PlanComplexItemUITest::_testGeoMapItemPolygonIsEditedOnlyWhileCurrent()
{
    QFETCH(QString, itemName);
    QFETCH(QString, polygonProperty);
    QFETCH(QString, visualsName);

    VisualMissionItem* item = nullptr;
    QVERIFY_NO_FAILURE(_addGeoMapComplexItem(itemName, item, visualsName));

    MissionController* const controller = _missionController();
    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    auto* const polygon = qobject_cast<QGCMapPolygon*>(item->property(qPrintable(polygonProperty)).value<QObject*>());
    QVERIFY2(polygon, "The item has no polygon to edit");
    const auto vertexHandles = [&] { return visibleGeoMapItemCount(map, QLatin1String(kPolygonVertexHandle)); };

    // A new item has no polygon: the polygon tools are what gives it one
    QCOMPARE(polygon->count(), 0);
    QVERIFY2(findVisibleItem(_rootItem, QLatin1String(kPolygonToolbar)), "The current item has no polygon tools");

    setSquareArea(polygon, map->property("center").value<QGeoCoordinate>(), 200);
    QVERIFY2(
        waitForCondition([&] { return vertexHandles() == 4; }, TestTimeout::mediumMs(), QStringLiteral("vertex handles")), "The polygon of the current item has no vertex handles");

    // Another item is edited
    controller->setCurrentPlanViewSeqNum(item->sequenceNumber() - 1, true /* force */);
    QVERIFY(!item->isCurrentItem());
    QVERIFY2(waitForCondition([&] { return vertexHandles() == 0; }, TestTimeout::mediumMs(), QStringLiteral("vertex handles hidden")),
             "The polygon of an item that is not current can be edited");
    QVERIFY_NO_FAILURE(verifyVisibility(QLatin1String(kPolygonToolbar), false, QStringLiteral("polygon tools of an item not current")));

    // Its entry marker selects the item, as a waypoint marker does
    QVERIFY2(clickButton(QLatin1String(kWaypointButton)), "Failed to disarm the Waypoint tool");
    QQuickItem* entryMarker = nullptr;
    QVERIFY2(waitForCondition(
                 [&] {
                     entryMarker = visibleGeoMapMissionLabel(map, item->sequenceNumber());
                     return entryMarker != nullptr;
                 },
                 TestTimeout::mediumMs(), QStringLiteral("entry marker")),
             "The item has no entry marker");
    QTest::mouseClick(_window, Qt::LeftButton, Qt::NoModifier, itemWindowCenter(entryMarker));
    QVERIFY2(
        waitForCondition([&] { return item->isCurrentItem(); }, TestTimeout::mediumMs(), QStringLiteral("item selected")), "Clicking the entry marker did not select the item");
    QVERIFY2(waitForCondition([&] { return vertexHandles() == 4; }, TestTimeout::mediumMs(), QStringLiteral("vertex handles again")),
             "The polygon of the item selected again has no vertex handles");

    // Off the Mission tab no mission item is edited
    QVERIFY2(_selectTab(QStringLiteral("fence")), "Failed to open the Fence tab");
    QVERIFY2(waitForCondition([&] { return vertexHandles() == 0; }, TestTimeout::mediumMs(), QStringLiteral("vertex handles hidden")),
             "The polygon can be edited outside the mission layer");
    verifyVisibility(QLatin1String(kPolygonToolbar), false, QStringLiteral("polygon tools off the Mission tab"));
}

void PlanComplexItemUITest::_testGeoMapSurveyShowsAllTransectsOnlyWhileCurrent()
{
    TransectStyleComplexItem* survey = nullptr;
    QVERIFY_NO_FAILURE(_addGeoMapSurvey(survey));

    MissionController* const controller = _missionController();
    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    const auto visuals = findGeoMapItems(map, QLatin1String(kTransectVisuals));
    QCOMPARE(visuals.count(), 1);
    auto* const transects = visuals.first()->findChild<GeoMapProjectedPath*>(QStringLiteral("geoMapTransects"));
    QVERIFY2(transects, "The survey visuals draw no transects");
    const auto drawnPoints = [&] {
        qsizetype points = 0;
        const QVariantList lines = transects->screenLines();
        for (const QVariant& line : lines) {
            points += line.toList().count();
        }
        return points;
    };
    const auto arrows = [&] { return visibleGeoMapItemCount(map, QStringLiteral("geoMapTransectArrow")); };

    QCOMPARE(drawnPoints(), 0);
    survey->turnAroundDistance()->setRawValue(10);
    setSquareArea(survey->surveyAreaPolygon(), map->property("center").value<QGeoCoordinate>(), 400);
    // Four transects, each with its turnarounds: enough for every direction arrow
    QVERIFY2(waitForCondition([&] { return survey->visualTransectPoints().count() >= 4 * 4; }, TestTimeout::mediumMs(), QStringLiteral("transects built")),
             "The survey area did not get enough transects");
    const int pointCount = survey->visualTransectPoints().count();
    QVERIFY2(waitForCondition([&] { return drawnPoints() == pointCount; }, TestTimeout::mediumMs(), QStringLiteral("all transects")),
             qPrintable(QStringLiteral("%1 of the %2 transect points of the current survey are drawn").arg(drawnPoints()).arg(pointCount)));
    QVERIFY2(waitForCondition([&] { return arrows() == 4; }, TestTimeout::mediumMs(), QStringLiteral("direction arrows")),
             "The transects of the current survey have no direction arrows");

    // A survey that is not current only shows how it is entered and left
    controller->setCurrentPlanViewSeqNum(survey->sequenceNumber() - 1, true /* force */);
    QVERIFY2(waitForCondition([&] { return drawnPoints() == 4; }, TestTimeout::mediumMs(), QStringLiteral("entry and exit transects")),
             qPrintable(QStringLiteral("%1 transect points of a survey that is not current are drawn").arg(drawnPoints())));
    QCOMPARE(arrows(), 0);

    // Without turnarounds the mission path already enters and leaves at the area
    survey->turnAroundDistance()->setRawValue(0);
    QVERIFY2(waitForCondition([&] { return drawnPoints() == 0; }, TestTimeout::mediumMs(), QStringLiteral("no transects")),
             "A survey without turnarounds that is not current draws transects");
}

void PlanComplexItemUITest::_testGeoMapSurveyTransectsFollowTheTerrainTheVehicleDoes()
{
    TransectStyleComplexItem* survey = nullptr;
    QVERIFY_NO_FAILURE(_addGeoMapSurvey(survey));

    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    auto* const surface = map->findChild<SurfacePatchModel*>(QStringLiteral("geoMapPatchModel"));
    QVERIFY2(surface, "The map has no surface model");
    // Hills, without terrain data to fetch
    surface->setDebugHills(true);
    const auto visuals = findGeoMapItems(map, QLatin1String(kTransectVisuals));
    QCOMPARE(visuals.count(), 1);
    auto* const transects = visuals.first()->findChild<GeoMapProjectedPath*>(QStringLiteral("geoMapTransects"));
    QVERIFY2(transects, "The survey visuals draw no transects");

    setSquareArea(survey->surveyAreaPolygon(), map->property("center").value<QGeoCoordinate>(), 1000);
    QVERIFY2(waitForCondition([&] { return survey->visualTransectPoints().count() >= 4; }, TestTimeout::mediumMs(), QStringLiteral("transects built")),
             "The survey area did not get transects");
    const int pointCount = survey->visualTransectPoints().count();
    QVERIFY2(waitForCondition([&] { return transects->coordinates().count() == pointCount; }, TestTimeout::mediumMs(), QStringLiteral("level transects")),
             "A level survey is not drawn straight through its transect points");

    // The vehicle follows the terrain between the ends of a transect, which is all the plan has
    survey->cameraCalc()->setDistanceMode(QGroundControlQmlGlobal::AltitudeFrameTerrain);
    QVERIFY2(waitForCondition([&] { return transects->coordinates().count() > (pointCount * 4); }, TestTimeout::mediumMs(), QStringLiteral("transects over the terrain")),
             "A terrain frame survey is drawn straight between its transect points");
    const double distanceToSurface = survey->cameraCalc()->distanceToSurface()->rawValue().toDouble();
    // Highest above lowest drawn point, or -1 when a point is not at the survey's height over the terrain under it
    const auto climb = [&] {
        double lowest = qInf();
        double highest = -qInf();
        const QVariantList drawn = transects->coordinates();
        for (const QVariant& variant : drawn) {
            const QGeoCoordinate point = variant.value<QGeoCoordinate>();
            if (qAbs(point.altitude() - (surface->terrainDataHeightAt(point) + distanceToSurface)) > 0.01) {
                return -1.0;
            }
            lowest = qMin(lowest, point.altitude());
            highest = qMax(highest, point.altitude());
        }
        return highest - lowest;
    };
    // The terrain data arrives after the survey is drawn
    QVERIFY2(waitForCondition([&] { return climb() > 5.0; }, TestTimeout::mediumMs(), QStringLiteral("transects over the hills")),
             qPrintable(QStringLiteral("The transects climb %1 m over the hills (-1: not at the survey's height)").arg(climb())));

    // A direction arrow is on a leg of the line as it is drawn over the hills, not on the straight line between the
    // ends of its transect. Counts the arrows, or -1 when one is elsewhere.
    const auto arrowsOnDrawnLegs = [&] {
        const QVariantList drawn = transects->coordinates();
        const auto samePoint = [](const QGeoCoordinate& a, const QGeoCoordinate& b) { return (a.distanceTo(b) < 0.01) && (qAbs(a.altitude() - b.altitude()) < 0.01); };
        int arrows = 0;
        for (const QQuickItem* const arrow : findGeoMapItems(map, QStringLiteral("geoMapTransectArrow"))) {
            if (!arrow->isVisible()) {
                continue;
            }
            const QGeoCoordinate from = arrow->property("fromCoord").value<QGeoCoordinate>();
            const QGeoCoordinate to = arrow->property("toCoord").value<QGeoCoordinate>();
            bool onLeg = false;
            for (qsizetype i = 0; ((i + 1) < drawn.count()) && !onLeg; i++) {
                onLeg = samePoint(drawn[i].value<QGeoCoordinate>(), from) && samePoint(drawn[i + 1].value<QGeoCoordinate>(), to);
            }
            if (!onLeg) {
                return -1;
            }
            arrows++;
        }
        return arrows;
    };
    QVERIFY2(waitForCondition([&] { return arrowsOnDrawnLegs() > 0; }, TestTimeout::mediumMs(), QStringLiteral("arrows on the transects")),
             qPrintable(QStringLiteral("%1 direction arrows are on the drawn transects (-1: one is off them)").arg(arrowsOnDrawnLegs())));

    // The mission path arrives at the survey in the air where its first transect starts, not at the survey's height
    // above the terrain taken as an altitude
    QQuickItem* const missionPath = findVisibleItem(_rootItem, QStringLiteral("geoMapMissionPath"));
    QVERIFY(missionPath);
    const QGeoCoordinate entry = survey->entryCoordinate();
    const auto entryHeightAboveTerrain = [&] {
        const QVariantList points = missionPath->property("_routePoints").toList();
        for (const QVariant& point : points) {
            const QGeoCoordinate coordinate = point.toMap().value(QStringLiteral("coordinate")).value<QGeoCoordinate>();
            if (coordinate.distanceTo(entry) < 0.5) {
                return coordinate.altitude() - surface->terrainDataHeightAt(entry);
            }
        }
        return qQNaN();
    };
    QCOMPARE_GT(surface->terrainDataHeightAt(entry), distanceToSurface);
    QVERIFY2(waitForCondition([&] { return qAbs(entryHeightAboveTerrain() - distanceToSurface) < 0.01; }, TestTimeout::mediumMs(), QStringLiteral("path to the survey entry")),
             qPrintable(QStringLiteral("The mission path reaches the survey %1 m above the terrain").arg(entryHeightAboveTerrain())));
}

void PlanComplexItemUITest::_testGeoMapMissionPathIsNotDrawnAcrossAComplexItem()
{
    TransectStyleComplexItem* survey = nullptr;
    QVERIFY_NO_FAILURE(_addGeoMapSurvey(survey));

    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    setSquareArea(survey->surveyAreaPolygon(), map->property("center").value<QGeoCoordinate>(), 400);
    QVERIFY2(waitForCondition([&] { return survey->visualTransectPoints().count() >= 4; }, TestTimeout::mediumMs(), QStringLiteral("transects built")),
             "The survey area did not get transects");

    QQuickItem* const missionPath = findVisibleItem(_rootItem, QStringLiteral("geoMapMissionPath"));
    QVERIFY(missionPath);
    auto* const geometry = qobject_cast<FlightPathGeometry*>(missionPath->property("_geometry").value<QObject*>());
    QVERIFY(geometry);
    const auto drawnPath = [&] {
        QVariant path;
        QMetaObject::invokeMethod(missionPath, "_expandedPath", Q_RETURN_ARG(QVariant, path));
        if (path.metaType() == QMetaType::fromType<QJSValue>()) {
            path = path.value<QJSValue>().toVariant();
        }
        return path.toMap().value(QStringLiteral("coordinates")).toList();
    };
    // The vehicle flies the transects from the entry to the exit, which the survey draws: the path ends at the one
    // and starts again at the other. -1 while it does not.
    const auto pointsDrawnAroundTheBreak = [&] {
        const QVariantList path = drawnPath();
        for (qsizetype i = 1; (i + 1) < path.count(); i++) {
            if (!path[i].value<QGeoCoordinate>().isValid()) {
                const bool atEntry = path[i - 1].value<QGeoCoordinate>().distanceTo(survey->entryCoordinate()) < 0.5;
                const bool atExit = path[i + 1].value<QGeoCoordinate>().distanceTo(survey->exitCoordinate()) < 0.5;
                return (atEntry && atExit) ? static_cast<int>(path.count() - 1) : -1;
            }
        }
        return -1;
    };
    QVERIFY2(waitForCondition(
                 [&] {
                     const int points = pointsDrawnAroundTheBreak();
                     return (points > 0) && (geometry->pointCount() == points);
                 },
                 TestTimeout::mediumMs(), QStringLiteral("path broken at the survey")),
             "The mission path is drawn from the entry of the survey to its exit");
}

void PlanComplexItemUITest::_testGeoMapTraceClicksOnlyAddVerticesOfTheTracedShape_data()
{
    QTest::addColumn<QString>("itemName");
    QTest::addColumn<QString>("shapeProperty");
    QTest::addColumn<QString>("traceButton");
    QTest::addColumn<QString>("visualsName");

    QTest::newRow("survey area") << QStringLiteral("Survey") << QStringLiteral("surveyAreaPolygon") << QStringLiteral("geoMapPolygonTrace")
                                 << QString::fromLatin1(kTransectVisuals);
    QTest::newRow("corridor centerline") << QStringLiteral("Corridor Scan") << QStringLiteral("corridorPolyline") << QStringLiteral("geoMapPolylineTrace")
                                         << QString::fromLatin1(kTransectVisuals);
    QTest::newRow("structure polygon") << QStringLiteral("Structure Scan") << QStringLiteral("structurePolygon") << QStringLiteral("geoMapPolygonTrace")
                                       << QString::fromLatin1(kStructureScanVisuals);
}

void PlanComplexItemUITest::_testGeoMapTraceClicksOnlyAddVerticesOfTheTracedShape()
{
    QFETCH(QString, itemName);
    QFETCH(QString, shapeProperty);
    QFETCH(QString, traceButton);
    QFETCH(QString, visualsName);

    VisualMissionItem* item = nullptr;
    QVERIFY_NO_FAILURE(_addGeoMapComplexItem(itemName, item, visualsName));

    MissionController* const controller = _missionController();
    QObject* const shape = item->property(qPrintable(shapeProperty)).value<QObject*>();
    QVERIFY2(shape, "The item has no shape to trace");
    const auto vertexCount = [shape] { return shape->property("count").toInt(); };
    const auto tracing = [shape] { return shape->property("traceMode").toBool(); };
    QQuickItem* const planView = findVisibleItem(_rootItem, QStringLiteral("mainView_plan"));
    QVERIFY(planView);
    QVERIFY2(planView->property("_addWaypointOnClick").toBool(), "The Waypoint tool must be armed");
    const int itemCount = controller->visualItems()->count();

    // The markers of a corridor are at the ends of its centerline: under the handles of its vertices unless it is wide
    if (Fact* const corridorWidth = item->property("corridorWidth").value<Fact*>()) {
        corridorWidth->setRawValue(400.0);
    }

    QVERIFY2(clickButton(traceButton), "Failed to click Trace");
    QVERIFY2(waitForCondition(tracing, TestTimeout::mediumMs(), QStringLiteral("tracing")), "Trace did not start tracing the shape");
    const QList<QPointF> fractions = {QPointF(0.45, 0.45), QPointF(0.55, 0.45), QPointF(0.5, 0.55)};
    for (int i = 0; i < fractions.count(); i++) {
        _clickMap(fractions[i].x(), fractions[i].y());
        QVERIFY2(waitForCondition([&] { return vertexCount() == i + 1; }, TestTimeout::mediumMs(), QStringLiteral("traced")), "A map click did not add a vertex to the shape");
    }
    QCOMPARE(controller->visualItems()->count(), itemCount);
    QVERIFY2(item->isCurrentItem(), "Tracing moved the selection off the item");

    // PR 15546 review: the item gets its markers while it is traced, which must not take the clicks of the trace
    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    QQuickItem* marker = nullptr;
    QVERIFY2(waitForCondition(
                 [&] {
                     marker = visibleGeoMapMissionLabel(map, item->sequenceNumber());
                     return marker != nullptr;
                 },
                 TestTimeout::mediumMs(), QStringLiteral("item marker")),
             "The traced item has no marker");
    QTest::mouseClick(_window, Qt::LeftButton, Qt::NoModifier, itemWindowCenter(marker));
    QVERIFY2(waitForCondition([&] { return vertexCount() == fractions.count() + 1; }, TestTimeout::mediumMs(), QStringLiteral("traced on marker")),
             "A click on a marker of the item did not add a vertex to the shape");
    // Nor the home marker, or the split button of the leg that now arrives at the item
    QQuickItem* const homeMarker = findVisibleItem(_rootItem, QStringLiteral("planView_homeMarker"));
    QVERIFY(homeMarker);
    const int tracedCount = fractions.count() + 2;
    QTest::mouseClick(_window, Qt::LeftButton, Qt::NoModifier, itemWindowCenter(homeMarker));
    QVERIFY2(waitForCondition([&] { return vertexCount() == tracedCount; }, TestTimeout::mediumMs(), QStringLiteral("traced on home")),
             "A click on the home marker did not add a vertex to the shape");
    const QString splitIndicatorName = QStringLiteral("geoMapMissionSplitIndicator");
    QCOMPARE(visibleGeoMapItemCount(map, splitIndicatorName), 0);
    QCOMPARE(controller->visualItems()->count(), itemCount);
    QVERIFY2(item->isCurrentItem(), "Tracing over the markers moved the selection off the item");

    QVERIFY2(clickButton(traceButton), "Failed to click Done Tracing");
    QVERIFY2(waitForCondition([&] { return !tracing(); }, TestTimeout::mediumMs(), QStringLiteral("tracing done")), "Done Tracing did not end tracing");
    QCOMPARE(vertexCount(), tracedCount);
    QVERIFY2(waitForCondition([&] { return visibleGeoMapItemCount(map, splitIndicatorName) == 1; }, TestTimeout::mediumMs(), QStringLiteral("split indicator")),
             "The leg to the traced item has no split button once the trace is done");

    // The Waypoint tool takes the map clicks again
    _clickMap(0.6, 0.65);
    QVERIFY2(waitForCondition([&] { return controller->visualItems()->count() == itemCount + 1; }, TestTimeout::mediumMs(), QStringLiteral("waypoint added")),
             "A map click after tracing did not add a waypoint");
    QCOMPARE(vertexCount(), tracedCount);
}

void PlanComplexItemUITest::_addGeoMapCorridorScan(CorridorScanComplexItem*& corridor)
{
    VisualMissionItem* item = nullptr;
    QVERIFY_NO_FAILURE(_addGeoMapComplexItem(QStringLiteral("Corridor Scan"), item, QLatin1String(kTransectVisuals)));
    corridor = qobject_cast<CorridorScanComplexItem*>(item);
    QVERIFY2(corridor, "The Corridor Scan is not a corridor scan item");
}

void PlanComplexItemUITest::_testGeoMapCorridorCenterlineIsEditedOnlyWhileCurrent()
{
    CorridorScanComplexItem* corridor = nullptr;
    QVERIFY_NO_FAILURE(_addGeoMapCorridorScan(corridor));

    MissionController* const controller = _missionController();
    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    QGCMapPolyline* const centerline = corridor->corridorPolyline();
    const auto vertexHandles = [&] { return visibleGeoMapItemCount(map, QLatin1String(kPolylineVertexHandle)); };

    // A new corridor has no centerline: the polyline tools are what gives it one, and the area polygon that follows
    // the centerline brings no polygon tools of its own
    QCOMPARE(centerline->count(), 0);
    QVERIFY2(findVisibleItem(_rootItem, QLatin1String(kPolylineToolbar)), "The current corridor has no polyline tools");
    QVERIFY_NO_FAILURE(verifyVisibility(QLatin1String(kPolygonToolbar), false, QStringLiteral("polygon tools of a corridor")));

    const QGeoCoordinate center = map->property("center").value<QGeoCoordinate>();
    centerline->appendVertices({center.atDistanceAndAzimuth(100, 180), center.atDistanceAndAzimuth(100, 0)});
    QVERIFY2(waitForCondition([&] { return vertexHandles() == 2; }, TestTimeout::mediumMs(), QStringLiteral("vertex handles")),
             "The centerline of the current corridor has no vertex handles");
    QVERIFY2(waitForCondition([&] { return corridor->corridorBoundaries().count() > 0; }, TestTimeout::mediumMs(), QStringLiteral("boundaries")),
             "The centerline got no corridor boundaries");

    // The split handle halfway along the only segment inserts a vertex there
    const auto splitHandles = [&] { return findGeoMapItems(map, QStringLiteral("geoMapPolylineSplitHandle")); };
    QVERIFY2(waitForCondition([&] { return splitHandles().count() == 1; }, TestTimeout::mediumMs(), QStringLiteral("split handle")),
             qPrintable(QStringLiteral("%1 split handles for 1 segment").arg(splitHandles().count())));
    QQuickItem* const handle = splitHandles().first();
    const QGeoCoordinate midpoint = handle->property("coordinate").value<QGeoCoordinate>();
    QTest::mouseClick(_window, Qt::LeftButton, Qt::NoModifier, handle->mapToScene(handle->property("anchorPoint").toPointF()).toPoint());
    QVERIFY2(waitForCondition([&] { return centerline->count() == 3; }, TestTimeout::mediumMs(), QStringLiteral("vertex inserted")),
             "Clicking the split handle did not insert a vertex");
    QVERIFY2(centerline->vertexCoordinate(1).distanceTo(midpoint) < 1.0, "The vertex was not inserted at the split handle");

    // Another item is edited
    controller->setCurrentPlanViewSeqNum(corridor->sequenceNumber() - 1, true /* force */);
    QVERIFY(!corridor->isCurrentItem());
    QVERIFY2(waitForCondition([&] { return vertexHandles() == 0; }, TestTimeout::mediumMs(), QStringLiteral("vertex handles hidden")),
             "The centerline of a corridor that is not current can be edited");
    QVERIFY_NO_FAILURE(verifyVisibility(QLatin1String(kPolylineToolbar), false, QStringLiteral("polyline tools of a corridor not current")));

    controller->setCurrentPlanViewSeqNum(corridor->sequenceNumber(), true /* force */);
    QVERIFY2(waitForCondition([&] { return vertexHandles() == 3; }, TestTimeout::mediumMs(), QStringLiteral("vertex handles again")),
             "The centerline of the corridor selected again has no vertex handles");
}

void PlanComplexItemUITest::_testGeoMapCorridorAreaIsDrawnAroundItsHoles_data()
{
    QTest::addColumn<bool>("loop");
    QTest::addColumn<double>("width");
    QTest::addColumn<bool>("areaFromBoundaries");
    QTest::addColumn<int>("holeCount");

    QTest::newRow("open centerline") << false << 20.0 << true << 0;
    // PR 15541 review: the area polygon joins the hole to the outer boundary with a bridge, which cannot be filled
    QTest::newRow("centerline that closes on itself") << true << 20.0 << true << 1;
    // PR 15541 review: the only boundary of a single pass is its centerline, which encloses no corridor
    QTest::newRow("single pass that closes on itself") << true << 0.0 << false << 0;
}

void PlanComplexItemUITest::_testGeoMapCorridorAreaIsDrawnAroundItsHoles()
{
    QFETCH(bool, loop);
    QFETCH(double, width);
    QFETCH(bool, areaFromBoundaries);
    QFETCH(int, holeCount);

    CorridorScanComplexItem* corridor = nullptr;
    QVERIFY_NO_FAILURE(_addGeoMapCorridorScan(corridor));

    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    const QGeoCoordinate center = map->property("center").value<QGeoCoordinate>();
    corridor->corridorWidth()->setRawValue(width);
    QList<QGeoCoordinate> centerline = {
        center.atDistanceAndAzimuth(150, 225), center.atDistanceAndAzimuth(150, 315), center.atDistanceAndAzimuth(150, 45), center.atDistanceAndAzimuth(150, 135)};
    if (loop) {
        centerline.append(centerline.first());
    }
    corridor->corridorPolyline()->appendVertices(centerline);
    QVERIFY2(waitForCondition([&] { return corridor->corridorBoundaries().count() == holeCount + 1; }, TestTimeout::mediumMs(), QStringLiteral("corridor boundaries")),
             qPrintable(QStringLiteral("The corridor has %1 boundaries").arg(corridor->corridorBoundaries().count())));

    if (!areaFromBoundaries) {
        const auto areas = findGeoMapItems(map, QStringLiteral("geoMapTransectAreaRings"));
        QCOMPARE(areas.count(), 1);
        QVERIFY2(!areas.first()->isVisible() && areas.first()->property("coordinates").toList().isEmpty(), "The centerline of a single pass is drawn as an area");
        return;
    }

    // The area is the outer boundary with the holes left out of it
    QQuickItem* area = nullptr;
    QVERIFY2(waitForCondition(
                 [&] {
                     const auto areas = findGeoMapItems(map, QStringLiteral("geoMapTransectAreaRings"));
                     area = areas.isEmpty() ? nullptr : areas.first();
                     return area && area->isVisible() && (area->property("coordinates").toList().count() == corridor->corridorBoundaries().first().toList().count());
                 },
                 TestTimeout::mediumMs(), QStringLiteral("corridor area")),
             "The corridor area is not drawn from its outer boundary");
    QCOMPARE(area->property("holes").toList().count(), holeCount);

    // The holes reach the geometry that lays the area on the terrain as rings of their own. It lives in the 3D scene:
    // the closed one with the outer boundary's vertices is the area's.
    const qsizetype outerCount = corridor->corridorBoundaries().first().toList().count();
    const auto areaGeometry = [&]() -> DrapedPolygonGeometry* {
        const auto geometries = _window->findChildren<DrapedPolygonGeometry*>();
        for (DrapedPolygonGeometry* const geometry : geometries) {
            if (geometry->closed() && (geometry->coordinates().count() == outerCount)) {
                return geometry;
            }
        }
        return nullptr;
    };
    QVERIFY2(
        waitForCondition([&] { return areaGeometry() && (areaGeometry()->holes().count() == holeCount); }, TestTimeout::mediumMs(), QStringLiteral("holes of the draped area")),
        "The holes of the corridor area did not reach its draped geometry");
    const QVariantList holes = areaGeometry()->holes();
    for (const QVariant& hole : holes) {
        QCOMPARE_GT(hole.toList().count(), 3);
    }
}

void PlanComplexItemUITest::_testGeoMapCorridorPolylineToolsReshapeTheCenterline_data()
{
    QTest::addColumn<QString>("tool");

    QTest::newRow("basic") << QStringLiteral("basic");
    QTest::newRow("vertex drag") << QStringLiteral("vertexDrag");
}

void PlanComplexItemUITest::_testGeoMapCorridorPolylineToolsReshapeTheCenterline()
{
    QFETCH(QString, tool);

    CorridorScanComplexItem* corridor = nullptr;
    QVERIFY_NO_FAILURE(_addGeoMapCorridorScan(corridor));

    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    QGCMapPolyline* const centerline = corridor->corridorPolyline();
    QVERIFY2(findVisibleItem(_rootItem, QLatin1String(kPolylineToolbar)), "No polyline tools toolbar");

    if (tool == QStringLiteral("basic")) {
        // Basic is what gives a new corridor its centerline: a line in the part of the map that is in view
        QCOMPARE(centerline->count(), 0);
        QVERIFY2(clickButton(QStringLiteral("geoMapPolylineBasic")), "Failed to click Basic");
        QVERIFY2(waitForCondition([&] { return centerline->count() == 2; }, TestTimeout::mediumMs(), QStringLiteral("new centerline")),
                 "Basic did not start over with a line of two vertices");
        QCOMPARE_GT(centerline->vertexCoordinate(0).distanceTo(centerline->vertexCoordinate(1)), 10.0);
        const QRectF viewport = map->property("centerViewport").toRectF();
        for (int i = 0; i < centerline->count(); i++) {
            QVariant point;
            QMetaObject::invokeMethod(
                map, "fromCoordinate", Q_RETURN_ARG(QVariant, point), Q_ARG(QVariant, QVariant::fromValue(centerline->vertexCoordinate(i))), Q_ARG(QVariant, false));
            QVERIFY2(viewport.contains(point.toPointF()), qPrintable(QStringLiteral("Vertex %1 of the new centerline is out of view").arg(i)));
        }
        QVERIFY2(waitForCondition([&] { return !corridor->visualTransectPoints().isEmpty(); }, TestTimeout::mediumMs(), QStringLiteral("transects built")),
                 "The new centerline got no transects");
        return;
    }

    const QGeoCoordinate center = map->property("center").value<QGeoCoordinate>();
    centerline->appendVertices({center.atDistanceAndAzimuth(100, 180), center.atDistanceAndAzimuth(100, 0)});
    const auto visuals = findGeoMapItems(map, QLatin1String(kTransectVisuals));
    QCOMPARE(visuals.count(), 1);
    auto* const transects = visuals.first()->findChild<GeoMapProjectedPath*>(QStringLiteral("geoMapTransects"));
    QVERIFY2(transects, "The corridor visuals draw no transects");
    QVERIFY2(waitForCondition([&] { return !transects->coordinates().isEmpty(); }, TestTimeout::mediumMs(), QStringLiteral("transects")),
             "The transects of the current corridor are not drawn");
    // Looked up each time: nothing here keeps a handle alive across a change to the centerline
    const auto firstVertexHandle = [&]() -> QQuickItem* {
        for (QQuickItem* const item : findGeoMapItems(map, QLatin1String(kPolylineVertexHandle))) {
            if (item->isVisible() && item->property("index").toInt() == 0) {
                return item;
            }
        }
        return nullptr;
    };
    QVERIFY2(waitForCondition([&] { return firstVertexHandle() != nullptr; }, TestTimeout::mediumMs(), QStringLiteral("vertex handle")),
             "The first vertex of the centerline has no handle");
    const auto segmentLengths = [&] { return visibleGeoMapItemCount(map, QStringLiteral("geoMapPolylineSegmentLength")); };
    const QGeoCoordinate original = centerline->vertexCoordinate(0);

    const QPoint start = itemWindowCenter(firstVertexHandle());
    const QPoint delta(80, 0);
    QTest::mousePress(_window, Qt::LeftButton, Qt::NoModifier, start);
    constexpr int steps = 10;
    for (int i = 1; i <= steps; i++) {
        QTest::mouseMove(_window, start + ((delta * i) / steps));
    }
    // The corridor is only rebuilt when the drag ends: until then the length of the segments shows instead of the
    // transects of the centerline as it was
    QVERIFY2(waitForCondition([&] { return centerline->vertexDrag() && segmentLengths() == 1; }, TestTimeout::mediumMs(), QStringLiteral("segment length while dragging")),
             qPrintable(QStringLiteral("%1 segment lengths show while dragging").arg(segmentLengths())));
    QVERIFY2(waitForCondition([&] { return transects->coordinates().isEmpty(); }, TestTimeout::mediumMs(), QStringLiteral("transects hidden")),
             "The transects of the centerline as it was show during the drag");
    QTest::mouseRelease(_window, Qt::LeftButton, Qt::NoModifier, start + delta);

    QVERIFY2(waitForCondition([&] { return !centerline->vertexDrag() && segmentLengths() == 0; }, TestTimeout::mediumMs(), QStringLiteral("drag ended")),
             "The centerline was left in its drag state");
    QCOMPARE_GT(centerline->vertexCoordinate(0).distanceTo(original), 5.0);
    QVERIFY2(waitForCondition(
                 [&] {
                     const QQuickItem* const handle = firstVertexHandle();
                     return handle && ((itemWindowCenter(handle) - (start + delta)).manhattanLength() <= 4);
                 },
                 TestTimeout::mediumMs(), QStringLiteral("handle dragged")),
             "The dragged vertex did not end up under the cursor");
    QVERIFY2(waitForCondition([&] { return !transects->coordinates().isEmpty(); }, TestTimeout::mediumMs(), QStringLiteral("transects rebuilt")),
             "The transects were not drawn again after the drag");
}

void PlanComplexItemUITest::_addGeoMapStructureScan(StructureScanComplexItem*& structureScan)
{
    VisualMissionItem* item = nullptr;
    QVERIFY_NO_FAILURE(_addGeoMapComplexItem(QStringLiteral("Structure Scan"), item, QLatin1String(kStructureScanVisuals)));
    structureScan = qobject_cast<StructureScanComplexItem*>(item);
    QVERIFY2(structureScan, "The Structure Scan is not a structure scan item");
}

void PlanComplexItemUITest::_setSquareStructurePolygon(StructureScanComplexItem* structureScan)
{
    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    setSquareArea(structureScan->structurePolygon(), map->property("center").value<QGeoCoordinate>(), 200);
    QVERIFY2(waitForCondition([&] { return structureScan->flightPolygon()->count() >= 4; }, TestTimeout::mediumMs(), QStringLiteral("flight polygon")),
             "The structure polygon got no flight polygon");
}

void PlanComplexItemUITest::_testGeoMapStructureScanIsDrawnAtTheAltitudesFlown_data()
{
    QTest::addColumn<bool>("startFromTop");

    QTest::newRow("from the top") << true;
    QTest::newRow("from the bottom") << false;
}

void PlanComplexItemUITest::_testGeoMapStructureScanIsDrawnAtTheAltitudesFlown()
{
    QFETCH(bool, startFromTop);

    StructureScanComplexItem* structureScan = nullptr;
    QVERIFY_NO_FAILURE(_addGeoMapStructureScan(structureScan));

    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    const auto visuals = findGeoMapItems(map, QLatin1String(kStructureScanVisuals));
    QCOMPARE(visuals.count(), 1);
    const auto flightPaths = findGeoMapItems(visuals.first(), QStringLiteral("geoMapStructureScanFlightPath"));
    QVERIFY2(flightPaths.count() == 1, "The structure scan visuals draw no flight path");
    QQuickItem* const flightPath = flightPaths.first();

    structureScan->startFromTop()->setRawValue(startFromTop);
    structureScan->scanBottomAlt()->setRawValue(40);
    structureScan->structureHeight()->setRawValue(140);
    // PR 15546 review: a scan with no path yet has no layers to work out, however many its height makes
    QCOMPARE_GT(structureScan->layers()->rawValue().toInt(), 1);
    QVariant layerAltitudes = visuals.first()->property("_layerAltitudes");
    if (layerAltitudes.metaType() == QMetaType::fromType<QJSValue>()) {
        layerAltitudes = layerAltitudes.value<QJSValue>().toVariant();
    }
    QCOMPARE(layerAltitudes.toList().count(), 0);
    // Entered from below the layers, so that the way up to them ends at the entrance altitude
    structureScan->entranceAlt()->setRawValue(20);
    QVERIFY_NO_FAILURE(_setSquareStructurePolygon(structureScan));
    const int layers = structureScan->layers()->rawValue().toInt();
    QCOMPARE_GT(layers, 1);

    // The altitudes the vehicle is sent to, above home: the entrance and each layer
    QObject missionItemParent;
    QList<MissionItem*> missionItems;
    structureScan->appendMissionItems(missionItems, &missionItemParent);
    QList<double> flownAltitudes;
    for (const MissionItem* const missionItem : std::as_const(missionItems)) {
        if (missionItem->command() == MAV_CMD_NAV_WAYPOINT && !flownAltitudes.contains(missionItem->param7())) {
            flownAltitudes.append(missionItem->param7());
        }
    }
    QCOMPARE(flownAltitudes.count(), layers + 1);
    std::sort(flownAltitudes.begin(), flownAltitudes.end());

    // The marker stands at the entrance altitude, which places home for the lines
    QQuickItem* marker = nullptr;
    QVERIFY2(waitForCondition(
                 [&] {
                     marker = visibleGeoMapMissionLabel(map, structureScan->sequenceNumber());
                     return marker != nullptr;
                 },
                 TestTimeout::mediumMs(), QStringLiteral("marker")),
             "The structure scan has no marker");
    const auto homeAltitude = [&] { return marker->property("coordinate").value<QGeoCoordinate>().altitude() - structureScan->entranceAlt()->rawValue().toDouble(); };

    // Altitude above home of each line drawn, with how many points are drawn there
    const auto drawnAltitudes = [&] {
        QMap<int, int> pointsByAltitude;
        const QVariantList coordinates = flightPath->property("coordinates").toList();
        for (const QVariant& value : coordinates) {
            const QGeoCoordinate coordinate = value.value<QGeoCoordinate>();
            if (coordinate.isValid()) {
                pointsByAltitude[qRound((coordinate.altitude() - homeAltitude()) * 100)]++;
            }
        }
        return pointsByAltitude;
    };
    const auto drawnPointCount = [&] {
        int points = 0;
        const QMap<int, int> pointsByAltitude = drawnAltitudes();
        for (const int count : pointsByAltitude) {
            points += count;
        }
        return points;
    };
    QVERIFY2(waitForCondition([&] { return drawnAltitudes().count() == flownAltitudes.count(); }, TestTimeout::mediumMs(), QStringLiteral("layers drawn")),
             qPrintable(QStringLiteral("Lines are drawn at %1 altitudes for the entrance and %2 layers").arg(drawnAltitudes().count()).arg(layers)));
    const QMap<int, int> drawn = drawnAltitudes();
    const int ringPoints = structureScan->flightPolygon()->count() + 1;
    for (const double altitude : std::as_const(flownAltitudes)) {
        const int points = drawn.value(qRound(altitude * 100));
        const bool isEntrance = qAbs(altitude - structureScan->entranceAlt()->rawValue().toDouble()) < 0.01;
        // A layer is the closed flight polygon; the entrance is one end of the way up or down to the layers
        QVERIFY2(isEntrance ? (points >= 1) : (points >= ringPoints), qPrintable(QStringLiteral("%1 points are drawn %2 m above home").arg(points).arg(altitude)));
    }

    // PR 15546 review: the lines are in the scene like the mission path, where the terrain hides what is behind it
    const auto* const geometry = qobject_cast<FlightPathGeometry*>(flightPath->property("_geometry").value<QObject*>());
    QVERIFY2(geometry, "The flight path is not drawn in the scene");
    QVERIFY2(waitForCondition([&] { return geometry->pointCount() == drawnPointCount(); }, TestTimeout::mediumMs(), QStringLiteral("path in the scene")),
             qPrintable(QStringLiteral("%1 of the %2 points of the flight path are in the scene").arg(geometry->pointCount()).arg(drawnPointCount())));
}

void PlanComplexItemUITest::_testGeoMapDimmedStructureScanIsOneOutlineFromAbove()
{
    StructureScanComplexItem* structureScan = nullptr;
    QVERIFY_NO_FAILURE(_addGeoMapStructureScan(structureScan));

    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    auto* const camera = map->findChild<GeoMapCamera*>(QStringLiteral("geoMapCamera"));
    QVERIFY2(camera, "GeoMapCamera not found");
    QCOMPARE(camera->mode(), GeoMapCamera::Mode::Mode2D);
    const auto flightPaths = findGeoMapItems(map, QStringLiteral("geoMapStructureScanFlightPath"));
    QVERIFY2(flightPaths.count() == 1, "The structure scan visuals draw no flight path");
    QQuickItem* const flightPath = flightPaths.first();

    structureScan->scanBottomAlt()->setRawValue(40);
    structureScan->structureHeight()->setRawValue(140);
    QVERIFY_NO_FAILURE(_setSquareStructurePolygon(structureScan));
    const int layers = structureScan->layers()->rawValue().toInt();
    QCOMPARE_GT(layers, 1);

    const auto drawnPoints = [&] {
        int points = 0;
        const QVariantList coordinates = flightPath->property("coordinates").toList();
        for (const QVariant& coordinate : coordinates) {
            if (coordinate.value<QGeoCoordinate>().isValid()) {
                points++;
            }
        }
        return points;
    };
    const int ringPoints = structureScan->flightPolygon()->count() + 1;
    // Every layer and the two ends of the way up or down to them
    const int allPoints = (layers * ringPoints) + 2;
    QVERIFY2(waitForCondition([&] { return drawnPoints() == allPoints; }, TestTimeout::mediumMs(), QStringLiteral("layers drawn")),
             qPrintable(QStringLiteral("%1 points are drawn for %2 layers").arg(drawnPoints()).arg(layers)));

    // The tabs are rebuilt when the mission stops being incomplete
    QVERIFY_NO_FAILURE(verifyVisibility(QStringLiteral("planPanel_tabBadge_mission"), false, QStringLiteral("mission tab warning badge")));
    // PR 15546 review: blended on each other, the layers of a dimmed scan would not look dimmed
    QVERIFY2(_selectTab(QStringLiteral("fence")), "Failed to open the Fence tab");
    QVERIFY2(waitForCondition([&] { return drawnPoints() == ringPoints; }, TestTimeout::mediumMs(), QStringLiteral("one outline")),
             qPrintable(QStringLiteral("%1 points are drawn for the %2 of the outline of a dimmed scan in 2D").arg(drawnPoints()).arg(ringPoints)));

    // Tilted, the layers are apart again
    camera->setMode(GeoMapCamera::Mode::Mode3D);
    QVERIFY2(waitForCondition([&] { return drawnPoints() == allPoints; }, TestTimeout::mediumMs(), QStringLiteral("layers drawn in 3D")),
             qPrintable(QStringLiteral("%1 points are drawn for %2 layers of a dimmed scan in 3D").arg(drawnPoints()).arg(layers)));
}

void PlanComplexItemUITest::_testGeoMapStructureScanShowsItsDirectionOnlyWhileCurrent_data()
{
    QTest::addColumn<bool>("startFromTop");

    QTest::newRow("from the top") << true;
    QTest::newRow("from the bottom") << false;
}

void PlanComplexItemUITest::_testGeoMapStructureScanShowsItsDirectionOnlyWhileCurrent()
{
    QFETCH(bool, startFromTop);

    StructureScanComplexItem* structureScan = nullptr;
    QVERIFY_NO_FAILURE(_addGeoMapStructureScan(structureScan));

    MissionController* const controller = _missionController();
    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    const QString arrowName = QStringLiteral("geoMapStructureScanArrow");
    const auto visibleArrows = [&] {
        QList<QQuickItem*> arrows = findGeoMapItems(map, arrowName);
        arrows.removeIf([](QQuickItem* arrow) { return !arrow->isVisible(); });
        return arrows;
    };

    structureScan->startFromTop()->setRawValue(startFromTop);
    structureScan->scanBottomAlt()->setRawValue(40);
    structureScan->structureHeight()->setRawValue(140);
    QVERIFY_NO_FAILURE(_setSquareStructurePolygon(structureScan));
    QCOMPARE_GT(structureScan->layers()->rawValue().toInt(), 1);

    // One arrow where the first layer is entered and one where the last layer is left
    QVERIFY2(waitForCondition([&] { return visibleArrows().count() == 2; }, TestTimeout::mediumMs(), QStringLiteral("direction arrows")),
             qPrintable(QStringLiteral("%1 direction arrows on the current structure scan").arg(visibleArrows().count())));
    const QGeoCoordinate entry = structureScan->coordinate();
    // The arrows are told apart by the leg they are on, not by the order they are found in
    const auto arrowWithEndAtEntry = [&](const char* endProperty) -> QQuickItem* {
        for (QQuickItem* const arrow : visibleArrows()) {
            if (arrow->property(endProperty).value<QGeoCoordinate>().distanceTo(entry) < 0.01) {
                return arrow;
            }
        }
        return nullptr;
    };
    QQuickItem* const entryArrow = arrowWithEndAtEntry("fromCoord");
    QQuickItem* const exitArrow = arrowWithEndAtEntry("toCoord");
    QVERIFY2(entryArrow, "No arrow is on the leg that leaves the entry point");
    QVERIFY2(exitArrow, "No arrow is on the leg that arrives at the entry point");
    QVERIFY(entryArrow != exitArrow);
    const QGeoCoordinate firstLegStart = entryArrow->property("fromCoord").value<QGeoCoordinate>();
    const QGeoCoordinate lastLegEnd = exitArrow->property("toCoord").value<QGeoCoordinate>();
    // The scan starts on the layer at one end of the structure and ends on the one at the other end
    const double climb = lastLegEnd.altitude() - firstLegStart.altitude();
    QVERIFY2(startFromTop ? (climb < -1.0) : (climb > 1.0), qPrintable(QStringLiteral("The arrows mark a scan that climbs %1 m").arg(climb)));
    // Both layers are flown the same way around
    const int vertexCount = structureScan->flightPolygon()->count();
    int entryVertex = -1;
    for (int i = 0; i < vertexCount; i++) {
        if (structureScan->flightPolygon()->vertexCoordinate(i).distanceTo(entry) < 0.01) {
            entryVertex = i;
        }
    }
    QCOMPARE_GE(entryVertex, 0);
    const QGeoCoordinate next = structureScan->flightPolygon()->vertexCoordinate((entryVertex + 1) % vertexCount);
    const QGeoCoordinate previous = structureScan->flightPolygon()->vertexCoordinate((entryVertex + vertexCount - 1) % vertexCount);
    QCOMPARE_LT(entryArrow->property("toCoord").value<QGeoCoordinate>().distanceTo(next), 0.01);
    QCOMPARE_LT(exitArrow->property("fromCoord").value<QGeoCoordinate>().distanceTo(previous), 0.01);

    // Another item is edited
    controller->setCurrentPlanViewSeqNum(structureScan->sequenceNumber() - 1, true /* force */);
    QVERIFY2(waitForCondition([&] { return visibleArrows().isEmpty(); }, TestTimeout::mediumMs(), QStringLiteral("arrows hidden")),
             "A structure scan that is not current shows direction arrows");
}

void PlanComplexItemUITest::_testGeoMapStructureScanArrowsAreHiddenBehindTerrain()
{
    StructureScanComplexItem* structureScan = nullptr;
    QVERIFY_NO_FAILURE(_addGeoMapStructureScan(structureScan));

    MissionController* const controller = _missionController();
    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    auto* const camera = map->findChild<GeoMapCamera*>(QStringLiteral("geoMapCamera"));
    QVERIFY2(camera, "GeoMapCamera not found");
    auto* const surface = map->findChild<SurfacePatchModel*>(QStringLiteral("geoMapPatchModel"));
    QVERIFY2(surface, "The map has no surface model");
    auto* const homeAltitudeFact = controller->visualItems()->value<VisualMissionItem*>(0)->property("plannedHomePositionAltitude").value<Fact*>();
    QVERIFY(homeAltitudeFact);
    const auto shownChevrons = [&] {
        int shown = 0;
        for (QQuickItem* const arrow : findGeoMapItems(map, QStringLiteral("geoMapStructureScanArrow"))) {
            const auto* const chevron = arrow->findChild<QQuickItem*>(QStringLiteral("geoMapSegmentArrowChevron"));
            if (chevron && chevron->isVisible()) {
                shown++;
            }
        }
        return shown;
    };

    structureScan->scanBottomAlt()->setRawValue(40);
    structureScan->structureHeight()->setRawValue(140);
    QVERIFY_NO_FAILURE(_setSquareStructurePolygon(structureScan));
    const double terrainHeight = surface->terrainHeightAt(structureScan->coordinate());
    homeAltitudeFact->setRawValue(terrainHeight);
    camera->setMode(GeoMapCamera::Mode::Mode3D);
    QVERIFY2(waitForCondition([&] { return qFuzzyCompare(camera->tilt(), GeoMapCamera::kDefault3DTilt); }, TestTimeout::mediumMs(), QStringLiteral("3D transition")),
             "The camera did not finish the transition to 3D");
    QVERIFY2(waitForCondition([&] { return shownChevrons() == 2; }, TestTimeout::mediumMs(), QStringLiteral("direction arrows")),
             qPrintable(QStringLiteral("%1 direction arrows on a scan above the terrain").arg(shownChevrons())));

    // PR 15546 review: a chevron is at the point of its leg that is checked against the terrain. Seen tilted, that
    // point is not as far between the ends of the leg on screen as it is along the leg.
    auto* const scene = map->findChild<GeoScene*>(QStringLiteral("geoMapScene"));
    QVERIFY2(scene, "The map has no scene");
    const auto chevronOffItsLegPoint = [&](const QQuickItem* arrow) {
        const QGeoCoordinate from = arrow->property("fromCoord").value<QGeoCoordinate>();
        const QGeoCoordinate to = arrow->property("toCoord").value<QGeoCoordinate>();
        const double fraction = arrow->property("fraction").toDouble();
        const QGeoCoordinate legPoint = from.atDistanceAndAzimuth(from.distanceTo(to) * fraction, from.azimuthTo(to));
        const double altitude = from.altitude() + ((to.altitude() - from.altitude()) * fraction);
        const auto projected = camera->worldToScreen(TileMath::geoToWorld(legPoint), altitude * scene->verticalScale() * scene->terrainScale());
        const auto* const chevron = arrow->findChild<QQuickItem*>(QStringLiteral("geoMapSegmentArrowChevron"));
        if (!projected || !chevron) {
            return qInf();
        }
        const QPointF offset = chevron->property("screenPoint").toPointF() - *projected;
        return std::hypot(offset.x(), offset.y());
    };
    // Close enough for a leg to be seen in perspective
    camera->setDistance(1000.0);
    for (const QQuickItem* const arrow : findGeoMapItems(map, QStringLiteral("geoMapStructureScanArrow"))) {
        QVERIFY2(waitForCondition([&] { return chevronOffItsLegPoint(arrow) < 0.5; }, TestTimeout::mediumMs(), QStringLiteral("chevron on its leg point")),
                 qPrintable(QStringLiteral("A chevron is %1 px off the point of its leg that the terrain is checked at").arg(chevronOffItsLegPoint(arrow))));
    }

    // PR 15546 review: the terrain hides the path of a scan flown under it, and its arrows with it. Every layer is
    // under home, which is on the terrain: a home altitude under the terrain would not last, as home takes the
    // terrain height where it is.
    structureScan->structureHeight()->setRawValue(1);
    structureScan->scanBottomAlt()->setRawValue(-99);
    QCOMPARE_GT(structureScan->layers()->rawValue().toInt(), 1);
    QVERIFY2(waitForCondition([&] { return shownChevrons() == 0; }, TestTimeout::mediumMs(), QStringLiteral("arrows hidden")),
             qPrintable(QStringLiteral("%1 direction arrows on a scan under the terrain").arg(shownChevrons())));

    // PR 15546 review: the terrain is not looked up for arrows that are off the map, which are then not hidden
    const QGeoCoordinate center = camera->center();
    camera->setCenter(center.atDistanceAndAzimuth(camera->distance() * 5.0, 90));
    QVERIFY2(waitForCondition([&] { return shownChevrons() == 2; }, TestTimeout::mediumMs(), QStringLiteral("arrows off the map")),
             qPrintable(QStringLiteral("%1 direction arrows left unchecked off the map").arg(shownChevrons())));
    camera->setCenter(center);
    QVERIFY2(waitForCondition([&] { return shownChevrons() == 0; }, TestTimeout::mediumMs(), QStringLiteral("arrows hidden again")),
             qPrintable(QStringLiteral("%1 direction arrows on a scan under the terrain, back on the map").arg(shownChevrons())));

    // Flat, the map has nothing in front of anything
    camera->setMode(GeoMapCamera::Mode::Mode2D);
    QVERIFY2(waitForCondition([&] { return shownChevrons() == 2; }, TestTimeout::mediumMs(), QStringLiteral("arrows in 2D")),
             qPrintable(QStringLiteral("%1 direction arrows on the scan in 2D").arg(shownChevrons())));
}

void PlanComplexItemUITest::_testGeoMapMissionPathMeetsTheStructureScanMarker_data()
{
    QTest::addColumn<bool>("homeAltitudeKnown");

    QTest::newRow("home altitude known") << true;
    // Until home has an altitude the scan stands at its entrance altitude above the terrain
    QTest::newRow("home altitude unknown") << false;
}

void PlanComplexItemUITest::_testGeoMapMissionPathMeetsTheStructureScanMarker()
{
    QFETCH(bool, homeAltitudeKnown);

    StructureScanComplexItem* structureScan = nullptr;
    QVERIFY_NO_FAILURE(_addGeoMapStructureScan(structureScan));

    MissionController* const controller = _missionController();
    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    // Unlike the distance the scan keeps from the structure, which is not an altitude
    structureScan->entranceAlt()->setRawValue(75);
    QVERIFY(!qFuzzyCompare(structureScan->cameraCalc()->distanceToSurface()->rawValue().toDouble(), 75.0));
    QVERIFY_NO_FAILURE(_setSquareStructurePolygon(structureScan));
    // Changed once the scan is shown, which must follow. Not 0, where an altitude above home is also the one above
    // sea level.
    constexpr double homeAltitude = 123.0;
    if (homeAltitudeKnown) {
        auto* const homeAltitudeFact = controller->visualItems()->value<VisualMissionItem*>(0)->property("plannedHomePositionAltitude").value<Fact*>();
        QVERIFY(homeAltitudeFact);
        homeAltitudeFact->setRawValue(homeAltitude);
        QCOMPARE(controller->plannedHomePosition().altitude(), homeAltitude);
    } else {
        // Issue 15545: a home position set without an altitude keeps none. Once that is fixed this row needs another
        // way to leave home without an altitude.
        const QGeoCoordinate home = controller->plannedHomePosition();
        controller->setHomePosition(QGeoCoordinate(home.latitude(), home.longitude()));
    }

    QQuickItem* const missionPath = findVisibleItem(_rootItem, QStringLiteral("geoMapMissionPath"));
    QVERIFY(missionPath);
    const QGeoCoordinate entry = structureScan->coordinate();
    const auto pathAltitudeAtEntry = [&] {
        const QVariantList points = missionPath->property("_routePoints").toList();
        for (const QVariant& point : points) {
            const QGeoCoordinate coordinate = point.toMap().value(QStringLiteral("coordinate")).value<QGeoCoordinate>();
            if (coordinate.distanceTo(entry) < 0.5) {
                return coordinate.altitude();
            }
        }
        return qQNaN();
    };
    const auto markerAltitude = [&] {
        const QQuickItem* const marker = visibleGeoMapMissionLabel(map, structureScan->sequenceNumber());
        return marker ? marker->property("coordinate").value<QGeoCoordinate>().altitude() : qQNaN();
    };
    QVERIFY2(waitForCondition([&] { return qAbs(pathAltitudeAtEntry() - markerAltitude()) < 0.01; }, TestTimeout::mediumMs(), QStringLiteral("path at the marker")),
             qPrintable(QStringLiteral("The mission path arrives at %1 m and the marker is at %2 m").arg(pathAltitudeAtEntry()).arg(markerAltitude())));
    QCOMPARE(qIsNaN(structureScan->amslEntryAlt()), !homeAltitudeKnown);
    if (homeAltitudeKnown) {
        QCOMPARE_LT(qAbs(markerAltitude() - (homeAltitude + structureScan->entranceAlt()->rawValue().toDouble())), 0.01);
    }
}
