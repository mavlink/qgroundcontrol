#include "GstSourceFactoryHarnessTest.h"

#include <algorithm>
#include <utility>

#include <gst/check/gstharness.h>
#include <gst/gst.h>
#include <gst/video/video-event.h>

#include <QtCore/QList>
#include <QtCore/QScopeGuard>
#include <QtCore/QtEndian>

#include "GStreamerHelpers.h"
#include "GStreamerTestHelpers.h"
#include "GstH26xSetup.h"
#include "GstScoped.h"

namespace {

/// RTP packets of @p units, payloaded by @p harness from the given unit on, PTS at 30 fps.
QList<GstBuffer*> payload(GstHarness* harness, const QList<GstTest::AccessUnit>& units, qsizetype first, qsizetype count)
{
    for (qsizetype i = first; i < first + count; ++i) {
        GstBuffer* const buffer = gst_buffer_new_memdup(units.at(i).bytes.constData(), static_cast<gsize>(units.at(i).bytes.size()));
        GST_BUFFER_PTS(buffer) = i * (GST_SECOND / GstTest::kStreamFrameRate);
        (void) gst_harness_push(harness, buffer);
    }
    QList<GstBuffer*> packets;
    while (GstBuffer* const packet = gst_harness_try_pull(harness)) {
        packets.append(packet);
    }
    return packets;
}

/// An identity element whose src pad stands in for a depayloader's: gated, with @p caps sent.
class GatedStream
{
public:
    explicit GatedStream(const char* caps)
        : _harness(gst_harness_new("identity"))
    {
        gst_harness_set_src_caps_str(_harness, caps);
        const GStreamer::GstPadPtr src = GStreamer::adoptPad(gst_element_get_static_pad(_harness->element, "src"));
        GStreamer::SourceFactory::gateOnParameterSets(src.get(), false);
    }

    ~GatedStream() { gst_harness_teardown(_harness); }

    GatedStream(const GatedStream&) = delete;
    GatedStream& operator=(const GatedStream&) = delete;

    GstFlowReturn push(const QByteArray& bytes, GstClockTime pts) const
    {
        GstBuffer* const buffer = gst_buffer_new_memdup(bytes.constData(), static_cast<gsize>(bytes.size()));
        GST_BUFFER_PTS(buffer) = pts;
        return gst_harness_push(_harness, buffer);
    }

    guint passed() const { return gst_harness_buffers_received(_harness); }

    /// The bytes of the next buffer that passed the gate, and its PTS in @p pts; null when none did.
    QByteArray pull(GstClockTime* pts = nullptr) const
    {
        GstBuffer* const buffer = gst_harness_try_pull(_harness);
        if (!buffer) {
            return {};
        }
        QByteArray bytes(static_cast<qsizetype>(gst_buffer_get_size(buffer)), Qt::Uninitialized);
        (void) gst_buffer_extract(buffer, 0, bytes.data(), static_cast<gsize>(bytes.size()));
        if (pts) {
            *pts = GST_BUFFER_PTS(buffer);
        }
        gst_buffer_unref(buffer);
        return bytes;
    }

private:
    GstHarness* const _harness;
};

}  // namespace

void GstSourceFactoryHarnessTest::_testParameterSetGateHoldsUntilCompleteSet()
{
    const QByteArray aud = QByteArray::fromHex("0000000109f0");
    const QByteArray sps = QByteArray::fromHex("0000000167640014acd9");
    const QByteArray pps = QByteArray::fromHex("0000000168ebe3cb");
    const QByteArray idr = QByteArray::fromHex("0000000165888400");
    const QByteArray delta = QByteArray::fromHex("00000001419a2400");

    const GatedStream stream("video/x-h264, stream-format=(string)byte-stream, alignment=(string)nal");

    // A late join whose first keyframe lost its PPS (and IDR): nothing may pass on an SPS alone.
    for (const QByteArray& nal : {aud, sps, delta, delta, aud, sps}) {
        QCOMPARE(stream.push(nal, GST_SECOND), GST_FLOW_OK);
    }
    QCOMPARE(stream.passed(), 0U);

    QCOMPARE(stream.push(pps, 2 * GST_SECOND), GST_FLOW_OK);
    QCOMPARE(stream.passed(), 0U);
    QCOMPARE(stream.push(idr, 3 * GST_SECOND), GST_FLOW_OK);
    QCOMPARE(stream.push(delta, 4 * GST_SECOND), GST_FLOW_OK);

    QCOMPARE(stream.passed(), 2U);
    GstClockTime firstPts = GST_CLOCK_TIME_NONE;
    QCOMPARE(stream.pull(&firstPts), sps + pps + idr);
    QCOMPARE(firstPts, 3 * GST_SECOND);
    QCOMPARE(stream.pull(), delta);
}

void GstSourceFactoryHarnessTest::_testParameterSetGatePassesLengthPrefixedOutput()
{
    const GatedStream stream("video/x-h264, stream-format=(string)avc, alignment=(string)au");

    // avc carries its parameter sets in codec_data, so its first slice passes as is.
    const QByteArray lengthPrefixedSlice = QByteArray::fromHex("000000044188a5f0");
    QCOMPARE(stream.push(lengthPrefixedSlice, 0), GST_FLOW_OK);
    QCOMPARE(stream.pull(), lengthPrefixedSlice);
}

void GstSourceFactoryHarnessTest::_testParameterSetGateOnDepayloadedStream_data()
{
    QTest::addColumn<QString>("resource");
    QTest::addColumn<bool>("h265");
    QTest::addColumn<QList<int>>("parameterSets");

    QTest::newRow("h264") << QString::fromLatin1(GstTest::kH264Stream) << false << QList<int>{7, 8};
    QTest::newRow("h265") << QString::fromLatin1(GstTest::kH265Stream) << true << QList<int>{32, 33, 34};
}

void GstSourceFactoryHarnessTest::_testParameterSetGateOnDepayloadedStream()
{
    QFETCH(QString, resource);
    QFETCH(bool, h265);
    QFETCH(QList<int>, parameterSets);

    const char* const codec = h265 ? "h265" : "h264";
    GSTTEST_SKIP_UNLESS_FACTORIES("appsrc", "appsink");
    QString loadError;
    const QList<GstTest::AccessUnit> units = GstTest::loadAccessUnits(resource, &loadError);
    QVERIFY2(units.size() > 5, qPrintable(loadError));
    QVERIFY(units.at(0).keyframe && !units.at(1).keyframe && units.at(5).keyframe);

    GstHarness* const payloader = gst_harness_new(h265 ? "rtph265pay" : "rtph264pay");
    const auto teardownPayloader = qScopeGuard([payloader] { gst_harness_teardown(payloader); });
    g_object_set(payloader->element, "config-interval", -1, "pt", 96, nullptr);
    gst_harness_set_src_caps_str(payloader, qPrintable(QStringLiteral("video/x-%1,stream-format=byte-stream,alignment=au").arg(QLatin1String(codec))));
    // A receiver joining mid-GOP: the rest of a GOP whose keyframe it missed, then the next keyframe.
    const QList<GstBuffer*> deltaPackets = payload(payloader, units, 1, 4);
    const QList<GstBuffer*> keyframePackets = payload(payloader, units, 5, 1);
    QVERIFY(!deltaPackets.isEmpty() && !keyframePackets.isEmpty());

    GstHarness* const depayloader = gst_harness_new(h265 ? "rtph265depay" : "rtph264depay");
    const auto teardownDepayloader = qScopeGuard([depayloader] { gst_harness_teardown(depayloader); });
    gst_harness_set_sink_caps_str(depayloader, qPrintable(QStringLiteral("video/x-%1,stream-format=byte-stream,alignment=au").arg(QLatin1String(codec))));
    gst_harness_set_src_caps_str(
        depayloader, qPrintable(QStringLiteral("application/x-rtp,media=video,clock-rate=90000,encoding-name=%1").arg(QLatin1String(h265 ? "H265" : "H264"))));
    const GStreamer::GstPadPtr depayloaderSrc = GStreamer::adoptPad(gst_element_get_static_pad(depayloader->element, "src"));
    GStreamer::SourceFactory::gateOnParameterSets(depayloaderSrc.get(), h265);

    for (GstBuffer* const packet : deltaPackets) {
        QCOMPARE(gst_harness_push(depayloader, packet), GST_FLOW_OK);
    }
    QCOMPARE(gst_harness_buffers_received(depayloader), 0U);

    for (GstBuffer* const packet : keyframePackets) {
        QCOMPARE(gst_harness_push(depayloader, packet), GST_FLOW_OK);
    }
    GstBuffer* const first = gst_harness_try_pull(depayloader);
    QVERIFY2(first, "the keyframe never left the depayloader");
    GstMapInfo map;
    QVERIFY(gst_buffer_map(first, &map, GST_MAP_READ));
    const QList<int> types = GstTest::nalTypes(QByteArray(reinterpret_cast<const char*>(map.data), static_cast<qsizetype>(map.size)), h265);
    gst_buffer_unmap(first, &map);
    gst_buffer_unref(first);
    for (const int type : parameterSets) {
        QVERIFY2(types.contains(type), qPrintable(QStringLiteral("NAL type %1 missing from the first unit").arg(type)));
    }
}

void GstSourceFactoryHarnessTest::_testRepeatsKeyframeRequests_data()
{
    QTest::addColumn<QByteArray>("packets");
    QTest::addColumn<QByteArray>("requests");

    // A packet every 250 ms: 'K' a keyframe, 'p' another frame, '!' one ahead of which a keyframe is asked for, and
    // 'L' one that follows a lost packet. Below it the requests that went upstream with it.
    QTest::newRow("not asked") << QByteArray("KpppppppppppK") << QByteArray("             ");
    QTest::newRow("answered") << QByteArray("Kp!pKpppppppp") << QByteArray("  1          ");
    QTest::newRow("repeated until answered") << QByteArray("Kp!ppppppppKpppppp") << QByteArray("  1   1   1       ");
    QTest::newRow("given up") << QByteArray("K!pppppppppppppppppppppppp") << QByteArray(" 1   1   1   1            ");
    QTest::newRow("asked again") << QByteArray("K!pp!ppppK") << QByteArray(" 1  1   1 ");
    QTest::newRow("after loss") << QByteArray("KpLppppppKppppp") << QByteArray("  1    1       ");
}

void GstSourceFactoryHarnessTest::_testRepeatsKeyframeRequests()
{
    QFETCH(QByteArray, packets);
    QFETCH(QByteArray, requests);

    GstHarness* const depayloader = gst_harness_new("rtph264depay");
    const auto teardownDepayloader = qScopeGuard([depayloader] { gst_harness_teardown(depayloader); });
    GStreamer::SourceFactory::configureH26xRtpDepayloader(depayloader->element, true);
    gst_harness_set_sink_caps_str(depayloader, "video/x-h264,stream-format=byte-stream,alignment=au");
    gst_harness_set_src_caps_str(depayloader, "application/x-rtp,media=video,clock-rate=90000,encoding-name=H264,sprop-parameter-sets=(string)\"Z2QAFKzZ,aOvjyw==\"");
    const auto countRequests = [depayloader] {
        int count = 0;
        while (GstEvent* const event = gst_harness_try_pull_upstream_event(depayloader)) {
            count += gst_video_event_is_force_key_unit(event) ? 1 : 0;
            gst_event_unref(event);
        }
        return count;
    };
    (void) countRequests();

    QByteArray sent;
    quint16 sequence = 0;
    for (qsizetype i = 0; i < packets.size(); ++i) {
        const char kind = packets.at(i);
        sequence += (kind == 'L') ? 2 : 1;
        if (kind == '!') {
            QVERIFY(gst_harness_push_upstream_event(depayloader, gst_video_event_new_upstream_force_key_unit(GST_CLOCK_TIME_NONE, TRUE, 0)));
        }
        QByteArray packet =
            QByteArray::fromHex(
                "80e00000"
                "00000000"
                "12345678") +
            QByteArray::fromHex((kind == 'K') ? "65888400" : "419a2400");
        qToBigEndian(sequence, packet.data() + 2);
        qToBigEndian(static_cast<quint32>(i * (90000 / 4)), packet.data() + 4);
        GstBuffer* const buffer = gst_buffer_new_memdup(packet.constData(), static_cast<gsize>(packet.size()));
        GST_BUFFER_PTS(buffer) = static_cast<GstClockTime>(i) * (GST_SECOND / 4);
        if (kind == 'L') {
            GST_BUFFER_FLAG_SET(buffer, GST_BUFFER_FLAG_DISCONT);
        }
        QCOMPARE(gst_harness_push(depayloader, buffer), GST_FLOW_OK);
        // The depayloader may ask more than once over one loss.
        const int count = (kind == 'L') ? std::min(countRequests(), 1) : countRequests();
        sent.append((count == 0) ? ' ' : static_cast<char>('0' + count));
    }
    QCOMPARE(sent, requests);
}

void GstSourceFactoryHarnessTest::_testKeyframeRequestGoesAroundParser_data()
{
    QTest::addColumn<QString>("resource");
    QTest::addColumn<QByteArray>("codec");

    QTest::newRow("h264") << QString::fromLatin1(GstTest::kH264Stream) << QByteArray("h264");
    QTest::newRow("h265") << QString::fromLatin1(GstTest::kH265Stream) << QByteArray("h265");
}

void GstSourceFactoryHarnessTest::_testKeyframeRequestGoesAroundParser()
{
    QFETCH(QString, resource);
    QFETCH(QByteArray, codec);

    QString error;
    const QList<GstTest::AccessUnit> units = GstTest::loadAccessUnits(resource, &error);
    QVERIFY2(units.size() > 6, qPrintable(error));
    QVERIFY(units.at(5).keyframe);

    GstHarness* const parser = gst_harness_new((codec + "parse").constData());
    const auto teardownParser = qScopeGuard([parser] { gst_harness_teardown(parser); });
    GStreamer::SourceFactory::configureH26xParser(parser->element);
    gst_harness_set_src_caps_str(parser, ("video/x-" + codec + ",stream-format=byte-stream,alignment=au").constData());
    const auto push = [parser, &units](qsizetype index) {
        GstBuffer* const buffer = gst_buffer_new_memdup(units.at(index).bytes.constData(), static_cast<gsize>(units.at(index).bytes.size()));
        GST_BUFFER_PTS(buffer) = static_cast<GstClockTime>(index) * (GST_SECOND / GstTest::kStreamFrameRate);
        return gst_harness_push(parser, buffer);
    };
    // The keyframe requests among the events that @p pull takes off the harness, and of those the ones for all headers.
    const auto countRequests = [parser](GstEvent* (*pull)(GstHarness*) ) {
        std::pair<int, int> count;
        while (GstEvent* const event = pull(parser)) {
            gboolean allHeaders = FALSE;
            if (gst_video_event_is_force_key_unit(event)) {
                ++count.first;
                (void) gst_structure_get_boolean(gst_event_get_structure(event), "all-headers", &allHeaders);
            }
            count.second += allHeaders ? 1 : 0;
            gst_event_unref(event);
        }
        return count;
    };
    for (qsizetype i = 0; i < 3; ++i) {
        QCOMPARE(push(i), GST_FLOW_OK);
    }
    (void) countRequests(&gst_harness_try_pull_upstream_event);

    const GStreamer::GstPadPtr sink = GStreamer::adoptPad(GST_PAD(gst_object_ref(parser->sinkpad)));
    GStreamer::requestKeyframe(sink.get());
    QCOMPARE(countRequests(&gst_harness_try_pull_upstream_event), std::make_pair(1, 1));

    // A parser that kept the request would announce the next keyframe downstream.
    for (qsizetype i = 3; i < 7; ++i) {
        QCOMPARE(push(i), GST_FLOW_OK);
    }
    QVERIFY(gst_harness_buffers_received(parser) >= 6);
    QCOMPARE(countRequests(&gst_harness_try_pull_event).first, 0);
}

UT_REGISTER_TEST(GstSourceFactoryHarnessTest)
