target_link_libraries(
    ${CMAKE_PROJECT_NAME}
    PRIVATE
        QGCClock
        QGCTiming
)
add_qgc_test_suites(
    ExponentialBackoffTest
    MonotonicClockTest
    ScheduledTaskTest
    LABELS Unit Utilities
)
