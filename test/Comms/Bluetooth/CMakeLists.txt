# ============================================================================
# Bluetooth Tests
# Hardware-backed and unit tests for Bluetooth configuration/workers
# ============================================================================

target_sources(
    QGCUnitTests
    PRIVATE
        Support/BluetoothTestBase.h
        Support/ScriptedBluetoothWorker.h
)
target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(LIGHTWEIGHT BluetoothConfigurationTest LABELS Unit Comms)
# NoThreadSanitizer: Qt Bluetooth runs bluetoothd to read its version, and under TSan the forked child can hang before
# it starts the program.
add_qgc_test_suites(LIGHTWEIGHT BluetoothWorkerTest LABELS Unit Comms NoThreadSanitizer)
add_qgc_test_suites(
    BluetoothEmulatedAdapterTest
    BluetoothLiveAdapterTest
    LABELS Integration Comms
)
