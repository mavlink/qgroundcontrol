# ============================================================================
# ADS-B Module
# Automatic Dependent Surveillance-Broadcast for air traffic awareness
# ============================================================================

target_sources(
    QGCCore
    PRIVATE
        ADSBTCPLink.cc
        ADSBTCPLink.h
        ADSBVehicle.cc
        ADSBVehicle.h
        ADSBVehicleManager.cc
        ADSBVehicleManager.h
)

target_include_directories(QGCCore PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
