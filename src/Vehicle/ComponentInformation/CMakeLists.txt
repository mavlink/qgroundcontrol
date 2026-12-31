qt_add_library(
    QGCComponentInformation STATIC
    CompInfo.cc
    CompInfoActuators.cc
    CompInfoEvents.cc
    CompInfoGeneral.cc
    CompInfoParam.cc
    ComponentInformationCache.cc
    ComponentInformationManager.cc
    ComponentInformationTranslation.cc
    RequestMetaDataTypeStateMachine.cc
)
target_sources(
    QGCComponentInformation
    PUBLIC
        FILE_SET HEADERS
        FILES
            CompInfo.h
            CompInfoActuators.h
            CompInfoEvents.h
            CompInfoGeneral.h
            CompInfoParam.h
            ComponentInformationCache.h
            ComponentInformationManager.h
            ComponentInformationTranslation.h
            ComponentMetadataSource.h
            RequestMetaDataTypeStateMachine.h
)
target_link_libraries(
    QGCComponentInformation
    PUBLIC
        QGCFactSystem
        QGCVehicleStateMachine
    PRIVATE
        QGCComms
        QGCCompression
        QGCFileSystem
        QGCLoggingCategory
        QGCNetwork
        QGCParameterMetaData
        QGCParsing
        QGCVehicleFTP
)
set_property(
    TARGET QGCComponentInformation
    APPEND
    PROPERTY AUTOGEN_TARGET_DEPENDS mavlink_enums
)
target_link_libraries(QGCCore PUBLIC QGCComponentInformation)

# Bundle the upstream component_metadata JSON schemas (referenced from the CPM dir, never
# vendored) so ComponentInformation validates metadata against the pinned QGC_MAVLINK_GIT_TAG.
set(MAVLINK_COMPONENT_METADATA_DIR "${mavlink_SOURCE_DIR}/component_metadata")
set(MAVLINK_SCHEMA_FILES
    "${MAVLINK_COMPONENT_METADATA_DIR}/parameter.schema.json" "${MAVLINK_COMPONENT_METADATA_DIR}/general.schema.json" "${MAVLINK_COMPONENT_METADATA_DIR}/actuators.schema.json"
    "${MAVLINK_COMPONENT_METADATA_DIR}/peripherals.schema.json" "${MAVLINK_COMPONENT_METADATA_DIR}/translation.schema.json"
)
qt_add_resources(
    QGCComponentInformation mavlink_component_metadata_schemas
    PREFIX "/json/component_metadata"
    BASE "${MAVLINK_COMPONENT_METADATA_DIR}"
    FILES
        ${MAVLINK_SCHEMA_FILES}
)

qgc_configure_local_targets()
