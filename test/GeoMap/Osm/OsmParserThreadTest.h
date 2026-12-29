#pragma once

#include "UnitTest.h"

class OsmParserThreadTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testParseValidOsmFile();
    void _testParseInvalidFile();
    void _testParseMalformedFile_data();
    void _testParseMalformedFile();
    void _testBuildingTypeAppend();
    void _testParseMultipleBuildings();
    void _testParseMultipolygonRelation();
    void _benchmarkParseOsmFile();
};
