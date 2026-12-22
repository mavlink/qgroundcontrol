#pragma once

#include <QtCore/QByteArray>
#include <QtMultimedia/QVideoFrame>

#include "FFmpegPointers.h"

/// What the FFmpeg receiver takes from Qt's FFmpeg media plugin, whose implementation Qt ships as the static library
/// Qt6::FFmpegMediaPluginImplPrivate: Qt-internal, with no compatibility promise between Qt releases, and validated
/// with Qt 6.12.1 only (FFmpegQtInternals.cc refuses to compile with another). No other file of the receiver uses it.
///
/// Threading: call from any thread; Qt's own player calls these from its loading, decoding and rendering threads.
namespace FFmpegQtInternals {

/// Has @p context choose its decoded frames' format as Qt's player does: where it has a hardware device, a format of
/// that device's, with the decoder settings Qt's texture converter needs to show it without a copy; otherwise one that
/// a QVideoFrame takes without a conversion, if the decoder offers one.
void chooseFormatsAsQt(AVCodecContext& context);

/// Android: a MediaCodec decoder's frames come without the hardware frames context through which Qt's texture
/// converter finds the Surface the decoder renders to. Gives @p frame the one in @p framesContext, made of
/// @p decoder's device for the first such frame, as Qt's player does. Elsewhere, and for any other frame, nothing.
void completeHardwareFrame(const AVCodecContext& decoder, AVFrame& frame, FFmpegPointers::Buffer& framesContext);

/// @p frame, decoded, as a QVideoFrame, which takes it over. A hardware frame stays in GPU memory: Qt's texture
/// converter shows it where it can, and maps it into memory otherwise. @p squarePixels: presented at its pixel aspect
/// ratio, scaled to square pixels; otherwise at its size in pixels. Turned and mirrored as its display matrix says.
/// Invalid for a null frame.
QVideoFrame videoFrame(FFmpegPointers::Frame frame, bool squarePixels);

/// Android: the file of the system's CA certificates that Qt's player gives FFmpeg, which verifies a TLS server's
/// certificate and finds none there by itself. Empty when Qt can't write it, and elsewhere, where FFmpeg does find
/// them.
QByteArray caBundleFile();

}  // namespace FFmpegQtInternals
