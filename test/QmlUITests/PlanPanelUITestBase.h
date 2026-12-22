#pragma once

#include <QtCore/QList>
#include <QtCore/QPoint>
#include <QtCore/QPointF>
#include <QtCore/QString>
#include <QtCore/QVariant>

#include "QmlUITestBase.h"

class MissionController;
class PlanMasterController;
class QGCMapPolygon;
class QGeoCoordinate;
class QQuickItem;

namespace PlanPanelUI {

inline constexpr const char* kInspectorTitle = "planPanel_inspectorTitle";
inline constexpr const char* kTakeoffButton = "planToolStrip_takeoffButton";
inline constexpr const char* kWaypointButton = "planToolStrip_waypointButton";

/// The GeoMap items live under Loaders, which only the item tree reaches
QList<QQuickItem*> findGeoMapItems(QQuickItem* parent, const QString& objectName);

/// The map loads the visuals of a mission item in the background. Until that is done \a item, a part of them, can
/// already be visible while its bindings are not all evaluated and it can't be dragged.
bool geoMapVisualsLoaded(const QQuickItem* item);

QPointF mapScreenPoint(QQuickItem* map, const QGeoCoordinate& coordinate);

/// Gives \a polygon a square of \a size meters around \a center
void setSquareArea(QGCMapPolygon* polygon, const QGeoCoordinate& center, double size);

/// Center of \a item in window coordinates
QPoint itemWindowCenter(const QQuickItem* item);

QString tabObjectName(const QString& tab);

QQuickItem* findFactTextField(QQuickItem* root);

/// Leaves an unparsable value in \a textField and validates it as losing focus would
bool enterInvalidValue(QObject* textField);

bool restoreValidValue(QObject* textField, const QVariant& validText);

/// Plans for an offline vehicle of the given classes. UnitTest::init() sets the defaults again.
void setOfflineVehicle(int firmwareClass, int vehicleClass);

}  // namespace PlanPanelUI

/// Common base for the UI tests of the tabbed Plan View panel and its map
class PlanPanelUITestBase : public QmlUITestBase
{
    Q_OBJECT

protected:
    /// Boots the UI and opens the Plan view with the map at a known center.
    void _startPlanPanel();

    /// Opens the Plan view of an already booted UI and puts the map at a known center
    void _openPlanView();

    /// Map click on the Plan tab sets home, which the other tabs need
    void _setHome();

    /// Sets the plan home by clicking the map while the Plan tab is active, then opens the Mission tab
    void _setHomeAndOpenMission();

    /// Home set, then a takeoff plus \a waypointCount waypoints. Leaves the Mission tab active.
    void _buildMission(int waypointCount);

    /// Home set, then one rally point added at the map center on the GeoMap engine. \a marker is its map marker.
    void _addGeoMapRallyPoint(QQuickItem*& marker);

    void _clickMap(qreal fractionX, qreal fractionY);
    bool _selectTab(const QString& tab);
    QString _currentTab();
    MissionController* _missionController();
    PlanMasterController* _planMasterController();
};
