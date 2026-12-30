# ============================================================================
# Compression Utilities Unit Tests
# QGCCompression: file kind detection, single streams, archive extraction, and the job
# ============================================================================

target_sources(
    ${_qgc_test_target}
    PRIVATE
        ArchiveFixtures.cc
        ArchiveFixtures.h
        Fuzz/BidAgreement.cc
        Fuzz/BidAgreement.h
)

target_include_directories(${_qgc_test_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# BidAgreement compares a private rule of QGCCompression with libarchive itself, and the extraction test checks
# EntrySpellings directly
include(${CMAKE_CURRENT_SOURCE_DIR}/Fuzz/BidAgreement.cmake)
qgc_add_bid_agreement(${_qgc_test_target} ${CMAKE_CURRENT_SOURCE_DIR}/Fuzz/BidAgreement.cc ${CMAKE_CURRENT_SOURCE_DIR}/QGCArchiveExtractionTest.cc)

# ----------------------------------------------------------------------------
# Test Data Resources
# ----------------------------------------------------------------------------

include(${CMAKE_CURRENT_SOURCE_DIR}/CompressionTestResources.cmake)
qgc_add_compression_test_resources(QGCUnitTests)

add_qgc_test_suites(
    LIGHTWEIGHT
        QGCArchiveExtractionTest
        QGCCompressionTest
    SEPARATE QGCCompressionJobTest
    LABELS Unit Utilities
)

add_subdirectory(Fuzz)
