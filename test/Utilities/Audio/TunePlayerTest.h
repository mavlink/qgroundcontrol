#pragma once

#include "UnitTest.h"

class TunePlayerTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _tunesParsedAsArduPilotDoes_data();
    void _tunesParsedAsArduPilotDoes();
    void _streamSynthesisesTune();
    void _streamFillsEveryChannel();
    void _repeatingStreamNeverEnds();
    void _alarmSurvivesOtherVehiclesTunes();
    void _copiesOfATuneArePlayedOnce();
    void _alarmEndsUnlessSentAgain();
    void _removedVehicleStopsItsTunes();
    void _failedOutputIsNotRetried();
    void _disablingStopsTunes();
};
