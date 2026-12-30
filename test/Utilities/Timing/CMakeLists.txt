target_link_libraries(
    QGCUnitTests
    PRIVATE
        QGCClock
        QGCTiming
)
add_qgc_test_suites(
    LIGHTWEIGHT
        ExponentialBackoffTest
        MonotonicClockTest
        ScheduledTaskTest
    LABELS Unit Utilities
)
