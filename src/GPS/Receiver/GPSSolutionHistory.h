#pragma once

#include <chrono>
#include <deque>
#include <limits>

#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtGui/QPolygonF>
#include <QtQmlIntegration/qqmlintegration.h>

#include "GPSReceiverReports.h"

class RuntimeScheduler;

/// A receiver's solution at one time. Values that are not known are NaN.
struct GPSSolutionReading
{
    Q_GADGET
    QML_VALUE_TYPE(gpsSolutionReading)

    // clang-format off
    Q_PROPERTY(int    fixType                  READ   fixTypeValue             FINAL)
    Q_PROPERTY(double accuracyMeters           MEMBER accuracyMeters           FINAL)
    Q_PROPERTY(double satellitesUsed           MEMBER satellitesUsed           FINAL)
    Q_PROPERTY(double signalDbHz               MEMBER signalDbHz               FINAL)
    Q_PROPERTY(double correctionBytesPerSecond MEMBER correctionBytesPerSecond FINAL)
    // clang-format on

public:
    static constexpr double UNKNOWN = std::numeric_limits<double>::quiet_NaN();

    GPSFixQuality fixType = GPSFixQuality::Unknown;
    double accuracyMeters = UNKNOWN;
    double satellitesUsed = UNKNOWN;
    /// Mean of the satellites used.
    double signalDbHz = UNKNOWN;
    /// Of the corrections selected for vehicles.
    double correctionBytesPerSecond = UNKNOWN;

    int fixTypeValue() const { return static_cast<int>(fixType); }
};

/// A time with one fix type, in seconds before now.
struct GPSFixPeriod
{
    Q_GADGET
    QML_VALUE_TYPE(gpsFixPeriod)

    // clang-format off
    Q_PROPERTY(int    fixType    MEMBER fixType    FINAL)
    Q_PROPERTY(double startedAgo MEMBER startedAgo FINAL)
    Q_PROPERTY(double endedAgo   MEMBER endedAgo   FINAL)
    // clang-format on

public:
    int fixType = 0;
    double startedAgo = 0;
    double endedAgo = 0;

    bool operator==(const GPSFixPeriod&) const = default;
};

/// The recent solutions of a receiver, for charts. Kept in memory only, and without positions.
class GPSSolutionHistory : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by GPSReceiver")

    // clang-format off
    Q_PROPERTY(int  spanSeconds READ spanSeconds CONSTANT            FINAL)

    Q_PROPERTY(bool empty       READ empty       NOTIFY emptyChanged FINAL)
    // clang-format on

public:
    enum class Metric
    {
        /// Drawn on a logarithmic scale, as it spans centimeters to tens of meters.
        Accuracy,
        SatellitesUsed,
        SignalStrength,
        CorrectionRate,
    };
    Q_ENUM(Metric)

    static constexpr std::chrono::minutes SPAN{30};
    /// Below a second, so that a receiver reporting once a second has each report kept.
    static constexpr std::chrono::milliseconds INTERVAL{900};
    /// A longer silence is a gap in the charts.
    static constexpr std::chrono::seconds MAX_GAP{5};

    /// @a scheduler must outlive this.
    GPSSolutionHistory(RuntimeScheduler* scheduler, QObject* parent);
    ~GPSSolutionHistory() override;

    /// Keeps at most one reading per INTERVAL.
    void add(const GPSSolutionReading& reading);
    Q_INVOKABLE void clear();

    int spanSeconds() const { return static_cast<int>(std::chrono::seconds(SPAN).count()); }

    bool empty() const { return _entries.empty(); }

    /// The reading nearest to @a secondsAgo; unknown values within a gap.
    Q_INVOKABLE GPSSolutionReading at(double secondsAgo) const;

    /// Extremes of the last @a seconds; NaN without a value.
    Q_INVOKABLE double minimum(GPSSolutionHistory::Metric metric, int seconds) const;
    Q_INVOKABLE double maximum(GPSSolutionHistory::Metric metric, int seconds) const;

    /// The last @a seconds as lines in an area of @a width and @a height whose bottom and top edges stand for the values
    /// @a bottom and @a top, broken where the value is not known.
    Q_INVOKABLE QList<QPolygonF> lines(GPSSolutionHistory::Metric metric, int seconds, double width, double height, double bottom, double top) const;

    /// The fix types of the last @a seconds, oldest first.
    Q_INVOKABLE QList<GPSFixPeriod> fixPeriods(int seconds) const;

signals:
    void emptyChanged();

private:
    struct Entry
    {
        qint64 timeMs = 0;
        GPSSolutionReading reading;
    };

    static double _value(const GPSSolutionReading& reading, Metric metric);
    static bool _gap(qint64 fromMs, qint64 toMs);
    /// The first entry of the last @a seconds.
    std::deque<Entry>::const_iterator _since(int seconds) const;

    RuntimeScheduler* const _scheduler;
    std::deque<Entry> _entries;
};
