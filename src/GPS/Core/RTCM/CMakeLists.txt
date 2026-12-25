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
        RTCMMsmHeader.cc
        RTCMMsmHeader.h
        RTCMStationPosition.cc
        RTCMStationPosition.h
        RTCMStreamContent.cc
        RTCMStreamContent.h
)
target_include_directories(QGCGPSCore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
