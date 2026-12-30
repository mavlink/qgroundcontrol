# ============================================================================
# Utilities Module
# Core utilities, logging, file system helpers, and platform abstractions
# ============================================================================

# ============================================================================
# Utility Subdirectories
# ============================================================================

# These also build without the application (test/Utilities/Standalone), so they are linked to it here.
add_subdirectory(AppMessages)
add_subdirectory(Concurrency)
add_subdirectory(Database)
add_subdirectory(Diagnostics)
add_subdirectory(FileSystem)
add_subdirectory(Format)
add_subdirectory(IO)
add_subdirectory(Math)
add_subdirectory(Memory)
add_subdirectory(ObjectModels)
add_subdirectory(StateMachine)
add_subdirectory(Timing)
target_link_libraries(
    ${CMAKE_PROJECT_NAME}
    PRIVATE
        QGCAppMessages
        QGCConcurrency
        QGCDatabase
        QGCDiagnostics
        QGCFileSystem
        QGCFormat
        QGCIO
        QGCMath
        QGCObjectModels
        QGCSecureMemory
        QGCStateMachine
        QGCTiming
)

add_subdirectory(Audio)
add_subdirectory(CommandLine)
add_subdirectory(Compression)
add_subdirectory(Geo)
add_subdirectory(Logging)
add_subdirectory(Network)
add_subdirectory(Parsing)
add_subdirectory(Platform)
add_subdirectory(SDL)
add_subdirectory(Sensors)
