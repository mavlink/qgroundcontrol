#include "VideoReceiver.h"

#include <QtConcurrent/QtConcurrentRun>
#include <QtCore/QCoreApplication>
#include <QtCore/QFileInfo>
#include <QtGui/QImage>
#include <QtMultimedia/QVideoFrame>
#include <QtMultimedia/QVideoSink>
#include <QtQuick/QQuickItem>

#include "QGCLoggingCategory.h"
#include "VideoScreenshot.h"

QGC_LOGGING_CATEGORY(VideoReceiverLog, "Video.VideoReceiver")

VideoReceiver::VideoReceiver(QObject* parent)
    : QObject(parent)
{}

VideoReceiver::~VideoReceiver() = default;

QString VideoReceiver::recordingComment()
{
    return QStringLiteral("%1 %2").arg(QCoreApplication::applicationName(), QCoreApplication::applicationVersion());
}

QString VideoReceiver::fileExtension(FileFormat format)
{
    switch (format) {
    case FileFormat::Mkv:
        return QStringLiteral("mkv");
    case FileFormat::Mov:
        return QStringLiteral("mov");
    case FileFormat::Mp4:
        return QStringLiteral("mp4");
    }
    return QStringLiteral("mkv");
}

bool VideoReceiver::isValidFileFormat(int format)
{
    return (format >= static_cast<int>(FileFormat::Mkv)) && (format <= static_cast<int>(FileFormat::Mp4));
}

QString VideoReceiver::refusedCertificateMessage(StreamCertificateTrust::Verdict verdict)
{
    using StreamCertificateTrust::Verdict;

    if (verdict == Verdict::NotOptedIn) {
        return tr(
            "The video stream was not opened: its server's certificate is self-signed. If you trust the server, turn on 'Accept self-signed certificates' in the video settings.");
    }
    if (verdict == Verdict::Changed) {
        return tr(
            "The video stream was not opened: its server's certificate changed since it was first trusted. If the change is expected, turn 'Accept self-signed certificates' off "
            "and on "
            "again in the video settings to trust the new certificate.");
    }
    return tr("The video stream was not opened: its server's certificate is not trusted. It may be self-signed, expired or issued for another address.");
}

QSize VideoReceiver::presentedSize(const QVideoFrame& frame, QSize pictureSize)
{
    if (!frame.isValid()) {
        return {};
    }
    const QVideoFrameFormat format = frame.surfaceFormat();
    const QRect viewport = format.viewport();
    const QSize size = pictureSize.isValid() ? pictureSize : (viewport.isValid() ? viewport.size() : frame.size());
    // As Qt's qRotatedFramePresentationSize(): the frame's and the format's rotation add up; mirroring keeps the size.
    const int degrees = static_cast<int>(frame.rotation()) + static_cast<int>(format.rotation());
    return ((degrees % 180) != 0) ? size.transposed() : size;
}

void VideoReceiver::setName(const QString& name)
{
    _name = name;
}

void VideoReceiver::setConfig(const Config& config)
{
    if (config == _config) {
        return;
    }
    _config = config;
    onConfigChanged();
}

void VideoReceiver::setActive(bool active)
{
    if (active == _active) {
        return;
    }
    _active = active;
    onActiveChanged();
}

void VideoReceiver::restart()
{
    if (_active) {
        onRestartRequested();
    }
}

void VideoReceiver::reconnectNow()
{
    if (_active) {
        onReconnectRequested();
    }
}

QQuickItem* VideoReceiver::videoOutput() const
{
    return _videoOutput;
}

void VideoReceiver::setVideoOutput(QQuickItem* videoOutput)
{
    if (!videoOutput && !_videoOutput) {
        return;
    }
    if (videoOutput != _videoOutput) {
        (void) disconnect(_videoOutputDestroyed);
        _videoOutput = videoOutput;
        if (videoOutput) {
            _videoOutputDestroyed = connect(videoOutput, &QObject::destroyed, this, &VideoReceiver::_onVideoOutputDestroyed);
        }
    }
    onVideoOutputChanged();
}

void VideoReceiver::_onVideoOutputDestroyed()
{
    _videoOutput = nullptr;
    onVideoOutputChanged();
}

void VideoReceiver::startRecording(const QString& file, FileFormat format, const RecordingEncoding& encoding)
{
    if (!_active) {
        qCWarning(VideoReceiverLog) << "Not recording" << _name << "- the stream is not active";
        emit errorOccurred(tr("Unable to record video: the video stream is not active."));
        return;
    }
    if (file.isEmpty()) {
        qCWarning(VideoReceiverLog) << "Not recording" << _name << "- no file name";
        emit errorOccurred(tr("Unable to record video: no file name."));
        return;
    }
    onStartRecording(file, format, encoding);
}

void VideoReceiver::stopRecording()
{
    onStopRecording();
}

void VideoReceiver::shutDown()
{
    setActive(false);
}

bool VideoReceiver::takeScreenshot(const QString& file, const VideoScreenshot::Exif& exif)
{
    if (!videoSink()) {
        qCWarning(VideoReceiverLog) << "No video output to take a screenshot from" << _name;
        return false;
    }
    return onTakeScreenshot(file, exif);
}

bool VideoReceiver::onTakeScreenshot(const QString& file, const VideoScreenshot::Exif& exif)
{
    // VideoOutput takes only multiples of 90 degrees, which are QtVideo::Rotation's values once within a turn.
    const int orientation = _videoOutput->property("orientation").toInt() % 360;
    const auto outputRotation = static_cast<QtVideo::Rotation>((orientation < 0) ? (orientation + 360) : orientation);
    const bool outputMirrored = _videoOutput->property("mirrored").toBool();
    // The ratio a VideoStreamOutput stretches the picture to; 0 for any other output, and for the video's own.
    const double forcedAspectRatio = _videoOutput->property("forcedAspectRatio").toDouble();
    // Converted on this thread, which a frame in GPU memory requires; encoding and writing would stall the UI.
    const QImage image = VideoScreenshot::displayedImage(videoSink()->videoFrame(), outputRotation, outputMirrored);
    if (image.isNull()) {
        qCWarning(VideoReceiverLog) << "No video frame to take a screenshot from" << _name;
        return false;
    }
    (void) QtConcurrent::run([image, file, exif, forcedAspectRatio] {
        return VideoScreenshot::saveImage(VideoScreenshot::stretched(image, forcedAspectRatio), file, exif);
    }).then(this, [this, file](bool saved) {
        if (!saved) {
            emit errorOccurred(tr("Unable to save the photo %1.").arg(QFileInfo(file).fileName()));
        }
    });
    return true;
}

QVideoSink* VideoReceiver::videoSink() const
{
    return _videoOutput ? _videoOutput->property("videoSink").value<QVideoSink*>() : nullptr;
}

void VideoReceiver::setState(State state)
{
    if (state == _state) {
        return;
    }
    _state = state;
    emit stateChanged(_state);
}

void VideoReceiver::setDecoding(bool decoding)
{
    if (decoding != _decoding) {
        _decoding = decoding;
        emit decodingChanged(_decoding);
    }
}

void VideoReceiver::setRecording(bool recording)
{
    if (recording != _recording) {
        _recording = recording;
        emit recordingChanged(_recording);
    }
}

void VideoReceiver::setVideoSize(QSize size)
{
    if (size != _videoSize) {
        _videoSize = size;
        emit videoSizeChanged(_videoSize);
    }
}

void VideoReceiver::setPictureOriented(bool oriented)
{
    if (oriented != _pictureOriented) {
        _pictureOriented = oriented;
        emit pictureOrientedChanged(_pictureOriented);
    }
}

void VideoReceiver::setStats(const VideoStreamStats& stats)
{
    if (stats != _stats) {
        _stats = stats;
        emit statsChanged(_stats);
    }
}
