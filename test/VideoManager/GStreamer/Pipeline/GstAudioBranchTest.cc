#include "GstAudioBranchTest.h"

#include <atomic>
#include <gst/gst.h>

#include <QtCore/QRegularExpression>

#include "AudioBranch.h"
#include "BranchContext.h"
#include "GStreamerTestHelpers.h"
#include "GstScoped.h"

namespace {

constexpr char kRawAudioCaps[] =
    "audio/x-raw, format=(string)S16LE, layout=(string)interleaved, rate=(int)8000, "
    "channels=(int)1";

/// A playing pipeline with an AudioBranch behind @c pad, which stands for the source bin's audio pad.
struct AudioBranchFixture
{
    explicit AudioBranchFixture(const char* sinkFactory)
        : pipeline(gst_pipeline_new("audio-branch-test"))
        , pad(GStreamer::adoptFloating(gst_pad_new("audio_src", GST_PAD_SRC)))
        , branch(pipeline.get(), QStringLiteral("rtsp://127.0.0.1:8554/test"), sinkFactory)
    {
        playing = pipeline.play();
    }

    ~AudioBranchFixture() { (void) gst_pad_set_active(pad.get(), FALSE); }

    /// Starts a stream of @p caps on the pad and pushes @p count buffers. True when every push reported success.
    bool push(const char* caps, int count) const
    {
        const GStreamer::GstCapsPtr streamCaps = GStreamer::adoptCaps(gst_caps_from_string(caps));
        GstSegment segment;
        gst_segment_init(&segment, GST_FORMAT_TIME);
        (void) gst_pad_set_active(pad.get(), TRUE);
        (void) gst_pad_push_event(pad.get(), gst_event_new_stream_start("qgc-audio"));
        (void) gst_pad_push_event(pad.get(), gst_event_new_caps(streamCaps.get()));
        (void) gst_pad_push_event(pad.get(), gst_event_new_segment(&segment));
        bool ok = true;
        for (int i = 0; i < count; ++i) {
            // 20 ms of 8 kHz mono S16.
            GstBuffer* const buffer = gst_buffer_new_allocate(nullptr, 320, nullptr);
            gst_buffer_memset(buffer, 0, 0, 320);
            GST_BUFFER_PTS(buffer) = static_cast<GstClockTime>(i) * 20 * GST_MSECOND;
            GST_BUFFER_DURATION(buffer) = 20 * GST_MSECOND;
            ok = (gst_pad_push(pad.get(), buffer) == GST_FLOW_OK) && ok;
        }
        return ok;
    }

    GstTest::TestPipeline pipeline;
    GStreamer::GstPadPtr pad;
    AudioBranch branch;
    bool playing = false;
};

/// Pins the branch of an error's source, as PipelineSession's bus sync handler does.
GstBusSyncReply pinErrorBranch([[maybe_unused]] GstBus* bus, GstMessage* message, [[maybe_unused]] gpointer data)
{
    if (GST_MESSAGE_TYPE(message) == GST_MESSAGE_ERROR) {
        (void) GStreamer::pinBranch(GST_MESSAGE_SRC(message));
    }
    return GST_BUS_PASS;
}

}  // namespace

void GstAudioBranchTest::_testPlaysDecodedAudio()
{
    GSTTEST_SKIP_UNLESS_FACTORIES("decodebin", "audioconvert", "audioresample");

    // Before the fixture, as the sink's streaming thread may count buffers until the pipeline stops.
    std::atomic<int> buffers{0};
    AudioBranchFixture fixture("fakesink");
    QVERIFY(fixture.playing);
    QVERIFY(fixture.branch.link(fixture.pad.get()));

    const GStreamer::GstElementPtr sink = GstTest::findByFactory(fixture.pipeline.get(), "fakesink");
    QVERIFY(sink);
    QCOMPARE(GStreamer::branchOf(GST_OBJECT(sink.get())), GStreamer::PipelineBranch::Audio);
    gboolean sync = TRUE;
    g_object_get(sink.get(), "sync", &sync, nullptr);
    QCOMPARE(sync, FALSE);

    const GStreamer::GstPadPtr sinkPad = GStreamer::adoptPad(gst_element_get_static_pad(sink.get(), "sink"));
    QVERIFY(gst_pad_add_probe(sinkPad.get(), GST_PAD_PROBE_TYPE_BUFFER, GstTest::countBuffers, &buffers, nullptr));

    QVERIFY(fixture.push(kRawAudioCaps, 10));
    QVERIFY_TRUE_WAIT(buffers.load() > 0, TestTimeout::mediumMs());
}

void GstAudioBranchTest::_testUndecodableAudioNeverFailsTheSource()
{
    GSTTEST_SKIP_UNLESS_FACTORIES("decodebin", "audioconvert", "audioresample");

    AudioBranchFixture fixture("fakesink");
    QVERIFY(fixture.playing);
    QVERIFY(fixture.branch.link(fixture.pad.get()));

    // No decoder takes these caps: the branch fails, and the pushes into it still succeed.
    QVERIFY(fixture.push("application/x-qgc-undecodable", 10));
    const GStreamer::GstMessagePtr error = fixture.pipeline.waitForEosOrError();
    QVERIFY(error);
    QCOMPARE(GST_MESSAGE_TYPE(error.get()), GST_MESSAGE_ERROR);
    QCOMPARE(GStreamer::branchOf(GST_MESSAGE_SRC(error.get())), GStreamer::PipelineBranch::Audio);
    QVERIFY(fixture.push("application/x-qgc-undecodable", 5));
}

void GstAudioBranchTest::_testMissingAudioSinkDiscardsAudio()
{
    GSTTEST_SKIP_UNLESS_FACTORIES("decodebin", "audioconvert", "audioresample");

    AudioBranchFixture fixture("qgcnosuchaudiosink");
    QVERIFY(fixture.playing);

    expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Unable to play audio")));
    QVERIFY(!fixture.branch.link(fixture.pad.get()));
    verifyExpectedLogMessage();

    // The pad goes to a fakesink instead, as an unlinked one would fail its RTSP stream.
    QVERIFY(gst_pad_is_linked(fixture.pad.get()));
    QVERIFY(GstTest::findByFactory(fixture.pipeline.get(), "fakesink"));
    QVERIFY(fixture.push(kRawAudioCaps, 5));
}

void GstAudioBranchTest::_testLinkedPadIsLeftAlone()
{
    GSTTEST_SKIP_UNLESS_FACTORIES("decodebin", "audioconvert", "audioresample");

    AudioBranchFixture fixture("fakesink");
    QVERIFY(fixture.playing);
    const GStreamer::GstPadPtr peer = GStreamer::adoptFloating(gst_pad_new("peer", GST_PAD_SINK));
    QCOMPARE(gst_pad_link(fixture.pad.get(), peer.get()), GST_PAD_LINK_OK);

    // Neither the player nor the fakesink can take a pad that is linked: both are taken out of the pipeline again.
    expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Unable to start the audio player")));
    expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Unable to discard the audio")));
    QVERIFY(!fixture.branch.link(fixture.pad.get()));
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();

    const GStreamer::GstPadPtr linkedPeer = GStreamer::adoptPad(gst_pad_get_peer(fixture.pad.get()));
    QCOMPARE(linkedPeer.get(), peer.get());
    QVERIFY(!GstTest::findByFactory(fixture.pipeline.get(), "decodebin"));
    QVERIFY(!GstTest::findByFactory(fixture.pipeline.get(), "fakesink"));
    QVERIFY(gst_pad_unlink(fixture.pad.get(), peer.get()));

    // The branch already failed: its errors are for debugging only.
    fixture.branch.onError(QStringLiteral("Internal data stream error."), nullptr);
}

void GstAudioBranchTest::_testOnlyTheFirstErrorWarns()
{
    GSTTEST_SKIP_UNLESS_FACTORIES("decodebin", "audioconvert", "audioresample");

    AudioBranchFixture fixture("fakesink");
    QVERIFY(fixture.playing);
    QVERIFY(fixture.branch.link(fixture.pad.get()));

    expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg,
                     QRegularExpression(QStringLiteral("stops, the video goes on: .*No decoder.*debug: .*decodebin")));
    fixture.branch.onError(QStringLiteral("No decoder available."), "decodebin: missing plugin");
    verifyExpectedLogMessage();

    // The ones that follow from it don't warn again.
    fixture.branch.onError(QStringLiteral("Internal data stream error."), "queue: not-negotiated");
    fixture.branch.onError(QStringLiteral("Internal data stream error."), nullptr);
}

void GstAudioBranchTest::_testPinnedErrorOfAFailedSinkStaysAudio()
{
    GSTTEST_SKIP_UNLESS_FACTORIES("decodebin", "audioconvert", "audioresample", "filesink");

    // A filesink without a location fails to start: its error is posted, then the player is taken out of the pipeline.
    AudioBranchFixture fixture("filesink");
    QVERIFY(fixture.playing);
    const GStreamer::GstBusPtr bus = GStreamer::adoptBus(gst_element_get_bus(fixture.pipeline.get()));
    gst_bus_set_sync_handler(bus.get(), pinErrorBranch, nullptr, nullptr);

    expectLogMessage("Video.GStreamer.GstVideoReceiver", QtWarningMsg,
                     QRegularExpression(QStringLiteral("Unable to start the audio player")));
    QVERIFY(!fixture.branch.link(fixture.pad.get()));
    verifyExpectedLogMessage();

    const GStreamer::GstMessagePtr error = fixture.pipeline.waitForEosOrError();
    QVERIFY(error);
    QCOMPARE(GST_MESSAGE_TYPE(error.get()), GST_MESSAGE_ERROR);
    const GStreamer::GstObjectPtr parent = GStreamer::adoptObject(gst_object_get_parent(GST_MESSAGE_SRC(error.get())));
    QVERIFY(!parent);
    QCOMPARE(GStreamer::branchOf(GST_MESSAGE_SRC(error.get())), GStreamer::PipelineBranch::Audio);
    gst_bus_set_sync_handler(bus.get(), nullptr, nullptr, nullptr);
}

UT_REGISTER_TEST(GstAudioBranchTest, TestLabel::Integration)
