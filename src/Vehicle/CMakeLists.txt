# ============================================================================
# Vehicle Module
# Core vehicle state management and MAVLink communication
# ============================================================================

target_sources(
    QGCCore
    PRIVATE
        Autotune.cpp
        Autotune.h
        FTPController.cc
        FTPController.h
        FTPManager.cc
        FTPManager.h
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
        VehicleSigningController.cc
        VehicleSigningController.h
        VehicleSupports.cc
        VehicleSupports.h
        VehicleTypes.h
)

target_include_directories(QGCCore PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_subdirectory(Actuators)
add_subdirectory(ComponentInformation)
add_subdirectory(FactGroups)
add_subdirectory(Parameters)
add_subdirectory(StateMachine)
add_subdirectory(VehicleSetup)
