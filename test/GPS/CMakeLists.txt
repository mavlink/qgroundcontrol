# ============================================================================
# GPS Unit Tests
# Tests for GPS/GNSS positioning and RTK corrections, mirroring src/GPS. Test helpers live in namespace GPSTest, in
# Support/ beside the suites that share them; includes are rooted here.
# ============================================================================

# Adds the suites, listed as for add_qgc_test_suites(), under @a labels. File-local helpers reuse names across suites
# (Receiver, SCENARIOS, ...), so the suites stay out of unity batches. The GPS label is passed explicitly: the
# directory's label does not reach add_qgc_test(); a check below enforces it.
function(qgc_add_gps_suites labels)
    add_qgc_test_suites(${ARGN} LABELS ${labels} GPS)
    set(_suites ${ARGN})
    list(REMOVE_ITEM _suites LIGHTWEIGHT SEPARATE)
    foreach(_suite IN LISTS _suites)
        set_property(SOURCE ${_suite}.cc TARGET_DIRECTORY QGCUnitTests PROPERTY SKIP_UNITY_BUILD_INCLUSION ON)
    endforeach()
endfunction()

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_sources(
    QGCUnitTests
    PRIVATE
        Corrections/Support/CorrectionFixture.h
        Corrections/Support/ScriptedCorrectionLink.h
        NTRIP/Support/CasterSession.h
        NTRIP/Support/MockNTRIPTransport.h
        NTRIP/Support/NTRIPTestBase.h
        NTRIP/Support/NTRIPTestHelpers.h
        NTRIP/Support/NTRIPTlsTestFixtures.h
        NTRIP/Support/ScriptedNTRIPCaster.h
        Qml/Support/GPSBaseStationMapFixture.h
        Qml/Support/GPSPanelFixtures.h
        Receiver/Support/GPSReceiverTestSupport.h
        Receiver/Support/PassiveSerialTransport.h
        Receiver/Support/ScriptedBluetooth.h
        Receiver/Support/ScriptedReceiverWorker.h
        Support/GPSQmlTestHelpers.h
        Support/GPSTestHelpers.h
        Support/RTKTestSites.h
)

set(_qgc_gps_suites
    GPSManagerTest
    GPSSettingsBindingsTest
    Corrections/GPSCorrectionManagerTest
    Corrections/RTCMCasterTest
    Qml/GNSSPageTest
    Qml/GPSCorrectionsPanelTest
    Qml/GPSIndicatorTest
    Qml/GPSPositionReceiverTest
    Qml/GPSReceiverSettingsTest
    Qml/GPSSatelliteChartsTest
    Qml/GPSSatelliteViewTest
    Qml/NTRIPMountpointBrowserTest
    Qml/NTRIPSavedCastersTest
    Receiver/GPSBluetoothLinkTest
    Receiver/GPSReceiverBluetoothTest
    Receiver/GPSReceiverConnectionPolicyTest
    Receiver/GPSReceiverDiagnosticsTest
    Receiver/GPSReceiverFactGroupTest
    Receiver/GPSReceiverRecorderTest
    Receiver/GPSReceiverTest
    Receiver/GPSSiteAveragingTest
    Receiver/GPSSolutionHistoryTest
    LIGHTWEIGHT
    Corrections/GPSCorrectionLossAlertTest
    Corrections/GPSCorrectionSelectorTest
    Corrections/RTCMMAVLinkPacketTest
    Corrections/RTCMMAVLinkTest
    Corrections/RTCMUdpInputTest
    NTRIP/HTTP/NTRIPConnectionConfigTest
    NTRIP/HTTP/NTRIPHttpCodecTest
    NTRIP/NTRIPCaptureTest
    NTRIP/NTRIPCasterSelectorTest
    NTRIP/NTRIPConnectionPolicyTest
    NTRIP/NTRIPConnectionStatsTest
    NTRIP/NTRIPFailoverTest
    NTRIP/NTRIPGgaReporterTest
    NTRIP/NTRIPSourceTableTest
    Positioning/GPSSourceHealthTest
    Positioning/PositionManagerTest
    Receiver/GPSBaseStationSettingsTest
    SEPARATE
    NTRIP/HTTP/NTRIPHttpSessionTest
    NTRIP/NTRIPHttpTransportTest
    NTRIP/NTRIPManagerTest
    NTRIP/NTRIPSourceTableControllerTest
    NTRIP/NTRIPTlsTest
)
qgc_add_gps_suites(Unit ${_qgc_gps_suites})
qgc_add_gps_suites("Integration;Vehicle" Corrections/RTCMMAVLinkVehicleTest NTRIP/NTRIPConnectedVehiclesTest Qml/GPSBaseStationMapTest)

add_subdirectory(Core)
add_subdirectory(NTRIP/HTTP/Fuzz)

# `ctest -L GPS` must select every test registered under this directory.
function(qgc_check_gps_labels dir)
    get_property(
        _tests
        DIRECTORY "${dir}"
        PROPERTY TESTS
    )
    foreach(_test IN LISTS _tests)
        get_property(
            _labels
            TEST "${_test}"
            DIRECTORY "${dir}"
            PROPERTY LABELS
        )
        if(NOT "GPS" IN_LIST _labels)
            message(FATAL_ERROR "GPS test ${_test} lacks the GPS label")
        endif()
    endforeach()
    get_property(
        _subdirs
        DIRECTORY "${dir}"
        PROPERTY SUBDIRECTORIES
    )
    foreach(_subdir IN LISTS _subdirs)
        qgc_check_gps_labels("${_subdir}")
    endforeach()
endfunction()
qgc_check_gps_labels("${CMAKE_CURRENT_SOURCE_DIR}")
