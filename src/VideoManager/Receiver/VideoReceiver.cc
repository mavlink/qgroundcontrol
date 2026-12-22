#include "VideoReceiver.h"

#include <memory>

#include <QtConcurrent/QtConcurrentRun>
#include <QtCore/QCoreApplication>
#include <QtCore/QFileInfo>
#include <QtCore/QFuture>
#include <QtCore/QPromise>
#include <QtCore/QRunnable>
#include <QtGui/QImage>
#include <QtMultimedia/QVideoFrame>
#include <QtMultimedia/QVideoSink>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>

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

QString VideoReceiver::undecodableMessage(const QString& cause)
{
    return tr("Unable to decode the video: %1").arg(cause);
}

QString VideoReceiver::recordingFailedMessage(const QString& error)
{
    return tr("Video recording failed: %1").arg(error);
}

QString VideoReceiver::recordingStoppedStreamMessage()
{
    return tr("Unable to record video: the video stream has stopped.");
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
    const QVideoFrame frame = videoSink()->videoFrame();
    const auto convert = [frame, outputRotation, outputMirrored] { return VideoScreenshot::displayedImage(frame, outputRotation, outputMirrored); };
    // Encoding and writing would stall the thread that converts.
    const auto save = [file, exif, forcedAspectRatio](const QImage& image) { return VideoScreenshot::saveImage(VideoScreenshot::stretched(image, forcedAspectRatio), file, exif); };
    const auto report = [this, file](bool saved) {
        if (!saved) {
            emit errorOccurred(tr("Unable to save the photo %1.").arg(QFileInfo(file).fileName()));
        }
    };

    if (QQuickWindow* const window = _videoOutput->window(); window && convertsOnRenderThread(frame)) {
        const auto image = std::make_shared<QPromise<QImage>>();
        // A window that isn't drawn deletes the job without running it, which cancels the promise.
        (void) image->future().then(QtFuture::Launch::Async, save).then(this, report).onCanceled(this, [report] { report(false); });
        image->start();
        window->scheduleRenderJob(QRunnable::create([image, convert] {
                                      image->addResult(convert());
                                      image->finish();
                                  }),
                                  QQuickWindow::NoStage);
        return true;
    }

    // Any other frame in GPU memory is converted on this thread.
    const QImage image = convert();
    if (image.isNull()) {
        qCWarning(VideoReceiverLog) << "No video frame to take a screenshot from" << _name;
        return false;
    }
    (void) QtConcurrent::run(save, image).then(this, report);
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

void VideoReceiver::setPictureOrientation(PictureOrientation orientation)
{
    if (orientation != _pictureOrientation) {
        _pictureOrientation = orientation;
        emit pictureOrientationChanged();
    }
}

void VideoReceiver::setStats(const VideoStreamStats& stats)
{
    if (stats != _stats) {
        _stats = stats;
        emit statsChanged(_stats);
    }
}
