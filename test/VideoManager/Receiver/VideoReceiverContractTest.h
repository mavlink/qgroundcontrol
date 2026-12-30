#pragma once

#include "GStreamerTestBase.h"

/// What every VideoReceiver does with a stream, whichever backend plays it. Each case runs against the GStreamer and
/// the Qt Multimedia receiver, and the FFmpeg receiver where it is built, with the same H.264 or H.265 RTP stream sent to a UDP
/// port on loopback, or with an RTSP server's certificate.
class VideoReceiverContractTest : public GStreamerTestBase
{
    Q_OBJECT

private:
    /// Lets pass what the backend of the current row logs while it plays and records a stream.
    void _ignoreBackendLogs();
    void _testLostPacketsDontFreezePicture(bool h265);

private slots:
    // Each shard takes every fifth test. Keep the two packet-loss cases and the stream-loss policy on separate shards.
    void _testListensUntilStreamStarts_data();
    void _testListensUntilStreamStarts();
    void _testIncompleteAddressStops_data();
    void _testIncompleteAddressStops();
    void _testUntrustedCertificateStops_data();
    void _testUntrustedCertificateStops();
    void _testSelfSignedCertificateAccepted_data();
    void _testSelfSignedCertificateAccepted();
    void _testStreamLossRestartPolicy_data();
    void _testStreamLossRestartPolicy();
    void _testSilentServerCountsAsLostOnce_data();
    void _testSilentServerCountsAsLostOnce();
    void _testFollowsDisplayOrientation_data();
    void _testFollowsDisplayOrientation();
    void _testLostH264PacketsDontFreezePicture_data();
    void _testLostH264PacketsDontFreezePicture();
    void _testLostH265PacketsDontFreezePicture_data();
    void _testLostH265PacketsDontFreezePicture();
    void _testRestartReopensPort_data();
    void _testRestartReopensPort();
    void _testDeactivateEndsRecording_data();
    void _testDeactivateEndsRecording();
    void _testStreamStoppedForGoodEndsRecording_data();
    void _testStreamStoppedForGoodEndsRecording();
    void _testRecordingBeforeFirstFrame_data();
    void _testRecordingBeforeFirstFrame();
};
