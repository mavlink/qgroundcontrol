# ============================================================================
# Actuators Subsystem
# Motor, servo, and actuator configuration and testing
# ============================================================================

target_sources(
    QGCVehicle
    PRIVATE
        ActuatorActions.cc
        ActuatorOutputs.cc
        ActuatorTesting.cc
        Actuators.cc
        Common.cc
        GeometryImage.cc
        Mixer.cc
        MotorAssignment.cc
    PUBLIC
        FILE_SET actuators
        TYPE HEADERS
        FILES
            ActuatorActions.h
            ActuatorOutputs.h
            ActuatorTesting.h
            Actuators.h
            Common.h
            GeometryImage.h
            Mixer.h
            MotorAssignment.h
)

# File-scope using-directives (ActuatorOutputs and Mixer both define ChannelConfig) would leak into later sources of a
# unity unit.
set_source_files_properties(
    ActuatorActions.cc
    ActuatorOutputs.cc
    Actuators.cc
    ActuatorTesting.cc
    GeometryImage.cc
    Mixer.cc
    TARGET_DIRECTORY
    QGCVehicle
    PROPERTIES
        SKIP_UNITY_BUILD_INCLUSION ON
)
