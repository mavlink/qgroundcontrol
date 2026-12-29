include_guard(GLOBAL)

# earcut.hpp: header-only polygon triangulation, used by OsmParser.cc (Viewer3D), DrapedPolygon.cc and BuildingTile.cc (GeoMap).
# EXCLUDE_FROM_ALL prevents earcut's unconditional "fixtures" object library from compiling.
CPMAddPackage(
    NAME earcut_hpp
    GITHUB_REPOSITORY mapbox/earcut.hpp
    GIT_TAG f36ced7e50254738c4e5af1a239f5fb7b1094007
    GIT_CONFIG "${QGC_GIT_NO_SUBMODULES}"
    EXCLUDE_FROM_ALL YES
    OPTIONS
        "EARCUT_BUILD_TESTS OFF"
        "EARCUT_BUILD_BENCH OFF"
        "EARCUT_BUILD_VIZ OFF"
    SYSTEM YES
)
