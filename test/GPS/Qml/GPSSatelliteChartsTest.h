#pragma once

#include "UnitTest.h"

class GPSSatelliteChartsTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _keyboard();
    void _selectionFollowsSatellite();
    void _fullSkyLayout_data();
    void _fullSkyLayout();
    void _onlyPlottedSatellitesAffectSpacing();
    void _scrollFocusedRow();
    void _chartLimit();
};
