# ============================================================================
# Audio Utilities Unit Tests
# Tests for audio output and speech synthesis
# ============================================================================

target_sources(
    QGCUnitTests
    PRIVATE
        AudioOutputTest.cc
        AudioOutputTest.h
        TunePlayerTest.cc
        TunePlayerTest.h
)

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_qgc_test(AudioOutputTest LABELS Unit Utilities)
add_qgc_test(TunePlayerTest LABELS Unit Utilities)
