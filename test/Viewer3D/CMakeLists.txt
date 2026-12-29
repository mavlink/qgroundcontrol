# ============================================================================
# Viewer3D Unit Tests
# Tests for 3D viewer geometry, parsing, and coordinate utilities
# ============================================================================

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Providers/Osm)

qt_add_resources(
    ${CMAKE_PROJECT_NAME} "Viewer3DTest_res"
    PREFIX "/unittest"
    BASE Providers/Osm
    FILES
        Providers/Osm/map_sim_small.osm
        Providers/Osm/test_buildings.osm
)

add_qgc_test_suites(
    Providers/Osm/CityMapGeometryTest
    Viewer3DCameraControllerTest
    Providers/Osm/OsmBuildingsTest
    Providers/Osm/OsmParserTest
    Providers/Osm/OsmParserThreadTest
    Viewer3DTerrainGeometryTest
    Viewer3DTerrainTextureTest
    Viewer3DTileQueryTest
    Viewer3DTileReplyTest
    GeoCoordinateTypeTest
    Viewer3DInstancingTest
    Viewer3DManagerTest
    Viewer3DMapProviderTest
    LABELS Unit Viewer3D
)
