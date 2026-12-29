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
    void _testBuildings_data();
    void _testBuildings();
    void _testParseMultipleBuildings();
    void _testParseMultipolygonRelation();
    void _benchmarkParseOsmFile();
};
