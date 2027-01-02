#include "MultiVehicleManagerTest.h"

#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtTest/QSignalSpy>

#include "MockLink.h"
#include "MultiVehicleManager.h"
#include "QGCLoggingCategoryManager.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"

void MultiVehicleManagerTest::_testDuplicateAllLinksRemoved()
{
    // The duplicate delivery must hit the not-found guard and warn instead of
    // double-scheduling vehicle deletion.
    expectLogMessage("Vehicle.MultiVehicleManager", QtWarningMsg, QRegularExpression("Vehicle not found in map!"));

    // The forced deletion below bypasses the normal closeVehicle link-release path, so
    // the MockLink teardown warns about a leftover vehicle reference.
    ignoreLogMessage("Comms.LinkInterface", QtWarningMsg, QRegularExpression("still have vehicle references:"));

    Vehicle* vehicle = this->vehicle();
    QVERIFY(vehicle);

    // Stop heartbeats so a new vehicle isn't created after this one is removed
    simulateCommLoss(true);

    QSignalSpy destroyedSpy(vehicle, &QObject::destroyed);

    // Simulate the race from issue #13251 crash 2: allLinksRemoved delivered twice for
    // the same vehicle.
    VehicleLinkManager* vehicleLinkManager = vehicle->vehicleLinkManager();
    QVERIFY(vehicleLinkManager);
    emit vehicleLinkManager->allLinksRemoved(vehicle);
    emit vehicleLinkManager->allLinksRemoved(vehicle);

    // The duplicate delivery must have hit the not-found guard
    verifyExpectedLogMessage();

    QTRY_COMPARE_WITH_TIMEOUT(destroyedSpy.count(), 1, TestTimeout::longMs());
    // Cleared before the checks below, so the base class never touches the deleted vehicle
    _vehicle = nullptr;
    QVERIFY(!MultiVehicleManager::instance()->activeVehicle());

    // The vehicle is already gone but the MockLink is still connected. Disconnect it
    // ourselves so the base class cleanup (which waits for a vehicle removal) doesn't
    // time out.
    if (_mockLink) {
        _mockLink->disconnect();
        _mockLink = nullptr;
    }
    settleEventLoopForCleanup();
}

// Issue 5470
void MultiVehicleManagerTest::_spokenMessagesIdentifyVehicle()
{
    // No speech engine is loaded in tests, so AudioOutput logs the text it would have spoken
    const char* category = "Utilities.AudioOutput";
    QGCLoggingCategoryManager::instance()->setCategoryEnabled(category, true);
    const auto restoreLogging = qScopeGuard([category]() { QGCLoggingCategoryManager::instance()->setCategoryEnabled(category, false); });
    ignoreLogMessage(category, QtDebugMsg, QRegularExpression(".*"));

    const auto sendFenceStatus = [](const Vehicle* sender, MockLink* link, uint8_t breachStatus, FENCE_BREACH breachType) {
        mavlink_message_t message{};
        (void) mavlink_msg_fence_status_pack(static_cast<uint8_t>(sender->id()), MAV_COMP_ID_AUTOPILOT1, &message, breachStatus, 1, breachType, 0, 0);
        link->respondWithMavlinkMessage(message);
    };

    const auto verifySpoken = [this, sendFenceStatus](Vehicle* speaker, MockLink* link, const QString& prefix) {
        const qsizetype firstMessage = capturedLogMessages().size();
        QSignalSpy textSpy(speaker, &Vehicle::textMessageReceived);

        // The breach without a type is silent and must not hold back the next one, whose repeat is too soon to be spoken
        for (const FENCE_BREACH breachType : {FENCE_BREACH_NONE, FENCE_BREACH_MAXALT, FENCE_BREACH_MAXALT}) {
            sendFenceStatus(speaker, link, 1, breachType);
        }
        // Sent last so the fence statuses have been handled once it shows up
        const QString notice = QStringLiteral("Test notice");
        link->sendStatusTextMessage(MAV_SEVERITY_NOTICE, notice);
        QTRY_VERIFY_WITH_TIMEOUT(!textSpy.isEmpty() && textSpy.constLast().at(3).toString() == notice, TestTimeout::mediumMs());

        QStringList spoken;
        static const QRegularExpression spokenRegex(QStringLiteral("dropped: \"(.*(?:fence breached|test notice))\""));
        for (const TestLogMessage& message : capturedLogMessages().mid(firstMessage)) {
            const QRegularExpressionMatch match = spokenRegex.match(message.message);
            if (match.hasMatch()) {
                spoken.append(match.captured(1));
            }
        }
        QCOMPARE(spoken, QStringList({prefix + QStringLiteral("maximum altitude fence breached"), prefix + QStringLiteral("test notice")}));
    };

    verifySpoken(vehicle(), mockLink(), QString());

    const auto [second, secondLink] = connectAdditionalVehicle([]() { return MockLink::startPX4MockLink(MockConfiguration::OptionNone); });
    QVERIFY(second && secondLink);
    // Restarts the first vehicle's limit, which must not hold back the second vehicle's breach
    sendFenceStatus(vehicle(), mockLink(), 0, FENCE_BREACH_NONE);
    verifySpoken(second, secondLink, QStringLiteral("vehicle %1 ").arg(second->id()));
}

UT_REGISTER_TEST(MultiVehicleManagerTest)
