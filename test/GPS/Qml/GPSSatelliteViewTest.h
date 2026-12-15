#pragma once

#include "UnitTest.h"

class GPSSatelliteViewTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _receiverStatus_data();
    void _receiverStatus();
    void _fullSky();
};
