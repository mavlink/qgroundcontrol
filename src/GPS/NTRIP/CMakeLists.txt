# ============================================================================
# NTRIP Module
# NTRIP caster client: connection lifecycle, correction stream, GGA reports, saved casters and source tables. HTTP/ is
# the library QGCNTRIPHttp, which builds without the application.
# ============================================================================

add_subdirectory(HTTP)
target_link_libraries(QGCCore PRIVATE QGCNTRIPHttp)

target_sources(
    QGCCore
    PRIVATE
        NTRIPCasterSelector.cc
        NTRIPCasterSelector.h
        NTRIPConnectionStats.cc
        NTRIPConnectionStats.h
        NTRIPGgaReporter.cc
        NTRIPGgaReporter.h
        NTRIPHttpTransport.cc
        NTRIPHttpTransport.h
        NTRIPManager.cc
        NTRIPManager.h
        NTRIPSavedCaster.cc
        NTRIPSavedCaster.h
        NTRIPSourceTable.cc
        NTRIPSourceTable.h
        NTRIPSourceTableController.cc
        NTRIPSourceTableController.h
        NTRIPTransport.h
        NTRIPVehicleGgaSource.cc
        NTRIPVehicleGgaSource.h
)
target_include_directories(QGCCore PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
