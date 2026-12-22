# ============================================================================
# Streams As Received
# What the receivers share about a stream's address, its server's certificate, its UDP socket and its H.264 or H.265 data
# ============================================================================

target_sources(
    ${CMAKE_PROJECT_NAME}
    PRIVATE
        DisplayOrientation.cc
        DisplayOrientation.h
        H264FrameOrderHint.cc
        H264FrameOrderHint.h
        H265FrameOrder.cc
        H265FrameOrder.h
        H26xBitReader.h
        H26xNal.h
        PictureOrientation.h
        RtpSequenceTracker.cc
        RtpSequenceTracker.h
        StreamCertificateCheck.cc
        StreamCertificateCheck.h
        StreamCertificateTrust.cc
        StreamCertificateTrust.h
        UdpReceiveBuffer.cc
        UdpReceiveBuffer.h
        VideoStreamUri.cc
        VideoStreamUri.h
)

target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
