# ============================================================================
# GeoMap Module
# Custom 2D/3D map engine
# ============================================================================

target_sources(
    ${CMAKE_PROJECT_NAME}
    PRIVATE
        BilinearUV.h
        DrapedPolygon.cc
        DrapedPolygon.h
        ElevationTilePyramid.cc
        ElevationTilePyramid.h
        HeightField.cc
        HeightField.h
        HeightSource.cc
        HeightSource.h
        PatchMesh.h
        PatchSampler.cc
        PatchSampler.h
        SurfaceAnalysis.cc
        SurfaceAnalysis.h
        SurfaceModel.cc
        SurfaceModel.h
        TerrariumTileFetcher.cc
        TerrariumTileFetcher.h
        TileImageSource.cc
        TileImageSource.h
        TileMath.cc
        TileMath.h
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# Triangulates the polygons in DrapedPolygon.cc and BuildingTile.cc
include(Earcut)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE earcut_hpp::earcut_hpp)

qt_add_library(GeoMapModule STATIC)

qt_add_qml_module(
    GeoMapModule
    URI QGroundControl.GeoMap
    VERSION 1.0
    RESOURCE_PREFIX /qml
    IMPORTS
        QtQuick
        QtQuick3D
        QtQuick3D.Helpers
        QtQuick.Shapes
    SOURCES
        BuildingGeometry.cc
        BuildingGeometry.h
        BuildingTile.cc
        BuildingTile.h
        CheckerboardTextureData.cc
        CheckerboardTextureData.h
        DrapedPolygonGeometry.cc
        DrapedPolygonGeometry.h
        FenceWallGeometry.cc
        FenceWallGeometry.h
        FlightPathGeometry.cc
        FlightPathGeometry.h
        GeoScene.cc
        GeoScene.h
        GeoMapCamera.cc
        GeoMapCamera.h
        GeoMapItem.cc
        GeoMapItem.h
        GeoMapProjectedPath.cc
        GeoMapProjectedPath.h
        GeoMapSpriteLayer.cc
        GeoMapSpriteLayer.h
        PaperPlaneGeometry.cc
        PaperPlaneGeometry.h
        PatchGeometry.cc
        PatchGeometry.h
        PatchTextureData.cc
        PatchTextureData.h
        SurfacePatchModel.cc
        SurfacePatchModel.h
    QML_FILES
        GeoMap.qml
        GeoMapADSBVehicleItem.qml
        GeoMapAltitude.js
        GeoMapBuildings.qml
        GeoMapCircle.qml
        GeoMapCircleVisuals.qml
        GeoMapControls.qml
        GeoMapCorridorScanVisual.qml
        GeoMapDragHandle.qml
        GeoMapDrapedArea.qml
        GeoMapDropLine.qml
        GeoMapDropShadow.qml
        GeoMapEditToolbar.qml
        GeoMapFenceWall.qml
        GeoMapFlightPath.qml
        GeoMapFWLandingPatternVisual.qml
        GeoMapGeoFenceVisuals.qml
        GeoMapLandingPatternVisuals.qml
        GeoMapLoiterCircle.qml
        GeoMapMarkerMouseArea.qml
        GeoMapMissionArrow.qml
        GeoMapMissionDirectionArrows.qml
        GeoMapMissionHeightBadge.qml
        GeoMapMissionItems.qml
        GeoMapMissionLabel.qml
        GeoMapMissionPath.qml
        GeoMapMissionSplitIndicator.qml
        GeoMapPathRibbon.qml
        GeoMapPin.qml
        GeoMapPolygon.qml
        GeoMapPolygonVisuals.qml
        GeoMapPolyline.qml
        GeoMapPolylineVisuals.qml
        GeoMapRallyPoint.qml
        GeoMapSegmentArrow.qml
        GeoMapSegmentLengthLabel.qml
        GeoMapSplitHandle.qml
        GeoMapStructureScanVisual.qml
        GeoMapTransectStyleVisuals.qml
        GeoMapVehicleItem.qml
        GeoMapView.qml
        GeoMapVTOLLandingPatternVisual.qml
        GeoMapWaypointItem.qml
    RESOURCES
        shaders/flightpath.frag
        shaders/flightpath.vert
)

target_link_libraries(
    GeoMapModule
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Positioning
        Qt6::Qml
        Qt6::Quick
        Qt6::Quick3D
    PRIVATE
        QGCLogging
        earcut_hpp::earcut_hpp
)

target_include_directories(GeoMapModule PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_subdirectory(Osm)
