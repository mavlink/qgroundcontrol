# ============================================================================
# GPS Core Tests
# Tests of QGCGPSCore, mirroring src/GPS/Core. Their helpers sit in each folder's Support/ and are included from here,
# such as "Protocols/Support/<header>" and "Transport/Support/<header>".
# ============================================================================

add_subdirectory(Transport/Support)
add_subdirectory(Protocols/Support)
target_link_libraries(
    ${_qgc_test_target}
    PRIVATE
        QGCGPSTestTransports
        QGCGPSProtocolTestSupport
)
add_subdirectory(Protocols)
# test/Android/Serial builds the Android serial port for the host, on Linux only.
if(TARGET QGCAndroidSerialTestBackend)
    add_subdirectory(Transport/Android)
endif()

set(_qgc_gps_core_suites
    LIGHTWEIGHT
    Common/GPSProtocolMathTest
    Common/GPSReceiverConfigTest
    NMEA/NMEASentenceTest
    RTCM/RTCMStreamContentTest
    RTCM/RTCMConformanceTest
    Transport/GPSCancellationTest
    Transport/GPSRecordingTransportTest
    Transport/GPSRelayTransportTest
    Transport/GPSStreamTransportTest
    Transport/GPSTransportContractTest
    Transport/TCPGPSTransportTest
    Transport/UDPGPSTransportTest
    Protocols/GPSCommandChannelTest
    Protocols/GPSDecodedDataTest
    Protocols/GPSDriverTest
    Protocols/GPSGoldenTranscriptTest
    Protocols/GPSNMEAStreamTest
    Protocols/GPSProtocolFamilyContractTest
    Protocols/GPSProtocolRuntimeTest
    Protocols/GPSReceiverDetectorTest
    Protocols/GPSStreamDemuxTest
    Protocols/Ashtech/AshtechProtocolTest
    Protocols/Femto/FemtoProtocolTest
    Protocols/Passive/PassiveProtocolTest
    Protocols/Quectel/QuectelProtocolTest
    Protocols/SBF/SBFProtocolTest
    Protocols/UBX/UBXProtocolTest
    Protocols/Unicore/UnicoreProtocolTest
    SEPARATE
    GPSReceiverWorkerTest
)
if(NOT QGC_NO_SERIAL_LINK)
    list(APPEND _qgc_gps_core_suites Transport/SerialGPSTransportTest)
endif()
qgc_add_gps_suites(Unit ${_qgc_gps_core_suites})
