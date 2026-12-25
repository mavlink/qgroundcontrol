#pragma once

#include "UnitTest.h"

class QGCGeoBoundingCubeTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _aroundIsNarrowestLongitudeRange_data();
    void _aroundIsNarrowestLongitudeRange();
    void _aroundNoValidCoordinatesIsNotValid();
    void _centerIsMidwayAlongTheCube_data();
    void _centerIsMidwayAlongTheCube();
};
