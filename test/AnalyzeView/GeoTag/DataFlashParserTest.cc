#include "DataFlashParserTest.h"

#include "DataFlashParser.h"
#include "DataFlashTestGenerator.h"
#include "FileFixtures.h"
#include "GeoTagData.h"

namespace {

/// Writes a log with generated camera events to @a path and returns its content
QByteArray generateTestDataFlash(const QString& path, int numEvents)
{
    return DataFlashTestGenerator::generateDataFlashLog(path, DataFlashTestGenerator::generateSampleEvents(numEvents)) ? TestFixtures::readFile(path) : QByteArray();
}

}  // namespace

void DataFlashParserTest::_getTagsFromLogTest()
{
    const QByteArray logBuffer = generateTestDataFlash(tempFilePath(QStringLiteral("log.bin")), 20);
    QVERIFY(!logBuffer.isEmpty());

    QList<GeoTagData> cameraFeedback;
    QString errorMessage;
    QVERIFY(DataFlashParser::getTagsFromLog(logBuffer, cameraFeedback, errorMessage));
    QVERIFY(errorMessage.isEmpty());
    QVERIFY(!cameraFeedback.isEmpty());

    const GeoTagData firstCameraFeedback = cameraFeedback.constFirst();
    QCOMPARE(firstCameraFeedback.imageSequence, 0u);
}

void DataFlashParserTest::_getTagsFromLogEmptyTest()
{
    const QByteArray emptyBuffer;
    QList<GeoTagData> cameraFeedback;
    QString errorMessage;

    QVERIFY(!DataFlashParser::getTagsFromLog(emptyBuffer, cameraFeedback, errorMessage));
    QVERIFY(!errorMessage.isEmpty());
    QVERIFY(cameraFeedback.isEmpty());
}

void DataFlashParserTest::_getTagsFromLogInvalidTest()
{
    const QByteArray invalidBuffer("This is not a valid DataFlash file");
    QList<GeoTagData> cameraFeedback;
    QString errorMessage;

    QVERIFY(!DataFlashParser::getTagsFromLog(invalidBuffer, cameraFeedback, errorMessage));
    QVERIFY(!errorMessage.isEmpty());
    QVERIFY(cameraFeedback.isEmpty());
}

void DataFlashParserTest::_getTagsFromLogTruncatedValueTest()
{
    QByteArray format(86, '\0');
    format[0] = 100;
    format[1] = 4;  // Header plus one payload byte cannot hold the declared double.
    format.replace(2, 3, "CAM");
    format.replace(6, 1, "d");
    format.replace(22, 3, "Lat");
    const QByteArray logBuffer = QByteArray::fromHex("a39580") + format + QByteArray::fromHex("a3956400");
    QList<GeoTagData> cameraFeedback;
    QString errorMessage;
    expectLogMessage("Utilities.APMDataFlashUtility", QtWarningMsg, QRegularExpression(QStringLiteral("^Missing or truncated DataFlash value for format:")));
    QVERIFY(!DataFlashParser::getTagsFromLog(logBuffer, cameraFeedback, errorMessage));
    verifyExpectedLogMessage();
    QVERIFY(cameraFeedback.isEmpty());
    QVERIFY(!errorMessage.isEmpty());
}

void DataFlashParserTest::_parseGeoTagDataFieldsTest()
{
    const QByteArray logBuffer = generateTestDataFlash(tempFilePath(QStringLiteral("log.bin")), 20);
    QVERIFY(!logBuffer.isEmpty());

    QList<GeoTagData> cameraFeedback;
    QString errorMessage;
    QVERIFY(DataFlashParser::getTagsFromLog(logBuffer, cameraFeedback, errorMessage));
    QVERIFY(!cameraFeedback.isEmpty());

    for (const GeoTagData& data : cameraFeedback) {
        QVERIFY(data.timestamp >= 0);

        if (data.captureResult == GeoTagData::CaptureResult::Success) {
            QVERIFY(data.coordinate.isValid());
            QVERIFY(data.coordinate.latitude() >= -90 && data.coordinate.latitude() <= 90);
            QVERIFY(data.coordinate.longitude() >= -180 && data.coordinate.longitude() <= 180);
        }

        const float quatLength = data.attitude.length();
        if (quatLength > 0) {
            QVERIFY(qAbs(quatLength - 1.0f) < 0.01f);
        }
    }
}

void DataFlashParserTest::_generatedDataFlashTest()
{
    const int numEvents = 20;
    const auto events = DataFlashTestGenerator::generateSampleEvents(numEvents);
    QCOMPARE(events.size(), numEvents);

    const QString tempPath = tempFilePath(QStringLiteral("generated.bin"));

    QVERIFY(DataFlashTestGenerator::generateDataFlashLog(tempPath, events));

    QFile file(tempPath);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray logBuffer = file.readAll();
    file.close();
    QVERIFY(!logBuffer.isEmpty());

    QList<GeoTagData> cameraFeedback;
    QString errorMessage;
    QVERIFY(DataFlashParser::getTagsFromLog(logBuffer, cameraFeedback, errorMessage));
    QCOMPARE(cameraFeedback.size(), numEvents);

    int validCount = 0;
    for (const GeoTagData& data : cameraFeedback) {
        QVERIFY(data.coordinate.isValid());
        QCOMPARE(data.captureResult, GeoTagData::CaptureResult::Success);
        QVERIFY(data.isValid());
        validCount++;
    }
    QCOMPARE(validCount, numEvents);

    for (int i = 0; i < numEvents; ++i) {
        const GeoTagData& parsed = cameraFeedback[i];
        const auto& original = events[i];

        QVERIFY(qAbs(parsed.coordinate.latitude() - original.coordinate.latitude()) < 0.0001);
        QVERIFY(qAbs(parsed.coordinate.longitude() - original.coordinate.longitude()) < 0.0001);
        QCOMPARE(parsed.imageSequence, original.seq);
    }
}

void DataFlashParserTest::_benchmarkGetTagsFromLog()
{
    const QByteArray logBuffer = generateTestDataFlash(tempFilePath(QStringLiteral("log.bin")), 50);
    QVERIFY(!logBuffer.isEmpty());

    QList<GeoTagData> cameraFeedback;
    QString errorMessage;

    QBENCHMARK
    {
        cameraFeedback.clear();
        errorMessage.clear();
        (void) DataFlashParser::getTagsFromLog(logBuffer, cameraFeedback, errorMessage);
    }

    QVERIFY(!cameraFeedback.isEmpty());
}

UT_REGISTER_TEST_LIGHTWEIGHT(DataFlashParserTest)
