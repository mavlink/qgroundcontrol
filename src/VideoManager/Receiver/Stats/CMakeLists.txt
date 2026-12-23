# ============================================================================
# Stream Statistics
# What the receivers' statistics are and how they are measured
# ============================================================================

target_sources(
    ${CMAKE_PROJECT_NAME}
    PRIVATE
        FrameDelays.h
        KeyframeIntervalMeter.cc
        KeyframeIntervalMeter.h
        RtpJitterMeter.cc
        RtpJitterMeter.h
        VideoStreamStats.h
        VideoStreamStatsMeter.cc
        VideoStreamStatsMeter.h
        VideoStreamStatsSampler.cc
        VideoStreamStatsSampler.h
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
