# ============================================================================
# Wire Utility Unit Tests
# Tests for WireFields (table-driven little-endian records) and LittleEndian scalars
# ============================================================================

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(${_qgc_test_target} PRIVATE QGCWire)

add_qgc_test_suites(LIGHTWEIGHT WireFieldsTest LABELS Unit Utilities)
