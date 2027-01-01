#pragma once

#include <QtCore/QList>
#include <QtCore/QtNumeric>

/// How close a flight path gets to the ground, and where. Distances and heights are in meters.
namespace TerrainClearance {

enum class Level
{
    Clear,
    Low,  ///< under the minimum clearance
    Hit,  ///< at or below the ground
};

/// Flown altitude and terrain height (AMSL) at one point of a leg, NaN while unknown
struct Sample
{
    double distance = 0;  ///< along the leg
    double flightAlt = qQNaN();
    double terrainAlt = qQNaN();

    double clearance() const { return flightAlt - terrainAlt; }
};

/// Takeoff and landing legs may touch the ground this close to the end they have there
inline constexpr double kHitIgnoreMeters = 10;

struct Leg
{
    double begin = 0;  ///< distance into the mission
    double length = 0;
    bool checkMinimum = true;
    bool checkHits = true;
    double hitIgnoreBegin = 0;   ///< a hit within this distance of the leg's begin doesn't count
    double hitIgnoreEnd = 0;     ///< a hit within this distance of the leg's end doesn't count
    QList<Sample> samples = {};  ///< covers the leg from its begin to its end; both ends of a leg straight up or down are at 0

    double end() const { return begin + length; }

    bool checked() const { return checkMinimum || checkHits; }
};

/// Part of the mission, in distance into it
struct Range
{
    double begin = 0;
    double end = 0;
};

struct Stretch : Range
{
    Level level = Level::Clear;
};

/// Stretches which touch, taken together: a hit if any of them is
struct Place : Range
{
    Level level = Level::Clear;
    double lowest = qQNaN();  ///< negative below the ground
    double lowestDistance = 0;
};

struct Result
{
    QList<Stretch> stretches;  ///< the low and hit ones, in mission order
    QList<Place> places;       ///< in mission order
    QList<Range> missing;      ///< where the clearance is unknown, on the legs which are checked
    double lowest = qQNaN();   ///< on the legs checked against the minimum
    double lowestDistance = 0;

    double missingDistance() const;
};

/// @param legs in mission order, each beginning where the one before it ends
[[nodiscard]] Result evaluate(const QList<Leg>& legs, double minimumClearance);

/// Top of a scale for clearances: high stretches are cut off, so that they don't flatten the low ones
[[nodiscard]] double scaleTop(double minimumClearance, double lowestClearance, double highestClearance);

}  // namespace TerrainClearance
