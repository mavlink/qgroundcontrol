#pragma once

#include "UnitTest.h"

class GPSSatelliteViewTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _receiverStatus_data();
    void _receiverStatus();
    void _skyPlot_data();
    void _skyPlot();
    void _selection_data();
    void _selection();
    void _filters_data();
    void _filters();
    void _dualReceivers_data();
    void _dualReceivers();
};
