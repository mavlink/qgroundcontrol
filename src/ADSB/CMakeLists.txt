# ============================================================================
# ADS-B Module
# Automatic Dependent Surveillance-Broadcast for air traffic awareness
# ============================================================================

qgc_add_module(
    SOURCES
        ADSBTCPLink.cc
        ADSBTCPLink.h
        ADSBVehicle.cc
        ADSBVehicle.h
        ADSBVehicleManager.cc
        ADSBVehicleManager.h
)
