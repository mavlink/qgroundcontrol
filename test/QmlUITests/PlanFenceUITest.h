#pragma once

#include <QtCore/QString>

#include "PlanPanelUITestBase.h"

class GeoFenceController;
class QQuickItem;

/// UI test for the Fence tab and the fences on the Plan View map. Tests are offline unless they connect a MockLink.
class PlanFenceUITest : public PlanPanelUITestBase
{
    Q_OBJECT

public:
    PlanFenceUITest() = default;

private slots:
    void _testFenceTabAddsFenceInsideTheGeoMapViewport_data();
    void _testFenceTabAddsFenceInsideTheGeoMapViewport();
    void _testFenceTabAddsFenceInsideTheViewportOverTheDateline_data();
    void _testFenceTabAddsFenceInsideTheViewportOverTheDateline();
    void _testGeoMapFenceIsEditedOnlyOnTheFenceLayer_data();
    void _testGeoMapFenceIsEditedOnlyOnTheFenceLayer();
    void _testGeoMapFencePolygonSplitHandleInsertsVertex();
    void _testGeoMapFencePolygonMenuActsOnClickedHandle_data();
    void _testGeoMapFencePolygonMenuActsOnClickedHandle();
    void _testGeoMapFencePolygonToolsReshapeThePolygon_data();
    void _testGeoMapFencePolygonToolsReshapeThePolygon();
    void _testGeoMapBreachReturnPointDragsOnlyOnTheFenceLayer_data();
    void _testGeoMapBreachReturnPointDragsOnlyOnTheFenceLayer();
    void _testGeoMapFenceClickSelectsTheFenceUnderIt_data();
    void _testGeoMapFenceClickSelectsTheFenceUnderIt();
    void _testFenceTabAddsSelectsAndEditsFences();
    void _testBreachReturnPointOnlyForArduPilotPlanes_data();
    void _testBreachReturnPointOnlyForArduPilotPlanes();
    void _testFenceInspectorStepsAcrossEntriesInDrillIn();

private:
    /// Home set and \a tab open. Sets \a fence and \a map.
    void _startOnTab(const QString& tab, GeoFenceController*& fence, QQuickItem*& map);

    /// _startOnTab for the Fence tab, then a \a polygon added with its button
    void _startWithFencePolygon(GeoFenceController*& fence, QQuickItem*& map, QObject*& polygon);
};
