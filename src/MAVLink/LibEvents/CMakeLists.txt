# ============================================================================
# LibEvents - MAVLink Event Handling
# Event logging, health reporting, and arming checks
# ============================================================================

# ============================================================================
# LibEvents Library Integration
# ============================================================================

include(CPMPatchCache)

set(_libevents_repository "https://github.com/mavlink/libevents.git")
set(_libevents_tag 759b546c54597694e8d3c9b2b248e64a04e32fa0)
# Exposes the event ID on HealthAndArmingChecks::Check so warning acknowledgements survive changing message values.
# Remove once upstream libevents provides it.
set(_libevents_patch "${CMAKE_CURRENT_LIST_DIR}/libevents-check-event-id.patch")
qgc_cpm_patch_cache_key(
    _libevents_cache_key
    GIT_REPOSITORY "${_libevents_repository}"
    GIT_TAG "${_libevents_tag}"
    PATCHES "${_libevents_patch}"
)

CPMAddPackage(
    NAME libevents
    GIT_REPOSITORY ${_libevents_repository}
    GIT_TAG ${_libevents_tag}
    SOURCE_SUBDIR libs/cpp
    # CPM's default source-cache key does not hash PATCHES file contents.
    CUSTOM_CACHE_KEY "${_libevents_cache_key}"
    PATCHES "${_libevents_patch}"
)

qt_add_library(
    QGCMAVLinkEvents STATIC
    EventHandler.cc
    HealthAndArmingCheckReport.cc
    LibEvents.cc
)
target_sources(
    QGCMAVLinkEvents
    PUBLIC
        FILE_SET HEADERS
        FILES
            EventHandler.h
            HealthAndArmingCheckReport.h
            LibEvents.h
)
# LibEvents.h exposes the upstream event and parser types to the vehicle event handler and its tests.
target_link_libraries(
    QGCMAVLinkEvents
    PUBLIC
        QGCMAVLink
        libevents
    PRIVATE
        QGCLoggingCategory
        QGCObjectModels
)
target_include_directories(QGCMAVLinkEvents SYSTEM PUBLIC ${libevents_SOURCE_DIR}/libs/cpp)
target_link_libraries(QGCCore PRIVATE QGCMAVLinkEvents)
qgc_configure_local_targets()
