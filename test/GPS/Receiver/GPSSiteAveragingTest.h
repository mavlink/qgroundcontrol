#pragma once

#include "UnitTest.h"

/// Averaging an RTK fixed position into a base site.
class GPSSiteAveragingTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _needsMeasuredFix_data();
    void _needsMeasuredFix();
    void _averages_data();
    void _averages();
    void _stops_data();
    void _stops();
    void _savesSite();
    void _followsReceiver();
};
