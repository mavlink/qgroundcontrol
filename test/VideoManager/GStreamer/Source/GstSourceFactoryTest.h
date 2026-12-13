#pragma once

#include "GStreamerTestBase.h"

/// GStreamer::SourceFactory without a stream: the source bin built for each URI scheme, its jitter-buffer and
/// retransmission policy, RTSP stream selection (audio included) and dynamic-pad linking.
class GstSourceFactoryTest : public GStreamerTestBase
{
    Q_OBJECT

private slots:
    void _testIsValidRtspUri();
    void _testSourceFactoryUdpRtpJitterBuffer_data();
    void _testSourceFactoryUdpRtpJitterBuffer();
    void _testSourceFactoryCountsRtpPacketsOverUdp_data();
    void _testSourceFactoryCountsRtpPacketsOverUdp();
    void _testSourceFactoryRtspJitterBufferPolicy_data();
    void _testSourceFactoryRtspJitterBufferPolicy();
    void _testSourceFactoryRtspUdpBufferSize();
    void _testSourceFactoryRtspTimestampsTcpPackets();
    void _testSourceFactoryRtspSelectsStreams_data();
    void _testSourceFactoryRtspSelectsStreams();
    void _testSourceFactoryRtspExposesAudioPad_data();
    void _testSourceFactoryRtspExposesAudioPad();
    void _testSourceFactoryRtspAdvertisesKeyframeRequests_data();
    void _testSourceFactoryRtspAdvertisesKeyframeRequests();
    void _testSourceFactoryRtspCredentials();
    void _testSourceFactoryRejectsBadUri_data();
    void _testSourceFactoryRejectsBadUri();
    void _testSourceFactoryTcpMpegTs();
    void _testSourceFactoryUdpRtp_data();
    void _testSourceFactoryUdpRtp();
    void _testSourceFactoryUdpListener_data();
    void _testSourceFactoryUdpListener();
    void _testSourceFactoryUdpMpegTs();
    void _testSourceFactoryMpegTsLatency_data();
    void _testSourceFactoryMpegTsLatency();
    void _testStartsAccessUnit_data();
    void _testStartsAccessUnit();
    void _testTransportFor_data();
    void _testTransportFor();
    void _testSourceFactoryDynamicLinkSkipsNonVideoRtp();
    void _testSourceFactoryMpegTsRtpDepayloaderRequestsNoKeyframes();
    void _testSourceFactoryRtspPlugsCodec_data();
    void _testSourceFactoryRtspPlugsCodec();
    void _testSourceFactoryRtspPadAddedLeavesBinStateLock();
    void _testSourceFactoryRtspPushesAccessUnitsAtOnce_data();
    void _testSourceFactoryRtspPushesAccessUnitsAtOnce();
    void _testSourceFactoryRtspFollowsStreamToNewPad_data();
    void _testSourceFactoryRtspFollowsStreamToNewPad();
};
