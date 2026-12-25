#include "UnitsSettings.h"

#include <QtCore/QLocale>

DECLARE_SETTINGGROUP(Units, "Units") {}

const UnitsSettings::SystemOfUnits& UnitsSettings::_systemOfUnits(bool metric)
{
    static constexpr SystemOfUnits metricUnits{
        HorizontalDistanceUnitsMeters, VerticalDistanceUnitsMeters, AreaUnitsSquareMeters, SpeedUnitsMetersPerSecond, TemperatureUnitsCelsius, WeightUnitsGrams,
    };
    static constexpr SystemOfUnits imperialUSUnits{
        HorizontalDistanceUnitsFeet, VerticalDistanceUnitsFeet, AreaUnitsAcres, SpeedUnitsMilesPerHour, TemperatureUnitsFarenheit, WeightUnitsOz,
    };
    // UK locales use the imperial system but weigh in metric units
    static constexpr SystemOfUnits imperialUKUnits{
        HorizontalDistanceUnitsFeet, VerticalDistanceUnitsFeet, AreaUnitsAcres, SpeedUnitsMilesPerHour, TemperatureUnitsFarenheit, WeightUnitsGrams,
    };

    if (metric) {
        return metricUnits;
    }
    return (QLocale::system().measurementSystem() == QLocale::ImperialUKSystem) ? imperialUKUnits : imperialUSUnits;
}

const UnitsSettings::SystemOfUnits& UnitsSettings::_localeSystemOfUnits()
{
    return _systemOfUnits(QLocale::system().measurementSystem() == QLocale::MetricSystem);
}

void UnitsSettings::setSystemOfUnits(bool metric)
{
    const SystemOfUnits& units = _systemOfUnits(metric);
    const auto setUnit = [](Fact* fact, uint32_t value) {
        const SettingsFact* const settingsFact = qobject_cast<const SettingsFact*>(fact);
        if (settingsFact && settingsFact->userVisible()) {
            fact->setRawValue(QVariant::fromValue(value));
        }
    };

    setUnit(horizontalDistanceUnits(), units.horizontalDistance);
    setUnit(verticalDistanceUnits(), units.verticalDistance);
    setUnit(areaUnits(), units.area);
    setUnit(speedUnits(), units.speed);
    setUnit(temperatureUnits(), units.temperature);
    setUnit(weightUnits(), units.weight);
}

DECLARE_SETTINGSFACT_NO_FUNC(UnitsSettings, horizontalDistanceUnits)
{
    if (!_horizontalDistanceUnitsFact) {
        // Distance/Area/Speed units settings can't be loaded from json since it creates an infinite loop of meta data loading.
        QStringList enumStrings;
        QVariantList enumValues;
        enumStrings << UnitsSettings::tr("Feet") << UnitsSettings::tr("Meters");
        enumValues << QVariant::fromValue(static_cast<uint32_t>(HorizontalDistanceUnitsFeet)) << QVariant::fromValue(static_cast<uint32_t>(HorizontalDistanceUnitsMeters));
        FactMetaData* metaData = new FactMetaData(FactMetaData::valueTypeUint32, this);
        metaData->setName(horizontalDistanceUnitsName);
        metaData->setLabel(UnitsSettings::tr("Horizontal Distance"));
        metaData->setShortDescription(UnitsSettings::tr("Display unit for horizontal distances and ranges."));
        metaData->setEnumInfo(enumStrings, enumValues);

        metaData->setRawDefaultValue(_localeSystemOfUnits().horizontalDistance);
        _horizontalDistanceUnitsFact = new SettingsFact(_settingsGroup, metaData, this);
    }
    return _horizontalDistanceUnitsFact;
}

DECLARE_SETTINGSFACT_NO_FUNC(UnitsSettings, verticalDistanceUnits)
{
    if (!_verticalDistanceUnitsFact) {
        // Distance/Area/Speed units settings can't be loaded from json since it creates an infinite loop of meta data loading.
        QStringList enumStrings;
        QVariantList enumValues;
        enumStrings << UnitsSettings::tr("Feet") << UnitsSettings::tr("Meters");
        enumValues << QVariant::fromValue(static_cast<uint32_t>(VerticalDistanceUnitsFeet)) << QVariant::fromValue(static_cast<uint32_t>(VerticalDistanceUnitsMeters));
        FactMetaData* metaData = new FactMetaData(FactMetaData::valueTypeUint32, this);
        metaData->setName(verticalDistanceUnitsName);
        metaData->setLabel(UnitsSettings::tr("Vertical Distance"));
        metaData->setShortDescription(UnitsSettings::tr("Display unit for altitudes and vertical heights."));
        metaData->setEnumInfo(enumStrings, enumValues);
        metaData->setRawDefaultValue(_localeSystemOfUnits().verticalDistance);
        _verticalDistanceUnitsFact = new SettingsFact(_settingsGroup, metaData, this);
    }
    return _verticalDistanceUnitsFact;
}

DECLARE_SETTINGSFACT_NO_FUNC(UnitsSettings, areaUnits)
{
    if (!_areaUnitsFact) {
        // Distance/Area/Speed units settings can't be loaded from json since it creates an infinite loop of meta data loading.
        QStringList enumStrings;
        QVariantList enumValues;
        enumStrings << UnitsSettings::tr("SquareFeet") << UnitsSettings::tr("SquareMeters") << UnitsSettings::tr("SquareKilometers") << UnitsSettings::tr("Hectares")
                    << UnitsSettings::tr("Acres") << UnitsSettings::tr("SquareMiles");
        enumValues << QVariant::fromValue(static_cast<uint32_t>(AreaUnitsSquareFeet)) << QVariant::fromValue(static_cast<uint32_t>(AreaUnitsSquareMeters))
                   << QVariant::fromValue(static_cast<uint32_t>(AreaUnitsSquareKilometers)) << QVariant::fromValue(static_cast<uint32_t>(AreaUnitsHectares))
                   << QVariant::fromValue(static_cast<uint32_t>(AreaUnitsAcres)) << QVariant::fromValue(static_cast<uint32_t>(AreaUnitsSquareMiles));
        FactMetaData* metaData = new FactMetaData(FactMetaData::valueTypeUint32, this);
        metaData->setName(areaUnitsName);
        metaData->setLabel(UnitsSettings::tr("Area"));
        metaData->setShortDescription(UnitsSettings::tr("Display unit for area measurements."));
        metaData->setEnumInfo(enumStrings, enumValues);

        metaData->setRawDefaultValue(_localeSystemOfUnits().area);
        _areaUnitsFact = new SettingsFact(_settingsGroup, metaData, this);
    }
    return _areaUnitsFact;
}

DECLARE_SETTINGSFACT_NO_FUNC(UnitsSettings, speedUnits)
{
    if (!_speedUnitsFact) {
        // Distance/Area/Speed units settings can't be loaded from json since it creates an infinite loop of meta data loading.
        QStringList enumStrings;
        QVariantList enumValues;
        enumStrings << "Feet/second" << "Meters/second" << "Miles/hour" << "Kilometers/hour" << UnitsSettings::tr("Knots");
        enumValues << QVariant::fromValue(static_cast<uint32_t>(SpeedUnitsFeetPerSecond)) << QVariant::fromValue(static_cast<uint32_t>(SpeedUnitsMetersPerSecond))
                   << QVariant::fromValue(static_cast<uint32_t>(SpeedUnitsMilesPerHour)) << QVariant::fromValue(static_cast<uint32_t>(SpeedUnitsKilometersPerHour))
                   << QVariant::fromValue(static_cast<uint32_t>(SpeedUnitsKnots));
        FactMetaData* metaData = new FactMetaData(FactMetaData::valueTypeUint32, this);
        metaData->setName(speedUnitsName);
        metaData->setLabel(UnitsSettings::tr("Speed"));
        metaData->setShortDescription(UnitsSettings::tr("Display unit for speed and velocity values."));
        metaData->setEnumInfo(enumStrings, enumValues);

        metaData->setRawDefaultValue(_localeSystemOfUnits().speed);
        _speedUnitsFact = new SettingsFact(_settingsGroup, metaData, this);
    }
    return _speedUnitsFact;
}

DECLARE_SETTINGSFACT_NO_FUNC(UnitsSettings, temperatureUnits)
{
    if (!_temperatureUnitsFact) {
        // Units settings can't be loaded from json since it creates an infinite loop of meta data loading.
        QStringList enumStrings;
        QVariantList enumValues;
        enumStrings << UnitsSettings::tr("Celsius") << UnitsSettings::tr("Fahrenheit");
        enumValues << QVariant::fromValue(static_cast<uint32_t>(TemperatureUnitsCelsius)) << QVariant::fromValue(static_cast<uint32_t>(TemperatureUnitsFarenheit));
        FactMetaData* metaData = new FactMetaData(FactMetaData::valueTypeUint32, this);
        metaData->setName(temperatureUnitsName);
        metaData->setLabel(UnitsSettings::tr("Temperature"));
        metaData->setShortDescription(UnitsSettings::tr("Display unit for temperature readings."));
        metaData->setEnumInfo(enumStrings, enumValues);

        metaData->setRawDefaultValue(_localeSystemOfUnits().temperature);
        _temperatureUnitsFact = new SettingsFact(_settingsGroup, metaData, this);
    }
    return _temperatureUnitsFact;
}

DECLARE_SETTINGSFACT_NO_FUNC(UnitsSettings, weightUnits)
{
    if (!_weightUnitsFact) {
        // Units settings can't be loaded from json since it creates an infinite loop of meta data loading.
        QStringList enumStrings;
        QVariantList enumValues;
        enumStrings << UnitsSettings::tr("Grams") << UnitsSettings::tr("Kilograms") << UnitsSettings::tr("Ounces") << UnitsSettings::tr("Pounds");
        enumValues << QVariant::fromValue(static_cast<uint32_t>(WeightUnitsGrams)) << QVariant::fromValue(static_cast<uint32_t>(WeightUnitsKg))
                   << QVariant::fromValue(static_cast<uint32_t>(WeightUnitsOz)) << QVariant::fromValue(static_cast<uint32_t>(WeightUnitsLbs));
        FactMetaData* metaData = new FactMetaData(FactMetaData::valueTypeUint32, this);
        metaData->setName(weightUnitsName);
        metaData->setLabel(UnitsSettings::tr("Weight"));
        metaData->setShortDescription(UnitsSettings::tr("Weight"));
        metaData->setEnumInfo(enumStrings, enumValues);
        metaData->setRawDefaultValue(_localeSystemOfUnits().weight);
        _weightUnitsFact = new SettingsFact(_settingsGroup, metaData, this);
    }
    return _weightUnitsFact;
}

DECLARE_SETTINGSFACT_NO_FUNC(UnitsSettings, coordinateFormat)
{
    if (!_coordinateFormatFact) {
        // Units settings can't be loaded from json since it creates an infinite loop of meta data loading.
        QStringList enumStrings;
        QVariantList enumValues;
        enumStrings << UnitsSettings::tr("Decimal Degrees") << UnitsSettings::tr("Degrees Minutes Seconds") << UnitsSettings::tr("UTM") << UnitsSettings::tr("MGRS");
        enumValues << QVariant::fromValue(static_cast<uint32_t>(CoordinateFormatDecimal)) << QVariant::fromValue(static_cast<uint32_t>(CoordinateFormatDMS))
                   << QVariant::fromValue(static_cast<uint32_t>(CoordinateFormatUTM)) << QVariant::fromValue(static_cast<uint32_t>(CoordinateFormatMGRS));
        FactMetaData* metaData = new FactMetaData(FactMetaData::valueTypeUint32, this);
        metaData->setName(coordinateFormatName);
        metaData->setLabel(UnitsSettings::tr("Coordinates"));
        metaData->setShortDescription(UnitsSettings::tr("Default format for entering and displaying coordinates."));
        metaData->setEnumInfo(enumStrings, enumValues);
        metaData->setRawDefaultValue(CoordinateFormatDecimal);
        _coordinateFormatFact = new SettingsFact(_settingsGroup, metaData, this);
    }
    return _coordinateFormatFact;
}
