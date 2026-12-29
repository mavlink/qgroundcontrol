# ============================================================================
# GeoMap Unit Tests
# Tests for the GeoMap engine backend
# ============================================================================

# The tests reuse file-local helper names (kViewport, kCenter, setupCamera, ...), so they cannot share unity units.
file(GLOB _geomap_test_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cc")
set_source_files_properties(
    ${_geomap_test_sources}
    TARGET_DIRECTORY
    QGCUnitTests
    PROPERTIES
        SKIP_UNITY_BUILD_INCLUSION ON
)

target_include_directories(
    QGCUnitTests
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/Osm
)

qt_add_resources(
    ${CMAKE_PROJECT_NAME} "OsmTest_res"
    PREFIX "/unittest"
    BASE Osm
    FILES
        Osm/map_sim_small.osm
        Osm/test_buildings.osm
)

add_qgc_test_suites(
    BuildingGeometryTest
    CheckerboardTextureDataTest
    DrapedPolygonTest
    ElevationTilePyramidTest
    FenceWallGeometryTest
    FlightPathGeometryTest
    GeoSceneTest
    GeoMapCameraTest
    GeoMapItemTest
    GeoMapProjectedPathTest
    HeightFieldTest
    HeightSourceTest
    Osm/OsmBuildingsTest
    Osm/OsmParserThreadTest
    PaperPlaneGeometryTest
    PatchGeometryTest
    PatchTextureDataTest
    SurfaceAnalysisTest
    SurfaceModelTest
    SurfacePatchModelTest
    TileMathTest
    LABELS Unit
)
add_qgc_test_suites(
    SurfacePatchImageryTest
    TileImageSourceTest
    LABELS Integration
)
add_qgc_test_suites(TerrariumTileFetcherTest LABELS Integration Terrain)
