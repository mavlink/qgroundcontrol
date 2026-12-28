#pragma once

#include <algorithm>
#include <chrono>
#include <memory>
#include <optional>
#include <utility>

#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QRandomGenerator>
#include <QtCore/QString>
#include <QtCore/QVariant>
#include <QtGui/QColor>
#include <QtGui/QImage>
#include <QtMultimedia/QVideoFrame>
#include <QtMultimedia/QVideoSink>
#include <QtNetwork/QUdpSocket>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQuick/QQuickItem>
#include <QtTest/QSignalSpy>

#include "Fact.h"
#include "QGCVideoStreamInfo.h"
#include "UnitTest.h"
#include "VideoReceiver.h"
#include "VideoStreamStats.h"

/// Records what VideoReceiver's callers ask of it. Tests publish its state through the setters made public here.
class FakeVideoReceiver : public VideoReceiver
{
    Q_OBJECT

public:
    using VideoReceiver::VideoReceiver;

    using VideoReceiver::setDecoding;
    using VideoReceiver::setPictureOrientation;
    using VideoReceiver::setRecording;
    using VideoReceiver::setState;
    using VideoReceiver::setStats;
    using VideoReceiver::setVideoSize;

    struct Recording
    {
        QString file;
        FileFormat format;
        RecordingEncoding encoding;
    };

    int configChanges = 0;
    int activeChanges = 0;
    int restarts = 0;
    int reconnects = 0;
    int videoOutputChanges = 0;
    QList<Recording> recordings;
    int recordingStops = 0;
    int screenshots = 0;
    bool onRenderThread = false;

protected:
    void onConfigChanged() override { ++configChanges; }

    void onActiveChanged() override { ++activeChanges; }

    void onRestartRequested() override { ++restarts; }

    void onReconnectRequested() override { ++reconnects; }

    void onVideoOutputChanged() override { ++videoOutputChanges; }

    void onStartRecording(const QString& file, FileFormat format, const RecordingEncoding& encoding) override { recordings.append({file, format, encoding}); }

    void onStopRecording() override { ++recordingStops; }

    bool onTakeScreenshot(const QString& file, const VideoScreenshot::Exif& exif) override
    {
        ++screenshots;
        return VideoReceiver::onTakeScreenshot(file, exif);
    }

    bool convertsOnRenderThread(const QVideoFrame&) const override { return onRenderThread; }
};

namespace VideoTestHelpers {

/// Sets settings Facts for a test and restores their original values when destroyed.
class FactRestorer
{
public:
    FactRestorer() = default;
    FactRestorer(const FactRestorer&) = delete;
    FactRestorer& operator=(const FactRestorer&) = delete;

    ~FactRestorer()
    {
        for (auto it = _originalValues.cbegin(); it != _originalValues.cend(); ++it) {
            it.key()->setRawValue(it.value());
        }
    }

    void set(Fact* fact, const QVariant& value)
    {
        if (!_originalValues.contains(fact)) {
            _originalValues.insert(fact, fact->rawValue());
        }
        fact->setRawValue(value);
    }

private:
    QHash<Fact*, QVariant> _originalValues;
};

/// A camera's VIDEO_STREAM_INFORMATION.
inline std::unique_ptr<QGCVideoStreamInfo> makeStreamInfo(VIDEO_STREAM_TYPE type, const char* uri, VIDEO_STREAM_ENCODING encoding = VIDEO_STREAM_ENCODING_H264,
                                                          quint16 rotation = 0, const char* name = "", quint8 streamId = 0, quint16 flags = 0)
{
    mavlink_video_stream_information_t info{};
    info.type = type;
    info.encoding = encoding;
    info.rotation = rotation;
    info.stream_id = streamId;
    info.flags = flags;
    info.resolution_h = 1280;
    info.resolution_v = 720;
    info.hfov = 90;
    (void) qstrncpy(info.name, name, sizeof(info.name));
    (void) qstrncpy(info.uri, uri, sizeof(info.uri));
    return std::make_unique<QGCVideoStreamInfo>(info);
}

/// Makes objects of inline QML, which can import the application's QML modules, in the engine the suite shares.
class InlineQmlEngine
{
public:
    /// What @p qml makes with @p properties; null when it makes nothing or no T, for the reason in error().
    template <typename T = QObject>
    std::unique_ptr<T> create(const char* qml, const QVariantMap& properties = {})
    {
        QQmlComponent component(UnitTest::sharedQmlEngine());
        component.setData(qml, QUrl(QStringLiteral("qrc:/VideoTestHelpers/Inline.qml")));
        std::unique_ptr<QObject> object(component.createWithInitialProperties(properties));
        _error = component.errorString();
        return std::unique_ptr<T>(qobject_cast<T*>(object.release()));
    }

    const QString& error() const { return _error; }

private:
    QString _error;
};

/// VideoStreamOutput inside a container that tests move between windows.
inline constexpr const char* kStreamOutputQml = R"QML(
import QtQuick
import QGroundControl.VideoManager

Item {
    id: root

    property var stream

    Item {
        objectName: "holder"

        VideoStreamOutput {
            objectName: "output"
            stream: root.stream
        }
    }
}
)QML";

/// A QML VideoOutput of 64 × 48, as created by @p engine.
inline std::unique_ptr<QQuickItem> createVideoOutput(QQmlEngine& engine)
{
    QQmlComponent component(&engine);
    component.setData(R"QML(
import QtQuick
import QtMultimedia

VideoOutput {
    width: 64
    height: 48
}
)QML",
                      QUrl(QStringLiteral("qrc:/VideoTestHelpers/VideoOutput.qml")));
    std::unique_ptr<QObject> object(component.create());
    return std::unique_ptr<QQuickItem>(qobject_cast<QQuickItem*>(object.release()));
}

/// A receiver with spies on its signals. What it shows its picture in belongs to the derived fixture, which destroys
/// the receiver before that.
template <typename T = VideoReceiver>
struct SpiedReceiver
{
    explicit SpiedReceiver(std::unique_ptr<T> tested)
        : receiver(std::move(tested))
        , stateSpy(receiver.get(), &VideoReceiver::stateChanged)
        , errorSpy(receiver.get(), &VideoReceiver::errorOccurred)
        , recordingStartedSpy(receiver.get(), &VideoReceiver::recordingStarted)
        , recordingFinishedSpy(receiver.get(), &VideoReceiver::recordingFinished)
    {
        receiver->setName(QStringLiteral("test"));
    }

    SpiedReceiver(const SpiedReceiver&) = delete;
    SpiedReceiver& operator=(const SpiedReceiver&) = delete;

    [[nodiscard]] bool waitForState(VideoReceiver::State state, std::chrono::milliseconds timeout = TestTimeout::longDuration()) const
    {
        return UnitTest::waitForCondition([this, state] { return receiver->state() == state; }, timeout, u"receiver state");
    }

    /// Frames, of @p size if it is given, reach the output and the stats measure them: a sample can be one without a
    /// frame.
    [[nodiscard]] bool waitForDisplay(QSize size = {}) const
    {
        return UnitTest::waitForCondition(
            [this, size] {
                const VideoStreamStats stats = receiver->stats();
                const QSize shown = receiver->videoSize();
                return receiver->streaming() && receiver->decoding() && (size.isValid() ? (shown == size) : shown.isValid()) && stats.valid && (stats.fps > 0);
            },
            TestTimeout::longDuration(), u"display");
    }

    std::unique_ptr<T> receiver;
    QSignalSpy stateSpy;
    QSignalSpy errorSpy;
    QSignalSpy recordingStartedSpy;
    QSignalSpy recordingFinishedSpy;
};

/// A T playing @p uri into a VideoOutput.
template <typename T>
struct PlayingReceiver : SpiedReceiver<T>
{
    explicit PlayingReceiver(const QString& uri, bool autoReconnect = false, std::chrono::seconds timeout = std::chrono::seconds(2))
        : SpiedReceiver<T>(std::make_unique<T>())
        , output(createVideoOutput(engine))
    {
        this->receiver->setConfig({.uri = uri, .timeout = timeout, .lowLatency = true, .autoReconnect = autoReconnect});
        this->receiver->setVideoOutput(output.get());
    }

    ~PlayingReceiver() { this->receiver.reset(); }

    QQmlEngine engine;
    std::unique_ptr<QQuickItem> output;
};

/// 64 × 48, red in the top-left quadrant only.
inline QImage redTopLeftQuadrant()
{
    QImage image(QSize(64, 48), QImage::Format_RGBA8888);
    image.fill(Qt::blue);
    for (int y = 0; y < 24; ++y) {
        for (int x = 0; x < 32; ++x) {
            image.setPixelColor(x, y, Qt::red);
        }
    }
    return image;
}

/// The corner of @p image whose quadrant is the red one; nullopt unless exactly one is.
inline std::optional<Qt::Corner> redCorner(const QImage& image)
{
    std::optional<Qt::Corner> corner;
    for (const Qt::Corner candidate : {Qt::TopLeftCorner, Qt::TopRightCorner, Qt::BottomLeftCorner, Qt::BottomRightCorner}) {
        const bool right = (candidate == Qt::TopRightCorner) || (candidate == Qt::BottomRightCorner);
        const bool bottom = (candidate == Qt::BottomLeftCorner) || (candidate == Qt::BottomRightCorner);
        const QColor color = image.pixelColor(image.width() * (right ? 3 : 1) / 4, image.height() * (bottom ? 3 : 1) / 4);
        if ((color.red() > 200) && (color.blue() < 50)) {
            if (corner) {
                return std::nullopt;
            }
            corner = candidate;
        }
    }
    return corner;
}

/// Hands @p videoOutput's sink @p image as its next frame.
inline void showFrame(QQuickItem* videoOutput, const QImage& image)
{
    videoOutput->property("videoSink").value<QVideoSink*>()->setVideoFrame(QVideoFrame(image));
}

/// Whether @p root shows a label reading @p text.
inline bool showsText(const QQuickItem* root, const QString& text)
{
    const QList<QQuickItem*> items = root->findChildren<QQuickItem*>();
    return std::ranges::any_of(items, [&text](const QQuickItem* item) { return item->isVisible() && (item->property("text") == text); });
}

/// A free UDP port, for a stream a receiver listens for, with the next one free for its RTCP. Below the ephemeral
/// ranges (Windows 49152+, Linux 32768+), which hand out ports in turn on Windows: a sender's own socket would take
/// the next one.
inline quint16 freeUdpPort()
{
    constexpr int kFirst = 20000;
    constexpr int kPairs = 6000;
    const int start = static_cast<int>(QRandomGenerator::global()->bounded(kPairs));
    for (int i = 0; i < kPairs; i++) {
        const auto port = static_cast<quint16>(kFirst + (2 * ((start + i) % kPairs)));
        QUdpSocket rtp;
        QUdpSocket rtcp;
        if (rtp.bind(QHostAddress::AnyIPv4, port) && rtcp.bind(QHostAddress::AnyIPv4, port + 1)) {
            return port;
        }
    }
    return 0;
}

}  // namespace VideoTestHelpers
