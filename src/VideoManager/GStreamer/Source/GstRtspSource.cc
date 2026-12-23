#include "GstRtspSource.h"

#include <chrono>
#include <cstring>

#include <gst/rtsp/gstrtspmessage.h>
#include <gst/rtsp/gstrtsptransport.h>
#include <gst/rtsp/gstrtspurl.h>
#include <gst/sdp/gstsdpmessage.h>

// gdbusintrospection.h's `signals` member collides with Qt's `signals` keyword macro.
#pragma push_macro("signals")
#undef signals
#include <gio/gio.h>
#pragma pop_macro("signals")

#include <QtCore/QUrl>
#include <QtNetwork/QSslCertificate>

#include "QGCNetworkHelper.h"
#include "UdpReceiveBuffer.h"

namespace GStreamer::SourceFactory {

namespace {

// How long stopping waits for the TEARDOWN to be sent and answered, where rtspsrc's 100 ms cuts it short on a slow
// link and leaves the camera streaming until the session times out. A camera that is gone holds each stop up for this
// long, which has to stay well within the 2 s a receiver being destroyed gives its pipeline to stop.
constexpr guint64 kRtspTeardownTimeoutNs = GST_SECOND;

// Fixed rtx timing instead of the auto(-1) heuristic, which can stack retries and balloon playout
// latency: bounded recovery latency over a lossy RF link.
constexpr int kRtxDelayMs = 25;
// One retry after the first request: at most two requests for a packet.
constexpr int kRtxMaxRetries = 1;

/// @p data: non-null to set the retransmission timing.
void configureRtspJitterBuffer([[maybe_unused]] GstElement* manager, GstElement* jitterBuffer, [[maybe_unused]] guint session, [[maybe_unused]] guint ssrc, gpointer data)
{
    reportDroppedPackets(jitterBuffer);
    if (data) {
        g_object_set(jitterBuffer, "rtx-delay", kRtxDelayMs, "rtx-max-retries", kRtxMaxRetries, nullptr);
    }
}

/// @p data: passed on to configureRtspJitterBuffer().
void connectRtspJitterBufferPolicy([[maybe_unused]] GstElement* rtspsrc, GstElement* manager, gpointer data)
{
    // rtspsrc picks rtpdec instead of rtpbin for RealMedia; only rtpbin exposes its jitterbuffers.
    if (g_signal_lookup("new-jitterbuffer", G_OBJECT_TYPE(manager)) == 0) {
        return;
    }
    (void) g_signal_connect(manager, "new-jitterbuffer", G_CALLBACK(configureRtspJitterBuffer), data);
}

// Runs before SETUP, so skipped SDP streams cost no bandwidth and can't claim the video parser. The caps are
// still named application/x-unknown here (rtspsrc renames them to the transport's media type only after
// SETUP), so only the SDP media type decides. @p data: non-null to take the audio streams as well.
gboolean selectRtspStream([[maybe_unused]] GstElement* rtspsrc, guint num, GstCaps* caps, gpointer data)
{
    const GstStructure* const structure = (caps && (gst_caps_get_size(caps) > 0)) ? gst_caps_get_structure(caps, 0) : nullptr;
    if (structure && (isVideoMedia(structure) || (data && isAudioMedia(structure)))) {
        return TRUE;
    }

    qCDebug(GstSourceFactoryLog) << "Skipping RTSP stream" << num;
    return FALSE;
}

// rtpbin sends a keyframe request (an RTCP PLI) only for a stream whose caps say the sender takes one, which they do
// when its SDP has "a=rtcp-fb: nack pli". Few cameras' SDP has it, also among those that answer a PLI, and the others
// ignore the packet. Without it the requests of the depayloader, the decoder and the recorder end in rtspsrc.
void advertiseKeyframeRequests([[maybe_unused]] GstElement* rtspsrc, GstSDPMessage* sdp, [[maybe_unused]] gpointer data)
{
    const guint mediaCount = gst_sdp_message_medias_len(sdp);
    for (guint i = 0; i < mediaCount; ++i) {
        // The message is rtspsrc's to change here, though its accessor is for reading.
        auto* const media = const_cast<GstSDPMedia*>(gst_sdp_message_get_media(sdp, i));
        if (g_strcmp0(gst_sdp_media_get_media(media), "video") != 0) {
            continue;
        }
        bool takesPli = false;
        for (guint n = 0; !takesPli; ++n) {
            const gchar* const feedback = gst_sdp_media_get_attribute_val_n(media, "rtcp-fb", n);
            if (!feedback) {
                break;
            }
            takesPli = std::strstr(feedback, "nack pli") != nullptr;
        }
        if (!takesPli) {
            (void) gst_sdp_media_add_attribute(media, "rtcp-fb", "* nack pli");
        }
    }
}

// A pipeline passes through PAUSED on its way to NULL, where rtspsrc sends a PAUSE before the TEARDOWN that ends the
// session anyway, and some live cameras answer a PAUSE with an error. The receiver never pauses a stream, so that is
// the only PAUSE there would be.
gboolean skipPauseRequest([[maybe_unused]] GstElement* rtspsrc, GstRTSPMessage* request, [[maybe_unused]] gpointer data)
{
    const bool pause = (request->type == GST_RTSP_MESSAGE_REQUEST) && (request->type_data.request.method == GST_RTSP_PAUSE);
    return pause ? FALSE : TRUE;
}

constexpr char kSourceName[] = "source";
// The verdict, a StreamCertificateTrust::Verdict that isn't Accepted, which is 0.
constexpr char kCertificateRefusalKey[] = "qgc-certificate-refusal";
constexpr char kAcceptedCertificateKey[] = "qgc-accepted-certificate";

QSslCertificate toQSslCertificate(GTlsCertificate* certificate)
{
    GByteArray* der = nullptr;
    g_object_get(certificate, "certificate", &der, nullptr);
    if (!der) {
        return QSslCertificate();
    }
    const QSslCertificate converted(QByteArray(reinterpret_cast<const char*>(der->data), static_cast<qsizetype>(der->len)), QSsl::Der);
    g_byte_array_unref(der);
    return converted;
}

// Asked only about a certificate that failed the validation. @p data: the StreamCertificateTrust::Policy, this
// handler's own.
gboolean judgeCertificate(GstElement* rtspsrc, [[maybe_unused]] GTlsConnection* connection, GTlsCertificate* certificate, GTlsCertificateFlags errors, gpointer data)
{
    using StreamCertificateTrust::Verdict;

    auto* const policy = static_cast<StreamCertificateTrust::Policy*>(data);
    constexpr guint kIssuerOrNameErrors = G_TLS_CERTIFICATE_UNKNOWN_CA | G_TLS_CERTIFICATE_BAD_IDENTITY;
    const QSslCertificate presented = toQSslCertificate(certificate);
    const Verdict verdict = ((static_cast<guint>(errors) & ~kIssuerOrNameErrors) == 0) ? StreamCertificateTrust::judge(presented, *policy) : Verdict::NotTrusted;
    qCDebug(GstSourceFactoryLog) << "The RTSP server's certificate is not trusted by itself, GTlsCertificateFlags" << Qt::hex << static_cast<guint>(errors)
                                 << ((verdict == Verdict::Accepted) ? "but accepted as self-signed" : "and refused");
    if (verdict != Verdict::Accepted) {
        g_object_set_data(G_OBJECT(rtspsrc), kCertificateRefusalKey, GINT_TO_POINTER(static_cast<int>(verdict)));
        return FALSE;
    }
    if (!g_object_get_data(G_OBJECT(rtspsrc), kAcceptedCertificateKey)) {
        // rtspsrc connects anew as it falls back to TCP: to the same server.
        policy->trustedDigest = StreamCertificateTrust::digest(presented);
        g_object_set_data_full(G_OBJECT(rtspsrc), kAcceptedCertificateKey, g_strdup(policy->trustedDigest.toLatin1().constData()), g_free);
    }
    return TRUE;
}

void deleteCertificatePolicy(gpointer data, [[maybe_unused]] GClosure* closure)
{
    delete static_cast<StreamCertificateTrust::Policy*>(data);
}

}  // namespace

bool isValidRtspUri(const gchar* uri_str)
{
    if (!uri_str) {
        return false;
    }

    if (!gst_uri_is_valid(uri_str)) {
        return false;
    }

    GstRTSPUrl* url = nullptr;
    const GstRTSPResult res = gst_rtsp_url_parse(uri_str, &url);
    if ((res != GST_RTSP_OK) || !url) {
        if (url) {
            gst_rtsp_url_free(url);
        }
        return false;
    }

    const bool hasHost = (url->host && url->host[0] != '\0');
    gst_rtsp_url_free(url);
    return hasHost;
}

std::optional<StreamCertificateTrust::Verdict> certificateRefusal(GstElement* rtspsrc)
{
    const int verdict = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(rtspsrc), kCertificateRefusalKey));
    return (verdict != 0) ? std::optional(static_cast<StreamCertificateTrust::Verdict>(verdict)) : std::nullopt;
}

QString acceptedCertificate(GstElement* sourceBin)
{
    const GstElementPtr rtspsrc = adoptElement(gst_bin_get_by_name(GST_BIN(sourceBin), kSourceName));
    return rtspsrc ? QString::fromLatin1(static_cast<const char*>(g_object_get_data(G_OBJECT(rtspsrc.get()), kAcceptedCertificateKey))) : QString();
}

bool isVideoMedia(const GstStructure* structure)
{
    return g_strcmp0(gst_structure_get_string(structure, "media"), "video") == 0;
}

bool isAudioMedia(const GstStructure* structure)
{
    return g_strcmp0(gst_structure_get_string(structure, "media"), "audio") == 0;
}

GstElementPtr buildRtspSource(const QString& uri, const QUrl& sourceUrl, const Config& config, guint latencyMs)
{
    if (!isValidRtspUri(uri.toUtf8().constData())) {
        qCWarning(GstSourceFactoryLog) << "Invalid RTSP URI:" << QGCNetworkHelper::redactedUrlForLogging(sourceUrl);
        return nullptr;
    }

    GstElementPtr source = makeElement("rtspsrc", kSourceName);
    if (!source) {
        qCWarning(GstSourceFactoryLog) << "gst_element_factory_make('rtspsrc') failed";
        return nullptr;
    }

    QUrl cleanUrl(sourceUrl);
    cleanUrl.setUserInfo(QString());
    const QByteArray cleanLocation = cleanUrl.toEncoded();

    // Unicast UDP, then TCP-interleaved: rtspsrc retries over TCP when no UDP data arrives within "timeout". The
    // default would also try UDP multicast, which a GCS link never uses.
    constexpr GstRTSPLowerTrans kRtspProtocols = static_cast<GstRTSPLowerTrans>(GST_RTSP_LOWER_TRANS_UDP | GST_RTSP_LOWER_TRANS_TCP);
    constexpr guint64 kRtspUdpTimeoutUs = std::chrono::microseconds(kRtspUdpTimeout).count();
    const guint64 rtspTcpTimeoutUs = std::chrono::microseconds(config.rtspTcpTimeout).count();

    // rtspsrc always owns an internal jitterbuffer, so None maps to zero playout latency and no retransmission.
    const guint rtspLatencyMs = (config.jitterBuffer == JitterBuffer::None) ? 0u : latencyMs;
    const gboolean doRetransmission = ((config.jitterBuffer != JitterBuffer::None) && config.doRetransmission) ? TRUE : FALSE;
    g_object_set(source.get(), "location", cleanLocation.constData(), "latency", rtspLatencyMs, "do-rtcp", TRUE, "do-retransmission", doRetransmission, "tcp-timeout",
                 rtspTcpTimeoutUs, "udp-reconnect", TRUE, "drop-on-latency", TRUE, "timeout", kRtspUdpTimeoutUs, "protocols", kRtspProtocols, nullptr);
    // rtspsrc's own 512 KiB is more than a stock Linux lets a socket ask for, which udpsrc warns about, and less than
    // the factory's other UDP sockets get where the kernel allows more.
    g_object_set(source.get(), "udp-buffer-size", udpReceiveBufferSize(), nullptr);
    // Over TCP rtspsrc stamps only the first packet with its arrival time and derives the others from their RTP
    // timestamps, so the camera's clock drifts against ours until, with a short latency, every packet is late. With
    // this (GStreamer 1.24.10) each packet gets its arrival time, as over UDP, and the jitter buffer evens out the
    // drift.
    if (g_object_class_find_property(G_OBJECT_GET_CLASS(source.get()), "tcp-timestamp")) {
        g_object_set(source.get(), "tcp-timestamp", TRUE, nullptr);
    }

    // rtspsrc forwards latency/drop-on-latency/do-retransmission to its rtpbin, but neither the rtx timing nor the
    // messages about dropped packets.
    (void) g_signal_connect(source.get(), "new-manager", G_CALLBACK(connectRtspJitterBufferPolicy), doRetransmission ? GINT_TO_POINTER(TRUE) : nullptr);
    (void) g_signal_connect(source.get(), "select-stream", G_CALLBACK(selectRtspStream), config.audio ? GINT_TO_POINTER(TRUE) : nullptr);
    (void) g_signal_connect(source.get(), "on-sdp", G_CALLBACK(advertiseKeyframeRequests), nullptr);
    (void) g_signal_connect(source.get(), "before-send", G_CALLBACK(skipPauseRequest), nullptr);
    (void) g_signal_connect_data(source.get(), "accept-certificate", G_CALLBACK(judgeCertificate), new StreamCertificateTrust::Policy(config.certificatePolicy),
                                 deleteCertificatePolicy, static_cast<GConnectFlags>(0));
    g_object_set(source.get(), "teardown-timeout", kRtspTeardownTimeoutNs, nullptr);

    const QString rtspUser = sourceUrl.userName(QUrl::FullyDecoded);
    const QString rtspPassword = sourceUrl.password(QUrl::FullyDecoded);
    if (!rtspUser.isEmpty()) {
        g_object_set(source.get(), "user-id", rtspUser.toUtf8().constData(), "user-pw", rtspPassword.toUtf8().constData(), nullptr);
    }
    return source;
}

}  // namespace GStreamer::SourceFactory
