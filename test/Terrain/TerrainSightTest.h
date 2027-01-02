#pragma once

#include "BaseClasses/TerrainTest.h"

class TerrainSightTest : public TerrainTest
{
    Q_OBJECT

private slots:
    void _testPixels();
    void _testFloorBehindAWall_data();
    void _testFloorBehindAWall();
    void _testFloorBeyondTheHorizon_data();
    void _testFloorBeyondTheHorizon();
    void _testFloorsAcrossTheAntimeridian();
    void _testEveryTileUnderALineIsSelected();
    void _testTooManyTiles();
    void _testMissingTerrainIsUnknown();
    void _testOfflineObstacles_data();
    void _testOfflineObstacles();
    void _testInvalidObstacleCoverage_data();
    void _testInvalidObstacleCoverage();
    void _testCancelledCheckGivesNothing();
};
