#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <optional>

#include <QtCore/QDeadlineTimer>
#include <QtCore/QList>
#include <QtCore/QMap>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QVarLengthArray>
#include <QtPositioning/QGeoCoordinate>
#include <QtQmlIntegration/qqmlintegration.h>

#include "DataRateTracker.h"
#include "GPSCorrectionLossAlert.h"
#include "GPSCorrectionSelector.h"
#include "RTCMCaster.h"
#include "RTCMMAVLink.h"
#include "RTCMMessageCount.h"
#include "RTCMStreamContent.h"
#include "RTCMUdpInput.h"
#include "ScheduledTask.h"
#include "UdpForwarder.h"

class GPSCorrectionManager;
class LinkConfiguration;
class RuntimeScheduler;
class Vehicle;

/// A begun correction source and the stream it delivers; destroying it ends the source.
class GPSCorrectionSourceHandle
{
public:
    ~GPSCorrectionSourceHandle();
    Q_DISABLE_COPY_MOVE(GPSCorrectionSourceHandle)

    /// Keep monitoring for loss when a failed connection releases the source for a retry.
    void markInterrupted() { _interrupted = true; }

    /// Offers one valid RTCM frame of the source's stream, received at @a receivedAtMs on the scheduler's clock. Fresh
    /// frames of the selected stream go to vehicles and UDP forwarding. A non-empty @a instance names the frame's
    /// stream instead, for a source that names streams per frame.
    void submit(const QByteArray& data, qint64 receivedAtMs, const QString& instance = {}) const;

private:
    friend class GPSCorrectionManager;
    GPSCorrectionSourceHandle(GPSCorrectionManager* manager, GPSCorrectionSettings::CorrectionSource source, const QString& instance);

    const QPointer<GPSCorrectionManager> _manager;
    const GPSCorrectionSettings::CorrectionSource _source;
    const QString _instance;
    bool _interrupted = false;
};

/// Station of the selected observations. Missing numeric fields use -1 since zero is valid for each.
struct RTCMStationStatus
{
    Q_GADGET
    QML_VALUE_TYPE(rtcmStationStatus)

    // clang-format off
    Q_PROPERTY(int    id                   MEMBER id                   FINAL)
    Q_PROPERTY(int    previousId           MEMBER previousId           FINAL)
    Q_PROPERTY(qint64 positionAgeSeconds   MEMBER positionAgeSeconds   FINAL)
    Q_PROPERTY(double antennaHeightMeters  MEMBER antennaHeightMeters  FINAL)
    Q_PROPERTY(double positionChangeMeters MEMBER positionChangeMeters FINAL)
    Q_PROPERTY(bool   nonPhysical          MEMBER nonPhysical          FINAL)
    // clang-format on

public:
    int id = -1;
    int previousId = -1;
    qint64 positionAgeSeconds = -1;
    double antennaHeightMeters = -1;
    double positionChangeMeters = -1;
    bool nonPhysical = false;

    bool operator==(const RTCMStationStatus&) const = default;
};

/// Owns the shared MAVLink sequence domain, the UDP correction input and output, and the NTRIP caster for all GPS
/// sources. The selected stream goes to vehicles over MAVLink, to UDP forwarding and to the caster's clients. Receipt times are on the scheduler's clock; producers
/// on worker threads stamp with the steady clock, which the application's QtRuntimeScheduler uses.
class GPSCorrectionManager : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by the GPS manager")

    // clang-format off
    Q_PROPERTY(State                   state                  READ state                  NOTIFY stateChanged                  FINAL)
    Q_PROPERTY(GPSCorrectionStream     selectedStream         READ selectedStream         NOTIFY stateChanged                  FINAL)
    Q_PROPERTY(quint64                 selectedBytesPerSecond READ selectedBytesPerSecond NOTIFY selectedBytesPerSecondChanged FINAL)
    Q_PROPERTY(QList<RTCMMessageCount> messageCounts          READ messageCounts          NOTIFY messageCountsChanged          FINAL)
    Q_PROPERTY(QString                 streamContent          READ streamContent          NOTIFY streamContentChanged          FINAL)
    Q_PROPERTY(QString                 streamWarning          READ streamWarning          NOTIFY streamContentChanged          FINAL)
    Q_PROPERTY(RTCMStationStatus       stationStatus          READ stationStatus          NOTIFY stationStatusChanged          FINAL)
    Q_PROPERTY(QGeoCoordinate          basePosition           READ basePosition           NOTIFY basePositionChanged           FINAL)
    Q_PROPERTY(quint64                 referenceRevision      READ referenceRevision      NOTIFY referenceChanged              FINAL)
    Q_PROPERTY(bool                    activeLinkShared       READ activeLinkShared       NOTIFY activeLinkSharedChanged       FINAL)
    Q_PROPERTY(bool                    activeLinkEligible     READ activeLinkEligible     NOTIFY activeLinkChanged             FINAL)
    Q_PROPERTY(bool                    activeLinkHighLatency  READ activeLinkHighLatency  NOTIFY activeLinkChanged             FINAL)
    Q_PROPERTY(bool                    noVehicleOutput        READ noVehicleOutput        NOTIFY noVehicleOutputChanged        FINAL)
    Q_PROPERTY(QString                 linkCapacityWarning    READ linkCapacityWarning    NOTIFY linkCapacityWarningChanged    FINAL)
    Q_PROPERTY(quint64                 completeFrames         READ completeFrames         NOTIFY vehicleFramesChanged          FINAL)
    Q_PROPERTY(quint64                 incompleteFrames       READ incompleteFrames       NOTIFY vehicleFramesChanged          FINAL)
    Q_PROPERTY(quint64                 vehicleBytesSubmitted  READ vehicleBytesSubmitted  NOTIFY vehicleBytesSubmittedChanged  FINAL)
    Q_PROPERTY(QString                 udpInputError          READ udpInputError          NOTIFY udpInputChanged               FINAL)
    Q_PROPERTY(QString                 udpOutputError         READ udpOutputError         NOTIFY udpOutputChanged              FINAL)
    Q_PROPERTY(bool                    casterListening        READ casterListening        NOTIFY casterChanged                 FINAL)
    Q_PROPERTY(int                     casterClientCount      READ casterClientCount      NOTIFY casterChanged                 FINAL)
    Q_PROPERTY(QString                 casterError            READ casterError            NOTIFY casterChanged                 FINAL)
    // clang-format on

    friend class GPSCorrectionSourceHandle;

public:
    /// Whether vehicles receive RTK corrections, across NTRIP, UDP input, and the local receiver.
    enum class State
    {
        /// No correction source is enabled.
        Inactive,
        /// A source is enabled, but no fresh stream is selected for vehicles.
        Waiting,
        /// A fresh stream is selected for vehicles.
        Fresh,
    };
    Q_ENUM(State)

    struct UdpInputConfiguration
    {
        bool enabled = false;
        quint16 port = 0;
        bool operator==(const UdpInputConfiguration&) const = default;
    };

    struct UdpOutputConfiguration
    {
        bool enabled = false;
        QString address{};
        quint16 port = 0;
        bool operator==(const UdpOutputConfiguration&) const = default;
    };

    struct CasterConfiguration
    {
        bool enabled = false;
        quint16 port = 0;
        QString password{};
        bool operator==(const CasterConfiguration&) const = default;
    };

    /// The correction settings as values; the application's settings binding supplies them.
    struct Configuration
    {
        /// The only source routed to vehicles, or HighestPriority to select automatically.
        GPSCorrectionSettings::CorrectionSource source = GPSCorrectionSettings::HighestPriority;
        /// The vehicles the selected stream is sent to; UDP forwarding does not depend on it.
        GPSCorrectionSettings::CorrectionVehicles vehicles = GPSCorrectionSettings::AllVehicles;
        /// Listens for RTCM on a UDP port as the Udp source. A port that cannot be bound is retried every second.
        UdpInputConfiguration udpInput;
        /// Forwards the selected stream to a UDP peer.
        UdpOutputConfiguration udpOutput;
        /// Serves the selected stream to NTRIP clients. A port that cannot be opened is retried every second.
        CasterConfiguration caster{};
        bool operator==(const Configuration&) const = default;
    };

    struct Alerts
    {
        std::function<void(const QString&)> showAlert;
        std::function<void(const QString&)> speak;
    };

    explicit GPSCorrectionManager(QObject* parent = nullptr, RuntimeScheduler* scheduler = nullptr, const Alerts& alerts = {});
    ~GPSCorrectionManager() override;

    void shutdown();

    /// The vehicle output, whose links tests replace with RTCMMAVLink::setOutputProvider().
    RTCMMAVLink* rtcmMavlink() { return &_rtcmMavlink; }

    /// Applies the parts that changed; ignored after shutdown().
    void setConfiguration(const Configuration& configuration);

    /// The only source routed to vehicles, or HighestPriority while one is selected automatically.
    GPSCorrectionSettings::CorrectionSource configuredSource() const { return _configuration ? _configuration->source : GPSCorrectionSettings::HighestPriority; }

    /// Begins @a source, which delivers the stream @a instance, until the returned handle is destroyed. A category
    /// has one source at a time, so a replacement opens after the previous handle is gone.
    [[nodiscard]] std::unique_ptr<GPSCorrectionSourceHandle> openSource(GPSCorrectionSettings::CorrectionSource source, const QString& instance);

    /// As last published with stateChanged().
    State state() const { return _state; }

    /// The fresh stream selected for vehicles, as last published with stateChanged(); a HighestPriority source when
    /// none is.
    GPSCorrectionStream selectedStream() const { return _selected; }

    /// Rate of the corrections sent from the selected stream.
    quint64 selectedBytesPerSecond() const { return _selectedBytesPerSecond; }

    /// Routed frames of the selected stream, grouped by RTCM message ID in ascending order.
    QList<RTCMMessageCount> messageCounts() const { return _messageCounts; }

    QString streamContent() const { return _streamContentText; }
    QString streamWarning() const { return _streamWarning; }

    RTCMStationStatus stationStatus() const { return _stationStatus; }

    /// Invalid without a recent antenna reference point. Altitude is WGS84 ellipsoid height.
    QGeoCoordinate basePosition() const { return _basePosition; }

    /// Revision published with the displayed base position.
    quint64 referenceRevision() const { return _referenceRevision; }

    /// Stamp incoming telemetry with the selected reference, which may have changed since the last UI refresh.
    Q_INVOKABLE quint64 currentReferenceRevision() const { return _streamContent.referenceRevision(); }

    bool activeLinkShared() const { return _activeLinkShared; }

    /// Corrections may go over the active vehicle's primary link.
    bool activeLinkEligible() const { return _activeLinkEligible; }

    /// The active vehicle's primary link is marked High Latency, so it gets no corrections.
    bool activeLinkHighLatency() const { return _activeLinkHighLatency; }

    bool noVehicleOutput() const { return _noVehicleOutput; }

    /// Names the slowest serial link when it cannot carry all corrections, so that some are left out; otherwise empty.
    QString linkCapacityWarning() const { return _linkCapacityWarning; }

    quint64 completeFrames() const { return _completeFrames; }
    quint64 incompleteFrames() const { return _incompleteFrames; }

    /// Bytes of the selected streams that vehicle links admitted, from every source since startup.
    quint64 vehicleBytesSubmitted() const { return _rtcmMavlink.totalBytesSubmitted(); }

    /// Why the enabled UDP input is not listening; empty while it listens or is disabled.
    QString udpInputError() const { return _udpInputError; }

    /// Why the enabled UDP output does not forward; empty while it forwards or is disabled.
    QString udpOutputError() const { return _udpOutputError; }

    bool casterListening() const { return _caster.isListening(); }

    int casterClientCount() const { return _caster.clientCount(); }

    /// Why the enabled caster is not listening; empty while it listens or is disabled.
    QString casterError() const { return _casterError; }

    Q_INVOKABLE static QString sourceName(int source);

signals:
    /// One frame of the selected stream, for receivers that take corrections.
    void correctionRouted(GPSCorrectionSettings::CorrectionSource source, const QByteArray& frame, QDeadlineTimer deadline);
    void stateChanged();
    void selectedBytesPerSecondChanged();
    void messageCountsChanged();
    void streamContentChanged();
    void referenceChanged();
    void stationStatusChanged();
    void basePositionChanged();
    void activeLinkSharedChanged();
    void activeLinkChanged();
    void noVehicleOutputChanged();
    void linkCapacityWarningChanged();
    void vehicleFramesChanged();
    void vehicleBytesSubmittedChanged();
    void udpInputChanged();
    void udpOutputChanged();
    void casterChanged();

private:
    struct MessageHistory
    {
        void record(qint64 receivedAtMs);
        double intervalSeconds(qint64 nowMs) const;
        bool overdue(qint64 nowMs) const;

        struct Batch
        {
            qint64 receivedAtMs;
            quint64 frames = 1;
        };
        static constexpr int WINDOW = 8;
        quint64 count = 0;
        QVarLengthArray<Batch, WINDOW> batches;
    };

    /// See GPSCorrectionSelector::beginSource(); each source calls _endSource() before it is replaced or stops.
    void _beginSource(GPSCorrectionSettings::CorrectionSource source);
    void _endSource(GPSCorrectionSettings::CorrectionSource source, bool interrupted);
    /// See GPSCorrectionSelector::submit(); a selected frame goes to vehicles, UDP forwarding and the caster.
    void _submit(GPSCorrectionSettings::CorrectionSource source, const QString& instance, const QByteArray& data, qint64 receivedAtMs);
    void _forwardToUdpOutput(const QByteArray& data);
    void _trackStream(const GPSCorrectionStream& stream);

    /// Each returns whether the input's state or the output's error changed.
    [[nodiscard]] bool _applyUdpInput();
    [[nodiscard]] bool _applyUdpOutput();
    bool _udpInputEnabled() const;
    void _startUdpInput();
    void _retryUdpInput();
    void _applyCaster(const CasterConfiguration& caster);
    void _startCaster(const CasterConfiguration& caster);

    void _followActiveVehicle(Vehicle* vehicle);
    void _followActiveLink(const LinkConfiguration* config);
    void _updateActiveLink(const LinkConfiguration* config);

    void _refreshStreamContent(qint64 now);
    QString _describeLinkCapacity(const QList<RTCMMAVLink::Output>& outputs, qint64 now) const;
    void _scheduleRefresh();
    void _alertOnLoss(const QList<RTCMMAVLink::Output>& outputs, qint64 now);
    void _refresh(bool tick = false);

    RuntimeScheduler* const _scheduler;
    ScheduledTask _refreshTask;
    /// Every second: retries the UDP input and the caster, completes the rate window and refreshes the state.
    ScheduledTask _tickTask;
    GPSCorrectionSelector _selector;
    DataRateTracker _selectedRate;
    /// Epochs arrive in bursts, often one a second, so a shorter window would misjudge what a link must carry.
    static constexpr std::chrono::seconds LINE_RATE_WINDOW{10};
    DataRateTracker _lineRate;
    RTCMMAVLink _rtcmMavlink;
    RTCMUdpInput _udpInput;
    std::unique_ptr<GPSCorrectionSourceHandle> _udpSource;
    UdpForwarder _udpOutput{this};
    RTCMCaster _caster;
    const Alerts _alerts;
    GPSCorrectionLossAlert _lossAlert;
    GPSCorrectionSettings::CorrectionSource _alertSource = GPSCorrectionSettings::HighestPriority;
    bool _noVehicleOutput = false;
    QString _linkCapacityWarning;
    quint64 _completeFrames = 0;
    quint64 _incompleteFrames = 0;
    std::optional<Configuration> _configuration;
    State _state = State::Inactive;
    GPSCorrectionStream _selected;
    /// Frame routing can switch before the next batched publication of _selected.
    GPSCorrectionStream _trackedStream;
    QMap<int, MessageHistory> _messageHistory;
    QList<RTCMMessageCount> _messageCounts;
    RTCMStreamContent _streamContent;
    quint64 _referenceRevision = 0;
    QString _streamContentText;
    QString _streamWarning;
    RTCMStationStatus _stationStatus;
    QGeoCoordinate _basePosition;
    quint64 _selectedBytesPerSecond = 0;
    QString _udpInputError;
    QString _udpOutputError;
    QString _casterError;
    bool _activeLinkShared = false;
    QMetaObject::Connection _primaryLinkConnection;
    QMetaObject::Connection _linkLatencyConnection;
    bool _activeLinkEligible = false;
    bool _activeLinkHighLatency = false;
    bool _shutdown = false;
};
