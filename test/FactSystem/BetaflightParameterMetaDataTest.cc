#include "BetaflightParameterMetaDataTest.h"

#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>

#include "BetaflightParameterMetaData.h"
#include "ParameterMetaDataTestHelper.h"

using namespace Qt::StringLiterals;

UT_REGISTER_TEST(BetaflightParameterMetaDataTest, TestLabel::Unit)

namespace {

BetaflightParameterMetaData* loadBetaflightMetaData(const QJsonArray& params)
{
    QJsonObject root;
    root[u"version"_s] = 1;
    root[u"parameters"_s] = params;
    return loadMetaDataFromJson<BetaflightParameterMetaData>(QJsonDocument(root).toJson(QJsonDocument::Compact),
                                                             nullptr);
}

}  // namespace

void BetaflightParameterMetaDataTest::_parseParameter()
{
    const QJsonObject param{
        {u"name"_s, u"GCS_FS_ACTION"_s},
        {u"type"_s, u"Uint8"_s},
        {u"shortDesc"_s, u"GCS failsafe action"_s},
        {u"default"_s, 0},
        {u"values"_s, QJsonArray{QJsonObject{{u"value"_s, 0}, {u"description"_s, u"OFF"_s}},
                                 QJsonObject{{u"value"_s, 1}, {u"description"_s, u"AUTO-LAND"_s}}}},
    };
    QScopedPointer<BetaflightParameterMetaData> meta(loadBetaflightMetaData({param}));
    QVERIFY(meta);

    FactMetaData* const fact = meta->getMetaDataForFact(u"GCS_FS_ACTION"_s, FactMetaData::valueTypeUint8);
    QVERIFY(fact);
    QCOMPARE(fact->name(), u"GCS_FS_ACTION"_s);
    QCOMPARE(fact->shortDescription(), u"GCS failsafe action"_s);
    QCOMPARE(fact->enumStrings(), QStringList({u"OFF"_s, u"AUTO-LAND"_s}));
}

void BetaflightParameterMetaDataTest::_skipMissingNameOrType()
{
    const QJsonArray params{
        QJsonObject{{u"type"_s, u"Uint8"_s}},
        QJsonObject{{u"name"_s, u"NO_TYPE"_s}},
        QJsonObject{{u"name"_s, u"AP_LAND_RATE"_s}, {u"type"_s, u"Uint8"_s}},
    };
    QScopedPointer<BetaflightParameterMetaData> meta(loadBetaflightMetaData(params));
    QVERIFY(meta);

    FactMetaData* const good = meta->getMetaDataForFact(u"AP_LAND_RATE"_s, FactMetaData::valueTypeUint8);
    QVERIFY(good);
    QCOMPARE(good->name(), u"AP_LAND_RATE"_s);

    expectLogMessage("FactSystem.FactMetaData", QtWarningMsg, QRegularExpression(u"required keys are missing"_s));
    expectLogMessage("FirmwarePlugin.BetaflightParameterMetaData", QtWarningMsg,
                     QRegularExpression(u"Skipping invalid parameter metadata: \"NO_TYPE\""_s));
    FactMetaData* const noType = meta->getMetaDataForFact(u"NO_TYPE"_s, FactMetaData::valueTypeUint8);
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
    QVERIFY(noType);
    QVERIFY(noType->name().isEmpty());
}

void BetaflightParameterMetaDataTest::_unknownParameterFallsBack()
{
    QScopedPointer<BetaflightParameterMetaData> meta(
        loadBetaflightMetaData({QJsonObject{{u"name"_s, u"AP_LAND_RATE"_s}, {u"type"_s, u"Uint8"_s}}}));
    QVERIFY(meta);

    FactMetaData* const fact = meta->getMetaDataForFact(u"NOT_A_PARAM"_s, FactMetaData::valueTypeFloat);
    QVERIFY(fact);
    QCOMPARE(fact->type(), FactMetaData::valueTypeFloat);
}

void BetaflightParameterMetaDataTest::_loadBundledMetaData()
{
    const QString file = u":/FirmwarePlugin/Betaflight/BetaflightParameterFactMetaData.json"_s;
    QVERIFY(QFile::exists(file));

    BetaflightParameterMetaData meta;
    meta.loadParameterFactMetaDataFile(file);

    FactMetaData* const landRate = meta.getMetaDataForFact(u"AP_LAND_RATE"_s, FactMetaData::valueTypeUint8);
    QVERIFY(landRate);
    QCOMPARE(landRate->name(), u"AP_LAND_RATE"_s);
    QCOMPARE(landRate->rawUnits(), u"cm/s"_s);

    FactMetaData* const rxLoss = meta.getMetaDataForFact(u"AP_RX_LOSS"_s, FactMetaData::valueTypeUint8);
    QVERIFY(rxLoss);
    QCOMPARE(rxLoss->enumStrings(), QStringList({u"DISABLE"_s, u"CONTINUE"_s, u"LAND"_s}));
}
