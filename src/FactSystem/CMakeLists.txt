# ============================================================================
# Fact System Module
# Facts, their metadata and data binding
# ============================================================================

qgc_add_module(
    SOURCES
        FactSystemQmlTypes.h
)

qt_add_library(
    QGCFactSystem STATIC
    Fact.cc
    FactGroup.cc
    FactGroupWithId.cc
    FactMetaData.cc
    MAVLinkParamType.cc
    SettingsFact.cc
)
target_sources(
    QGCFactSystem
    PUBLIC
        FILE_SET HEADERS
        FILES
            Fact.h
            FactGroup.h
            FactGroupWithId.h
            FactMetaData.h
            MAVLinkParamType.h
            SettingsFact.h
)
target_link_libraries(
    QGCFactSystem
    PUBLIC
        Qt6::Core
        QGCMAVLink
    PRIVATE
        Qt6::Qml
        QGCAppMessages
        QGCLoggingCategory
        QGCParsing
)
set_property(
    TARGET QGCFactSystem
    APPEND
    PROPERTY AUTOGEN_TARGET_DEPENDS mavlink_enums
)
target_link_libraries(QGCCore PUBLIC QGCFactSystem)

# ----------------------------------------------------------------------------
# Fact Controls UI
# ----------------------------------------------------------------------------
add_subdirectory(FactControls)
