#pragma once

#include "UnitTest.h"

/// Which packets FFmpegDecodeQueue hands the decoder, and which it drops.
class FFmpegDecodeQueueTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testStartsAtKeyframe();
    void _testLateDecoderSkipsToKeyframe_data();
    void _testLateDecoderSkipsToKeyframe();
    void _testGoesOnWithoutKeyframe();
    void _testKeepsPacketsWhileDecoderOpens();
    void _testDropWaitsForKeyframe();
    void _testSkipToKeyframe();
    void _testCloseEndsPop();
};
