#include "QmlUnitsConversionTest.h"

#include <QtTest/QSignalSpy>

#include "FactMetaData.h"
#include "QmlUnitsConversion.h"
#include "RAIIFixtures.h"
#include "SettingsManager.h"
#include "UnitsSettings.h"

void QmlUnitsConversionTest::_unitsChangedSignal_test()
{
    Fact* const horizontalUnitsFact = SettingsManager::instance()->unitsSettings()->horizontalDistanceUnits();
    TestFixtures::SettingsFixture saved;
    saved.setFactValue(horizontalUnitsFact, UnitsSettings::HorizontalDistanceUnitsMeters);

    QmlUnitsConversion unitsConversion;
    QCOMPARE(unitsConversion.appSettingsHorizontalDistanceUnitsString(), QStringLiteral("m"));

    QSignalSpy unitsChangedSpy(&unitsConversion, &QmlUnitsConversion::unitsChanged);
    QVERIFY(unitsChangedSpy.isValid());

    horizontalUnitsFact->setRawValue(UnitsSettings::HorizontalDistanceUnitsFeet);

    QCOMPARE(unitsChangedSpy.count(), 1);
    QCOMPARE(unitsConversion.appSettingsHorizontalDistanceUnitsString(), QStringLiteral("ft"));
}

UT_REGISTER_TEST(QmlUnitsConversionTest, TestLabel::Unit)
