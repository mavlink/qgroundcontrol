# ============================================================================
# Vehicle Fact Groups Subsystem
# Vehicle telemetry data organization and binding
# ============================================================================

qgc_add_module(
    SOURCES
        VehicleFactQmlTypes.h
)

qt_add_library(
    QGCVehicleFacts STATIC
    BatteryFactGroupListModel.cc
    EscStatusFactGroupListModel.cc
    FactGroupListModel.cc
    RadioStatusFactGroup.cc
    TerrainFactGroup.cc
    VehicleClockFactGroup.cc
    VehicleDistanceSensorFactGroup.cc
    VehicleEFIFactGroup.cc
    VehicleEstimatorStatusFactGroup.cc
    VehicleFactGroup.cc
    VehicleGPSFactGroup.cc
    VehicleGeneratorFactGroup.cc
    VehicleHygrometerFactGroup.cc
    VehicleLocalPositionFactGroup.cc
    VehicleLocalPositionSetpointFactGroup.cc
    VehicleRPMFactGroup.cc
    VehicleSetpointFactGroup.cc
    VehicleTemperatureFactGroup.cc
    VehicleVibrationFactGroup.cc
    VehicleWindFactGroup.cc
)
target_sources(
    QGCVehicleFacts
    PUBLIC
        FILE_SET HEADERS
        FILES
            BatteryFactGroupListModel.h
            EscStatusFactGroupListModel.h
            FactGroupListModel.h
            RadioStatusFactGroup.h
            TerrainFactGroup.h
            VehicleClockFactGroup.h
            VehicleDistanceSensorFactGroup.h
            VehicleEFIFactGroup.h
            VehicleEstimatorStatusFactGroup.h
            VehicleFactGroup.h
            VehicleGPSFactGroup.h
            VehicleGeneratorFactGroup.h
            VehicleHygrometerFactGroup.h
            VehicleLocalPositionFactGroup.h
            VehicleLocalPositionSetpointFactGroup.h
            VehicleRPMFactGroup.h
            VehicleSetpointFactGroup.h
            VehicleTemperatureFactGroup.h
            VehicleVibrationFactGroup.h
            VehicleWindFactGroup.h
)
target_link_libraries(
    QGCVehicleFacts
    PUBLIC
        Qt6::Positioning
        QGCFactSystem
        QGCMAVLink
        QGCObjectModels
        QGCTiming
    PRIVATE
        Qt6::Gui
        QGCFormat
        QGCGeoMath
        QGCLoggingCategory
        QGCMath
)
set_property(
    TARGET QGCVehicleFacts
    APPEND
    PROPERTY AUTOGEN_TARGET_DEPENDS mavlink_enums
)
target_link_libraries(QGCCore PUBLIC QGCVehicleFacts)

set(JSON_FILES
    RPMFact.json
    TemperatureFact.json
    GPSFact.json
    EscStatusFactGroup.json
    LocalPositionFact.json
    EstimatorStatusFactGroup.json
    EFIFact.json
    BatteryFact.json
    ClockFact.json
    SubmarineFact.json
    SetpointFact.json
    DistanceSensorFact.json
    GeneratorFact.json
    HygrometerFact.json
    RadioStatusFact.json
    TerrainFactGroup.json
    VehicleFact.json
    VibrationFact.json
    WindFact.json
)
qt_add_resources(
    QGCVehicleFacts json_vehicle_fact_group
    PREFIX "/json/Vehicle"
    FILES
        ${JSON_FILES}
)

set_source_files_properties(
    LocalPositionFact.json
    PROPERTIES
        QT_RESOURCE_ALIAS LocalPositionSetpointFact.json
)
qt_add_resources(
    QGCVehicleFacts json_vehicle_fact_group_alias
    PREFIX "/json/Vehicle"
    FILES
        LocalPositionFact.json
)
