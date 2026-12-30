#include "QGCCommandLineParserTest.h"

#include "QGCCommandLineParser.h"

using QGCCommandLineParser::AppMode;
using QGCCommandLineParser::CommandLineParseResult;
using QGCCommandLineParser::Program;

void QGCCommandLineParserTest::_testDefaultResult()
{
    // The result struct is carried across the whole boot sequence, so a
    // drift in defaults would silently change app behaviour. Lock them down.
    CommandLineParseResult result;

    QCOMPARE(result.statusCode, CommandLineParseResult::Status::Ok);
    QVERIFY(!result.systemId.has_value());
    QVERIFY(!result.errorString.has_value());
    QVERIFY(result.helpText.isEmpty());
    QVERIFY(result.versionText.isEmpty());
    QVERIFY(result.positional.isEmpty());
    QVERIFY(result.unknownOptions.isEmpty());

    QCOMPARE(result.clearSettingsOptions, false);
    QCOMPARE(result.clearCache, false);
    QVERIFY(!result.loggingOptions.has_value());
    QCOMPARE(result.logOutput, false);
    QCOMPARE(result.simpleBootTest, false);

    QCOMPARE(result.runningUnitTests, false);
    QVERIFY(result.unitTests.isEmpty());
    QCOMPARE(result.stressUnitTests, false);
    QCOMPARE(result.stressUnitTestsCount, 0u);
    QVERIFY(!result.unitTestOutput.has_value());
    QCOMPARE(result.unitTestShardIndex, 0u);
    QCOMPARE(result.unitTestShardCount, 0u);
    QVERIFY(!result.labelFilter.has_value());
    QCOMPARE(result.listTests, false);

    QCOMPARE(result.fakeMobile, false);
    QCOMPARE(result.allowMultiple, false);

    QCOMPARE(result.useSwRast, false);
    QCOMPARE(result.quietWindowsAsserts, false);
}

void QGCCommandLineParserTest::_testProgramHelp()
{
    const QStringList arguments{QStringLiteral("qgc"), QStringLiteral("--list-tests")};
    const auto application = QGCCommandLineParser::parseCommandLine(arguments, Program::Application);
    const auto tests = QGCCommandLineParser::parseCommandLine(arguments, Program::UnitTests);
    QVERIFY(application.listTests);
    QVERIFY(tests.listTests);

    const QStringList appHelp = application.parser->helpText().simplified().split(QLatin1Char(' '));
    const QStringList testHelp = tests.parser->helpText().simplified().split(QLatin1Char(' '));
    QVERIFY(appHelp.contains(QStringLiteral("--simple-boot-test")));
    QVERIFY(!testHelp.contains(QStringLiteral("--simple-boot-test")));
    for (const auto* option : {"--unittest", "--unittest-stress", "--unittest-output", "--unittest-shard", "--label", "--list-tests", "--onscreen"}) {
        QVERIFY2(!appHelp.contains(QLatin1StringView(option)), option);
        QVERIFY2(testHelp.contains(QLatin1StringView(option)), option);
    }
}

void QGCCommandLineParserTest::_testDetermineAppMode_Gui()
{
    // All flags default → GUI mode.
    CommandLineParseResult result;
    QCOMPARE(QGCCommandLineParser::determineAppMode(result), AppMode::Gui);
}

void QGCCommandLineParserTest::_testDetermineAppMode_BootTest()
{
    CommandLineParseResult result;
    result.simpleBootTest = true;
    QCOMPARE(QGCCommandLineParser::determineAppMode(result), AppMode::BootTest);
}

void QGCCommandLineParserTest::_testDetermineAppMode_Test()
{
#ifdef QGC_UNITTEST_BUILD
    // In the unit-test build both Test and ListTests short-circuit ahead of
    // simpleBootTest, so set simpleBootTest too to prove precedence.
    CommandLineParseResult result;
    result.runningUnitTests = true;
    result.simpleBootTest = true;
    QCOMPARE(QGCCommandLineParser::determineAppMode(result), AppMode::Test);
#else
    QSKIP("Test mode only exists in QGC_UNITTEST_BUILD");
#endif
}

void QGCCommandLineParserTest::_testDetermineAppMode_ListTests()
{
#ifdef QGC_UNITTEST_BUILD
    // listTests must win over both runningUnitTests and simpleBootTest.
    CommandLineParseResult result;
    result.listTests = true;
    result.runningUnitTests = true;
    result.simpleBootTest = true;
    QCOMPARE(QGCCommandLineParser::determineAppMode(result), AppMode::ListTests);
#else
    QSKIP("ListTests mode only exists in QGC_UNITTEST_BUILD");
#endif
}

void QGCCommandLineParserTest::_testHandleParseResult_OkReturnsNullopt()
{
    CommandLineParseResult result;
    result.statusCode = CommandLineParseResult::Status::Ok;

    const std::optional<int> exitCode = QGCCommandLineParser::handleParseResult(result);
    QVERIFY(!exitCode.has_value());
}

void QGCCommandLineParserTest::_testHandleParseResult_HelpReturnsZero()
{
    CommandLineParseResult result;
    result.statusCode = CommandLineParseResult::Status::HelpRequested;

    const std::optional<int> exitCode = QGCCommandLineParser::handleParseResult(result);
    QVERIFY(exitCode.has_value());
    QCOMPARE(exitCode.value(), 0);
}

void QGCCommandLineParserTest::_testHandleParseResult_VersionReturnsZero()
{
    CommandLineParseResult result;
    result.statusCode = CommandLineParseResult::Status::VersionRequested;

    const std::optional<int> exitCode = QGCCommandLineParser::handleParseResult(result);
    QVERIFY(exitCode.has_value());
    QCOMPARE(exitCode.value(), 0);
}

void QGCCommandLineParserTest::_testNormalizeArgs_UnittestSpaceSeparatedValue()
{
    const QStringList out = QGCCommandLineParser::normalizeArgs({QStringLiteral("qgc"), QStringLiteral("--unittest"), QStringLiteral("FooTest")});
    QCOMPARE(out, QStringList({QStringLiteral("qgc"), QStringLiteral("--unittest"), QStringLiteral("FooTest")}));
}

void QGCCommandLineParserTest::_testNormalizeArgs_UnittestColonValue()
{
    const QStringList out = QGCCommandLineParser::normalizeArgs({QStringLiteral("--unittest:FooTest")});
    QCOMPARE(out, QStringList({QStringLiteral("--unittest"), QStringLiteral("FooTest")}));
}

void QGCCommandLineParserTest::_testNormalizeArgs_UnittestBare()
{
    const QStringList out = QGCCommandLineParser::normalizeArgs({QStringLiteral("--unittest")});
    QCOMPARE(out, QStringList({QStringLiteral("--unittest"), QString()}));
}

void QGCCommandLineParserTest::_testNormalizeArgs_UnittestBareFollowedByOption()
{
    const QStringList out = QGCCommandLineParser::normalizeArgs({QStringLiteral("--unittest"), QStringLiteral("--allow-multiple")});
    QCOMPARE(out, QStringList({QStringLiteral("--unittest"), QString(), QStringLiteral("--allow-multiple")}));
}

void QGCCommandLineParserTest::_testNormalizeArgs_ColonOptionValuePreserved()
{
    const QStringList out = QGCCommandLineParser::normalizeArgs({QStringLiteral("--logging:Vehicle.FTPManager")});
    QCOMPARE(out, QStringList({QStringLiteral("--logging"), QStringLiteral("Vehicle.FTPManager")}));
}

void QGCCommandLineParserTest::_testNormalizeArgs_GStreamerOptionsLeftToGStreamer()
{
#ifdef QGC_GST_STREAMING
    // Not split at its colon, and not handed to QGC's parser, which knows none of them.
    const QStringList out = QGCCommandLineParser::normalizeArgs(
        {QStringLiteral("qgc"), QStringLiteral("--gst-debug=rtspsrc:5"), QStringLiteral("--clear-cache"), QStringLiteral("--gst-debug-no-color")});
    QCOMPARE(out, QStringList({QStringLiteral("qgc"), QStringLiteral("--clear-cache")}));
#else
    QSKIP("Built without GStreamer: its options are unknown options");
#endif
}

void QGCCommandLineParserTest::_testParseSystemId_data()
{
    QTest::addColumn<QString>("value");
    QTest::addColumn<bool>("valid");
    QTest::addColumn<quint32>("expected");

    QTest::newRow("minimum") << QStringLiteral("1") << true << quint32(1);
    QTest::newRow("legacy-maximum") << QStringLiteral("255") << true << quint32(255);
    QTest::newRow("first-wide") << QStringLiteral("256") << true << quint32(256);
    QTest::newRow("above-int-max") << QStringLiteral("2147483648") << true << quint32(0x80000000U);
    QTest::newRow("maximum") << QStringLiteral("4294967295") << true << quint32(0xffffffffU);
    QTest::newRow("zero") << QStringLiteral("0") << false << quint32(0);
    QTest::newRow("overflow") << QStringLiteral("4294967296") << false << quint32(0);
    QTest::newRow("negative") << QStringLiteral("-1") << false << quint32(0);
    QTest::newRow("not-a-number") << QStringLiteral("abc") << false << quint32(0);
    QTest::newRow("empty") << QString() << false << quint32(0);
}

void QGCCommandLineParserTest::_testParseSystemId()
{
    QFETCH(QString, value);
    QFETCH(bool, valid);
    QFETCH(quint32, expected);

    const std::optional<quint32> systemId = QGCCommandLineParser::parseSystemId(value);
    QCOMPARE(systemId.has_value(), valid);
    if (valid) {
        QCOMPARE(*systemId, expected);
    }
}

void QGCCommandLineParserTest::_testParseUnitTestShard_data()
{
    QTest::addColumn<QString>("value");
    QTest::addColumn<bool>("valid");
    QTest::addColumn<uint>("index");
    QTest::addColumn<uint>("count");

    QTest::newRow("first") << QStringLiteral("1/3") << true << 1u << 3u;
    QTest::newRow("last") << QStringLiteral("3/3") << true << 3u << 3u;
    QTest::newRow("single") << QStringLiteral("1/1") << true << 1u << 1u;
    QTest::newRow("zero-index") << QStringLiteral("0/3") << false << 0u << 0u;
    QTest::newRow("index-past-count") << QStringLiteral("4/3") << false << 0u << 0u;
    QTest::newRow("missing-count") << QStringLiteral("1") << false << 0u << 0u;
    QTest::newRow("extra-part") << QStringLiteral("1/2/3") << false << 0u << 0u;
    QTest::newRow("negative") << QStringLiteral("-1/3") << false << 0u << 0u;
    QTest::newRow("not-a-number") << QStringLiteral("a/b") << false << 0u << 0u;
    QTest::newRow("empty") << QString() << false << 0u << 0u;
}

void QGCCommandLineParserTest::_testParseUnitTestShard()
{
    QFETCH(QString, value);
    QFETCH(bool, valid);
    QFETCH(uint, index);
    QFETCH(uint, count);

    const std::optional<std::pair<uint, uint>> shard = QGCCommandLineParser::parseUnitTestShard(value);
    QCOMPARE(shard.has_value(), valid);
    if (valid) {
        QCOMPARE(shard->first, index);
        QCOMPARE(shard->second, count);
    }
}

QGC_REGISTER_PORTABLE_TEST(QGCCommandLineParserTest)
