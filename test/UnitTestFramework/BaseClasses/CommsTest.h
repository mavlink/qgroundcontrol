#pragma once

#include <utility>

#include "MAVLinkMessageType.h"
#include "MockLink.h"
#include "UnitTest.h"

class LinkManager;
class Vehicle;

/// @file
/// @brief Base class for communication/link tests

/// Test fixture for communication and link management tests.
/// Does not automatically connect a vehicle - allows testing link
/// setup, configuration, and connection management.
///
/// Example usage:
/// @code
/// class MyCommsTest : public CommsTest
/// {
///     Q_OBJECT
/// private slots:
///     void _testLinkCreation() {
///         auto link = createMockLink();
///         QVERIFY(link);
///     }
/// };
/// @endcode
class CommsTest : public UnitTest
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(CommsTest)

public:
    explicit CommsTest(QObject* parent = nullptr);
    ~CommsTest() override = default;

    /// Returns the link manager
    LinkManager* linkManager() const;

protected slots:
    void init() override;
    void cleanup() override;

protected:
    /// A nonzero system ID adds a link to the specified vehicle instead of allocating a new ID.
    SharedLinkInterfacePtr createMockLink(const QString& name = "TestLink", bool highLatency = false, quint32 systemId = 0);

    /// Creates a MockLink and waits for vehicle connection
    Vehicle* createMockLinkAndWaitForVehicle(const QString& name = "TestLink", MAV_AUTOPILOT autopilot = MAV_AUTOPILOT_PX4);

    /// Connects another vehicle without waiting for the active vehicle to change. Both pointers are borrowed.
    std::pair<Vehicle*, MockLink*> createAdditionalMockVehicle(const QString& name);

    /// Disconnects all links
    void disconnectAllLinks();

    /// Waits for a vehicle to connect
    Vehicle* waitForVehicleConnect(int timeoutMs = 0);

    /// Waits for all vehicles to disconnect
    bool waitForAllVehiclesDisconnect(int timeoutMs = 0);

private:
    QList<SharedLinkInterfacePtr> _createdLinks;
};
