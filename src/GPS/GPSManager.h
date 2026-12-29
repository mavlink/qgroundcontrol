#pragma once

#include <QtCore/QObject>
#include <QtQmlIntegration/qqmlintegration.h>

class GPSCorrectionManager;
class GPSReceiver;
class GPSReceiverBluetooth;
class NTRIPManager;
class NTRIPVehicleGgaSource;
class PositionManager;
class RuntimeScheduler;
class SerialPortManager;

/// Owns the GPS services and wires them to settings and vehicles. Terms used across src/GPS:
/// - service (manager): an application-side owner of one concern: GPSReceiver, NTRIPManager,
///   GPSCorrectionManager and PositionManager, all on one RuntimeScheduler.
/// - source: an input of corrections (NTRIP, UDP, the local receiver) or of positions (receiver, device, vehicle).
/// - receiver / position receiver: the GPSReceiver of the GNSS Receiver settings, which may be an RTK base station
///   and is the local receiver of the corrections and of NTRIP's GGA, and a second GPSReceiver that is never
///   configured, forwards no corrections, though it may be sent them, and only provides the ground station position. While the position receiver
///   is in use, it alone is PositionManager's receiver source.
/// - session: one connection's lifetime: GPSReceiverSession for a receiver, NTRIPHttpSession for a caster.
/// - worker: GPSReceiverWorker, the thread that runs one receiver session's I/O; everything else is on the main thread.
/// - driver / protocol / plan: the receiver wire layer: GPSDriver runs a family's protocol class, which sends the
///   commands of its plan.
class GPSManager : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Owned by QGroundControl")
    Q_MOC_INCLUDE("GPSCorrectionManager.h")
    Q_MOC_INCLUDE("GPSReceiver.h")
    Q_MOC_INCLUDE("NTRIPManager.h")
    Q_MOC_INCLUDE("PositionManager.h")

    // clang-format off
    Q_PROPERTY(GPSCorrectionManager* corrections      READ corrections      CONSTANT FINAL)
    Q_PROPERTY(GPSReceiver*          receiver         READ receiver         CONSTANT FINAL)
    Q_PROPERTY(GPSReceiver*          positionReceiver READ positionReceiver CONSTANT FINAL)
    Q_PROPERTY(NTRIPManager*         ntrip            READ ntrip            CONSTANT FINAL)
    Q_PROPERTY(PositionManager*      positionManager  READ positionManager  CONSTANT FINAL)

    Q_PROPERTY(bool baseStartFailed READ baseStartFailed NOTIFY baseStartFailedChanged FINAL)
    // clang-format on

    friend class GPSManagerTest;

public:
    /// @a scheduler runs the timers of every GPS service; the manager creates one when none is given. @a serialPorts
    /// lists and claims the serial devices of both receivers; they are the application's when none is given.
    GPSManager(QObject* parent = nullptr, RuntimeScheduler* scheduler = nullptr, SerialPortManager* serialPorts = nullptr);
    ~GPSManager();

    static GPSManager* instance();

    /// Initializes the ground-station position manager first, then the GPS services that consume it, and starts
    /// polling the connections of both receivers.
    void init();
    /// Stops the GPS services, then the position manager.
    void shutdown();

    GPSReceiver* receiver() const { return _receiver; }

    GPSReceiver* positionReceiver() const { return _positionReceiver; }

    GPSCorrectionManager* corrections() const { return _corrections; }

    NTRIPManager* ntrip() const { return _ntripManager; }

    PositionManager* positionManager() const { return _positionManager; }

    /// Stores the receiver's current position and accuracy as the fixed base position for a later connection and optionally as a named site.
    /// Returns false if there is no completed position, a save is in progress or the settings did not retain the values.
    Q_INVOKABLE bool saveCurrentBasePosition(const QString& siteName = {});
    /// Sets up the connected receiver as a base at the saved site, which becomes the fixed base position. False,
    /// changing nothing, without that site or over UDP, which cannot configure a receiver.
    Q_INVOKABLE bool startBaseAtSite(const QString& siteName);

    /// startBaseAtSite() made a passive receiver a base, which it has not become, and nothing is connected.
    bool baseStartFailed() const { return _baseStartFailed; }

    /// Connects the receiver as passive again. The fixed base position stays.
    Q_INVOKABLE void returnToPassive();

signals:
    void baseStartFailedChanged();

private:
    /// Supplies NTRIP's GGA positions from the active vehicle, the local receiver and the ground station. The local
    /// receiver is receiver(), whichever receiver provides the ground station position: the position receiver's
    /// position reaches a caster as the ground station's. Must precede NTRIPManager::init().
    void _initGgaSources();
    void _updateBaseStart();
    void _updateNtripReceiver();

    RuntimeScheduler* const _scheduler;
    GPSCorrectionManager* const _corrections;
    PositionManager* const _positionManager;
    GPSReceiverBluetooth* const _bluetooth;
    GPSReceiver* const _positionReceiver;
    GPSReceiver* const _receiver;
    NTRIPManager* const _ntripManager;
    NTRIPVehicleGgaSource* const _vehicleGga;
    bool _initialized = false;
    bool _shutdown = false;
    bool _savingBasePosition = false;
    /// A passive receiver is being made a base; ends once it is one or another role is chosen.
    bool _startingBase = false;
    bool _baseStartFailed = false;
};
