#pragma once

#include "UnitTest.h"

class BuildingGeometryTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _extrudesFootprint_data();
    void _extrudesFootprint();
    void _leavesOutUnusableFootprints();
    void _groupsBuildingsByTile();
    void _standsOnLowestGround();
    void _ignoresTerrainElsewhere();
};
