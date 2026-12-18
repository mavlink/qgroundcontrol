#include "FactTest.h"

#include <cstdlib>

#include <QtCore/QScopeGuard>
#include <QtTest/QSignalSpy>

#include "Fact.h"
#include "FactMetaData.h"
#include "SettingsManager.h"
#include "UnitsSettings.h"

void FactTest::_constructWithTypeAndName_test()
{
    Fact fact(0, "TestParam", FactMetaData::valueTypeInt32);

    QCOMPARE(fact.name(), QStringLiteral("TestParam"));
    QCOMPARE(fact.componentId(), 0);
    QCOMPARE(fact.type(), FactMetaData::valueTypeInt32);
}

void FactTest::_bareBoolConstructorInitialValueType_test()
{
    Fact fact(0, "BoolParam", FactMetaData::valueTypeBool);

    QCOMPARE(fact.rawValue().typeId(), QMetaType::Bool);
    QCOMPARE(fact.rawValue().toBool(), false);

    fact.setRawValue(false);
    QCOMPARE(fact.rawValue().typeId(), QMetaType::Bool);
    QCOMPARE(fact.rawValue().toBool(), false);

    fact.setRawValue(true);
    QCOMPARE(fact.rawValue().typeId(), QMetaType::Bool);
    QCOMPARE(fact.rawValue().toBool(), true);

    fact.setRawValue(false);
    QCOMPARE(fact.rawValue().typeId(), QMetaType::Bool);
    QCOMPARE(fact.rawValue().toBool(), false);
}

void FactTest::_selectedBitmaskStringsBit31_test()
{
    // Bit 31 bitmask values (0x80000000) exceed INT_MAX. The selection logic must
    // compare them unsigned or bit-31 entries never report as selected.
    Fact fact(0, "BitmaskParam", FactMetaData::valueTypeUint32);

    auto* meta = fact.metaData();
    QVERIFY(meta);
    meta->addBitmaskInfo("Bit 0", QVariant(1u << 0));
    meta->addBitmaskInfo("Bit 31", QVariant(1u << 31));

    fact.setRawValue(QVariant((1u << 0) | (1u << 31)));
    QCOMPARE(fact.selectedBitmaskStrings(), (QStringList{"Bit 0", "Bit 31"}));
}

void FactTest::_labelFallback_test()
{
    Fact fact(0, "FallbackParam", FactMetaData::valueTypeInt32);

    auto* meta = fact.metaData();
    QVERIFY(meta);

    // No label, no short description -> falls back to name
    QCOMPARE(fact.label(), QStringLiteral("FallbackParam"));

    // No label, short description set -> falls back to short description
    meta->setShortDescription("Short desc");
    QCOMPARE(fact.label(), QStringLiteral("Short desc"));

    // Label set -> returned as-is
    meta->setLabel("The Label");
    QCOMPARE(fact.label(), QStringLiteral("The Label"));
}

void FactTest::_setRawValueInt_test()
{
    Fact fact(0, "IntParam", FactMetaData::valueTypeInt32);

    fact.setRawValue(QVariant(42));
    QCOMPARE(fact.rawValue().toInt(), 42);

    fact.setRawValue(QVariant(-10));
    QCOMPARE(fact.rawValue().toInt(), -10);
}

void FactTest::_setRawValueDouble_test()
{
    Fact fact(0, "DblParam", FactMetaData::valueTypeDouble);

    fact.setRawValue(QVariant(3.14));
    QCOMPARE(fact.rawValue().toDouble(), 3.14);
}

void FactTest::_setRawValueString_test()
{
    Fact fact(0, "StrParam", FactMetaData::valueTypeString);

    fact.setRawValue(QVariant("hello"));
    QCOMPARE(fact.rawValue().toString(), QStringLiteral("hello"));
}

void FactTest::_setCookedValueWithTranslator_test()
{
    Fact fact(0, "RadParam", FactMetaData::valueTypeDouble);

    auto* meta = fact.metaData();
    QVERIFY(meta);
    meta->setRawUnits("radians");

    // Cooked units should now be "deg"
    QCOMPARE(fact.cookedUnits(), QStringLiteral("deg"));

    // Setting cooked value of 180 degrees -> raw value should be PI
    fact.setCookedValue(QVariant(180.0));
    QCOMPARE_FUZZY(fact.rawValue().toDouble(), M_PI, 1e-5);
    QCOMPARE_FUZZY(fact.cookedValue().toDouble(), 180.0, 1e-5);
}

void FactTest::_areaUnitsHectaresRoundTrip_test()
{
    Fact* const areaUnitsFact = SettingsManager::instance()->unitsSettings()->areaUnits();
    const QVariant savedUnits = areaUnitsFact->rawValue();
    const auto restoreUnits = qScopeGuard([areaUnitsFact, savedUnits] { areaUnitsFact->setRawValue(savedUnits); });
    areaUnitsFact->setRawValue(UnitsSettings::AreaUnitsHectares);

    constexpr double squareMeters = 25000.0;
    const double hectares = FactMetaData::squareMetersToAppSettingsAreaUnits(squareMeters).toDouble();
    QCOMPARE_FUZZY(hectares, 2.5, 1e-9);
    QCOMPARE_FUZZY(FactMetaData::appSettingsAreaUnitsToSquareMeters(hectares).toDouble(), squareMeters, 1e-9);

    Fact fact(0, "Area", FactMetaData::valueTypeDouble);
    fact.metaData()->setRawUnits("m^2");
    fact.setRawValue(squareMeters);
    QCOMPARE_FUZZY(fact.cookedValue().toDouble(), hectares, 1e-9);

    fact.setCookedValue(fact.cookedValue());
    QCOMPARE_FUZZY(fact.rawValue().toDouble(), squareMeters, 1e-9);
}

void FactTest::_rawToCooked_test()
{
    // Converts an arbitrary raw value through the fact's own translator
    Fact fact(0, "RadParam", FactMetaData::valueTypeDouble);

    auto* meta = fact.metaData();
    QVERIFY(meta);
    meta->setRawUnits("radians");

    QCOMPARE_FUZZY(fact.rawToCooked(QVariant(M_PI)).toDouble(), 180.0, 1e-5);

    // Default identity translator - value passes through unchanged
    Fact plainFact(0, "PlainParam", FactMetaData::valueTypeDouble);
    QCOMPARE(plainFact.rawToCooked(QVariant(42.0)).toDouble(), 42.0);
}

void FactTest::_appSettingsUnitsChanged_test()
{
    Fact* const verticalUnitsFact = SettingsManager::instance()->unitsSettings()->verticalDistanceUnits();
    const QVariant savedUnits = verticalUnitsFact->rawValue();
    const auto restoreUnits = qScopeGuard([verticalUnitsFact, savedUnits] { verticalUnitsFact->setRawValue(savedUnits); });
    verticalUnitsFact->setRawValue(UnitsSettings::VerticalDistanceUnitsMeters);

    Fact fact(0, "Altitude", FactMetaData::valueTypeDouble);
    fact.metaData()->setRawUnits("vertical m");
    fact.metaData()->setRawIncrement(0.1);
    fact.setRawValue(50.0);
    QCOMPARE(fact.cookedUnits(), QStringLiteral("m"));
    QCOMPARE(fact.decimalPlaces(), 1);

    QSignalSpy cookedValuesSpy(&fact, &Fact::cookedValuesChanged);
    QSignalSpy valueSpy(&fact, &Fact::valueChanged);
    QSignalSpy rawValueSpy(&fact, &Fact::rawValueChanged);
    QVERIFY(cookedValuesSpy.isValid());
    QVERIFY(valueSpy.isValid());
    QVERIFY(rawValueSpy.isValid());

    verticalUnitsFact->setRawValue(UnitsSettings::VerticalDistanceUnitsFeet);

    QCOMPARE(fact.cookedUnits(), QStringLiteral("ft"));
    QCOMPARE_FUZZY(fact.cookedValue().toDouble(), 164.042, 1e-3);
    QCOMPARE(fact.decimalPlaces(), 0);
    QCOMPARE(fact.rawValue().toDouble(), 50.0);
    QCOMPARE(cookedValuesSpy.count(), 1);
    QCOMPARE(valueSpy.count(), 1);
    QCOMPARE(rawValueSpy.count(), 0);
}

void FactTest::_validateValid_test()
{
    Fact fact(0, "IntParam", FactMetaData::valueTypeInt32);

    auto* meta = fact.metaData();
    QVERIFY(meta);
    meta->setRawMin(QVariant(0));
    meta->setRawMax(QVariant(100));

    const QString error = fact.validate("50", false);
    QVERIFY(error.isEmpty());
}

void FactTest::_validateInvalid_test()
{
    Fact fact(0, "IntParam", FactMetaData::valueTypeInt32);

    auto* meta = fact.metaData();
    QVERIFY(meta);
    meta->setRawMin(QVariant(0));
    meta->setRawMax(QVariant(100));

    const QString error = fact.validate("200", false);
    QVERIFY(!error.isEmpty());
}

void FactTest::_validateConvertOnly_test()
{
    Fact fact(0, "IntParam", FactMetaData::valueTypeInt32);

    auto* meta = fact.metaData();
    QVERIFY(meta);
    meta->setRawMin(QVariant(0));
    meta->setRawMax(QVariant(100));

    // Out of range but convertOnly=true should pass
    const QString error = fact.validate("200", true);
    QVERIFY(error.isEmpty());
}

void FactTest::_clampOutOfRange_test()
{
    Fact fact(0, "IntParam", FactMetaData::valueTypeInt32);

    auto* meta = fact.metaData();
    QVERIFY(meta);
    meta->setRawMin(QVariant(0));
    meta->setRawMax(QVariant(100));

    QVariant clamped = fact.clamp("200");
    QCOMPARE(clamped.toInt(), 100);

    clamped = fact.clamp("-10");
    QCOMPARE(clamped.toInt(), 0);

    clamped = fact.clamp("50");
    QCOMPARE(clamped.toInt(), 50);
}

void FactTest::_enumOperations_test()
{
    Fact fact(0, "EnumParam", FactMetaData::valueTypeInt32);

    const QStringList strings = {"Off", "Low", "Medium", "High"};
    const QVariantList values = {QVariant(0), QVariant(1), QVariant(2), QVariant(3)};
    fact.setEnumInfo(strings, values);

    QCOMPARE(fact.enumStrings().count(), 4);
    QCOMPARE(fact.enumValues().count(), 4);

    // Set by index
    fact.setEnumIndex(2);
    QCOMPARE(fact.rawValue().toInt(), 2);
    QCOMPARE(fact.enumIndex(), 2);
    QCOMPARE(fact.enumStringValue(), QStringLiteral("Medium"));

    // Set by string
    fact.setEnumStringValue("High");
    QCOMPARE(fact.rawValue().toInt(), 3);
    QCOMPARE(fact.enumIndex(), 3);
}

void FactTest::_enumIndexUnknownValueNoSyncSignal_test()
{
    Fact fact(0, "EnumParam", FactMetaData::valueTypeInt32);

    const QStringList strings = {"Off", "Low", "Medium", "High"};
    const QVariantList values = {QVariant(0), QVariant(1), QVariant(2), QVariant(3)};
    fact.setEnumInfo(strings, values);

    fact.setRawValue(QVariant(42));  // Not in enum list

    QSignalSpy spy(&fact, &Fact::enumsChanged);
    QVERIFY(spy.isValid());

    // Reading enumIndex for an unknown value adds an "Unknown" entry to the enum list.
    // The enumsChanged signal must NOT be emitted synchronously during the read, since
    // that causes QML binding loops for bindings which read both enumStrings and enumStringValue.
    const int index = fact.enumIndex();
    QCOMPARE(index, 4);
    QCOMPARE(fact.enumStrings().count(), 5);
    QCOMPARE(spy.count(), 0);

    // Signal must still arrive once the event loop runs
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 1000);
}

void FactTest::_valueChangedSignal_test()
{
    Fact fact(0, "SigParam", FactMetaData::valueTypeInt32);

    QSignalSpy spy(&fact, &Fact::valueChanged);
    QVERIFY(spy.isValid());

    fact.setRawValue(QVariant(42));
    QCOMPARE(spy.count(), 1);

    fact.setRawValue(QVariant(99));
    QCOMPARE(spy.count(), 2);
}

void FactTest::_rawValueChangedSignal_test()
{
    Fact fact(0, "SigParam", FactMetaData::valueTypeInt32);

    QSignalSpy spy(&fact, &Fact::rawValueChanged);
    QVERIFY(spy.isValid());

    fact.setRawValue(QVariant(42));
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toInt(), 42);
}

void FactTest::_noSignalOnSameValue_test()
{
    Fact fact(0, "SigParam", FactMetaData::valueTypeInt32);

    fact.setRawValue(QVariant(42));

    QSignalSpy spy(&fact, &Fact::valueChanged);
    QVERIFY(spy.isValid());

    // Setting same value should not emit
    fact.setRawValue(QVariant(42));
    QCOMPARE(spy.count(), 0);
}

void FactTest::_typeIsString_test()
{
    Fact stringFact(0, "StrParam", FactMetaData::valueTypeString);
    QVERIFY(stringFact.typeIsString());
    QVERIFY(!stringFact.typeIsBool());

    Fact intFact(0, "IntParam", FactMetaData::valueTypeInt32);
    QVERIFY(!intFact.typeIsString());
}

void FactTest::_typeIsBool_test()
{
    Fact boolFact(0, "BoolParam", FactMetaData::valueTypeBool);
    QVERIFY(boolFact.typeIsBool());
    QVERIFY(!boolFact.typeIsString());
}

void FactTest::_valueEqualsDefault_test()
{
    Fact fact(0, "DefParam", FactMetaData::valueTypeInt32);

    auto* meta = fact.metaData();
    QVERIFY(meta);
    meta->setRawDefaultValue(QVariant(42));

    // Initially raw value is 0, default is 42
    QVERIFY(!fact.valueEqualsDefault());

    fact.setRawValue(QVariant(42));
    QVERIFY(fact.valueEqualsDefault());

    fact.setRawValue(QVariant(99));
    QVERIFY(!fact.valueEqualsDefault());
}

void FactTest::_rawValueStringFullPrecisionFloat_test()
{
    Fact fact(0, "FloatParam", FactMetaData::valueTypeFloat);

    // Integer-valued float: no decimal point noise
    fact.setRawValue(QVariant(1.0f));
    QCOMPARE(fact.rawValueStringFullPrecision(), QStringLiteral("1"));

    // Simple decimal: only significant digits
    fact.setRawValue(QVariant(0.912f));
    const QString s1 = fact.rawValueStringFullPrecision();
    QVERIFY2(s1.length() <= 8, qPrintable(QStringLiteral("Expected short string, got: ") + s1));
    QCOMPARE(std::strtof(s1.toLatin1().constData(), nullptr), 0.912f);

    // Round-trip guarantee: parsed value equals original bits
    fact.setRawValue(QVariant(4.05f));
    const QString s2 = fact.rawValueStringFullPrecision();
    QCOMPARE(std::strtof(s2.toLatin1().constData(), nullptr), 4.05f);

    fact.setRawValue(QVariant(-1.5f));
    QCOMPARE(std::strtof(fact.rawValueStringFullPrecision().toLatin1().constData(), nullptr), -1.5f);

    // Zero
    fact.setRawValue(QVariant(0.0f));
    QCOMPARE(fact.rawValueStringFullPrecision(), QStringLiteral("0"));
}

void FactTest::_rawValueStringFullPrecisionDouble_test()
{
    Fact fact(0, "DblParam", FactMetaData::valueTypeDouble);

    fact.setRawValue(QVariant(1.0));
    QCOMPARE(fact.rawValueStringFullPrecision(), QStringLiteral("1"));

    fact.setRawValue(QVariant(3.14));
    const QString s1 = fact.rawValueStringFullPrecision();
    QCOMPARE(std::strtod(s1.toLatin1().constData(), nullptr), 3.14);

    // Round-trip guarantee
    fact.setRawValue(QVariant(0.0912));
    const QString s2 = fact.rawValueStringFullPrecision();
    QCOMPARE(std::strtod(s2.toLatin1().constData(), nullptr), 0.0912);

    fact.setRawValue(QVariant(0.0));
    QCOMPARE(fact.rawValueStringFullPrecision(), QStringLiteral("0"));
}

UT_REGISTER_TEST(FactTest, TestLabel::Unit)
