#pragma once

#include "UnitTest.h"

class GPSReceiverRecorderTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _recordsAcrossConnections();
    void _stopsAtSizeLimit();
    void _reportsUnusableDirectory();
};
