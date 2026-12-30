#include "PlanPanelUITestBase.h"

#include <cmath>

#include <QtCore/QList>
#include <QtCore/QMetaObject>
#include <QtCore/QObject>
#include <QtCore/QVariant>
#include <QtPositioning/QGeoCoordinate>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>

#include "AppSettings.h"
#include "Fact.h"
#include "GeoMapCamera.h"
#include "MissionController.h"
#include "PlanMasterController.h"
#include "QGCMapPolygon.h"
#include "QmlObjectListModel.h"
#include "RallyPointController.h"
#include "SettingsManager.h"
#include "Vehicle.h"

namespace {

// Tall enough that the panel is above the height where the list and inspector take turns
constexpr int kTallWindowHeight = 1400;

const char* kPlanPanel = "planPanel";

using PlanPanelUI::findGeoMapItems;
using PlanPanelUI::kTakeoffButton;
using PlanPanelUI::kWaypointButton;
using PlanPanelUI::tabObjectName;

}  // namespace

namespace PlanPanelUI {

QList<QQuickItem*> findGeoMapItems(QQuickItem* parent, const QString& objectName)
{
    QList<QQuickItem*> items;
    const auto children = parent->childItems();
    for (QQuickItem* const child : children) {
        if (child->objectName() == objectName) {
            items.append(child);
        }
        items.append(findGeoMapItems(child, objectName));
    }
    return items;
}

QPointF mapScreenPoint(QQuickItem* map, const QGeoCoordinate& coordinate)
{
    QVariant screenPoint;
    const bool projected =
        QMetaObject::invokeMethod(map, "fromCoordinate", Q_RETURN_ARG(QVariant, screenPoint), Q_ARG(QVariant, QVariant::fromValue(coordinate)), Q_ARG(QVariant, false));
    return projected ? screenPoint.toPointF() : QPointF(-1, -1);
}

void setSquareArea(QGCMapPolygon* polygon, const QGeoCoordinate& center, double size)
{
    const double cornerDistance = size / std::sqrt(2.0);
    polygon->appendVertices(QList<QGeoCoordinate>{center.atDistanceAndAzimuth(cornerDistance, 315), center.atDistanceAndAzimuth(cornerDistance, 45),
                                                  center.atDistanceAndAzimuth(cornerDistance, 135), center.atDistanceAndAzimuth(cornerDistance, 225)});
}

QPoint itemWindowCenter(const QQuickItem* item)
{
    return item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
}

QString tabObjectName(const QString& tab)
{
    return QStringLiteral("planPanel_tab_") + tab;
}

QQuickItem* findFactTextField(QQuickItem* root)
{
    if (!root || !root->isVisible()) {
        return nullptr;
    }
    if (root->property("validationError").isValid() && root->property("fact").isValid()) {
        return root;
    }
    const auto children = root->childItems();
    for (QQuickItem* child : children) {
        if (QQuickItem* const found = findFactTextField(child)) {
            return found;
        }
    }
    return nullptr;
}

bool enterInvalidValue(QObject* textField)
{
    textField->setProperty("text", QStringLiteral("not a number"));
    return QMetaObject::invokeMethod(textField, "_onEditingFinished") && textField->property("validationError").toBool();
}

bool restoreValidValue(QObject* textField, const QVariant& validText)
{
    textField->setProperty("text", validText);
    return QMetaObject::invokeMethod(textField, "_onEditingFinished") && !textField->property("validationError").toBool();
}

void setOfflineVehicle(int firmwareClass, int vehicleClass)
{
    AppSettings* const appSettings = SettingsManager::instance()->appSettings();
    appSettings->offlineEditingFirmwareClass()->setRawValue(firmwareClass);
    appSettings->offlineEditingVehicleClass()->setRawValue(vehicleClass);
}

}  // namespace PlanPanelUI

void PlanPanelUITestBase::_startPlanPanel()
{
    QVERIFY_NO_FAILURE(startUI());

    _openPlanView();
}

void PlanPanelUITestBase::_openPlanView()
{
    QVERIFY2(clickToolSelectDropdownButton(QStringLiteral("toolbar_viewPlan")), "Failed to navigate to Plan view");
    QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("mainView_plan")), "Plan view did not appear");
    QTest::qWait(_viewDelay);

    // Resizing while the Fly view is showing makes its map log a binding loop
    QVERIFY(_window);
    _window->resize(_window->width(), kTallWindowHeight);

    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY2(map, "planView_map not found");
    const QGeoCoordinate mapCenter(47.397742, 8.545594);
    map->setProperty("center", QVariant::fromValue(mapCenter));
    map->setProperty("zoomLevel", 15.0);
    QVERIFY2(waitForCondition(
                 [&] {
                     // The map re-centers on its settings binding while it first gets a size, so keep asking
                     map->setProperty("center", QVariant::fromValue(mapCenter));
                     const QGeoCoordinate c = map->property("center").value<QGeoCoordinate>();
                     return c.isValid() && (c.distanceTo(mapCenter) < 1.0);
                 },
                 TestTimeout::mediumMs()),
             "Map did not settle on the requested center");

    QVERIFY2(findVisibleItem(_rootItem, QLatin1String(kPlanPanel)), "Tabbed plan panel did not appear");
}

void PlanPanelUITestBase::_switchTo3D(QQuickItem* map, GeoMapCamera* camera)
{
    camera->setMode(GeoMapCamera::Mode::Mode3D);
    QVERIFY(QMetaObject::invokeMethod(map, "completeCameraAnimations"));
    QCOMPARE(camera->tilt(), GeoMapCamera::kDefault3DTilt);
}

void PlanPanelUITestBase::_clickMap(qreal fractionX, qreal fractionY)
{
    QVERIFY2(clickItemFraction(QStringLiteral("planView_map"), fractionX, fractionY), "Failed to click planView_map");
}

void PlanPanelUITestBase::_setHome()
{
    QVERIFY_NO_FAILURE(_clickMap(0.4, 0.5));
    QVERIFY2(waitForCondition(
                 [&] {
                     MissionController* const controller = _missionController();
                     return controller && controller->homePositionSet();
                 },
                 TestTimeout::mediumMs(), QStringLiteral("home position set")),
             "Map click on the Plan tab did not set home");
}

MissionController* PlanPanelUITestBase::_missionController()
{
    QQuickItem* const planView = findVisibleItem(_rootItem, QStringLiteral("mainView_plan"));
    if (!planView) {
        return nullptr;
    }
    return qobject_cast<MissionController*>(planView->property("_missionController").value<QObject*>());
}

QString PlanPanelUITestBase::_currentTab()
{
    QQuickItem* const panel = findVisibleItem(_rootItem, QLatin1String(kPlanPanel), 0);
    return panel ? panel->property("currentTab").toString() : QString();
}

bool PlanPanelUITestBase::_selectTab(const QString& tab)
{
    if (!clickButton(tabObjectName(tab))) {
        return false;
    }
    return waitForCondition([&] { return _currentTab() == tab; }, TestTimeout::mediumMs(), QStringLiteral("current tab %1").arg(tab));
}

void PlanPanelUITestBase::_setHomeAndOpenMission()
{
    QVERIFY_NO_FAILURE(_setHome());
    QVERIFY2(_selectTab(QStringLiteral("mission")), "Failed to open the Mission tab");
}

void PlanPanelUITestBase::_buildMission(int waypointCount)
{
    QVERIFY_NO_FAILURE(_setHomeAndOpenMission());

    QVERIFY2(clickButton(QLatin1String(kTakeoffButton)), "Failed to click Takeoff button");

    QVERIFY2(clickButton(QLatin1String(kWaypointButton)), "Failed to arm the Waypoint tool");
    for (int i = 0; i < waypointCount; i++) {
        QVERIFY_NO_FAILURE(_clickMap(0.2 + (0.1 * i), 0.3 + (0.08 * i)));
    }

    const int expectedItemCount = 2 + waypointCount;  // mission settings item and takeoff included
    QVERIFY2(waitForCondition(
                 [&] {
                     MissionController* const controller = _missionController();
                     return controller && controller->visualItems()->count() == expectedItemCount;
                 },
                 TestTimeout::mediumMs(), QStringLiteral("mission built")),
             "Mission items were not inserted");
}

PlanMasterController* PlanPanelUITestBase::_planMasterController()
{
    QQuickItem* const planView = findVisibleItem(_rootItem, QStringLiteral("mainView_plan"));
    return planView ? qvariant_cast<PlanMasterController*>(planView->property("_planMasterController")) : nullptr;
}

void PlanPanelUITestBase::_addGeoMapRallyPoint(QQuickItem*& marker)
{
    marker = nullptr;
    QVERIFY_NO_FAILURE(_startPlanPanel());

    QVERIFY_NO_FAILURE(_clickMap(0.4, 0.5));
    MissionController* const controller = _missionController();
    QVERIFY(controller);
    QVERIFY2(waitForCondition([&] { return controller->homePositionSet(); }, TestTimeout::mediumMs(), QStringLiteral("home set")), "Map click on the Plan tab did not set home");

    RallyPointController* const rally = _planMasterController()->rallyPointController();
    QVERIFY2(rally->supported(), "Offline vehicle should support rally points");
    QVERIFY2(_selectTab(QStringLiteral("rally")), "Failed to open the Rally tab");
    QVERIFY_NO_FAILURE(_clickMap(0.5, 0.5));
    QVERIFY2(waitForCondition([&] { return rally->points()->count() == 1; }, TestTimeout::mediumMs(), QStringLiteral("point added")), "Map click did not add a rally point");

    QQuickItem* const map = findVisibleItem(_rootItem, QStringLiteral("planView_map"));
    QVERIFY(map);
    QVERIFY2(waitForCondition(
                 [&] {
                     const auto markers = findGeoMapItems(map, QStringLiteral("geoMapRallyPoint"));
                     marker = markers.isEmpty() ? nullptr : markers.first();
                     return marker != nullptr;
                 },
                 TestTimeout::mediumMs(), QStringLiteral("rally marker")),
             "The rally point has no map marker");
}
