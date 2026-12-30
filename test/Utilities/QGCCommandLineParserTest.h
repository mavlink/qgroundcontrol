#pragma once

#include "PortableTest.h"

/// Exercise the parser without replacing the test runner's QCoreApplication or exiting the process.
class QGCCommandLineParserTest : public PortableTest
{
    Q_OBJECT

private slots:
    void _testDefaultResult();
    void _testProgramHelp();
    void _testDetermineAppMode_Gui();
    void _testDetermineAppMode_BootTest();
    void _testDetermineAppMode_Test();
    void _testDetermineAppMode_ListTests();
    void _testHandleParseResult_OkReturnsNullopt();
    void _testHandleParseResult_HelpReturnsZero();
    void _testHandleParseResult_VersionReturnsZero();
    void _testNormalizeArgs_UnittestSpaceSeparatedValue();
    void _testNormalizeArgs_UnittestColonValue();
    void _testNormalizeArgs_UnittestBare();
    void _testNormalizeArgs_UnittestBareFollowedByOption();
    void _testNormalizeArgs_ColonOptionValuePreserved();
    void _testNormalizeArgs_GStreamerOptionsLeftToGStreamer();
    void _testParseSystemId_data();
    void _testParseSystemId();
    void _testParseUnitTestShard_data();
    void _testParseUnitTestShard();
};
