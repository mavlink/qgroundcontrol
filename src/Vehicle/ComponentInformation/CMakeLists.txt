# ============================================================================
# Component Information Subsystem
# MAVLink component metadata and capabilities
# ============================================================================

qgc_add_module(
    SOURCES
        CompInfo.cc
        CompInfo.h
        CompInfoActuators.cc
        CompInfoActuators.h
        CompInfoEvents.cc
        CompInfoEvents.h
        CompInfoGeneral.cc
        CompInfoGeneral.h
        CompInfoParam.cc
        CompInfoParam.h
        ComponentInformationCache.cc
        ComponentInformationCache.h
        ComponentInformationManager.cc
        ComponentInformationManager.h
        ComponentInformationTranslation.cc
        ComponentInformationTranslation.h
        RequestMetaDataTypeStateMachine.cc
        RequestMetaDataTypeStateMachine.h
)
