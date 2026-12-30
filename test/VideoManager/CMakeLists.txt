# ============================================================================
# VideoManager Tests
# ============================================================================

target_sources(
    ${_qgc_test_target}
    PRIVATE
        QtMultimediaPrivateApiCheck.cc
        QtMultimedia/QtMultimediaReceiverTestSupport.h
        DamagedStream.h
        VideoManagerTestBase.cc
        VideoManagerTestBase.h
        VideoTestHelpers.h
)

target_include_directories(
    ${_qgc_test_target}
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        "${CMAKE_SOURCE_DIR}/src/VideoManager/QtMultimedia"
)

add_qgc_test_suites(
    Receiver/Recording/RecordingControllerTest
    Receiver/Stream/StreamCertificateCheckTest
    UVC/UVCCameraControllerTest
    UVC/UVCDevicesTest
    VideoManagerInitTest
    VideoManagerTest
    Recording/VideoRecordingServiceTest
    Receiver/VideoScreenshotTest
    LIGHTWEIGHT
        Receiver/Stats/KeyframeIntervalMeterTest
        Receiver/Recording/RecordingPlanTest
        QtMultimedia/SharedVideoFrameTest
        Receiver/Stream/DisplayOrientationTest
        Receiver/Stream/H264FrameOrderHintTest
        Receiver/Stream/H265FrameOrderTest
        Receiver/SessionVideoReceiverTest
        Receiver/StreamSupervisorTest
        Receiver/StreamWatchdogTest
    LABELS Unit
)
add_qgc_test_suites(
    QtMultimedia/QtMultimediaVideoReceiverTest
    Receiver/Recording/QtVideoRecorderTest
    Qml/VideoQmlTest
    LABELS Integration
)
add_qgc_test_suites(
    Recording/SubtitleWriterTest
    VideoManagerVehicleTest
    LABELS Integration Vehicle
)
# Reads back what Qt Quick draws, and its software backend draws no video. On Linux the offscreen platform has OpenGL
# through GLX (Mesa llvmpipe, see cmake/QGCTest.cmake), which Qt Quick takes only when asked for "rhi": the platform
# tells Qt not to try otherwise. Elsewhere the test skips.
set(_video_render_env_mod "")
if(LINUX)
    set(_video_render_env_mod ENV_MODIFICATION "QT_QUICK_BACKEND=set:rhi" "QSG_RHI_BACKEND=set:opengl")
endif()
add_qgc_test_suites(Qml/VideoStreamOutputRenderTest LABELS Integration NoSanitizer ${_video_render_env_mod})
add_qgc_test_suites(
    LIGHTWEIGHT
        Streams/VideoStreamResolverTest
        Receiver/Stats/VideoStreamStatsMeterTest
        Receiver/Stream/VideoStreamUriTest
    LABELS Unit
)
add_qgc_test_suites(Telemetry/VideoTelemetryOverlayTest LABELS Integration Vehicle)

# Without GStreamer its tests aren't built, nor those of a receiver playing a stream: GStreamer sends the stream,
# whichever backend the receiver is.
if(QGC_ENABLE_GST_VIDEOSTREAMING)
    target_link_libraries(
        ${_qgc_test_target}
        PRIVATE
            QGCGStreamer
            QGCGStreamerVideo
    )
    add_subdirectory(GStreamer)
    # NoThreadSanitizer, here and below: FFmpeg cancels its udp-rx thread, which TSan reports as "finished with ignores
    # enabled" and offers no suppression for.
    add_qgc_test_suites(QtMultimedia/QtMultimediaVideoReceiverStreamTest LABELS Integration NoThreadSanitizer SHARDS 2)
    add_qgc_test_suites(Receiver/VideoReceiverContractTest LABELS Integration SHARDS 5)
    set_source_files_properties(
        Receiver/VideoReceiverContractTest.cc
        TARGET_DIRECTORY
        ${_qgc_test_target}
        PROPERTIES
            COMPILE_DEFINITIONS "$<$<TARGET_EXISTS:QGCFFmpegVideo>:QGC_FFMPEG_VIDEO>"
    )
endif()
