#include "TerrainClearance.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace {

constexpr double kTouchDistance = 1e-3;
// A leg flown at exactly the minimum over flat ground isn't low because of rounding
constexpr double kMinimumTolerance = 0.05;

class ClearanceEvaluator
{
public:
    explicit ClearanceEvaluator(double minimumClearance)
        : _minimum(minimumClearance - kMinimumTolerance)
    {}

    void addLeg(const TerrainClearance::Leg& leg)
    {
        if (!leg.checked()) {
            return;
        }
        if (leg.samples.count() < 2) {
            _addMissing(leg.begin, leg.end());
            return;
        }
        for (qsizetype i = 1; i < leg.samples.count(); i++) {
            _addSpan(leg, leg.samples[i - 1], leg.samples[i]);
        }
    }

    TerrainClearance::Result result;

private:
    TerrainClearance::Level _levelAt(const TerrainClearance::Leg& leg, double distance, double clearance) const
    {
        const bool ignoreHit = (distance < leg.hitIgnoreBegin) || (distance > (leg.length - leg.hitIgnoreEnd));
        if (leg.checkHits && !ignoreHit && (clearance <= 0)) {
            return TerrainClearance::Level::Hit;
        }
        return (leg.checkMinimum && (clearance < _minimum)) ? TerrainClearance::Level::Low : TerrainClearance::Level::Clear;
    }

    void _addSpan(const TerrainClearance::Leg& leg, const TerrainClearance::Sample& from, const TerrainClearance::Sample& to)
    {
        const double fromClearance = from.clearance();
        const double toClearance = to.clearance();
        if (std::isnan(fromClearance) || std::isnan(toClearance)) {
            _addMissing(leg.begin + from.distance, leg.begin + to.distance);
            return;
        }

        const double length = to.distance - from.distance;
        if (length <= 0) {
            const double lowest = std::min(fromClearance, toClearance);
            _addPart(leg, from.distance, lowest, from.distance, lowest, _levelAt(leg, from.distance, lowest));
            return;
        }

        // The level is the same all along the way between two of these
        const auto fractionOfClearance = [&](double clearance) { return (clearance - fromClearance) / (toClearance - fromClearance); };
        const auto fractionOfDistance = [&](double distance) { return (distance - from.distance) / length; };
        std::array<double, 6> fractions = {
            0, fractionOfClearance(0), fractionOfClearance(_minimum), fractionOfDistance(leg.hitIgnoreBegin), fractionOfDistance(leg.length - leg.hitIgnoreEnd), 1};
        for (double& fraction : fractions) {
            fraction = std::isfinite(fraction) ? std::clamp(fraction, 0.0, 1.0) : 0.0;
        }
        std::sort(fractions.begin(), fractions.end());

        for (size_t i = 1; i < fractions.size(); i++) {
            if (fractions[i] <= fractions[i - 1]) {
                continue;
            }
            const double begin = from.distance + (length * fractions[i - 1]);
            const double end = from.distance + (length * fractions[i]);
            const double beginClearance = std::lerp(fromClearance, toClearance, fractions[i - 1]);
            const double endClearance = std::lerp(fromClearance, toClearance, fractions[i]);
            _addPart(leg, begin, beginClearance, end, endClearance, _levelAt(leg, (begin + end) / 2, (beginClearance + endClearance) / 2));
        }
    }

    void _addPart(const TerrainClearance::Leg& leg, double begin, double beginClearance, double end, double endClearance, TerrainClearance::Level level)
    {
        const double lowest = std::min(beginClearance, endClearance);
        const double lowestDistance = leg.begin + ((endClearance < beginClearance) ? end : begin);
        if (leg.checkMinimum && !(result.lowest <= lowest)) {
            result.lowest = lowest;
            result.lowestDistance = lowestDistance;
        }
        if (level == TerrainClearance::Level::Clear) {
            return;
        }

        const TerrainClearance::Range range{leg.begin + begin, leg.begin + end};
        if (!result.stretches.isEmpty() && (result.stretches.last().level == level) && _touches(result.stretches.last(), range)) {
            result.stretches.last().end = range.end;
        } else {
            result.stretches.append({range, level});
        }

        if (result.places.isEmpty() || !_touches(result.places.last(), range)) {
            result.places.append({range, level, lowest, lowestDistance});
            return;
        }
        TerrainClearance::Place& place = result.places.last();
        place.end = range.end;
        place.level = std::max(place.level, level);
        if (lowest < place.lowest) {
            place.lowest = lowest;
            place.lowestDistance = lowestDistance;
        }
    }

    void _addMissing(double begin, double end)
    {
        if (end <= begin) {
            return;
        }
        if (!result.missing.isEmpty() && _touches(result.missing.last(), {begin, end})) {
            result.missing.last().end = end;
        } else {
            result.missing.append({begin, end});
        }
    }

    static bool _touches(const TerrainClearance::Range& range, const TerrainClearance::Range& next) { return (next.begin - range.end) < kTouchDistance; }

    const double _minimum;
};

}  // namespace

double TerrainClearance::Result::missingDistance() const
{
    double distance = 0;
    for (const Range& range : missing) {
        distance += range.end - range.begin;
    }
    return distance;
}

TerrainClearance::Result TerrainClearance::evaluate(const QList<Leg>& legs, double minimumClearance)
{
    ClearanceEvaluator evaluator(minimumClearance);
    for (const Leg& leg : legs) {
        evaluator.addLeg(leg);
    }
    return evaluator.result;
}

double TerrainClearance::scaleTop(double minimumClearance, double lowestClearance, double highestClearance)
{
    constexpr double kMinimums = 4;
    // A small minimum, or none, must not cut off everything but the ground
    constexpr double kSmallestCutOff = 80;
    constexpr double kRoom = 1.25;
    const double cutOff = std::fmax(std::fmax(minimumClearance * kMinimums, kSmallestCutOff), lowestClearance * kRoom);
    const double needed = std::fmax(minimumClearance, highestClearance) * kRoom;
    return std::fmax(std::fmin(cutOff, needed), 1.0);
}
