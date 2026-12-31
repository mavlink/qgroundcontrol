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
        GPSVehicleBindings.cc
        GPSVehicleBindings.h
        HomePositionCoordinator.cc
        HomePositionCoordinator.h
        InitialConnectStateMachine.cc
        InitialConnectStateMachine.h
        MAVLinkEventManager.cc
        MAVLinkEventManager.h
        MAVLinkLogManager.cc
        MAVLinkLogManager.h
        MAVLinkSigningKeys.cc
        MAVLinkSigningKeys.h
        MultiVehicleManager.cc
        MultiVehicleManager.h
        ParameterBindings.cc
        NTRIPVehicleGgaSource.cc
        NTRIPVehicleGgaSource.h
        RemoteIDManager.cc
        RemoteIDManager.h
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
        VehicleServices.h
        VehicleSigningController.cc
        VehicleSigningController.h
        VehicleStateBindings.cc
        VehicleSupports.cc
        VehicleSupports.h
)

add_subdirectory(Actuators)
add_subdirectory(Commands)
add_subdirectory(ComponentInformation)
add_subdirectory(FactGroups)
add_subdirectory(FTP)
add_subdirectory(Parameters)
add_subdirectory(StateMachine)
add_subdirectory(VehicleSetup)
