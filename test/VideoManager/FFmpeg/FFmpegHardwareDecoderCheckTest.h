#pragma once

#include "UnitTest.h"

class FFmpegHardwareDecoderCheckTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testFails_data();
    void _testFails();
    void _testWorkedAfterEnoughPictures();
};
