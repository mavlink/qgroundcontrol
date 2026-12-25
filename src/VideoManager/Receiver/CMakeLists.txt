# ============================================================================
# Video Receiver API
# The backend-neutral VideoReceiver and VideoBackend, the reconnect policy, the stall watchdog and screenshots;
# GStreamer/ implements them
# ============================================================================

target_sources(
    ${CMAKE_PROJECT_NAME}
    PRIVATE
        SessionVideoReceiver.cc
        SessionVideoReceiver.h
        StreamSupervisor.cc
        StreamSupervisor.h
        StreamWatchdog.cc
        StreamWatchdog.h
        VideoReceiver.cc
        VideoReceiver.h
        VideoBackend.cc
        VideoBackend.h
        VideoBackendInit.cc
        VideoBackendInit.h
        VideoDecoderOptions.h
        VideoScreenshot.cc
        VideoScreenshot.h
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_subdirectory(Recording)
add_subdirectory(Stats)
add_subdirectory(Stream)
