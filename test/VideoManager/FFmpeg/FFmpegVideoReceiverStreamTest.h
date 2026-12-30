#pragma once

#include "GStreamerTestBase.h"

class FFmpegVideoReceiver;

/// FFmpegVideoReceiver against MockVideoStreamServer's streams, which need GStreamer to serve them: the kinds of stream
/// it plays, also with packets out of order, the stop of a stream that is still connecting, its recordings, also across
/// a reconnect, which the test reads back with libavformat, and an output set again, whose picture waits for a keyframe.
/// Also that the video backend setting chooses it. VideoReceiverContractTest holds it to what every receiver does.
class FFmpegVideoReceiverStreamTest : public GStreamerTestBase
{
    Q_OBJECT
    Q_CLASSINFO("durationMs._testChosenByBackendSetting", "25")
    Q_CLASSINFO("durationMs._testPlaysMockStreams", "11100")
    Q_CLASSINFO("durationMs._testLowLatencyTakesSwappedPackets", "1400")
    Q_CLASSINFO("durationMs._testStopWhileConnectingIsPrompt", "320")
    Q_CLASSINFO("durationMs._testRecordsStream", "10500")
    Q_CLASSINFO("durationMs._testRecordingContinuesAfterReconnect", "3500")
    Q_CLASSINFO("durationMs._testOutputSetAgainWaitsForKeyframe", "3400")

public:
    /// Has @p receiver sample its stream five times a second rather than once: the tests wait for its statistics,
    /// which take two samples, and for the timeouts the samples check.
    static void sampleOften(FFmpegVideoReceiver& receiver);

private:
    /// No session of @p receiver's runs any more: their threads have ended.
    static bool _sessionsEnded(const FFmpegVideoReceiver& receiver);
    void _ignoreRtspServerLogs();

private slots:
    void _testChosenByBackendSetting();
    void _testPlaysMockStreams_data();
    void _testPlaysMockStreams();
    void _testLowLatencyTakesSwappedPackets();
    void _testStopWhileConnectingIsPrompt_data();
    void _testStopWhileConnectingIsPrompt();
    void _testRecordsStream_data();
    void _testRecordsStream();
    void _testRecordingContinuesAfterReconnect();
    void _testOutputSetAgainWaitsForKeyframe();
};
