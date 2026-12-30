#pragma once

#include <functional>
#include <utility>

#include <QtCore/QList>
#include <QtCore/QPointer>
#include <QtCore/QVariant>

class Fact;
class MockLink;
class Vehicle;

/// Connects MockLinks, waits for their vehicles and disconnects them again. The first vehicle is the test's own, the
/// active one; additional ones join it. A failure fails the running test and leaves the link to be disconnected, so
/// setup and teardown are the same whether or not a vehicle arrived.
class MockVehicleFixture
{
public:
    /// Calls one of the MockLink::start...() functions. It can also prepare the link, whose vehicle sends nothing until
    /// it returns to the event loop.
    using Start = std::function<MockLink*()>;

    /// What to wait for after starting a link
    enum class WaitFor
    {
        Vehicle,
        InitialConnect,
        Parameters,  ///< The initial connect and the parameters
    };

    MockVehicleFixture() = default;
    Q_DISABLE_COPY_MOVE(MockVehicleFixture)

    bool connect(const Start& start, WaitFor waitFor);

    /// Waits for more of the vehicle of connect()
    bool wait(WaitFor waitFor) const;

    /// Connects a vehicle beside the active one, and waits for its initial connect
    /// @return Null after failing the test
    std::pair<Vehicle*, MockLink*> connectAdditional(const Start& start);

    /// Disconnects every link, the additional ones first, and waits for the vehicles to go
    void disconnect();
    void disconnectAdditional();

    MockLink* link() const;
    /// Null until the vehicle of link() is connected
    Vehicle* vehicle() const;

private:
    QPointer<MockLink> _link;
    QList<QPointer<MockLink>> _additionalLinks;
};

/// Restores a shared vehicle only while its original parameter Facts are still installed.
class ParameterSnapshot
{
public:
    explicit ParameterSnapshot(const QList<Fact*>& facts);
    bool restore(const QList<Fact*>& facts) const;

private:
    QList<std::pair<QPointer<Fact>, QVariant>> _values;
};
