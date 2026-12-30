# ============================================================================
# Fact System Module
# Facts, their metadata and data binding
# ============================================================================

qgc_add_module(
    SOURCES
        Fact.cc
        Fact.h
        FactGroup.cc
        FactGroup.h
        FactGroupWithId.cc
        FactGroupWithId.h
        FactMetaData.cc
        FactMetaData.h
        MAVLinkParamType.cc
        MAVLinkParamType.h
        SettingsFact.cc
        SettingsFact.h
)

# ----------------------------------------------------------------------------
# Fact Controls UI
# ----------------------------------------------------------------------------
add_subdirectory(FactControls)
