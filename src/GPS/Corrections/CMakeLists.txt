# Correction routing: stream selection, MAVLink packing for vehicles, UDP input and output, and the NTRIP caster.
target_sources(
    QGCGPS
    PRIVATE
        GPSCorrectionLossAlert.cc
        GPSCorrectionManager.cc
        GPSCorrectionSelector.cc
        RTCMCaster.cc
        RTCMLinkLimiter.cc
        RTCMMAVLink.cc
        RTCMMAVLinkPacket.cc
        RTCMUdpInput.cc
    PUBLIC
        FILE_SET corrections
        TYPE HEADERS
        FILES
            GPSCorrectionLossAlert.h
            GPSCorrectionManager.h
            GPSCorrectionSelector.h
            RTCMCaster.h
            RTCMLinkLimiter.h
            RTCMMAVLink.h
            RTCMMAVLinkPacket.h
            RTCMUdpInput.h
)
