# Correction routing: stream selection, MAVLink packing for vehicles, UDP input and output, and the NTRIP caster.
target_sources(
    ${CMAKE_PROJECT_NAME}
    PRIVATE
        GPSCorrectionLossAlert.cc
        GPSCorrectionLossAlert.h
        GPSCorrectionManager.cc
        GPSCorrectionManager.h
        GPSCorrectionSelector.cc
        GPSCorrectionSelector.h
        RTCMCaster.cc
        RTCMCaster.h
        RTCMLinkLimiter.cc
        RTCMLinkLimiter.h
        RTCMMAVLink.cc
        RTCMMAVLink.h
        RTCMMAVLinkPacket.cc
        RTCMMAVLinkPacket.h
        RTCMUdpInput.cc
        RTCMUdpInput.h
)
target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
