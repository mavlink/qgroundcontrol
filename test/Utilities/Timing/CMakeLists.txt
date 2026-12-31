target_link_libraries(
    ${_qgc_test_target}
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
