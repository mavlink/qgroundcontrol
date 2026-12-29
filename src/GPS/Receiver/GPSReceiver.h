#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <optional>

#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtQmlIntegration/qqmlintegration.h>

#include "GPSObservation.h"
#include "GPSReceiverConnector.h"
#include "GPSReceiverDescriptor.h"
#include "GPSReceiverDiagnostics.h"
#include "GPSReceiverReports.h"
#include "GPSReceiverSerialPorts.h"
#include "ScheduledTask.h"

class GPSBluetoothDiscovery;
class GPSCorrectionManager;
class GPSReceiverBluetooth;
class GPSReceiverConnectionPolicy;
class GPSReceiverFactGroup;
class GPSReceiverMemory;
class GPSReceiverRecorder;
class GPSReceiverSession;
class GPSSiteAveraging;
class GPSSolutionHistory;
class GPSSourceHealth;
class PositionManager;
class RuntimeScheduler;
class SerialPortManager;

/// Services a GPSReceiver uses, which must outlive it.
struct GPSReceiverDependencies
{
    /// Receives a forwarding receiver's RTCM output as the local correction source, and supplies the corrections sent to
    /// a passive receiver.
    GPSCorrectionManager* corrections = nullptr;
    /// Ready receivers publish their solution here.
    PositionManager* positions = nullptr;
    /// This receiver only supplies the operator's position and never configures a base.
    bool positionOnly = false;
    /// The serial devices a receiver may connect or discover, and their claims; without it none is available. A
    /// session holds its claim until its worker has stopped, and ends unplugged when a scan no longer lists its device.
    SerialPortManager* serialPorts = nullptr;
    GPSReceiverBluetooth* bluetooth = nullptr;
};

/// Runs the local GPS receiver session and publishes its status Facts, corrections, and position.
/// Public methods and report handlers update state first and emit each changed signal once at their end. The status
/// Facts notify QML of survey changes with each report and other telemetry at most once a second.
/// Observers may stop or replace the receiver from a signal, and delete it only with deleteLater().
class GPSReceiver : public QObject, private GPSReceiverConnector
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Managed by GPSManager")
    Q_MOC_INCLUDE("GPSBluetoothDiscovery.h")
    Q_MOC_INCLUDE("GPSReceiverFactGroup.h")
    Q_MOC_INCLUDE("GPSReceiverRecorder.h")
    Q_MOC_INCLUDE("GPSSiteAveraging.h")
    Q_MOC_INCLUDE("GPSSolutionHistory.h")

    // clang-format off
    Q_PROPERTY(GPSReceiverFactGroup* facts           READ facts           CONSTANT FINAL)
    Q_PROPERTY(GPSSiteAveraging*     siteAveraging   READ siteAveraging   CONSTANT FINAL)
    Q_PROPERTY(GPSReceiverRecorder*  recorder        READ recorder        CONSTANT FINAL)
    Q_PROPERTY(GPSSolutionHistory*   solutionHistory READ solutionHistory CONSTANT FINAL)
    Q_PROPERTY(QList<int>            serialBaudRates READ serialBaudRates CONSTANT FINAL)
    Q_PROPERTY(bool                  bluetoothSupported READ bluetoothSupported CONSTANT FINAL)
    Q_PROPERTY(bool                  serialSupported READ serialSupported CONSTANT FINAL)

    Q_PROPERTY(QList<GPSSerialPortEntry>   serialPortEntries        READ serialPortEntries                                          NOTIFY serialPortEntriesChanged        FINAL)
    Q_PROPERTY(bool                        hasReceiver              READ hasReceiver                                                NOTIFY receiverChanged                 FINAL)
    Q_PROPERTY(bool                        canDisconnect            READ canDisconnect                                              NOTIFY receiverChanged                 FINAL)
    Q_PROPERTY(QString                     errorMessage             READ errorMessage                                               NOTIFY errorMessageChanged             FINAL)
    Q_PROPERTY(int                         activeBaseMode           READ activeBaseMode                                             NOTIFY receiverChanged                 FINAL)
    Q_PROPERTY(QString                     activeEndpoint           READ activeEndpoint                                             NOTIFY receiverChanged                 FINAL)
    Q_PROPERTY(QString                     receiverIdentity         READ receiverIdentity                                           NOTIFY receiverChanged                 FINAL)
    Q_PROPERTY(QString                     detectedReceiver         READ detectedReceiver                                           NOTIFY receiverChanged                 FINAL)
    Q_PROPERTY(bool                        reconnecting             READ reconnecting                                               NOTIFY receiverChanged                 FINAL)
    Q_PROPERTY(GPSReceiverDiagnostics      diagnostics              READ diagnostics                                                NOTIFY diagnosticsChanged              FINAL)
    Q_PROPERTY(GPSReceiverPresentation     activePresentation       READ activePresentation                                         NOTIFY receiverChanged                 FINAL)
    Q_PROPERTY(RTKSettings::ReceiverRole   activeRole               READ activeRole                                                 NOTIFY receiverChanged                 FINAL)
    /// The active receiver's RTCM output is a correction source.
    Q_PROPERTY(bool                        forwardingCorrections    READ forwardingCorrections                                      NOTIFY receiverChanged                 FINAL)
    Q_PROPERTY(bool                        surveyDecisionRequired  READ surveyDecisionRequired                                    NOTIFY receiverChanged                 FINAL)
    Q_PROPERTY(bool                        surveyIdentityUnverified READ surveyIdentityUnverified                                  NOTIFY receiverChanged                 FINAL)
    /// The one-use permission to write receiver flash, for the configuration currently selected.
    Q_PROPERTY(bool                        persistentChangesAllowed READ persistentChangesAllowed WRITE setPersistentChangesAllowed NOTIFY persistentChangesAllowedChanged FINAL)
    Q_PROPERTY(RTKSettings::ConnectionType effectiveConnectionType  READ effectiveConnectionType                                    NOTIFY configurationChanged            FINAL)
    Q_PROPERTY(bool                        connectionSupported      READ connectionSupported                                        NOTIFY configurationChanged            FINAL)
    /// Short state for compact views: a configured base's survey state, otherwise the fix type.
    Q_PROPERTY(QString                     summaryLabel             READ summaryLabel                                               NOTIFY summaryLabelChanged             FINAL)
    /// What the receiver is doing, as a sentence; empty when no receiver is connected or being connected.
    Q_PROPERTY(QString                     statusText               READ statusText                                                 NOTIFY statusTextChanged               FINAL)
    Q_PROPERTY(bool                        surveyOverdue            READ surveyOverdue                                              NOTIFY statusTextChanged               FINAL)
    Q_PROPERTY(bool                        fixedBaseMismatch        READ fixedBaseMismatch                                          NOTIFY receiverChanged                 FINAL)
    Q_PROPERTY(QString                     correctionOutputWarning  READ correctionOutputWarning                                    NOTIFY receiverChanged                 FINAL)
    /// How old the corrections in the receiver's solution are; empty when it does not report that.
    Q_PROPERTY(QString                     correctionAge            READ correctionAge                                              NOTIFY correctionUseChanged            FINAL)
    /// Set while the receiver is sent corrections but reports a position without them.
    Q_PROPERTY(QString                     correctionUseWarning     READ correctionUseWarning                                       NOTIFY correctionUseChanged            FINAL)
    /// Whether setUpPosition() may help: the passive receiver reports no position, or one it holds as a base.
    Q_PROPERTY(bool                        canSetUpPosition         READ canSetUpPosition                                           NOTIFY receiverChanged                 FINAL)
    Q_PROPERTY(QString                     satellitesText           READ satellitesText                                             NOTIFY satellitesTextChanged           FINAL)
    /// The configured receiver supports the selected base mode; a passive receiver has none to support.
    Q_PROPERTY(bool                        baseModeSupported        READ baseModeSupported                                          NOTIFY configurationChanged            FINAL)
    /// Connect may start the configured receiver: a selected receiver type, base mode and connection it supports.
    Q_PROPERTY(bool                        canConnect               READ canConnect                                                 NOTIFY configurationChanged            FINAL)
    // clang-format on

    friend class GPSReceiverTest;
    friend class GPSSettingsBindingsTest;
    friend class GPSReceiverConnectionPolicyTest;

public:
    using Configuration = GPSReceiverConfiguration;
    using WorkerFactory = GPSReceiverWorkerFactory;

    /// How often connection polling ticks the receiver.
    static constexpr std::chrono::seconds POLL_INTERVAL{1};
    /// How long the warning about output the receiver dropped stays after the last report of it.
    static constexpr std::chrono::seconds OUTPUT_OVERFLOW_WARNING_DURATION{30};
    /// How long a receiver gets to use the corrections it is sent, and how old the ones it uses may be.
    static constexpr std::chrono::seconds CORRECTION_USE_TIMEOUT{30};
    /// How long shutdown() waits for the workers of retired sessions.
    static constexpr std::chrono::seconds SHUTDOWN_TIMEOUT{2};

    using Dependencies = GPSReceiverDependencies;

    explicit GPSReceiver(QObject* parent = nullptr, RuntimeScheduler* scheduler = nullptr, const Dependencies& dependencies = {});
    ~GPSReceiver();

    void setConfiguration(const Configuration& configuration);
    /// Prevent the two receivers from opening the same device or network endpoint.
    void setOtherReceiver(GPSReceiver* receiver) { _otherReceiver = receiver; }
    /// Inject before connecting; an empty factory restores the real worker.
    void setWorkerFactory(WorkerFactory factory);

    const Configuration& configuration() const { return _configuration; }

    /// The serial device picker's entries from the last scan. "value" is the name to save the port by: one that
    /// survives replugging where the port has one, else its system location. The port that the saved device names
    /// goes by the saved name instead, so that the picker finds its selection. "label" is the device's description
    /// and system location, marked when another QGroundControl connection, such as a vehicle link, holds the port.
    QList<GPSSerialPortEntry> serialPortEntries() const;

    /// The application's serial rates that a receiver accepts as an explicit rate; empty without serial links.
    static QList<int> serialBaudRates();

    /// Latest receiver solution that passes the consumer's gates; empty without a fresh fix.
    std::optional<GPSObservation> acceptedPositionObservation(GPSObservation::PositionUse use) const;
    /// Connects the configured receiver at the user's request, spending the persistent-change permission on this
    /// attempt. A serial device that QGroundControl may not open yet is asked for first. Lifecycle observers may
    /// stop or replace this receiver, and delete it only with deleteLater().
    Q_INVOKABLE bool connectReceiver();
    /// Run a pending automatic retry now, with the same safeguards as a scheduled retry.
    Q_INVOKABLE void retryNow();
    Q_INVOKABLE void clearConnectionHistory();
    /// Allowlisted support summary. Never includes endpoint, identity, coordinates or free-form errors.
    Q_INVOKABLE QString connectionReport() const;
    GPSReceiverDiagnostics diagnostics() const { return _notified.diagnostics; }
    bool surveyDecisionRequired() const { return !_surveyEndpoint.isEmpty(); }
    bool surveyIdentityUnverified() const;
    Q_INVOKABLE bool continueSurvey() { return _connectConfigured(GPSSurveyAction::Continue); }
    Q_INVOKABLE bool replaceSurvey() { return _connectConfigured(GPSSurveyAction::Replace); }
    /// Disconnects and pauses automatic connection until the user connects again.
    Q_INVOKABLE void disconnectReceiver();
    /// Disconnects, then connects as configured by then, once the old worker has released its port. Connecting or
    /// disconnecting before that cancels it.
    void restart() { _restart(false); }
    /// Reconnects the passive receiver and makes it, if it is a u-blox one, report its own position until it is turned
    /// off. A base stops being one and loses its survey, so ask the user first. False when canSetUpPosition() is.
    Q_INVOKABLE bool setUpPosition();
    /// Runs tick() every POLL_INTERVAL until shutdown(), skipping ticks while @a suspended returns true.
    void startConnectionPolling(std::function<bool()> suspended = {});
    /// One step of automatic connection: connections due, reconnections, and USB discovery.
    void tick();
    /// Stops polling and disconnects, then waits up to SHUTDOWN_TIMEOUT for the workers of retired sessions, which
    /// otherwise finish on their own once the event loop delivers their exit. Connections are refused during shutdown.
    void shutdown();

    /// The receiver's reported state; with no receiver, every Fact is at its metadata default.
    GPSReceiverFactGroup* facts() const { return _facts; }

    GPSSiteAveraging* siteAveraging() const { return _siteAveraging; }

    GPSReceiverRecorder* recorder() const { return _recorder; }

    GPSSolutionHistory* solutionHistory() const { return _solutionHistory; }

    bool hasReceiver() const override;
    /// Disconnect also cancels a pending restart, and pending retries for saved and automatically discovered receivers.
    bool canDisconnect() const;

    bool bluetoothSupported() const;
    /// The device discovery that both receivers share; null where Bluetooth is not supported.
    Q_INVOKABLE GPSBluetoothDiscovery* bluetoothDiscovery();

    bool serialSupported() const;

    /// The connection or input problem, else a recent report that the receiver dropped output.
    QString errorMessage() const;

    int activeBaseMode() const;

    /// Device or network endpoint of the active receiver.
    QString activeEndpoint() const;

    QString receiverIdentity() const;

    /// Name of the family an Automatic connection detected, such as "Septentrio", or of the protocol a passive
    /// receiver's output carries, such as "u-blox (UBX)" or "NMEA"; empty until detected.
    QString detectedReceiver() const;

    /// How many satellites it uses and receives; empty when it reports neither.
    QString satellitesText() const;

    QString summaryLabel() const;

    QString statusText() const;

    /// The active survey still exceeds its position accuracy limit after the minimum duration and grace period.
    bool surveyOverdue() const;
    bool fixedBaseMismatch() const;
    QString correctionOutputWarning() const;
    QString correctionAge() const;
    QString correctionUseWarning() const;

    /// The saved receiver is being connected automatically, at startup or after its connection was lost.
    bool reconnecting() const;

    /// Editable settings for a role; configured bases also depend on the manufacturer.
    Q_INVOKABLE GPSReceiverPresentation capabilitiesFor(int role, int manufacturer) const;

    /// Presentation capabilities of the connected receiver family.
    GPSReceiverPresentation activePresentation() const;

    RTKSettings::ReceiverRole activeRole() const;

    bool forwardingCorrections() const;
    /// The connected receiver is sent the corrections selected for vehicles.
    bool takesCorrections() const;

    bool canSetUpPosition() const;

    bool persistentChangesAllowed() const { return _persistentChangesAllowed; }

    /// Granting permission only lasts until the configuration changes, a session starts or ends, or it is used.
    void setPersistentChangesAllowed(bool allowed);

    RTKSettings::ConnectionType effectiveConnectionType() const { return _configuration.effectiveConnectionType(); }

    /// UDP only receives, so a receiver QGroundControl configures needs serial, TCP or Bluetooth.
    bool connectionSupported() const;

    bool baseModeSupported() const;

    bool canConnect() const;

signals:
    void receiverChanged();
    void diagnosticsChanged();
    void errorMessageChanged();
    void configurationChanged();
    void persistentChangesAllowedChanged();
    void serialPortEntriesChanged();
    /// The receiver connected on the saved serial device, whose port has @a device as the name to save it by. The
    /// settings store it, so that the receiver is found again once it has been replugged.
    void serialDeviceRenamed(const QString& device);
    void summaryLabelChanged();
    void statusTextChanged();
    void correctionUseChanged();
    void satellitesTextChanged();

private slots:
    void _onSatelliteInfoUpdated(const GPSSatelliteReport& msg);
    void _onPositionUpdated(const GPSPositionReport& report);
    void _onGPSConnect();
    void _onReceiverDetected();
    void _onInputProblem(GPSInputProblem problem);
    void _onGPSSurveyReport(const GPSSurveyReport& status);

private:
    /// The values behind receiverChanged.
    struct ReceiverState
    {
        bool hasReceiver = false;
        bool canDisconnect = false;
        int baseMode = -1;
        QString endpoint;
        QString identity;
        QString detected;
        bool reconnecting = false;
        bool surveyDecisionRequired = false;
        bool surveyIdentityUnverified = false;
        GPSReceiverPresentation presentation;
        RTKSettings::ReceiverRole role = RTKSettings::ConfiguredBase;
        bool forwardingCorrections = false;
        bool fixedBaseMismatch = false;
        bool takesCorrections = false;
        bool canSetUpPosition = false;
        QString correctionOutputWarning;
        bool operator==(const ReceiverState&) const = default;
    };

    /// The values last notified, each recorded before its signal so a nested change never repeats an older one.
    struct Notified
    {
        quint64 configurationRevision = 0;
        bool persistentChangesAllowed = false;
        QString errorMessage;
        ReceiverState receiver;
        GPSReceiverDiagnostics diagnostics;
        QString statusText;
        QString summaryLabel;
        QString correctionAge;
        QString correctionUseWarning;
    };

    int _activeManufacturer() const;
    bool _otherReceiverUses(const QString& serialDevice, const QString& sourceInstance = {}) const;

    void setConnectionError(const QString& message) override { _setError(message); }

    void endConnection(bool clearError) override;
    bool bluetoothReady() const override;
    bool connectBluetooth(GPSType type, GPSReceiverConnectionOptions options) override;
    bool connectTcp(const QString& host, quint16 port, GPSType type, GPSReceiverConnectionOptions options) override;
    bool connectUdp(quint16 port, GPSType type) override;
    bool connectSerial(const QString& device, GPSType type, uint32_t baudRate, GPSReceiverConnectionOptions options, GPSSerialClaim claim) override;
    bool serialPortAvailable(const QString& device) const override;
    QString serialPortLabel(const QString& device) const override;
    bool serialPortAllowed(const QString& device) const override;
    QStringList rtkReceiverPorts(const QString& pending = {}) const override;
    GPSSerialClaim claimSerialPort(const QString& device) override;
    /// Ends a serial session whose device the scan no longer lists, then updates the picker entries and the name
    /// that the device is saved by.
    void _onSerialPortsEnumerated(const QStringList& devices);
    void _updateSerialPortEntries();
    /// Asks the settings to save the port by its persistent name, if the receiver is connected on the saved device
    /// and that names the port by another.
    void _usePersistentSerialDevice();
    void _scanSerialPorts();
    void _pauseForSharedUsbLink();

    /// What is remembered about a serial device, by its USB identity or persistent name, or about the @a sourceInstance.
    GPSReceiverMemory _memory(bool passive, const QString& sourceInstance, const QString& serialDevice) const;
    bool _connectConfigured(GPSSurveyAction action, bool setUpPosition = false);
    void _restart(bool setUpPosition);
    /// Connects for a pending restart once every ended session has released its connection.
    void _connectOnceReleased(bool setUpPosition);
    /// The session's configuration; empty when it is rejected, with the reason as the error.
    [[nodiscard]] std::optional<GPSReceiverConfig> _validatedConfig(GPSType type, const QString& sourceInstance, uint32_t baudRate, GPSReceiverConnectionOptions options,
                                                                    const QString& endpoint, const QString& serialDevice = {});
    /// Calls @a createFactory, which may reserve a device, only for a configuration it accepts. An empty factory ends
    /// the attempt, with the error its creator set.
    bool _connectReceiver(GPSType type, const std::function<GPSReceiverWorker::TransportFactory()>& createFactory, const QString& sourceInstance, uint32_t baudRate,
                          GPSReceiverConnectionOptions options, const QString& endpoint, const QString& serialAlias = {});
    void _endSession(GPSConnectionError error, const QString& detail, bool portRemoved);
    /// The retired session is deleted later, so it may be retired from inside its own signals.
    void _retireSession();
    /// Waits for the workers of retired sessions and deletes those that have exited.
    void _joinRetiredWorkers();

    void _setError(const QString& message = {}) { _errorMessage = message; }

    /// Shows the output-overflow warning for a report the receiver has not had before.
    void _updateOutputOverflow(uint64_t receiptUs);
    void _updateCorrectionUse(const GPSNavigationValues& navigation);
    void _setPersistentChangesAllowed(bool allowed);
    void _resetStatus();
    void _clearOutputOverflowWarning();
    bool _correctionsWithheld() const;
    /// @a fixType is the one the receiver reported; the observation of a forwarding base does not say that it is held.
    void _addToSolutionHistory(const GPSNavigationValues& navigation, const GPSObservation& observation);
    /// Clears the receiver's fix, satellites, and integrity once it stops reporting position.
    void _clearStaleSolution();
    ReceiverState _receiverState() const;
    /// Emits each signal whose value changed since it was last notified.
    void _emitChanges();

    Configuration _configuration;
    GPSReceiverSession* _session = nullptr;
    /// Workers of retired sessions whose workers may still be running.
    QList<QPointer<GPSReceiverWorker>> _retiredWorkers;
    const QPointer<GPSCorrectionManager> _correctionManager;
    const QPointer<PositionManager> _positionManager;
    const bool _positionOnly;
    GPSReceiverBluetooth* const _bluetooth;
    QPointer<GPSReceiver> _otherReceiver;
    RuntimeScheduler* const _scheduler;
    GPSSourceHealth* const _positionHealth;
    ScheduledTask _outputOverflowTask;
    ScheduledTask _pollTask;
    GPSReceiverSerialPorts* const _serial;
    quint64 _sessionCount = 0;
    QString _diagnosticKey;
    GPSReceiverHistory _history;
    QString _errorMessage;
    /// Why this session could not set the receiver up to report its position.
    QString _positionSetupError;
    GPSInputProblem _inputProblem = GPSInputProblem::None;
    QString _outputOverflowWarning;
    uint64_t _outputOverflowUs = 0;
    std::optional<GPSCorrectionAge> _correctionAge;
    /// Since when the receiver has reported a position without recent corrections.
    std::optional<qint64> _uncorrectedSinceMs;
    std::unique_ptr<GPSReceiverConnectionPolicy> _connection;
    GPSReceiverFactGroup* _facts = nullptr;
    GPSSiteAveraging* const _siteAveraging;
    GPSReceiverRecorder* const _recorder;
    GPSSolutionHistory* const _solutionHistory;
    WorkerFactory _workerFactory;
    quint64 _configurationRevision = 0;
    Notified _notified;
    bool _destroying = false;
    bool _restartPending = false;
    bool _shuttingDown = false;
    QString _surveyEndpoint;
    bool _persistentChangesAllowed = false;
    /// The device that was opened, retained while the operator reviews a survey.
    QString _surveyDeviceId;
};
