#pragma once

#include <QtCore/QString>

#include "PlanPanelUITestBase.h"

class CorridorScanComplexItem;
class StructureScanComplexItem;
class TransectStyleComplexItem;
class VisualMissionItem;

/// UI test for the shapes of surveys, corridor scans and structure scans on the Plan View map. Tests are offline unless they connect a MockLink.
class PlanComplexItemUITest : public PlanPanelUITestBase
{
    Q_OBJECT

public:
    PlanComplexItemUITest() = default;

private slots:
    void _testGeoMapItemPolygonIsEditedOnlyWhileCurrent_data();
    void _testGeoMapItemPolygonIsEditedOnlyWhileCurrent();
    void _testGeoMapSurveyShowsAllTransectsOnlyWhileCurrent();
    void _testGeoMapSurveyTransectsFollowTheTerrainTheVehicleDoes();
    void _testGeoMapMissionPathIsNotDrawnAcrossAComplexItem();
    void _testGeoMapTraceClicksOnlyAddVerticesOfTheTracedShape_data();
    void _testGeoMapTraceClicksOnlyAddVerticesOfTheTracedShape();
    void _testGeoMapCorridorCenterlineIsEditedOnlyWhileCurrent();
    void _testGeoMapCorridorAreaIsDrawnAroundItsHoles_data();
    void _testGeoMapCorridorAreaIsDrawnAroundItsHoles();
    void _testGeoMapCorridorPolylineToolsReshapeTheCenterline_data();
    void _testGeoMapCorridorPolylineToolsReshapeTheCenterline();
    void _testGeoMapStructureScanIsDrawnAtTheAltitudesFlown_data();
    void _testGeoMapStructureScanIsDrawnAtTheAltitudesFlown();
    void _testGeoMapDimmedStructureScanIsOneOutlineFromAbove();
    void _testGeoMapStructureScanShowsItsDirectionOnlyWhileCurrent_data();
    void _testGeoMapStructureScanShowsItsDirectionOnlyWhileCurrent();
    void _testGeoMapStructureScanArrowsAreHiddenBehindTerrain();
    void _testGeoMapMissionPathMeetsTheStructureScanMarker_data();
    void _testGeoMapMissionPathMeetsTheStructureScanMarker();

private:
    /// A takeoff and a waypoint, then the complex item \a itemName, without a shape yet, as the current item on the
    /// GeoMap engine. Waits until a map item named \a visualsObjectName exists, which shows that the mission item's
    /// visuals are loaded. The Waypoint tool is left armed.
    void _addGeoMapComplexItem(const QString& itemName, VisualMissionItem*& item, const QString& visualsObjectName);

    /// _addGeoMapComplexItem for a Survey, which has no area yet
    void _addGeoMapSurvey(TransectStyleComplexItem*& survey);

    /// _addGeoMapComplexItem for a Corridor Scan, which has no centerline yet
    void _addGeoMapCorridorScan(CorridorScanComplexItem*& corridor);

    /// _addGeoMapComplexItem for a Structure Scan, which has no structure polygon yet
    void _addGeoMapStructureScan(StructureScanComplexItem*& structureScan);

    /// Gives \a structureScan a square structure polygon at the map center and waits for the flight polygon around it
    void _setSquareStructurePolygon(StructureScanComplexItem* structureScan);
};
