# ============================================================================
# Video Receiver API
# The backend-neutral VideoReceiver and VideoBackend, the reconnect policy, the stall watchdog, the stream statistics
# and screenshots; GStreamer/ implements them
# ============================================================================

target_sources(
    ${CMAKE_PROJECT_NAME}
    PRIVATE
        DisplayOrientation.cc
        DisplayOrientation.h
        H26xNal.h
        KeyframeIntervalMeter.cc
        KeyframeIntervalMeter.h
        RecordingController.cc
        RecordingController.h
        RecordingPlan.cc
        RecordingPlan.h
        SessionVideoReceiver.cc
        SessionVideoReceiver.h
        StreamCertificateCheck.cc
        StreamCertificateCheck.h
        StreamCertificateTrust.cc
        StreamCertificateTrust.h
        StreamSupervisor.cc
        StreamSupervisor.h
        StreamWatchdog.cc
        StreamWatchdog.h
        UdpReceiveBuffer.cc
        UdpReceiveBuffer.h
        VideoReceiver.cc
        VideoReceiver.h
        VideoBackend.cc
        VideoBackend.h
        VideoBackendInit.cc
        VideoBackendInit.h
        VideoDecoderOptions.h
        VideoScreenshot.cc
        VideoScreenshot.h
        VideoStreamStats.h
        VideoStreamStatsMeter.cc
        VideoStreamStatsMeter.h
        VideoStreamStatsSampler.cc
        VideoStreamStatsSampler.h
        VideoStreamUri.cc
        VideoStreamUri.h
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
