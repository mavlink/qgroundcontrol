#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>

#include <QtCore/QByteArrayView>
#include <QtCore/QList>

#include "GPSReceiverReports.h"
#include "RTCMStationPosition.h"

/// What a stream of RTCM frames carries for an RTK rover, from the numbers of its messages and the headers of its
/// observation messages. Times are receipt times in milliseconds on a clock that never goes back.
class RTCMStreamContent
{
public:
    /// A constellation the stream has observations of.
    struct Observed
    {
        GPSConstellation constellation = GPSConstellation::Unknown;
        /// Unique satellites in the latest MSM epoch or the count in the latest legacy observation message.
        int satellites = 0;

        bool operator==(const Observed&) const = default;
    };

    /// Why a rover cannot get an RTK fix from the stream.
    enum class Problem
    {
        None,
        /// No satellite observations: only station messages, or others that are no observations.
        NoObservations,
        /// Observations, but no usable base station position (message 1005 or 1006) to relate them to.
        NoStationPosition,
    };

    /// Takes one valid frame of the stream.
    void record(QByteArrayView frame, qint64 receivedAtMs);
    /// Starts again, as for another stream.
    void clear();

    /// IDs are 0 through 4095. A missing station or predecessor has ID -1.
    int stationId() const { return _station.id; }
    int previousStationId() const { return _previousStationId; }
    /// Changes on a new stream, station or reference point, even between two UI updates.
    quint64 referenceRevision() const { return _referenceRevision; }
    std::optional<double> antennaHeightMeters(qint64 nowMs) const;
    std::optional<double> positionChangeMeters(qint64 nowMs) const;
    const std::optional<RTCMStationPosition>& station() const { return _station.position; }
    qint64 positionAtMs() const { return _station.positionAtMs; }

    /// The constellations with observations in the WINDOW before @a nowMs, in GPSConstellation order.
    QList<Observed> observed(qint64 nowMs) const;
    /// Two successive observations within @a freshness, with the latest still fresh. Split MSM epochs count once.
    bool repeatedObservations(GPSConstellation system, qint64 nowMs, std::chrono::milliseconds freshness) const;
    /// Repeated MSM4 or MSM7 output for a single constellation, even if both formats are interleaved.
    bool repeatedMsm(GPSConstellation system, uint8_t type, qint64 nowMs, std::chrono::milliseconds freshness) const;
    /// What the stream lacks at @a nowMs. None while it is younger than WINDOW.
    Problem problem(qint64 nowMs) const;
    /// Whether the stream has GLONASS observations and never sent their code-phase biases (message 1230), without
    /// which a receiver of another make than the base station cannot resolve GLONASS ambiguities. False while the
    /// stream is younger than WINDOW.
    bool glonassWithoutBiases(qint64 nowMs) const;

    /// Observations older than this no longer count, and a stream younger than this lacks nothing yet: station
    /// messages arrive up to this far apart.
    static constexpr std::chrono::milliseconds WINDOW{30000};
    /// Allow one missed station report at a 30-second cadence.
    static constexpr auto POSITION_TIMEOUT = 2 * WINDOW;

private:
    struct ObservationHistory
    {
        std::optional<qint64> latest;
        std::optional<qint64> previous;
        std::optional<uint32_t> epoch;

        void record(qint64 receivedAtMs, std::optional<uint32_t> epochTime);
        bool repeated(qint64 nowMs, std::chrono::milliseconds freshness) const;
    };

    struct Constellation
    {
        std::optional<qint64> observedAtMs;
        int satellites = 0;
        /// Of its MSM messages: when the latest arrived, its epoch, and the satellites of that epoch's messages.
        std::optional<qint64> msmAtMs;
        uint32_t epochTime = 0;
        uint64_t satelliteMask = 0;
        ObservationHistory observations;
        ObservationHistory msm4;
        ObservationHistory msm7;
    };

    struct Station
    {
        int id = -1;
        std::optional<RTCMStationPosition> position;
        qint64 positionAtMs = 0;
        qint64 heightAtMs = 0;
        GPSEllipsoidPosition movementOrigin;
        std::optional<qint64> movedAtMs;
        double movementMeters = 0;
        qint64 metadataAtMs = -1;
        bool glonassBiases = false;
    };

    Station* _metadata(uint16_t stationId, qint64 receivedAtMs);
    void _selectStation(uint16_t stationId);
    void _recordPosition(Station& station, const RTCMStationPosition& position, qint64 receivedAtMs);
    static constexpr size_t CONSTELLATION_COUNT = static_cast<size_t>(GPSConstellation::NavIC) + 1;

    static bool _within(const std::optional<qint64>& atMs, qint64 nowMs);
    bool _settled(qint64 nowMs) const;

    /// By GPSConstellation value.
    std::array<Constellation, CONSTELLATION_COUNT> _constellations{};
    std::optional<qint64> _startedAtMs;
    std::optional<qint64> _lastObservationMs;
    Station _station;
    int _previousStationId = -1;
    quint64 _referenceRevision = 0;
    // Retain the next base's announcements even when another station's metadata is interleaved.
    std::array<Station, 2> _pendingStations{};
};
