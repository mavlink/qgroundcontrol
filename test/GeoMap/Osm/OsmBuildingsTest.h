#pragma once

#include "UnitTest.h"

class OsmBuildingsTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _followsFileSetting();
    void _usesLevelHeight();
    void _keepsEveryCourtyard();
    void _findsMovedFile();
    void _reportsFileWithoutBuildings_data();
    void _reportsFileWithoutBuildings();
};
