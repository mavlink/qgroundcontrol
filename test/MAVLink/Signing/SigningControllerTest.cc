#include "SigningControllerTest.h"

#include <chrono>

#include <QtCore/QByteArrayView>
#include <QtCore/QRegularExpression>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "MAVLinkLib.h"
#include "MAVLinkSigning.h"
#include "MAVLinkSigningKeys.h"
#include "SigningController.h"
#include "SigningTestUtils.h"

using namespace SigningTestUtils;

namespace {

constexpr mavlink_channel_t kTestChannel = MAVLINK_COMM_3;
constexpr mavlink_channel_t kMgrTestChannel = MAVLINK_COMM_5;
constexpr uint8_t kTestSysId = 7;

MAVLinkSigning::SigningKey makeKey(uint8_t fill)
{
    MAVLinkSigning::SigningKey key{};
    key.fill(fill);
    return key;
}

struct EnableOutcome
{
    bool succeeded = false;
    bool failed = false;
    QString keyName;
    SigningController::FailReason reason{};
    QString detail;
};

struct DisableOutcome
{
    bool succeeded = false;
    bool failed = false;
    SigningController::FailReason reason{};
    QString detail;
};

void wireEnable(SigningController& ctrl, EnableOutcome& out)
{
    QObject::connect(&ctrl, &SigningController::signingConfirmed, &ctrl, [&out](const QString& keyName) {
        out.succeeded = true;
        out.keyName = keyName;
    });
    QObject::connect(&ctrl, &SigningController::signingFailed, &ctrl, [&out](const SigningFailure& f) {
        out.failed = true;
        out.reason = f.reason;
        out.detail = f.detail;
    });
}

void wireDisable(SigningController& ctrl, DisableOutcome& out)
{
    QObject::connect(&ctrl, &SigningController::signingConfirmed, &ctrl, [&out](const QString&) { out.succeeded = true; });
    QObject::connect(&ctrl, &SigningController::signingFailed, &ctrl, [&out](const SigningFailure& f) {
        out.failed = true;
        out.reason = f.reason;
        out.detail = f.detail;
    });
}

}  // namespace

void SigningControllerTest::initTestCase()
{
    UnitTest::initTestCase();
    MAVLinkSigningKeys::setPbkdf2IterationsForTesting(1);
    // Exercise the real timeout FSM path without the production 5s wall-clock wait.
    SigningController::setTimeoutForTesting(std::chrono::milliseconds(150));
}

void SigningControllerTest::cleanupTestCase()
{
    SigningController::setTimeoutForTesting(std::chrono::milliseconds(0));
    UnitTest::cleanupTestCase();
}

void SigningControllerTest::cleanup()
{
    SigningController ctrl(kTestChannel, *MAVLinkSigningKeys::instance());
    ctrl.clearSigning();
    ctrl.clearDetectCooldown();
    ctrl.resetBadSigBurst();
    MAVLinkSigningKeys::instance()->removeAllKeys();
    UnitTest::cleanup();
}

void SigningControllerTest::_testInitialState()
{
    SigningController ctrl(kTestChannel, *MAVLinkSigningKeys::instance());
    QCOMPARE(ctrl.state(), SigningController::State::Off);
    QVERIFY(!ctrl.status().pending());
    QVERIFY(ctrl.status().keyName.isEmpty());
    QCOMPARE(ctrl.statusText(), tr("Off"));
}

void SigningControllerTest::_testReentryRejected()
{
    SigningController ctrl(kTestChannel, *MAVLinkSigningKeys::instance());
    const auto key = makeKey(0x11);

    QVERIFY(!ctrl.tryBeginEnable(kTestSysId, QStringLiteral("a"), key));

    QSignalSpy failSpy(&ctrl, &SigningController::signingFailed);

    expectLogMessage("MAVLink.SigningController", QtWarningMsg, QRegularExpression("enable rejected: operation already pending"));
    auto reentryEnableFail = ctrl.tryBeginEnable(kTestSysId, QStringLiteral("b"), key);
    verifyExpectedLogMessage();
    QVERIFY(reentryEnableFail.has_value());
    QCOMPARE(reentryEnableFail->reason, SigningController::FailReason::VehicleUnreachable);

    expectLogMessage("MAVLink.SigningController", QtWarningMsg, QRegularExpression("disable rejected: operation already pending"));
    auto reentryDisableFail = ctrl.tryBeginDisable(kTestSysId);
    verifyExpectedLogMessage();
    QVERIFY(reentryDisableFail.has_value());
    QCOMPARE(reentryDisableFail->reason, SigningController::FailReason::VehicleUnreachable);

    QCOMPARE(failSpy.count(), 0);
    QCOMPARE(ctrl.state(), SigningController::State::Enabling);
}

void SigningControllerTest::_testEnableTimeoutFails()
{
    SigningController ctrl(kTestChannel, *MAVLinkSigningKeys::instance());
    EnableOutcome outcome;
    wireEnable(ctrl, outcome);
    const auto key = makeKey(0x33);
    (void) ctrl.tryBeginEnable(kTestSysId, QStringLiteral("k"), key);

    expectLogMessage("MAVLink.SigningController", QtWarningMsg, QRegularExpression("Signing setup not confirmed by vehicle"));
    QTRY_VERIFY_WITH_TIMEOUT(outcome.failed, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QCOMPARE(outcome.reason, SigningController::FailReason::Timeout);
    QVERIFY(!outcome.succeeded);
    QCOMPARE(ctrl.state(), SigningController::State::Off);
    QVERIFY(!ctrl.isEnabled());
}

void SigningControllerTest::_testDisableTimeoutVehicleUnreachable()
{
    SigningController ctrl(kTestChannel, *MAVLinkSigningKeys::instance());
    const auto key = makeKey(0x55);
    const QByteArrayView kv = keyView(key);
    QVERIFY(ctrl.initSigningImmediate(kv, MAVLinkSigning::UnsignedAcceptancePolicy::Strict, QStringLiteral("active")));

    DisableOutcome outcome;
    wireDisable(ctrl, outcome);
    (void) ctrl.tryBeginDisable(kTestSysId);

    expectLogMessage("MAVLink.SigningController", QtWarningMsg, QRegularExpression("Signing disable not confirmed"));
    QTRY_VERIFY_WITH_TIMEOUT(outcome.failed, TestTimeout::mediumMs());
    verifyExpectedLogMessage();
    QCOMPARE(outcome.reason, SigningController::FailReason::VehicleUnreachable);
    QVERIFY(!outcome.succeeded);
    QVERIFY(ctrl.isEnabled());
}

void SigningControllerTest::_testDestructorDuringEnableDetaches()
{
    auto* ctrl = new SigningController(kTestChannel, *MAVLinkSigningKeys::instance());
    (void) ctrl->tryBeginEnable(kTestSysId, QStringLiteral("k"), makeKey(0xBB));
    QCOMPARE(ctrl->state(), SigningController::State::Enabling);
    QVERIFY(ctrl->channel().detectSnapshot().autoDetectSuspended);

    delete ctrl;

    const mavlink_status_t* status = mavlink_get_channel_status(kTestChannel);
    QVERIFY(status);
    QVERIFY(status->signing == nullptr);
    QVERIFY(status->signing_streams == nullptr);
}

void SigningControllerTest::_testDestructorDuringDisableRestoresStrictCallback()
{
    auto* ctrl = new SigningController(kTestChannel, *MAVLinkSigningKeys::instance());
    const auto key = makeKey(0xDD);
    const QByteArrayView kv = keyView(key);
    QVERIFY(ctrl->initSigningImmediate(kv, MAVLinkSigning::UnsignedAcceptancePolicy::Strict, QStringLiteral("active")));

    (void) ctrl->tryBeginDisable(kTestSysId);
    QCOMPARE(ctrl->state(), SigningController::State::Disabling);

    const mavlink_status_t* status = mavlink_get_channel_status(kTestChannel);
    QVERIFY(status && status->signing);
    QVERIFY(status->signing->accept_unsigned_callback == MAVLinkSigning::callbackForPolicy(MAVLinkSigning::UnsignedAcceptancePolicy::Pending));

    delete ctrl;

    // Destructor must detach the signing pointers so the next parser call doesn't dangle.
    status = mavlink_get_channel_status(kTestChannel);
    QVERIFY(status);
    QVERIFY(status->signing == nullptr);
    QVERIFY(status->signing_streams == nullptr);
}

void SigningControllerTest::_testCancelDuringPendingEnable()
{
    SigningController ctrl(kTestChannel, *MAVLinkSigningKeys::instance());
    EnableOutcome outcome;
    wireEnable(ctrl, outcome);
    QSignalSpy stateSpy(&ctrl, &SigningController::stateChanged);

    (void) ctrl.tryBeginEnable(kTestSysId, QStringLiteral("k"), makeKey(0x99));
    QCOMPARE(ctrl.state(), SigningController::State::Enabling);
    QVERIFY(ctrl.status().pending());
    QCOMPARE(ctrl.statusText(), tr("Configuring…"));
    QCOMPARE(stateSpy.count(), 1);
    // The channel is installed while pending (signing starts on confirmation), so its timestamp is kept fresh
    QVERIFY(ctrl.wallClockRefreshActiveForTesting());

    expectLogMessage("MAVLink.SigningController", QtWarningMsg, QRegularExpression("Signing operation cancelled"));
    ctrl.cancelPending();

    QTRY_VERIFY(outcome.failed);
    verifyExpectedLogMessage();
    QCOMPARE(outcome.reason, SigningController::FailReason::VehicleUnreachable);
    QVERIFY(!outcome.succeeded);
    QCOMPARE(ctrl.state(), SigningController::State::Off);
    QCOMPARE(ctrl.statusText(), tr("Off"));
    QVERIFY(!ctrl.isEnabled());
    QVERIFY(stateSpy.count() >= 2);
    QVERIFY(!ctrl.wallClockRefreshActiveForTesting());
}

void SigningControllerTest::_testCancelDuringPendingDisable()
{
    SigningController ctrl(kTestChannel, *MAVLinkSigningKeys::instance());
    const auto key = makeKey(0xAA);
    QVERIFY(ctrl.initSigningImmediate(keyView(key), MAVLinkSigning::UnsignedAcceptancePolicy::Strict, QStringLiteral("active")));
    QCOMPARE(ctrl.state(), SigningController::State::On);

    DisableOutcome outcome;
    wireDisable(ctrl, outcome);
    QSignalSpy stateSpy(&ctrl, &SigningController::stateChanged);

    (void) ctrl.tryBeginDisable(kTestSysId);
    QCOMPARE(ctrl.state(), SigningController::State::Disabling);
    QVERIFY(ctrl.status().pending());
    QCOMPARE(ctrl.statusText(), tr("Disabling…"));
    QCOMPARE(stateSpy.count(), 1);

    expectLogMessage("MAVLink.SigningController", QtWarningMsg, QRegularExpression("Signing disable not confirmed"));
    ctrl.cancelPending();

    QTRY_VERIFY(outcome.failed);
    verifyExpectedLogMessage();
    QCOMPARE(outcome.reason, SigningController::FailReason::VehicleUnreachable);
    QVERIFY(!outcome.succeeded);
    QCOMPARE(ctrl.state(), SigningController::State::On);
    QVERIFY(ctrl.isEnabled());
    QVERIFY(stateSpy.count() >= 2);
}

// One alert per burst: at the third bad frame, not again until the burst state is reset
void SigningControllerTest::_testBadSignatureAlertThreshold()
{
    SigningController ctrl(kMgrTestChannel, *MAVLinkSigningKeys::instance());
    QSignalSpy alertSpy(&ctrl, &SigningController::alertRaised);
    const auto msg = heartbeat(kMgrTestChannel);
    const auto badFrames = [&ctrl, &msg](int count) {
        for (int i = 0; i < count; ++i) {
            ctrl.processFrame(/*framingOk=*/false, msg);
        }
    };

    badFrames(2);
    QCOMPARE(alertSpy.count(), 0);
    badFrames(1);
    QCOMPARE(alertSpy.count(), 1);
    badFrames(7);
    QCOMPARE(alertSpy.count(), 1);

    ctrl.resetBadSigBurst();
    badFrames(2);
    QCOMPARE(alertSpy.count(), 1);
    badFrames(1);
    QCOMPARE(alertSpy.count(), 2);
}

void SigningControllerTest::_testBadSignatureAlertResetOnOk()
{
    SigningController ctrl(kMgrTestChannel, *MAVLinkSigningKeys::instance());
    QSignalSpy alertSpy(&ctrl, &SigningController::alertRaised);
    const auto msg = heartbeat(kMgrTestChannel);

    ctrl.processFrame(false, msg);
    ctrl.processFrame(false, msg);
    ctrl.processFrame(true, msg);
    ctrl.processFrame(false, msg);
    ctrl.processFrame(false, msg);
    QCOMPARE(alertSpy.count(), 0);
    ctrl.processFrame(false, msg);
    QCOMPARE(alertSpy.count(), 1);
}

void SigningControllerTest::_testKeyAutoDetected()
{
    SigningController ctrl(kMgrTestChannel, *MAVLinkSigningKeys::instance());
    auto* keys = MAVLinkSigningKeys::instance();
    QVERIFY(keys->addKey(QStringLiteral("DetectKey"), QStringLiteral("auto-detect-passphrase")));
    const auto* entry = keys->keyAt(0);
    QVERIFY(entry);
    const auto signedMsg = signedHeartbeat(keyView(entry->keyBytes()), MAVLINK_COMM_4);
    QVERIFY(MAVLinkSigning::isMessageSigned(signedMsg));
    QSignalSpy detectSpy(&ctrl, &SigningController::keyAutoDetected);

    QVERIFY(!ctrl.processFrame(true, heartbeat(kMgrTestChannel)));
    QCOMPARE(detectSpy.count(), 0);

    QVERIFY(ctrl.processFrame(true, signedMsg));
    QCOMPARE(detectSpy.count(), 1);
    QCOMPARE(detectSpy.first().at(0).toString(), QStringLiteral("DetectKey"));

    // Already signing
    QVERIFY(!ctrl.processFrame(true, signedMsg));
    QCOMPARE(detectSpy.count(), 1);
}

void SigningControllerTest::_testStateOn()
{
    SigningController ctrl(kMgrTestChannel, *MAVLinkSigningKeys::instance());
    QByteArray rawKey(32, '\x42');
    const auto key = MAVLinkSigning::makeSigningKey(rawKey).value();
    const QByteArrayView kv = keyView(key);
    QVERIFY(ctrl.initSigningImmediate(kv, MAVLinkSigning::UnsignedAcceptancePolicy::Strict, QStringLiteral("named-key")));

    QCOMPARE(ctrl.state(), SigningController::State::On);
    QCOMPARE(ctrl.status().keyName, QStringLiteral("named-key"));
    QCOMPARE(ctrl.statusText(), tr("On"));
}

void SigningControllerTest::_testPermanentListenerSurvivesMultipleCycles()
{
    SigningController ctrl(kTestChannel, *MAVLinkSigningKeys::instance());
    int failureCount = 0;
    QObject::connect(&ctrl, &SigningController::signingFailed, &ctrl, [&](const SigningFailure&) { ++failureCount; });

    const auto key = makeKey(0x33);
    for (int i = 0; i < 3; ++i) {
        (void) ctrl.tryBeginEnable(kTestSysId, QStringLiteral("k"), key);
        QCOMPARE(ctrl.state(), SigningController::State::Enabling);
        ignoreLogMessage("MAVLink.SigningController", QtWarningMsg, QRegularExpression("Signing operation cancelled"));
        ctrl.cancelPending();
        QCOMPARE(ctrl.state(), SigningController::State::Off);
    }
    QCOMPARE(failureCount, 3);
}

void SigningControllerTest::_testCancelOnIdleNoOp()
{
    SigningController ctrl(kTestChannel, *MAVLinkSigningKeys::instance());
    QSignalSpy failedSpy(&ctrl, &SigningController::signingFailed);
    QSignalSpy stateSpy(&ctrl, &SigningController::stateChanged);

    ctrl.cancelPending();

    QCOMPARE(failedSpy.count(), 0);
    QCOMPARE(stateSpy.count(), 0);
    QCOMPARE(ctrl.state(), SigningController::State::Off);
}

void SigningControllerTest::_testExpectedSysIdScopedToPendingOp()
{
    SigningController ctrl(kTestChannel, *MAVLinkSigningKeys::instance());
    const auto key = makeKey(0x77);
    (void) ctrl.tryBeginEnable(kTestSysId, QStringLiteral("k"), key);

    const mavlink_message_t fromOtherSys = signedHeartbeat(keyView(key), MAVLINK_COMM_4, kTestSysId + 1);
    ctrl.processFrame(true, fromOtherSys);
    QCOMPARE(ctrl.state(), SigningController::State::Enabling);

    const mavlink_message_t fromExpectedSys = signedHeartbeat(keyView(key), MAVLINK_COMM_4, kTestSysId);
    ctrl.processFrame(true, fromExpectedSys);
    QCOMPARE(ctrl.state(), SigningController::State::On);
}

// Regression: mavlink/qgroundcontrol#14375 — the wall-clock refresh timer must run once the channel is signing so an
// idle outbound path doesn't drift behind wall clock. Guards the timer-gating that replaced the always-on ctor timer.
void SigningControllerTest::_testWallClockTimerRefreshesAfterEnable()
{
    SigningController ctrl(kTestChannel, *MAVLinkSigningKeys::instance());
    QVERIFY(!ctrl.wallClockRefreshActiveForTesting());

    const auto key = makeKey(0x5A);
    const QByteArrayView kv = keyView(key);
    QVERIFY(ctrl.initSigningImmediate(kv, MAVLinkSigning::UnsignedAcceptancePolicy::Strict, QStringLiteral("wc")));
    QVERIFY(ctrl.wallClockRefreshActiveForTesting());

    auto* const signing = mavlink_get_channel_status(kTestChannel)->signing;
    QVERIFY(signing);

    // Stall 3 minutes behind wall clock; the 1Hz timer must catch the timestamp back up on its own.
    constexpr uint64_t kThreeMinutesTicks = 3ULL * 60 * 100'000;
    const uint64_t stale = MAVLinkSigning::currentSigningTimestampTicks() - kThreeMinutesTicks;
    signing->timestamp = stale;

    QTRY_VERIFY_WITH_TIMEOUT(signing->timestamp > stale, TestTimeout::mediumMs());
    QVERIFY(signing->timestamp >= MAVLinkSigning::currentSigningTimestampTicks() - (2ULL * 100'000));

    QVERIFY(ctrl.clearSigning());
    QVERIFY(!ctrl.wallClockRefreshActiveForTesting());
}

UT_REGISTER_TEST(SigningControllerTest)
