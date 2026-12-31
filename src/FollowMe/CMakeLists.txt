# ============================================================================
# Follow Me Module
# Enables vehicles to follow a ground station's GPS position
# ============================================================================

qgc_add_module(
    SOURCES
        FollowMe.cc
        FollowMe.h
)
target_sources(
    QGCVehicle
    PUBLIC
        FILE_SET follow_me
        TYPE HEADERS
        FILES
            GCSMotionReport.h
)
