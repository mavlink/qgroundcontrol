#pragma once

#include "QmlItems.h"

class GeoMapCamera;
class MissionController;
class PlanMasterController;

/// The Plan View of a running UI, with its map and tabbed panel
class PlanViewItems : public QmlItems
{
public:
    using QmlItems::QmlItems;

    struct GeoMap
    {
        QQuickItem* map = nullptr;
        GeoMapCamera* camera = nullptr;
    };

    /// The GeoMap once it shows. Fails the test if it doesn't: call QVERIFY_NO_FAILURE().
    GeoMap geoMap() const;

    /// Puts the map at a known center and zoom, so that clicks on it are deterministic
    void centerMap() const;

    /// Click the map at a fractional position within its viewport. (0.5, 0.5) is the map center.
    void clickMap(qreal fractionX, qreal fractionY) const;

    /// Map click on the Plan tab sets home, which the other tabs need
    void setHome() const;

    /// Opens a tab of the panel, unless it is the current one
    bool selectTab(const QString& tab) const;
    QString currentTab() const;

    /// Null while the Plan view does not show
    QQuickItem* view() const;

    /// The view keeps its controllers while it is hidden
    PlanMasterController* planMasterController() const;
    MissionController* missionController() const;
};
