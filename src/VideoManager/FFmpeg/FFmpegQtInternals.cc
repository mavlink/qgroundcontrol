#include "FFmpegQtInternals.h"

#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <optional>

#include <QtCore/QtMath>
#include <QtCore/qtversionchecks.h>
#include <QtFFmpegMediaPluginImpl/private/qffmpeghwaccel_p.h>
#include <QtFFmpegMediaPluginImpl/private/qffmpegvideobuffer_p.h>
#include <QtMultimedia/private/qvideoframe_p.h>
#ifdef Q_OS_ANDROID
#include <QtFFmpegMediaPluginImpl/private/qandroidcacertificates_p.h>
#endif

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
}

// Qt's FFmpeg plugin implementation is internal to Qt. Before moving to another Qt release, read again what this file
// calls in that release's qtmultimedia/src/plugins/multimedia/ffmpeg: QFFmpegVideoBuffer, QFFmpeg::getFormat() and
// QFFmpeg::VideoRenderer::renderInternal(), which this file follows (on Android with
// QFFmpeg::HWAccel::createFramesContext()), QVideoFramePrivate::createFrame(), and on Android
// QFFmpeg::androidFFmpegCaBundlePath().
static_assert(QT_VERSION == QT_VERSION_CHECK(6, 12, 1),
              "The FFmpeg receiver's use of Qt's FFmpeg plugin implementation was validated with Qt 6.12.1 only; "
              "check it against this Qt version as src/VideoManager/FFmpeg/FFmpegQtInternals.cc describes");

namespace {

/// Has @p videoFrame turned and mirrored as @p matrix, an FFmpeg display matrix, says.
/// Qt defect, seen in Qt 6.12.1: the angle of qVideoTransformationFromMatrix()
/// (qtmultimedia/src/multimedia/qmultimediautils.cpp) is for a frame mirrored before it is turned. Qt shows a
/// QVideoFrame turned clockwise and then mirrored, which differs for a quarter turn, so the angle is worked out here.
void applyDisplayMatrix(QVideoFrame& videoFrame, const std::array<int32_t, 9>& matrix)
{
    // The matrix takes (x, y), y pointing down, to (x * [0] + y * [3], x * [1] + y * [4]).
    const double xToX = matrix[0];
    const double xToY = matrix[1];
    const bool mirrored = ((xToX * matrix[4]) - (xToY * matrix[3])) < 0;
    const double degrees = qRadiansToDegrees(std::atan2(xToY, mirrored ? -xToX : xToX));
    videoFrame.setRotation(static_cast<QtVideo::Rotation>(((qRound(degrees / 90) + 4) % 4) * 90));
    videoFrame.setMirrored(mirrored);
}

}  // namespace

namespace FFmpegQtInternals {

void chooseFormatsAsQt(AVCodecContext& context)
{
    context.get_format = QFFmpeg::getFormat;
}

void completeHardwareFrame([[maybe_unused]] const AVCodecContext& decoder, [[maybe_unused]] AVFrame& frame, [[maybe_unused]] FFmpegPointers::Buffer& framesContext)
{
#ifdef Q_OS_ANDROID
    // As QFFmpeg::VideoRenderer::renderInternal() does on Android (QTBUG-108446).
    if (frame.hw_frames_ctx || !decoder.hw_device_ctx || (frame.format != AV_PIX_FMT_MEDIACODEC)) {
        return;
    }
    if (!framesContext) {
        FFmpegPointers::Buffer created(av_hwframe_ctx_alloc(decoder.hw_device_ctx));
        if (!created) {
            return;
        }
        auto* const frames = reinterpret_cast<AVHWFramesContext*>(created->data);
        frames->format = AV_PIX_FMT_MEDIACODEC;
        frames->sw_format = static_cast<AVPixelFormat>(frame.format);
        frames->width = frame.width;
        frames->height = frame.height;
        if (av_hwframe_ctx_init(created.get()) < 0) {
            return;
        }
        framesContext = std::move(created);
    }
    frame.hw_frames_ctx = av_buffer_ref(framesContext.get());
#endif
}

QVideoFrame videoFrame(FFmpegPointers::Frame frame, bool squarePixels)
{
    if (!frame) {
        return {};
    }
    const AVRational sampleAspectRatio = frame->sample_aspect_ratio;
    const bool known = (sampleAspectRatio.num > 0) && (sampleAspectRatio.den > 0);
    const AVRational pixelAspectRatio = (squarePixels && known) ? sampleAspectRatio : AVRational{1, 1};

    std::optional<std::array<int32_t, 9>> displayMatrix;
    if (const AVFrameSideData* const sideData = av_frame_get_side_data(frame.get(), AV_FRAME_DATA_DISPLAYMATRIX); sideData && (sideData->size >= sizeof(int32_t) * 9)) {
        (void) std::memcpy(displayMatrix.emplace().data(), sideData->data, sizeof(int32_t) * 9);
    }

    // As QFFmpeg::VideoRenderer::renderInternal() makes the frames of Qt's player.
    auto buffer = std::make_unique<QFFmpegVideoBuffer>(QFFmpeg::AVFrameUPtr(frame.release()), pixelAspectRatio);
    QVideoFrameFormat format(buffer->size(), buffer->pixelFormat());
    format.setColorSpace(buffer->colorSpace());
    format.setColorTransfer(buffer->colorTransfer());
    format.setColorRange(buffer->colorRange());
    format.setMaxLuminance(buffer->maxNits());
    QVideoFrame videoFrame = QVideoFramePrivate::createFrame(std::move(buffer), format);
    if (displayMatrix) {
        applyDisplayMatrix(videoFrame, *displayMatrix);
    }
    return videoFrame;
}

QByteArray caBundleFile()
{
#ifdef Q_OS_ANDROID
    return QFFmpeg::androidFFmpegCaBundlePath().toUtf8();
#else
    return {};
#endif
}

}  // namespace FFmpegQtInternals
