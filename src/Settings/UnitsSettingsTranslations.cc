#include "UnitsSettings.h"

namespace {

namespace UnitConstants {

constexpr qreal secondsPerHour = 3600.0;
constexpr qreal knotsToKPH = 1.852;
constexpr qreal milesToMeters = 1609.344;
constexpr qreal feetToMeters = 0.3048;
constexpr qreal inchesToCentimeters = 2.54;
constexpr qreal ouncesToGrams = 28.3495;
constexpr qreal poundsToGrams = 453.592;
constexpr qreal acresToSquareMeters = 4046.86;
constexpr qreal squareMetersToAcres = 0.000247105;
constexpr qreal feetToSquareMeters = 0.0929;
constexpr qreal squareMetersToSquareFeet = 10.7639;
constexpr qreal squareMetersToSquareMiles = 3.86102e-7;
constexpr qreal squareMilesToSquareMeters = 2589988.11;

}  // namespace UnitConstants

QVariant identity(const QVariant& value)
{
    return value;
}

QVariant metersToFeet(const QVariant& meters)
{
    return QVariant((meters.toDouble() * 1.0) / UnitConstants::feetToMeters);
}

QVariant feetToMeters(const QVariant& feet)
{
    return QVariant(feet.toDouble() * UnitConstants::feetToMeters);
}

QVariant squareMetersToSquareKilometers(const QVariant& squareMeters)
{
    return QVariant(squareMeters.toDouble() * 0.000001);
}

QVariant squareKilometersToSquareMeters(const QVariant& squareKilometers)
{
    return QVariant(squareKilometers.toDouble() * 1000000.0);
}

QVariant squareMetersToHectares(const QVariant& squareMeters)
{
    return QVariant(squareMeters.toDouble() * 0.0001);
}

QVariant hectaresToSquareMeters(const QVariant& hectares)
{
    return QVariant(hectares.toDouble() * 10000.0);
}

QVariant squareMetersToSquareFeet(const QVariant& squareMeters)
{
    return QVariant(squareMeters.toDouble() * UnitConstants::squareMetersToSquareFeet);
}

QVariant squareFeetToSquareMeters(const QVariant& squareFeet)
{
    return QVariant(squareFeet.toDouble() * UnitConstants::feetToSquareMeters);
}

QVariant squareMetersToAcres(const QVariant& squareMeters)
{
    return QVariant(squareMeters.toDouble() * UnitConstants::squareMetersToAcres);
}

QVariant acresToSquareMeters(const QVariant& acres)
{
    return QVariant(acres.toDouble() * UnitConstants::acresToSquareMeters);
}

QVariant squareMetersToSquareMiles(const QVariant& squareMeters)
{
    return QVariant(squareMeters.toDouble() * UnitConstants::squareMetersToSquareMiles);
}

QVariant squareMilesToSquareMeters(const QVariant& squareMiles)
{
    return QVariant(squareMiles.toDouble() * UnitConstants::squareMilesToSquareMeters);
}

QVariant metersPerSecondToMilesPerHour(const QVariant& metersPerSecond)
{
    return QVariant(((metersPerSecond.toDouble() * 1.0) / UnitConstants::milesToMeters) * UnitConstants::secondsPerHour);
}

QVariant milesPerHourToMetersPerSecond(const QVariant& milesPerHour)
{
    return QVariant((milesPerHour.toDouble() * UnitConstants::milesToMeters) / UnitConstants::secondsPerHour);
}

QVariant metersPerSecondToKilometersPerHour(const QVariant& metersPerSecond)
{
    return QVariant((metersPerSecond.toDouble() / 1000.0) * UnitConstants::secondsPerHour);
}

QVariant kilometersPerHourToMetersPerSecond(const QVariant& kilometersPerHour)
{
    return QVariant((kilometersPerHour.toDouble() * 1000.0) / UnitConstants::secondsPerHour);
}

QVariant metersPerSecondToKnots(const QVariant& metersPerSecond)
{
    return QVariant((metersPerSecond.toDouble() * UnitConstants::secondsPerHour) / (1000.0 * UnitConstants::knotsToKPH));
}

QVariant knotsToMetersPerSecond(const QVariant& knots)
{
    return QVariant(knots.toDouble() * (1000.0 * UnitConstants::knotsToKPH / UnitConstants::secondsPerHour));
}

QVariant centimetersToInches(const QVariant& centimeters)
{
    return QVariant((centimeters.toDouble() * 1.0) / UnitConstants::inchesToCentimeters);
}

QVariant inchesToCentimeters(const QVariant& inches)
{
    return QVariant(inches.toDouble() * UnitConstants::inchesToCentimeters);
}

QVariant celsiusToFahrenheit(const QVariant& celsius)
{
    return QVariant((celsius.toDouble() * (9.0 / 5.0)) + 32);
}

QVariant fahrenheitToCelsius(const QVariant& fahrenheit)
{
    return QVariant((fahrenheit.toDouble() - 32) * (5.0 / 9.0));
}

QVariant kilogramsToGrams(const QVariant& kg)
{
    return QVariant(kg.toDouble() * 1000);
}

QVariant ouncesToGrams(const QVariant& oz)
{
    return QVariant(oz.toDouble() * UnitConstants::ouncesToGrams);
}

QVariant poundsToGrams(const QVariant& lbs)
{
    return QVariant(lbs.toDouble() * UnitConstants::poundsToGrams);
}

QVariant gramsToKilograms(const QVariant& g)
{
    return QVariant(g.toDouble() / 1000);
}

QVariant gramsToOunces(const QVariant& g)
{
    return QVariant(g.toDouble() / UnitConstants::ouncesToGrams);
}

QVariant gramsToPounds(const QVariant& g)
{
    return QVariant(g.toDouble() / UnitConstants::poundsToGrams);
}

}  // namespace

FactMetaData::UnitTranslation UnitsSettings::unitTranslation(const QString& rawUnits)
{
    struct Conversion
    {
        const char* raw;
        const char* cooked;
        Fact* (UnitsSettings::*preference)();
        uint32_t option;
        FactMetaData::Translator toCooked;
        FactMetaData::Translator toRaw;
    };

    // clang-format off
    static constexpr Conversion conversions[] = {
        { "m",          "m",      &UnitsSettings::horizontalDistanceUnits, HorizontalDistanceUnitsMeters, identity,                           identity },
        { "meter",      "meter",  &UnitsSettings::horizontalDistanceUnits, HorizontalDistanceUnitsMeters, identity,                           identity },
        { "meters",     "meters", &UnitsSettings::horizontalDistanceUnits, HorizontalDistanceUnitsMeters, identity,                           identity },
        { "vertical m", "m",      &UnitsSettings::verticalDistanceUnits,   VerticalDistanceUnitsMeters,   identity,                           identity },
        { "cm/px",      "cm/px",  &UnitsSettings::horizontalDistanceUnits, HorizontalDistanceUnitsMeters, identity,                           identity },
        { "m/s",        "m/s",    &UnitsSettings::speedUnits,              SpeedUnitsMetersPerSecond,     identity,                           identity },
        { "C",          "C",      &UnitsSettings::temperatureUnits,        TemperatureUnitsCelsius,       identity,                           identity },
        { "m^2",        "m^2",    &UnitsSettings::areaUnits,               AreaUnitsSquareMeters,         identity,                           identity },
        { "m",          "ft",     &UnitsSettings::horizontalDistanceUnits, HorizontalDistanceUnitsFeet,   metersToFeet,                       feetToMeters },
        { "meter",      "ft",     &UnitsSettings::horizontalDistanceUnits, HorizontalDistanceUnitsFeet,   metersToFeet,                       feetToMeters },
        { "meters",     "ft",     &UnitsSettings::horizontalDistanceUnits, HorizontalDistanceUnitsFeet,   metersToFeet,                       feetToMeters },
        { "vertical m", "ft",     &UnitsSettings::verticalDistanceUnits,   VerticalDistanceUnitsFeet,     metersToFeet,                       feetToMeters },
        { "cm/px",      "in/px",  &UnitsSettings::horizontalDistanceUnits, HorizontalDistanceUnitsFeet,   centimetersToInches,                inchesToCentimeters },
        { "m^2",        "km^2",   &UnitsSettings::areaUnits,               AreaUnitsSquareKilometers,     squareMetersToSquareKilometers,     squareKilometersToSquareMeters },
        { "m^2",        "ha",     &UnitsSettings::areaUnits,               AreaUnitsHectares,             squareMetersToHectares,             hectaresToSquareMeters },
        { "m^2",        "ft^2",   &UnitsSettings::areaUnits,               AreaUnitsSquareFeet,           squareMetersToSquareFeet,           squareFeetToSquareMeters },
        { "m^2",        "ac",     &UnitsSettings::areaUnits,               AreaUnitsAcres,                squareMetersToAcres,                acresToSquareMeters },
        { "m^2",        "mi^2",   &UnitsSettings::areaUnits,               AreaUnitsSquareMiles,          squareMetersToSquareMiles,          squareMilesToSquareMeters },
        { "m/s",        "ft/s",   &UnitsSettings::speedUnits,              SpeedUnitsFeetPerSecond,       metersToFeet,                       feetToMeters },
        { "m/s",        "mph",    &UnitsSettings::speedUnits,              SpeedUnitsMilesPerHour,        metersPerSecondToMilesPerHour,      milesPerHourToMetersPerSecond },
        { "m/s",        "km/h",   &UnitsSettings::speedUnits,              SpeedUnitsKilometersPerHour,   metersPerSecondToKilometersPerHour, kilometersPerHourToMetersPerSecond },
        { "m/s",        "kn",     &UnitsSettings::speedUnits,              SpeedUnitsKnots,               metersPerSecondToKnots,             knotsToMetersPerSecond },
        { "C",          "F",      &UnitsSettings::temperatureUnits,        TemperatureUnitsFarenheit,     celsiusToFahrenheit,                fahrenheitToCelsius },
        { "g",          "g",      &UnitsSettings::weightUnits,             WeightUnitsGrams,              identity,                           identity },
        { "g",          "kg",     &UnitsSettings::weightUnits,             WeightUnitsKg,                 gramsToKilograms,                   kilogramsToGrams },
        { "g",          "oz",     &UnitsSettings::weightUnits,             WeightUnitsOz,                 gramsToOunces,                      ouncesToGrams },
        { "g",          "lbs",    &UnitsSettings::weightUnits,             WeightUnitsLbs,                gramsToPounds,                      poundsToGrams },
    };
    // clang-format on

    for (const auto& conversion : conversions) {
        if (rawUnits.compare(QLatin1StringView(conversion.raw), Qt::CaseInsensitive) == 0) {
            Fact* const preference = (this->*conversion.preference)();
            if (preference && preference->rawValue().toUInt() == conversion.option) {
                return {preference, QString::fromLatin1(conversion.cooked), conversion.toCooked, conversion.toRaw};
            }
        }
    }
    return {};
}
