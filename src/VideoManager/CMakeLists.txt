# ============================================================================
# Video Manager Module
# VideoManager, the QML facade; Telemetry: the telemetry text; Streams: per-source control and the settings resolver;
# Recording: file naming, storage and subtitles; UVC: the local camera's receiver; Receiver: the receiver API the
# sources share; GStreamer: the network backend; QtMultimedia: the QMediaPlayer receiver, without GStreamer or by
# choice; FFmpeg: the experimental receiver on FFmpeg (QGC_ENABLE_FFMPEG_VIDEO); Qml: the QGroundControl.VideoManager
# QML module.
# ============================================================================

target_sources(
    QGCCore
    PRIVATE
        VideoManager.cc
        VideoManager.h
        VideoReceiverQmlTypes.h
        Receiver/VideoBackend.cc
        Receiver/VideoBackendInit.cc
        Receiver/VideoBackendInit.h
        Recording/SubtitleWriter.cc
        Recording/SubtitleWriter.h
        Recording/VideoRecordingService.cc
        Recording/VideoRecordingService.h
        Streams/VehicleVideoStreams.cc
        Streams/VehicleVideoStreams.h
        Streams/VideoStreamController.cc
        Streams/VideoStreamController.h
        Streams/VideoStreamResolver.cc
        Streams/VideoStreamResolver.h
        Telemetry/TelemetryBarValues.cc
        Telemetry/TelemetryBarValues.h
        Telemetry/VideoTelemetryOverlay.cc
        Telemetry/VideoTelemetryOverlay.h
        UVC/UVCCameraController.cc
        UVC/UVCCameraController.h
        UVC/UVCDevices.cc
        UVC/UVCDevices.h
)

target_include_directories(
    QGCCore
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/Recording
        ${CMAKE_CURRENT_SOURCE_DIR}/Streams
        ${CMAKE_CURRENT_SOURCE_DIR}/Telemetry
        ${CMAKE_CURRENT_SOURCE_DIR}/UVC
)

add_subdirectory(Receiver)
add_subdirectory(QtMultimedia)
add_subdirectory(GStreamer)
if(QGC_ENABLE_FFMPEG_VIDEO)
    add_subdirectory(FFmpeg)
endif()
add_subdirectory(Qml)

target_link_libraries(
    QGCCore
    PUBLIC QGCVideoReceiver
    PRIVATE
        VideoManagerModule
        QGCQtMultimediaVideo
)
# The factory is the only application source selecting concrete receiver implementations.
set_source_files_properties(
    Receiver/VideoBackend.cc
    TARGET_DIRECTORY
    QGCCore
    PROPERTIES
        COMPILE_DEFINITIONS "$<$<TARGET_EXISTS:QGCFFmpegVideo>:QGC_FFMPEG_VIDEO>;$<$<TARGET_EXISTS:QGCGStreamerVideo>:QGC_GST_STREAMING>"
)
