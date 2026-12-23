#pragma once

#include "UnitTest.h"

class GPSSolutionHistoryTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _keepsRecentReadings();
    void _breaksLinesAtGaps();
    void _scalesAccuracyLogarithmically();
    void _listsFixPeriods();
    void _recordsReceiverReports();
    void _separatesReceivers();
};
