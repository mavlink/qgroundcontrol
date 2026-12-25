#pragma once

#include <string>
#include <utility>
#include <vector>

#include <gst/gst.h>
#include <gst/video/video-format.h>
#include <gst/video/video-info.h>
#include <gst/video/video.h>

#include <QtMultimedia/QVideoFrame>
#include <QtMultimedia/QVideoFrameFormat>

#include "GstScoped.h"

namespace GstQgc {

/// VideoFormatEntry::offers flags: extra caps an advertised format appears in besides system and native GPU memory.
/// glupload's GLMemory caps: single-plane RGB only, because Qt's GL import samples multi-plane GLMemory (e.g. the
/// NV12 that VA H.265 negotiates there) as intermittent green frames.
inline constexpr unsigned kOfferGlUpload = 1u << 0;
/// The EGL-derived DMA_DRM caps: formats the DMABuf importer takes with an explicit modifier.
inline constexpr unsigned kOfferDmaDrm = 1u << 1;

/// Single source of truth linking a GStreamer video format to its Qt pixel format and (optionally) its negotiation caps
/// token. Every advertised caps format list (GstQgcSinkPolicy) and toQtPixelFormat() derive from this table, so a
/// format can never be advertised without a Qt mapping.
struct VideoFormatEntry
{
    GstVideoFormat gst;
    QVideoFrameFormat::PixelFormat qt;
    const char* capsToken;  ///< non-null: advertised in negotiation caps; null: accepted-only (defensive map).
    unsigned offers = 0;    ///< kOffer* flags; meaningful for advertised entries only.
};

inline constexpr VideoFormatEntry kVideoFormatTable[] = {
    // Advertised set — order is preserved in the generated caps string (negotiation preference order).
    {GST_VIDEO_FORMAT_NV12, QVideoFrameFormat::Format_NV12, "NV12", kOfferDmaDrm},
    {GST_VIDEO_FORMAT_NV21, QVideoFrameFormat::Format_NV21, "NV21", kOfferDmaDrm},
    {GST_VIDEO_FORMAT_I420, QVideoFrameFormat::Format_YUV420P, "I420", kOfferDmaDrm},
    {GST_VIDEO_FORMAT_YV12, QVideoFrameFormat::Format_YV12, "YV12", kOfferDmaDrm},
    {GST_VIDEO_FORMAT_Y42B, QVideoFrameFormat::Format_YUV422P, "Y42B"},
    {GST_VIDEO_FORMAT_P010_10LE, QVideoFrameFormat::Format_P010, "P010_10LE", kOfferDmaDrm},
    // What software decoders send for 10-bit 4:2:0 (avdec's Main 10): samples in the low bits, as Qt's shader reads
    // them. Qt has no CPU conversion for it, so QVideoFrame::toImage() needs a QRhi.
    {GST_VIDEO_FORMAT_I420_10LE, QVideoFrameFormat::Format_YUV420P10, "I420_10LE"},
    {GST_VIDEO_FORMAT_AYUV, QVideoFrameFormat::Format_AYUV, "AYUV"},
    {GST_VIDEO_FORMAT_YUY2, QVideoFrameFormat::Format_YUYV, "YUY2"},
    {GST_VIDEO_FORMAT_UYVY, QVideoFrameFormat::Format_UYVY, "UYVY"},
    {GST_VIDEO_FORMAT_GRAY8, QVideoFrameFormat::Format_Y8, "GRAY8"},
    {GST_VIDEO_FORMAT_GRAY16_LE, QVideoFrameFormat::Format_Y16, "GRAY16_LE"},
    {GST_VIDEO_FORMAT_BGRA, QVideoFrameFormat::Format_BGRA8888, "BGRA", kOfferGlUpload | kOfferDmaDrm},
    {GST_VIDEO_FORMAT_RGBA, QVideoFrameFormat::Format_RGBA8888, "RGBA", kOfferGlUpload | kOfferDmaDrm},
    // Accepted but not advertised: mapped defensively if upstream or a GPU path delivers them anyway.
    {GST_VIDEO_FORMAT_BGRx, QVideoFrameFormat::Format_BGRX8888, nullptr},
    {GST_VIDEO_FORMAT_RGBx, QVideoFrameFormat::Format_RGBX8888, nullptr},
    {GST_VIDEO_FORMAT_ARGB, QVideoFrameFormat::Format_ARGB8888, nullptr},
    {GST_VIDEO_FORMAT_xRGB, QVideoFrameFormat::Format_XRGB8888, nullptr},
    {GST_VIDEO_FORMAT_P016_LE, QVideoFrameFormat::Format_P016, nullptr},
    // GST_VIDEO_FORMAT_BGR/RGB intentionally absent: Qt6 has no 24-bit packed format, so they resolve to
    // Format_Invalid (the lookup default) rather than corrupting stride arithmetic.
};

/// The advertised formats carrying every flag in @p requiredOffers, in table order.
inline std::vector<GstVideoFormat> advertisedFormats(unsigned requiredOffers = 0)
{
    std::vector<GstVideoFormat> out;
    for (const auto& e : kVideoFormatTable) {
        if (e.capsToken && ((e.offers & requiredOffers) == requiredOffers)) {
            out.push_back(e.gst);
        }
    }
    return out;
}

/// "{ NV12, NV21, ... }" — the advertised formats carrying every flag in @p requiredOffers, in table order, for a caps
/// string.
inline std::string advertisedFormatList(unsigned requiredOffers = 0)
{
    std::string out = "{ ";
    bool first = true;
    for (const auto& e : kVideoFormatTable) {
        if (!e.capsToken || ((e.offers & requiredOffers) != requiredOffers)) {
            continue;
        }
        if (!first) {
            out += ", ";
        }
        out += e.capsToken;
        first = false;
    }
    out += " }";
    return out;
}

}  // namespace GstQgc

QVideoFrameFormat::ColorSpace toQtColorSpace(GstVideoColorMatrix matrix);
QVideoFrameFormat::ColorTransfer toQtColorTransfer(GstVideoTransferFunction transfer);
QVideoFrameFormat::PixelFormat toQtPixelFormat(GstVideoFormat fmt);
QVideoFrameFormat::ColorRange toQtColorRange(GstVideoColorRange range);

/// The rotation, and whether to mirror after it.
std::pair<QtVideo::Rotation, bool> toQtOrientation(GstVideoOrientationMethod method);

/// Apply rotation + mirror flags derived from GstVideoOrientationMethod.
void applyOrientationToFrame(QVideoFrame& frame, GstVideoOrientationMethod method);

/// The stream's orientation + PTS/duration timing; @p streamOrientation is GstVideoOrientationMethod cast to int.
void applyOrientationAndTiming(QVideoFrame& frame, GstBuffer* buffer, int streamOrientation);

/// A copy of @p caps, fixed video caps, that names a color matrix, where they say full range and name none; null for
/// any others.
GStreamer::GstCapsPtr withColorMatrix(GstCaps* caps);

/// Set color-space/transfer/range from gst-video colorimetry + HDR (MaxCLL preferred);
/// infers BT.601/709 from height when caps omit it.
void applyColorimetry(QVideoFrameFormat& format, const GstVideoInfo& info, GstCaps* caps);
