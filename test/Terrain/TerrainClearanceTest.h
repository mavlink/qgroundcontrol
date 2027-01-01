#pragma once

#include "UnitTest.h"

class TerrainClearanceTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _stretchesAndPlaces_data();
    void _stretchesAndPlaces();
    void _lowestClearance_data();
    void _lowestClearance();
    void _missingTerrainIsNeitherLowNorClear();
    void _scaleTop_data();
    void _scaleTop();
};
