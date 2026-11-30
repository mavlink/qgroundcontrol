#pragma once

#include "UnitTest.h"

class TerrainTileTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testPublishedTileHeights();
    void _testNotATile_data();
    void _testNotATile();
    void _testHeightBetweenPixelCenters();
    void _testHeightNearATileEdge();
    void _testNeighborAcrossTheAntimeridian();
    void _testCoverage_data();
    void _testCoverage();
    void _testNoNeighborBeyondTheNorthernmostRow();
};
