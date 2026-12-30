# ============================================================================
# Fact System Module
# Facts, their metadata and data binding
# ============================================================================

target_sources(
    QGCCore
    PRIVATE
        Fact.cc
        Fact.h
        FactGroup.cc
        FactGroup.h
        FactGroupListModel.cc
        FactGroupListModel.h
        FactGroupWithId.cc
        FactGroupWithId.h
        FactMetaData.cc
        FactMetaData.h
        MAVLinkParamType.cc
        MAVLinkParamType.h
        SettingsFact.cc
        SettingsFact.h
)

target_include_directories(QGCCore PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# ----------------------------------------------------------------------------
# Fact Controls UI
# ----------------------------------------------------------------------------
add_subdirectory(FactControls)
