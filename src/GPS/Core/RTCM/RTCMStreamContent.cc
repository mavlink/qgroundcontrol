#include "RTCMStreamContent.h"

#include <algorithm>
#include <bit>

#include <QtCore/QtEndian>

#include "RTCMFramer.h"
#include "RTCMMsmHeader.h"
#include "RTCMStationPosition.h"

namespace {

constexpr uint16_t STREAM_GLONASS_BIASES_MESSAGE = 1230;

/// The constellation of the observation messages older than MSM: 1001 to 1004 are GPS and 1009 to 1012 GLONASS.
GPSConstellation legacyObservationConstellation(uint16_t messageId)
{
    if (messageId >= 1001 && messageId <= 1004) {
        return GPSConstellation::GPS;
    }
    if (messageId >= 1009 && messageId <= 1012) {
        return GPSConstellation::GLONASS;
    }
    return GPSConstellation::Unknown;
}

}  // namespace

RTCMStreamContent::Station& RTCMStreamContent::_metadata(uint16_t stationId)
{
    if (_station.id == stationId) {
        return _station;
    }
    if (_pendingStation.id != stationId) {
        _pendingStation = {};
        _pendingStation.id = stationId;
    }
    return _pendingStation;
}

void RTCMStreamContent::_selectStation(uint16_t stationId)
{
    if (_station.id != stationId) {
        _station = _metadata(stationId);
        _pendingStation = {};
        _constellations = {};
        _lastObservationMs.reset();
    }
}

void RTCMStreamContent::record(QByteArrayView frame, qint64 receivedAtMs)
{
    if (!_startedAtMs) {
        _startedAtMs = receivedAtMs;
    }
    // DF003 follows the message number in the station, observation and bias messages handled here.
    constexpr auto overhead = RTCMFramer::HEADER_SIZE + RTCMFramer::CRC_SIZE;
    if (frame.size() < overhead + 3) {
        return;
    }
    const uint16_t stationId = qFromBigEndian<quint16>(frame.data() + RTCMFramer::HEADER_SIZE + 1) & 0x0fff;
    const uint16_t messageId = RTCMFramer::frameMessageId(frame);
    if (messageId == STREAM_GLONASS_BIASES_MESSAGE) {
        if (frame.size() >= overhead + 4) {
            _metadata(stationId).glonassBiases = true;
        }
        return;
    }
    if (const auto position = RTCMStationPosition::fromFrame(frame)) {
        // Without recent observations, the latest position alone identifies the base.
        if (!_within(_lastObservationMs, receivedAtMs) && receivedAtMs >= _lastObservationMs.value_or(0) && receivedAtMs >= _station.positionAtMs) {
            _selectStation(stationId);
        }
        auto& station = _metadata(stationId);
        if (receivedAtMs >= station.positionAtMs) {
            station.position = position;
            station.positionAtMs = receivedAtMs;
        }
        return;
    }

    const auto header = RTCMMsmHeader::fromFrame(frame);
    const auto system = header ? header->constellation : legacyObservationConstellation(messageId);
    if (system == GPSConstellation::Unknown || (header ? !header->observedMask : frame.size() < overhead + 8)) {
        return;
    }
    if (_station.id != stationId && _lastObservationMs && receivedAtMs < *_lastObservationMs) {
        return;
    }
    _selectStation(stationId);
    _lastObservationMs = std::max(_lastObservationMs.value_or(receivedAtMs), receivedAtMs);
    auto& constellation = _constellations[static_cast<size_t>(system)];
    constellation.observedAtMs = std::max(constellation.observedAtMs.value_or(receivedAtMs), receivedAtMs);
    if (!header || (constellation.msmAtMs && receivedAtMs < *constellation.msmAtMs)) {
        return;
    }
    // Combine the signal cells of split messages from the same observation epoch.
    const bool sameEpoch = _within(constellation.msmAtMs, receivedAtMs) && constellation.epochTime == header->epochTime;
    constellation.satelliteMask = header->observedMask | (sameEpoch ? constellation.satelliteMask : 0);
    constellation.epochTime = header->epochTime;
    constellation.msmAtMs = receivedAtMs;
}

void RTCMStreamContent::clear()
{
    *this = RTCMStreamContent{};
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
        Observed entry{.constellation = static_cast<GPSConstellation>(index), .satellites = std::nullopt};
        if (_within(constellation.msmAtMs, nowMs)) {
            entry.satellites = std::popcount(constellation.satelliteMask);
        }
        observed.append(entry);
    }
    return observed;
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
