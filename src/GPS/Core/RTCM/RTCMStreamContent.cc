#include "RTCMStreamContent.h"

#include <algorithm>
#include <bit>
#include <utility>

#include <QtCore/QtEndian>

#include "GPSProtocolMath.h"
#include "RTCMFramer.h"
#include "RTCMMsmHeader.h"
#include "RTCMStationPosition.h"

namespace {

constexpr uint16_t STREAM_GLONASS_BIASES_MESSAGE = 1230;

bool completeGlonassBiases(QByteArrayView payload)
{
    if (payload.size() < 4) {
        return false;
    }
    // Each signal selected by DF422 adds one 16-bit bias. A zero mask is valid.
    const int biases = std::popcount(static_cast<unsigned>(payload[3]) & 0x0fU);
    return payload.size() >= 4 + 2 * biases;
}

RTCMStreamContent::Observed legacyObservation(uint16_t messageId, QByteArrayView payload)
{
    constexpr std::array gpsSatelliteBits{58, 74, 101, 125};
    constexpr std::array glonassSatelliteBits{64, 79, 107, 130};
    const bool gps = messageId >= 1001 && messageId <= 1004;
    const bool glonass = messageId >= 1009 && messageId <= 1012;
    if ((!gps && !glonass) || payload.size() < 8) {
        return {};
    }
    // The five-bit satellite count starts at bit 55 for GPS and bit 52 for GLONASS.
    const int satellites = (qFromBigEndian<quint16>(payload.data() + 6) >> (gps ? 4 : 7)) & 0x1f;
    const int bits = gps ? 64 + satellites * gpsSatelliteBits[messageId - 1001] : 61 + satellites * glonassSatelliteBits[messageId - 1009];
    if (!satellites || payload.size() * 8 < bits) {
        return {};
    }
    return {gps ? GPSConstellation::GPS : GPSConstellation::GLONASS, satellites};
}

}  // namespace

RTCMStreamContent::Station* RTCMStreamContent::_metadata(uint16_t stationId, qint64 receivedAtMs)
{
    if (_station.id == stationId) {
        return &_station;
    }
    auto pending = std::ranges::find(_pendingStations, stationId, &Station::id);
    if (pending == _pendingStations.end()) {
        pending = std::ranges::min_element(_pendingStations, {}, &Station::metadataAtMs);
        if (receivedAtMs < pending->metadataAtMs) {
            return nullptr;
        }
        *pending = {};
        pending->id = stationId;
    }
    pending->metadataAtMs = std::max(pending->metadataAtMs, receivedAtMs);
    return &*pending;
}

void RTCMStreamContent::_selectStation(uint16_t stationId)
{
    if (_station.id == stationId) {
        return;
    }
    auto pending = std::ranges::find(_pendingStations, stationId, &Station::id);
    ++_referenceRevision;
    _previousStationId = _station.id;
    _station = pending != _pendingStations.end() ? std::exchange(*pending, {}) : Station{};
    _station.id = stationId;
    _constellations = {};
    _lastObservationMs.reset();
}

void RTCMStreamContent::_recordPosition(Station& station, const RTCMStationPosition& position, qint64 receivedAtMs)
{
    const auto& previous = station.position;
    const bool continuous = previous && previous->nonPhysical == position.nonPhysical && receivedAtMs - station.positionAtMs < POSITION_TIMEOUT.count();
    const bool samePoint = continuous && previous->position == position.position;
    if (!continuous) {
        station.movementOrigin = position.position;
        station.movedAtMs.reset();
    } else if (!samePoint && !position.nonPhysical) {
        // Allow for nanometre-scale error in the ECEF round trip at the one-metre threshold.
        constexpr double MOVEMENT_THRESHOLD = 1.0 - 1e-8;
        const auto current = GPSProtocolMath::toEcef(position.position);
        double distance = GPSProtocolMath::distance(GPSProtocolMath::toEcef(previous->position), current);
        // Catch gradual displacement too, without adding up back-and-forth jitter.
        if (distance < MOVEMENT_THRESHOLD && station.movementOrigin != previous->position) {
            distance = GPSProtocolMath::distance(GPSProtocolMath::toEcef(station.movementOrigin), current);
        }
        if (distance >= MOVEMENT_THRESHOLD) {
            station.movementOrigin = position.position;
            station.movementMeters = distance;
            station.movedAtMs = receivedAtMs;
        }
    }
    if (&station == &_station && previous && !samePoint) {
        ++_referenceRevision;
    }
    // A 1005 refreshes the position only. Keep a matching 1006 height on its own expiry clock.
    if (position.antennaHeightMeters) {
        station.heightAtMs = receivedAtMs;
    }
    if (!samePoint || position.antennaHeightMeters) {
        station.position = position;
    }
    station.positionAtMs = receivedAtMs;
}

std::optional<double> RTCMStreamContent::antennaHeightMeters(qint64 nowMs) const
{
    if (!_station.position || nowMs - _station.heightAtMs >= POSITION_TIMEOUT.count()) {
        return std::nullopt;
    }
    return _station.position->antennaHeightMeters;
}

std::optional<double> RTCMStreamContent::positionChangeMeters(qint64 nowMs) const
{
    return _within(_station.movedAtMs, nowMs) ? std::optional{_station.movementMeters} : std::nullopt;
}

void RTCMStreamContent::record(QByteArrayView frame, qint64 receivedAtMs)
{
    if (!_startedAtMs) {
        _startedAtMs = receivedAtMs;
    }
    constexpr auto overhead = RTCMFramer::HEADER_SIZE + RTCMFramer::CRC_SIZE;
    if (frame.size() < overhead + 3) {
        return;
    }
    const auto payload = frame.sliced(RTCMFramer::HEADER_SIZE, frame.size() - overhead);
    const auto header = RTCMMsmHeader::fromFrame(frame);
    const uint16_t stationId = header ? header->stationId : RTCMFramer::frameStationId(frame);
    const uint16_t messageId = RTCMFramer::frameMessageId(frame);
    if (messageId == STREAM_GLONASS_BIASES_MESSAGE) {
        if (completeGlonassBiases(payload)) {
            if (auto* station = _metadata(stationId, receivedAtMs)) {
                station->glonassBiases = true;
            }
        }
        return;
    }
    if (const auto position = RTCMStationPosition::fromFrame(frame)) {
        // Without recent observations, the latest position alone identifies the base.
        if (!_within(_lastObservationMs, receivedAtMs) && receivedAtMs >= _lastObservationMs.value_or(0) && receivedAtMs >= _station.positionAtMs) {
            _selectStation(stationId);
        }
        if (auto* station = _metadata(stationId, receivedAtMs); station && receivedAtMs >= station->positionAtMs) {
            _recordPosition(*station, *position, receivedAtMs);
        }
        return;
    }

    const auto legacy = header ? Observed{} : legacyObservation(messageId, payload);
    if (header ? !header->observedMask : !legacy.satellites) {
        return;
    }
    // A position can select a new base before its first observation arrives.
    if (_station.id != stationId && receivedAtMs < std::max(_station.positionAtMs, _lastObservationMs.value_or(0))) {
        return;
    }
    _selectStation(stationId);
    if (header) {
        auto& output = _constellations[static_cast<size_t>(header->constellation)];
        output.observations.record(receivedAtMs, header->epochTime);
        if (header->msmType == 4 || header->msmType == 7) {
            auto& format = header->msmType == 4 ? output.msm4 : output.msm7;
            format.record(receivedAtMs, header->epochTime);
        }
    } else {
        _constellations[static_cast<size_t>(legacy.constellation)].observations.record(receivedAtMs, std::nullopt);
    }
    _lastObservationMs = std::max(_lastObservationMs.value_or(receivedAtMs), receivedAtMs);
    const auto system = header ? header->constellation : legacy.constellation;
    auto& constellation = _constellations[static_cast<size_t>(system)];
    if (constellation.observedAtMs && receivedAtMs < *constellation.observedAtMs) {
        return;
    }
    constellation.observedAtMs = receivedAtMs;
    if (!header) {
        // Prefer the combined MSM epoch when both formats arrive together.
        if (constellation.msmAtMs != receivedAtMs) {
            constellation.satellites = legacy.satellites;
        }
        return;
    }
    // Combine the signal cells of split messages from the same observation epoch.
    const bool sameEpoch = _within(constellation.msmAtMs, receivedAtMs) && constellation.epochTime == header->epochTime;
    constellation.satelliteMask = header->observedMask | (sameEpoch ? constellation.satelliteMask : 0);
    constellation.satellites = std::popcount(constellation.satelliteMask);
    constellation.epochTime = header->epochTime;
    constellation.msmAtMs = receivedAtMs;
}

void RTCMStreamContent::clear()
{
    const auto nextRevision = _referenceRevision + 1;
    *this = RTCMStreamContent{};
    _referenceRevision = nextRevision;
}

bool RTCMStreamContent::_within(const std::optional<qint64>& atMs, qint64 nowMs)
{
    return atMs && nowMs >= *atMs && nowMs - *atMs < WINDOW.count();
}

bool RTCMStreamContent::_settled(qint64 nowMs) const
{
    return _startedAtMs && nowMs - *_startedAtMs >= WINDOW.count();
}

QList<RTCMStreamContent::Observed> RTCMStreamContent::observed(qint64 nowMs) const
{
    QList<Observed> observed;
    for (size_t index = 0; index < _constellations.size(); ++index) {
        const Constellation& constellation = _constellations[index];
        if (!_within(constellation.observedAtMs, nowMs)) {
            continue;
        }
        observed.append({static_cast<GPSConstellation>(index), constellation.satellites});
    }
    return observed;
}

void RTCMStreamContent::ObservationHistory::record(qint64 receivedAtMs, std::optional<uint32_t> epochTime)
{
    // Split MSMs are one observation. Legacy observations use receipt time instead.
    const bool duplicate = epochTime ? epochTime == epoch && _within(latest, receivedAtMs) : receivedAtMs == latest;
    if (duplicate || (latest && receivedAtMs < *latest)) {
        return;
    }
    previous = latest;
    latest = receivedAtMs;
    epoch = epochTime;
}

bool RTCMStreamContent::ObservationHistory::repeated(qint64 nowMs, std::chrono::milliseconds freshness) const
{
    return previous && latest && nowMs >= *latest && nowMs - *latest < freshness.count() && *latest - *previous < freshness.count();
}

bool RTCMStreamContent::repeatedObservations(GPSConstellation system, qint64 nowMs, std::chrono::milliseconds freshness) const
{
    const auto index = static_cast<size_t>(system);
    return index < _constellations.size() && _constellations[index].observations.repeated(nowMs, freshness);
}

bool RTCMStreamContent::repeatedMsm(GPSConstellation system, uint8_t type, qint64 nowMs, std::chrono::milliseconds freshness) const
{
    const auto index = static_cast<size_t>(system);
    if (index >= _constellations.size() || (type != 4 && type != 7)) {
        return false;
    }
    const auto& output = _constellations[index];
    return (type == 4 ? output.msm4 : output.msm7).repeated(nowMs, freshness);
}

RTCMStreamContent::Problem RTCMStreamContent::problem(qint64 nowMs) const
{
    if (!_settled(nowMs)) {
        return Problem::None;
    }
    if (std::ranges::none_of(_constellations, [nowMs](const Constellation& value) { return _within(value.observedAtMs, nowMs); })) {
        return Problem::NoObservations;
    }
    return _station.position ? Problem::None : Problem::NoStationPosition;
}

bool RTCMStreamContent::glonassWithoutBiases(qint64 nowMs) const
{
    return _settled(nowMs) && !_station.glonassBiases && _within(_constellations[static_cast<size_t>(GPSConstellation::GLONASS)].observedAtMs, nowMs);
}
