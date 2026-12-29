#include "VideoQmlTest.h"

#include <array>
#include <functional>
#include <vector>

#include <QtCore/QCoreApplication>
#include <QtCore/QLineF>
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtGui/QWheelEvent>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickTest/quicktest.h>
#include <QtTest/QSignalSpy>

#include "MavlinkCameraControlInterface.h"
#include "QGroundControlQmlGlobal.h"
#include "QmlFactory.h"
#include "UVCCameraController.h"
#include "VideoManager.h"
#include "VideoSettings.h"
#include "VideoStreamController.h"
#include "VideoTelemetryOverlay.h"
#include "VideoTestHelpers.h"

namespace {

using TestFixtures::QmlFactory;
using VideoTestHelpers::kStreamOutputQml;
using VideoTestHelpers::makeStreamInfo;
using VideoTestHelpers::showFrame;
using VideoTestHelpers::showsText;

constexpr const char* kStatsGroupQml = R"QML(
import QtQuick
import QGroundControl.VideoManager

VideoStreamStatsGroup {
}
)QML";

constexpr const char* kVideoHealthQml = R"QML(
import QGroundControl.VideoManager

VideoHealth {
}
)QML";

// The statistics in the camera panel's Video tab.
constexpr const char* kSourceStatsQml = R"QML(
import QtQuick
import QGroundControl.VideoManager

VideoSourceStats {
    width: 400
}
)QML";

constexpr const char* kPlaceholderQml = R"QML(
import QtQuick
import QGroundControl.VideoManager

NoVideoPlaceholder {
    width: 400
    height: 300
}
)QML";

constexpr const char* kVideoViewQml = R"QML(
import QtQuick
import QGroundControl.VideoManager

VideoView {
    width: 400
    height: 400
}
)QML";

// CameraPinchZoom on a stand-in zoom camera, which records the zoom steps it is sent.
constexpr const char* kCameraPinchZoomQml = R"QML(
import QtQuick
import QGroundControl.VideoManager

CameraPinchZoom {
    camera: QtObject {
        property bool hasZoom: true
        property var steps: []

        function stepZoom(direction) {
            steps.push(direction)
        }
    }
}
)QML";

// The compass strip, 10 pixels per degree, of a stand-in vehicle that has all it marks at one bearing.
constexpr const char* kCompassStripQml = R"QML(
import QtQuick
import QGroundControl.FlyView

FlyViewCompassStrip {
    id: root

    property real heading: 0
    property real bearing: 0
    property real speed: 5
    property bool inMission: true

    width: 1200
    vehicle: QtObject {
        property var heading: ({ rawValue: root.heading })
        property var headingToHome: ({ rawValue: root.bearing })
        property var headingToNextWP: ({ rawValue: root.bearing })
        property var distanceToHome: ({ value: 340.4, units: "m" })
        property var groundSpeed: ({ rawValue: root.speed })
        property var gps: ({ courseOverGround: { rawValue: root.bearing } })
        property var gimbalController: ({ activeGimbal: { bodyYaw: { rawValue: root.bearing - root.heading } } })
        property string flightMode: root.inMission ? "Mission" : "Hold"
        property string missionFlightMode: "Mission"
    }
}
)QML";

// The tracking of a stand-in camera, which records what it is told to track and then reports tracking it.
constexpr const char* kCameraTrackingQml = R"QML(
import QtQuick
import QGroundControl
import QGroundControl.VideoManager

OnScreenCameraTrackingController {
    width: 400
    height: 400
    camera: QtObject {
        property int trackingState: MavlinkCameraControlInterface.TRACKING_CHOOSING
        property bool supportsTrackingPoint: true
        property bool supportsTrackingRect: true
        property bool trackingImageIsActive: false
        property bool trackingImageIsPoint: false
        property point trackingImagePoint
        property real trackingImageRadius: 0
        property rect trackingImageRect
        property int requests: 0

        function startTrackingPoint(point, radius) {
            requests++
            trackingState = MavlinkCameraControlInterface.TRACKING_ACTIVE
            trackingImagePoint = point
            trackingImageRadius = radius
            trackingImageIsPoint = true
            trackingImageIsActive = true
        }

        function startTrackingRect(rect) {
            requests++
            trackingState = MavlinkCameraControlInterface.TRACKING_ACTIVE
            trackingImageRect = rect
            trackingImageIsPoint = false
            trackingImageIsActive = true
        }
    }
}
)QML";

// The Fly View's video and tiles, with the video in the main view and a stand-in for the map.
constexpr const char* kFlyViewVideoQml = R"QML(
import QtQuick
import QGroundControl
import QGroundControl.FlyView

Item {
    id: root

    property alias videoManager: video.videoManager
    readonly property alias canChooseTarget: video.canChooseTarget
    // A stand-in camera that tracks points, and counts those it is told to.
    property QtObject camera: QtObject {
        property int currentStream: 0
        property bool hasZoom: true
        property int trackingState: MavlinkCameraControlInterface.TRACKING_CHOOSING
        property bool supportsTrackingPoint: true
        property bool supportsTrackingRect: false
        property bool trackingImageIsActive: false
        property int points: 0

        function startTrackingPoint(point, radius) {
            points++
        }
    }
    // The video's obstacle overlay takes the vehicle from the view it is in.
    property var _activeVehicle: null

    width: 800
    height: 400

    FlyViewVideo {
        id: video
        anchors.fill: parent
        shown: !tiles.mapIsMain
        camera: root.camera
    }

    Item {
        objectName: "map"
        parent: tiles.mapTarget ? tiles.mapTarget : root
        anchors.fill: parent
    }

    FlyViewTiles {
        id: tiles
        objectName: "flyViewTiles"
        z: 1
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        videoManager: root.videoManager
        maximumWidth: root.width
        viewWidth: root.width
        viewHeight: root.height
        _mapChosen: false
        _expanded: true
        _tileLines: 0
    }
}
)QML";

/// The video tiles below @p item that show, in the strip's order.
QList<QQuickItem*> shownTiles(const QQuickItem* item)
{
    QList<QQuickItem*> shown;
    for (QQuickItem* const child : item->childItems()) {
        if (!child->isVisible()) {
            continue;
        }
        if (child->objectName() == QLatin1String("flyViewVideoTile")) {
            shown.append(child);
        } else {
            shown.append(shownTiles(child));
        }
    }
    return shown;
}

VideoStreamController* sourceOf(const QQuickItem* tile)
{
    return tile->property("source").value<VideoStreamController*>();
}

void clickOn(QQuickWindow* window, const QQuickItem* item)
{
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, item->mapToScene(item->boundingRect().center()).toPoint());
}

}  // namespace

void VideoQmlTest::_testPlaceholderTellsWhyThereIsNoVideo_data()
{
    QTest::addColumn<int>("reason");
    QTest::addColumn<QString>("text");

    QTest::newRow("awaited") << int(VideoManager::NoVideoReason::Waiting) << "WAITING FOR VIDEO";
    QTest::newRow("stopped") << int(VideoManager::NoVideoReason::Stopped) << "VIDEO STOPPED";
    QTest::newRow("disarmed") << int(VideoManager::NoVideoReason::DisabledWhileDisarmed) << "VIDEO DISABLED WHILE DISARMED";
    QTest::newRow("stopped and disarmed") << int(VideoManager::NoVideoReason::Stopped) << "VIDEO STOPPED";
}

void VideoQmlTest::_testPlaceholderTellsWhyThereIsNoVideo()
{
    QFETCH(int, reason);
    QFETCH(QString, text);

    QmlFactory engine;
    const std::unique_ptr<QQuickItem> placeholder = engine.create<QQuickItem>(kPlaceholderQml, {{QStringLiteral("videoManager"), QVariant::fromValue(_videoManager.get())}});
    QVERIFY2(placeholder, qPrintable(engine.lastError()));
    // Items outside a scene are never visible.
    QQuickWindow window;
    placeholder->setParentItem(window.contentItem());
    QVERIFY(showsText(placeholder.get(), QStringLiteral("WAITING FOR VIDEO")));

    const QString row = QString::fromLatin1(QTest::currentDataTag());
    if (row.contains(QLatin1String("disarmed"))) {
        _facts->set(_videoSettings->disableWhenDisarmed(), true);
        _videoManager->_onArmedChanged(false);
    }
    if (row.contains(QLatin1String("stopped"))) {
        _videoManager->stopVideo();
    }
    QCOMPARE(int(_videoManager->noVideoReason()), reason);
    QVERIFY(showsText(placeholder.get(), text));

    _videoManager->startVideo();
    QCOMPARE(_videoManager->noVideoReason(), VideoManager::NoVideoReason::Waiting);
}

void VideoQmlTest::_testQmlVideoOutputRegistersItself()
{
    QmlFactory engine;
    std::unique_ptr<QQuickItem> root = engine.create<QQuickItem>(kStreamOutputQml, {{QStringLiteral("stream"), QVariant::fromValue(_videoManager->primaryStream())}});
    QVERIFY2(root, qPrintable(engine.lastError()));
    auto* const holder = root->findChild<QQuickItem*>(QStringLiteral("holder"));
    auto* const output = root->findChild<QQuickItem*>(QStringLiteral("output"));
    QVERIFY(holder && output);

    QCOMPARE(_videoManager->primaryStream()->videoOutput(), output);
    QCOMPARE(_primary->videoOutput(), output);
    QCOMPARE(_primary->videoOutputChanges, 1);

    // Each move to another window (a detached tile) re-attaches the output.
    QQuickWindow mainWindow;
    QQuickWindow popOutWindow;
    root->setParentItem(mainWindow.contentItem());
    QCOMPARE(_primary->videoOutputChanges, 2);
    holder->setParentItem(popOutWindow.contentItem());
    QCOMPARE(_primary->videoOutputChanges, 3);
    QCOMPARE(_primary->videoOutput(), output);

    // The output follows a change of the stream to show, as the main picture's when a stream in a tile takes its
    // place. The stream it leaves is without an output on the next pass, no other output having taken it over.
    const auto current = makeStreamInfo(VIDEO_STREAM_TYPE_RTPUDP, "5601");
    const auto other = makeStreamInfo(VIDEO_STREAM_TYPE_RTPUDP, "5602");
    _videoManager->_setAdvertisedStreams({current.get(), nullptr, QString()}, {{other.get(), nullptr, QString()}});
    VideoStreamController* const otherStream = _videoManager->_sources.last();
    const FakeVideoReceiver* const otherReceiver = _receiverOf(otherStream);
    QVERIFY(root->setProperty("stream", QVariant::fromValue(otherStream)));
    QCOMPARE(otherStream->videoOutput(), output);
    QCOMPARE(otherReceiver->videoOutput(), output);
    QCOMPARE(_videoManager->primaryStream()->videoOutput(), nullptr);
    _settle();
    QCOMPARE(_primary->videoOutput(), nullptr);

    holder->setParentItem(root.get());
    root.reset();
    QCOMPARE(otherReceiver->videoOutput(), nullptr);
}

void VideoQmlTest::_testStreamStatsReachQml()
{
    VideoStreamController* const stream = _videoManager->primaryStream();
    QmlFactory engine;
    const std::unique_ptr<QQuickItem> group = engine.create<QQuickItem>(kStatsGroupQml, {{QStringLiteral("stream"), QVariant::fromValue(stream)}});
    QVERIFY2(group, qPrintable(engine.lastError()));
    // Items outside a scene are never visible.
    QQuickWindow window;
    group->setParentItem(window.contentItem());
    QSignalSpy statsSpy(stream, &VideoStreamController::statsChanged);
    QVERIFY(!group->isVisible());

    VideoStreamStats stats;
    stats.valid = true;
    stats.fps = 29.5;
    stats.decoder = QStringLiteral("avdec_h264");
    _primary->setStats(stats);
    QCOMPARE(statsSpy.count(), 1);
    QVERIFY(stream->stats() == stats);
    QVERIFY(group->isVisible());
    // A stream that isn't decoded, as one whose tile isn't shown, shows no frames to count.
    QVERIFY(!showsText(group.get(), QStringLiteral("29.5 fps")));
    _primary->setDecoding(true);
    QVERIFY(showsText(group.get(), QStringLiteral("29.5 fps")));
    QVERIFY(showsText(group.get(), QStringLiteral("avdec_h264 (software)")));
    // A stream without RTP counters hides the rows that need them.
    QVERIFY(!showsText(group.get(), QStringLiteral("Packet loss")));

    QVERIFY(showsText(group.get(), QStringLiteral("RTP/UDP (H.264)")));
    QVERIFY(showsText(group.get(), QStringLiteral("0:00")));
    // Counts that are still zero, and what wasn't measured, stay hidden.
    QVERIFY(!showsText(group.get(), QStringLiteral("Decoder restarts")));
    QVERIFY(!showsText(group.get(), QStringLiteral("Keyframe interval")));
    QVERIFY(!showsText(group.get(), QStringLiteral("Recording")));

    // A stream without a jitter buffer counts its RTP packets itself: what it hasn't measured, and what only a jitter
    // buffer tells, stays hidden.
    stats.packetsLost = 3;
    stats.lossPercent = 1.5;
    _primary->setStats(stats);
    QCOMPARE(statsSpy.count(), 2);
    QVERIFY(showsText(group.get(), QStringLiteral("1.5% (3 packets)")));
    QVERIFY(!showsText(group.get(), QStringLiteral("Jitter")));
    QVERIFY(!showsText(group.get(), QStringLiteral("Late / duplicate packets")));
    QVERIFY(!showsText(group.get(), QStringLiteral("Retransmissions")));

    stats.jitterMs = 2.0;
    stats.packetsLate = 1;
    stats.packetsDuplicate = 0;
    stats.rtxRequested = 4;
    stats.rtxRecovered = 3;
    stats.keyframeIntervalMs = 1000.0;
    stats.decoderRestarts = 2;
    stats.uptimeMs = 3'725'000;
    stats.recordingMs = 65'000;
    stats.recordingBytes = 2 * 1024 * 1024;
    stats.codec = QStringLiteral("H.264");
    _primary->setStats(stats);
    QCOMPARE(statsSpy.count(), 3);
    QVERIFY(showsText(group.get(), QStringLiteral("Packet loss")));
    QVERIFY(showsText(group.get(), QStringLiteral("1.5% (3 packets)")));
    QVERIFY(showsText(group.get(), QStringLiteral("2.0 ms")));
    QVERIFY(showsText(group.get(), QStringLiteral("1 / 0")));
    QVERIFY(showsText(group.get(), QStringLiteral("4 requested, 3 recovered")));
    QVERIFY(showsText(group.get(), QStringLiteral("1.0 s")));
    QVERIFY(showsText(group.get(), QStringLiteral("Decoder restarts")));
    QVERIFY(showsText(group.get(), QStringLiteral("1:02:05")));
    QVERIFY(showsText(group.get(), QStringLiteral("1:05, 2.0MB")));

    // The same measurement again is no change, and another source's are its own.
    _primary->setStats(stats);
    _videoManager->uvcCamera()->setStats(stats);
    QCOMPARE(statsSpy.count(), 3);

    // A camera's advertised stream follows the measured values.
    mavlink_video_stream_information_t info{};
    info.type = VIDEO_STREAM_TYPE_RTPUDP;
    info.encoding = VIDEO_STREAM_ENCODING_H264;
    info.framerate = 30.0f;
    info.bitrate = 8'000'000;
    info.resolution_h = 1280;
    info.resolution_v = 720;
    (void) qstrncpy(info.uri, "5601", sizeof(info.uri));
    (void) qstrncpy(info.name, "Main camera", sizeof(info.name));
    QGCVideoStreamInfo cameraStream(info);
    stream->setStreamInfo(&cameraStream);
    _settle();
    QVERIFY(showsText(group.get(), QStringLiteral("Main camera")));
    QVERIFY(showsText(group.get(), QStringLiteral("29.5 fps (camera 30 fps)")));
    QVERIFY(showsText(group.get(), QStringLiteral("0 kbit/s (camera 8.0 Mbit/s)")));
    QVERIFY(showsText(group.get(), QStringLiteral("H.264 (camera 1280 × 720)")));
    stream->setStreamInfo(nullptr);
    _settle();

    // A receiver going away takes its measurements with it.
    stream->setReceiver(nullptr);
    _primary = nullptr;
    QCOMPARE(statsSpy.count(), 4);
    QVERIFY(!group->isVisible());
}

void VideoQmlTest::_testStatsGroupShowsCamera()
{
    const QString name = QStringLiteral("QGC Test Camera");
    VideoStreamController* const cameraSource = _videoManager->_cameraSource;
    UVCCameraController* const camera = _videoManager->uvcCamera();
    QmlFactory engine;
    const std::unique_ptr<QQuickItem> group = engine.create<QQuickItem>(kStatsGroupQml, {{QStringLiteral("stream"), QVariant::fromValue(cameraSource)}});
    QVERIFY2(group, qPrintable(engine.lastError()));
    // Items outside a scene are never visible.
    QQuickWindow window;
    group->setParentItem(window.contentItem());
    QVERIFY(!group->isVisible());

    // What a camera measures: its frames, and the frame rate it is set up for.
    VideoStreamStats stats;
    stats.valid = true;
    stats.fps = 30.0;
    stats.cameraFps = 30.0;
    stats.bitrateKbps = -1.0;
    stats.framesDropped = -1;
    stats.codec = QStringLiteral("MJPEG");
    stats.gpuPath = QStringLiteral("CPU");
    stats.uptimeMs = 1000;
    camera->setVideoSize(QSize(640, 480));
    camera->setDecoding(true);
    camera->setStats(stats);
    QVERIFY(group->isVisible());
    QVERIFY(showsText(group.get(), QStringLiteral("30.0 fps (camera 30 fps)")));
    QVERIFY(showsText(group.get(), QStringLiteral("640 × 480 MJPEG")));
    QVERIFY(showsText(group.get(), QStringLiteral("CPU")));
    QVERIFY(showsText(group.get(), QStringLiteral("0:01")));
    // Nothing of what only a stream tells, nor what a camera doesn't count.
    for (const char* const row : {"Source", "URL", "Dropped", "Bitrate", "Decoder", "Latency"}) {
        QVERIFY2(!showsText(group.get(), QString::fromLatin1(row)), row);
    }
    // Without a camera selected there is no row for its name.
    QVERIFY(!showsText(group.get(), QStringLiteral("Camera")));

    _videoManager->_cameraAttached = [name](const QString& camera) { return camera == name; };
    _facts->set(_videoSettings->videoSource(), name);
    // The camera the test attached isn't one Qt knows.
    expectLogMessage("Video.UVCCameraController", QtWarningMsg, QRegularExpression(QStringLiteral("No camera named")));
    _settle();
    verifyExpectedLogMessage();
    camera->setStats(stats);
    QVERIFY(showsText(group.get(), QStringLiteral("Camera")));
    QVERIFY(showsText(group.get(), name));
}

void VideoQmlTest::_testVideoHealthReportsMeasuredSource()
{
    QmlFactory engine;
    const std::unique_ptr<QObject> health = engine.create(kVideoHealthQml);
    QVERIFY2(health, qPrintable(engine.lastError()));
    QVERIFY(health->setProperty("videoManager", QVariant::fromValue(_videoManager.get())));
    const auto shown = [&health] { return health->property("shown").toBool(); };
    const auto fps = [&health] {
        const auto stats = health->property("stats").value<VideoStreamStats>();
        return stats.valid ? stats.fps : -1.0;
    };

    // Only a stream in a tile is measured: the figures are its own.
    const auto current = makeStreamInfo(VIDEO_STREAM_TYPE_RTPUDP, "5601");
    const auto other = makeStreamInfo(VIDEO_STREAM_TYPE_RTPUDP, "5602");
    _videoManager->_setAdvertisedStreams({current.get(), nullptr, QString()}, {{other.get(), nullptr, QString()}});
    _settle();
    FakeVideoReceiver* const tile = _receiverOf(_videoManager->_sources.last());
    VideoStreamStats tileStats;
    tileStats.valid = true;
    tileStats.fps = 9.0;
    tile->setStats(tileStats);
    QVERIFY(shown());
    QCOMPARE(fps(), 9.0);

    // The primary stream's come before them.
    VideoStreamStats primaryStats;
    primaryStats.valid = true;
    primaryStats.fps = 30.0;
    _primary->setStats(primaryStats);
    QCOMPARE(fps(), 30.0);

    // No source is measured, and the video is awaited: the state says so.
    _primary->setStats({});
    tile->setStats({});
    QVERIFY(shown());
    QCOMPARE(fps(), -1.0);
    QCOMPARE(health->property("stateText").toString(), QStringLiteral("Waiting"));

    // The USB camera runs in the primary stream's place.
    UVCCameraController* const camera = _videoManager->uvcCamera();
    VideoStreamStats cameraStats;
    cameraStats.valid = true;
    cameraStats.fps = 25.0;
    camera->setStats(cameraStats);
    QVERIFY(shown());
    QCOMPARE(fps(), 25.0);

    // A source that drops frames degrades the video, whichever source the figures are of.
    QVERIFY(!_videoManager->degraded());
    cameraStats.droppedFps = 2.0;
    camera->setStats(cameraStats);
    QVERIFY(_videoManager->degraded());
    _primary->setStats(primaryStats);
    QCOMPARE(fps(), 30.0);
    QVERIFY(_videoManager->degraded());
    // With the primary stream in a tile, the figures are those of the camera that took the main picture from it.
    _videoManager->primaryStream()->setTile(true);
    QCOMPARE(fps(), 25.0);
    _videoManager->primaryStream()->setTile(false);
    camera->setStats({});
    QVERIFY(!_videoManager->degraded());
}

void VideoQmlTest::_testSourceStatsShowMeasuredSources()
{
    QmlFactory engine;
    const std::unique_ptr<QQuickItem> sourceStats = engine.create<QQuickItem>(kSourceStatsQml, {{QStringLiteral("videoManager"), QVariant::fromValue(_videoManager.get())}});
    QVERIFY2(sourceStats, qPrintable(engine.lastError()));
    // Items outside a scene are never visible.
    QQuickWindow window;
    sourceStats->setParentItem(window.contentItem());
    QVERIFY(showsText(sourceStats.get(), QStringLiteral("No video stream")));

    // Each source has a group.
    const auto sourceGroups = [&sourceStats] {
        QList<QQuickItem*> groups;
        for (QQuickItem* const child : sourceStats->childItems()) {
            if (child->property("stream").isValid()) {
                groups.append(child);
            }
        }
        return groups;
    };
    QList<QQuickItem*> groups = sourceGroups();
    QCOMPARE(groups.size(), 2);
    const auto group = [&groups](int index) { return groups.at(index); };
    QCOMPARE(group(0)->property("stream").value<VideoStreamController*>(), _videoManager->primaryStream());
    QCOMPARE(group(0)->property("heading").toString(), QStringLiteral("Video"));
    UVCCameraController* const camera = _videoManager->uvcCamera();
    QCOMPARE(group(1)->property("stream").value<VideoStreamController*>(), _videoManager->_cameraSource);
    QCOMPARE(group(1)->property("heading").toString(), QStringLiteral("USB Camera"));

    // A group shows while its source is measured.
    const std::array<std::function<void(const VideoStreamStats&)>, 2> setStats{
        [this](const VideoStreamStats& stats) { _primary->setStats(stats); },
        [camera](const VideoStreamStats& stats) { camera->setStats(stats); },
    };
    VideoStreamStats measured;
    measured.valid = true;
    for (size_t shown = 0; shown < setStats.size(); ++shown) {
        setStats.at(shown)(measured);
        QVERIFY(!showsText(sourceStats.get(), QStringLiteral("No video stream")));
        for (size_t index = 0; index < setStats.size(); ++index) {
            QCOMPARE(groups.at(index)->isVisible(), index == shown);
        }
        setStats.at(shown)({});
    }
    QVERIFY(showsText(sourceStats.get(), QStringLiteral("No video stream")));

    // A stream in a tile gets a group too, under its name.
    const auto current = makeStreamInfo(VIDEO_STREAM_TYPE_RTPUDP, "5601");
    const auto other = makeStreamInfo(VIDEO_STREAM_TYPE_RTPUDP, "5602");
    _videoManager->_setAdvertisedStreams({current.get(), nullptr, QStringLiteral("Main")}, {{other.get(), nullptr, QStringLiteral("Gimbal: Wide")}});
    groups = sourceGroups();
    QCOMPARE(groups.size(), 3);
    QCOMPARE(group(2)->property("stream").value<VideoStreamController*>(), _videoManager->_sources.last());
    QCOMPARE(group(2)->property("heading").toString(), QStringLiteral("Gimbal: Wide"));
    QCOMPARE(group(0)->property("heading").toString(), QStringLiteral("Video"));
}

void VideoQmlTest::_testVideoViewFitsVideo_data()
{
    // For a stream of 64 × 48 frames in a view 400 high: the view's width, the ratio its picture is forced to, whether
    // the fitted video takes its width from the view's height, and its height from the view's width, and whether it is
    // cropped to the view.
    QTest::addColumn<int>("fitMode");
    QTest::addColumn<qreal>("viewWidth");
    QTest::addColumn<int>("forced");
    QTest::addColumn<bool>("widthFromHeight");
    QTest::addColumn<bool>("heightFromWidth");
    QTest::addColumn<bool>("crops");

    const int own = VideoSettings::AspectRatioAuto;
    const int whole = VideoSettings::VideoFitWholePicture;
    const int fill = VideoSettings::VideoFitFillWindow;
    QTest::newRow("whole, narrower view") << whole << 400.0 << own << false << true << false;
    QTest::newRow("whole, wider view") << whole << 800.0 << own << true << false << false;
    QTest::newRow("fill, narrower view") << fill << 400.0 << own << true << false << true;
    QTest::newRow("fill, wider view") << fill << 800.0 << own << false << true << true;
    const int forced = VideoSettings::AspectRatio16x9;
    QTest::newRow("forced, whole") << whole << 400.0 << forced << false << true << false;
    QTest::newRow("forced, fill") << fill << 400.0 << forced << true << false << true;
}

void VideoQmlTest::_testVideoViewFitsVideo()
{
    QFETCH(int, fitMode);
    QFETCH(qreal, viewWidth);
    QFETCH(int, forced);
    QFETCH(bool, widthFromHeight);
    QFETCH(bool, heightFromWidth);
    QFETCH(bool, crops);

    _facts->set(_videoSettings->videoFit(), fitMode);
    _facts->set(_videoSettings->forcedAspectRatio(), forced);
    QmlFactory engine;
    const std::unique_ptr<QQuickItem> view = engine.create<QQuickItem>(kVideoViewQml, {{QStringLiteral("videoManager"), QVariant::fromValue(_videoManager.get())}});
    QVERIFY2(view, qPrintable(engine.lastError()));
    view->setWidth(viewWidth);
    auto* const output = view->findChild<QQuickItem*>(QStringLiteral("videoViewOutput"));
    QVERIFY(output);

    // The video's own ratio is its frames', which the first one tells; until then the video fills the view.
    const bool isForced = forced != VideoSettings::AspectRatioAuto;
    const qreal aspectRatio = isForced ? VideoSettings::aspectRatioOf(forced) : (64.0 / 48.0);
    if (!isForced) {
        QCOMPARE(view->property("videoWidth").toReal(), viewWidth);
        QCOMPARE(view->property("videoHeight").toReal(), 400.0);
    }
    showFrame(output, VideoTestHelpers::redTopLeftQuadrant());
    QTRY_COMPARE_WITH_TIMEOUT(output->property("implicitHeight").toReal(), 48.0, TestTimeout::shortMs());
    QCOMPARE(view->property("_ar").toReal(), aspectRatio);

    const QSizeF fitted(widthFromHeight ? (400 * aspectRatio) : viewWidth, heightFromWidth ? (viewWidth / aspectRatio) : 400);
    QCOMPARE(view->property("videoWidth").toReal(), fitted.width());
    QCOMPARE(view->property("videoHeight").toReal(), fitted.height());

    // Where the output draws. The video's own picture is fitted by the output, which fills the view; a forced one
    // is the whole video, stretched over the fitted rectangle.
    const QRectF drawn = output->mapRectToItem(view.get(), QRectF(0, 0, output->width(), output->height()));
    if (isForced) {
        QCOMPARE(output->property("fillMode").toInt(), static_cast<int>(Qt::IgnoreAspectRatio));
        // To the precision of the item's transform, which is single.
        QVERIFY2(qAbs(drawn.width() - fitted.width()) < 0.01, qPrintable(QString::number(drawn.width())));
        QVERIFY2(qAbs(drawn.height() - fitted.height()) < 0.01, qPrintable(QString::number(drawn.height())));
        QVERIFY(QLineF(drawn.center(), QPointF(viewWidth / 2, 200)).length() < 0.01);
    } else {
        QCOMPARE(output->property("fillMode").toInt(), static_cast<int>(crops ? Qt::KeepAspectRatioByExpanding : Qt::KeepAspectRatio));
        QCOMPARE(drawn, QRectF(0, 0, viewWidth, 400));
    }
}

void VideoQmlTest::_testTelemetryOverlayFollowsTelemetry()
{
    QmlFactory engine;
    const std::unique_ptr<QQuickItem> view = engine.create<QQuickItem>(kVideoViewQml, {{QStringLiteral("videoManager"), QVariant::fromValue(_videoManager.get())}});
    QVERIFY2(view, qPrintable(engine.lastError()));
    // Items outside a scene are never visible.
    QQuickWindow window;
    view->setParentItem(window.contentItem());
    auto* const overlay = view->findChild<QQuickItem*>(QStringLiteral("videoTelemetryOverlay"));
    QVERIFY(overlay);
    const auto setTelemetry = [this](const QString& text) {
        _videoManager->_telemetryOverlay->_text = text;
        emit _videoManager->_telemetryOverlay->textChanged();
    };

    _primary->setState(VideoReceiver::State::Streaming);
    _primary->setDecoding(true);
    QVERIFY(!overlay->isVisible());

    // The overlay is an item over the video: it shows the telemetry without waiting for a frame.
    setTelemetry(QStringLiteral("Alt: 10 m"));
    QVERIFY(overlay->isVisible());
    QVERIFY(showsText(view.get(), QStringLiteral("Alt: 10 m")));

    // No new frame for a while: the old one doesn't pass for live.
    QVERIFY(!showsText(view.get(), QStringLiteral("VIDEO FROZEN")));
    _videoManager->primaryStream()->_frozenTimer.setInterval(1);
    QTRY_VERIFY_WITH_TIMEOUT(showsText(view.get(), QStringLiteral("VIDEO FROZEN")), TestTimeout::shortMs());

    // The stream is lost: its last frame stays up, and the telemetry over it goes on.
    _primary->setDecoding(false);
    QVERIFY(_videoManager->primaryStream()->reconnecting());
    setTelemetry(QStringLiteral("Alt: 12 m"));
    QVERIFY(showsText(view.get(), QStringLiteral("Alt: 12 m")));
    QVERIFY(showsText(view.get(), QStringLiteral("VIDEO LOST - RECONNECTING")));

    setTelemetry(QString());
    QVERIFY(!overlay->isVisible());
}

void VideoQmlTest::_testCameraPinchAndWheelZoomSteps()
{
    QmlFactory engine;
    const std::unique_ptr<QObject> zoom = engine.create(kCameraPinchZoomQml);
    QVERIFY2(zoom, qPrintable(engine.lastError()));
    auto* const camera = zoom->property("camera").value<QObject*>();
    QVERIFY(camera);

    // Feeds one pinch's scales through it, as its pinch updates do, and returns the zoom steps the camera got.
    const auto pinch = [&zoom, camera](std::initializer_list<qreal> scales) {
        (void) camera->setProperty("steps", QVariantList());
        QVariant sent = 0;
        for (const qreal scale : scales) {
            QVariant next;
            if (!QMetaObject::invokeMethod(zoom.get(), "_stepToward", Q_RETURN_ARG(QVariant, next), Q_ARG(QVariant, scale), Q_ARG(QVariant, sent))) {
                return QVariantList({QStringLiteral("invoke failed")});
            }
            sent = next;
        }
        return camera->property("steps").toList();
    };

    // Two fingers that don't move send nothing; each 25% of spread or pinch sends one step, one per update.
    QCOMPARE(pinch({1.0, 1.0, 1.1}), QVariantList());
    QCOMPARE(pinch({1.0, 1.3, 1.3, 1.6}), QVariantList({1, 1}));
    QCOMPARE(pinch({1.0, 2.0, 2.0, 2.0}), QVariantList({1, 1, 1}));
    QCOMPARE(pinch({1.0, 0.75, 0.6}), QVariantList({-1, -1}));
    QCOMPARE(pinch({1.0, 1.3, 1.0}), QVariantList({1, -1}));

    const auto turnWheel = [&zoom, camera](std::initializer_list<qreal> angles) {
        (void) camera->setProperty("steps", QVariantList());
        for (const qreal angle : angles) {
            if (!QMetaObject::invokeMethod(zoom.get(), "_turnWheel", Q_ARG(QVariant, angle))) {
                return QVariantList({QStringLiteral("invoke failed")});
            }
        }
        return camera->property("steps").toList();
    };

    // Each notch of the wheel sends one step. Parts of a notch add up, until the wheel turns the other way.
    QCOMPARE(turnWheel({120, 120, -120}), QVariantList({1, 1, -1}));
    QCOMPARE(turnWheel({260, -240}), QVariantList({1, 1, -1, -1}));
    QCOMPARE(turnWheel({40, 40}), QVariantList());
    QCOMPARE(turnWheel({40}), QVariantList{1});
    QCOMPARE(turnWheel({100, -100}), QVariantList());
    QCOMPARE(turnWheel({-20}), QVariantList{-1});
}

void VideoQmlTest::_testCompassStripMarksBearings_data()
{
    QTest::addColumn<qreal>("heading");
    QTest::addColumn<qreal>("bearing");
    // From the middle of the strip, which shows 60 degrees to each side.
    QTest::addColumn<int>("offset");

    QTest::newRow("right") << 90.0 << 120.0 << 30;
    QTest::newRow("left") << 90.0 << 60.0 << -30;
    QTest::newRow("right, across north") << 350.0 << 20.0 << 30;
    QTest::newRow("left, across north") << 10.0 << 340.0 << -30;
    QTest::newRow("beyond the right end") << 300.0 << 40.0 << 100;
    QTest::newRow("beyond the left end") << 40.0 << 300.0 << -100;
}

void VideoQmlTest::_testCompassStripMarksBearings()
{
    QFETCH(qreal, heading);
    QFETCH(qreal, bearing);
    QFETCH(int, offset);

    QmlFactory engine;
    const std::unique_ptr<QQuickItem> strip = engine.create<QQuickItem>(kCompassStripQml, {{QStringLiteral("heading"), heading}, {QStringLiteral("bearing"), bearing}});
    QVERIFY2(strip, qPrintable(engine.lastError()));
    QVERIFY(strip->property("available").toBool());
    QVERIFY(showsText(strip.get(), QStringLiteral("%1°").arg(heading)));
    QVERIFY(showsText(strip.get(), QStringLiteral("340 m")));

    const bool beyond = qAbs(offset) > 60;
    for (const QString& name : {QStringLiteral("compassStrip_home"), QStringLiteral("compassStrip_waypoint"), QStringLiteral("compassStrip_gimbal")}) {
        auto* const marker = strip->findChild<QQuickItem*>(name);
        QVERIFY2(marker && marker->isVisible(), qPrintable(name));
        // Its position in the strip needs its width.
        marker->ensurePolished();
        QCOMPARE(marker->findChild<QQuickItem*>(QStringLiteral("beyondLeft"))->isVisible(), beyond && (offset < 0));
        QCOMPARE(marker->findChild<QQuickItem*>(QStringLiteral("beyondRight"))->isVisible(), beyond && (offset > 0));
        const qreal expected = !beyond ? (600 + (offset * 10)) : ((offset < 0) ? (marker->width() / 2) : (1200 - (marker->width() / 2)));
        QCOMPARE_LT(qAbs(marker->x() + (marker->width() / 2) - expected), 0.01);
    }
    // Every 15 degrees has its label, fainter behind the heading, but for those that the camera would cover in part
    const auto* const headingBox = strip->findChild<QQuickItem*>(QStringLiteral("compassStrip_headingBox"));
    const auto* const camera = strip->findChild<QQuickItem*>(QStringLiteral("compassStrip_gimbal"));
    QVERIFY(headingBox);
    const auto rectOf = [](const QQuickItem* item) { return item->mapRectToScene(item->boundingRect()); };
    const qreal numberMargin = (headingBox->width() - headingBox->property("numberWidth").toReal()) / 2;
    const QRectF numberRect = rectOf(headingBox).adjusted(numberMargin, 0, -numberMargin, 0);
    int labelsShown = 0;
    for (const QQuickItem* const tick : headingBox->parentItem()->childItems()) {
        for (const QQuickItem* const label : tick->childItems()) {
            const QString prefix = QStringLiteral("compassStrip_label");
            if (!tick->isVisible() || !label->objectName().startsWith(prefix) || (label->objectName().mid(prefix.size()).toInt() % 15 != 0)) {
                continue;
            }
            QVERIFY2(label->isVisible() != rectOf(label).intersects(rectOf(camera)), qPrintable(label->objectName()));
            QVERIFY2((label->opacity() < 1) == rectOf(label).intersects(numberRect), qPrintable(label->objectName()));
            labelsShown += label->isVisible();
        }
    }
    QCOMPARE_GE(labelsShown, 5);
    // The direction of travel only shows drift: backwards it has no marker.
    const auto* const course = strip->findChild<QQuickItem*>(QStringLiteral("compassStrip_course"));
    QVERIFY(course);
    QCOMPARE(course->isVisible(), !beyond);

    // Neither standing still nor out of a mission is there anything to mark, and home may not be known.
    (void) strip->setProperty("speed", 0.1);
    QVERIFY(!course->isVisible());
    (void) strip->setProperty("inMission", false);
    QVERIFY(!strip->findChild<QQuickItem*>(QStringLiteral("compassStrip_waypoint"))->isVisible());
    (void) strip->setProperty("bearing", qQNaN());
    QVERIFY(!strip->findChild<QQuickItem*>(QStringLiteral("compassStrip_home"))->isVisible());
    (void) strip->setProperty("vehicle", QVariant::fromValue(nullptr));
    QVERIFY(!strip->property("available").toBool());
}

void VideoQmlTest::_testCameraTracksWhatIsPointedAt_data()
{
    QTest::addColumn<int>("rotation");
    QTest::addColumn<bool>("mirrored");
    // Where the camera has, in the picture it sends, what is shown at (0.25, 0.1) and at (0.5, 0.4).
    QTest::addColumn<QPointF>("first");
    QTest::addColumn<QPointF>("second");

    QTest::newRow("as sent") << 0 << false << QPointF(0.25, 0.1) << QPointF(0.5, 0.4);
    QTest::newRow("90") << 90 << false << QPointF(0.1, 0.75) << QPointF(0.4, 0.5);
    QTest::newRow("180") << 180 << false << QPointF(0.75, 0.9) << QPointF(0.5, 0.6);
    QTest::newRow("270") << 270 << false << QPointF(0.9, 0.25) << QPointF(0.6, 0.5);
    QTest::newRow("mirrored") << 0 << true << QPointF(0.75, 0.1) << QPointF(0.5, 0.4);
    QTest::newRow("90, mirrored") << 90 << true << QPointF(0.1, 0.25) << QPointF(0.4, 0.5);
}

void VideoQmlTest::_testCameraTracksWhatIsPointedAt()
{
    QFETCH(int, rotation);
    QFETCH(bool, mirrored);
    QFETCH(QPointF, first);
    QFETCH(QPointF, second);

    // The camera sends a picture twice as wide as it is high, letterboxed in the view, or pillarboxed once turned.
    const QSizeF video = (rotation % 180) ? QSizeF(200, 400) : QSizeF(400, 200);
    const QRectF shown(QPointF((400 - video.width()) / 2, (400 - video.height()) / 2), video);
    const auto onScreen = [&shown](qreal x, qreal y) { return shown.topLeft() + QPointF(x * shown.width(), y * shown.height()); };
    QmlFactory engine;
    const QVariantMap shape{{QStringLiteral("videoWidth"), video.width()},
                            {QStringLiteral("videoHeight"), video.height()},
                            {QStringLiteral("pictureRotation"), rotation},
                            {QStringLiteral("pictureMirrored"), mirrored}};
    const std::unique_ptr<QObject> tracking = engine.create(kCameraTrackingQml, shape);
    QVERIFY2(tracking, qPrintable(engine.lastError()));
    auto* const camera = tracking->property("camera").value<QObject*>();
    QVERIFY(camera);
    const auto* const status = tracking->findChild<QQuickItem*>(QStringLiteral("cameraTrackingStatus"));
    QVERIFY(status);
    const auto call = [&tracking](const char* function, QPointF at) {
        return QMetaObject::invokeMethod(tracking.get(), function, Q_ARG(QVariant, at.x()), Q_ARG(QVariant, at.y()));
    };
    const auto near = [](const QRectF& a, const QRectF& b) {
        return (QLineF(a.topLeft(), b.topLeft()).length() < 0.01) && (QLineF(a.bottomRight(), b.bottomRight()).length() < 0.01);
    };
    const auto marked = [status] { return QRectF(status->position(), status->size()); };

    // A click has the camera track the point of its own picture, which is marked where it was clicked.
    const QPointF click = onScreen(0.25, 0.1);
    QVERIFY(call("mouseClicked", click));
    QCOMPARE(camera->property("requests").toInt(), 1);
    QCOMPARE_LT(QLineF(camera->property("trackingImagePoint").toPointF(), first).length(), 0.0001);
    // A fraction of the width of the camera's picture: 400, however it is turned.
    QCOMPARE(camera->property("trackingImageRadius").toReal(), 20.0 / 400.0);
    QVERIFY(status->isVisible());
    QVERIFY(near(marked(), QRectF(click - QPointF(20, 20), QSizeF(40, 40))));

    // Clicks and drags are for the gimbal again, until the user asks to choose another target.
    QVERIFY(call("mouseClicked", onScreen(0.5, 0.4)));
    QVERIFY(call("mouseDragStart", onScreen(0.5, 0.4)));
    QVERIFY(call("mouseDragEnd", click));
    QCOMPARE(camera->property("requests").toInt(), 1);
    (void) camera->setProperty("trackingState", MavlinkCameraControlInterface::TRACKING_CHOOSING);

    // So does a drag with the rectangle.
    QVERIFY(call("mouseDragStart", onScreen(0.5, 0.4)));
    QVERIFY(call("mouseDragPositionChanged", click));
    QVERIFY(call("mouseDragEnd", click));
    QCOMPARE(camera->property("requests").toInt(), 2);
    QVERIFY(near(camera->property("trackingImageRect").toRectF(), QRectF(first, second).normalized()));
    QVERIFY(near(marked(), QRectF(click, onScreen(0.5, 0.4))));

    // There is nothing to track beside the picture.
    (void) camera->setProperty("trackingState", MavlinkCameraControlInterface::TRACKING_CHOOSING);
    QVERIFY(call("mouseClicked", QPointF(5, 5)));
    QVERIFY(call("mouseClicked", QPointF(395, 395)));
    QCOMPARE(camera->property("requests").toInt(), 2);
}

std::unique_ptr<QQuickItem> VideoQmlTest::_showFlyView(TestFixtures::QmlFactory& engine, QQuickWindow& window)
{
    std::unique_ptr<QQuickItem> flyView = engine.create<QQuickItem>(kFlyViewVideoQml, {{QStringLiteral("videoManager"), QVariant::fromValue(_videoManager.get())}});
    if (flyView) {
        window.resize(800, 400);
        flyView->setParentItem(window.contentItem());
        window.show();
        if (!QTest::qWaitForWindowExposed(&window)) {
            return nullptr;
        }
    }
    _settle();
    return flyView;
}

void VideoQmlTest::_playTileCamera()
{
    const QString camera = QStringLiteral("QGC Test Camera");
    _videoManager->_cameraAttached = [camera](const QString& name) { return name == camera; };
    _facts->set(_videoSettings->uvcTileCamera(), camera);
    // The camera the test attached isn't one Qt knows.
    expectLogMessage("Video.UVCCameraController", QtWarningMsg, QRegularExpression(QStringLiteral("No camera named")));
    _settle();
    verifyExpectedLogMessage();
}

void VideoQmlTest::_testTilesShowEveryOtherSource()
{
    const auto current = makeStreamInfo(VIDEO_STREAM_TYPE_RTPUDP, "5601");
    std::vector<decltype(makeStreamInfo(VIDEO_STREAM_TYPE_RTPUDP, ""))> infos;
    QList<VideoManager::AdvertisedStream> others;
    constexpr int kOthers = 8;
    for (int i = 0; i < kOthers; i++) {
        infos.push_back(makeStreamInfo(VIDEO_STREAM_TYPE_RTPUDP, qPrintable(QString::number(5602 + i))));
        others.append({infos.back().get(), nullptr, QStringLiteral("Stream %1").arg(i)});
    }
    _videoManager->_setAdvertisedStreams({current.get(), nullptr, QStringLiteral("Main")}, others);
    _settle();

    QmlFactory engine;
    QQuickWindow window;
    const std::unique_ptr<QQuickItem> flyView = _showFlyView(engine, window);
    QVERIFY2(flyView, qPrintable(engine.lastError()));
    auto* const tiles = flyView->findChild<QQuickItem*>(QStringLiteral("flyViewTiles"));
    auto* const flickable = flyView->findChild<QQuickItem*>(QStringLiteral("flyViewTilesFlickable"));
    const auto* const mapTile = flyView->findChild<QQuickItem*>(QStringLiteral("flyViewMapTile"));
    const auto* const map = flyView->findChild<QQuickItem*>(QStringLiteral("map"));
    QVERIFY(tiles && flickable && mapTile && map);
    const auto receiverAt = [this](int other) { return _receiverOf(_videoManager->_sources.at(2 + other)); };

    // The map and each other stream have a tile, under its name. All streams play, however many there are.
    QVERIFY(mapTile->isVisible());
    QVERIFY(mapTile->isAncestorOf(map));
    QCOMPARE(shownTiles(tiles).size(), kOthers);
    for (int i = 0; i < kOthers; i++) {
        QCOMPARE(sourceOf(shownTiles(tiles).at(i)), _videoManager->_sources.at(2 + i));
        QVERIFY(showsText(shownTiles(tiles).at(i), QStringLiteral("Stream %1").arg(i)));
        QVERIFY(receiverAt(i)->active());
    }

    // They don't fit: the strip takes the room there is and scrolls, and only the streams in view are decoded.
    QCOMPARE(tiles->width(), 800.0);
    const qreal scrollRange = flickable->property("contentWidth").toReal() - flickable->width();
    QCOMPARE_GT(scrollRange, 0.0);
    QTRY_VERIFY(!receiverAt(kOthers - 1)->videoOutput());
    QVERIFY(receiverAt(0)->videoOutput());
    const QPoint onTiles = tiles->mapToScene(tiles->boundingRect().center()).toPoint();
    for (int turn = 0; (turn < 100) && (flickable->property("contentX").toReal() < scrollRange); turn++) {
        QWheelEvent wheel(onTiles, window.mapToGlobal(onTiles), QPoint(), QPoint(0, -120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(&window, &wheel);
    }
    QCOMPARE(flickable->property("contentX").toReal(), scrollRange);
    QTRY_VERIFY(!receiverAt(0)->videoOutput());
    QVERIFY(receiverAt(kOthers - 1)->videoOutput());
    QVERIFY(receiverAt(0)->active());

    // A tile says what a main picture does while it has none to show.
    const QQuickItem* const lastTile = shownTiles(tiles).last();
    FakeVideoReceiver* const lastReceiver = receiverAt(kOthers - 1);
    QVERIFY(showsText(lastTile, QStringLiteral("WAITING FOR VIDEO")));
    lastReceiver->setState(VideoReceiver::State::Streaming);
    lastReceiver->setDecoding(true);
    QVERIFY(!showsText(lastTile, QStringLiteral("WAITING FOR VIDEO")));
    lastReceiver->setDecoding(false);
    QVERIFY(showsText(lastTile, QStringLiteral("VIDEO LOST - RECONNECTING")));

    // Out of sight behind another view, as the Fly View is behind the Plan view, the tiles play on: their streams would
    // otherwise wait for a keyframe once the view is back.
    flyView->setVisible(false);
    _settle();
    QVERIFY(lastReceiver->videoOutput());
    flyView->setVisible(true);
}

void VideoQmlTest::_testHiddenTilesLetGoOfTheirStreams()
{
    const auto current = makeStreamInfo(VIDEO_STREAM_TYPE_RTPUDP, "5601");
    const auto second = makeStreamInfo(VIDEO_STREAM_TYPE_RTPUDP, "5602");
    _videoManager->_setAdvertisedStreams({current.get(), nullptr, QStringLiteral("Main")}, {{second.get(), nullptr, QStringLiteral("Second")}});
    _settle();
    QmlFactory engine;
    QQuickWindow window;
    const std::unique_ptr<QQuickItem> flyView = _showFlyView(engine, window);
    QVERIFY2(flyView, qPrintable(engine.lastError()));
    auto* const tiles = flyView->findChild<QQuickItem*>(QStringLiteral("flyViewTiles"));
    QVERIFY(tiles);
    QVERIFY(tiles->setProperty("_mapChosen", true));
    _settle();
    QCOMPARE(shownTiles(tiles).size(), 2);
    const QPointer<FakeVideoReceiver> receiver = _receiverOf(_videoManager->_sources.at(2));
    QVERIFY(receiver->videoOutput());

    // Hidden, the tiles' streams aren't decoded, but for that of the main picture, which photos are taken of. For the
    // grace period they stay connected.
    QVERIFY(tiles->setProperty("_expanded", false));
    _settle();
    QVERIFY(shownTiles(tiles).isEmpty());
    QVERIFY(!receiver->videoOutput());
    QVERIFY(receiver->active());
    QVERIFY(_primary->videoOutput());

    // After it, their sources go. They are back, connecting anew, with the tiles.
    QVERIFY(tiles->setProperty("hiddenGrace", 1));
    QTRY_VERIFY_WITH_TIMEOUT(!_videoManager->tilesShown(), TestTimeout::mediumMs());
    _settle();
    QCOMPARE(_videoManager->_sources.size(), 2);
    QVERIFY(receiver.isNull());
    QVERIFY(_primary->videoOutput());
    QVERIFY(tiles->setProperty("_expanded", true));
    _settle();
    QCOMPARE(_videoManager->_sources.size(), 3);
    // The new sources' updates were queued by the manager's.
    _settle();
    QVERIFY(_receiverOf(_videoManager->_sources.at(2))->active());
}

void VideoQmlTest::_testTappedTileTakesMainView()
{
    _playTileCamera();
    const UVCCameraController* const uvcCamera = _videoManager->uvcCamera();
    QmlFactory engine;
    QQuickWindow window;
    const std::unique_ptr<QQuickItem> flyView = _showFlyView(engine, window);
    QVERIFY2(flyView, qPrintable(engine.lastError()));
    const auto* const tiles = flyView->findChild<QQuickItem*>(QStringLiteral("flyViewTiles"));
    const auto* const mapTile = flyView->findChild<QQuickItem*>(QStringLiteral("flyViewMapTile"));
    const auto* const map = flyView->findChild<QQuickItem*>(QStringLiteral("map"));
    QVERIFY(tiles && mapTile && map);
    const auto mapIsMain = [tiles] { return tiles->property("mapIsMain").toBool(); };
    const auto tileOf = [tiles](const VideoStreamController* source) -> const QQuickItem* {
        for (const QQuickItem* const tile : shownTiles(tiles)) {
            if (sourceOf(tile) == source) {
                return tile;
            }
        }
        return nullptr;
    };

    // The camera plays in a tile, the stream in the main view.
    QCOMPARE(shownTiles(tiles).size(), 1);
    QVERIFY(tileOf(_videoManager->_cameraSource));
    const QPointer<QQuickItem> mainOutput = _primary->videoOutput();
    QVERIFY(mainOutput);
    QVERIFY(uvcCamera->videoOutput());
    _resetCounters();

    // A tap on its tile gives the camera the main view. The stream takes a tile, and each plays on into the output that
    // took it over: the stream's receiver is never without one.
    clickOn(&window, tileOf(_videoManager->_cameraSource));
    QVERIFY(_videoManager->isUvc());
    _settle();
    QCOMPARE(shownTiles(tiles).size(), 1);
    QVERIFY(tileOf(_videoManager->primaryStream()));
    QVERIFY(_primary->videoOutput());
    QVERIFY(_primary->videoOutput() != mainOutput);
    QCOMPARE(_primary->videoOutputChanges, 1);
    QCOMPARE(_primary->activeChanges, 0);
    QCOMPARE(uvcCamera->videoOutput(), mainOutput.data());

    // A tap on the map's tile gives the map the main view, and the camera a tile as well: the same streams play on.
    QVERIFY(QQuickTest::qWaitForPolish(&window));
    clickOn(&window, mapTile);
    QVERIFY(mapIsMain());
    _settle();
    QVERIFY(!mapTile->isVisible());
    QCOMPARE(map->parentItem(), flyView.get());
    QCOMPARE(shownTiles(tiles).size(), 2);
    QVERIFY(uvcCamera->videoOutput());
    QVERIFY(_primary->videoOutput());
    QCOMPARE(_primary->activeChanges, 0);

    // A tap on a tile gives the main view to its source at once, whichever was the main picture before.
    QVERIFY(QQuickTest::qWaitForPolish(&window));
    clickOn(&window, tileOf(_videoManager->primaryStream()));
    QVERIFY(!mapIsMain());
    QVERIFY(!_videoManager->isUvc());
    _settle();
    QVERIFY(mapTile->isAncestorOf(map));
    QCOMPARE(shownTiles(tiles).size(), 1);
    QVERIFY(tileOf(_videoManager->_cameraSource));
    QCOMPARE(_primary->activeChanges, 0);
    const auto* const viewOutput = flyView->findChild<QQuickItem*>(QStringLiteral("videoViewOutput"));
    QVERIFY(viewOutput);
    QCOMPARE(_primary->videoOutput(), viewOutput);

    // Full screen hides the tiles, whose sources stay but aren't decoded, except for the main picture's.
    _videoManager->setFullScreen(true);
    _settle();
    QVERIFY(!tiles->isVisible());
    QVERIFY(_videoManager->tilesShown());
    QVERIFY(!uvcCamera->videoOutput());
    QVERIFY(_primary->videoOutput());
    _videoManager->setFullScreen(false);
    _settle();
    QVERIFY(tiles->isVisible());
    QVERIFY(mapTile->isVisible());
    QVERIFY(uvcCamera->videoOutput());

    // Without video the map has the main view, which ends full screen, and the video takes it back on its return.
    _videoManager->setFullScreen(true);
    _facts->set(_videoSettings->videoSource(), QString(VideoSettings::videoDisabled));
    QVERIFY(mapIsMain());
    QVERIFY(!_videoManager->fullScreen());
    QVERIFY(!tiles->isVisible());
    _facts->set(_videoSettings->videoSource(), QString(VideoSettings::videoSourceUDPH264));
    QVERIFY(!mapIsMain());
    QVERIFY(tiles->isVisible());
}

void VideoQmlTest::_testDetachedTilePlaysInWindow()
{
    const auto current = makeStreamInfo(VIDEO_STREAM_TYPE_RTPUDP, "5601");
    const auto second = makeStreamInfo(VIDEO_STREAM_TYPE_RTPUDP, "5602");
    const VideoManager::AdvertisedStream currentStream{current.get(), nullptr, QStringLiteral("Main")};
    const VideoManager::AdvertisedStream secondStream{second.get(), nullptr, QStringLiteral("Second")};
    _videoManager->_setAdvertisedStreams(currentStream, {secondStream});
    _settle();
    QmlFactory engine;
    QQuickWindow window;
    const std::unique_ptr<QQuickItem> flyView = _showFlyView(engine, window);
    QVERIFY2(flyView, qPrintable(engine.lastError()));
    const auto* const tiles = flyView->findChild<QQuickItem*>(QStringLiteral("flyViewTiles"));
    const auto* const mapTile = flyView->findChild<QQuickItem*>(QStringLiteral("flyViewMapTile"));
    const auto* const map = flyView->findChild<QQuickItem*>(QStringLiteral("map"));
    QVERIFY(tiles && mapTile && map);
    const auto detach = [&window](const QQuickItem* tile) {
        const auto* const button = tile->findChild<QQuickItem*>(QStringLiteral("flyViewTileDetachButton"));
        const QPoint center = tile->mapToScene(tile->boundingRect().center()).toPoint();
        for (const int offset : {-10, 0}) {
            QTest::mouseMove(&window, center + QPoint(offset, 0));
        }
        const bool shown = button && QTest::qWaitFor([button] { return button->isVisible(); }, TestTimeout::shortMs());
        if (shown) {
            clickOn(&window, button);
        }
        return shown;
    };
    const auto videoWindow = [flyView = flyView.get()] { return flyView->findChild<QQuickWindow*>(QStringLiteral("flyViewVideoWindow")); };

    // A detached video leaves the strip and plays on in a window under its name, until that is closed.
    VideoStreamController* const source = _videoManager->_sources.at(2);
    const FakeVideoReceiver* const receiver = _receiverOf(source);
    _resetCounters();
    QVERIFY(QQuickTest::qWaitForPolish(&window));
    QVERIFY(detach(shownTiles(tiles).first()));
    _settle();
    QVERIFY(shownTiles(tiles).isEmpty());
    QVERIFY(videoWindow());
    QCOMPARE(videoWindow()->title(), QStringLiteral("Second"));
    QVERIFY(receiver->videoOutput());
    QCOMPARE(receiver->videoOutput()->window(), videoWindow());
    QCOMPARE(receiver->activeChanges, 0);
    QVERIFY(videoWindow()->close());
    QTRY_VERIFY(!videoWindow());
    QCOMPARE(shownTiles(tiles).size(), 1);
    QTRY_COMPARE(receiver->videoOutput()->window(), &window);

    // The window goes as its source takes the main view.
    QVERIFY(QQuickTest::qWaitForPolish(&window));
    QVERIFY(detach(shownTiles(tiles).first()));
    QVERIFY(videoWindow());
    _videoManager->_setAdvertisedStreams(secondStream, {currentStream});
    QTRY_VERIFY(!videoWindow());
    QCOMPARE(_videoManager->mainSource(), source);
    QCOMPARE(receiver->videoOutput()->window(), &window);
    QCOMPARE(shownTiles(tiles).size(), 1);

    // And as its source goes.
    QVERIFY(QQuickTest::qWaitForPolish(&window));
    QVERIFY(detach(shownTiles(tiles).first()));
    QVERIFY(videoWindow());
    _videoManager->_setAdvertisedStreams(secondStream, {});
    QTRY_VERIFY(!videoWindow());

    // The map's window goes as the map takes the main view.
    QVERIFY(QQuickTest::qWaitForPolish(&window));
    QVERIFY(detach(mapTile));
    QTRY_VERIFY(map->window() && (map->window() != &window));
    QVERIFY(!tiles->isVisible());
    // It keeps the size the user gives it, whatever becomes of the tiles'.
    const QSize mapWindowSize = map->window()->size() + QSize(40, 30);
    map->window()->resize(mapWindowSize);
    const qreal tileHeight = tiles->property("tileHeight").toReal();
    flyView->setWidth(flyView->width() / 2);
    QCOMPARE_NE(tiles->property("tileHeight").toReal(), tileHeight);
    QCOMPARE(map->window()->size(), mapWindowSize);
    _facts->set(_videoSettings->videoSource(), QString(VideoSettings::videoDisabled));
    _videoManager->_setAdvertisedStreams({}, {});
    QTRY_COMPARE(map->window(), &window);
}

void VideoQmlTest::_testDraggedHandleResizesTiles()
{
    QmlFactory engine;
    QQuickWindow window;
    const std::unique_ptr<QQuickItem> flyView = _showFlyView(engine, window);
    QVERIFY2(flyView, qPrintable(engine.lastError()));
    const auto* const tiles = flyView->findChild<QQuickItem*>(QStringLiteral("flyViewTiles"));
    const auto* const handle = flyView->findChild<QQuickItem*>(QStringLiteral("flyViewTilesResizeHandle"));
    QVERIFY(tiles && handle);
    QVERIFY(QQuickTest::qWaitForPolish(&window));

    const qreal height = tiles->height();
    const qreal ratio = tiles->width() / height;
    // From the corner, clear of its rounding to a pixel outside
    const QPoint start = tiles->mapToScene(QPointF(tiles->width() - 5, 5)).toPoint();
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, start);
    QTest::mouseMove(&window, start - QPoint(0, 10));
    QTest::mouseMove(&window, start - QPoint(0, 30));
    QCOMPARE(tiles->height(), height + 30);
    QCOMPARE_LT(qAbs(tiles->width() - ratio * tiles->height()), 2.0);
    // No larger than half the view
    QTest::mouseMove(&window, start - QPoint(0, 260));
    QCOMPARE(tiles->height(), 200.0);
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, start - QPoint(0, 260));
    QVERIFY(!tiles->property("mapIsMain").toBool());

    // The size is saved.
    QCOMPARE(QGroundControlQmlGlobal().loadGlobalSetting(QStringLiteral("FlyViewTileHeightLines"), QString()).toDouble(), tiles->property("_tileLines").toDouble());
}

void VideoQmlTest::_testFlyViewLeavesTapsOnTilesToThem()
{
    _playTileCamera();
    QmlFactory engine;
    QQuickWindow window;
    const std::unique_ptr<QQuickItem> flyView = _showFlyView(engine, window);
    QVERIFY2(flyView, qPrintable(engine.lastError()));
    const auto* const tiles = flyView->findChild<QQuickItem*>(QStringLiteral("flyViewTiles"));
    QVERIFY(tiles);
    QVERIFY(QQuickTest::qWaitForPolish(&window));
    QCOMPARE(shownTiles(tiles).size(), 1);

    // The Fly View takes the presses on its video, for the gimbal and for full screen, but not those on a tile.
    const QQuickItem* const tile = shownTiles(tiles).first();
    const QPoint onTile = tile->mapToScene(tile->boundingRect().center()).toPoint();
    const auto* const clickTimer = flyView->findChild<QObject*>(QStringLiteral("videoViewClickTimer"));
    QVERIFY(clickTimer);
    const auto clickOnVideo = [&window, clickTimer] {
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, QPoint(400, 300));
        return QTest::qWaitFor([clickTimer] { return !clickTimer->property("running").toBool(); }, TestTimeout::shortMs());
    };
    const auto* const vehicleCamera = flyView->property("camera").value<QObject*>();
    QVERIFY(vehicleCamera);
    QVERIFY(clickOnVideo());
    QCOMPARE(vehicleCamera->property("points").toInt(), 1);
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, onTile);
    QVERIFY(_videoManager->isUvc());
    // The vehicle's camera doesn't track what is clicked on the USB camera's picture.
    QVERIFY(clickOnVideo());
    QCOMPARE(vehicleCamera->property("points").toInt(), 1);

    // A double tap selects once: the tile that takes the place of the selected one isn't selected with it.
    QCOMPARE(shownTiles(tiles).size(), 1);
    QVERIFY(QQuickTest::qWaitForPolish(&window));
    QTest::mouseDClick(&window, Qt::LeftButton, Qt::NoModifier, onTile);
    QVERIFY(!_videoManager->isUvc());

    // A USB camera that is the video source may bring the vehicle's video.
    _facts->set(_videoSettings->videoSource(), QStringLiteral("QGC Test Camera"));
    QVERIFY(_videoManager->isUvc());
    QVERIFY(clickOnVideo());
    QCOMPARE(vehicleCamera->property("points").toInt(), 2);
}

void VideoQmlTest::_testTargetIsChosenInCamerasMainVideo_data()
{
    QTest::addColumn<quint16>("flags");
    QTest::addColumn<int>("currentStream");
    QTest::addColumn<bool>("canChoose");

    constexpr quint16 thermal = VIDEO_STREAM_STATUS_FLAGS_THERMAL;
    QTest::newRow("first stream") << quint16(0) << 0 << true;
    QTest::newRow("another stream in visible light") << quint16(0) << 1 << true;
    QTest::newRow("thermal stream beside another") << thermal << 1 << false;
    QTest::newRow("thermal camera") << thermal << 0 << true;
}

void VideoQmlTest::_testTargetIsChosenInCamerasMainVideo()
{
    QFETCH(quint16, flags);
    QFETCH(int, currentStream);
    QFETCH(bool, canChoose);

    QmlFactory engine;
    const std::unique_ptr<QQuickItem> flyView = engine.create<QQuickItem>(kFlyViewVideoQml, {{QStringLiteral("videoManager"), QVariant::fromValue(_videoManager.get())}});
    QVERIFY2(flyView, qPrintable(engine.lastError()));
    QVERIFY(flyView->property("canChooseTarget").toBool());

    const auto shown = makeStreamInfo(VIDEO_STREAM_TYPE_RTPUDP, "5601", VIDEO_STREAM_ENCODING_H264, 0, "Shown", 1, flags);
    QVERIFY(flyView->property("camera").value<QObject*>()->setProperty("currentStream", currentStream));
    _videoManager->_setAdvertisedStreams({shown.get(), nullptr, QString()}, {});
    QCOMPARE(flyView->property("canChooseTarget").toBool(), canChoose);
}

void VideoQmlTest::_testVideoViewReportsClicksAndDrags()
{
    QmlFactory engine;
    const std::unique_ptr<QQuickItem> view = engine.create<QQuickItem>(kVideoViewQml, {{QStringLiteral("videoManager"), QVariant::fromValue(_videoManager.get())}});
    QVERIFY2(view, qPrintable(engine.lastError()));
    QVERIFY(view->setProperty("interactive", true));
    QQuickWindow window;
    window.resize(400, 400);
    view->setParentItem(window.contentItem());
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    auto* const clickTimer = view->findChild<QObject*>(QStringLiteral("videoViewClickTimer"));
    QVERIFY(clickTimer);
    QSignalSpy clicked(view.get(), SIGNAL(clicked(double, double)));
    QSignalSpy dragStarted(view.get(), SIGNAL(dragStarted(double, double)));
    QSignalSpy dragMoved(view.get(), SIGNAL(dragMoved(double, double)));
    QSignalSpy dragEnded(view.get(), SIGNAL(dragEnded(double, double)));

    // A press that moves past the drag threshold is a drag, from where it was pressed to where it was released, and
    // no click.
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, QPoint(100, 200));
    QTest::mouseMove(&window, QPoint(130, 200));
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, QPoint(130, 200));
    QCOMPARE(dragStarted.count(), 1);
    QCOMPARE(dragStarted.first(), QVariantList({100.0, 200.0}));
    QCOMPARE(dragMoved.last(), QVariantList({130.0, 200.0}));
    QCOMPARE(dragEnded.count(), 1);
    QCOMPARE(dragEnded.first(), QVariantList({130.0, 200.0}));
    QVERIFY(!clickTimer->property("running").toBool());

    // A double-click toggles full screen and leaves no click to report.
    for (const bool fullScreen : {true, false}) {
        QTest::mouseDClick(&window, Qt::LeftButton, Qt::NoModifier, QPoint(200, 300));
        QCOMPARE(_videoManager->fullScreen(), fullScreen);
        QVERIFY(!clickTimer->property("running").toBool());
    }

    // A click is reported once no second click followed it.
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, QPoint(300, 300));
    QVERIFY_SIGNAL_WAIT(clicked, TestTimeout::shortMs());
    QCOMPARE(clicked.count(), 1);
    QCOMPARE(clicked.first(), QVariantList({300.0, 300.0}));
}

void VideoQmlTest::_testVideoViewReportsHolds()
{
    QmlFactory engine;
    const std::unique_ptr<QQuickItem> view = engine.create<QQuickItem>(kVideoViewQml, {{QStringLiteral("videoManager"), QVariant::fromValue(_videoManager.get())}});
    QVERIFY2(view, qPrintable(engine.lastError()));
    QVERIFY(view->setProperty("interactive", true));
    QQuickWindow window;
    window.resize(400, 400);
    view->setParentItem(window.contentItem());
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    const auto* const clickTimer = view->findChild<QObject*>(QStringLiteral("videoViewClickTimer"));
    QVERIFY(clickTimer);
    const auto* const holdTimer = view->findChild<QObject*>(QStringLiteral("videoViewHoldTimer"));
    QVERIFY(holdTimer);
    const auto* const ring = view->findChild<QQuickItem*>(QStringLiteral("videoViewHoldRing"));
    QVERIFY(ring);
    const auto holdRunning = [holdTimer] { return holdTimer->property("running").toBool(); };
    QSignalSpy held(view.get(), SIGNAL(held(double, double)));
    QSignalSpy dragStarted(view.get(), SIGNAL(dragStarted(double, double)));

    // Nobody to report holds to: a long press stays a click.
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, QPoint(100, 200));
    QVERIFY(!holdRunning());
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, QPoint(100, 200));
    QTRY_VERIFY(!clickTimer->property("running").toBool());

    // A held press is reported once, about a ring, and is then neither a click nor a drag.
    QVERIFY(view->setProperty("reportsHolds", true));
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, QPoint(100, 200));
    QTRY_VERIFY(ring->isVisible());
    QCOMPARE(ring->mapToScene(QPointF(ring->width() / 2, ring->height() / 2)), QPointF(100, 200));
    QVERIFY_SIGNAL_WAIT(held, TestTimeout::shortMs());
    QCOMPARE(held.first(), QVariantList({100.0, 200.0}));
    QVERIFY(!ring->isVisible());
    QTest::mouseMove(&window, QPoint(150, 200));
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, QPoint(150, 200));
    QCOMPARE(dragStarted.count(), 0);
    QVERIFY(!clickTimer->property("running").toBool());

    // Moving or letting go ends the wait for the hold, and so does the second press of a double-click.
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, QPoint(200, 100));
    QVERIFY(holdRunning());
    QTest::mouseMove(&window, QPoint(230, 100));
    QCOMPARE(dragStarted.count(), 1);
    QVERIFY(!holdRunning());
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, QPoint(230, 100));
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, QPoint(300, 300));
    QVERIFY(!holdRunning());
    QTRY_VERIFY(!clickTimer->property("running").toBool());
    QTest::mouseDClick(&window, Qt::LeftButton, Qt::NoModifier, QPoint(200, 300));
    QVERIFY(_videoManager->fullScreen());
    QVERIFY(!holdRunning());
    QCOMPARE(held.count(), 1);
}

UT_REGISTER_TEST(VideoQmlTest)
