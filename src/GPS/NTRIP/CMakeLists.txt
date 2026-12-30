# ============================================================================
# NTRIP Module
# NTRIP caster client: connection lifecycle, correction stream, GGA reports, saved casters and source tables. HTTP/ is
# the library QGCNTRIPHttp, which builds without the application.
# ============================================================================

add_subdirectory(HTTP)

target_sources(
    QGCGPS
    PRIVATE
        NTRIPCasterSelector.cc
        NTRIPConnectionStats.cc
        NTRIPGgaReporter.cc
        NTRIPHttpTransport.cc
        NTRIPManager.cc
        NTRIPSourceTable.cc
        NTRIPSourceTableController.cc
    PUBLIC
        FILE_SET ntrip
        TYPE HEADERS
        FILES
            NTRIPCasterSelector.h
            NTRIPConnectionStats.h
            NTRIPGgaReporter.h
            NTRIPHttpTransport.h
            NTRIPManager.h
            NTRIPSourceTable.h
            NTRIPSourceTableController.h
            NTRIPTransport.h
)
