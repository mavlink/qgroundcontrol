include_guard(GLOBAL)

# earcut.hpp: header-only polygon triangulation, used by DrapedPolygon.cc and BuildingTile.cc (GeoMap).
# EXCLUDE_FROM_ALL keeps earcut's install rules out of the QGC package.
CPMAddPackage(
    NAME earcut_hpp
    GITHUB_REPOSITORY mapbox/earcut.hpp
    GIT_TAG v3.2.5
    EXCLUDE_FROM_ALL YES
    OPTIONS
        "EARCUT_BUILD_TESTS OFF"
        "EARCUT_BUILD_BENCH OFF"
        "EARCUT_BUILD_VIZ OFF"
    SYSTEM YES
)
