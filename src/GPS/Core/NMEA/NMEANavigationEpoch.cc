#include "NMEANavigationEpoch.h"

#include <utility>

#include "MonotonicClock.h"

namespace NMEA {

namespace {

std::optional<double> finiteValue(double value)
{
    return std::isfinite(value) ? std::optional<double>(value) : std::nullopt;
}

std::optional<double> nonnegativeNumber(std::string_view field)
{
    const auto value = number<double>(field);
    return value && *value >= 0.0 ? value : std::nullopt;
}

/// A sentence adds the fields it reports: an empty one leaves what an earlier sentence of the epoch supplied.
void addReported(std::optional<double>& value, std::optional<double> reported)
{
    if (reported) {
        value = reported;
    }
}

}  // namespace

std::optional<double> NavigationEpoch::altitudeEllipsoidMeters() const
{
    return altitudeMslMeters && geoidSeparationMeters ? std::optional<double>(*altitudeMslMeters + *geoidSeparationMeters) : std::nullopt;
}

void NavigationEpochAssembler::reset()
{
    *this = {};
}

std::optional<NavigationUpdate> NavigationEpochAssembler::ingest(const Sentence& sentence, uint64_t receivedAtUs)
{
    if (const auto navigation = navigationStatus(sentence); navigation && !navigation->valid) {
        if (_repeatsFixLoss(sentence, navigation->utcMilliseconds)) {
            return std::nullopt;
        }
        NavigationEpoch loss;
        loss.timeMs = navigation->utcMilliseconds;
        loss.positionReceivedAtUs = receivedAtUs;
        loss.fixQuality = GPSFixQuality::NoFix;
        if (sentence.type() == "GGA" && sentence.count > Field::GGA_SATELLITES_USED) {
            loss.satellitesUsed = number<unsigned>(sentence.fields[Field::GGA_SATELLITES_USED]);
        }
        return NavigationUpdate{.type = NavigationUpdate::Type::FixLoss, .epoch = loss};
    }

    std::optional<NavigationEpoch> overdue;
    auto* joined = _joinPosition(sentence, receivedAtUs, overdue);
    if (!joined) {
        joined = _joinAccuracy(sentence, receivedAtUs);
    }
    if (!joined) {
        joined = _joinUntimed(sentence, receivedAtUs);
    }
    if (joined && _complete(*joined)) {
        joined->published = true;
        return NavigationUpdate{.type = NavigationUpdate::Type::Epoch, .epoch = joined->epoch, .preceding = overdue};
    }
    if (overdue) {
        return NavigationUpdate{.type = NavigationUpdate::Type::Epoch, .epoch = *overdue};
    }
    return std::nullopt;
}

NavigationEpochAssembler::Talker NavigationEpochAssembler::_talkerId(std::string_view talker)
{
    Talker sender{};
    talker.copy(sender.data(), sender.size());
    return sender;
}

bool NavigationEpochAssembler::_holds(const StoredEpoch& stored, std::optional<int> timeMs)
{
    return stored.active && stored.epoch.timeMs == timeMs;
}

void NavigationEpochAssembler::_resetEpoch(StoredEpoch& stored, std::optional<int> timeMs)
{
    stored = {};
    stored.active = true;
    stored.epoch.timeMs = timeMs;
}

NavigationEpochAssembler::StoredEpoch* NavigationEpochAssembler::_positionEpoch(std::optional<int> timeMs, Position position, std::string_view talker,
                                                                                std::optional<NavigationEpoch>& overdue)
{
    const auto sender = _talkerId(talker);
    auto& held = _current.positions[static_cast<size_t>(position)];
    const bool sameTime = _holds(_current, timeMs);
    if (sameTime && held && *held != sender) {
        return nullptr;
    }
    // A different talker repeats the fix; the same one can report faster than its UTC field advances.
    if (!sameTime || held) {
        if (_current.active) {
            overdue = _end(_current);
        }
        if (_holds(_ahead, timeMs)) {
            _current = _ahead;
        } else {
            _resetEpoch(_current, timeMs);
        }
        _ahead = {};
    }
    held = sender;
    return &_current;
}

std::optional<NavigationEpoch> NavigationEpochAssembler::_end(StoredEpoch& stored)
{
    std::optional<NavigationEpoch> overdue;
    // Without a GGA, or with one that a fix loss hid, the epoch does not show what the receiver sends after its GGA.
    if (stored.epoch.ggaQuality && !stored.fixLost) {
        if (!stored.published) {
            overdue = stored.epoch;
        }
        _earlierFollowers = std::exchange(_previousFollowers, stored.followers);
    }
    stored.published = true;
    return overdue;
}

bool NavigationEpochAssembler::_repeatsFixLoss(const Sentence& sentence, std::optional<int> timeMs)
{
    // GSA has no time. A receiver without a fix may also omit UTC in its other sentences.
    const auto type = sentence.type();
    if (type != "GSA") {
        const auto position = type == "GGA" ? Position::GGA : type == "RMC" ? Position::RMC : Position::GLL;
        std::optional<NavigationEpoch> discarded;
        (void) _positionEpoch(timeMs ? timeMs : _current.epoch.timeMs, position, sentence.talker(), discarded);
    }
    _ahead = {};
    return std::exchange(_current.fixLost, true);
}

void NavigationEpochAssembler::_add(StoredEpoch& stored, Addition addition, uint64_t receivedAtUs) const
{
    stored.additions |= addition;
    if (!stored.epoch.ggaQuality) {
        return;
    }
    // An RMC or GST names the epoch it belongs to, however late it arrives. A GSA or VTG does not, and late in the
    // interval it may open the next epoch's burst. The first GGA has no interval: the epoch after it confirms what
    // followed it.
    const bool timed = addition == Addition::RMC || addition == Addition::GST;
    const auto sinceGga = MonotonicClock::age(stored.epoch.positionReceivedAtUs, receivedAtUs);
    if (sinceGga && (timed || _ggaInterval == std::chrono::microseconds::zero() || *sinceGga <= _ggaInterval / 2)) {
        stored.followers |= addition;
    }
}

bool NavigationEpochAssembler::_complete(const StoredEpoch& stored) const
{
    // One epoch with a follower may be a slower sentence's turn; two in a row are the receiver's order.
    const Additions awaited = _previousFollowers & _earlierFollowers;
    return !stored.published && stored.epoch.ggaQuality && !stored.fixLost && (stored.additions & awaited) == awaited;
}

NavigationEpochAssembler::StoredEpoch* NavigationEpochAssembler::_joinPosition(const Sentence& sentence, uint64_t receivedAtUs, std::optional<NavigationEpoch>& overdue)
{
    // Position sentences reach here only with a receiver-declared valid fix; ingest() reports fix loss first.
    if (const auto ggaFix = gga(sentence)) {
        // Recovery can share the loss's UTC. Keep an existing GGA's talker so a duplicate cannot revive it.
        if (_current.fixLost && !_current.positions[static_cast<size_t>(Position::GGA)]) {
            _current = {};
        }
        auto* const stored = _positionEpoch(utcMilliseconds(sentence.fields[Field::UTC_TIME]), Position::GGA, sentence.talker(), overdue);
        if (!stored) {
            return &_current;
        }
        auto& epoch = stored->epoch;
        epoch.ggaQuality = ggaFix->quality;
        epoch.fixQuality = fixQuality(ggaFix->quality, GPSFixQuality::Fix3D);
        epoch.latitude = ggaFix->latitude;
        epoch.longitude = ggaFix->longitude;
        epoch.altitudeMslMeters = finiteValue(ggaFix->altitude);
        epoch.geoidSeparationMeters = finiteValue(ggaFix->geoidSeparation);
        epoch.satellitesUsed = ggaFix->satellitesUsed;
        addReported(epoch.horizontalDop, finiteValue(ggaFix->hdop));
        epoch.positionReceivedAtUs = receivedAtUs;
        _ggaInterval = MonotonicClock::age(_ggaReceivedAtUs, receivedAtUs).value_or(std::chrono::microseconds::zero());
        _ggaReceivedAtUs = receivedAtUs;
        return stored;
    }

    const auto rmcFix = rmc(sentence);
    std::optional<int> timeMs;
    if (rmcFix) {
        timeMs = rmcFix->utcMilliseconds;
    } else if (const auto gllFix = gll(sentence)) {
        timeMs = gllFix->utcMilliseconds;
    }
    if (!timeMs) {
        return nullptr;
    }
    // Only the GGA's position is published.
    auto* const stored = _positionEpoch(timeMs, rmcFix ? Position::RMC : Position::GLL, sentence.talker(), overdue);
    if (stored && rmcFix) {
        addReported(stored->epoch.speedMetersPerSecond, finiteValue(rmcFix->speedMetersPerSecond));
        addReported(stored->epoch.courseDegrees, finiteValue(rmcFix->courseDegrees));
        _add(*stored, Addition::RMC, receivedAtUs);
    }
    return &_current;
}

NavigationEpochAssembler::StoredEpoch* NavigationEpochAssembler::_joinAccuracy(const Sentence& sentence, uint64_t receivedAtUs)
{
    const auto accuracy = gst(sentence);
    if (!accuracy) {
        return nullptr;
    }
    const auto timeMs = utcMilliseconds(sentence.fields[Field::UTC_TIME]);
    if (!timeMs) {
        return nullptr;
    }
    // With coarse UTC only a repeat by the same talker can start the next measurement.
    const auto sender = _talkerId(sentence.talker());
    const bool current = _holds(_current, timeMs) && _current.gstTalker != sender;
    auto& stored = current ? _current : _ahead;
    if (!_holds(stored, timeMs)) {
        _resetEpoch(stored, timeMs);
    } else if (stored.gstTalker && *stored.gstTalker != sender) {
        return nullptr;
    }
    stored.gstTalker = sender;
    auto& epoch = stored.epoch;
    addReported(epoch.horizontalAccuracyMeters, finiteValue(accuracy->horizontalAccuracy));
    addReported(epoch.verticalAccuracyMeters, finiteValue(accuracy->verticalAccuracy));
    _add(stored, Addition::GST, receivedAtUs);
    return &stored;
}

NavigationEpochAssembler::StoredEpoch* NavigationEpochAssembler::_joinUntimed(const Sentence& sentence, uint64_t receivedAtUs)
{
    // Without a time of its own the sentence belongs to the current epoch, however long after its position: only a
    // GGA, RMC or GLL begins another.
    if (!_current.active) {
        return nullptr;
    }

    auto& epoch = _current.epoch;
    if (sentence.type() == "GSA") {
        if (sentence.count < Field::GSA_MIN_FIELDS) {
            return nullptr;
        }
        if (!epoch.horizontalDop) {
            epoch.horizontalDop = nonnegativeNumber(sentence.fields[Field::GSA_HDOP]);
        }
        addReported(epoch.verticalDop, nonnegativeNumber(sentence.fields[Field::GSA_VDOP]));
        _add(_current, Addition::GSA, receivedAtUs);
    } else if (const auto velocity = vtg(sentence)) {
        addReported(epoch.speedMetersPerSecond, finiteValue(velocity->speedMetersPerSecond));
        addReported(epoch.courseDegrees, finiteValue(velocity->courseDegrees));
        _add(_current, Addition::VTG, receivedAtUs);
    } else {
        return nullptr;
    }
    return &_current;
}

}  // namespace NMEA
