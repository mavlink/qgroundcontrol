#pragma once

#include "PlanPanelUITestBase.h"

/// UI test for the Rally tab and the rally points on the Plan View map. Tests are offline unless they connect a MockLink.
class PlanRallyUITest : public PlanPanelUITestBase
{
    Q_OBJECT

public:
    PlanRallyUITest() = default;

private slots:
    void _testGeoMapRallyMarkerClickSelectsPoint();
    void _testGeoMapRallyMarkerDragMovesOnlyTheCurrentPoint_data();
    void _testGeoMapRallyMarkerDragMovesOnlyTheCurrentPoint();
    void _testGeoMapRallyMarkerHeightFollowsFirmwareAndFrame_data();
    void _testGeoMapRallyMarkerHeightFollowsFirmwareAndFrame();
    void _testGeoMapRallyGroundMarkingMatchesMarkerSize_data();
    void _testGeoMapRallyGroundMarkingMatchesMarkerSize();
    void _testRallyTabListsSelectsAndDeletesPoints();
    void _testRallyInspectorStepsInDrillIn();
};
