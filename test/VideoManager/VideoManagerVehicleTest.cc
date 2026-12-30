#include "VideoManagerVehicleTest.h"

#include <QtCore/QDeadlineTimer>
#include <QtTest/QSignalSpy>

#include "MavlinkCameraControlInterface.h"
#include "MockLink.h"
#include "QGCCameraManager.h"
#include "QmlObjectListModel.h"
#include "SettingsManager.h"
#include "Vehicle.h"
#include "VehicleVideoStreams.h"
#include "VideoManager.h"
#include "VideoSettings.h"
#include "VideoStreamController.h"
#include "VideoTestHelpers.h"

MavlinkCameraControlInterface* VideoManagerVehicleTest::_selectStreamingCamera()
{
    QGCCameraManager* const cameraManager = _vehicle ? _vehicle->cameraManager() : nullptr;
    const QDeadlineTimer deadline(TestTimeout::longDuration());
    if (!cameraManager || !waitForCondition([cameraManager] { return cameraManager->cameras()->count() >= 2; }, TestTimeout::longDuration(), u"two cameras discovered")) {
        return nullptr;
    }
    MavlinkCameraControlInterface* camera = nullptr;
    for (int i = 0; i < cameraManager->cameras()->count(); i++) {
        auto* const candidate = qobject_cast<MavlinkCameraControlInterface*>(cameraManager->cameras()->get(i));
        if (candidate && (candidate->compID() == MAV_COMP_ID_CAMERA)) {
            camera = candidate;
            cameraManager->setCurrentCamera(i);
        }
    }
    const bool streamsKnown = camera &&
        waitForCondition([camera] { return camera->streamLabels().size() == 2; }, std::chrono::milliseconds(deadline.remainingTime()), u"the camera's two streams announced");
    return streamsKnown ? camera : nullptr;
}

MavlinkCameraControlInterface* VideoManagerVehicleTest::_camera(int compId) const
{
    QGCCameraManager* const cameraManager = _vehicle ? _vehicle->cameraManager() : nullptr;
    for (int i = 0; cameraManager && (i < cameraManager->cameras()->count()); i++) {
        auto* const camera = qobject_cast<MavlinkCameraControlInterface*>(cameraManager->cameras()->get(i));
        if (camera && (camera->compID() == compId)) {
            return camera;
        }
    }
    return nullptr;
}

bool VideoManagerVehicleTest::_connectThermalCameras(MockConfiguration::CameraThermalStream thermalStream)
{
    auto* const mockConfig = new MockConfiguration(QStringLiteral("Thermal Camera MockLink"));
    mockConfig->setFirmwareType(MAV_AUTOPILOT_PX4);
    mockConfig->setVehicleType(MAV_TYPE_QUADROTOR);
    mockConfig->setEnableCamera(true);
    mockConfig->setCameraThermalStream(thermalStream);
    _connectMockLink([mockConfig] { return MockLink::startMockLink(mockConfig); });
    QGCCameraManager* const cameraManager = _vehicle ? _vehicle->cameraManager() : nullptr;
    const QDeadlineTimer deadline(TestTimeout::longDuration());
    if (!cameraManager || !waitForCondition([cameraManager] { return cameraManager->cameras()->count() >= 2; }, TestTimeout::longDuration(), u"two cameras discovered")) {
        return false;
    }
    MavlinkCameraControlInterface* const camera = _camera(MAV_COMP_ID_CAMERA);
    if (!camera) {
        return false;
    }
    cameraManager->setCurrentCamera(cameraManager->cameras()->indexOf(camera));
    const auto streamCount = [this] {
        qsizetype count = 0;
        for (const int compId : {MAV_COMP_ID_CAMERA, MAV_COMP_ID_CAMERA2}) {
            const MavlinkCameraControlInterface* const candidate = _camera(compId);
            count += candidate ? candidate->selectableStreams().size() : 0;
        }
        return count;
    };
    return waitForCondition([streamCount] { return streamCount() == 2; }, std::chrono::milliseconds(deadline.remainingTime()), u"the cameras' streams announced");
}

void VideoManagerVehicleTest::_testTilesFollowCameraStreams()
{
    VideoSettings* const videoSettings = SettingsManager::instance()->videoSettings();
    VideoTestHelpers::FactRestorer facts;
    facts.set(videoSettings->videoSource(), QString(VideoSettings::videoDisabled));
    facts.set(videoSettings->uvcTileCamera(), QString());
    facts.set(videoSettings->disableWhenDisarmed(), false);
    facts.set(videoSettings->showAllCameras(), true);
    facts.set(videoSettings->showAllStreams(), true);

    QVERIFY_NO_FAILURE(_connectMockLink(MAV_AUTOPILOT_PX4, MockConfiguration::FailNone, MockConfiguration::OptionEnableCamera));
    QVERIFY(_vehicle);
    QGCCameraManager* const cameraManager = _vehicle->cameraManager();
    QVERIFY(cameraManager);
    MavlinkCameraControlInterface* const camera = _selectStreamingCamera();
    QVERIFY(camera);

    const auto settle = [] { QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall); };
    const auto started = [this] { return _mockLink->receivedMavCommandCount(MAV_CMD_VIDEO_START_STREAMING, MAV_COMP_ID_CAMERA); };
    const auto stopped = [this] { return _mockLink->receivedMavCommandCount(MAV_CMD_VIDEO_STOP_STREAMING, MAV_COMP_ID_CAMERA); };
    // QGC requests a stream's status with REQUEST_MESSAGE or the deprecated command, in turn.
    const auto statusRequests = [this] {
        return _mockLink->receivedRequestMessageCount(MAV_COMP_ID_CAMERA, MAVLINK_MSG_ID_VIDEO_STREAM_STATUS) +
            _mockLink->receivedMavCommandCount(MAV_CMD_REQUEST_VIDEO_STREAM_STATUS, MAV_COMP_ID_CAMERA);
    };

    VideoManager videoManager;
    videoManager._receiverFactory = [](QObject* parent) { return new FakeVideoReceiver(parent); };
    videoManager._createVideoReceivers();
    videoManager._vehicleStreams->setVehicle(_vehicle);
    settle();
    // The vehicle's current stream is asked for. The second stream shares its address: the camera sends one of the two
    // at a time, so it gets no tile.
    VideoStreamController* const firstSource = videoManager.primaryStream();
    auto* const firstReceiver = qobject_cast<FakeVideoReceiver*>(firstSource->receiver());
    QVERIFY(firstReceiver);
    QCOMPARE(firstReceiver->config().uri, QStringLiteral("udp://127.0.0.1:5600"));
    QCOMPARE(videoManager._sources.size(), 2);
    QVERIFY_TRUE_WAIT(started() == 1, TestTimeout::mediumMs());

    // The camera advertises a third stream, at an address of its own. No tiles are
    // shown: the stream gets no source, and the camera isn't asked to transmit it.
    mavlink_video_stream_information_t zoom{};
    zoom.stream_id = 3;
    zoom.count = 3;
    zoom.type = VIDEO_STREAM_TYPE_RTPUDP;
    zoom.encoding = VIDEO_STREAM_ENCODING_H264;
    zoom.flags = VIDEO_STREAM_STATUS_FLAGS_RUNNING;
    (void) qstrncpy(zoom.name, "Zoom", sizeof(zoom.name));
    (void) qstrncpy(zoom.uri, "udp://127.0.0.1:5601", sizeof(zoom.uri));
    camera->handleVideoStreamInformation(zoom);
    emit cameraManager->streamChanged();
    settle();
    QCOMPARE(videoManager._sources.size(), 2);
    QCOMPARE(started(), 1);

    // Tiles are shown: the stream plays in a tile, named after the camera, as the vehicle has two, and the stream, and the camera is asked to transmit it.
    videoManager.setTilesShown(true);
    settle();
    QCOMPARE(videoManager._sources.size(), 3);
    VideoStreamController* const zoomSource = videoManager._sources.last();
    QVERIFY(zoomSource->tile());
    QCOMPARE(zoomSource->displayName(), camera->modelName() + QStringLiteral(": Zoom"));
    auto* const zoomReceiver = qobject_cast<FakeVideoReceiver*>(zoomSource->receiver());
    QVERIFY(zoomReceiver);
    QCOMPARE(zoomReceiver->config().uri, QStringLiteral("udp://127.0.0.1:5601"));
    QVERIFY_TRUE_WAIT(started() == 2, TestTimeout::mediumMs());
    QCOMPARE(stopped(), 0);

    // The tile is selected: its stream becomes the camera's current one and the main picture, and the first stream
    // takes the tile. Both play on, and the camera is asked to stop or start neither. The request for the new
    // current stream's status follows any such command.
    for (FakeVideoReceiver* const receiver : {firstReceiver, zoomReceiver}) {
        receiver->configChanges = 0;
        receiver->activeChanges = 0;
    }
    const int statusRequestsBefore = statusRequests();
    videoManager.selectSource(zoomSource);
    settle();
    QCOMPARE(camera->streamLabels().at(camera->currentStream()), QStringLiteral("Zoom"));
    QCOMPARE(videoManager.primaryStream(), zoomSource);
    QVERIFY(!zoomSource->tile());
    QCOMPARE(videoManager._sources.size(), 3);
    QCOMPARE(videoManager._sources.last(), firstSource);
    QVERIFY(firstSource->tile());
    for (const FakeVideoReceiver* const receiver : {firstReceiver, zoomReceiver}) {
        QVERIFY(receiver->active());
        QCOMPARE(receiver->configChanges, 0);
        QCOMPARE(receiver->activeChanges, 0);
    }
    QVERIFY_TRUE_WAIT(statusRequests() > statusRequestsBefore, TestTimeout::mediumMs());
    QCOMPARE(started(), 2);
    QCOMPARE(stopped(), 0);

    // Video that is stopped is not to be transmitted: the camera is asked to stop the tile's stream and then the
    // current one, and to start both again with the video.
    videoManager.stopVideo();
    QVERIFY_TRUE_WAIT(stopped() == 2, TestTimeout::mediumMs());
    QVERIFY(!_mockLink->cameraStreamTransmitted(MAV_COMP_ID_CAMERA, 1));
    QCOMPARE(videoManager._sources.size(), 3);
    videoManager.startVideo();
    QVERIFY_TRUE_WAIT(started() == 4, TestTimeout::mediumMs());
    QVERIFY(_mockLink->cameraStreamTransmitted(MAV_COMP_ID_CAMERA, 1));
    QCOMPARE(stopped(), 2);

    // With only current streams shown, the camera is asked to stop the first one, and to start it again with all of them.
    facts.set(videoSettings->showAllStreams(), false);
    settle();
    QCOMPARE(videoManager._sources.size(), 2);
    QVERIFY_TRUE_WAIT(stopped() == 3, TestTimeout::mediumMs());
    facts.set(videoSettings->showAllStreams(), true);
    settle();
    QCOMPARE(videoManager._sources.size(), 3);
    QVERIFY_TRUE_WAIT(started() == 5, TestTimeout::mediumMs());

    // The tiles have been hidden for longer than their grace period: the first stream leaves the display, and the camera
    // is asked to stop it.
    videoManager.setTilesShown(false);
    settle();
    QCOMPARE(videoManager._sources.size(), 2);
    QVERIFY_TRUE_WAIT(!_mockLink->cameraStreamTransmitted(MAV_COMP_ID_CAMERA, 1), TestTimeout::mediumMs());
    QCOMPARE(stopped(), 4);

    // The vehicle is no longer the one on display: its current stream is stopped.
    videoManager._vehicleStreams->setVehicle(nullptr);
    QVERIFY_TRUE_WAIT(stopped() == 5, TestTimeout::mediumMs());
    QCOMPARE(started(), 5);
}

void VideoManagerVehicleTest::_testVideoOffStopsCameraStream()
{
    VideoSettings* const videoSettings = SettingsManager::instance()->videoSettings();
    VideoTestHelpers::FactRestorer facts;
    facts.set(videoSettings->videoSource(), QString(VideoSettings::videoDisabled));
    facts.set(videoSettings->uvcTileCamera(), QString());
    facts.set(videoSettings->disableWhenDisarmed(), true);

    QVERIFY_NO_FAILURE(_connectMockLink(MAV_AUTOPILOT_PX4, MockConfiguration::FailNone, MockConfiguration::OptionEnableCamera));
    QVERIFY(_vehicle);
    QVERIFY(!_vehicle->armed());

    const auto settle = [] { QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall); };
    const auto transmitted = [this] { return _mockLink->cameraStreamTransmitted(MAV_COMP_ID_CAMERA, 1); };
    const auto started = [this] { return _mockLink->receivedMavCommandCount(MAV_CMD_VIDEO_START_STREAMING, MAV_COMP_ID_CAMERA); };
    const auto stopped = [this] { return _mockLink->receivedMavCommandCount(MAV_CMD_VIDEO_STOP_STREAMING, MAV_COMP_ID_CAMERA); };
    const auto setArmed = [this](bool armed) {
        _vehicle->setArmed(armed, false /* showError */);
        return waitForCondition([this, armed] { return _vehicle->armed() == armed; }, TestTimeout::longMs(), u"the vehicle's armed state");
    };

    // The vehicle is on display before its cameras are found, as one that has just connected.
    VideoManager videoManager;
    videoManager._receiverFactory = [](QObject* parent) { return new FakeVideoReceiver(parent); };
    videoManager._createVideoReceivers();
    videoManager._vehicleStreams->setVehicle(_vehicle);
    QVERIFY(_selectStreamingCamera());
    settle();
    auto* const receiver = qobject_cast<FakeVideoReceiver*>(videoManager.primaryStream()->receiver());
    QVERIFY(receiver);
    QCOMPARE(receiver->config().uri, QStringLiteral("udp://127.0.0.1:5600"));

    // It is disarmed: its video is off without it having changed its armed state, and its camera is told to stop the
    // stream it transmits without being asked.
    QVERIFY(!videoManager.hasVideo());
    QCOMPARE(videoManager.noVideoReason(), VideoManager::NoVideoReason::DisabledWhileDisarmed);
    QVERIFY(!receiver->active());
    QVERIFY_TRUE_WAIT(!transmitted(), TestTimeout::mediumMs());
    QCOMPARE(stopped(), 1);
    QCOMPARE(started(), 0);

    // Armed, it gets its video, and the camera transmits again.
    QVERIFY(setArmed(true));
    QVERIFY(videoManager.hasVideo());
    settle();
    QVERIFY(receiver->active());
    QVERIFY_TRUE_WAIT(transmitted(), TestTimeout::mediumMs());
    QCOMPARE(started(), 1);

    QVERIFY(setArmed(false));
    QVERIFY(!videoManager.hasVideo());
    QVERIFY_TRUE_WAIT(!transmitted(), TestTimeout::mediumMs());
    QCOMPARE(stopped(), 2);

    // The setting turned off and on again takes the vehicle as it is: disarmed.
    facts.set(videoSettings->disableWhenDisarmed(), false);
    QVERIFY(videoManager.hasVideo());
    QVERIFY_TRUE_WAIT(transmitted(), TestTimeout::mediumMs());
    facts.set(videoSettings->disableWhenDisarmed(), true);
    QVERIFY(!videoManager.hasVideo());
    QVERIFY_TRUE_WAIT(!transmitted(), TestTimeout::mediumMs());
    QCOMPARE(started(), 2);
    QCOMPARE(stopped(), 3);

    // Video started again plays for the disarmed vehicle, until its armed state changes.
    videoManager.startVideo();
    QVERIFY(videoManager.hasVideo());
    settle();
    QVERIFY(receiver->active());
    QVERIFY_TRUE_WAIT(transmitted(), TestTimeout::mediumMs());
    QCOMPARE(started(), 3);

    // Video that is stopped is not transmitted either.
    videoManager.stopVideo();
    QVERIFY(!receiver->active());
    QVERIFY_TRUE_WAIT(!transmitted(), TestTimeout::mediumMs());
    QCOMPARE(stopped(), 4);
    videoManager.startVideo();
    QVERIFY_TRUE_WAIT(transmitted(), TestTimeout::mediumMs());
    QCOMPARE(started(), 4);

    QVERIFY(setArmed(true));
    QVERIFY(videoManager.hasVideo());
    QVERIFY(setArmed(false));
    QVERIFY(!videoManager.hasVideo());
    QVERIFY_TRUE_WAIT(!transmitted(), TestTimeout::mediumMs());
    QCOMPARE(stopped(), 5);

    // The camera was told to stop already when the vehicle leaves the display.
    videoManager._vehicleStreams->setVehicle(nullptr);
    QVERIFY(setArmed(true));
    QCOMPARE(stopped(), 5);
    QCOMPARE(started(), 4);
}

void VideoManagerVehicleTest::_testThermalStreamIsShownAsAnyOther_data()
{
    QTest::addColumn<MockConfiguration::CameraThermalStream>("thermalStream");
    QTest::addColumn<int>("thermalCompId");
    QTest::addColumn<int>("thermalStreamId");

    QTest::newRow("the current camera's second stream") << MockConfiguration::CameraThermalStreamSecondStream << static_cast<int>(MAV_COMP_ID_CAMERA) << 2;
    // As mavlink-camera-manager advertises it.
    QTest::newRow("another camera's only stream") << MockConfiguration::CameraThermalStreamSecondCamera << static_cast<int>(MAV_COMP_ID_CAMERA2) << 1;
}

void VideoManagerVehicleTest::_testThermalStreamIsShownAsAnyOther()
{
    QFETCH(MockConfiguration::CameraThermalStream, thermalStream);
    QFETCH(int, thermalCompId);
    QFETCH(int, thermalStreamId);

    VideoSettings* const videoSettings = SettingsManager::instance()->videoSettings();
    VideoTestHelpers::FactRestorer facts;
    // A video source to fall back to, which a camera without a stream to show would get.
    facts.set(videoSettings->videoSource(), QString(VideoSettings::videoSourceUDPH264));
    facts.set(videoSettings->udpUrl(), QStringLiteral("0.0.0.0:5700"));
    facts.set(videoSettings->uvcTileCamera(), QString());
    facts.set(videoSettings->showAllCameras(), true);
    facts.set(videoSettings->showAllStreams(), true);
    facts.set(videoSettings->disableWhenDisarmed(), false);

    QVERIFY(_connectThermalCameras(thermalStream));
    QGCCameraManager* const cameraManager = _vehicle->cameraManager();
    MavlinkCameraControlInterface* const camera = _camera(MAV_COMP_ID_CAMERA);
    MavlinkCameraControlInterface* const thermalCamera = _camera(thermalCompId);
    QVERIFY(thermalCamera);
    QGCVideoStreamInfo* const visibleInfo = camera->selectableStreams().first();
    QGCVideoStreamInfo* const thermalInfo = thermalCamera->selectableStreams().last();
    QVERIFY(thermalInfo->isThermal());
    QCOMPARE(thermalInfo->streamID(), thermalStreamId);

    // The camera's raw thermal data comes as a stream as well, which QGC can't play.
    mavlink_video_stream_information_t raw{};
    raw.stream_id = 3;
    raw.type = 200;
    raw.flags = VIDEO_STREAM_STATUS_FLAGS_THERMAL;
    (void) qstrncpy(raw.name, "Raw", sizeof(raw.name));
    (void) qstrncpy(raw.uri, "http://127.0.0.1:8566/thermal.mkv", sizeof(raw.uri));
    thermalCamera->handleVideoStreamInformation(raw);

    const auto settle = [] {
        QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
        // The new sources' updates were queued by the manager's.
        QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
    };
    const auto transmitted = [this, thermalCompId, thermalStreamId] {
        return _mockLink->cameraStreamTransmitted(static_cast<uint8_t>(thermalCompId), static_cast<uint8_t>(thermalStreamId));
    };

    VideoManager videoManager;
    videoManager._receiverFactory = [](QObject* parent) { return new FakeVideoReceiver(parent); };
    videoManager._createVideoReceivers();
    videoManager._vehicleStreams->setVehicle(_vehicle);
    videoManager.setTilesShown(true);
    settle();

    // One of the two streams is the main picture, and the other one has a tile.
    const bool sameCamera = (thermalCamera == camera);
    const auto verifyShown = [&](const QGCVideoStreamInfo* main, const QGCVideoStreamInfo* inTile) {
        QCOMPARE(videoManager.primaryStream()->streamInfo(), main);
        QCOMPARE(videoManager._sources.size(), 3);
        const VideoStreamController* const tile = videoManager._sources.last();
        QVERIFY(tile->tile());
        QCOMPARE(tile->streamInfo(), inTile);
        for (const VideoStreamController* const source : {videoManager.primaryStream(), videoManager._sources.last()}) {
            const auto* const receiver = qobject_cast<FakeVideoReceiver*>(source->receiver());
            QVERIFY(receiver);
            QVERIFY(receiver->active());
            QCOMPARE(receiver->config().uri, (source->streamInfo() == thermalInfo) ? QStringLiteral("udp://127.0.0.1:5602") : QStringLiteral("udp://127.0.0.1:5600"));
        }
        // It is recorded with the main picture where one camera has both.
        QCOMPARE(tile->goesWithMainPicture(), sameCamera);
    };
    QVERIFY_NO_FAILURE(verifyShown(visibleInfo, thermalInfo));
    QCOMPARE(videoManager._sources.last()->displayName(), QStringLiteral("%1: %2").arg(thermalCamera->modelName(), thermalInfo->name()));
    QVERIFY_TRUE_WAIT(transmitted(), TestTimeout::mediumMs());

    // Selected in its tile, it is the main picture, and its camera is the current one.
    videoManager.selectSource(videoManager._sources.last());
    settle();
    QCOMPARE(cameraManager->currentCameraInstance(), thermalCamera);
    QCOMPARE(thermalCamera->currentStreamInstance(), thermalInfo);
    QVERIFY_NO_FAILURE(verifyShown(thermalInfo, visibleInfo));

    // The same as the camera panel selects streams and cameras, there and back.
    const auto selectInPanel = [&](MavlinkCameraControlInterface* selected, QGCVideoStreamInfo* stream) {
        cameraManager->setCurrentCamera(cameraManager->cameras()->indexOf(selected));
        selected->setCurrentStream(static_cast<int>(selected->selectableStreams().indexOf(stream)));
        settle();
    };
    selectInPanel(camera, visibleInfo);
    QVERIFY_NO_FAILURE(verifyShown(visibleInfo, thermalInfo));
    selectInPanel(thermalCamera, thermalInfo);
    QVERIFY_NO_FAILURE(verifyShown(thermalInfo, visibleInfo));

    if (!sameCamera) {
        // The thermal camera is lost, as the camera manager drops a camera whose heartbeats stopped: nothing of its
        // stream is left on display.
        cameraManager->cameras()->removeOne(thermalCamera)->deleteLater();
        cameraManager->setCurrentCamera(0);
        emit cameraManager->streamChanged();
        settle();
        QCOMPARE(videoManager.primaryStream()->streamInfo(), visibleInfo);
        QCOMPARE(videoManager._sources.size(), 2);
    }
}

UT_REGISTER_TEST(VideoManagerVehicleTest)
