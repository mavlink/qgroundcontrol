# ============================================================================
# Stream Statistics
# What the receivers' statistics are and how they are measured
# ============================================================================

qgc_add_module(
    SOURCES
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
