#include "UBX/UBXEpochAssembler.h"

#include <utility>

#include "GPSFamilyProtocol.h"
#include "GPSTime.h"
#include "MonotonicClock.h"

namespace UBX {

EpochAssembler::Epoch* EpochAssembler::find(uint32_t tow, GPSDecodeContext& context)
{
    const uint64_t now = context.nowUs();
    expire(context);
    if (!MonotonicClock::fresh(_lastPublishedReceipt, now, TIMELINE_TIMEOUT)) {
        _lastPublished.reset();
    }
    if (tow >= GPSTime::WEEK_MS || (_lastPublished && !GPSTime::towAdvances(tow, *_lastPublished))) {
        return nullptr;
    }
    for (auto& epoch : _epochs) {
        if (epoch && epoch->tow == tow) {
            return &*epoch;
        }
    }
    // expire() put the oldest epoch first, so that one makes room when both are in use.
    std::optional<Epoch>& slot = (_epochs[0] && !_epochs[1]) ? _epochs[1] : _epochs[0];
    if (slot) {
        if (!GPSTime::towAdvances(tow, slot->tow)) {
            return nullptr;
        }
        _finish(slot, context);
    }
    Epoch& started = slot.emplace();
    started.tow = tow;
    started.receipt = now;
    return &started;
}

void EpochAssembler::expire(GPSDecodeContext& context)
{
    const uint64_t now = context.nowUs();
    _orderOldestFirst();
    for (auto& epoch : _epochs) {
        if (epoch && now >= epoch->receipt && std::chrono::microseconds(now - epoch->receipt) >= MAX_AGE) {
            _finish(epoch, context);
        }
    }
}

void EpochAssembler::end(uint32_t tow, GPSDecodeContext& context)
{
    _orderOldestFirst();
    for (auto& epoch : _epochs) {
        if (epoch && (epoch->tow == tow || GPSTime::towAdvances(tow, epoch->tow))) {
            _finish(epoch, context);
        }
    }
}

void EpochAssembler::_orderOldestFirst()
{
    std::optional<Epoch>& first = _epochs[0];
    std::optional<Epoch>& second = _epochs[1];
    if (first && second && GPSTime::towAdvances(first->tow, second->tow)) {
        std::swap(first, second);
    }
}

void EpochAssembler::_finish(std::optional<Epoch>& epoch, GPSDecodeContext& context)
{
    if (!epoch) {
        return;
    }
    if (epoch->hasPvt && (!_lastPublished || GPSTime::towAdvances(epoch->tow, *_lastPublished))) {
        epoch->position.navigation.timestampUs = epoch->receipt;
        context.publishPosition(epoch->position);
    }
    if (!_lastPublished || GPSTime::towAdvances(epoch->tow, *_lastPublished)) {
        _lastPublished = epoch->tow;
        _lastPublishedReceipt = epoch->receipt;
    }
    epoch.reset();
}

}  // namespace UBX
