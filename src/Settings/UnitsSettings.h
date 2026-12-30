#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include "SettingsGroup.h"

class UnitsSettings : public SettingsGroup
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("")
public:
    UnitsSettings(QObject* parent = nullptr);

    enum HorizontalDistanceUnits
    {
        HorizontalDistanceUnitsFeet = 0,
        HorizontalDistanceUnitsMeters
    };

    enum VerticalDistanceUnits
    {
        VerticalDistanceUnitsFeet = 0,
        VerticalDistanceUnitsMeters
    };

    enum AreaUnits
    {
        AreaUnitsSquareFeet = 0,
        AreaUnitsSquareMeters,
        AreaUnitsSquareKilometers,
        AreaUnitsHectares,
        AreaUnitsAcres,
        AreaUnitsSquareMiles,
    };

    enum SpeedUnits
    {
        SpeedUnitsFeetPerSecond = 0,
        SpeedUnitsMetersPerSecond,
        SpeedUnitsMilesPerHour,
        SpeedUnitsKilometersPerHour,
        SpeedUnitsKnots,
    };

    enum TemperatureUnits
    {
        TemperatureUnitsCelsius = 0,
        TemperatureUnitsFarenheit,
    };

    enum WeightUnits
    {
        WeightUnitsGrams = 0,
        WeightUnitsKg,
        WeightUnitsOz,
        WeightUnitsLbs
    };

    enum CoordinateFormat
    {
        CoordinateFormatDecimal = 0,
        CoordinateFormatDMS,
        CoordinateFormatUTM,
        CoordinateFormatMGRS
    };

    Q_ENUM(HorizontalDistanceUnits)
    Q_ENUM(VerticalDistanceUnits)
    Q_ENUM(AreaUnits)
    Q_ENUM(SpeedUnits)
    Q_ENUM(TemperatureUnits)
    Q_ENUM(WeightUnits)
    Q_ENUM(CoordinateFormat)

    DEFINE_SETTING_NAME_GROUP()

    DEFINE_SETTINGFACT(horizontalDistanceUnits)
    DEFINE_SETTINGFACT(verticalDistanceUnits)
    DEFINE_SETTINGFACT(areaUnits)
    DEFINE_SETTINGFACT(speedUnits)
    DEFINE_SETTINGFACT(temperatureUnits)
    DEFINE_SETTINGFACT(weightUnits)
    DEFINE_SETTINGFACT(coordinateFormat)

    /// Sets every user visible unit setting to the metric or imperial system. Imperial follows the locale, so UK locales keep metric weights.
    Q_INVOKABLE void setSystemOfUnits(bool metric);
    FactMetaData::UnitTranslation unitTranslation(const QString& rawUnits);

private:
    struct SystemOfUnits
    {
        HorizontalDistanceUnits horizontalDistance;
        VerticalDistanceUnits verticalDistance;
        AreaUnits area;
        SpeedUnits speed;
        TemperatureUnits temperature;
        WeightUnits weight;
    };

    static const SystemOfUnits& _systemOfUnits(bool metric);
    static const SystemOfUnits& _localeSystemOfUnits();
};
