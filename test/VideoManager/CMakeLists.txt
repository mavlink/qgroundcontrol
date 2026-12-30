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

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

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
    add_subdirectory(GStreamer)
    # NoThreadSanitizer, here and below: FFmpeg cancels its udp-rx thread, which TSan reports as "finished with ignores
    # enabled" and offers no suppression for.
    add_qgc_test_suites(QtMultimedia/QtMultimediaVideoReceiverStreamTest LABELS Integration NoThreadSanitizer)
    add_qgc_test_suites(Receiver/VideoReceiverContractTest LABELS Integration SHARDS 5)
endif()

get_property(_qgc_ffmpeg_video_built GLOBAL PROPERTY QGC_FFMPEG_VIDEO_BUILT)
if(_qgc_ffmpeg_video_built)
    target_link_libraries(
        ${_qgc_test_target}
        PRIVATE
            FFmpeg::avformat
            FFmpeg::avcodec
            FFmpeg::avutil
    )
    add_qgc_test_suites(
        FFmpeg/FFmpegDecodeQueueTest
        LIGHTWEIGHT
            FFmpeg/FFmpegHardwareDecoderCheckTest
            FFmpeg/RtpFrameAssemblerTest
        LABELS Unit
    )
endif()

# The experimental FFmpeg receiver's streams are sent by GStreamer too.
if(_qgc_ffmpeg_video_built AND QGC_ENABLE_GST_VIDEOSTREAMING)
    # Its leak check keeps FFmpeg's allocations in: the receiver's, and the test's own, are among them.
    set(_ffmpeg_receiver_env_mod "")
    if(QGC_ENABLE_ASAN)
        set(_ffmpeg_receiver_env_mod ENV_MODIFICATION "LSAN_OPTIONS=set:suppressions=${CMAKE_BINARY_DIR}/asan_suppressions_own_ffmpeg.txt")
    endif()
    add_qgc_test_suites(FFmpeg/FFmpegVideoReceiverStreamTest LABELS Integration NoThreadSanitizer SHARDS 3 ${_ffmpeg_receiver_env_mod})
    add_qgc_test_suites(FFmpeg/VideoReceiverDelayTest LABELS Integration Slow)
endif()
