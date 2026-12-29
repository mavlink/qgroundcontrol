#include "NMEANavigationEpoch.h"

#include <algorithm>
#include <utility>

#include "MonotonicClock.h"

namespace NMEA {

namespace {

// If the receiver resets its clock, allow a new timeline once the last timed observation has gone stale.
constexpr auto UTC_TIMEOUT = std::chrono::seconds(5);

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

bool NavigationEpochAssembler::isDelayed(const NavigationSentence& input, uint64_t receivedAtUs) const
{
    if (!input.status || !input.status->utcMilliseconds || !_current.epoch.timeMs || !MonotonicClock::fresh(_utcReceivedAtUs, receivedAtUs, UTC_TIMEOUT)) {
        return false;
    }
    // UTC has no date here, so take the shorter distance across midnight.
    const auto delta = std::chrono::milliseconds(*input.status->utcMilliseconds - *_current.epoch.timeMs);
    constexpr auto HALF_DAY = std::chrono::hours(12);
    return (delta < std::chrono::milliseconds::zero() && delta > -HALF_DAY) || delta > HALF_DAY;
}

std::optional<NavigationUpdate> NavigationEpochAssembler::ingest(const NavigationSentence& input, uint64_t receivedAtUs)
{
    const auto& [sentence, navigation] = input;
    if (sentence.type() == "GSA" && !navigation) {
        return std::nullopt;
    }
    if (navigation && navigation->utcMilliseconds && !_holds(_current, navigation->utcMilliseconds) && _utcReceivedAtUs &&
        !MonotonicClock::fresh(_utcReceivedAtUs, receivedAtUs, UTC_TIMEOUT)) {
        // Discard pending fixes on a clock reset. A late supplement with the original UTC still belongs to its fix.
        reset();
    }
    if (navigation && !navigation->valid) {
        const Loss scope = _lossScope(sentence, *navigation);
        if (scope == Loss::None) {
            return std::nullopt;
        }
        if (navigation->utcMilliseconds) {
            _utcReceivedAtUs = receivedAtUs;
        }
        if (_repeatsFixLoss(sentence, navigation->utcMilliseconds, scope)) {
            return NavigationUpdate{.type = NavigationUpdate::Type::RepeatedLoss, .epoch = {}};
        }
        NavigationEpoch loss;
        loss.timeMs = navigation->utcMilliseconds;
        loss.positionReceivedAtUs = receivedAtUs;
        loss.fixQuality = GPSFixQuality::NoFix;
        if (sentence.type() == "GGA" && navigation->fix) {
            loss.satellitesUsed = navigation->fix->satellitesUsed;
        }
        return NavigationUpdate{.type = NavigationUpdate::Type::FixLoss, .epoch = loss};
    }

    const auto previousCount = _current.epoch.satellitesUsed;
    std::optional<NavigationEpoch> overdue;
    auto* joined = _joinPosition(input, receivedAtUs, overdue);
    if (joined) {
        // A late timed sentence confirms the receiver clock, but the fix keeps its original receipt.
        _utcReceivedAtUs = joined->epoch.timeMs ? receivedAtUs : 0;
    }
    if (joined && joined->published && joined->loss == Loss::None && joined->epoch.satellitesUsed != previousCount) {
        return NavigationUpdate{.type = NavigationUpdate::Type::SatelliteUsage, .epoch = joined->epoch};
    }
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

NavigationEpochAssembler::Position NavigationEpochAssembler::_position(const Sentence& sentence)
{
    const auto type = sentence.type();
    if (type == "GGA") {
        return Position::GgaFix;
    }
    if (type == "GNS") {
        return sentence.talker() == "GN" ? Position::CombinedGNS : Position::SingleGNS;
    }
    return type == "RMC" ? Position::RMC : Position::GLL;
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
    // Only completed fixes teach us which sentences regularly follow a position.
    if (stored.hasFix && stored.loss == Loss::None) {
        if (!stored.published) {
            overdue = stored.epoch;
        }
        _earlierFollowers = std::exchange(_previousFollowers, stored.followers);
        _previousCombinedFix = stored.has(Position::CombinedGNS);
    }
    stored.published = true;
    return overdue;
}

NavigationEpochAssembler::Loss NavigationEpochAssembler::_lossScope(const Sentence& sentence, const NavigationStatus& status) const
{
    if (sentence.type() != "GSA" && sentence.type() != "GNS") {
        return Loss::Receiver;
    }
    if (sentence.talker() == "GN") {
        return status.systemId ? Loss::None : Loss::Receiver;
    }
    // A single constellation can be unused while the receiver has a combined solution.
    // The combined report may still be on its way after the first position in the burst.
    const bool sameBurst = !status.utcMilliseconds || _holds(_current, status.utcMilliseconds);
    if (_current.has(Position::CombinedGNS) || (_previousCombinedFix && sameBurst)) {
        return Loss::None;
    }
    if (_current.positions[static_cast<size_t>(Position::GgaFix)] == _talkerId("GN")) {
        // Legacy receivers also pair a zero-satellite GNGGA with a talker-specific loss.
        return _current.epoch.satellitesUsed == 0 ? Loss::SingleSystem : Loss::None;
    }
    if (!_current.active && sentence.type() == "GNS") {
        return Loss::SingleSystem;
    }
    const auto sender = _talkerId(sentence.talker());
    const bool matches = std::ranges::any_of(_current.positions, [sender](const auto& source) { return source == sender; });
    return matches ? Loss::SingleSystem : Loss::None;
}

bool NavigationEpochAssembler::_repeatsFixLoss(const Sentence& sentence, std::optional<int> timeMs, Loss scope)
{
    // GSA has no time. A receiver without a fix may also omit UTC in its other sentences.
    if (sentence.type() != "GSA") {
        std::optional<NavigationEpoch> discarded;
        (void) _positionEpoch(timeMs ? timeMs : _current.epoch.timeMs, _position(sentence), sentence.talker(), discarded);
    }
    _ahead = {};
    const bool repeated = _current.loss != Loss::None;
    if (!repeated || scope == Loss::Receiver) {
        _current.loss = scope;
    }
    return repeated;
}

void NavigationEpochAssembler::_add(StoredEpoch& stored, Addition addition, uint64_t receivedAtUs) const
{
    stored.additions |= addition;
    if (!stored.hasFix) {
        return;
    }
    // Timed sentences identify their epoch even on slow links. A late GSA or VTG may start the next burst.
    const bool timed = addition == Addition::RMC || addition == Addition::GST || addition == Addition::CombinedGNS;
    const auto sinceFix = MonotonicClock::age(stored.epoch.positionReceivedAtUs, receivedAtUs);
    if (sinceFix && (timed || _fixInterval == std::chrono::microseconds::zero() || *sinceFix <= _fixInterval / 2)) {
        stored.followers |= addition;
    }
}

bool NavigationEpochAssembler::_complete(const StoredEpoch& stored) const
{
    // One epoch with a follower may be a slower sentence's turn; two in a row are the receiver's order.
    const Additions awaited = _previousFollowers & _earlierFollowers;
    return !stored.published && stored.hasFix && stored.loss == Loss::None && (stored.additions & awaited) == awaited;
}

NavigationEpochAssembler::StoredEpoch* NavigationEpochAssembler::_joinPosition(const NavigationSentence& input, uint64_t receivedAtUs, std::optional<NavigationEpoch>& overdue)
{
    // Position sentences reach here only with a receiver-declared valid fix; ingest() reports fix loss first.
    const auto& [sentence, status] = input;
    if (status && status->fix) {
        const auto& fix = *status->fix;
        const auto position = _position(sentence);
        if (_current.loss != Loss::None) {
            // A first combined solution can supersede a single-system loss, even at the same UTC.
            // Remember the talkers so the next burst starts a fresh epoch even with coarse timestamps.
            if (_current.loss == Loss::SingleSystem && position == Position::CombinedGNS && _holds(_current, status->utcMilliseconds)) {
                const auto positions = _current.positions;
                _resetEpoch(_current, status->utcMilliseconds);
                _current.positions = positions;
            } else if (!_current.has(Position::GgaFix) && !_current.has(Position::SingleGNS) && !_current.has(Position::CombinedGNS)) {
                _current = {};
            }
        }
        auto* const stored = _positionEpoch(status->utcMilliseconds, position, sentence.talker(), overdue);
        if (!stored) {
            return &_current;
        }
        auto& epoch = stored->epoch;
        if (position == Position::CombinedGNS) {
            // Even a blank count completes a wait, but only usable counts teach us to wait again.
            if (fix.satellitesUsed) {
                _add(*stored, Addition::CombinedGNS, receivedAtUs);
            } else {
                stored->additions |= Addition::CombinedGNS;
            }
        }
        if (stored->hasFix) {
            // The first fix owns the timestamp and coordinates. A combined GNS can count more than a GPS-only GGA.
            if (fix.satellitesUsed && (!epoch.satellitesUsed || position == Position::CombinedGNS)) {
                epoch.satellitesUsed = fix.satellitesUsed;
            }
            return stored;
        }
        stored->hasFix = true;
        epoch.fixQuality = fixQuality(fix.quality, stored->twoDimensional ? GPSFixQuality::Fix2D : GPSFixQuality::Fix3D);
        epoch.latitude = fix.latitude;
        epoch.longitude = fix.longitude;
        epoch.altitudeMslMeters = finiteValue(fix.altitude);
        epoch.geoidSeparationMeters = finiteValue(fix.geoidSeparation);
        epoch.satellitesUsed = fix.satellitesUsed;
        epoch.correctionAgeSeconds = fix.correctionAge;
        addReported(epoch.horizontalDop, finiteValue(fix.hdop));
        epoch.positionReceivedAtUs = receivedAtUs;
        _fixInterval = MonotonicClock::age(_fixReceivedAtUs, receivedAtUs).value_or(std::chrono::microseconds::zero());
        _fixReceivedAtUs = receivedAtUs;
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
    // RMC and GLL identify the epoch. Only GGA and GNS supply the published position.
    auto* const stored = _positionEpoch(timeMs, _position(sentence), sentence.talker(), overdue);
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
    // GGA, GNS, RMC or GLL begins another.
    if (!_current.active) {
        return nullptr;
    }

    auto& epoch = _current.epoch;
    if (sentence.type() == "GSA") {
        if (!epoch.horizontalDop) {
            epoch.horizontalDop = nonnegativeNumber(sentence.fields[Field::GSA_HDOP]);
        }
        addReported(epoch.verticalDop, nonnegativeNumber(sentence.fields[Field::GSA_VDOP]));
        // GGA and GNS do not say whether an autonomous fix has a height of its own.
        _current.twoDimensional = number<unsigned>(sentence.fields[Field::GSA_DIMENSION]) == FixDimension::TWO_D;
        if (epoch.fixQuality == GPSFixQuality::Fix3D && _current.twoDimensional) {
            epoch.fixQuality = GPSFixQuality::Fix2D;
        }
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
