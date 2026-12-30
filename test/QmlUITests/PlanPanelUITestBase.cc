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

    QVERIFY_NO_FAILURE(planView().centerMap());

    QVERIFY2(findVisibleItem(_rootItem, QLatin1String(kPlanPanel)), "Tabbed plan panel did not appear");
}

void PlanPanelUITestBase::_switchTo3D(QQuickItem* map, GeoMapCamera* camera)
{
    camera->setMode(GeoMapCamera::Mode::Mode3D);
    QVERIFY(QMetaObject::invokeMethod(map, "completeCameraAnimations"));
    QCOMPARE(camera->tilt(), GeoMapCamera::kDefault3DTilt);
}

void PlanPanelUITestBase::_setHomeAndOpenMission()
{
    QVERIFY_NO_FAILURE(planView().setHome());
    QVERIFY2(planView().selectTab(QStringLiteral("mission")), "Failed to open the Mission tab");
}

void PlanPanelUITestBase::_buildMission(int waypointCount)
{
    QVERIFY_NO_FAILURE(_setHomeAndOpenMission());

    QVERIFY2(clickButton(QLatin1String(kTakeoffButton)), "Failed to click Takeoff button");

    QVERIFY2(clickButton(QLatin1String(kWaypointButton)), "Failed to arm the Waypoint tool");
    for (int i = 0; i < waypointCount; i++) {
        QVERIFY_NO_FAILURE(planView().clickMap(0.2 + (0.1 * i), 0.3 + (0.08 * i)));
    }

    const int expectedItemCount = 2 + waypointCount;  // mission settings item and takeoff included
    QVERIFY2(waitForCondition(
                 [&] {
                     MissionController* const controller = planView().missionController();
                     return controller && controller->visualItems()->count() == expectedItemCount;
                 },
                 TestTimeout::mediumMs(), QStringLiteral("mission built")),
             "Mission items were not inserted");
}

void PlanPanelUITestBase::_addGeoMapRallyPoint(QQuickItem*& marker)
{
    marker = nullptr;
    QVERIFY_NO_FAILURE(_startPlanPanel());

    QVERIFY_NO_FAILURE(planView().setHome());

    RallyPointController* const rally = planView().planMasterController()->rallyPointController();
    QVERIFY2(rally->supported(), "Offline vehicle should support rally points");
    QVERIFY2(planView().selectTab(QStringLiteral("rally")), "Failed to open the Rally tab");
    QVERIFY_NO_FAILURE(planView().clickMap(0.5, 0.5));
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
