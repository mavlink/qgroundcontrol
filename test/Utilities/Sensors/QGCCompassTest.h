#pragma once

#include "UnitTest.h"

class QGCCompassTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _calibration();
    void _smoothsAcrossNorth_data();
    void _smoothsAcrossNorth();
    void _field();
    void _screenRotation_data();
    void _screenRotation();
};
