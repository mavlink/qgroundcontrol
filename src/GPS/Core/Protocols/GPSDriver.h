#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>

#include <QtCore/QByteArray>
#include <QtCore/QString>

#include "GPSClock.h"
#include "GPSCommand.h"
#include "GPSConnectionErrors.h"
#include "GPSProtocolEvent.h"
#include "GPSReceiverConfig.h"
#include "GPSReceiverReports.h"
#include "GPSType.h"

class GPSProtocolRuntime;
class GPSTransport;
struct GPSConfig;
struct GPSReceiverDetection;
struct GPSReceiverFamily;
struct GPSRuntimeIO;
struct GPSRuntimeObserver;

/// Sinks the driver pushes decoded data into, invoked on the caller thread from
/// within configure()/receiveOutcome(). Sinks must not call back into the driver.
struct GPSDriverSinks
{
    std::function<void(const GPSPositionReport&)> onPosition;
    std::function<void(const GPSSatelliteReport&)> onSatelliteInfo;
    /// One complete frame after configuration. Except for passive and Septentrio input, the base must be valid.
    std::function<void(const GPSRTCMFrame&)> onRTCM;
    std::function<void(const GPSSurveyReport&)> onSurveyIn;
    /// The family a GPSType::automatic driver detected, before it configures the receiver. A passive driver reports
    /// the protocol its input carries once identified and whenever it changes: the family whose native protocol it
    /// decodes, or GPSType::passive for standard NMEA.
    std::function<void(GPSType)> onReceiverDetected;
    /// A new stream starts before any of its bytes are decoded.
    std::function<void()> onInputDiscontinuity;
    /// Listening at a candidate rate (passive or automatic) or checking a specific receiver family.
    std::function<void(unsigned baud, unsigned index, unsigned count, GPSType family)> onBaudProbeStarted;
};

/// Optional synchronous trace of the wire protocol, before the driver filters events for the sinks.
/// Callbacks must not reenter the driver. Only a successfully configured runtime survives configure(),
/// and only until the next configuration or driver destruction.
struct GPSDriverObserver
{
    /// Every finished command, including those of a failed configuration.
    std::function<void(const GPSConfigurationEvidence&)> commandFinished;
    std::function<void(const GPSProtocolEvent&)> decoded;
    /// Every byte read from the receiver, before it is decoded.
    std::function<void(std::span<const uint8_t>)> received;
    std::function<void(const GPSReceiverDetection&, unsigned requestedBaud)> detected;
    std::function<void(GPSProtocolRuntime&, unsigned requestedBaud, unsigned baud)> configured;
};

/// What one receive cycle heard from the receiver.
enum class GPSReceiveLiveness
{
    Idle,
    /// Diagnostics or partial input, never proof of navigation liveness.
    Activity,
    /// Useful reports, even without a registered sink.
    Data,
};

struct [[nodiscard]] GPSReceiveResult
{
    /// The failure that ended the session, or None.
    GPSProtocolError error = GPSProtocolError::None;
    GPSReceiveLiveness liveness = GPSReceiveLiveness::Idle;
    /// Position and satellite reports published to the sinks.
    GPSReceiveUpdates updates = {};
    QString detail = {};

    [[nodiscard]] bool terminal() const { return error != GPSProtocolError::None && error != GPSProtocolError::Cancelled; }
};

/// Hosts a native receiver family and adapts its decoded events to public reports. GPSType::automatic detects the
/// family (GPSReceiverDetector) on every configure(), then fits the request to it: consent to persistent changes lapses
/// where the family has none, a compact-observation request lapses with a warning where the family has no compact
/// option, and an unsupported base mode fails, naming the family.
class GPSDriver
{
public:
    /// Deadlines, report times and satellite freshness run on @a clock; the default is the steady clock.
    GPSDriver(GPSType type, GPSTransport& transport, const GPSReceiverConfig& config, GPSDriverSinks sinks, GPSClock clock = {}, GPSDriverObserver observer = {});
    ~GPSDriver();

    Q_DISABLE_COPY(GPSDriver)

    /// Create and configure the underlying driver.
    bool configure();

    /// The link rate after successful configuration, including a receiver's switch to its preferred rate.
    [[nodiscard]] unsigned configuredBaudRate() const;

    /// Polls a u-blox base without configuring it or starting a streaming session.
    [[nodiscard]] std::optional<GPSSurveyInspection> inspectSurvey();

    /// Makes a u-blox receiver report its own position: leaves base mode, turns position output on and accepts RTCM
    /// corrections. Changes only the running configuration, never the saved one or the baud rate, and does not start
    /// a streaming session.
    [[nodiscard]] bool setUpPosition();

    /// Failures take precedence over reports in the same cycle; receiving before a successful configure() is
    /// InvalidArgument.
    [[nodiscard]] GPSReceiveResult receiveOutcome(std::chrono::milliseconds timeout);

    /// Diagnostic from the latest configure() failure; cleared when a new attempt starts.
    [[nodiscard]] const QString& configurationError() const;

    /// The reason for a failed configuration, or None before an attempt and after success.
    [[nodiscard]] GPSConnectionError configurationFailure() const;
    [[nodiscard]] bool configurationNeedsConsent() const { return configurationFailure() == GPSConnectionError::ConsentRequired; }

    /// Receiver model and firmware reported by the configured protocol; empty when unknown.
    [[nodiscard]] QString receiverIdentity() const;

private:
    bool _configure(GPSSurveyInspection* inspection, bool positionOutput = false);
    bool _configureDetected(GPSRuntimeIO io, GPSRuntimeObserver observer, unsigned baudrate);
    /// @a detected describes the detection that chose @a family; empty for a configured type.
    bool _configureFamily(const GPSReceiverFamily& family, GPSRuntimeIO io, GPSRuntimeObserver observer, const GPSConfig& config, unsigned baudrate, const QString& detected);
    void _publish(const GPSEventBatch& batch);
    void _dispatch(const GPSProtocolEvent& event);
    void _handle(const GPSIntegrityReport& report);
    void _handle(const GPSHeadingReport& report);
    void _handle(const GPSDecodedPosition& report);
    void _handle(const GPSDecodedSatellites& report);
    void _handle(const GPSDecodedSatelliteUsage& report);
    void _handle(const GPSSurveyReport& report);
    void _handle(const GPSRTCMFrame& report);
    void _handle(const GPSInputProtocol& report);
    void _clearInputState();
    void _handleSatellites(const GPSSatelliteReport& report);
    void _publishExpiredSatellites();
    void _publishSatellites(const GPSSatelliteReport& report);

    GPSType _type;
    GPSTransport& _transport;
    GPSReceiverConfig _config;
    GPSDriverSinks _sinks;
    GPSClock _clock;
    GPSDriverObserver _observer;

    struct State;
    std::unique_ptr<State> _state;
};
