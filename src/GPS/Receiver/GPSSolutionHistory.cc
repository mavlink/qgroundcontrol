#include "GPSSolutionHistory.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

#include "QGCLoggingCategory.h"
#include "RuntimeScheduler.h"

QGC_LOGGING_CATEGORY(GPSSolutionHistoryLog, "GPS.Receiver.GPSSolutionHistory")

namespace {

constexpr double MS_PER_SECOND = 1000.;

}  // namespace

GPSSolutionHistory::GPSSolutionHistory(RuntimeScheduler* scheduler, QObject* parent)
    : QObject(parent)
    , _scheduler(scheduler)
{
    qCDebug(GPSSolutionHistoryLog) << this;
}

GPSSolutionHistory::~GPSSolutionHistory()
{
    qCDebug(GPSSolutionHistoryLog) << this;
}

void GPSSolutionHistory::add(const GPSSolutionReading& reading)
{
    const qint64 now = _scheduler->nowMs();
    const bool wasEmpty = empty();
    if (!wasEmpty && now - _entries.back().timeMs < INTERVAL.count()) {
        return;
    }
    const qint64 oldest = now - std::chrono::milliseconds(SPAN).count();
    while (!empty() && _entries.front().timeMs < oldest) {
        _entries.pop_front();
    }
    _entries.push_back({.timeMs = now, .reading = reading});
    if (wasEmpty) {
        emit emptyChanged();
    }
}

void GPSSolutionHistory::clear()
{
    if (!empty()) {
        _entries.clear();
        emit emptyChanged();
    }
}

GPSSolutionReading GPSSolutionHistory::at(double secondsAgo) const
{
    const qint64 time = _scheduler->nowMs() - std::llround(secondsAgo * MS_PER_SECOND);
    const auto distance = [time](const Entry& entry) { return std::abs(entry.timeMs - time); };
    const auto nearest = std::ranges::min_element(_entries, {}, distance);
    if (nearest == _entries.end() || distance(*nearest) > std::chrono::milliseconds(MAX_GAP).count() / 2) {
        return {};
    }
    return nearest->reading;
}

double GPSSolutionHistory::minimum(Metric metric, int seconds) const
{
    double result = GPSSolutionReading::UNKNOWN;
    for (auto entry = _since(seconds); entry != _entries.end(); ++entry) {
        result = std::fmin(result, _value(entry->reading, metric));
    }
    return result;
}

double GPSSolutionHistory::maximum(Metric metric, int seconds) const
{
    double result = GPSSolutionReading::UNKNOWN;
    for (auto entry = _since(seconds); entry != _entries.end(); ++entry) {
        result = std::fmax(result, _value(entry->reading, metric));
    }
    return result;
}

QList<QPolygonF> GPSSolutionHistory::lines(Metric metric, int seconds, double width, double height, double bottom, double top) const
{
    const auto scaled = [metric](double value) { return metric == Metric::Accuracy ? std::log10(value) : value; };
    const double low = scaled(bottom);
    const double range = scaled(top) - low;
    if (seconds <= 0 || !std::isfinite(range) || range <= 0) {
        return {};
    }
    QList<QPolygonF> result;
    QPolygonF line;
    const auto finishLine = [&result, &line]() {
        if (!line.isEmpty()) {
            result.append(std::exchange(line, {}));
        }
    };
    const qint64 now = _scheduler->nowMs();
    qint64 previousMs = 0;
    for (auto entry = _since(seconds); entry != _entries.end(); ++entry) {
        const double value = scaled(_value(entry->reading, metric));
        if (!std::isfinite(value) || _gap(previousMs, entry->timeMs)) {
            finishLine();
        }
        if (std::isfinite(value)) {
            const double age = static_cast<double>(now - entry->timeMs) / MS_PER_SECOND;
            line.append(QPointF(width * (1. - age / seconds), height * (1. - (value - low) / range)));
        }
        previousMs = entry->timeMs;
    }
    finishLine();
    return result;
}

QList<GPSFixPeriod> GPSSolutionHistory::fixPeriods(int seconds) const
{
    QList<GPSFixPeriod> result;
    const qint64 now = _scheduler->nowMs();
    qint64 previousMs = 0;
    for (auto entry = _since(seconds); entry != _entries.end(); ++entry) {
        const double age = static_cast<double>(now - entry->timeMs) / MS_PER_SECOND;
        const bool continues = !result.isEmpty() && !_gap(previousMs, entry->timeMs);
        if (continues) {
            result.last().endedAgo = age;
        }
        if (!continues || result.last().fixType != entry->reading.fixTypeValue()) {
            result.append({.fixType = entry->reading.fixTypeValue(), .startedAgo = age, .endedAgo = age});
        }
        previousMs = entry->timeMs;
    }
    return result;
}

double GPSSolutionHistory::_value(const GPSSolutionReading& reading, Metric metric)
{
    switch (metric) {
    case Metric::Accuracy:
        return reading.accuracyMeters;
    case Metric::SatellitesUsed:
        return reading.satellitesUsed;
    case Metric::SignalStrength:
        return reading.signalDbHz;
    case Metric::CorrectionRate:
        return reading.correctionBytesPerSecond;
    }
    return GPSSolutionReading::UNKNOWN;
}

bool GPSSolutionHistory::_gap(qint64 fromMs, qint64 toMs)
{
    return toMs - fromMs > std::chrono::milliseconds(MAX_GAP).count();
}

std::deque<GPSSolutionHistory::Entry>::const_iterator GPSSolutionHistory::_since(int seconds) const
{
    return std::ranges::lower_bound(_entries, _scheduler->nowMs() - std::chrono::milliseconds(std::chrono::seconds(seconds)).count(), {}, &Entry::timeMs);
}
