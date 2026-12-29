#include "GstVideoReceiverComponentsTest.h"

#include <chrono>
#include <optional>

#include <gst/app/gstappsrc.h>
#include <gst/gst.h>
#include <gst/video/video-event.h>

#include <QtCore/QDeadlineTimer>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtMultimedia/QVideoFrame>
#include <QtMultimedia/QVideoFrameFormat>

#include "BranchContext.h"
#include "FrameOrderHinter.h"
#include "GStreamerTestHelpers.h"
#include "GstBusPump.h"
#include "GstRtpPacketProbe.h"
#include "GstVideoReceiver.h"
#include "HeldFrameDrainer.h"
#include "OrientationTagger.h"
#include "PipelineDotDumper.h"
#include "PipelineStatsProbe.h"
#include "RecordingBranch.h"
#include "RecordingSink.h"
#include "VideoStreamStats.h"

using namespace std::chrono_literals;

namespace {

constexpr int kVideoClockRate = 90000;
constexpr quint32 kSsrc = 0x1234ABCD;
// In place of a VideoReceiver::FileFormat in _testRecordingContainerHoldsCodec: no container holds the codec.
constexpr int kNoContainer = -1;

/// An RTP packet with a one-byte payload, stamped as arrived at @p arrivalMs.
GstBuffer* makeRtpPacket(quint16 sequence, quint32 timestamp, qint64 arrivalMs, quint8 firstByte = 0x80)
{
    guint8 packet[13] = {firstByte, 96};
    GST_WRITE_UINT16_BE(packet + 2, sequence);
    GST_WRITE_UINT32_BE(packet + 4, timestamp);
    GST_WRITE_UINT32_BE(packet + 8, kSsrc);
    GstBuffer* const buffer = gst_buffer_new_memdup(packet, sizeof(packet));
    GST_BUFFER_DTS(buffer) = static_cast<GstClockTime>(arrivalMs) * GST_MSECOND;
    return buffer;
}

/// An RTCP sender report of the same sender, without reception reports.
GstBuffer* makeRtcpSenderReport(qint64 arrivalMs)
{
    guint8 packet[28] = {0x80, 200, 0, 6};
    GST_WRITE_UINT32_BE(packet + 4, kSsrc);
    GstBuffer* const buffer = gst_buffer_new_memdup(packet, sizeof(packet));
    GST_BUFFER_DTS(buffer) = static_cast<GstClockTime>(arrivalMs) * GST_MSECOND;
    return buffer;
}

}  // namespace

void GstVideoReceiverComponentsTest::_testPipelineDotStaysInDirectory_data()
{
    QTest::addColumn<QString>("tag");
    QTest::addColumn<QString>("fileStem");  // empty: the dump directory can't be created

    QTest::newRow("receiver snapshot") << QStringLiteral("receiver-videoContent-pipeline-watchdog-timeout") << QStringLiteral("receiver-videoContent-pipeline-watchdog-timeout");
    QTest::newRow("parent traversal") << QStringLiteral("../../escaped") << QStringLiteral("______escaped");
    QTest::newRow("path separators") << QStringLiteral("a/b\\c") << QStringLiteral("a_b_c");
    QTest::newRow("non-ASCII letters") << QStringLiteral("d\u00e9faut") << QStringLiteral("d\u00e9faut");
    QTest::newRow("empty") << QString() << QStringLiteral("graph");
    QTest::newRow("too long") << QString(100, u'a') << QString(57, u'a');
    QTest::newRow("unwritable directory") << QStringLiteral("pipeline-error") << QString();
}

void GstVideoReceiverComponentsTest::_testPipelineDotStaysInDirectory()
{
    QFETCH(QString, tag);
    QFETCH(QString, fileStem);

    GSTTEST_REQUIRE_GSTREAMER();

    QString directory = tempFilePath(QStringLiteral("a/b/dots"));
    if (fileStem.isEmpty()) {
        // A regular file where the dump directory should go.
        QFile blocker(tempFilePath(QStringLiteral("blocker")));
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        directory = blocker.fileName() + QStringLiteral("/dots");
        expectLogMessage("Utilities.QGCFileHelper", QtWarningMsg, QRegularExpression(QStringLiteral("failed to create parent directory")));
    }
    const GStreamer::GstElementPtr pipeline = GStreamer::adoptFloating(gst_pipeline_new("receiver"));

    const QString path = PipelineDotDumper::writePipelineDot(pipeline.get(), tag, directory);
    if (fileStem.isEmpty()) {
        verifyExpectedLogMessage();
        QVERIFY2(path.isEmpty(), qPrintable(path));
        return;
    }
    QVERIFY(!path.isEmpty());
    const QFileInfo file(path);
    QCOMPARE(file.absolutePath(), QDir(directory).absolutePath());
    QVERIFY2(file.fileName().startsWith(fileStem + u'-'), qPrintable(file.fileName()));
    QVERIFY(file.exists());
}

void GstVideoReceiverComponentsTest::_testPipelineDotOmitsElementProperties()
{
    GSTTEST_REQUIRE_GSTREAMER();

    constexpr auto kSecretLocation = "/tmp/qgc-dot-secret-token";
    GstTest::TestPipeline pipeline;
    const QString description = QStringLiteral("filesrc name=source location=%1 ! fakesink name=sink");
    QVERIFY2(pipeline.launch(description.arg(QLatin1String(kSecretLocation))), qPrintable(pipeline.error()));

    const GStreamer::GCharPtr dotData = GStreamer::adoptGChar(gst_debug_bin_to_dot_data(pipeline.bin(), PipelineDotDumper::kDiagnosticDotGraphDetails));
    QVERIFY(dotData);
    const QByteArray dot(dotData.get());

    QVERIFY(dot.contains("source"));
    QVERIFY(dot.contains("sink"));
    QVERIFY(!dot.contains(kSecretLocation));
    QVERIFY(!dot.contains("qgc-dot-secret-token"));
}

void GstVideoReceiverComponentsTest::_testPipelineNamedAfterReceiver_data()
{
    QTest::addColumn<QString>("receiverName");
    QTest::addColumn<QByteArray>("pipelineName");

    QTest::newRow("main stream") << QStringLiteral("videoContent") << QByteArray("receiver-videoContent");
    QTest::newRow("unnamed") << QString() << QByteArray("receiver");
    QTest::newRow("unsafe name") << QStringLiteral("../x") << QByteArray("receiver-___x");
}

void GstVideoReceiverComponentsTest::_testPipelineNamedAfterReceiver()
{
    QFETCH(QString, receiverName);
    QFETCH(QByteArray, pipelineName);

    PipelineDotDumper dumper;
    dumper.setReceiverName(receiverName);
    QCOMPARE(dumper.pipelineName(), pipelineName);
}

void GstVideoReceiverComponentsTest::_testPresentedSize_data()
{
    QTest::addColumn<QSize>("frameSize");  // invalid: no frame
    QTest::addColumn<QRect>("viewport");   // null: the format's default, the whole frame
    QTest::addColumn<int>("frameRotation");
    QTest::addColumn<int>("formatRotation");
    QTest::addColumn<QSize>("pictureSize");  // invalid: the viewport's
    QTest::addColumn<QSize>("presented");

    // A decoder's buffer padded to its alignment, with crop meta: the viewport holds the 1080-row picture.
    const QSize padded(1920, 1088);
    const QRect picture(0, 0, 1920, 1080);
    // That buffer squeezed into a texture of the picture's size: the viewport leaves its padding out.
    const QSize squeezed(1920, 1080);
    const QRect unpadded(0, 0, 1920, 1072);
    QTest::newRow("whole frame") << QSize(320, 240) << QRect() << 0 << 0 << QSize() << QSize(320, 240);
    QTest::newRow("padded buffer") << padded << picture << 0 << 0 << QSize() << QSize(1920, 1080);
    QTest::newRow("cropped, upside down") << QSize(640, 480) << QRect(8, 8, 600, 400) << 180 << 0 << QSize() << QSize(600, 400);
    QTest::newRow("padded, frame turned 90") << padded << picture << 90 << 0 << QSize() << QSize(1080, 1920);
    QTest::newRow("padded, format turned 270") << padded << picture << 0 << 270 << QSize() << QSize(1080, 1920);
    QTest::newRow("turns adding up to 180") << padded << picture << 90 << 90 << QSize() << QSize(1920, 1080);
    QTest::newRow("squeezed texture") << squeezed << unpadded << 0 << 0 << squeezed << QSize(1920, 1080);
    QTest::newRow("squeezed, frame turned 90") << squeezed << unpadded << 90 << 0 << squeezed << QSize(1080, 1920);
    QTest::newRow("no frame") << QSize() << QRect() << 0 << 0 << QSize(1920, 1080) << QSize();
}

void GstVideoReceiverComponentsTest::_testPresentedSize()
{
    QFETCH(QSize, frameSize);
    QFETCH(QRect, viewport);
    QFETCH(int, frameRotation);
    QFETCH(int, formatRotation);
    QFETCH(QSize, pictureSize);
    QFETCH(QSize, presented);

    QVideoFrame frame;
    if (frameSize.isValid()) {
        QVideoFrameFormat format(frameSize, QVideoFrameFormat::Format_NV12);
        if (!viewport.isNull()) {
            format.setViewport(viewport);
        }
        format.setRotation(static_cast<QtVideo::Rotation>(formatRotation));
        frame = QVideoFrame(format);
        frame.setRotation(static_cast<QtVideo::Rotation>(frameRotation));
    }

    QCOMPARE(VideoReceiver::presentedSize(frame, pictureSize), presented);
}

namespace {

QString messageName(GstMessage* message)
{
    const GstStructure* const structure = gst_message_get_structure(message);
    return structure ? QString::fromUtf8(gst_structure_get_name(structure)) : QString();
}

void postApplication(GstElement* pipeline, const char* name)
{
    (void) gst_element_post_message(pipeline, gst_message_new_application(GST_OBJECT(pipeline), gst_structure_new_empty(name)));
}

}  // namespace

void GstVideoReceiverComponentsTest::_testBusPump()
{
    GSTTEST_REQUIRE_GSTREAMER();

    const GStreamer::GstElementPtr pipeline = GStreamer::adoptFloating(gst_pipeline_new("pump"));
    QVERIFY(pipeline);

    QStringList synced;
    QStringList handled;
    GstBusPump pump;
    pump.attach(
        pipeline.get(),
        [&synced](GstMessage* message) {
            const QString name = messageName(message);
            synced.append(name);
            if (name == QStringLiteral("taken")) {
                gst_message_unref(message);
                return GST_BUS_DROP;
            }
            return GST_BUS_PASS;
        },
        [&handled](GstMessage* message) { handled.append(messageName(message)); });

    // The sync handler sees every message as it is posted; one it takes is never queued.
    postApplication(pipeline.get(), "taken");
    postApplication(pipeline.get(), "queued");
    QCOMPARE(synced, (QStringList{QStringLiteral("taken"), QStringLiteral("queued")}));
    QVERIFY(handled.isEmpty());
    pump.drain();
    QCOMPARE(handled, QStringList{QStringLiteral("queued")});

    // The bus's poll fd wakes the pump on its own.
    postApplication(pipeline.get(), "woken");
    QTRY_COMPARE_WITH_TIMEOUT(handled.size(), 2, TestTimeout::shortMs());

    // A teardown handles messages until it has what it waits for.
    postApplication(pipeline.get(), "first");
    postApplication(pipeline.get(), "second");
    pump.pumpUntil(GST_MESSAGE_APPLICATION, [&handled]() { return handled.size() == 3; }, QDeadlineTimer(TestTimeout::shortMs()));
    QCOMPARE(handled.last(), QStringLiteral("first"));
    const GStreamer::GstMessagePtr second = pump.pop(GST_MESSAGE_APPLICATION);
    QVERIFY(second);
    QCOMPARE(messageName(second.get()), QStringLiteral("second"));
    QVERIFY(!pump.pop(GST_MESSAGE_APPLICATION));

    // Detached, nothing the pipeline posts reaches either handler.
    pump.detach();
    pump.detach();
    postApplication(pipeline.get(), "late");
    QCoreApplication::processEvents();
    pump.drain();
    QCOMPARE(synced.size(), 5);
    QCOMPARE(handled.size(), 3);
}

void GstVideoReceiverComponentsTest::_testStatsProbe()
{
    GSTTEST_REQUIRE_GSTREAMER();

    PipelineStatsProbe probe;
    const auto note = [&probe](qint64 ptsMs, bool keyframe, std::optional<std::chrono::milliseconds> pastTimestamp = std::nullopt) {
        GstBuffer* const buffer = gst_buffer_new_allocate(nullptr, 100, nullptr);
        GST_BUFFER_PTS(buffer) = static_cast<GstClockTime>(ptsMs) * GST_MSECOND;
        if (!keyframe) {
            GST_BUFFER_FLAG_SET(buffer, GST_BUFFER_FLAG_DELTA_UNIT);
        }
        probe.noteBuffer(buffer, pastTimestamp);
        gst_buffer_unref(buffer);
    };
    const auto sample = [&probe](GstElement* source = nullptr, std::optional<double> displayedPastTimestampMs = std::nullopt) {
        VideoStreamStatsMeter::Counters counters;
        VideoStreamStats stats;
        probe.sample(source, nullptr, displayedPastTimestampMs, counters, stats);
        return std::pair{counters, stats};
    };

    // Nothing measured yet.
    auto [counters, stats] = sample();
    QCOMPARE(counters.bytesReceived, std::optional<quint64>(0));
    QVERIFY(!counters.rtp);
    QCOMPARE(stats.keyframeIntervalMs, -1.0);
    QCOMPARE(stats.latencyMs, -1.0);
    QVERIFY(stats.codec.isEmpty());

    // Every buffer's bytes count, and the keyframes' timestamps alone make the interval (KeyframeIntervalMeter).
    note(0, true);
    note(250, false);
    note(500, true);
    std::tie(counters, stats) = sample();
    QCOMPARE(counters.bytesReceived, std::optional<quint64>(300));
    QCOMPARE(stats.keyframeIntervalMs, 500.0);

    // The latency is from the tee to the display, whatever the timestamps count from: 40 ms for frames that reach the
    // tee 5 s after theirs, or 700 ms ahead of them. Only the frames since the previous sample count.
    note(533, false, 5000ms);
    QCOMPARE(sample(nullptr, 5040.0).second.latencyMs, 40.0);
    note(566, false, -690ms);
    note(600, false, -710ms);
    QCOMPARE(sample(nullptr, -660.0).second.latencyMs, 40.0);
    // No frame was displayed, or none arrived.
    note(633, false, 0ms);
    QCOMPARE(sample().second.latencyMs, -1.0);
    QCOMPARE(sample(nullptr, 40.0).second.latencyMs, -1.0);

    // RTP is stamped as it arrives, so the time in the jitter buffer counts as well.
    const GStreamer::GstElementPtr source = GStreamer::makeElement("rtpbin", nullptr);
    if (!source) {
        QSKIP("This GStreamer install lacks rtpbin");
    }
    GstElement* const jitterBuffer = gst_element_factory_make("rtpjitterbuffer", nullptr);
    QVERIFY(jitterBuffer && gst_bin_add(GST_BIN(source.get()), jitterBuffer));
    note(666, false, 30ms);
    QCOMPARE(sample(source.get(), 100.0).second.latencyMs, 100.0);
    note(700, false, -10ms);
    QCOMPARE(sample(source.get(), 90.0).second.latencyMs, 100.0);
}

void GstVideoReceiverComponentsTest::_testStatsProbeCountsRtpPackets()
{
    GSTTEST_REQUIRE_GSTREAMER();

    // A source bin without a jitter buffer, and the pad its packets arrive on.
    const GStreamer::GstElementPtr source = GStreamer::adoptFloating(gst_bin_new(nullptr));
    const GStreamer::GstPadPtr pad = GStreamer::adoptFloating(gst_pad_new("src", GST_PAD_SRC));
    QVERIFY(gst_pad_set_active(pad.get(), TRUE));
    // Without a peer the pad only stores these. Data that arrives before them makes GStreamer warn.
    GstSegment segment;
    gst_segment_init(&segment, GST_FORMAT_TIME);
    (void) gst_pad_push_event(pad.get(), gst_event_new_stream_start("qgc-rtp"));
    (void) gst_pad_push_event(pad.get(), gst_event_new_segment(&segment));
    const auto push = [&pad](GstBuffer* packet) { return gst_pad_push(pad.get(), packet); };

    // The RTP packets received and lost that a sample hands the meter.
    using Counted = std::pair<qint64, qint64>;
    constexpr Counted kNotCounted{-1, -1};
    PipelineStatsProbe probe;
    VideoStreamStats stats;
    const auto sample = [&probe, &source, &stats, kNotCounted]() {
        VideoStreamStatsMeter::Counters counters;
        probe.sample(source.get(), nullptr, std::nullopt, counters, stats);
        return counters.rtp ? Counted(counters.rtp->packetsReceived, counters.rtp->packetsLost) : kNotCounted;
    };

    // Nobody counts the packets of a source without a jitter buffer unless it does so itself.
    QVERIFY(!GStreamer::rtpPacketCounts(source.get()));
    QCOMPARE(sample(), kNotCounted);
    QVERIFY(GStreamer::countRtpPackets(source.get(), pad.get(), kVideoClockRate));
    QCOMPARE(sample(), Counted(0, 0));

    // Packets arrive one by one or as a list; 103 is missing, and 104 is 16 ms late.
    QCOMPARE(push(makeRtpPacket(100, 0, 0)), GST_FLOW_NOT_LINKED);
    QCOMPARE(push(makeRtpPacket(101, 9000, 100)), GST_FLOW_NOT_LINKED);
    GstBufferList* const list = gst_buffer_list_new();
    gst_buffer_list_add(list, makeRtpPacket(102, 18000, 200));
    gst_buffer_list_add(list, makeRtpPacket(104, 27000, 316));
    QCOMPARE(gst_pad_push_list(pad.get(), list), GST_FLOW_NOT_LINKED);
    // Neither RTP version 2 nor a whole RTP header: not counted.
    QCOMPARE(push(makeRtpPacket(105, 36000, 400, 0x40)), GST_FLOW_NOT_LINKED);
    QCOMPARE(push(gst_buffer_new_allocate(nullptr, 11, nullptr)), GST_FLOW_NOT_LINKED);

    QCOMPARE(sample(), Counted(4, 1));
    QCOMPARE(stats.jitterMs, 1.0);
    // Only a jitter buffer tells these.
    QCOMPARE(stats.packetsLate, qint64(-1));
    QCOMPARE(stats.packetsDuplicate, qint64(-1));
    QCOMPARE(stats.rtxRequested, qint64(-1));
    QCOMPARE(stats.rtxRecovered, qint64(-1));

    // The missing packet arrives late: it isn't lost, but the meter is never given a count that shrank, which it would
    // take for a counter that restarted. The next loss makes up for it.
    QCOMPARE(push(makeRtpPacket(103, 22500, 420)), GST_FLOW_NOT_LINKED);
    QCOMPARE(GStreamer::rtpPacketCounts(source.get())->packetsLost, quint64(0));
    QCOMPARE(sample(), Counted(5, 1));
    QCOMPARE(push(makeRtpPacket(106, 45000, 500)), GST_FLOW_NOT_LINKED);
    QCOMPARE(sample(), Counted(6, 1));
    // An RTCP packet on the RTP port is neither a packet of the stream nor the start of another one: 107 is lost.
    QCOMPARE(push(makeRtcpSenderReport(550)), GST_FLOW_NOT_LINKED);
    QCOMPARE(push(makeRtpPacket(108, 54000, 600)), GST_FLOW_NOT_LINKED);
    QCOMPARE(sample(), Counted(7, 2));

    // The packets count as they arrive, also while a jitter buffer has yet to push any of them.
    GstElement* const jitterBuffer = gst_element_factory_make("rtpjitterbuffer", nullptr);
    if (!jitterBuffer) {
        QSKIP("This GStreamer install lacks rtpjitterbuffer");
    }
    QVERIFY(gst_bin_add(GST_BIN(source.get()), jitterBuffer));
    QCOMPARE(sample(), Counted(7, 2));
    // One that it drops is lost instead of received, but neither count shrinks: the next packet makes up for it.
    const GStreamer::GstMessagePtr dropped =
        GStreamer::adoptMessage(gst_message_new_element(GST_OBJECT(jitterBuffer), gst_structure_new("drop-msg", "num-drop-on-latency", G_TYPE_UINT, 1u, nullptr)));
    PipelineStatsProbe::noteElementMessage(dropped.get());
    QCOMPARE(sample(), Counted(7, 3));
    QCOMPARE(push(makeRtpPacket(109, 63000, 700)), GST_FLOW_NOT_LINKED);
    QCOMPARE(sample(), Counted(7, 3));
    QCOMPARE(push(makeRtpPacket(110, 72000, 800)), GST_FLOW_NOT_LINKED);
    QCOMPARE(sample(), Counted(8, 3));
}

void GstVideoReceiverComponentsTest::_testTagsDisplayOrientation_data()
{
    QTest::addColumn<QString>("caps");
    QTest::addColumn<QList<QByteArray>>("units");  // hex; a leading '-' marks a delta unit
    QTest::addColumn<QStringList>("tags");         // pushed by then

    const QString h264 = QStringLiteral("video/x-h264,stream-format=byte-stream,alignment=au");
    const QString avc = QStringLiteral("video/x-h264,stream-format=avc,alignment=au,codec_data=(buffer)01640014ffe0");
    const QString h265 = QStringLiteral("video/x-h265,stream-format=byte-stream,alignment=au");
    const QByteArray idr = "00000165888400";
    const QByteArray delta = "-000001419a2400";
    const QByteArray turned = "000001062f0308000980";
    const QString left = QStringLiteral("rotate-270");
    const QString upright = QStringLiteral("rotate-0");

    QTest::newRow("no message") << h264 << QList<QByteArray>{idr, delta} << QStringList{};
    QTest::newRow("repeated at each keyframe") << h264 << QList<QByteArray>{turned + idr, delta, turned + idr} << QStringList{left, left};
    QTest::newRow("until a sequence without one") << h264 << QList<QByteArray>{turned + idr, delta, idr} << QStringList{left, upright};
    // An I-frame that isn't an IDR doesn't start a sequence, but a decoder can start there.
    QTest::newRow("through a recovery point") << h264 << QList<QByteArray>{turned + idr, "000001619a2400"} << QStringList{left, left};
    QTest::newRow("changed within a sequence")
        << h264
        << QList<QByteArray>{idr,
                             "-000001062f0310000980"
                             "000001419a2400"}
        << QStringList{QStringLiteral("rotate-180")};
    QTest::newRow("cancelled") << h264
                               << QList<QByteArray>{turned + idr,
                                                    "-000001062f01c080"
                                                    "000001419a2400"}
                               << QStringList{left, upright};
    QTest::newRow("top to bottom") << h264 << QList<QByteArray>{"000001062f0320000980" + idr} << QStringList{QStringLiteral("flip-rotate-180")};
    // Whose payload, 00 00 01 aa, takes a byte more in the stream.
    QTest::newRow("behind another message") << h264 << QList<QByteArray>{"00000106050400000301aa2f0308000980" + idr} << QStringList{left};
    QTest::newRow("cut short") << h264 << QList<QByteArray>{"000001062f0308" + idr} << QStringList{};
    QTest::newRow("length-prefixed") << avc << QList<QByteArray>{"00000007062f0308000980" "0000000465888400", "-00000004419a2400"} << QStringList{left};
    // A CRA picture goes on with the sequence, and an IDR one starts another.
    QTest::newRow("h265") << h265 << QList<QByteArray>{"0000014e012f0308001880" "0000012601af", "-0000010201d0", "0000012a01af", "0000012601af"}
                          << QStringList{left, left, upright};
}

void GstVideoReceiverComponentsTest::_testTagsDisplayOrientation()
{
    QFETCH(QString, caps);
    QFETCH(QList<QByteArray>, units);
    QFETCH(QStringList, tags);

    GSTTEST_REQUIRE_GSTREAMER();

    GstTest::TestPipeline pipeline;
    QVERIFY2(pipeline.launch(QStringLiteral("appsrc name=src format=time ! fakesink name=sink sync=false")), qPrintable(pipeline.error()));
    const GStreamer::GstElementPtr source = pipeline.element("src");
    const GStreamer::GstCapsPtr streamCaps = GStreamer::adoptCaps(gst_caps_from_string(qPrintable(caps)));
    gst_app_src_set_caps(GST_APP_SRC(source.get()), streamCaps.get());
    const GStreamer::GstPadPtr sourcePad = GStreamer::adoptPad(gst_element_get_static_pad(source.get(), "src"));
    GStreamer::tagDisplayOrientation(sourcePad.get());

    // Read once the stream has ended.
    QStringList pushed;
    const auto noteTag = [](GstPad*, GstPadProbeInfo* info, gpointer data) {
        GstEvent* const event = GST_PAD_PROBE_INFO_EVENT(info);
        if (GST_EVENT_TYPE(event) == GST_EVENT_TAG) {
            GstTagList* list = nullptr;
            gst_event_parse_tag(event, &list);
            const gchar* orientation = nullptr;
            (void) gst_tag_list_peek_string_index(list, GST_TAG_IMAGE_ORIENTATION, 0, &orientation);
            static_cast<QStringList*>(data)->append(QString::fromUtf8(orientation));
        }
        return GST_PAD_PROBE_OK;
    };
    const GStreamer::GstPadPtr sinkPad = GStreamer::adoptPad(gst_element_get_static_pad(pipeline.element("sink").get(), "sink"));
    GStreamer::PadProbe tagProbe;
    QVERIFY(tagProbe.add(sinkPad.get(), GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM, noteTag, &pushed));

    QVERIFY(pipeline.play());
    for (const QByteArray& unit : units) {
        const QByteArray bytes = QByteArray::fromHex(unit);
        GstBuffer* const buffer = gst_buffer_new_memdup(bytes.constData(), static_cast<gsize>(bytes.size()));
        if (unit.startsWith('-')) {
            GST_BUFFER_FLAG_SET(buffer, GST_BUFFER_FLAG_DELTA_UNIT);
        }
        QCOMPARE(gst_app_src_push_buffer(GST_APP_SRC(source.get()), buffer), GST_FLOW_OK);
    }
    QCOMPARE(gst_app_src_end_of_stream(GST_APP_SRC(source.get())), GST_FLOW_OK);
    const QString failure = pipeline.runToEos();
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
    QCOMPARE(pushed, tags);
}

void GstVideoReceiverComponentsTest::_testHintsFrameOrder_data()
{
    QTest::addColumn<QString>("caps");
    QTest::addColumn<bool>("hinted");

    QTest::newRow("h264") << QStringLiteral("video/x-h264,stream-format=byte-stream,alignment=au") << true;
    QTest::newRow("length-prefixed") << QStringLiteral("video/x-h264,stream-format=avc,alignment=au,codec_data=(buffer)01640014ffe0") << false;
    QTest::newRow("h265") << QStringLiteral("video/x-h265,stream-format=byte-stream,alignment=au") << false;
}

void GstVideoReceiverComponentsTest::_testHintsFrameOrder()
{
    QFETCH(QString, caps);
    QFETCH(bool, hinted);

    GSTTEST_REQUIRE_GSTREAMER();

    GstTest::TestPipeline pipeline;
    QVERIFY2(pipeline.launch(QStringLiteral("appsrc name=src format=time ! fakesink name=sink sync=false enable-last-sample=true")), qPrintable(pipeline.error()));
    const GStreamer::GstElementPtr source = pipeline.element("src");
    const GStreamer::GstCapsPtr streamCaps = GStreamer::adoptCaps(gst_caps_from_string(qPrintable(caps)));
    gst_app_src_set_caps(GST_APP_SRC(source.get()), streamCaps.get());
    const GStreamer::GstPadPtr sourcePad = GStreamer::adoptPad(gst_element_get_static_pad(source.get(), "src"));
    GStreamer::hintFrameOrder(sourcePad.get(), H264FrameOrderHint::FrameBuffers::OneSpare);

    const auto contentOf = [](GstBuffer* buffer) {
        QByteArray bytes(static_cast<qsizetype>(gst_buffer_get_size(buffer)), Qt::Uninitialized);
        (void) gst_buffer_extract(buffer, 0, bytes.data(), static_cast<gsize>(bytes.size()));
        return bytes;
    };
    const QByteArray unit = QByteArray::fromHex(
        "000000016764001face4014016e4"
        "00000165888400");
    const QByteArray hintedUnit = QByteArray::fromHex(
        "000000016764001face4014016e807840212c0"
        "00000165888400");
    // Kept, as the pipeline's recording branch does.
    GstBuffer* const shared = gst_buffer_new_memdup(unit.constData(), static_cast<gsize>(unit.size()));
    const auto dropShared = qScopeGuard([shared] { gst_buffer_unref(shared); });
    GST_BUFFER_PTS(shared) = GST_SECOND;

    QVERIFY(pipeline.play());
    QCOMPARE(gst_app_src_push_buffer(GST_APP_SRC(source.get()), gst_buffer_ref(shared)), GST_FLOW_OK);
    QCOMPARE(gst_app_src_end_of_stream(GST_APP_SRC(source.get())), GST_FLOW_OK);
    const QString failure = pipeline.runToEos();
    QVERIFY2(failure.isEmpty(), qPrintable(failure));

    GstSample* sample = nullptr;
    g_object_get(pipeline.element("sink").get(), "last-sample", &sample, nullptr);
    QVERIFY(sample);
    const auto dropSample = qScopeGuard([sample] { gst_sample_unref(sample); });
    GstBuffer* const buffer = gst_sample_get_buffer(sample);
    QCOMPARE(contentOf(buffer).toHex(), (hinted ? hintedUnit : unit).toHex());
    QCOMPARE(GST_BUFFER_PTS(buffer), GST_BUFFER_PTS(shared));
    QCOMPARE(contentOf(shared).toHex(), unit.toHex());
}

void GstVideoReceiverComponentsTest::_testDrainsAfterEachH265Frame_data()
{
    QTest::addColumn<QString>("caps");
    QTest::addColumn<bool>("assumeInOrder");
    QTest::addColumn<QString>("frames");  // each K (keyframe) or P (delta frame), then its presentation time
    QTest::addColumn<QString>("passed");  // F for a frame, D for a drain

    // x265's, of a stream without B-frames and of one with them.
    const QString h265 = QStringLiteral("video/x-h265");
    const QString inOrder = QStringLiteral(
        "video/"
        "x-h265,codec_data=(buffer)"
        "0101600000009000000000003cf000fcfdf8f800000f03a00001001840010c01ffff01600000030090000003000003003c928090a10001002942010101600000030090000003000003003ca00a080f16592a4932bc"
        "05a020000003002000000303c1a2000100074401c172b46240");
    const QString reordering = QStringLiteral(
        "video/"
        "x-h265,codec_data=(buffer)"
        "0101600000009000000000003cf000fcfdf8f800000f03a00001001840010c01ffff01600000030090000003000003003c959409a10001002a42010101600000030090000003000003003ca00a080f16595964932b"
        "c05a020000030002000003003c10a2000100074401c172b46240");
    QTest::newRow("assumed in order") << h265 << true << QStringLiteral("K0 P1 P2") << QStringLiteral("FDFDFD");
    QTest::newRow("assumed, though told of reordering") << reordering << true << QStringLiteral("K0 P1 P2") << QStringLiteral("FDFDFD");
    QTest::newRow("reordered") << h265 << true << QStringLiteral("K0 P3 P1 P2 K4 P5") << QStringLiteral("FDFDFFFF");
    QTest::newRow("starts over") << h265 << true << QStringLiteral("K5 P6 K0 P1") << QStringLiteral("FDFDFDFD");
    QTest::newRow("told in order") << inOrder << false << QStringLiteral("K0 P1 P2") << QStringLiteral("FDFDFD");
    QTest::newRow("told of reordering") << reordering << false << QStringLiteral("K0 P1 P2") << QStringLiteral("FFF");
    QTest::newRow("untold") << h265 << false << QStringLiteral("K0 P1") << QStringLiteral("FF");
    QTest::newRow("h264") << QStringLiteral("video/x-h264") << true << QStringLiteral("K0 P1") << QStringLiteral("FF");
}

void GstVideoReceiverComponentsTest::_testDrainsAfterEachH265Frame()
{
    QFETCH(QString, caps);
    QFETCH(bool, assumeInOrder);
    QFETCH(QString, frames);
    QFETCH(QString, passed);

    GSTTEST_REQUIRE_GSTREAMER();

    // identity in the decoder's place passes on what it is given.
    GstTest::TestPipeline pipeline;
    QVERIFY2(pipeline.launch(QStringLiteral("appsrc name=src format=time ! identity name=decoder ! fakesink name=sink sync=false")), qPrintable(pipeline.error()));
    const GStreamer::GstElementPtr source = pipeline.element("src");
    const GStreamer::GstCapsPtr streamCaps = GStreamer::adoptCaps(gst_caps_from_string(qPrintable(caps)));
    gst_app_src_set_caps(GST_APP_SRC(source.get()), streamCaps.get());
    GStreamer::drainAfterEachH265Frame(pipeline.element("decoder").get(), assumeInOrder);

    // Read once the stream has ended.
    QString seen;
    const auto note = [](GstPad*, GstPadProbeInfo* info, gpointer data) {
        gboolean still = FALSE;
        if ((GST_PAD_PROBE_INFO_TYPE(info) & GST_PAD_PROBE_TYPE_BUFFER) != 0) {
            static_cast<QString*>(data)->append(u'F');
        } else if (gst_video_event_parse_still_frame(GST_PAD_PROBE_INFO_EVENT(info), &still) && still) {
            static_cast<QString*>(data)->append(u'D');
        }
        return GST_PAD_PROBE_OK;
    };
    const GStreamer::GstPadPtr sinkPad = GStreamer::adoptPad(gst_element_get_static_pad(pipeline.element("sink").get(), "sink"));
    GStreamer::PadProbe probe;
    QVERIFY(probe.add(sinkPad.get(), static_cast<GstPadProbeType>(GST_PAD_PROBE_TYPE_BUFFER | GST_PAD_PROBE_TYPE_EVENT_DOWNSTREAM), note, &seen));

    QVERIFY(pipeline.play());
    for (const QString& frame : frames.split(u' ')) {
        GstBuffer* const buffer = gst_buffer_new_allocate(nullptr, 1, nullptr);
        GST_BUFFER_PTS(buffer) = frame.sliced(1).toULongLong() * GST_SECOND;
        if (frame.startsWith(u'P')) {
            GST_BUFFER_FLAG_SET(buffer, GST_BUFFER_FLAG_DELTA_UNIT);
        }
        QCOMPARE(gst_app_src_push_buffer(GST_APP_SRC(source.get()), buffer), GST_FLOW_OK);
    }
    QCOMPARE(gst_app_src_end_of_stream(GST_APP_SRC(source.get())), GST_FLOW_OK);
    const QString failure = pipeline.runToEos();
    QVERIFY2(failure.isEmpty(), qPrintable(failure));
    QCOMPARE(seen, passed);
}

void GstVideoReceiverComponentsTest::_testRecordingContainerHoldsCodec_data()
{
    QTest::addColumn<QString>("caps");
    QTest::addColumn<int>("format");
    QTest::addColumn<int>("container");

    const int mkv = int(VideoReceiver::FileFormat::Mkv);
    const int mov = int(VideoReceiver::FileFormat::Mov);
    const int mp4 = int(VideoReceiver::FileFormat::Mp4);

    struct Codec
    {
        const char* name;
        const char* caps;
        int inMov;
        int inMp4;
    };

    // The codecs a stream can bring, as the source bins hand them on: H.264 and H.265 in the byte-stream layout,
    // which no muxer takes as it is, the others as their parsers give them.
    const Codec codecs[] = {
        {"H.264", "video/x-h264, stream-format=(string)byte-stream, alignment=(string)au", mov, mp4},
        {"H.265", "video/x-h265, stream-format=(string)byte-stream, alignment=(string)au", mov, mp4},
        {"AV1", "video/x-av1, stream-format=(string)obu-stream, alignment=(string)tu", mov, mp4},
        {"VP9", "video/x-vp9, profile=(string)0, chroma-format=(string)4:2:0", mov, mp4},
        {"MPEG-4", "video/mpeg, mpegversion=(int)4, systemstream=(boolean)false, parsed=(boolean)true", mov, mp4},
        {"VP8", "video/x-vp8, width=(int)320, height=(int)240", mov, mkv},
        {"MJPEG", "image/jpeg, parsed=(boolean)true, width=(int)320, height=(int)240", mov, mkv},
        {"MPEG-2", "video/mpeg, mpegversion=(int)2, systemstream=(boolean)false, parsed=(boolean)true", mkv, mkv},
        {"a codec no container holds", "video/x-qgc-test", kNoContainer, kNoContainer},
    };
    for (const Codec& codec : codecs) {
        const QString caps = QString::fromLatin1(codec.caps);
        const int inMkv = (codec.inMp4 == kNoContainer) ? kNoContainer : mkv;
        QTest::addRow("%s asked for in MKV", codec.name) << caps << mkv << inMkv;
        QTest::addRow("%s asked for in MOV", codec.name) << caps << mov << codec.inMov;
        QTest::addRow("%s asked for in MP4", codec.name) << caps << mp4 << codec.inMp4;
    }
    // Nothing known of the stream yet: as asked for.
    QTest::newRow("any caps") << QStringLiteral("ANY") << mp4 << mp4;
}

void GstVideoReceiverComponentsTest::_testRecordingContainerHoldsCodec()
{
    QFETCH(QString, caps);
    QFETCH(int, format);
    QFETCH(int, container);

    GSTTEST_REQUIRE_GSTREAMER();
    GSTTEST_SKIP_UNLESS_FACTORIES("matroskamux", "qtmux", "mp4mux");

    const GStreamer::GstCapsPtr inputCaps = GStreamer::adoptCaps(gst_caps_from_string(caps.toLatin1().constData()));
    QVERIFY(inputCaps);
    const std::optional<VideoReceiver::FileFormat> chosen = GStreamer::RecordingSink::containerFor(static_cast<VideoReceiver::FileFormat>(format), inputCaps.get());
    QCOMPARE(chosen ? int(*chosen) : kNoContainer, container);

    // The file sink of the container chosen links to a stream of these caps, as the recording will.
    if (!chosen || gst_caps_is_any(inputCaps.get())) {
        return;
    }
    const GStreamer::GstElementPtr source = GStreamer::makeElement("capsfilter");
    QVERIFY(source);
    g_object_set(source.get(), "caps", inputCaps.get(), nullptr);
    const GStreamer::GstElementPtr sink = GStreamer::RecordingSink::create(QStringLiteral("recording-test"), *chosen, inputCaps.get()).bin;
    QVERIFY(sink);
    QVERIFY(gst_element_link(source.get(), sink.get()));
}

void GstVideoReceiverComponentsTest::_testRecordingNamesCodecNoContainerHolds()
{
    GSTTEST_REQUIRE_GSTREAMER();
    GSTTEST_SKIP_UNLESS_FACTORIES("appsrc", "matroskamux", "mp4mux");

    struct Listener final : RecordingBranch::Listener
    {
        void onRecordingFileOpened(const QString& /*file*/) override {}

        void onRecordingFileClosed(const QString& /*file*/, const QString& /*error*/) override {}

        void onRecordingFailed(const QString& /*file*/, const QString& error, bool /*fileOpened*/) override { failures.append(error); }

        void onRecordingNeedsNewFile(const QString& /*file*/) override {}

        void onRecordingNeedsFormat(const QString& /*file*/, VideoReceiver::FileFormat /*format*/) override { ++formatsAsked; }

        QStringList failures;
        int formatsAsked = 0;
    } listener;

    GstTest::TestPipeline pipeline;
    QVERIFY2(pipeline.launch(QStringLiteral("appsrc name=src caps=video/x-qgc-test ! tee name=tee")), qPrintable(pipeline.error()));
    const GStreamer::GstElementPtr tee = pipeline.element("tee");
    const PipelineDotDumper dotDumper;
    const BranchContext context{
        .pipeline = pipeline.get(),
        .tee = tee.get(),
        .redactedUri = QStringLiteral("test"),
        .dotDumper = &dotDumper,
        .watchdog = nullptr,
        .post = [](std::function<void()> task) { task(); },
    };
    RecordingBranch branch(context, listener);
    // Before the branch goes, which takes its pipeline to be stopped.
    const auto stopPipeline = qScopeGuard([&pipeline] { (void) gst_element_set_state(pipeline.get(), GST_STATE_NULL); });
    QVERIFY(branch.build());
    QVERIFY(pipeline.play());
    // The stream's first frame brings its caps to the branch's closed valve.
    QCOMPARE(gst_app_src_push_buffer(GST_APP_SRC(pipeline.element("src").get()), gst_buffer_new_allocate(nullptr, 16, nullptr)), GST_FLOW_OK);
    const GStreamer::GstPadPtr valveSrc = GStreamer::adoptPad(gst_element_get_static_pad(branch.valve(), "src"));
    QVERIFY_TRUE_WAIT(gst_pad_has_current_caps(valveSrc.get()), TestTimeout::mediumMs());
    branch.onSourceStreaming();

    // Told as it is, where the muxer would only refuse the stream: no other container is worth asking for.
    const QString file = tempFilePath(QStringLiteral("unknown.mp4"));
    branch.setRequest(RecordingBranch::Request{.file = file, .format = VideoReceiver::FileFormat::Mp4});
    QCOMPARE(listener.failures.size(), 1);
    QVERIFY2(listener.failures.constFirst().contains(QLatin1String("video/x-qgc-test")), qPrintable(listener.failures.constFirst()));
    QCOMPARE(listener.formatsAsked, 0);
    QVERIFY(!QFile::exists(file));
}

UT_REGISTER_TEST(GstVideoReceiverComponentsTest)
