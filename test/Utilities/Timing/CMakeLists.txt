target_link_libraries(
    ${CMAKE_PROJECT_NAME}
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
