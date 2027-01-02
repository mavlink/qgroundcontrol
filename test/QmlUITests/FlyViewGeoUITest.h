#pragma once

#include "QmlUITestBase.h"

/// UI test for the GeoMap Fly View.
///
/// Verifies that the GeoMap adapter loads at startup and camera gestures (pan, orbit,
/// wheel zoom, pinch zoom, two-finger twist) drive the camera correctly, while a drag
/// starting on an item above the map, or a thumb on a virtual joystick, leaves it
/// alone. A click that closes a drop panel is not a map click. Also covers the 2D/3D
/// mode toggle and compass, orbit/loiter circle editing, and
/// restoring the camera mode, heading and tilt at startup and saving them outside its tile,
/// restoring the map position and zoom at startup and sharing them with Plan view,
/// including across window resizes and swaps with the video, zooming to a mission
/// downloaded from the vehicle, picking among overlapping waypoint markers, and the
/// gimbal azimuth arrow and vehicle label of the vehicle markers, and the buildings of an OSM file.
class FlyViewGeoUITest : public QmlUITestBase
{
    Q_OBJECT

private slots:
    void _testEngineEnabledAtStartup();
    void _testStationaryGcsMarker();
    void _testCameraViewRestoredAtStartup_data();
    void _testCameraViewRestoredAtStartup();
    void _testCameraViewSavedOutsideTile();
    void _testCloseInTileKeepsSavedCameraView();
    void _testCameraGestures();
    void _testGesturesOnItemsAboveMap_data();
    void _testGesturesOnItemsAboveMap();
    void _testClickClosingDropPanelIsNotMapClick_data();
    void _testClickClosingDropPanelIsNotMapClick();
    void _testMapPansThroughToolbarGap();
    void _testNarrowToolbarScrolls();
    void _testVirtualJoystickKeepsThumb_data();
    void _testVirtualJoystickKeepsThumb();
    void _testModeToggleAndCompass();
    void _testDebugHillsToggle();
    void _testBuildingsShownIn3D();
    void _testCircleEditHandles_data();
    void _testCircleEditHandles();
    void _testLoiterRadiusEdit();
    void _testMapViewSharedWithPlanView();
    void _testHeadingSharedWithPlanViewModeAndTiltAreNot();
    void _testResizeKeepsSharedZoom();
    void _testTileExitAppliesSharedZoom();
    void _testFitRtkBase_data();
    void _testFitRtkBase();
    void _testCenterRtkBaseWithoutVehicle();
    void _testFitAirborneRtkVehicle();
    void _testKeepCenteredAirborneVehicleAtViewportCenter_data();
    void _testKeepCenteredAirborneVehicleAtViewportCenter();
    void _testZoomToMissionFromVehicle_data();
    void _testZoomToMissionFromVehicle();
    void _testOverlappingMarkersPicker_data();
    void _testOverlappingMarkersPicker();
    void _testMissionLoiterCircleIsNotEditable();
    void _testVehicleMarkerGimbalAzimuth();
    void _testVehicleMarkerLabelsWithSeveralVehicles();
};
