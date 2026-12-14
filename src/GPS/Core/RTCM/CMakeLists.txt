# ============================================================================
# GPS Core RTCM
# RTCM 3 framing, CRC-24Q validation, receipt-stamped frames, message counts and base positions.
# ============================================================================

target_sources(
    QGCGPSCore
    PRIVATE
        RTCMFramer.cc
        RTCMFramer.h
        RTCMMessageCount.h
        RTCMStationPosition.cc
        RTCMStationPosition.h
)
target_include_directories(QGCGPSCore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
