#include "GStreamerTestHelpers.h"

#include <algorithm>
#include <atomic>

#include <gst/app/gstappsink.h>
#include <gst/app/gstappsrc.h>

#include <rhi/qrhi.h>
#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
#include <sys/mman.h>
#include <unistd.h>
#endif

#include <QtCore/QDeadlineTimer>
#include <QtCore/QFile>
#include <QtCore/QThread>
#include <QtNetwork/QTcpSocket>

#include "GStreamer.h"
#include "GStreamerDecoderRanks.h"
#include "GStreamerEnvironment.h"
#include "GStreamerLogging.h"
#include "GstSourceFactory.h"

namespace {

struct GstTestStubDecoder
{
    GstElement parent;
    // Zeroed by GObject, and accessed with its atomic operations
    gint flushed;
};

struct GstTestStubDecoderClass
{
    GstElementClass parentClass;
};

GstStaticPadTemplate s_stubDecoderSink = GST_STATIC_PAD_TEMPLATE("sink", GST_PAD_SINK, GST_PAD_ALWAYS, GST_STATIC_CAPS("video/x-h264"));
GstStaticPadTemplate s_stubDecoderSrc = GST_STATIC_PAD_TEMPLATE("src", GST_PAD_SRC, GST_PAD_ALWAYS, GST_STATIC_CAPS("video/x-raw"));

G_DEFINE_TYPE(GstTestStubDecoder, gst_test_stub_decoder, GST_TYPE_ELEMENT)

std::atomic<GstTest::StubDecoderFailure> s_stubDecoderFailure = GstTest::StubDecoderFailure::None;

GstFlowReturn stubDecoderChain([[maybe_unused]] GstPad* pad, GstObject* parent, GstBuffer* buffer)
{
    gst_buffer_unref(buffer);
    if (s_stubDecoderFailure.load() != GstTest::StubDecoderFailure::AtFirstFrame) {
        return GST_FLOW_OK;
    }
    GST_ELEMENT_ERROR(GST_ELEMENT(parent), STREAM, DECODE, ("Simulated hardware decoder failure"), (nullptr));
    return GST_FLOW_ERROR;
}

gboolean stubDecoderEvent(GstPad* pad, GstObject* parent, GstEvent* event)
{
    if (GST_EVENT_TYPE(event) == GST_EVENT_FLUSH_START) {
        g_atomic_int_set(&reinterpret_cast<GstTestStubDecoder*>(parent)->flushed, 1);
    }
    // Takes the stream's caps without passing them on: nothing ever leaves the decoder.
    if (GST_EVENT_TYPE(event) == GST_EVENT_CAPS) {
        gst_event_unref(event);
        const GstTest::StubDecoderFailure failure = s_stubDecoderFailure.load();
        if ((failure != GstTest::StubDecoderFailure::AtCaps) && (failure != GstTest::StubDecoderFailure::AtStop)) {
            return TRUE;
        }
        GST_ELEMENT_ERROR(GST_ELEMENT(parent), RESOURCE, FAILED, ("Simulated hardware decoder failure"), (nullptr));
        return FALSE;
    }
    return gst_pad_event_default(pad, parent, event);
}

GstStateChangeReturn stubDecoderChangeState(GstElement* element, GstStateChange transition)
{
    if ((transition == GST_STATE_CHANGE_PAUSED_TO_READY) && (s_stubDecoderFailure.load() == GstTest::StubDecoderFailure::AtStop)) {
        // Longer than any test waits for the next decoder's picture, but not forever: the thread that stops it is joined
        const QDeadlineTimer deadline(2 * TestTimeout::mediumDuration());
        while (!g_atomic_int_get(&reinterpret_cast<GstTestStubDecoder*>(element)->flushed) && !deadline.hasExpired()) {
            QThread::sleep(std::chrono::milliseconds(5));
        }
    }
    return GST_ELEMENT_CLASS(gst_test_stub_decoder_parent_class)->change_state(element, transition);
}

void gst_test_stub_decoder_class_init(GstTestStubDecoderClass* klass)
{
    GstElementClass* const elementClass = GST_ELEMENT_CLASS(klass);
    elementClass->change_state = stubDecoderChangeState;
    gst_element_class_add_static_pad_template(elementClass, &s_stubDecoderSink);
    gst_element_class_add_static_pad_template(elementClass, &s_stubDecoderSrc);
    gst_element_class_set_static_metadata(elementClass, "QGC test decoder", "Codec/Decoder/Video/Hardware", "Decodes nothing", "QGroundControl");
}

void gst_test_stub_decoder_init(GstTestStubDecoder* self)
{
    GstPad* const sink = gst_pad_new_from_static_template(&s_stubDecoderSink, "sink");
    gst_pad_set_chain_function(sink, stubDecoderChain);
    gst_pad_set_event_function(sink, stubDecoderEvent);
    (void) gst_element_add_pad(GST_ELEMENT(self), sink);
    (void) gst_element_add_pad(GST_ELEMENT(self), gst_pad_new_from_static_template(&s_stubDecoderSrc, "src"));
}

}  // namespace

namespace GstTest {

QString initGStreamer()
{
    if (gst_is_initialized()) {
        return {};
    }
    // Else GStreamer's own warnings go to stderr, where strict log checking doesn't see them
    GStreamer::redirectGLibLogging();
    (void) GStreamer::Environment::prepareEnvironment();

    GError* error = nullptr;
    if (!gst_init_check(nullptr, nullptr, &error)) {
        const GStreamer::GErrorPtr owned = GStreamer::adoptError(error);
        return QStringLiteral("GStreamer unavailable: %1").arg(owned ? QString::fromUtf8(owned->message) : QStringLiteral("unknown error"));
    }
    return {};
}

QString firstMissingFactory(std::initializer_list<const char*> names)
{
    for (const char* name : names) {
        if (!GStreamer::hasElementFactory(name)) {
            return QString::fromLatin1(name);
        }
    }
    return {};
}

QString errorText(GstMessage* message, bool withDetails)
{
    const auto [error, debug] = GStreamer::parseMessageError(message);
    const QString text = error ? QString::fromUtf8(error->message) : QStringLiteral("unknown error");
    return withDetails ? QStringLiteral("%1 (%2)").arg(text, debug ? QString::fromUtf8(debug.get()) : QString()) : text;
}

QString currentCapsString(GstPad* pad)
{
    const GStreamer::GstCapsPtr caps = GStreamer::adoptCaps(gst_pad_get_current_caps(pad));
    const GStreamer::GCharPtr text = GStreamer::adoptGChar(caps ? gst_caps_to_string(caps.get()) : nullptr);
    return text ? QString::fromUtf8(text.get()) : QString();
}

GstPadProbeReturn countBuffers([[maybe_unused]] GstPad* pad, [[maybe_unused]] GstPadProbeInfo* info, gpointer userData)
{
    static_cast<std::atomic<int>*>(userData)->fetch_add(1, std::memory_order_relaxed);
    return GST_PAD_PROBE_OK;
}

std::vector<GStreamer::GstElementPtr> childElements(GstBin* bin, bool recurse)
{
    std::vector<GStreamer::GstElementPtr> children;
    GstIterator* const it = recurse ? gst_bin_iterate_recurse(bin) : gst_bin_iterate_elements(bin);
    GValue item = G_VALUE_INIT;
    bool done = false;
    while (!done) {
        switch (gst_iterator_next(it, &item)) {
        case GST_ITERATOR_OK:
            children.push_back(GStreamer::adoptElement(GST_ELEMENT(g_value_dup_object(&item))));
            g_value_reset(&item);
            break;
        case GST_ITERATOR_RESYNC:
            children.clear();
            gst_iterator_resync(it);
            break;
        case GST_ITERATOR_ERROR:
        case GST_ITERATOR_DONE:
            done = true;
            break;
        }
    }
    g_value_unset(&item);
    gst_iterator_free(it);
    return children;
}

QStringList childFactoryNames(GstBin* bin, bool recurse)
{
    QStringList names;
    for (const GStreamer::GstElementPtr& child : childElements(bin, recurse)) {
        GstElementFactory* const factory = gst_element_get_factory(child.get());
        names << QString::fromUtf8(factory ? gst_plugin_feature_get_name(factory) : G_OBJECT_TYPE_NAME(child.get()));
    }
    names.sort();
    return names;
}

GStreamer::GstElementPtr findByFactory(GstElement* bin, const char* factoryName)
{
    if (!bin) {
        return {};
    }
    GstIterator* const it = gst_bin_iterate_all_by_element_factory_name(GST_BIN(bin), factoryName);
    GValue item = G_VALUE_INIT;
    GStreamer::GstElementPtr found;
    GstIteratorResult result = it ? gst_iterator_next(it, &item) : GST_ITERATOR_DONE;
    // Another thread added or removed an element meanwhile.
    while (result == GST_ITERATOR_RESYNC) {
        gst_iterator_resync(it);
        result = gst_iterator_next(it, &item);
    }
    if (result == GST_ITERATOR_OK) {
        found = GStreamer::adoptElement(GST_ELEMENT(g_value_dup_object(&item)));
    }
    g_value_unset(&item);
    if (it) {
        gst_iterator_free(it);
    }
    return found;
}

GstSample* makeVideoSample(GstVideoFormat format, int width, int height, GstVideoInfo* info)
{
    GstVideoInfo videoInfo;
    if (!gst_video_info_set_format(&videoInfo, format, static_cast<guint>(width), static_cast<guint>(height))) {
        return nullptr;
    }
    GstBuffer* const buffer = gst_buffer_new_allocate(nullptr, GST_VIDEO_INFO_SIZE(&videoInfo), nullptr);
    const GStreamer::GstCapsPtr caps = GStreamer::adoptCaps(gst_video_info_to_caps(&videoInfo));
    GstSample* const sample = gst_sample_new(buffer, caps.get(), nullptr, nullptr);
    gst_buffer_unref(buffer);
    if (info) {
        *info = videoInfo;
    }
    return sample;
}

void watchRelease(GstMiniObject* object, bool* released)
{
    gst_mini_object_weak_ref(object, [](gpointer data, GstMiniObject*) { *static_cast<bool*>(data) = true; }, released);
}

GStreamer::GstElementPtr createSource(const QString& uri, const GStreamer::SourceFactory::Config& config)
{
    GstElement* const bin = GStreamer::SourceFactory::create(uri, config);
    return GStreamer::adoptFloating(bin);
}

std::unique_ptr<QRhi> makeNullRhi()
{
    QRhiNullInitParams params;
    return std::unique_ptr<QRhi>(QRhi::create(QRhi::Null, &params));
}

#if defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
int makeMemfd(const QByteArray& bytes)
{
    const long page = sysconf(_SC_PAGESIZE);
    const off_t size = static_cast<off_t>(((bytes.size() + page - 1) / page) * page);
    const int fd = memfd_create("qgc-test", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0) {
        return -1;
    }
    if ((ftruncate(fd, size) != 0) || (pwrite(fd, bytes.constData(), size_t(bytes.size()), 0) != bytes.size())) {
        ::close(fd);
        return -1;
    }
    return fd;
}
#endif

QList<int> nalTypes(const QByteArray& data, bool h265)
{
    QList<int> types;
    for (qsizetype start = data.indexOf(QByteArrayView("\x00\x00\x01", 3)); (start >= 0) && (start + 3 < data.size());
         start = data.indexOf(QByteArrayView("\x00\x00\x01", 3), start + 3)) {
        const auto header = static_cast<quint8>(data.at(start + 3));
        types.append(h265 ? ((header >> 1) & 0x3F) : (header & 0x1F));
    }
    return types;
}

int countPlayableFrames(const QString& path, QString& failure, const char* chain, GstClockTime* firstPts)
{
    struct Played
    {
        std::atomic<int> frames{0};
        std::atomic<GstClockTime> firstPts{GST_CLOCK_TIME_NONE};
    } played;

    TestPipeline pipeline;
    if (!pipeline.launch(QStringLiteral("filesrc name=src ! %1 ! fakesink name=sink sync=false").arg(QLatin1StringView(chain)))) {
        failure = pipeline.error();
        return -1;
    }
    g_object_set(pipeline.element("src").get(), "location", QFile::encodeName(path).constData(), nullptr);
    const GStreamer::GstPadPtr sinkPad = GStreamer::adoptPad(gst_element_get_static_pad(pipeline.element("sink").get(), "sink"));
    (void) gst_pad_add_probe(
        sinkPad.get(), GST_PAD_PROBE_TYPE_BUFFER,
        [](GstPad*, GstPadProbeInfo* info, gpointer data) {
            auto* const seen = static_cast<Played*>(data);
            if (seen->frames.fetch_add(1, std::memory_order_relaxed) == 0) {
                seen->firstPts.store(GST_BUFFER_PTS(GST_PAD_PROBE_INFO_BUFFER(info)), std::memory_order_relaxed);
            }
            return GST_PAD_PROBE_OK;
        },
        &played, nullptr);

    if (!pipeline.play()) {
        failure = QStringLiteral("%1: demux pipeline failed to start").arg(path);
        return -1;
    }
    const QString error = pipeline.runToEos();
    if (!error.isEmpty()) {
        failure = QStringLiteral("%1: %2").arg(path, error);
        return -1;
    }
    if (firstPts) {
        *firstPts = played.firstPts.load(std::memory_order_relaxed);
    }
    return played.frames.load(std::memory_order_relaxed);
}

TestPipeline::TestPipeline(GstElement* pipeline)
    : _pipeline(GStreamer::adoptElement((pipeline && g_object_is_floating(pipeline)) ? GST_ELEMENT(gst_object_ref_sink(pipeline)) : pipeline))
{}

TestPipeline::~TestPipeline()
{
    if (_pipeline) {
        (void) gst_element_set_state(_pipeline.get(), GST_STATE_NULL);
    }
}

bool TestPipeline::launch(const QString& description)
{
    GError* rawError = nullptr;
    GstElement* const pipeline = gst_parse_launch(description.toUtf8().constData(), &rawError);
    const GStreamer::GErrorPtr error = GStreamer::adoptError(rawError);
    if (error || !pipeline) {
        _error = error ? QString::fromUtf8(error->message) : QStringLiteral("gst_parse_launch failed");
        if (pipeline) {
            gst_object_unref(gst_object_ref_sink(pipeline));
        }
        return false;
    }
    _pipeline = GStreamer::adoptFloating(pipeline);
    return true;
}

bool TestPipeline::launchInto(const QString& description, GstElement* sink)
{
    const GStreamer::GstElementPtr sinkOwner = sink ? GStreamer::adoptElement(GST_ELEMENT(gst_object_ref_sink(sink))) : GStreamer::GstElementPtr();
    if (!sinkOwner) {
        _error = QStringLiteral("no sink to launch into");
        return false;
    }
    const QString separator = QStringLiteral(" ! ");
    const qsizetype lastLink = description.lastIndexOf(separator);
    const QString lastItem = description.mid((lastLink < 0) ? 0 : (lastLink + separator.size())).trimmed();
    const bool filtered = (lastLink >= 0) && lastItem.startsWith(QLatin1String("video/x-raw"));
    const GStreamer::GstCapsPtr filter = filtered ? GStreamer::adoptCaps(gst_caps_from_string(lastItem.toUtf8().constData())) : GStreamer::GstCapsPtr();

    GError* rawError = nullptr;
    GstElement* const upstream = gst_parse_bin_from_description((filtered ? description.left(lastLink) : description).toUtf8().constData(), TRUE, &rawError);
    const GStreamer::GErrorPtr error = GStreamer::adoptError(rawError);
    if (error || !upstream || (filtered && !filter)) {
        _error = error ? QString::fromUtf8(error->message) : QStringLiteral("gst_parse_bin_from_description failed");
        if (upstream) {
            gst_object_unref(gst_object_ref_sink(upstream));
        }
        return false;
    }
    _pipeline = GStreamer::adoptFloating(gst_pipeline_new(nullptr));
    gst_bin_add_many(bin(), upstream, sink, nullptr);
    if (!gst_element_link_filtered(upstream, sink, filter.get())) {
        _error = QStringLiteral("the pipeline doesn't link to its sink");
        return false;
    }
    return true;
}

GStreamer::GstElementPtr TestPipeline::element(const char* name) const
{
    return GStreamer::adoptElement(gst_bin_get_by_name(bin(), name));
}

bool TestPipeline::play()
{
    return gst_element_set_state(_pipeline.get(), GST_STATE_PLAYING) != GST_STATE_CHANGE_FAILURE;
}

GStreamer::GstMessagePtr TestPipeline::waitForEosOrError(std::chrono::milliseconds timeout) const
{
    const GStreamer::GstBusPtr bus = GStreamer::adoptBus(gst_element_get_bus(_pipeline.get()));
    if (!bus) {
        return {};
    }
    return GStreamer::adoptMessage(gst_bus_timed_pop_filtered(bus.get(), clockTime(timeout), static_cast<GstMessageType>(GST_MESSAGE_EOS | GST_MESSAGE_ERROR)));
}

QString TestPipeline::runToEos(std::chrono::milliseconds timeout) const
{
    const GStreamer::GstMessagePtr message = waitForEosOrError(timeout);
    if (!message) {
        return QStringLiteral("timed out waiting for EOS");
    }
    return (GST_MESSAGE_TYPE(message.get()) == GST_MESSAGE_EOS) ? QString() : errorText(message.get());
}

SamplePtr TestPipeline::lastSample(const char* sinkName) const
{
    GstSample* sample = nullptr;
    if (const GStreamer::GstElementPtr sink = element(sinkName)) {
        g_object_get(sink.get(), "last-sample", &sample, nullptr);
    }
    return SamplePtr(sample);
}

SamplePtr TestPipeline::pullSample(const char* appsinkName, std::chrono::milliseconds timeout) const
{
    const GStreamer::GstElementPtr appsink = element(appsinkName);
    return SamplePtr(appsink ? gst_app_sink_try_pull_sample(GST_APP_SINK(appsink.get()), clockTime(timeout)) : nullptr);
}

QList<AccessUnit> loadAccessUnits(const QString& resource, QString* error)
{
    const auto fail = [error](const QString& why) {
        if (error) {
            *error = why;
        }
        return QList<AccessUnit>();
    };
    QFile file(resource);
    if (!file.open(QIODevice::ReadOnly)) {
        return fail(QStringLiteral("%1: %2").arg(resource, file.errorString()));
    }
    const QByteArray stream = file.readAll();
    const char* const codec = resource.endsWith(QLatin1String(".h265")) ? "h265" : "h264";

    TestPipeline pipeline;
    if (!pipeline.launch(QStringLiteral("appsrc name=src caps=video/x-%1,stream-format=byte-stream ! %1parse ! "
                                        "video/x-%1,stream-format=byte-stream,alignment=au ! "
                                        "appsink name=sink sync=false")
                             .arg(QLatin1String(codec)))) {
        return fail(pipeline.error());
    }
    const GStreamer::GstElementPtr src = pipeline.element("src");
    const GStreamer::GstElementPtr sink = pipeline.element("sink");
    if (!pipeline.play()) {
        return fail(QStringLiteral("%1: the parse pipeline did not start").arg(resource));
    }
    (void) gst_app_src_push_buffer(GST_APP_SRC(src.get()), gst_buffer_new_memdup(stream.constData(), static_cast<gsize>(stream.size())));
    (void) gst_app_src_end_of_stream(GST_APP_SRC(src.get()));

    QList<AccessUnit> units;
    while (GstSample* const sample = gst_app_sink_try_pull_sample(GST_APP_SINK(sink.get()), clockTime(TestTimeout::mediumDuration()))) {
        GstBuffer* const buffer = gst_sample_get_buffer(sample);
        GstMapInfo map;
        if (buffer && gst_buffer_map(buffer, &map, GST_MAP_READ)) {
            units.append({QByteArray(reinterpret_cast<const char*>(map.data), static_cast<qsizetype>(map.size)), !GST_BUFFER_FLAG_IS_SET(buffer, GST_BUFFER_FLAG_DELTA_UNIT)});
            gst_buffer_unmap(buffer, &map);
        }
        gst_sample_unref(sample);
    }
    if (!gst_app_sink_is_eos(GST_APP_SINK(sink.get())) || units.isEmpty() || !units.constFirst().keyframe) {
        return fail(QStringLiteral("%1: parsed %2 units, not a stream starting at a keyframe").arg(resource).arg(units.size()));
    }
    return units;
}

bool writeOriented(const QString& resource, const QString& file, int degrees, bool mirrored, const QByteArray& later)
{
    // The payload (type 47): no cancelling, the flips, the turn in 1/65536, a repetition period of 1, no extension.
    const quint32 payload = ((mirrored ? 1u : 0u) << 22) | (static_cast<quint32>(degrees * 65536 / 360) << 5) | (0b010u << 2) | 1u;
    const QByteArray sei = QByteArray::fromHex("000001062f03") + QByteArray::fromHex(QByteArray::number(payload, 16).rightJustified(6, '0')) + QByteArray::fromHex("80");
    QFile oriented(file);
    if (!oriented.open(QIODevice::WriteOnly)) {
        return false;
    }
    // In front of the unit's first slice: type 5 in a keyframe, 1 in others.
    const auto insertSei = [](QByteArray& unit, const QByteArray& message, char sliceType) {
        for (qsizetype i = 0; (i = unit.indexOf(QByteArrayView("\0\0\1", 3), i)) >= 0; i += 3) {
            if (((i + 3) < unit.size()) && ((unit.at(i + 3) & 0x1F) == sliceType)) {
                (void) unit.insert(i, message);
                return true;
            }
        }
        return false;
    };
    bool inserted = true;
    int sinceKeyframe = 0;
    const QList<AccessUnit> units = loadAccessUnits(resource);
    for (const AccessUnit& unit : units) {
        QByteArray bytes = unit.bytes;
        sinceKeyframe = unit.keyframe ? 0 : (sinceKeyframe + 1);
        if (unit.keyframe) {
            inserted = insertSei(bytes, sei, 5) && inserted;
        } else if ((sinceKeyframe == 2) && !later.isEmpty()) {
            inserted = insertSei(bytes, QByteArray::fromHex(later), 1) && inserted;
        }
        (void) oriented.write(bytes);
    }
    return !units.isEmpty() && inserted && oriented.flush();
}

FixtureRtpSender::FixtureRtpSender(const QString& resource)
    : _h265(resource.endsWith(QLatin1String(".h265")))
    , _units(loadAccessUnits(resource, &_error))
{}

FixtureRtpSender::~FixtureRtpSender() = default;

bool FixtureRtpSender::start(quint16 port)
{
    stop();
    if ((port == 0) || _units.isEmpty()) {
        return false;
    }
    {
        const std::lock_guard lock(_mutex);
        _next = 0;
        _pts = 0;
    }
    const char* const codec = _h265 ? "h265" : "h264";
    _pipeline = std::make_unique<TestPipeline>();
    // max-bytes keeps one unit queued, so switchTo() and holdKeyframes() apply to the next frame sent.
    if (!_pipeline->launch(QStringLiteral("appsrc name=src is-live=true format=time max-bytes=1 "
                                          "caps=video/x-%1,stream-format=byte-stream,alignment=au ! "
                                          "rtp%1pay name=pay config-interval=-1 pt=96 %3 ! "
                                          "udpsink host=127.0.0.1 port=%2 sync=true async=false")
                               .arg(QLatin1String(codec))
                               .arg(port)
                               .arg(_firstPacket))) {
        _error = _pipeline->error();
        return false;
    }
    const GStreamer::GstElementPtr source = _pipeline->element("src");
    const GStreamer::GstPadPtr sourcePad = GStreamer::adoptPad(gst_element_get_static_pad(source.get(), "src"));
    if (!sourcePad || !gst_pad_add_probe(sourcePad.get(), GST_PAD_PROBE_TYPE_BUFFER, countBuffers, &_frames, nullptr)) {
        return false;
    }
    const GStreamer::GstElementPtr udpSink = findByFactory(_pipeline->get(), "udpsink");
    const GStreamer::GstPadPtr rtpPad = GStreamer::adoptPad(udpSink ? gst_element_get_static_pad(udpSink.get(), "sink") : nullptr);
    if (!rtpPad || !gst_pad_add_probe(rtpPad.get(), static_cast<GstPadProbeType>(GST_PAD_PROBE_TYPE_BUFFER | GST_PAD_PROBE_TYPE_BUFFER_LIST), _dropProbe, this, nullptr)) {
        return false;
    }
    (void) g_signal_connect(source.get(), "need-data", G_CALLBACK(_needData), this);
    return _pipeline->play();
}

void FixtureRtpSender::stop()
{
    _pipeline.reset();
}

bool FixtureRtpSender::restartAfterSkipping(quint16 port, quint16 skipped)
{
    const GStreamer::GstElementPtr payloader = _pipeline ? _pipeline->element("pay") : GStreamer::GstElementPtr();
    if (!payloader) {
        return false;
    }
    // Later than the last one by less than the restart takes: timestamps ahead of the time that passed would have a
    // jitter buffer hold the packets back, and drop those beyond its latency.
    constexpr guint kTimestampStep = 90;
    guint lastSequenceNumber = 0;
    guint lastTimestamp = 0;
    g_object_get(payloader.get(), "seqnum", &lastSequenceNumber, "timestamp", &lastTimestamp, nullptr);
    _firstPacket = QStringLiteral("seqnum-offset=%1 timestamp-offset=%2").arg(static_cast<quint16>(lastSequenceNumber + skipped + 1)).arg(lastTimestamp + kTimestampStep);
    const bool started = start(port);
    _firstPacket.clear();
    return started;
}

bool FixtureRtpSender::switchTo(const QString& resource)
{
    if (resource.endsWith(QLatin1String(".h265")) != _h265) {
        _error = QStringLiteral("%1: not the codec being sent").arg(resource);
        return false;
    }
    QList<AccessUnit> units = loadAccessUnits(resource, &_error);
    if (units.isEmpty()) {
        return false;
    }
    const std::lock_guard lock(_mutex);
    _units = std::move(units);
    _next = 0;
    return true;
}

void FixtureRtpSender::holdKeyframes(bool hold)
{
    const std::lock_guard lock(_mutex);
    _keyframesHeld = hold;
}

GstPadProbeReturn FixtureRtpSender::_dropProbe([[maybe_unused]] GstPad* pad, [[maybe_unused]] GstPadProbeInfo* info, gpointer self)
{
    auto* const sender = static_cast<FixtureRtpSender*>(self);
    const int oneIn = sender->_dropOneIn.load(std::memory_order_relaxed);
    return ((oneIn > 0) && ((++sender->_rtpPushes % oneIn) == 0)) ? GST_PAD_PROBE_DROP : GST_PAD_PROBE_OK;
}

void FixtureRtpSender::_needData(GstElement* appsrc, [[maybe_unused]] guint length, gpointer self)
{
    auto* const sender = static_cast<FixtureRtpSender*>(self);
    GstBuffer* buffer = nullptr;
    {
        const std::lock_guard lock(sender->_mutex);
        for (qsizetype skipped = 0; sender->_keyframesHeld && sender->_units.at(sender->_next).keyframe && (skipped < sender->_units.size()); ++skipped) {
            sender->_next = (sender->_next + 1) % sender->_units.size();
        }
        const QByteArray& bytes = sender->_units.at(sender->_next).bytes;
        buffer = gst_buffer_new_memdup(bytes.constData(), static_cast<gsize>(bytes.size()));
        if (!sender->_units.at(sender->_next).keyframe) {
            GST_BUFFER_FLAG_SET(buffer, GST_BUFFER_FLAG_DELTA_UNIT);
        }
        GST_BUFFER_PTS(buffer) = sender->_pts;
        GST_BUFFER_DTS(buffer) = sender->_pts;
        GST_BUFFER_DURATION(buffer) = GST_SECOND / kStreamFrameRate;
        sender->_pts += GST_SECOND / kStreamFrameRate;
        sender->_next = (sender->_next + 1) % sender->_units.size();
    }
    (void) gst_app_src_push_buffer(GST_APP_SRC(appsrc), buffer);
}

DecoderRankSnapshot::DecoderRankSnapshot()
{
    GStreamer::forEachVideoDecoderFactory(GST_RANK_NONE, [this](GstElementFactory* factory) {
        auto* const feature = GST_PLUGIN_FEATURE(factory);
        _ranks.emplace_back(GStreamer::adoptFeature(GST_PLUGIN_FEATURE(gst_object_ref(feature))), gst_plugin_feature_get_rank(feature));
    });
}

DecoderRankSnapshot::~DecoderRankSnapshot()
{
    for (const auto& [feature, rank] : _ranks) {
        gst_plugin_feature_set_rank(feature.get(), rank);
    }
}

QHash<QByteArray, guint> videoDecoderRanks(std::optional<bool> hardware)
{
    QHash<QByteArray, guint> ranks;
    GStreamer::forEachVideoDecoderFactory(GST_RANK_NONE, [&](GstElementFactory* factory) {
        if (!hardware || (*hardware == GStreamer::isHardwareDecoderFactory(factory))) {
            GstPluginFeature* const feature = GST_PLUGIN_FEATURE(factory);
            ranks.insert(QByteArray(gst_plugin_feature_get_name(feature)), gst_plugin_feature_get_rank(feature));
        }
    });
    return ranks;
}

GStreamer::GstFeaturePtr registerStubDecoder(StubDecoderFailure failure)
{
    s_stubDecoderFailure.store(failure);
    if (!gst_element_register(nullptr, kStubDecoderName, GST_RANK_NONE, gst_test_stub_decoder_get_type())) {
        return nullptr;
    }
    return GStreamer::adoptFeature(gst_registry_lookup_feature(gst_registry_get(), kStubDecoderName));
}

FakeRtspServer::FakeRtspServer(const QByteArray& sdp)
    : _sdp(sdp)
{
    QObject::connect(&_server, &QTcpServer::newConnection, &_server, [this] {
        while (QTcpSocket* const socket = _server.nextPendingConnection()) {
            ++_connections;
            if (!_sdp.isEmpty() || !_refusal.isEmpty()) {
                QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket] { _serve(socket); });
            }
        }
    });
}

void FakeRtspServer::_serve(QTcpSocket* socket)
{
    QByteArray& pending = _pending[socket];
    pending += socket->readAll();
    for (qsizetype end = pending.indexOf("\r\n\r\n"); end >= 0; end = pending.indexOf("\r\n\r\n")) {
        const QList<QByteArray> lines = pending.left(end).split('\n');
        pending.remove(0, end + 4);

        const QList<QByteArray> requestLine = lines.first().trimmed().split(' ');
        const QByteArray method = requestLine.value(0);
        QByteArray cseq;
        for (const QByteArray& line : lines) {
            if (line.toLower().startsWith("cseq:")) {
                cseq = line.mid(5).trimmed();
            }
        }

        if (!_refusal.isEmpty()) {
            (void) socket->write("RTSP/1.0 " + _refusal + "\r\nCSeq: " + cseq + "\r\nWWW-Authenticate: Basic realm=\"QGC test\"\r\n\r\n");
            continue;
        }

        if (method == "SETUP") {
            _setupUrls.append(requestLine.value(1));
            continue;
        }

        QByteArray reply = "RTSP/1.0 200 OK\r\nCSeq: " + cseq + "\r\n";
        if (method == "OPTIONS") {
            reply += "Public: OPTIONS, DESCRIBE, SETUP, PLAY, TEARDOWN\r\n\r\n";
        } else if (method == "DESCRIBE") {
            reply += "Content-Base: " + uri().toUtf8() + "/\r\nContent-Type: application/sdp\r\nContent-Length: " + QByteArray::number(_sdp.size()) + "\r\n\r\n" + _sdp;
        } else {
            reply += "\r\n";
        }
        (void) socket->write(reply);
    }
}

}  // namespace GstTest
