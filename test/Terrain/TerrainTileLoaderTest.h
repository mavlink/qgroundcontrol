#pragma once

#include "BaseClasses/TerrainTest.h"

class TerrainTileLoaderTest : public TerrainTest
{
    Q_OBJECT

private slots:
    void _testCancelTakesAWaitingDownloadOffTheQueue();
    void _testServerThatAskedToWaitIsNotAsked();
};
