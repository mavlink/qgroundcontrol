#pragma once

#include "UnitTest.h"

/// Exercises monotonic history independently of the host clock and receiver hardware.
class GPSReceiverDiagnosticsTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _availabilityAndRecovery();
    void _unstableWindow();
    void _failureAdvice_data();
    void _failureAdvice();
    void _firstFix();
    void _clearDuringRetry();
};
