# ============================================================================
# Vehicle Module
# Core vehicle state management and MAVLink communication
# ============================================================================

qgc_add_module(
    SOURCES
        Autotune.cpp
        Autotune.h
        FTPController.cc
        FTPController.h
        FTPManager.cc
        FTPManager.h
        GPSVehicleBindings.cc
        GPSVehicleBindings.h
        HomePositionCoordinator.cc
        HomePositionCoordinator.h
        InitialConnectStateMachine.cc
        InitialConnectStateMachine.h
        MavCommandQueue.cc
        MavCommandQueue.h
        MAVLinkEventManager.cc
        MAVLinkEventManager.h
        MAVLinkLogManager.cc
        MAVLinkLogManager.h
        MAVLinkSigningKeys.cc
        MAVLinkSigningKeys.h
        MessageIntervalManager.cc
        MessageIntervalManager.h
        MultiVehicleManager.cc
        MultiVehicleManager.h
        NTRIPVehicleGgaSource.cc
        NTRIPVehicleGgaSource.h
        RemoteIDManager.cc
        RemoteIDManager.h
        RequestMessageCoordinator.cc
        RequestMessageCoordinator.h
        StandardModes.cc
        StandardModes.h
        TerrainProtocolHandler.cc
        TerrainProtocolHandler.h
        TerrainQueryCoordinator.cc
        TerrainQueryCoordinator.h
        TrajectoryPoints.cc
        TrajectoryPoints.h
        Vehicle.cc
        Vehicle.h
        VehicleLinkManager.cc
        VehicleLinkManager.h
        VehicleObjectAvoidance.cc
        VehicleObjectAvoidance.h
        VehicleReadiness.cc
        VehicleReadiness.h
        VehicleRTCMOutputs.cc
        VehicleRTCMOutputs.h
        VehicleSigningController.cc
        VehicleSigningController.h
        VehicleSupports.cc
        VehicleSupports.h
        VehicleTypes.h
)

add_subdirectory(Actuators)
add_subdirectory(ComponentInformation)
add_subdirectory(FactGroups)
add_subdirectory(Parameters)
add_subdirectory(StateMachine)
add_subdirectory(VehicleSetup)
