#pragma once

#include "UnitTest.h"

class TileServerPausesTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testPauseLength_data();
    void _testPauseLength();
    void _testHeldRequestsTakeTurns();
    void _testRepeatedRefusalsLengthenThePause();
    void _testServerIsAskedAsUsualAfterEnoughTurns();
};
