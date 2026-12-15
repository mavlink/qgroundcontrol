#pragma once

#include <chrono>

#include <QtCore/QRegularExpression>

#include "ManualScheduler.h"
#include "NTRIP/Support/MockNTRIPTransport.h"
#include "QGCNetworkAvailabilityMonitor.h"
#include "UnitTest.h"

namespace GPSTest {

/// An NTRIP manager whose caster connections are scripted; reconnect timers fire only when a test advances them.
struct ScriptedNTRIP
{
    ScriptedNTRIP() { manager.setConfiguration(mockCasterConfiguration()); }

    /// The transport the next connection attempt opens.
    MockNTRIPTransport* nextTransport(bool autoConnect = false) { return injectMockTransport(manager, autoConnect); }

    ManualScheduler scheduler;
    NTRIPManager manager{nullptr, &scheduler};
};

inline constexpr std::chrono::milliseconds SETTINGS_DEBOUNCE{250};

inline void initialize(NTRIPManager& manager, const NTRIPManager::Configuration& configuration = mockCasterConfiguration())
{
    manager.setConfiguration(configuration);
    manager.init();
}

/// The casters a manager's connection attempts go to, in order, each attempt a mock transport.
class NTRIPAttempts
{
public:
    explicit NTRIPAttempts(NTRIPManager& manager, bool autoConnect = false)
    {
        manager.setTransportFactory([this, autoConnect](const NTRIPManager::Configuration& configuration, QObject* parent) {
            connections.append(configuration.connection);
            hosts.append(configuration.connection.host);
            latest = new MockNTRIPTransport(parent);
            latest->autoConnect = autoConnect;
            return latest;
        });
    }

    QList<NTRIPConnectionConfig> connections;
    QStringList hosts;
    QPointer<MockNTRIPTransport> latest;
};

inline const QString kBackupHost = QStringLiteral("backup.example.com");

/// A saved caster at @a host, which differs from mockCasterConfiguration()'s.
inline NTRIPManager::SavedCaster savedCaster(const QString& name, const QString& host = kBackupHost)
{
    NTRIPManager::SavedCaster caster;
    caster.name = name;
    caster.connection = mockCasterConfiguration().connection;
    caster.connection.host = host;
    return caster;
}

/// mockCasterConfiguration() with @a casters saved and failover on.
inline NTRIPManager::Configuration failoverConfiguration(const QList<NTRIPManager::SavedCaster>& casters)
{
    NTRIPManager::Configuration configuration = mockCasterConfiguration();
    configuration.failover = true;
    configuration.savedCasters = casters;
    return configuration;
}

inline const QString kWaitingForVehicle = QStringLiteral("Waiting for a vehicle");
inline constexpr std::chrono::seconds VEHICLE_HOLD{10};

/// mockCasterConfiguration() for a connection that runs only while a vehicle is connected.
inline NTRIPManager::Configuration vehicleGateConfiguration()
{
    NTRIPManager::Configuration configuration = mockCasterConfiguration();
    configuration.requireVehicle = true;
    return configuration;
}

class FakeNetworkMonitor : public QGCNetworkAvailabilityMonitor
{
public:
    explicit FakeNetworkMonitor(bool hasNetwork)
        : QGCNetworkAvailabilityMonitor(hasNetwork, nullptr)
    {}

    void setHasNetwork(bool hasNetwork) { _setAvailable(hasNetwork); }
};

class NTRIPTestBase : public UnitTest
{
    Q_OBJECT

protected:
    void _fail(MockNTRIPTransport* transport, const QString& detail, NTRIPError code = NTRIPError::SocketError, std::chrono::milliseconds retryAfter = {})
    {
        expectLogMessage("GPS.NTRIPManager", QtWarningMsg, QRegularExpression(QStringLiteral("NTRIP error:.*") + QRegularExpression::escape(detail)));
        transport->simulateError(code, detail, retryAfter);
        deliverQueuedCalls();
        verifyExpectedLogMessage();
    }

    /// Step past countdown updates, stopping at the actual retry within the ordinary backoff limit.
    static bool advanceToReconnect(const NTRIPManager& manager, ManualScheduler& scheduler)
    {
        using namespace std::chrono_literals;
        const auto deadline = std::chrono::microseconds(scheduler.nowUs()) + 30s;
        while (manager.connectionStatus() == NTRIPManager::ConnectionStatus::Reconnecting) {
            if (!scheduler.advanceToNext(deadline - std::chrono::microseconds(scheduler.nowUs()))) {
                return false;
            }
        }
        return true;
    }

    bool _failAttempts(const NTRIPManager& manager, ManualScheduler& scheduler, const NTRIPAttempts& attempts, int times)
    {
        for (int attempt = 0; attempt < times; ++attempt) {
            const qsizetype before = attempts.connections.size();
            if (!attempts.latest) {
                return false;
            }
            _fail(attempts.latest, QStringLiteral("unreachable"));
            if (manager.connectionStatus() != NTRIPManager::ConnectionStatus::Reconnecting || !advanceToReconnect(manager, scheduler) ||
                attempts.connections.size() != before + 1) {
                return false;
            }
        }
        return true;
    }
};

}  // namespace GPSTest
