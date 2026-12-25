#pragma once

#include <optional>

#include <gst/gst.h>

#include <QtCore/QString>

#include "GstScoped.h"
#include "GstSourceFactory.h"

class QUrl;

/// The RTSP source GStreamer::SourceFactory::create() builds, with QGC's transport, latency and retransmission policy.
namespace GStreamer::SourceFactory {

/// True for a syntactically valid rtsp* URI with a host.
bool isValidRtspUri(const gchar* uri_str);

/// SDP-derived caps carry the stream's media type; audio and metadata streams must never reach the video parser.
bool isVideoMedia(const GstStructure* structure);
bool isAudioMedia(const GstStructure* structure);

/// A configured rtspsrc for @p uri, with @p sourceUrl's user info as its credentials, or null after logging why.
/// @p latencyMs: the playout latency, unless @p config asks for no jitter buffer.
GstElementPtr buildRtspSource(const QString& uri, const QUrl& sourceUrl, const Config& config, guint latencyMs);

/// Why @p rtspsrc, one buildRtspSource() made, refused its server's certificate, which it reports as any other failure
/// to connect; nullopt when it didn't. Any thread.
std::optional<StreamCertificateTrust::Verdict> certificateRefusal(GstElement* rtspsrc);

/// StreamCertificateTrust::digest() of the self-signed certificate that the RTSP source of @p sourceBin, one create()
/// made, accepted; empty when it accepted none. Any thread, once the stream arrives.
QString acceptedCertificate(GstElement* sourceBin);

}  // namespace GStreamer::SourceFactory
