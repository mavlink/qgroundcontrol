#include "PlanFenceUITest.h"

#include <algorithm>
#include <cmath>

#include <QtCore/QList>
#include <QtCore/QMetaObject>
#include <QtCore/QObject>
#include <QtCore/QVariant>
#include <QtCore/QVariantList>
#include <QtCore/QtNumeric>
#include <QtPositioning/QGeoCoordinate>
#include <QtQml/QQmlContext>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>

#include "Fact.h"
#include "FactMetaData.h"
#include "GeoFenceController.h"
#include "GeoMapCamera.h"
#include "PlanMasterController.h"
#include "QGCFileDialogController.h"
#include "QGCMAVLink.h"
#include "QGCMapCircle.h"
#include "QmlObjectListModel.h"

UT_REGISTER_TEST(PlanFenceUITest)

namespace {

using PlanPanelUI::enterInvalidValue;
using PlanPanelUI::findGeoMapItems;
using PlanPanelUI::mapScreenPoint;
using PlanPanelUI::restoreValidValue;
using PlanPanelUI::setOfflineVehicle;

const char* kGeoFenceVisuals = "planView_geoFenceMapVisuals";

}  // namespace

void PlanFenceUITest::_startOnTab(const QString& tab, GeoFenceController*& fence, QQuickItem*& map)
{
    QVERIFY_NO_FAILURE(_startPlanPanel());
    QVERIFY_NO_FAILURE(_setHomeAndOpenMission());

    PlanMasterController* const master = _planMasterController();
    QVERIFY(master);
    fence = master->geoFenceController();
    map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);

    QVERIFY2(_selectTab(tab), qPrintable(QStringLiteral("Failed to open the %1 tab").arg(tab)));
}

void PlanFenceUITest::_startWithFencePolygon(GeoFenceController*& fence, QQuickItem*& map, QObject*& polygon)
{
    QVERIFY_NO_FAILURE(_startOnTab(QStringLiteral("fence"), fence, map));

    QVERIFY2(clickButton(QStringLiteral("planPanel_fenceAddPolygon")), "Failed to click + Polygon");
    QVERIFY2(waitForCondition([&] { return fence->polygons()->count() == 1; }, TestTimeout::mediumMs(), QStringLiteral("polygon added")), "+ Polygon did not add a polygon");
    polygon = fence->polygons()->get(0);
}

void PlanFenceUITest::_testFenceTabAddsFenceInsideTheGeoMapViewport_data()
{
    QTest::addColumn<bool>("steepTilt");
    QTest::addColumn<double>("heading");

    QTest::newRow("sky above the horizon") << true << 0.0;
    QTest::newRow("south up") << false << 180.0;
    QTest::newRow("east up") << false << 90.0;
    QTest::newRow("diagonal heading") << false << 45.0;
}

void PlanFenceUITest::_testFenceTabAddsFenceInsideTheGeoMapViewport()
{
    QFETCH(bool, steepTilt);
    QFETCH(double, heading);

    QVERIFY_NO_FAILURE(_startPlanPanel());
    QVERIFY_NO_FAILURE(_setHome());

    PlanMasterController* const master = _planMasterController();
    QVERIFY(master);
    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    auto* const camera = map->findChild<GeoMapCamera*>(QStringLiteral("geoMapCamera"));
    QVERIFY2(camera, "GeoMapCamera not found");

    QVERIFY2(_selectTab(QStringLiteral("fence")), "Failed to open the Fence tab");

    const auto groundUnderTopLeft = [&] {
        QVariant coordinate;
        QMetaObject::invokeMethod(map, "toCoordinate", Q_RETURN_ARG(QVariant, coordinate),
                                  Q_ARG(QVariant, QVariant::fromValue(map->property("centerViewport").toRectF().topLeft())), Q_ARG(QVariant, false));
        return coordinate.value<QGeoCoordinate>().isValid();
    };
    if (steepTilt) {
        // At the steepest tilt the upper viewport corners point into the sky; the tilt is set once the 3D
        // transition ended
        camera->setMode(GeoMapCamera::Mode::Mode3D);
        QVERIFY2(waitForCondition([&] { return qFuzzyCompare(camera->tilt(), GeoMapCamera::kDefault3DTilt); }, TestTimeout::mediumMs(), QStringLiteral("3D transition")),
                 "The camera did not finish the transition to 3D");
        camera->setTilt(GeoMapCamera::kMaxTilt);
        QVERIFY2(waitForCondition([&] { return !groundUnderTopLeft(); }, TestTimeout::mediumMs(), QStringLiteral("sky above the horizon")),
                 "The upper viewport corner must point into the sky for this test");
    }
    camera->setHeading(heading);
    QVERIFY2(waitForCondition([&] { return qAbs(std::remainder(camera->heading() - heading, 360.0)) < 0.01; }, TestTimeout::mediumMs(), QStringLiteral("heading")),
             "The camera did not take the heading");

    GeoFenceController* const fence = master->geoFenceController();
    QVERIFY2(clickButton(QStringLiteral("planPanel_fenceAddPolygon")), "Failed to click + Polygon");
    QVERIFY2(!steepTilt || !groundUnderTopLeft(), "The upper viewport corner must still point into the sky when the polygon is added");
    QVERIFY2(waitForCondition([&] { return fence->polygons()->count() == 1; }, TestTimeout::mediumMs(), QStringLiteral("polygon added")), "+ Polygon did not add a polygon");

    // Every vertex is a real coordinate, and the polygon is where the viewport shows ground
    QObject* const polygon = fence->polygons()->get(0);
    const int vertexCount = polygon->property("count").toInt();
    QVERIFY(vertexCount >= 3);
    const QRectF viewport = map->property("centerViewport").toRectF();
    for (int i = 0; i < vertexCount; i++) {
        QGeoCoordinate vertex;
        QMetaObject::invokeMethod(polygon, "vertexCoordinate", Q_RETURN_ARG(QGeoCoordinate, vertex), Q_ARG(int, i));
        QVERIFY2(vertex.isValid(), qPrintable(QStringLiteral("Fence vertex %1 is not a valid coordinate").arg(i)));
        QVariant screenPoint;
        QVERIFY(QMetaObject::invokeMethod(map, "fromCoordinate", Q_RETURN_ARG(QVariant, screenPoint), Q_ARG(QVariant, QVariant::fromValue(vertex)), Q_ARG(QVariant, false)));
        QVERIFY2(viewport.adjusted(-2, -2, 2, 2).contains(screenPoint.toPointF()),
                 qPrintable(QStringLiteral("Fence vertex %1 is outside the viewport at %2,%3").arg(i).arg(screenPoint.toPointF().x()).arg(screenPoint.toPointF().y())));
    }
}

void PlanFenceUITest::_testFenceTabAddsFenceInsideTheViewportOverTheDateline_data()
{
    QTest::addColumn<double>("zoomLevel");
    QTest::addColumn<double>("latitude");
    QTest::addColumn<double>("longitude");
    QTest::addColumn<bool>("wide");

    QTest::newRow("over the dateline") << 3.0 << 20.0 << 180.0 << false;
    QTest::newRow("wider than a half turn") << 0.0 << 0.0 << 0.0 << true;
}

void PlanFenceUITest::_testFenceTabAddsFenceInsideTheViewportOverTheDateline()
{
    QFETCH(double, zoomLevel);
    QFETCH(double, latitude);
    QFETCH(double, longitude);
    QFETCH(bool, wide);

    QVERIFY_NO_FAILURE(_startPlanPanel());
    QVERIFY_NO_FAILURE(_setHome());

    PlanMasterController* const master = _planMasterController();
    QVERIFY(master);
    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    if (wide) {
        // The map cannot zoom out past the world filling its height, so only a wider window shows more than half
        // of the world's width
        QVERIFY(_window);
        _window->resize(_window->width() + 600, _window->height());
    }
    // The panel decides how wide the viewport is, so the fence tab is open before the map is moved
    QVERIFY2(_selectTab(QStringLiteral("fence")), "Failed to open the Fence tab");
    QVERIFY(map->setProperty("zoomLevel", zoomLevel));
    QVERIFY(map->setProperty("center", QVariant::fromValue(QGeoCoordinate(latitude, longitude))));
    const auto mapCenter = [&] { return map->property("center").value<QGeoCoordinate>(); };
    QVERIFY2(waitForCondition([&] { return qAbs(mapCenter().latitude() - latitude) < 0.5 && qAbs(std::remainder(mapCenter().longitude() - longitude, 360.0)) < 1.0; },
                              TestTimeout::mediumMs(), QStringLiteral("map centered")),
             "The map did not move to the longitude");

    // The viewport must show the world beyond the antimeridian, or more than a half turn of it, for this test
    // The map's functions are JavaScript, which take and return variants
    const auto cornerLongitude = [&](const QPointF& corner) {
        QVariant coordinate;
        QMetaObject::invokeMethod(map, "toCoordinate", Q_RETURN_ARG(QVariant, coordinate), Q_ARG(QVariant, QVariant::fromValue(corner)), Q_ARG(QVariant, false));
        return coordinate.value<QGeoCoordinate>().longitude();
    };
    const QRectF mapViewport = map->property("centerViewport").toRectF();
    const double leftLongitude = cornerLongitude(mapViewport.topLeft());
    const double rightLongitude = cornerLongitude(mapViewport.bottomRight());
    const QString shown = QStringLiteral("The viewport shows longitudes %1 to %2").arg(leftLongitude).arg(rightLongitude);
    if (wide) {
        QVERIFY2(rightLongitude - leftLongitude > 180.0, qPrintable(shown));
    } else {
        QVERIFY2(leftLongitude > 90.0 && rightLongitude < -90.0, qPrintable(shown));
    }
    GeoFenceController* const fence = master->geoFenceController();
    QVERIFY2(clickButton(QStringLiteral("planPanel_fenceAddPolygon")), "Failed to click + Polygon");
    QVERIFY2(waitForCondition([&] { return fence->polygons()->count() == 1; }, TestTimeout::mediumMs(), QStringLiteral("polygon added")), "+ Polygon did not add a polygon");

    QObject* const polygon = fence->polygons()->get(0);
    const QRectF viewport = map->property("centerViewport").toRectF();
    const int vertexCount = polygon->property("count").toInt();
    QVERIFY(vertexCount >= 3);
    for (int i = 0; i < vertexCount; i++) {
        QGeoCoordinate vertex;
        QMetaObject::invokeMethod(polygon, "vertexCoordinate", Q_RETURN_ARG(QGeoCoordinate, vertex), Q_ARG(int, i));
        const QPointF screenPoint = mapScreenPoint(map, vertex);
        QVERIFY2(viewport.adjusted(-2, -2, 2, 2).contains(screenPoint),
                 qPrintable(QStringLiteral("Fence vertex %1 at %2,%3 is outside the viewport at %4,%5")
                                .arg(i)
                                .arg(vertex.latitude())
                                .arg(vertex.longitude())
                                .arg(screenPoint.x())
                                .arg(screenPoint.y())));
    }
}

void PlanFenceUITest::_testGeoMapFenceIsEditedOnlyOnTheFenceLayer_data()
{
    QTest::addColumn<QString>("addButton");
    QTest::addColumn<QString>("handleName");
    QTest::addColumn<QPoint>("delta");
    QTest::addColumn<bool>("edgeLengths");

    // The radius handle stays east of the center, so it is only dragged east
    QTest::newRow("circle radius") << QStringLiteral("planPanel_fenceAddCircle") << QStringLiteral("geoMapCircleRadiusHandle") << QPoint(40, 0) << false;
    QTest::newRow("circle center") << QStringLiteral("planPanel_fenceAddCircle") << QStringLiteral("geoMapCircleCenterHandle") << QPoint(40, 30) << false;
    QTest::newRow("polygon vertex") << QStringLiteral("planPanel_fenceAddPolygon") << QStringLiteral("geoMapPolygonVertexHandle") << QPoint(40, 30) << true;
    QTest::newRow("polygon center") << QStringLiteral("planPanel_fenceAddPolygon") << QStringLiteral("geoMapPolygonCenterHandle") << QPoint(40, 30) << false;
}

void PlanFenceUITest::_testGeoMapFenceIsEditedOnlyOnTheFenceLayer()
{
    QFETCH(QString, addButton);
    QFETCH(QString, handleName);
    QFETCH(QPoint, delta);
    QFETCH(bool, edgeLengths);

    GeoFenceController* fence = nullptr;
    QQuickItem* map = nullptr;
    QVERIFY_NO_FAILURE(_startOnTab(QStringLiteral("fence"), fence, map));
    QVERIFY2(clickButton(addButton), "Failed to add the fence");
    QVERIFY2(waitForCondition([&] { return (fence->polygons()->count() + fence->circles()->count()) == 1; }, TestTimeout::mediumMs(), QStringLiteral("fence added")),
             "The fence was not added");

    const auto fenceVisuals = [&]() -> QQuickItem* {
        const auto items = findGeoMapItems(map, QLatin1String(kGeoFenceVisuals));
        return items.isEmpty() ? nullptr : items.first();
    };
    const auto visibleHandles = [&] {
        QList<QQuickItem*> handles = findGeoMapItems(map, handleName);
        handles.removeIf([](QQuickItem* handle) { return !handle->isVisible(); });
        return handles;
    };
    const auto anchorInWindow = [](QQuickItem* handle) { return handle->mapToScene(handle->property("anchorPoint").toPointF()).toPoint(); };
    // The wall's 3D node does not follow the 2D opacity the fence visuals are dimmed with. Rings without a wall, such
    // as the drag handles' ground shadows, have a hidden one.
    const auto wallsAt = [&](double opacity) {
        QList<QQuickItem*> walls = findGeoMapItems(map, QStringLiteral("geoMapFenceWall"));
        walls.removeIf([](QQuickItem* wall) { return !wall->isVisible(); });
        return !walls.isEmpty() && std::all_of(walls.cbegin(), walls.cend(), [&](QQuickItem* wall) {
            QObject* const node = wall->property("node3D").value<QObject*>();
            return node && qAbs(node->property("opacity").toReal() - opacity) < 0.01;
        });
    };
    QVERIFY2(fenceVisuals(), "Fence visuals not found on the GeoMap");
    QCOMPARE(fenceVisuals()->opacity(), 1.0);
    QVERIFY2(
        waitForCondition([&] { return wallsAt(1.0); }, TestTimeout::mediumMs(), QStringLiteral("opaque fence walls")), "The fence walls must be opaque while the fence is edited");
    QVERIFY2(waitForCondition([&] { return !visibleHandles().isEmpty(); }, TestTimeout::mediumMs(), QStringLiteral("handle shown")),
             "The selected fence has no handle on the Fence tab");
    // Polygons also get the polygon tools toolbar
    const bool isPolygon = fence->polygons()->count() == 1;
    QVERIFY_NO_FAILURE(verifyVisibility(QStringLiteral("geoMapPolygonToolbar"), isPolygon, QStringLiteral("polygon toolbar on the Fence tab")));

    const QPoint start = anchorInWindow(visibleHandles().first());
    QTest::mousePress(_window, Qt::LeftButton, Qt::NoModifier, start);
    constexpr int steps = 10;
    for (int i = 1; i <= steps; i++) {
        QTest::mouseMove(_window, start + ((delta * i) / steps));
    }
    // Only a polygon vertex drag shows the length of every edge
    const auto visibleEdgeLengths = [&] {
        QList<QQuickItem*> labels = findGeoMapItems(map, QStringLiteral("geoMapPolygonEdgeLength"));
        labels.removeIf([](QQuickItem* label) { return !label->isVisible(); });
        return labels.count();
    };
    const int edgeCount = (fence->polygons()->count() == 1) ? fence->polygons()->get(0)->property("count").toInt() : 0;
    QVERIFY2(waitForCondition([&] { return visibleEdgeLengths() == (edgeLengths ? edgeCount : 0); }, TestTimeout::mediumMs(), QStringLiteral("edge lengths while dragging")),
             qPrintable(QStringLiteral("%1 edge lengths show while dragging").arg(visibleEdgeLengths())));
    QTest::mouseRelease(_window, Qt::LeftButton, Qt::NoModifier, start + delta);
    QVERIFY2(waitForCondition([&] { return visibleEdgeLengths() == 0; }, TestTimeout::mediumMs(), QStringLiteral("edge lengths hidden")), "Edge lengths still show after the drag");

    // The fence follows the handle to the cursor
    const QPoint end = start + delta;
    const auto handleUnderCursor = [&] {
        const auto handles = visibleHandles();
        return std::any_of(handles.cbegin(), handles.cend(), [&](QQuickItem* handle) { return (anchorInWindow(handle) - end).manhattanLength() <= 4; });
    };
    QVERIFY2(waitForCondition(handleUnderCursor, TestTimeout::mediumMs(), QStringLiteral("handle dragged")), "The dragged handle did not end up under the cursor");
    // A polygon left in its drag state stops notifying path changes
    if (fence->polygons()->count() == 1) {
        QObject* const polygon = fence->polygons()->get(0);
        QVERIFY(!polygon->property("vertexDrag").toBool());
        QVERIFY(!polygon->property("centerDrag").toBool());
    }

    // A home circle follows home, so its center cannot be dragged
    if (handleName == QStringLiteral("geoMapCircleCenterHandle")) {
        QObject* const circle = fence->circles()->get(0);
        circle->setProperty("homeCentered", true);
        QVERIFY2(waitForCondition([&] { return visibleHandles().isEmpty(); }, TestTimeout::mediumMs(), QStringLiteral("home circle center handle hidden")),
                 "A home circle shows a center handle");
        circle->setProperty("homeCentered", false);
        QVERIFY2(waitForCondition([&] { return !visibleHandles().isEmpty(); }, TestTimeout::mediumMs(), QStringLiteral("center handle shown again")),
                 "The center handle did not come back");
    }

    // Off the Fence tab the fence is dimmed and cannot be edited
    QVERIFY2(_selectTab(QStringLiteral("mission")), "Failed to open the Mission tab");
    QVERIFY2(waitForCondition([&] { return qFuzzyCompare(fenceVisuals()->opacity(), 0.5); }, TestTimeout::mediumMs(), QStringLiteral("dimmed fence")),
             "The fence is not dimmed outside the fence layer");
    QVERIFY2(
        waitForCondition([&] { return wallsAt(0.5); }, TestTimeout::mediumMs(), QStringLiteral("dimmed fence walls")), "The fence walls are not dimmed outside the fence layer");
    QVERIFY2(visibleHandles().isEmpty(), "The fence handle shows outside the fence layer");
    verifyVisibility(QStringLiteral("geoMapPolygonToolbar"), false, QStringLiteral("polygon toolbar off the Fence tab"));
}

void PlanFenceUITest::_testGeoMapFencePolygonSplitHandleInsertsVertex()
{
    GeoFenceController* fence = nullptr;
    QQuickItem* map = nullptr;
    QObject* polygon = nullptr;
    QVERIFY_NO_FAILURE(_startWithFencePolygon(fence, map, polygon));
    const int vertexCount = polygon->property("count").toInt();

    // One split handle per edge, each halfway between its two vertices
    const auto splitHandles = [&] { return findGeoMapItems(map, QStringLiteral("geoMapPolygonSplitHandle")); };
    QVERIFY2(waitForCondition([&] { return splitHandles().count() == vertexCount; }, TestTimeout::mediumMs(), QStringLiteral("split handles")),
             qPrintable(QStringLiteral("%1 split handles for %2 edges").arg(splitHandles().count()).arg(vertexCount)));
    const auto handles = splitHandles();
    const auto firstEdge = std::find_if(handles.cbegin(), handles.cend(), [](QQuickItem* splitHandle) { return splitHandle->property("index") == 0; });
    QVERIFY(firstEdge != handles.cend());
    QQuickItem* const handle = *firstEdge;
    QGeoCoordinate first;
    QGeoCoordinate second;
    QMetaObject::invokeMethod(polygon, "vertexCoordinate", Q_RETURN_ARG(QGeoCoordinate, first), Q_ARG(int, 0));
    QMetaObject::invokeMethod(polygon, "vertexCoordinate", Q_RETURN_ARG(QGeoCoordinate, second), Q_ARG(int, 1));
    const QGeoCoordinate midpoint = handle->property("coordinate").value<QGeoCoordinate>();
    QVERIFY2(qAbs(midpoint.distanceTo(first) - midpoint.distanceTo(second)) < 1.0, "The split handle is not halfway along its edge");

    QTest::mouseClick(_window, Qt::LeftButton, Qt::NoModifier, handle->mapToScene(handle->property("anchorPoint").toPointF()).toPoint());
    QVERIFY2(waitForCondition([&] { return polygon->property("count").toInt() == vertexCount + 1; }, TestTimeout::mediumMs(), QStringLiteral("vertex inserted")),
             "Clicking the split handle did not insert a vertex");
    QGeoCoordinate inserted;
    QMetaObject::invokeMethod(polygon, "vertexCoordinate", Q_RETURN_ARG(QGeoCoordinate, inserted), Q_ARG(int, 1));
    QVERIFY2(inserted.distanceTo(midpoint) < 1.0, "The vertex was not inserted at the split handle");
}

void PlanFenceUITest::_testGeoMapFencePolygonMenuActsOnClickedHandle_data()
{
    QTest::addColumn<QString>("handleName");
    QTest::addColumn<QString>("menuItem");
    QTest::addColumn<int>("vertexCountBefore");

    QTest::newRow("remove vertex") << QStringLiteral("geoMapPolygonVertexHandle") << QStringLiteral("geoMapPolygonRemoveVertex") << 4;
    QTest::newRow("no removal below three vertices") << QStringLiteral("geoMapPolygonVertexHandle") << QString() << 3;
    QTest::newRow("edit vertex position") << QStringLiteral("geoMapPolygonVertexHandle") << QStringLiteral("geoMapPolygonEditPosition") << 4;
    QTest::newRow("edit center position") << QStringLiteral("geoMapPolygonCenterHandle") << QStringLiteral("geoMapPolygonEditPosition") << 4;
}

void PlanFenceUITest::_testGeoMapFencePolygonMenuActsOnClickedHandle()
{
    QFETCH(QString, handleName);
    QFETCH(QString, menuItem);
    QFETCH(int, vertexCountBefore);

    GeoFenceController* fence = nullptr;
    QQuickItem* map = nullptr;
    QObject* polygon = nullptr;
    QVERIFY_NO_FAILURE(_startWithFencePolygon(fence, map, polygon));
    const auto vertexCount = [polygon] { return polygon->property("count").toInt(); };
    while (vertexCount() > vertexCountBefore) {
        QMetaObject::invokeMethod(polygon, "removeVertex", Q_ARG(int, vertexCount() - 1));
    }
    QCOMPARE(vertexCount(), vertexCountBefore);

    const auto path = [polygon] { return polygon->property("path").toList(); };
    // Vertex 1, so an action applied to the default index 0 shows; or the center
    constexpr int clickedVertex = 1;
    const auto clickedHandle = [&]() -> QQuickItem* {
        const auto handles = findGeoMapItems(map, handleName);
        for (QQuickItem* const handle : handles) {
            if (handle->isVisible() && (!handle->property("index").isValid() || handle->property("index") == clickedVertex)) {
                return handle;
            }
        }
        return nullptr;
    };
    QVERIFY2(waitForCondition([&] { return clickedHandle() != nullptr; }, TestTimeout::mediumMs(), QStringLiteral("handle shown")), "The handle is not shown");
    QQuickItem* const handle = clickedHandle();
    const QVariantList pathBefore = path();
    // A click that wobbles a little, as taps and trackpad clicks do, is still a click
    const QPoint clickPoint = handle->mapToScene(handle->property("anchorPoint").toPointF()).toPoint();
    QTest::mousePress(_window, Qt::LeftButton, Qt::NoModifier, clickPoint);
    QTest::mouseMove(_window, clickPoint + QPoint(2, 1));
    QTest::mouseRelease(_window, Qt::LeftButton, Qt::NoModifier, clickPoint + QPoint(2, 1));
    QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("geoMapPolygonEditPosition")), "Clicking the handle did not open its menu");
    QVERIFY2(path() == pathBefore, "Clicking the handle moved the polygon");

    // A polygon keeps at least three vertices, and the center has none to remove
    const bool removable = (handleName == QStringLiteral("geoMapPolygonVertexHandle")) && (vertexCountBefore > 3);
    verifyVisibility(QStringLiteral("geoMapPolygonRemoveVertex"), removable, QStringLiteral("Remove vertex"));
    if (QTest::currentTestFailed() || menuItem.isEmpty()) {
        return;
    }

    const QGeoCoordinate vertex = pathBefore[clickedVertex].value<QGeoCoordinate>();
    const QGeoCoordinate center = polygon->property("center").value<QGeoCoordinate>();
    // Whether the polygon has a vertex at coordinate, within a meter
    const auto hasVertexAt = [&](const QGeoCoordinate& coordinate) {
        const QVariantList vertices = path();
        return std::any_of(vertices.cbegin(), vertices.cend(), [&](const QVariant& other) { return other.value<QGeoCoordinate>().distanceTo(coordinate) < 1.0; });
    };
    // The vertices other than the clicked one are all still there
    const auto othersKept = [&] {
        for (int i = 0; i < pathBefore.count(); i++) {
            if ((i != clickedVertex) && !hasVertexAt(pathBefore[i].value<QGeoCoordinate>())) {
                return false;
            }
        }
        return true;
    };
    QVERIFY2(clickButton(menuItem), "Failed to click the menu item");

    if (menuItem == QStringLiteral("geoMapPolygonRemoveVertex")) {
        QVERIFY2(waitForCondition([&] { return vertexCount() == vertexCountBefore - 1; }, TestTimeout::mediumMs(), QStringLiteral("vertex removed")),
                 "Remove vertex did not remove the vertex");
        QVERIFY2(!hasVertexAt(vertex) && othersKept(), "Remove vertex removed another vertex than the clicked one");
        return;
    }

    const bool editsCenter = (handleName == QStringLiteral("geoMapPolygonCenterHandle"));
    const QString dialogName = editsCenter ? QStringLiteral("geoMapPolygonCenterPositionDialog") : QStringLiteral("geoMapPolygonVertexPositionDialog");
    const QString dialogTitle = editsCenter ? QStringLiteral("Edit Center Position") : QStringLiteral("Edit Vertex Position");
    QVERIFY2(waitForDialog(dialogTitle), "Edit position did not open the position dialog");
    // The popup has no QObject parent to search from; the title label's context names it
    QObject* dialog = nullptr;
    for (QQuickItem* const title : findGeoMapItems(_rootItem, QStringLiteral("popupDialog_title"))) {
        if (title->isVisible() && (title->property("text").toString() == dialogTitle)) {
            if (QQmlContext* const context = qmlContext(title)) {
                dialog = context->objectForName(QStringLiteral("root"));
            }
        }
    }
    QVERIFY2(dialog && (dialog->objectName() == dialogName), "The position dialog was not found");
    const QGeoCoordinate edited = (editsCenter ? center : vertex).atDistanceAndAzimuth(100, 45);
    dialog->setProperty("coordinate", QVariant::fromValue(edited));
    if (editsCenter) {
        QVERIFY2(
            waitForCondition([&] { return polygon->property("center").value<QGeoCoordinate>().distanceTo(edited) < 1.0; }, TestTimeout::mediumMs(), QStringLiteral("center moved")),
            "The polygon center did not move to the edited position");
        QVERIFY(!polygon->property("centerDrag").toBool());
    } else {
        // Winding may reorder the vertices, so they are compared as a set
        QVERIFY2(waitForCondition([&] { return hasVertexAt(edited); }, TestTimeout::mediumMs(), QStringLiteral("vertex moved")), "No vertex moved to the edited position");
        QVERIFY2(othersKept(), "Edit position moved another vertex than the clicked one");
        QCOMPARE(vertexCount(), vertexCountBefore);
    }
    QMetaObject::invokeMethod(dialog, "close");
}

void PlanFenceUITest::_testGeoMapFencePolygonToolsReshapeThePolygon_data()
{
    QTest::addColumn<QString>("tool");

    QTest::newRow("basic") << QStringLiteral("basic");
    QTest::newRow("circular") << QStringLiteral("circular");
    QTest::newRow("circle radius drag") << QStringLiteral("radiusDrag");
    QTest::newRow("circle set radius") << QStringLiteral("setRadius");
    QTest::newRow("trace") << QStringLiteral("trace");
    QTest::newRow("trace with too few vertices") << QStringLiteral("traceTooFew");
    QTest::newRow("load file") << QStringLiteral("loadFile");
    QTest::newRow("load file from a toolbar too wide for the map") << QStringLiteral("loadFileNarrow");
    QTest::newRow("basic starts a polygon from none") << QStringLiteral("basicFromEmpty");
}

void PlanFenceUITest::_testGeoMapFencePolygonToolsReshapeThePolygon()
{
    QFETCH(QString, tool);

    GeoFenceController* fence = nullptr;
    QQuickItem* map = nullptr;
    QObject* polygon = nullptr;
    QVERIFY_NO_FAILURE(_startWithFencePolygon(fence, map, polygon));
    QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("geoMapPolygonToolbar")), "No polygon tools toolbar");

    const auto vertices = [polygon] {
        QList<QGeoCoordinate> list;
        const QVariantList path = polygon->property("path").toList();
        for (const QVariant& vertex : path) {
            list.append(vertex.value<QGeoCoordinate>());
        }
        return list;
    };
    const auto center = [polygon] { return polygon->property("center").value<QGeoCoordinate>(); };
    // Every vertex at radius meters from the center, within tolerance meters
    const auto allAtRadius = [&](double radius, double tolerance = 1.0) {
        const auto list = vertices();
        return !list.isEmpty() && std::all_of(list.cbegin(), list.cend(), [&](const QGeoCoordinate& vertex) { return qAbs(center().distanceTo(vertex) - radius) < tolerance; });
    };
    const auto meanDistance = [&] {
        const auto list = vertices();
        double total = 0;
        for (const QGeoCoordinate& vertex : list) {
            total += center().distanceTo(vertex);
        }
        return total / list.count();
    };
    const auto windowPoint = [map](const QGeoCoordinate& coordinate) {
        QVariant point;
        QMetaObject::invokeMethod(map, "fromCoordinate", Q_RETURN_ARG(QVariant, point), Q_ARG(QVariant, QVariant::fromValue(coordinate)), Q_ARG(QVariant, false));
        return map->mapToScene(point.toPointF()).toPoint();
    };
    // Basic and Circular start over in view with the shapes a new fence gets: the polygon + Polygon just added, and
    // the circle that fits in it
    const QList<QGeoCoordinate> original = vertices();
    QCOMPARE(original.count(), 4);
    const QGeoCoordinate originalCenter = center();
    const double circleRadius = qMin(original[0].distanceTo(original[1]), original[1].distanceTo(original[2])) / 2;
    const auto matchesOriginal = [&] {
        const auto list = vertices();
        if (list.count() != original.count()) {
            return false;
        }
        for (int i = 0; i < list.count(); i++) {
            if (list[i].distanceTo(original[i]) > 1.0) {
                return false;
            }
        }
        return true;
    };

    const auto clickCircular = [&] {
        QVERIFY2(clickButton(QStringLiteral("geoMapPolygonCircular")), "Failed to click Circular");
        QVERIFY2(waitForCondition([&] { return vertices().count() == 16 && allAtRadius(circleRadius); }, TestTimeout::mediumMs(), QStringLiteral("circle")),
                 "Circular did not start over with the circle a new fence gets");
    };

    if (tool == QStringLiteral("basic")) {
        QVERIFY_NO_FAILURE(clickCircular());
        QVERIFY2(clickButton(QStringLiteral("geoMapPolygonBasic")), "Failed to click Basic");
        QVERIFY2(waitForCondition(matchesOriginal, TestTimeout::mediumMs(), QStringLiteral("new polygon")), "Basic did not start over with the polygon a new fence gets");
        // Back out of circle mode: vertices are edited again
        QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("geoMapPolygonVertexHandle")), "The new polygon has no vertex handles");
        QVERIFY(!findVisibleItem(_rootItem, QStringLiteral("geoMapPolygonRadiusHandle"), 0));
    } else if (tool == QStringLiteral("circular")) {
        QVERIFY_NO_FAILURE(clickCircular());
        QVERIFY(center().distanceTo(originalCenter) < 1.0);
        // A circle is sized by its radius handle instead of its vertices
        QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("geoMapPolygonRadiusHandle")), "The circle has no radius handle");
        QVERIFY(!findVisibleItem(_rootItem, QStringLiteral("geoMapPolygonVertexHandle"), 0));
        QVERIFY(!findVisibleItem(_rootItem, QStringLiteral("geoMapPolygonSplitHandle"), 0));
    } else if (tool == QStringLiteral("radiusDrag")) {
        QVERIFY_NO_FAILURE(clickCircular());
        QQuickItem* const handle = findVisibleItem(_rootItem, QStringLiteral("geoMapPolygonRadiusHandle"));
        QVERIFY(handle);
        // The circle is wider than the viewport: zoom out until its radius handle is on screen
        const QRectF viewport = map->property("centerViewport").toRectF();
        const auto handleInWindow = [&] { return handle->mapToScene(handle->property("anchorPoint").toPointF()).toPoint(); };
        map->setProperty("zoomLevel", map->property("zoomLevel").toDouble() - 1);
        QVERIFY2(waitForCondition([&] { return viewport.contains(map->mapFromScene(handleInWindow())); }, TestTimeout::mediumMs(), QStringLiteral("radius handle on screen")),
                 "The radius handle is not on screen");
        const QPoint start = handleInWindow();
        const QPoint delta(40, 0);
        dragMouse(start, start + delta);
        QVariant cursor;
        QMetaObject::invokeMethod(
            map, "toCoordinate", Q_RETURN_ARG(QVariant, cursor), Q_ARG(QVariant, QVariant::fromValue(QPointF(map->mapFromScene(start + delta)))), Q_ARG(QVariant, false));
        const double expectedRadius = center().distanceTo(cursor.value<QGeoCoordinate>());
        QVERIFY(expectedRadius > circleRadius);
        // The handle keeps its sub-pixel grab offset, so the radius is within a pixel of the cursor's distance
        QVERIFY2(waitForCondition(
                     [&] { return vertices().count() == 16 && allAtRadius(expectedRadius, expectedRadius * 0.01); }, TestTimeout::mediumMs(), QStringLiteral("circle resized")),
                 qPrintable(QStringLiteral("The circle is %1 m around after the radius drag instead of %2 m").arg(meanDistance()).arg(expectedRadius)));
        QVERIFY(!polygon->property("vertexDrag").toBool());
        QVERIFY2(center().distanceTo(originalCenter) < 1.0, "The circle's center moved while its radius was dragged");
    } else if (tool == QStringLiteral("setRadius")) {
        QVERIFY_NO_FAILURE(clickCircular());
        QQuickItem* const handle = findVisibleItem(_rootItem, QStringLiteral("geoMapPolygonCenterHandle"));
        QVERIFY(handle);
        QTest::mouseClick(_window, Qt::LeftButton, Qt::NoModifier, handle->mapToScene(handle->property("anchorPoint").toPointF()).toPoint());
        QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("geoMapPolygonSetRadius")), "The circle's center menu has no Set radius");
        QVERIFY2(clickButton(QStringLiteral("geoMapPolygonSetRadius")), "Failed to click Set radius");
        QVERIFY2(waitForDialog(QStringLiteral("Set Radius")), "Set radius did not open its dialog");
        QQuickItem* const radiusField = findVisibleItem(_rootItem, QStringLiteral("geoMapPolygonRadiusField"));
        QVERIFY(radiusField);
        radiusField->setProperty("text", QStringLiteral("123"));
        QVERIFY2(acceptDialog(), "Failed to save the radius");
        const double expectedRadius = FactMetaData::appSettingsHorizontalDistanceUnitsToMeters(123.0).toDouble();
        QVERIFY2(waitForCondition([&] { return vertices().count() == 16 && allAtRadius(expectedRadius); }, TestTimeout::mediumMs(), QStringLiteral("radius set")),
                 "Set radius did not resize the circle");
    } else if (tool.startsWith(QStringLiteral("trace"))) {
        const int clicks = (tool == QStringLiteral("trace")) ? 3 : 2;
        QVERIFY2(clickButton(QStringLiteral("geoMapPolygonTrace")), "Failed to click Trace");
        QVERIFY2(waitForCondition([&] { return polygon->property("traceMode").toBool() && vertices().isEmpty(); }, TestTimeout::mediumMs(), QStringLiteral("tracing")),
                 "Trace did not clear the polygon for tracing");
        const QList<QPointF> fractions = {QPointF(0.45, 0.45), QPointF(0.55, 0.45), QPointF(0.5, 0.55)};
        for (int i = 0; i < clicks; i++) {
            _clickMap(fractions[i].x(), fractions[i].y());
            QVERIFY2(waitForCondition([&] { return vertices().count() == i + 1; }, TestTimeout::mediumMs(), QStringLiteral("traced")), "A map click did not add a vertex");
        }
        QVERIFY2(clickButton(QStringLiteral("geoMapPolygonTrace")), "Failed to click Done Tracing");
        QVERIFY2(waitForCondition([&] { return !polygon->property("traceMode").toBool(); }, TestTimeout::mediumMs(), QStringLiteral("tracing done")),
                 "Done Tracing did not end tracing");
        if (clicks < 3) {
            // Too few vertices for a polygon: the polygon from before tracing comes back
            QCOMPARE(vertices(), original);
        } else {
            QCOMPARE(vertices().count(), clicks);
        }
    } else if (tool == QStringLiteral("basicFromEmpty")) {
        // An empty polygon, like a new survey area: Basic gives it its first vertices
        QMetaObject::invokeMethod(polygon, "clear");
        QVERIFY(vertices().isEmpty());
        QVERIFY2(clickButton(QStringLiteral("geoMapPolygonBasic")), "Failed to click Basic");
        QVERIFY2(waitForCondition(matchesOriginal, TestTimeout::mediumMs(), QStringLiteral("new polygon")), "Basic did not start over with the polygon a new fence gets");
    } else if (tool.startsWith(QStringLiteral("loadFile"))) {
        if (tool == QStringLiteral("loadFileNarrow")) {
            QQuickItem* const flickable = findVisibleItem(_rootItem, QStringLiteral("geoMapPolygonToolbarFlickable"));
            QVERIFY2(flickable, "The polygon toolbar does not scroll");
            QQuickItem* const loadButton = findVisibleItem(_rootItem, QStringLiteral("geoMapPolygonLoadFile"));
            QVERIFY(loadButton);
            const auto buttonInView = [&] {
                const QRectF shown(flickable->mapToScene(QPointF(0, 0)), flickable->size());
                return shown.contains(loadButton->mapToScene(loadButton->boundingRect().center()));
            };
            // Narrow the map well below the toolbar's width (the window has a minimum width): the last buttons are cut
            // off
            const double rowWidth = flickable->property("contentWidth").toDouble();
            const double viewportWidth = map->property("centerViewport").toRectF().width();
            _window->resize(_window->width() - qRound(viewportWidth - rowWidth / 2), _window->height());
            QVERIFY2(waitForCondition([&] { return flickable->width() < rowWidth && !buttonInView(); }, TestTimeout::mediumMs(), QStringLiteral("toolbar cut off")),
                     "The narrow map does not cut off the toolbar");
            // Swiping the toolbar sideways scrolls to them
            flickable->setProperty("contentX", rowWidth - flickable->width());
            QVERIFY2(
                waitForCondition(buttonInView, TestTimeout::mediumMs(), QStringLiteral("button scrolled into view")), "Scrolling the toolbar did not bring Load KML/SHP into view");
        }
        QGCFileDialogController::setTestNextFileForAccept(QStringLiteral(":/unittest/PolygonGood.kml"));
        QVERIFY2(clickButton(QStringLiteral("geoMapPolygonLoadFile")), "Failed to click Load KML/SHP");
        QVERIFY2(waitForCondition([&] { return vertices().count() == 4 && vertices() != original; }, TestTimeout::mediumMs(), QStringLiteral("file loaded")),
                 "Loading the file did not replace the polygon");
        // The file's polygon is far from the map: the map moves to show it
        const QRectF viewport = map->property("centerViewport").toRectF();
        QVERIFY2(waitForCondition([&] { return viewport.contains(map->mapFromScene(windowPoint(center()))); }, TestTimeout::mediumMs(), QStringLiteral("map fit to the file")),
                 "The map did not move to the loaded polygon");
    }
}

void PlanFenceUITest::_testGeoMapBreachReturnPointDragsOnlyOnTheFenceLayer_data()
{
    QTest::addColumn<QString>("tab");

    QTest::newRow("fence tab moves the point") << QStringLiteral("fence");
    QTest::newRow("other tab pans the map") << QStringLiteral("mission");
}

void PlanFenceUITest::_testGeoMapBreachReturnPointDragsOnlyOnTheFenceLayer()
{
    QFETCH(QString, tab);
    const bool expectMove = (tab == QStringLiteral("fence"));

    // Only ArduPilot planes use a breach return point
    if (!apmFirmwareSupported()) {
        QSKIP("ArduPilot firmware support is not built");
    }
    setOfflineVehicle(QGCMAVLink::FirmwareClassArduPilot, QGCMAVLink::VehicleClassFixedWing);

    GeoFenceController* fence = nullptr;
    QQuickItem* map = nullptr;
    QVERIFY_NO_FAILURE(_startOnTab(tab, fence, map));

    const QGeoCoordinate mapCenter = map->property("center").value<QGeoCoordinate>();
    const double altitude = 55.0;
    fence->setBreachReturnPoint(QGeoCoordinate(mapCenter.latitude(), mapCenter.longitude(), altitude).atDistanceAndAzimuth(200, 225));
    QQuickItem* const marker = findVisibleItem(_rootItem, QStringLiteral("geoMapBreachReturnPoint"));
    QVERIFY2(marker, "The breach return point marker is not shown");

    const auto windowPoint = [map](const QGeoCoordinate& coordinate) {
        QVariant point;
        QMetaObject::invokeMethod(map, "fromCoordinate", Q_RETURN_ARG(QVariant, point), Q_ARG(QVariant, QVariant::fromValue(coordinate)), Q_ARG(QVariant, false));
        return map->mapToScene(point.toPointF()).toPoint();
    };
    const QGeoCoordinate before = fence->breachReturnPoint();
    const QPoint start = windowPoint(before);
    const QPoint delta(-60, 40);
    dragMouse(start, start + delta);

    if (expectMove) {
        // The point ends up under the cursor and keeps the altitude set in the inspector
        QVERIFY2(waitForCondition(
                     [&] { return (windowPoint(fence->breachReturnPoint()) - (start + delta)).manhattanLength() <= 4; }, TestTimeout::mediumMs(), QStringLiteral("point dragged")),
                 "Dragging the breach return point did not move it under the cursor");
        QVERIFY(qFuzzyCompare(fence->breachReturnPoint().altitude(), altitude));
    } else {
        QVERIFY2(waitForCondition([&] { return (windowPoint(before) - start).manhattanLength() > 20; }, TestTimeout::mediumMs(), QStringLiteral("map panned")),
                 "Dragging the breach return point off the Fence tab did not pan the map");
        QCOMPARE(fence->breachReturnPoint(), before);
    }
}

void PlanFenceUITest::_testGeoMapFenceClickSelectsTheFenceUnderIt_data()
{
    QTest::addColumn<QString>("target");
    QTest::addColumn<QString>("expectedRow");
    QTest::addColumn<bool>("drillIn");
    QTest::addColumn<bool>("reopenAfterBack");

    QTest::newRow("polygon") << QStringLiteral("polygon") << QStringLiteral("planPanel_fenceRow_polygon_0") << false << false;
    QTest::newRow("smaller of overlapping fences") << QStringLiteral("nestedCircle") << QStringLiteral("planPanel_fenceRow_circle_0") << false << false;
    QTest::newRow("outside every fence keeps the selection") << QStringLiteral("outside") << QStringLiteral("planPanel_fenceRow_polygon_0") << false << false;
    // The marker sits inside the polygon: the click goes to the marker, not to the fence under it
    QTest::newRow("breach return point") << QStringLiteral("breach") << QStringLiteral("planPanel_fenceRow_breach") << false << false;
    // Where the list and the inspector take turns, a pick on the map shows the inspector as a row click does
    QTest::newRow("polygon reopens after Back in the drill-in layout") << QStringLiteral("polygon") << QStringLiteral("planPanel_fenceRow_polygon_0") << true << true;
    QTest::newRow("circle reopens after Back in the drill-in layout") << QStringLiteral("nestedCircle") << QStringLiteral("planPanel_fenceRow_circle_0") << true << true;
    QTest::newRow("breach return point in the drill-in layout") << QStringLiteral("breach") << QStringLiteral("planPanel_fenceRow_breach") << true << false;
}

void PlanFenceUITest::_testGeoMapFenceClickSelectsTheFenceUnderIt()
{
    QFETCH(QString, target);
    QFETCH(QString, expectedRow);
    QFETCH(bool, drillIn);
    QFETCH(bool, reopenAfterBack);

    // Only ArduPilot planes use a breach return point
    if (target == QStringLiteral("breach")) {
        if (!apmFirmwareSupported()) {
            QSKIP("ArduPilot firmware support is not built");
        }
        setOfflineVehicle(QGCMAVLink::FirmwareClassArduPilot, QGCMAVLink::VehicleClassFixedWing);
    }

    GeoFenceController* fence = nullptr;
    QQuickItem* map = nullptr;
    QVERIFY_NO_FAILURE(_startOnTab(QStringLiteral("fence"), fence, map));
    QVERIFY2(clickButton(QStringLiteral("planPanel_fenceAddPolygon")), "Failed to click + Polygon");
    QVERIFY2(clickButton(QStringLiteral("planPanel_fenceAddCircle")), "Failed to click + Circle");
    QVERIFY2(waitForCondition([&] { return fence->polygons()->count() == 1 && fence->circles()->count() == 1; }, TestTimeout::mediumMs(), QStringLiteral("fences added")),
             "The fences were not added");
    QObject* const polygon = fence->polygons()->get(0);
    QObject* const circle = fence->circles()->get(0);

    // A small circle inside the polygon, away from the polygon's handles
    const QGeoCoordinate polygonCenter = polygon->property("center").value<QGeoCoordinate>();
    QGeoCoordinate corner;
    QMetaObject::invokeMethod(polygon, "vertexCoordinate", Q_RETURN_ARG(QGeoCoordinate, corner), Q_ARG(int, 0));
    const double cornerDistance = polygonCenter.distanceTo(corner);
    const QGeoCoordinate circleCenter = polygonCenter.atDistanceAndAzimuth(cornerDistance * 0.4, 45);
    circle->setProperty("center", QVariant::fromValue(circleCenter));
    fence->circles()->value<QGCMapCircle*>(0)->radius()->setRawValue(cornerDistance * 0.15);

    // The polygon starts selected, except when the click goes to the circle nested in it
    QVERIFY2(clickButton(target == QStringLiteral("nestedCircle") ? QStringLiteral("planPanel_fenceRow_polygon_0") : QStringLiteral("planPanel_fenceRow_circle_0")),
             "Failed to select the starting fence");

    const QRectF viewport = map->property("centerViewport").toRectF();
    QPointF point;
    if (target == QStringLiteral("outside")) {
        // The new polygon is inset from the viewport edges
        point = QPointF(viewport.left() + viewport.width() * 0.04, viewport.center().y());
        QVERIFY2(clickButton(QStringLiteral("planPanel_fenceRow_polygon_0")), "Failed to select the polygon");
    } else {
        // Near enough to the center to be inside a polygon that is much taller than wide, as it is beside a wide panel
        const QGeoCoordinate clickCoordinate = (target == QStringLiteral("nestedCircle")) ? circleCenter : polygonCenter.atDistanceAndAzimuth(cornerDistance * 0.35, 225);
        if (target == QStringLiteral("breach")) {
            fence->setBreachReturnPoint(clickCoordinate);
            QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("geoMapBreachReturnPoint")), "The breach return point marker is not shown");
        }
        QVariant projected;
        QMetaObject::invokeMethod(map, "fromCoordinate", Q_RETURN_ARG(QVariant, projected), Q_ARG(QVariant, QVariant::fromValue(clickCoordinate)), Q_ARG(QVariant, false));
        point = projected.toPointF();
    }
    QVERIFY2(viewport.contains(point), "The click point is off screen");
    if (drillIn) {
        QQuickItem* const listInspector = findItem(_rootItem, QStringLiteral("planPanel_fenceListInspector"));
        QVERIFY(listInspector);
        listInspector->setProperty("layoutModeOverride", QStringLiteral("drillIn"));
        QVERIFY_NO_FAILURE(verifyVisibility(QStringLiteral("planPanel_fenceInspector_title"), false, QStringLiteral("list shown before the map click")));
    }
    QTest::mouseClick(_window, Qt::LeftButton, Qt::NoModifier, map->mapToScene(point).toPoint());

    QCOMPARE(polygon->property("interactive").toBool(), expectedRow.contains(QStringLiteral("polygon")));
    QCOMPARE(circle->property("interactive").toBool(), expectedRow.contains(QStringLiteral("circle")));
    QString expectedTitle;
    if (expectedRow.contains(QStringLiteral("polygon"))) {
        expectedTitle = QStringLiteral("Polygon 1");
    } else if (expectedRow.contains(QStringLiteral("circle"))) {
        expectedTitle = QStringLiteral("Circle 1");
    } else {
        expectedTitle = QStringLiteral("Breach return point");
    }
    verifyText(QStringLiteral("planPanel_fenceInspector_title"), expectedTitle, QStringLiteral("inspector of the fence selected by the map click"));
    if (!drillIn) {
        verifyProperty(expectedRow, "selected", true, QStringLiteral("fence selected by the map click"));
    }
    if (reopenAfterBack) {
        QVERIFY2(clickButton(QStringLiteral("planPanel_fenceInspector_back")), "Failed to return to the fence list");
        QVERIFY_NO_FAILURE(verifyVisibility(QStringLiteral("planPanel_fenceInspector_title"), false, QStringLiteral("inspector closed after Back")));

        QTest::mouseClick(_window, Qt::LeftButton, Qt::NoModifier, map->mapToScene(point).toPoint());
        verifyVisibility(QStringLiteral("planPanel_fenceInspector_title"), true, QStringLiteral("inspector reopened after clicking the selected fence"));
        verifyText(QStringLiteral("planPanel_fenceInspector_title"), expectedTitle, QStringLiteral("clicking the selected fence reopens its inspector"));
    }
}

void PlanFenceUITest::_testFenceTabAddsSelectsAndEditsFences()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());
    QVERIFY_NO_FAILURE(_setHome());

    PlanMasterController* const master = _planMasterController();
    QVERIFY(master);
    GeoFenceController* const fence = master->geoFenceController();
    QVERIFY2(fence->supported(), "Offline vehicle should support GeoFence");

    QVERIFY2(_selectTab(QStringLiteral("fence")), "Failed to open the Fence tab");
    QVERIFY_NO_FAILURE(verifyVisibility(QStringLiteral("planPanel_fenceInspector_title"), false, QStringLiteral("no inspector without selection")));

    // A new polygon becomes the selected fence and the one edited on the map
    QVERIFY2(clickButton(QStringLiteral("planPanel_fenceAddPolygon")), "Failed to click + Polygon");
    QVERIFY2(waitForCondition([&] { return fence->polygons()->count() == 1; }, TestTimeout::mediumMs(), QStringLiteral("polygon added")), "+ Polygon did not add a polygon");
    QObject* const polygon = fence->polygons()->get(0);
    verifyVisibility(QStringLiteral("planPanel_fenceRow_polygon_0"), true, QStringLiteral("polygon row"));
    verifyProperty(QStringLiteral("planPanel_fenceRow_polygon_0"), "selected", true, QStringLiteral("new polygon selected"));
    verifyText(QStringLiteral("planPanel_fenceInspector_title"), QStringLiteral("Polygon 1"), QStringLiteral("polygon title"));
    QVERIFY(polygon->property("interactive").toBool());
    QVERIFY_NO_FAILURE();

    // Include/Exclude follows the fence in both directions
    verifyProperty(QStringLiteral("planPanel_fenceInclusion"), "currentIndex", 0, QStringLiteral("new fences include"));
    polygon->setProperty("inclusion", false);
    verifyProperty(QStringLiteral("planPanel_fenceInclusion"), "currentIndex", 1, QStringLiteral("inclusion change shown"));
    QVERIFY_NO_FAILURE(verifyText(QStringLiteral("planPanel_fenceRowMeta"), QStringLiteral("Exclude"), QStringLiteral("row meta follows inclusion")));

    // A new circle takes the selection and the edit state from the polygon
    QVERIFY2(clickButton(QStringLiteral("planPanel_fenceAddCircle")), "Failed to click + Circle");
    QVERIFY2(waitForCondition([&] { return fence->circles()->count() == 1; }, TestTimeout::mediumMs(), QStringLiteral("circle added")), "+ Circle did not add a circle");
    QObject* const circle = fence->circles()->get(0);
    verifyProperty(QStringLiteral("planPanel_fenceRow_circle_0"), "selected", true, QStringLiteral("new circle selected"));
    verifyProperty(QStringLiteral("planPanel_fenceRow_polygon_0"), "selected", false, QStringLiteral("polygon deselected"));
    verifyText(QStringLiteral("planPanel_fenceInspector_title"), QStringLiteral("Circle 1"), QStringLiteral("circle title"));
    verifyVisibility(QStringLiteral("planPanel_fenceRadius"), true, QStringLiteral("circle radius field"));
    QVERIFY(circle->property("interactive").toBool());
    QVERIFY(!polygon->property("interactive").toBool());
    QVERIFY_NO_FAILURE();

    // Home is not offered on firmware without home circles, but an existing home circle can be turned off
    QVERIFY(!fence->homeCircleSupported());
    verifyVisibility(QStringLiteral("planPanel_fenceHomeCentered"), false, QStringLiteral("Home hidden when unsupported"));
    circle->setProperty("inclusion", false);
    circle->setProperty("homeCentered", true);
    verifyVisibility(QStringLiteral("planPanel_fenceHomeCentered"), true, QStringLiteral("Home shown for a home circle"));
    verifyProperty(QStringLiteral("planPanel_fenceHomeCentered"), "checked", true, QStringLiteral("Home checked"));
    verifyProperty(QStringLiteral("planPanel_fenceInclusion"), "currentIndex", 0, QStringLiteral("home circles include"));
    QVERIFY_NO_FAILURE(verifyEnabled(QStringLiteral("planPanel_fenceInclusion"), false, QStringLiteral("home circles are include only")));
    QVERIFY2(clickButton(QStringLiteral("planPanel_fenceHomeCentered")), "Failed to click Home");
    QVERIFY2(waitForCondition([&] { return !circle->property("homeCentered").toBool(); }, TestTimeout::mediumMs(), QStringLiteral("Home turned off")),
             "Unticking Home did not turn the home circle off");
    verifyEnabled(QStringLiteral("planPanel_fenceInclusion"), true, QStringLiteral("inclusion editable again"));
    QVERIFY_NO_FAILURE(verifyVisibility(QStringLiteral("planPanel_fenceHomeCentered"), false, QStringLiteral("Home hidden again when unsupported")));

    // An invalid radius blocks selecting another fence until it is corrected
    QQuickItem* const radiusField = findItem(_rootItem, QStringLiteral("planPanel_fenceRadius"));
    QVERIFY(radiusField);
    QObject* const radiusTextField = radiusField->property("textField").value<QObject*>();
    QVERIFY(radiusTextField);
    const QVariant validRadius = radiusTextField->property("fact").value<QObject*>()->property("valueString");
    QVERIFY2(enterInvalidValue(radiusTextField), "Non-numeric radius was accepted");
    QVERIFY2(clickButton(QStringLiteral("planPanel_fenceRow_polygon_0")), "Failed to click the polygon row");
    verifyProperty(QStringLiteral("planPanel_fenceRow_circle_0"), "selected", true, QStringLiteral("selection blocked by the invalid radius"));
    QVERIFY2(clickButton(QStringLiteral("planPanel_fenceAddPolygon")), "Failed to click + Polygon");
    QCOMPARE(fence->polygons()->count(), 1);
    verifyProperty(QStringLiteral("planPanel_fenceRow_circle_0"), "selected", true, QStringLiteral("adding a fence blocked by the invalid radius"));
    QVERIFY(circle->property("interactive").toBool());
    QVERIFY(restoreValidValue(radiusTextField, validRadius));
    QVERIFY_NO_FAILURE();

    // Clicking a row selects that fence for map editing
    QVERIFY2(clickButton(QStringLiteral("planPanel_fenceRow_polygon_0")), "Failed to click the polygon row");
    QVERIFY2(waitForCondition([&] { return polygon->property("interactive").toBool() && !circle->property("interactive").toBool(); }, TestTimeout::mediumMs(),
                              QStringLiteral("row selects fence")),
             "Clicking a fence row did not make it the interactive fence");
    QVERIFY_NO_FAILURE(verifyVisibility(QStringLiteral("planPanel_fenceRadius"), false, QStringLiteral("radius hidden for polygons")));

    // Deleting the selected fence removes its row and closes the inspector
    QVERIFY2(clickButton(QStringLiteral("planPanel_fenceRow_polygon_0")), "Failed to select the polygon");
    QVERIFY2(clickButton(QStringLiteral("planPanel_fenceInspector_delete")), "Failed to click delete");
    QVERIFY2(waitForCondition([&] { return fence->polygons()->count() == 0; }, TestTimeout::mediumMs(), QStringLiteral("polygon deleted")), "Delete did not remove the polygon");
    verifyVisibility(QStringLiteral("planPanel_fenceInspector_title"), false, QStringLiteral("inspector closed after delete"));
    QVERIFY2(waitForCondition(
                 [&] { return !findVisibleItem(_rootItem, QStringLiteral("planPanel_fenceRow_polygon_0"), 0); }, TestTimeout::mediumMs(), QStringLiteral("polygon row removed")),
             "Deleted polygon still has a row");

    // The selection does not outlive its fences, so a plan loaded later does not open on a stale selection
    QVERIFY2(clickButton(QStringLiteral("planPanel_fenceRow_circle_0")), "Failed to select the circle");
    verifyProperty(QStringLiteral("planPanel_page_fence"), "selectedKind", QStringLiteral("circle"), QStringLiteral("circle selected before clearing"));
    fence->removeAll();
    verifyProperty(QStringLiteral("planPanel_page_fence"), "selectedKind", QString(), QStringLiteral("selection cleared with the fences"));
}

void PlanFenceUITest::_testBreachReturnPointOnlyForArduPilotPlanes_data()
{
    QTest::addColumn<int>("firmwareClass");
    QTest::addColumn<int>("vehicleClass");
    QTest::addColumn<bool>("supported");

    // PX4 ignores the point; of ArduPilot only Plane flies to it
    QTest::newRow("PX4 multi-rotor") << int(QGCMAVLink::FirmwareClassPX4) << int(QGCMAVLink::VehicleClassMultiRotor) << false;
    QTest::newRow("PX4 fixed-wing") << int(QGCMAVLink::FirmwareClassPX4) << int(QGCMAVLink::VehicleClassFixedWing) << false;
    QTest::newRow("ArduPilot multi-rotor") << int(QGCMAVLink::FirmwareClassArduPilot) << int(QGCMAVLink::VehicleClassMultiRotor) << false;
    QTest::newRow("ArduPilot rover") << int(QGCMAVLink::FirmwareClassArduPilot) << int(QGCMAVLink::VehicleClassRoverBoat) << false;
    QTest::newRow("ArduPilot fixed-wing") << int(QGCMAVLink::FirmwareClassArduPilot) << int(QGCMAVLink::VehicleClassFixedWing) << true;
    QTest::newRow("ArduPilot VTOL") << int(QGCMAVLink::FirmwareClassArduPilot) << int(QGCMAVLink::VehicleClassVTOL) << true;
}

void PlanFenceUITest::_testBreachReturnPointOnlyForArduPilotPlanes()
{
    QFETCH(int, firmwareClass);
    QFETCH(int, vehicleClass);
    QFETCH(bool, supported);

    if ((firmwareClass == QGCMAVLink::FirmwareClassArduPilot) && !apmFirmwareSupported()) {
        QSKIP("ArduPilot firmware support is not built");
    }
    setOfflineVehicle(firmwareClass, vehicleClass);

    QVERIFY_NO_FAILURE(_startPlanPanel());
    QVERIFY_NO_FAILURE(_setHome());

    GeoFenceController* const fence = _planMasterController()->geoFenceController();
    QCOMPARE(fence->breachReturnSupported(), supported);
    QVERIFY2(_selectTab(QStringLiteral("fence")), "Failed to open the Fence tab");
    // Waiting for the polygon row shows the list has been built
    QVERIFY2(clickButton(QStringLiteral("planPanel_fenceAddPolygon")), "Failed to click + Polygon");
    verifyVisibility(QStringLiteral("planPanel_fenceRow_polygon_0"), true, QStringLiteral("polygon row"));
    QVERIFY_NO_FAILURE(verifyVisibility(QStringLiteral("planPanel_fenceRow_breach"), supported, QStringLiteral("breach row")));

    if (!supported) {
        // A point from a plan file is kept but not shown
        QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
        QVERIFY(map);
        fence->setBreachReturnPoint(map->property("center").value<QGeoCoordinate>());
        QVERIFY(!findVisibleItem(_rootItem, QStringLiteral("geoMapBreachReturnPoint"), 0));
        return;
    }

    // Set and removed from its inspector, which has no altitude: Plane returns at FENCE_RET_ALT
    QVERIFY2(clickButton(QStringLiteral("planPanel_fenceRow_breach")), "Failed to click the breach row");
    verifyText(QStringLiteral("planPanel_fenceInspector_title"), QStringLiteral("Breach return point"), QStringLiteral("breach title"));
    verifyVisibility(QStringLiteral("planPanel_fenceInspector_delete"), false, QStringLiteral("breach cannot be deleted"));
    QVERIFY2(clickButton(QStringLiteral("planPanel_fenceBreachToggle")), "Failed to set the breach return point");
    QVERIFY2(waitForCondition([&] { return fence->breachReturnPoint().isValid(); }, TestTimeout::mediumMs(), QStringLiteral("breach set")),
             "Set at map center did not set the breach return point");
    QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("geoMapBreachReturnPoint")), "The breach return point is not shown on the map");
    QVERIFY2(clickButton(QStringLiteral("planPanel_fenceBreachToggle")), "Failed to remove the breach return point");
    QVERIFY2(waitForCondition([&] { return !fence->breachReturnPoint().isValid(); }, TestTimeout::mediumMs(), QStringLiteral("breach removed")),
             "Remove did not clear the breach return point");
}

void PlanFenceUITest::_testFenceInspectorStepsAcrossEntriesInDrillIn()
{
    QVERIFY_NO_FAILURE(_startPlanPanel());
    QVERIFY_NO_FAILURE(_setHome());

    GeoFenceController* const fence = _planMasterController()->geoFenceController();
    QVERIFY2(_selectTab(QStringLiteral("fence")), "Failed to open the Fence tab");
    QVERIFY2(clickButton(QStringLiteral("planPanel_fenceAddPolygon")), "Failed to add a polygon");
    QVERIFY2(clickButton(QStringLiteral("planPanel_fenceAddCircle")), "Failed to add a circle");
    QVERIFY2(waitForCondition([&] { return fence->polygons()->count() == 1 && fence->circles()->count() == 1; }, TestTimeout::mediumMs(), QStringLiteral("fences added")),
             "Fences were not added");

    QQuickItem* const listInspector = findItem(_rootItem, QStringLiteral("planPanel_fenceListInspector"));
    QVERIFY(listInspector);
    QCOMPARE(listInspector->property("layoutMode").toString(), QStringLiteral("split"));
    verifyVisibility(QStringLiteral("planPanel_fenceInspector_back"), false, QStringLiteral("no back button when split"));
    listInspector->setProperty("layoutModeOverride", QStringLiteral("drillIn"));
    verifyVisibility(QStringLiteral("planPanel_fenceList"), true, QStringLiteral("list first in drill-in"));
    QVERIFY_NO_FAILURE(verifyVisibility(QStringLiteral("planPanel_fenceInspector_title"), false, QStringLiteral("inspector hidden in drill-in")));

    QVERIFY2(clickButton(QStringLiteral("planPanel_fenceRow_polygon_0")), "Failed to open the polygon");
    verifyText(QStringLiteral("planPanel_fenceInspector_title"), QStringLiteral("Polygon 1"), QStringLiteral("polygon opened"));
    verifyVisibility(QStringLiteral("planPanel_fenceList"), false, QStringLiteral("list hidden while inspecting"));
    QVERIFY_NO_FAILURE(verifyEnabled(QStringLiteral("planPanel_fenceInspector_previous"), false, QStringLiteral("no entry before the first")));

    // Stepping walks polygons, then circles, in list order
    QVERIFY2(clickButton(QStringLiteral("planPanel_fenceInspector_next")), "Failed to step to the circle");
    verifyText(QStringLiteral("planPanel_fenceInspector_title"), QStringLiteral("Circle 1"), QStringLiteral("stepped to circle"));
    verifyEnabled(QStringLiteral("planPanel_fenceInspector_next"), false, QStringLiteral("no entry after the last"));
    QVERIFY(fence->circles()->get(0)->property("interactive").toBool());
    QVERIFY2(clickButton(QStringLiteral("planPanel_fenceInspector_previous")), "Failed to step back");
    QVERIFY_NO_FAILURE(verifyText(QStringLiteral("planPanel_fenceInspector_title"), QStringLiteral("Polygon 1"), QStringLiteral("stepped back")));

    QVERIFY2(clickButton(QStringLiteral("planPanel_fenceInspector_back")), "Failed to go back to the list");
    verifyVisibility(QStringLiteral("planPanel_fenceList"), true, QStringLiteral("list after back"));
    verifyVisibility(QStringLiteral("planPanel_fenceInspector_title"), false, QStringLiteral("inspector after back"));
}
