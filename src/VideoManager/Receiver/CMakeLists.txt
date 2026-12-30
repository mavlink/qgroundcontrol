# ============================================================================
# Video Receiver API
# Shared by the network receivers and the USB camera. The application owns backend selection and initialization.
# ============================================================================

qt_add_library(
    QGCVideoReceiver STATIC
    SessionVideoReceiver.cc
    SessionVideoReceiver.h
    StreamSupervisor.cc
    StreamSupervisor.h
    StreamWatchdog.cc
    StreamWatchdog.h
    VideoReceiver.cc
    VideoReceiver.h
    VideoBackend.h
    VideoDecoderOptions.h
    VideoScreenshot.cc
    VideoScreenshot.h
)

target_include_directories(QGCVideoReceiver PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(
    QGCVideoReceiver
    PUBLIC
        Qt6::Multimedia
        Qt6::Network
        Qt6::Positioning
        QGCTiming
    PRIVATE
        Qt6::Concurrent
        Qt6::Quick
        QGCLoggingCategory
        QGCNetwork
        QGCParsing
)
if(ANDROID)
    target_include_directories(QGCVideoReceiver PRIVATE "${CMAKE_SOURCE_DIR}/src/Android")
endif()

add_subdirectory(Recording)
add_subdirectory(Stats)
add_subdirectory(Stream)

qgc_configure_local_targets()
