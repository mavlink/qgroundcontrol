#include "InitialConnectPeripheralStartupTest.h"

#include <QtQml/QQmlProperty>
#include <QtTest/QTest>

#include "ADSBVehicle.h"
#include "ADSBVehicleManager.h"
#include "GimbalController.h"
#include "MAVLinkLib.h"
#include "MockLink.h"
#include "QGCCameraManager.h"
#include "QmlObjectListModel.h"
#include "UnitTest.h"
#include "Vehicle.h"

void InitialConnectPeripheralStartupTest::_noCameraOrGimbalRequestsBeforeInitialConnectComplete()
{
    const auto startLink = [] { return MockLink::startPX4MockLink(MockConfiguration::OptionEnableCamera | MockConfiguration::OptionEnableGimbal); };
    QVERIFY_NO_FAILURE(_connectMockLink(startLink, WaitFor::Vehicle));

    // Received-message counts are monotonic, so counts that are still zero when initialConnectComplete
    // fires prove no peripheral request was sent before completion. They are sampled inside the signal
    // handler because the managers send their first request on the next peripheral message after it.
    // Subscribe before the too-quick check so a completion that lands in that window is still captured.
    int gimbalInfoRequestsAtComplete = -1;
    int cameraInfoRequestsAtComplete = -1;
    int cameraInfoCommandsAtComplete = -1;
    (void) connect(_vehicle, &Vehicle::initialConnectComplete, this, [&]() {
        gimbalInfoRequestsAtComplete = _mockLink->receivedRequestMessageCount(MAVLINK_MSG_ID_GIMBAL_MANAGER_INFORMATION);
        cameraInfoRequestsAtComplete = _mockLink->receivedRequestMessageCount(MAVLINK_MSG_ID_CAMERA_INFORMATION);
        cameraInfoCommandsAtComplete = _mockLink->receivedMavCommandCount(MAV_CMD_REQUEST_CAMERA_INFORMATION);
    });

    QVERIFY2(!_vehicle->isInitialConnectComplete() || (gimbalInfoRequestsAtComplete >= 0), "Initial connect completed too quickly for pre-complete assertions");
    QVERIFY_TRUE_WAIT(_vehicle->isInitialConnectComplete(), TestTimeout::longMs());
    QCOMPARE(gimbalInfoRequestsAtComplete, 0);
    QCOMPARE(cameraInfoRequestsAtComplete, 0);
    QCOMPARE(cameraInfoCommandsAtComplete, 0);

    // After initial connect completes, both managers should begin startup requests.
    QVERIFY_TRUE_WAIT(
        (_mockLink->receivedRequestMessageCount(MAVLINK_MSG_ID_CAMERA_INFORMATION) > 0) || (_mockLink->receivedMavCommandCount(MAV_CMD_REQUEST_CAMERA_INFORMATION) > 0),
        TestTimeout::mediumMs());
    QVERIFY_TRUE_WAIT(_mockLink->receivedRequestMessageCount(MAVLINK_MSG_ID_GIMBAL_MANAGER_INFORMATION) > 0, TestTimeout::mediumMs());

    QCOMPARE(QQmlProperty::read(_vehicle, QStringLiteral("cameraManager")).value<QGCCameraManager*>(), _vehicle->cameraManager());
    QCOMPARE(QQmlProperty::read(_vehicle, QStringLiteral("gimbalController")).value<GimbalController*>(), _vehicle->gimbalController());

    _disconnectMockLink();
}

void InitialConnectPeripheralStartupTest::_forwardsAdsbTraffic()
{
    QVERIFY_NO_FAILURE(_connectMockLink(MAV_AUTOPILOT_PX4));
    const auto* const traffic = ADSBVehicleManager::instance()->adsbVehicles();
    const int count = traffic->count();

    mavlink_adsb_vehicle_t aircraft{};
    aircraft.ICAO_address = 0xABCDEF;
    aircraft.flags = ADSB_FLAGS_VALID_COORDS;
    aircraft.lat = 473977420;
    aircraft.lon = 85455940;
    mavlink_message_t message{};
    (void) mavlink_msg_adsb_vehicle_encode(_vehicle->id(), _vehicle->compId(), &message, &aircraft);
    _mockLink->respondWithMavlinkMessage(message);

    QTRY_COMPARE_WITH_TIMEOUT(traffic->count(), count + 1, TestTimeout::mediumMs());
    const auto* const received = traffic->value<ADSBVehicle*>(count);
    QVERIFY(received);
    QCOMPARE(received->icaoAddress(), aircraft.ICAO_address);
}

UT_REGISTER_TEST(InitialConnectPeripheralStartupTest)
