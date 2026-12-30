# ============================================================================
# MAVLink Module
# MAVLink protocol implementation and communication handling
# ============================================================================

qt_add_library(
    QGCMAVLink STATIC
    ImageProtocolManager.cc
    MAVLinkFTP.cc
    MAVLinkMessageInfo.cc
    QGCMAVLink.cc
    StatusTextHandler.cc
    SysStatusSensorInfo.cc
)
target_sources(
    QGCMAVLink
    PUBLIC
        FILE_SET HEADERS
        FILES
            ImageProtocolManager.h
            MAVLinkFTP.h
            MAVLinkLib.h
            MAVLinkMessageInfo.h
            MAVLinkMessageType.h
            QGCMAVLink.h
            QGCMAVLinkTypes.h
            StatusTextHandler.h
            SysStatusSensorInfo.h
)
target_link_libraries(
    QGCMAVLink
    PUBLIC
        Qt6::Core
        Qt6::Gui
        QGCTiming
    PRIVATE QGCLoggingCategory
)
if(WIN32)
    target_compile_definitions(QGCMAVLink PUBLIC NOMINMAX)
    # The public MAVLink headers contain flags above bit 31. Use the same enum width in every consumer.
    target_compile_options(QGCMAVLink PUBLIC "$<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/Zc:enumTypes>")
endif()
target_link_libraries(QGCCore PUBLIC QGCMAVLink)
target_sources(
    QGCCore
    PRIVATE
        MAVLinkQmlTypes.h
)

# Defines MAVLINK_USE_MESSAGE_INFO before including MAVLinkLib.h.
set_source_files_properties(
    MAVLinkMessageInfo.cc
    PROPERTIES
        SKIP_UNITY_BUILD_INCLUSION ON
)

# ============================================================================
# MAVLink Protocol Library Integration
# ============================================================================

message(STATUS "QGC: Building MAVLink")

include(CPMPatchCache)

set(_mavlink_patch "${CMAKE_CURRENT_LIST_DIR}/mavlink-deterministic-mavgen.patch")
qgc_cpm_patch_cache_key(
    _mavlink_cache_key
    GIT_REPOSITORY "${QGC_MAVLINK_GIT_REPO}"
    GIT_TAG "${QGC_MAVLINK_GIT_TAG}"
    PATCHES "${_mavlink_patch}"
)

set(CMAKE_PROJECT_mavlink_INCLUDE "${CMAKE_CURRENT_LIST_DIR}/MAVLinkInputs.cmake")
CPMAddPackage(
    NAME mavlink
    GIT_REPOSITORY ${QGC_MAVLINK_GIT_REPO}
    GIT_TAG ${QGC_MAVLINK_GIT_TAG}
    # CPM's default source-cache key does not hash PATCHES file contents.
    CUSTOM_CACHE_KEY "${_mavlink_cache_key}"
    OPTIONS
        "MAVLINK_DIALECT ${QGC_MAVLINK_DIALECT}"
        "MAVLINK_VERSION ${QGC_MAVLINK_VERSION}"
        "MAVLINK_ENABLE_CXX OFF"
    # Use the locked generator environment and make mavgen hashes deterministic.
    PATCHES "${_mavlink_patch}"
)

unset(CMAKE_PROJECT_mavlink_INCLUDE)

qgc_require_cpm_added(mavlink)

target_include_directories(
    QGCMAVLink
    PUBLIC
        ${CMAKE_BINARY_DIR}
        ${mavlink_BINARY_DIR}/include/mavlink
        ${mavlink_BINARY_DIR}/include/mavlink/${QGC_MAVLINK_DIALECT}
)

# Generate lightweight MAVLinkEnums.h (enum typedefs only, no message pack/unpack code)
# plus MAVLinkEnumsQml.{h,cc} exposing every enum via Q_NAMESPACE/Q_ENUM_NS for QML.
set(MAVLINK_ENUMS_H "${CMAKE_BINARY_DIR}/MAVLinkEnums.h")
set(MAVLINK_ENUMS_QML_H "${CMAKE_BINARY_DIR}/MAVLinkEnumsQml.h")
set(MAVLINK_ENUMS_QML_CC "${CMAKE_BINARY_DIR}/MAVLinkEnumsQml.cc")
set(MAVLINK_ENUMS_GENERATOR "${CMAKE_SOURCE_DIR}/tools/generators/mavlink_enums.py")
# The dialect header is a file dependency, not just the mavlink target: commands depend only on files they list
# (CMAKE_ADD_CUSTOM_COMMAND_DEPENDS_EXPLICIT_ONLY), and a MAVLink update must regenerate these outputs.
set(MAVLINK_DIALECT_HEADER "${mavlink_BINARY_DIR}/include/mavlink/${QGC_MAVLINK_DIALECT}/mavlink.h")
add_custom_command(
    OUTPUT "${MAVLINK_ENUMS_H}" "${MAVLINK_ENUMS_QML_H}" "${MAVLINK_ENUMS_QML_CC}"
    COMMAND Python3::Interpreter "${MAVLINK_ENUMS_GENERATOR}" "${mavlink_BINARY_DIR}/include/mavlink" "${MAVLINK_ENUMS_H}" "${MAVLINK_ENUMS_QML_H}" "${MAVLINK_ENUMS_QML_CC}"
    DEPENDS mavlink "${MAVLINK_DIALECT_HEADER}" "${MAVLINK_ENUMS_GENERATOR}" "${CMAKE_SOURCE_DIR}/tools/common/io.py"
    COMMENT "Generating MAVLinkEnums.h + MAVLinkEnumsQml.{h,cc}"
    VERBATIM
)
add_custom_target(
    mavlink_enums
    DEPENDS "${MAVLINK_ENUMS_H}" "${MAVLINK_ENUMS_QML_H}" "${MAVLINK_ENUMS_QML_CC}"
    COMMENT "Checking generated MAVLink enum bindings"
)
add_dependencies(QGCMAVLink mavlink_enums)
set_property(
    TARGET QGCMAVLink
    APPEND
    PROPERTY AUTOGEN_TARGET_DEPENDS mavlink_enums
)
# Ensure AUTOMOC runs after the generators
set_property(
    TARGET QGCCore
    APPEND
    PROPERTY AUTOGEN_TARGET_DEPENDS qgc-analysis-headers
)

# Register the QML anchor files so AUTOMOC picks up Q_NAMESPACE + Q_ENUM_NS
set_source_files_properties(
    "${MAVLINK_ENUMS_QML_H}"
    "${MAVLINK_ENUMS_QML_CC}"
    PROPERTIES
        GENERATED TRUE
)
target_sources(
    QGCCore
    PRIVATE
        "${MAVLINK_ENUMS_QML_H}"
        "${MAVLINK_ENUMS_QML_CC}"
)

# Generate MAVLinkInstanceFields.h (message ID → instance field name mapping)
set(MAVLINK_INSTANCE_FIELDS_H "${CMAKE_BINARY_DIR}/MAVLinkInstanceFields.h")
set(MAVLINK_INSTANCE_FIELDS_GENERATOR "${CMAKE_SOURCE_DIR}/tools/generators/mavlink_instance_fields.py")
set(MAVLINK_XML_DIR "${mavlink_SOURCE_DIR}/message_definitions/v1.0")
add_custom_command(
    OUTPUT "${MAVLINK_INSTANCE_FIELDS_H}"
    COMMAND Python3::Interpreter "${MAVLINK_INSTANCE_FIELDS_GENERATOR}" "${MAVLINK_XML_DIR}" "${QGC_MAVLINK_DIALECT}" "${MAVLINK_INSTANCE_FIELDS_H}"
    DEPENDS mavlink "${MAVLINK_DIALECT_HEADER}" "${MAVLINK_INSTANCE_FIELDS_GENERATOR}" "${CMAKE_SOURCE_DIR}/tools/common/io.py" "${CMAKE_SOURCE_DIR}/tools/common/xml.py"
    COMMENT "Generating MAVLinkInstanceFields.h"
    VERBATIM
)
add_custom_target(
    mavlink_instance_fields
    DEPENDS "${MAVLINK_INSTANCE_FIELDS_H}"
    COMMENT "Checking generated MAVLink instance fields"
)
add_dependencies(QGCCore mavlink_instance_fields)

# Bundle the upstream component_metadata JSON schemas (referenced from the CPM dir, never
# vendored) so ComponentInformation validates metadata against the pinned QGC_MAVLINK_GIT_TAG.
set(MAVLINK_COMPONENT_METADATA_DIR "${mavlink_SOURCE_DIR}/component_metadata")
set(MAVLINK_SCHEMA_FILES
    "${MAVLINK_COMPONENT_METADATA_DIR}/parameter.schema.json" "${MAVLINK_COMPONENT_METADATA_DIR}/general.schema.json" "${MAVLINK_COMPONENT_METADATA_DIR}/actuators.schema.json"
    "${MAVLINK_COMPONENT_METADATA_DIR}/peripherals.schema.json" "${MAVLINK_COMPONENT_METADATA_DIR}/translation.schema.json"
)
qt_add_resources(
    QGCCore mavlink_component_metadata_schemas
    PREFIX "/json/component_metadata"
    BASE "${MAVLINK_COMPONENT_METADATA_DIR}"
    FILES
        ${MAVLINK_SCHEMA_FILES}
)

# ----------------------------------------------------------------------------
# LibEvents - MAVLink event handling
# ----------------------------------------------------------------------------
add_subdirectory(LibEvents)
add_subdirectory(Signing)
qgc_configure_local_targets()
