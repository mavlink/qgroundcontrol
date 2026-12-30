# ============================================================================
# Audio Utilities Unit Tests
# Tests for audio output and speech synthesis
# ============================================================================

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test_suites(AudioOutputTest LABELS Unit Utilities)
