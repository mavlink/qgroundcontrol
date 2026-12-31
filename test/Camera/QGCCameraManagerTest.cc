#include "QGCCameraManagerTest.h"

#include <chrono>

#include <QtCore/QLoggingCategory>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtTest/QSignalSpy>

#include "CameraMetaData.h"
#include "Fixtures/VehicleTime.h"
#include "MAVLinkLib.h"
#include "MockLink.h"
#include "QGCCameraManager.h"
#include "SimulatedCameraControl.h"
#include "Vehicle.h"

void QGCCameraManagerTest::_testCameraList()
{
    const QList<CameraMetaData*> cameraList = CameraMetaData::parseCameraMetaData();
    QVERIFY(!cameraList.isEmpty());
    qDeleteAll(cameraList);
}

/// Reproduces issue #13251 (crash 1): use-after-free of QGCCameraManager::CameraStruct.
///
/// The camera info request commands are queued in the vehicle's MavCommandQueue with
/// resultHandlerData pointing at the CameraStruct. _checkForLostCameras() deletes the
/// CameraStruct when the camera goes silent, without cancelling the pending command.
/// When the command later times out, the failure handler dereferences the freed struct.
///
/// In production this is reached when a camera reappears after a silent period (which
/// re-requests camera info with infoReceived still true) and then goes silent again for
/// _silentTimeoutMs while the request is pending. The test shortcuts the two 5 second
/// silent periods by performing the same cleanup _checkForLostCameras() does (take from
/// _cameraInfoRequest + delete) while the request is pending.
///
/// The use-after-free is only reliably detected when running under AddressSanitizer
/// (CI ASan job). Without ASan the test exercises the path but may pass silently.
void QGCCameraManagerTest::_testLostCameraCleanupWithPendingRequest()
{
    auto& clock = useManualClock(ClockTarget::Commands);

    // Enable camera manager debug logging: the failure handlers log CameraStruct
    // fields, widening the use-after-free reads for ASan to catch. Scoped so the
    // process-global filter rules are restored even on early test failure.
    const QByteArray oldLoggingRules = qgetenv("QT_LOGGING_RULES");
    QLoggingCategory::setFilterRules(QStringLiteral("Camera.QGCCameraManager.debug=true"));
    const auto restoreLoggingRules = qScopeGuard([oldLoggingRules]() { QLoggingCategory::setFilterRules(QString::fromUtf8(oldLoggingRules)); });

    // Ensure MockLink never responds to the camera info request so it stays pending
    // and eventually times out.
    mockLink()->setRequestMessageNoResponse(MAVLINK_MSG_ID_CAMERA_INFORMATION);

    // Inject a camera component heartbeat. The camera manager creates a CameraStruct
    // and immediately requests CAMERA_INFORMATION with the struct as handler data.
    mavlink_message_t msg{};
    (void) mavlink_msg_heartbeat_pack_chan(
        vehicle()->id(), MAV_COMP_ID_CAMERA, mockLink()->mavlinkChannel(), &msg, MAV_TYPE_CAMERA, MAV_AUTOPILOT_INVALID,
        0,  // base_mode
        0,  // custom_mode
        MAV_STATE_ACTIVE);
    mockLink()->respondWithMavlinkMessage(msg);

    QGCCameraManager* cameraManager = vehicle()->cameraManager();
    QVERIFY(cameraManager);

    QTRY_VERIFY_WITH_TIMEOUT(cameraManager->findCameraStruct(MAV_COMP_ID_CAMERA) != nullptr, TestTimeout::longMs());
    // The same heartbeat can queue a gimbal probe ahead of CAMERA_INFORMATION.
    QTRY_COMPARE_WITH_TIMEOUT(mockLink()->receivedMavCommandCount(MAV_CMD_REQUEST_MESSAGE, MAV_COMP_ID_CAMERA), 1, TestTimeout::mediumMs());
    const auto cameraRequests = [this] { return mockLink()->receivedRequestMessageCount(MAV_COMP_ID_CAMERA, MAVLINK_MSG_ID_CAMERA_INFORMATION); };
    if (!cameraRequests()) {
        expectLogMessage("Vehicle.MavCommandQueue", QtWarningMsg, QRegularExpression("Giving up sending command after max retries: .*GIMBAL_MANAGER_INFORMATION"));
        QVERIFY(TestFixtures::expireAckWindows(clock, *mockLink(), MAV_CMD_REQUEST_MESSAGE, MavCommandQueue::kMaxRetryCount, MAV_COMP_ID_CAMERA));
        verifyExpectedLogMessage();
    }
    QTRY_COMPARE_WITH_TIMEOUT(cameraRequests(), 1, TestTimeout::mediumMs());
    QVERIFY(vehicle()->isMavCommandPending(MAV_COMP_ID_CAMERA, MAV_CMD_REQUEST_MESSAGE));

    // Mimic the lost-camera cleanup in _checkForLostCameras() while the camera info
    // request is still pending in the MavCommandQueue.
    QGCCameraManager::CameraStruct* pInfo = cameraManager->_cameraInfoRequest.take(QString::number(MAV_COMP_ID_CAMERA));
    QVERIFY(pInfo);
    delete pInfo;

    // Let the pending request retry and give up. Before the fix the give-up failure
    // handler dereferenced the freed CameraStruct (issue #13251 crash 1) — detected
    // by the CI ASan job. With the fix, the handler resolves the compId via the
    // manager-owned request context, finds the camera gone, and bails out.
    expectLogMessage("Vehicle.MavCommandQueue", QtWarningMsg, QRegularExpression("Giving up sending command after max retries: .*CAMERA_INFORMATION"));
    QVERIFY(TestFixtures::expireAckWindows(clock, *mockLink(), MavCommandQueue::kMaxRetryCount, cameraRequests));
    verifyExpectedLogMessage();
    QVERIFY(!vehicle()->isMavCommandPending(MAV_COMP_ID_CAMERA, MAV_CMD_REQUEST_MESSAGE));
}

void QGCCameraManagerTest::_addCamera(uint8_t compId, const char* model)
{
    const QGCCameraManager* const cameraManager = vehicle()->cameraManager();
    QVERIFY(cameraManager);

    mavlink_message_t heartbeat{};
    (void) mavlink_msg_heartbeat_pack_chan(vehicle()->id(), compId, mockLink()->mavlinkChannel(), &heartbeat, MAV_TYPE_CAMERA, MAV_AUTOPILOT_INVALID, 0, 0, MAV_STATE_ACTIVE);
    mockLink()->respondWithMavlinkMessage(heartbeat);
    QTRY_VERIFY_WITH_TIMEOUT(cameraManager->findCameraStruct(compId) != nullptr, TestTimeout::longMs());

    mavlink_camera_information_t information{};
    (void) qstrncpy(reinterpret_cast<char*>(information.vendor_name), "QGC", sizeof(information.vendor_name));
    (void) qstrncpy(reinterpret_cast<char*>(information.model_name), model, sizeof(information.model_name));
    information.flags = CAMERA_CAP_FLAGS_CAPTURE_IMAGE;
    mavlink_message_t informationMessage{};
    (void) mavlink_msg_camera_information_encode_chan(vehicle()->id(), compId, mockLink()->mavlinkChannel(), &informationMessage, &information);
    mockLink()->respondWithMavlinkMessage(informationMessage);
}

/// The Fly View's camera controls read the current camera, and a camera that is deleted reads as null to them: they
/// have to be told of the camera that took its place.
void QGCCameraManagerTest::_testLostCurrentCameraIsAnnounced()
{
    // Nothing answers what the vehicle asks of the camera.
    ignoreLogMessage("Vehicle.MavCommandQueue", QtWarningMsg, QRegularExpression("Giving up sending command after max retries:"));

    QGCCameraManager* const cameraManager = vehicle()->cameraManager();
    QVERIFY(cameraManager);
    QCOMPARE(cameraManager->parent(), vehicle());
    MavlinkCameraControlInterface* const standIn = cameraManager->_simulatedCameraControl;
    QCOMPARE(cameraManager->currentCameraInstance(), standIn);

    QVERIFY_NO_FAILURE(_addCamera(MAV_COMP_ID_CAMERA, "Test camera"));
    QTRY_VERIFY_WITH_TIMEOUT(cameraManager->currentCameraInstance() != standIn, TestTimeout::longMs());
    const auto* const camera = cameraManager->currentCameraInstance();
    QVERIFY(camera);
    QCOMPARE(camera->parent(), cameraManager);
    QCOMPARE(cameraManager->currentCamera(), 0);

    // It sends no more heartbeats, so it is taken for lost: the stand-in camera is the current one again, at the
    // same index.
    QSignalSpy currentCameraSpy(cameraManager, &QGCCameraManager::currentCameraChanged);
    cameraManager->_silentTimeoutMs = 100;
    QTRY_COMPARE_WITH_TIMEOUT(cameraManager->currentCameraInstance(), standIn, TestTimeout::longMs());
    QCOMPARE(cameraManager->currentCamera(), 0);
    QCOMPARE(currentCameraSpy.count(), 1);
}

void QGCCameraManagerTest::_testCamerasOfOneModelAreToldApart()
{
    // Nothing answers what the vehicle asks of the cameras.
    ignoreLogMessage("Vehicle.MavCommandQueue", QtWarningMsg, QRegularExpression("Giving up sending command after max retries:"));

    QGCCameraManager* const cameraManager = vehicle()->cameraManager();
    QVERIFY(cameraManager);
    // The cameras send one heartbeat each.
    cameraManager->_silentTimeoutMs = TestTimeout::longMs();

    QVERIFY_NO_FAILURE(_addCamera(MAV_COMP_ID_CAMERA, "Twin"));
    QTRY_COMPARE_WITH_TIMEOUT(cameraManager->cameraLabels(), QStringList({"Twin"}), TestTimeout::mediumMs());
    QVERIFY_NO_FAILURE(_addCamera(MAV_COMP_ID_CAMERA2, "Other"));
    QTRY_COMPARE_WITH_TIMEOUT(cameraManager->cameraLabels(), QStringList({"Twin", "Other"}), TestTimeout::mediumMs());
    QVERIFY_NO_FAILURE(_addCamera(MAV_COMP_ID_CAMERA3, "Twin"));
    QTRY_COMPARE_WITH_TIMEOUT(cameraManager->cameraLabels(), QStringList({"Twin (100)", "Other", "Twin (102)"}), TestTimeout::mediumMs());
}

void QGCCameraManagerTest::_testStepStreamWithoutCamera()
{
    QGCCameraManager* const cameraManager = vehicle()->cameraManager();
    QVERIFY(cameraManager);
    MavlinkCameraControlInterface* const camera = cameraManager->currentCameraInstance();
    QVERIFY(qobject_cast<SimulatedCameraControl*>(camera));

    auto& clock = useManualClock(ClockTarget::CameraSteps);
    for (const int direction : {1, -1}) {
        QVERIFY(clock.advanceBy(std::chrono::milliseconds(1001)));
        cameraManager->_stepStream(direction);
        QCOMPARE(camera->currentStream(), 0);
    }
}

void QGCCameraManagerTest::_testStepStreamCyclesSelectableStreams()
{
    // The simulated camera leaves commands unanswered. Keep them on the same clock as the joystick steps.
    auto& clock = useManualClock(ClockTarget::Commands);

    QGCCameraManager* const cameraManager = vehicle()->cameraManager();
    QVERIFY(cameraManager);
    // The camera sends one heartbeat.
    cameraManager->_silentTimeoutMs = TestTimeout::longMs();
    QVERIFY_NO_FAILURE(_addCamera(MAV_COMP_ID_CAMERA, "Thermal"));
    QTRY_COMPARE_WITH_TIMEOUT(cameraManager->cameraLabels(), QStringList({"Thermal"}), TestTimeout::mediumMs());
    MavlinkCameraControlInterface* const camera = cameraManager->currentCameraInstance();

    // The last one is of a type QGC can't play, as a camera's raw thermal data: a step passes it over.
    const uint8_t types[] = {VIDEO_STREAM_TYPE_RTSP, VIDEO_STREAM_TYPE_RTSP, 200};
    for (uint8_t i = 0; i < std::size(types); i++) {
        mavlink_video_stream_information_t info{};
        info.stream_id = i + 1;
        info.count = std::size(types);
        info.type = types[i];
        if (i == 0) {
            info.flags = VIDEO_STREAM_STATUS_FLAGS_RUNNING;
        }
        (void) qstrncpy(info.uri, "rtsp://127.0.0.1/stream", sizeof(info.uri));
        camera->handleVideoStreamInformation(info);
    }
    QCOMPARE(camera->streams()->count(), 3);
    QCOMPARE(camera->selectableStreams().size(), 2);

    useManualClock(ClockTarget::CameraSteps);
    for (const auto& [direction, stream] : {std::pair{-1, 1}, std::pair{1, 0}}) {
        const int previous = camera->currentStream();
        QVERIFY(clock.advanceBy(std::chrono::seconds(1)));
        cameraManager->_stepStream(direction);
        QCOMPARE(camera->currentStream(), previous);
        QVERIFY(clock.advanceBy(std::chrono::milliseconds(1)));
        cameraManager->_stepStream(direction);
        QCOMPARE(camera->currentStream(), stream);
    }
}

UT_REGISTER_TEST(QGCCameraManagerTest)
