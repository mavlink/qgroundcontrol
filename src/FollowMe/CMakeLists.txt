# ============================================================================
# Follow Me Module
# Enables vehicles to follow a ground station's GPS position
# ============================================================================

target_sources(
    QGCCore
    PRIVATE
        FollowMe.cc
        FollowMe.h
)

target_include_directories(QGCCore PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
