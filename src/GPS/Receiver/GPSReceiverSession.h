#pragma once

#include <memory>
#include <optional>
#include <utility>

#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include "GPSObservation.h"
#include "GPSReceiverConfig.h"
#include "GPSReceiverConnector.h"
#include "GPSReceiverDescriptor.h"
#include "GPSReceiverReports.h"
#include "GPSReceiverWorker.h"
#include "PositionManager.h"
#include "RTCMStreamContent.h"

class GPSCorrectionManager;
class GPSCorrectionSourceHandle;
struct GPSReceiverDiagnostics;
class GPSSourceHealth;
class RuntimeScheduler;

/// A receiver session's base-station mode and the antenna position it reports.
struct GPSBaseStationState
{
    /// Base mode of a configured base; empty for a passive receiver.
    std::optional<BaseModeDefinition::Mode> mode;
    /// Antenna position and its accuracy in meters once known; the receiver then reports only a time fix.
    std::optional<std::pair<GPSEllipsoidPosition, double>> position;
    /// The geoid's height above the ellipsoid at the antenna. Kept once known, so rounding cannot move the base.
    std::optional<double> geoidSeparationMeters;
    /// An independent measurement belongs to the connection that configured this site.
    std::optional<GPSFixedBaseCheck> fixedCheck;
    /// Assumed accuracy of a survey-in result that reports none.
    std::optional<double> surveyAccuracyLimitMeters;

    /// A surveying base adopts a valid, located result and otherwise has no position.
    void applySurvey(const GPSSurveyReport& report);
};

/// Builds the receiver request for one connection: a passive receiver gets no base settings, and compact
/// observations apply only where the family supports them. @a error, when given, receives the translated diagnostic,
/// which is empty when the receiver supports the request; the request is returned either way.
[[nodiscard]] GPSReceiverConfig gpsReceiverConfigFor(const GPSBaseStationConfig& base, GPSType type, uint32_t baudRate, bool allowPersistentChanges, QString* error);

/// The state a session starts from; a fixed base knows its position before the receiver reports.
[[nodiscard]] GPSBaseStationState gpsBaseStationStateFor(GPSType type, const GPSReceiverConfig& config);

/// One receiver connection of GPSReceiver: its worker, correction and position registrations, and identity.
/// Worker signals are queued to the session and relayed only until it is retired. retire() disconnects them, but
/// Qt still delivers calls it had already queued, so a retired session drops those itself.
class GPSReceiverSession : public QObject
{
    Q_OBJECT

public:
    struct Connection
    {
        GPSType type = GPSType::ublox;
        RTKSettings::ReceiverRole role = RTKSettings::ConfiguredBase;
        /// The receiver's RTCM output is a correction source.
        bool forwardsCorrections = true;
        /// The receiver is sent the corrections selected for vehicles; only a passive one takes them.
        bool receivesCorrections = false;
        GPSReceiverConfig config{};
        /// Serial device whose removal ends the session; empty for network receivers.
        QString serialDevice;
        /// Serial device or network address shown to the user.
        QString endpoint;
        /// Transport and address used to open the link, independent of later settings edits.
        QString sourceInstance;
    };

    GPSReceiverSession(quint64 id, Connection connection, RuntimeScheduler* scheduler, QObject* parent);
    ~GPSReceiverSession() override;

    void markCorrectionsInterrupted();
    /// Forwards the receiver's RTCM as the local correction source, and sends it the selected corrections, as the
    /// connection asks.
    void registerCorrections(GPSCorrectionManager* manager);
    /// Whether the receiver's bytes are reported with dataReceived().
    void setReportsData(bool reportsData);
    /// Creates the worker, with a real worker for an empty @a factory, and starts it. False when none is created.
    bool start(const GPSReceiverWorkerFactory& factory, GPSReceiverWorker::TransportFactory transportFactory);
    /// Publishes @a producer as the position source of @a receiver. Registration observers may retire this session.
    void registerPosition(PositionManager* positionManager, GPSSourceHealth* producer, PositionManager::Receiver receiver = PositionManager::Receiver::Rtk);
    /// Disconnects and stops the worker and ends both registrations. The worker keeps its transport, and so any
    /// serial reservation, until it exits and deletes itself.
    void retire();

    bool hasWorker() const { return !_worker.isNull(); }

    /// The worker, which outlives the session once retired until its thread exits.
    QPointer<GPSReceiverWorker> worker() const { return _worker; }

    RTKSettings::ReceiverRole role() const { return _connection.role; }

    bool forwardsCorrections() const { return _connection.forwardsCorrections; }

    bool receivesCorrections() const { return _connection.receivesCorrections; }

    /// How long the receiver has been sent corrections without a long pause; zero when it is not being sent any.
    std::chrono::milliseconds correctionsSentFor() const;

    /// A configured base sends compact (MSM4) observations.
    bool compactObservations() const { return _connection.config.base.compactObservations; }

    /// The detected family's once an Automatic session detected it; a passive receiver's stays passive.
    GPSType family() const { return _connection.type == GPSType::automatic ? _detectedType.value_or(GPSType::automatic) : _connection.type; }

    int manufacturer() const { return gpsReceiverManufacturerForType(family()); }

    /// The family an Automatic session detected, or the protocol a passive receiver's output carries: the family
    /// whose native protocol it is, or GPSType::passive for standard NMEA. Empty until then and for a selected family.
    std::optional<GPSType> detectedType() const { return _detectedType; }

    std::optional<GPSFixedBaseCheck> fixedCheck() const { return _base.fixedCheck; }

    /// Separation of the active fixed antenna position and the receiver's own recent RTCM 1005/1006 report.
    std::optional<GPSFixedBaseOffset> rtcmOffset() const;
    /// Disabled observation systems still sent by this base, independent of the vehicle correction source.
    QStringList unexpectedConstellations() const;
    bool unexpectedMsmFormat() const;

    /// BaseModeDefinition::Mode of a configured base, or -1 for a passive receiver.
    int baseMode() const { return _base.mode ? static_cast<int>(*_base.mode) : -1; }

    /// Completion targets for the connected family. Zero means the receiver has no such target.
    GPSBaseStationConfig::SurveyIn surveyTargets() const;

    const QString& serialDevice() const { return _connection.serialDevice; }
    bool awaitingPassiveInput() const { return _awaitingPassiveInput; }
    bool detecting() const { return _detectionStartMs >= 0 && _configurationStartMs < 0 && _readyMs < 0; }
    bool configuring() const { return _configurationStartMs >= 0 && _readyMs < 0; }
    bool ready() const { return _readyMs >= 0; }
    void updateTimings(GPSReceiverDiagnostics& diagnostics) const;

    /// The name that must still resolve to the open port, even after the next connection's settings change.
    const QString& serialAlias() const { return _serialAlias; }
    void setSerialAlias(const QString& alias) { _serialAlias = alias; }

    const QString& endpoint() const { return _connection.endpoint; }

    const QString& sourceInstance() const { return _connection.sourceInstance; }

    const QString& identity() const { return _identity; }

    const QString& baudProgress() const { return _baudProgress; }

    /// A base with a known antenna position reports that position instead of its navigation solution.
    GPSObservation observation(const GPSPositionReport& report, quint64 receivedAtUs);

signals:
    void dataReceived(const QByteArray& data);
    void satelliteInfoUpdated(const GPSSatelliteReport& report);
    void positionUpdated(const GPSPositionReport& report);
    /// Survey progress of a configured base.
    void surveyInStatusUpdated(const GPSSurveyReport& report);
    void receiverReady(unsigned baud);
    void transportOpened();
    /// The first recognized frame on a fixed-rate passive serial connection.
    void passiveInputConfirmed();
    void baudProgressChanged();
    void rtcmPositionUpdated();
    /// The family an Automatic session detected, or the protocol a passive receiver's output carries.
    void receiverDetected(GPSType type);
    /// NoData for a silent base, or why a passive receiver has no position. None on recovery.
    void inputProblem(GPSInputProblem problem);
    /// GPSReceiverWorker::positionSetupFinished().
    void positionSetupFinished(const QString& error);
    /// The worker failed or exited; the owner ends the session.
    void ended(GPSConnectionError error, const QString& detail);

private:
    void _onSurvey(const GPSSurveyReport& report);
    void _onTransportOpened();
    void _onReady(const QString& identity, unsigned baud);
    void _onBaudProbe(unsigned baud, unsigned index, unsigned count, GPSType family);
    void _onDetected(GPSType type);
    void _confirmPassiveInput();
    void _forwardCorrection(const QByteArray& data, qint64 receivedAtMs);

    const quint64 _sessionId;
    const Connection _connection;
    RuntimeScheduler* const _scheduler;
    RTCMStreamContent _rtcmOutput;
    qint64 _lastFrameMs = 0;
    GPSFixedBaseOffset _stationOffset;
    GPSBaseStationState _base;
    QPointer<GPSReceiverWorker> _worker;
    /// The receiver's registration as the local correction source.
    std::unique_ptr<GPSCorrectionSourceHandle> _correction;
    std::unique_ptr<GPSPositionSourceHandle> _position;
    /// When the current run of corrections to the receiver started, and its latest one.
    qint64 _sendingSinceMs = 0;
    std::optional<qint64> _lastSentMs;
    QString _serialAlias;
    QString _identity;
    QString _baudProgress;
    std::optional<GPSType> _detectedType;
    qint64 _detectionStartMs = -1;
    qint64 _configurationStartMs = -1;
    qint64 _readyMs = -1;
    qint64 _firstFixMs = -1;
    bool _awaitingPassiveInput = false;
    bool _reportsData = false;
    bool _retired = false;
};
