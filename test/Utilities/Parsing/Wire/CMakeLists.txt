# ============================================================================
# Wire Utility Unit Tests
# Tests for WireFields (table-driven little-endian records) and LittleEndian scalars
# ============================================================================

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE QGCWire)

add_qgc_test_suites(LIGHTWEIGHT WireFieldsTest LABELS Unit Utilities)
