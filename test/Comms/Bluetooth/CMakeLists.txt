# ============================================================================
# Bluetooth Tests
# Hardware-backed and unit tests for Bluetooth configuration/workers
# ============================================================================

target_sources(
    QGCUnitTests
    PRIVATE
        BluetoothConfigurationTest.cc
        BluetoothConfigurationTest.h
        BluetoothEmulatedAdapterTest.cc
        BluetoothEmulatedAdapterTest.h
        BluetoothLiveAdapterTest.cc
        BluetoothLiveAdapterTest.h
        BluetoothWorkerTest.cc
        BluetoothWorkerTest.h
        Support/BluetoothTestBase.h
        Support/ScriptedBluetoothWorker.h
)

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test(BluetoothConfigurationTest LABELS Unit Comms)
add_qgc_test(BluetoothEmulatedAdapterTest LABELS Integration Comms)
add_qgc_test(BluetoothLiveAdapterTest LABELS Integration Comms)
add_qgc_test(BluetoothWorkerTest LABELS Unit Comms)
