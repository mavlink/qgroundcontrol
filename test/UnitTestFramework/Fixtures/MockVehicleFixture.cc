#include "MockVehicleFixture.h"

#include <QtCore/QDeadlineTimer>
#include <QtCore/QSet>
#include <QtTest/QTest>

#include "Fact.h"
#include "MockLink.h"
#include "MultiVehicleManager.h"
#include "ParameterManager.h"
#include "UnitTestBase.h"
#include "Vehicle.h"

namespace {

void failTest(const char* message)
{
    QTest::qFail(message, __FILE__, __LINE__);
}

Vehicle* vehicleOf(const MockLink* link)
{
    return link ? MultiVehicleManager::instance()->getVehicleById(static_cast<int>(link->vehicleId())) : nullptr;
}

// QSignalSpy::wait returns immediately once the test has failed, so the waits for a vehicle to go poll: a failed test
// still removes its vehicle before the next one starts.
bool waitUntilGone(const std::function<bool()>& gone)
{
    return QTest::qWaitFor(gone, TestTimeout::longMs());
}

}  // namespace

MockLink* MockVehicleFixture::link() const
{
    return _link;
}

Vehicle* MockVehicleFixture::vehicle() const
{
    return vehicleOf(_link);
}

bool MockVehicleFixture::connect(const Start& start, WaitFor waitFor)
{
    if (_link) {
        failTest("MockLink already connected");
        return false;
    }
    _link = start();
    if (!_link) {
        failTest("Failed to start MockLink");
        return false;
    }
    return wait(waitFor);
}

bool MockVehicleFixture::wait(WaitFor waitFor) const
{
    const MultiVehicleManager* const vehicles = MultiVehicleManager::instance();
    const QDeadlineTimer deadline(TestTimeout::longDuration());
    const auto remaining = [&deadline] { return std::chrono::milliseconds(deadline.remainingTime()); };
    // The manager makes a new vehicle the active one a little after adding it
    if (!UnitTestBase::waitForCondition([this, vehicles] { return vehicle() && (vehicles->activeVehicle() == vehicle()); }, remaining(), u"active vehicle")) {
        failTest("Timeout waiting for vehicle connection");
        return false;
    }
    if (waitFor == WaitFor::Vehicle) {
        return true;
    }

    if (!UnitTestBase::waitForCondition([this] { return vehicle() && vehicle()->isInitialConnectComplete(); }, remaining(), u"initial connect")) {
        failTest("Timeout waiting for initial connect");
        return false;
    }
    if (waitFor == WaitFor::InitialConnect) {
        return true;
    }

    // The UI follows the manager, which hears of it from the vehicle
    const auto parametersReady = [this, vehicles] { return vehicle() && vehicle()->parameterManager()->parametersReady() && vehicles->parameterReadyVehicleAvailable(); };
    if (!UnitTestBase::waitForCondition(parametersReady, remaining(), u"parameters ready")) {
        failTest("Timeout waiting for parameters");
        return false;
    }
    return true;
}

std::pair<Vehicle*, MockLink*> MockVehicleFixture::connectAdditional(const Start& start)
{
    const QPointer<MockLink> link = start();
    if (!link) {
        failTest("Failed to start the MockLink of an additional vehicle");
        return {};
    }
    _additionalLinks.append(link);

    const auto ready = [&link] {
        const Vehicle* const vehicle = vehicleOf(link);
        return vehicle && vehicle->isInitialConnectComplete();
    };
    if (!UnitTestBase::waitForCondition(ready, TestTimeout::longMs(), u"additional vehicle connected")) {
        failTest("Timeout waiting for an additional vehicle");
        return {};
    }
    return {vehicleOf(link), link};
}

void MockVehicleFixture::disconnectAdditional()
{
    const QList<QPointer<MockLink>> links = std::exchange(_additionalLinks, {});
    for (const QPointer<MockLink>& link : links) {
        if (!link) {
            continue;
        }
        const int id = static_cast<int>(link->vehicleId());
        link->disconnect();
        if (!waitUntilGone([id] { return !MultiVehicleManager::instance()->getVehicleById(id); })) {
            failTest("Timeout waiting for an additional vehicle to go");
        }
    }
}

void MockVehicleFixture::disconnect()
{
    disconnectAdditional();

    const MultiVehicleManager* const vehicles = MultiVehicleManager::instance();
    if (const QPointer<MockLink> link = std::exchange(_link, {})) {
        link->disconnect();
    } else if (!vehicles->activeVehicle()) {
        return;
    }
    // A test that closed the link itself can leave a vehicle that is still on its way out
    const bool gone = waitUntilGone([vehicles] { return !vehicles->activeVehicle(); });

    // Let the vehicle and its link finish going before the next test
    UnitTestBase::settleEventLoopForCleanup();
    if (!gone) {
        failTest("Timeout waiting for vehicle disconnection");
    }
}

ParameterSnapshot::ParameterSnapshot(const QList<Fact*>& facts)
{
    _values.reserve(facts.size());
    for (Fact* const fact : facts) {
        _values.emplaceBack(fact, fact->rawValue());
    }
}

bool ParameterSnapshot::restore(const QList<Fact*>& facts) const
{
    if (facts.size() != _values.size()) {
        return false;
    }
    const QSet<Fact*> live(facts.cbegin(), facts.cend());
    for (const auto& entry : _values) {
        if (!entry.first || !live.contains(entry.first)) {
            return false;
        }
    }
    // A change signal from one Fact can destroy another.
    for (const auto& [fact, value] : _values) {
        if (!fact) {
            return false;
        }
        if (fact->rawValue() != value) {
            fact->containerSetRawValue(value);
        }
    }
    return true;
}
