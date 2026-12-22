#include "MockLinkSigningTest.h"

#include <chrono>

#include <QtCore/QRegularExpression>
#include <QtTest/QSignalSpy>

#include "MAVLinkSigning.h"
#include "MAVLinkSigningKeys.h"
#include "MissionItem.h"
#include "MissionManager.h"
#include "MockLink.h"
#include "SigningController.h"
#include "Vehicle.h"
#include "VehicleSigningController.h"

MockLinkSigningTest::MockLinkSigningTest(QObject* parent)
    : VehicleTest(parent)
{}

void MockLinkSigningTest::initTestCase()
{
    VehicleTest::initTestCase();
    MAVLinkSigningKeys::setPbkdf2IterationsForTesting(1);
}

void MockLinkSigningTest::init()
{
    VehicleTest::init();

    MAVLinkSigningKeys::instance()->removeAllKeys();
}

void MockLinkSigningTest::cleanup()
{
    SigningController::setTimeoutForTesting(std::chrono::milliseconds(0));
    MAVLinkSigningKeys::instance()->removeAllKeys();

    VehicleTest::cleanup();
}

void MockLinkSigningTest::_testSigningEnableTimeout()
{
    expectLogMessage("MAVLink.SigningController", QtWarningMsg, QRegularExpression("signing operation failed: Timeout"));
    expectLogMessage("Vehicle.SigningController", QtWarningMsg, QRegularExpression("signing failed: Timeout"));
    expectAppMessage(QRegularExpression("Signing setup not confirmed by vehicle"));

    auto* signingKeys = MAVLinkSigningKeys::instance();
    QVERIFY(signingKeys->addKey("BadKey", "BadPassphrase"));
    auto* const sc = vehicle()->signingController();
    QVERIFY(!sc->signingStatus().pending());

    // Comm is lost, so only the FSM timeout resolves this — shorten it to avoid the production 5s wait.
    SigningController::setTimeoutForTesting(std::chrono::milliseconds(150));
    mockLink()->setCommLost(true);

    sc->enable(QStringLiteral("BadKey"));

    QVERIFY(sc->signingStatus().pending());
    QVERIFY(!sc->signingStatus().enabled);
    QVERIFY(sc->signingStatus().statusText.contains("Configuring"));

    QVERIFY_TRUE_WAIT(!sc->signingStatus().pending(), TestTimeout::mediumMs());
    QVERIFY(!sc->signingStatus().enabled);
    QVERIFY(sc->signingStatus().keyName.isEmpty());
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
    verifyExpectedLogMessage();
    mockLink()->setCommLost(false);
}

// Regression: confirm/fail handlers are wired once per op (Qt::SingleShotConnection), so a fresh enable after a
// completed cycle re-wires rather than relying on a consumed connection. A dropped re-wire would hang the second
// enable; a stale/double wire would surface as a spurious signingFailed. Guards the wire/transmit split in enable().
void MockLinkSigningTest::_testEnableDisableReEnableCycle()
{
    auto* signingKeys = MAVLinkSigningKeys::instance();
    QVERIFY(signingKeys->addKey("CycleA", "CyclePassphraseA"));
    QVERIFY(signingKeys->addKey("CycleB", "CyclePassphraseB"));

    auto* const sc = vehicle()->signingController();
    QSignalSpy failedSpy(sc, &VehicleSigningController::signingFailed);
    QSignalSpy statusSpy(sc, &VehicleSigningController::signingStatusChanged);
    mockLink()->clearReceivedMavlinkMessageCounts();
    QVERIFY(!mockLink()->signingEnabled());

    sc->enable(QStringLiteral("CycleA"));
    QVERIFY_TRUE_WAIT(mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_SETUP_SIGNING) >= 2, TestTimeout::mediumMs());
    QVERIFY_TRUE_WAIT(sc->signingStatus().enabled, TestTimeout::mediumMs());
    QVERIFY(statusSpy.count() >= 2);
    QCOMPARE(sc->signingStatus().keyName, QStringLiteral("CycleA"));
    QVERIFY(mockLink()->signingEnabled());

    mockLink()->clearReceivedMavlinkMessageCounts();
    sc->disable();
    QVERIFY_TRUE_WAIT(mockLink()->receivedMavlinkMessageCount(MAVLINK_MSG_ID_SETUP_SIGNING) >= 2, TestTimeout::mediumMs());
    QVERIFY_TRUE_WAIT(!sc->signingStatus().enabled, TestTimeout::mediumMs());
    QVERIFY_TRUE_WAIT(!mockLink()->signingEnabled(), TestTimeout::mediumMs());
    QVERIFY(sc->signingStatus().keyName.isEmpty());

    sc->enable(QStringLiteral("CycleB"));
    QVERIFY_TRUE_WAIT(sc->signingStatus().enabled, TestTimeout::mediumMs());
    QCOMPARE(sc->signingStatus().keyName, QStringLiteral("CycleB"));
    QVERIFY(mockLink()->signingEnabled());

    QCOMPARE(failedSpy.count(), 0);
}

// Regression: MockLink sub-handlers (MockLinkMissionItemHandler et al) encode replies on MockLink's dedicated
// outgoing channel, whose signing state is independent of QGC's channel. If those replies fell off the signed
// stream while signing is active, QGC would silently drop them and mission transfer would time out. Verify a
// full mission write/read cycle completes with signing enabled.
void MockLinkSigningTest::_testMissionTransferWithSigningEnabled()
{
    auto* signingKeys = MAVLinkSigningKeys::instance();
    QVERIFY(signingKeys->addKey("MissionKey", "MissionPassphrase"));

    vehicle()->signingController()->enable(QStringLiteral("MissionKey"));
    QVERIFY_TRUE_WAIT(mockLink()->signingEnabled(), TestTimeout::mediumMs());
    QVERIFY_TRUE_WAIT(vehicle()->signingController()->signingStatus().enabled, TestTimeout::mediumMs());

    MissionManager* const missionManager = vehicle()->missionManager();
    QVERIFY(missionManager);

    const auto makeItem = [this](int seq, double lat, double lon, double alt) {
        MissionItem* const item = new MissionItem(this);
        item->setCommand(MAV_CMD_NAV_WAYPOINT);
        item->setFrame(MAV_FRAME_GLOBAL_RELATIVE_ALT);
        item->setParam5(lat);
        item->setParam6(lon);
        item->setParam7(alt);
        item->setSequenceNumber(seq);
        return item;
    };

    // Write: home item at seq 0 plus two waypoints (1-based sequence numbers)
    QList<MissionItem*> missionItems;
    missionItems.append(makeItem(0, 47.3769, 8.549444, 0.0));
    missionItems.append(makeItem(1, 47.3770, 8.5500, 50.0));
    missionItems.append(makeItem(2, 47.3780, 8.5510, 50.0));

    QSignalSpy sendCompleteSpy(missionManager, &MissionManager::sendComplete);
    missionManager->writeMissionItems(missionItems);
    QVERIFY(missionManager->inProgress());
    QTRY_COMPARE_WITH_TIMEOUT(sendCompleteSpy.count(), 1, TestTimeout::mediumMs());
    QCOMPARE(sendCompleteSpy.takeFirst().at(0).toBool(), false);  // error == false

    // Read back: replies (MISSION_COUNT/MISSION_ITEM_INT/MISSION_ACK) are encoded on the outgoing channel
    QSignalSpy newItemsSpy(missionManager, &MissionManager::newMissionItemsAvailable);
    missionManager->loadFromVehicle();
    QTRY_COMPARE_WITH_TIMEOUT(newItemsSpy.count(), 1, TestTimeout::mediumMs());
    QVERIFY(!missionManager->inProgress());

    QCOMPARE(missionManager->missionItems().count(), 2);  // home item is stripped on read for PX4

    QVERIFY(mockLink()->signingEnabled());
}

UT_REGISTER_TEST(MockLinkSigningTest, TestLabel::Integration, TestLabel::Vehicle)
