#pragma once

#include "GStreamerTestBase.h"

/// GStreamer::SourceFactory's parameter-set gate under GstHarness (gst-check): on a pad fed NAL units by hand, and on
/// a depayloader fed RTP payloaded from the encoded test streams. Also how a depayloader's keyframe requests are
/// repeated, and go around the parser.
class GstSourceFactoryHarnessTest : public GStreamerTestBase
{
    Q_OBJECT

private slots:
    void _testParameterSetGateHoldsUntilCompleteSet();
    void _testParameterSetGatePassesLengthPrefixedOutput();
    void _testParameterSetGateOnDepayloadedStream_data();
    void _testParameterSetGateOnDepayloadedStream();
    void _testRepeatsKeyframeRequests_data();
    void _testRepeatsKeyframeRequests();
    void _testKeyframeRequestGoesAroundParser_data();
    void _testKeyframeRequestGoesAroundParser();
};
