target_include_directories(
    ${_qgc_test_target}
    PRIVATE
        "${CMAKE_SOURCE_DIR}/src/VideoManager/FFmpeg"
        "${CMAKE_SOURCE_DIR}/src/VideoManager/QtMultimedia"
)

add_qgc_test_suites(
    FFmpegDecodeQueueTest
    LIGHTWEIGHT
        FFmpegHardwareDecoderCheckTest
        RtpFrameAssemblerTest
    LABELS Unit
)

# The experimental FFmpeg receiver's streams are sent by GStreamer too.
if(TARGET QGCGStreamerVideo)
    target_link_libraries(
        ${_qgc_test_target}
        PRIVATE
            QGCGStreamer
            QGCGStreamerVideo
            QGCQtMultimediaVideo
            Qt6::MultimediaQuickPrivate
    )
    target_include_directories(${_qgc_test_target} PRIVATE ../GStreamer)
    # Its leak check keeps FFmpeg's allocations in: the receiver's, and the test's own, are among them.
    set(_ffmpeg_receiver_env_mod "")
    if(QGC_ENABLE_ASAN)
        set(_ffmpeg_receiver_env_mod ENV_MODIFICATION "LSAN_OPTIONS=set:suppressions=${CMAKE_BINARY_DIR}/asan_suppressions_own_ffmpeg.txt")
    endif()
    add_qgc_test_suites(FFmpegVideoReceiverStreamTest LABELS Integration NoThreadSanitizer SHARDS 3 ${_ffmpeg_receiver_env_mod})
    add_qgc_test_suites(VideoReceiverDelayTest LABELS Integration Slow)
endif()
