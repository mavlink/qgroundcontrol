#include "UnitsSettingsTest.h"

#include <QtCore/QLocale>

#include "SettingsManager.h"
#include "UnitsSettings.h"

UT_REGISTER_TEST(UnitsSettingsTest)

namespace {

QList<Fact*> systemOfUnitsFacts(UnitsSettings* settings)
{
    return {
        settings->horizontalDistanceUnits(), settings->verticalDistanceUnits(), settings->areaUnits(), settings->speedUnits(),
        settings->temperatureUnits(),        settings->weightUnits(),
    };
}

}  // namespace

void UnitsSettingsTest::_setSystemOfUnits_data()
{
    QTest::addColumn<bool>("metric");
    QTest::addColumn<QList<uint>>("expectedUnits");

    // UK locales use the imperial system but weigh in metric units
    const uint imperialWeight = (QLocale::system().measurementSystem() == QLocale::ImperialUKSystem) ? UnitsSettings::WeightUnitsGrams : UnitsSettings::WeightUnitsOz;

    QTest::newRow("metric") << true << QList<uint>{UnitsSettings::HorizontalDistanceUnitsMeters, UnitsSettings::VerticalDistanceUnitsMeters, UnitsSettings::AreaUnitsSquareMeters,
                                                   UnitsSettings::SpeedUnitsMetersPerSecond,     UnitsSettings::TemperatureUnitsCelsius,     UnitsSettings::WeightUnitsGrams};
    QTest::newRow("imperial") << false << QList<uint>{UnitsSettings::HorizontalDistanceUnitsFeet, UnitsSettings::VerticalDistanceUnitsFeet, UnitsSettings::AreaUnitsAcres,
                                                      UnitsSettings::SpeedUnitsMilesPerHour,      UnitsSettings::TemperatureUnitsFarenheit, imperialWeight};
}

void UnitsSettingsTest::_setSystemOfUnits()
{
    QFETCH(bool, metric);
    QFETCH(QList<uint>, expectedUnits);

    UnitsSettings* const settings = SettingsManager::instance()->unitsSettings();
    QVERIFY(settings);

    // Start from the other system so every fact has to change
    settings->setSystemOfUnits(!metric);
    settings->setSystemOfUnits(metric);

    const QList<Fact*> facts = systemOfUnitsFacts(settings);
    QCOMPARE(facts.count(), expectedUnits.count());
    for (qsizetype i = 0; i < facts.count(); i++) {
        QCOMPARE_EQ(facts[i]->rawValue().toUInt(), expectedUnits[i]);
    }
}

// The locale defaults and the first run Metric/Imperial choice must give the same units
void UnitsSettingsTest::_localeDefaultsMatchSystemOfUnits()
{
    UnitsSettings* const settings = SettingsManager::instance()->unitsSettings();
    QVERIFY(settings);

    const QLocale::MeasurementSystem measurementSystem = QLocale::system().measurementSystem();
    settings->setSystemOfUnits(measurementSystem == QLocale::MetricSystem);

    for (Fact* const fact : systemOfUnitsFacts(settings)) {
        QCOMPARE_EQ(fact->rawValue().toUInt(), fact->rawDefaultValue().toUInt());
    }
}
