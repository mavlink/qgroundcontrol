#pragma once

/// @file Benchmarking.h
/// @brief Benchmarking helpers (Qt QBENCHMARK + nanobench) for unit tests.
/// @see https://github.com/martinus/nanobench

#include <nanobench.h>

#include <QtTest/QTest>

namespace qgc::bench {

/// Pre-configured benchmark for CI: reduced iterations, stable settings.
inline ankerl::nanobench::Bench ciConfig()
{
    return ankerl::nanobench::Bench().warmup(10).epochs(100).minEpochIterations(10);
}

}  // namespace qgc::bench

/// Prevent the compiler from optimizing away a value inside QBENCHMARK.
template <typename T>
inline void qtBenchmarkKeep(T const& value)
{
    ankerl::nanobench::doNotOptimizeAway(value);
}

#define QT_BENCHMARK_KEEP(x) qtBenchmarkKeep(x)
