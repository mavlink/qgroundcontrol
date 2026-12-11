# ============================================================================
# Utilities Module
# Core utilities, logging, file system helpers, and platform abstractions
# ============================================================================

target_sources(
    ${CMAKE_PROJECT_NAME}
    PRIVATE
        AppMessages.cc
        AppMessages.h
        QGCCommandLineParser.cc
        QGCCommandLineParser.h
        QGCVersionCheck.cc
        QGCVersionCheck.h
)

target_include_directories(
    ${CMAKE_PROJECT_NAME}
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        Compression
)

# ============================================================================
# Utility Subdirectories
# ============================================================================

add_subdirectory(IO)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE QGCIO)

add_subdirectory(Logging)
add_subdirectory(Timing)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE QGCTiming)
add_subdirectory(Audio)
add_subdirectory(Compression)
add_subdirectory(Concurrency)
add_subdirectory(Database)
add_subdirectory(Diagnostics)
add_subdirectory(FileSystem)
add_subdirectory(Format)
add_subdirectory(Geo)
add_subdirectory(Math)
add_subdirectory(Memory)
add_subdirectory(Network)
add_subdirectory(Parsing)
add_subdirectory(Platform)
add_subdirectory(SDL)
add_subdirectory(Sensors)
add_subdirectory(StateMachine)
