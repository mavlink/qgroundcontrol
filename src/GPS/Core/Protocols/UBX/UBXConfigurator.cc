#include <algorithm>
#include <array>
#include <ranges>
#include <string_view>
#include <utility>
#include <variant>

#include <QtCore/QByteArrayView>
#include <QtCore/QCoreApplication>

#include "GPSCommandChannel.h"
#include "GPSDeadline.h"
#include "GPSProtocolMath.h"
#include "GPSReceiverFamilies.h"
#include "LittleEndian.h"
#include "NMEASentence.h"
#include "QGCLoggingCategory.h"
#include "UBX/UBXProtocol.h"

QGC_LOGGING_CATEGORY(UBXProtocolLog, "GPS.Protocols.UBX")

namespace Cfg = UBX::Cfg;
namespace Msg = UBX::Msg;
namespace Plan = UBX::Plan;
using Plan::NakPolicy;

namespace UBX {

static constexpr std::array SURVEY_KEYS{Cfg::TMODE_MODE.id, Cfg::TMODE_SVIN_MIN_DUR.id, Cfg::TMODE_SVIN_ACC_LIMIT.id};

static bool matchesSurvey(const GPSSurveyInspection& survey, const GPSBaseStationConfig::SurveyIn& requested)
{
    return survey.limits && requested.duration == survey.limits->duration &&
        GPSProtocolMath::tenthMillimeters(requested.accuracyMeters) == GPSProtocolMath::tenthMillimeters(survey.limits->accuracyMeters);
}

static QString surveyDescription(const GPSSurveyInspection& survey, const GPSBaseStationConfig::SurveyIn* requested)
{
    const auto description = survey.active
        ? QCoreApplication::translate("GPSReceiver", "A survey is already running on this u-blox base")
        : QCoreApplication::translate("GPSReceiver", "This u-blox base has a completed survey");
    const auto progress = QCoreApplication::translate("GPSReceiver", "Elapsed %1 s, mean accuracy %2 m.").arg(survey.duration->count()).arg(*survey.meanAccuracyMeters, 0, 'f', 4);
    QString limits;
    if (!survey.limits) {
        limits = QCoreApplication::translate("GPSReceiver", "Receiver survey limits could not be verified.");
    } else if (requested && !matchesSurvey(survey, *requested)) {
        limits = QCoreApplication::translate("GPSReceiver", "Survey limits differ. Receiver requires %1 s and %2 m. QGroundControl requests %3 s and %4 m.")
                     .arg(survey.limits->duration.count())
                     .arg(survey.limits->accuracyMeters, 0, 'f', 4)
                     .arg(requested->duration.count())
                     .arg(requested->accuracyMeters, 0, 'f', 4);
    } else {
        limits = QCoreApplication::translate("GPSReceiver", "Receiver settings require at least %1 s and accuracy of %2 m.")
                     .arg(survey.limits->duration.count())
                     .arg(survey.limits->accuracyMeters, 0, 'f', 4);
    }
    return QStringLiteral("%1. %2 %3").arg(description, progress, limits);
}

bool Protocol::_baseStationUnsupported() const
{
    const auto& identity = _identity;
    // A receiver without time mode can neither survey in nor hold a fixed position.
    if (identity.timeModeUnsupported) {
        return true;
    }
    if (identity.board == UBX::Board::u_blox8) {
        return !identity.isM8p && !identity.model.isEmpty();
    }
    const auto profile = UBX::receiverProfile(identity.board);
    return !profile.rtcmOutput && profile.baseCapabilityKnown;
}

bool Protocol::configure(GPSCommandChannel& channel, GPSConfig config, unsigned& baud)
{
    _base = config.base;
    _valsetAckAmbiguous = false;
    _legacyRTCM = {};
    _ready = false;
    _monitorSurvey = false;
    _setMode({}, channel.stream());
    _controller = {};
    _requests = {};

    const unsigned requestedBaud = baud;
    const auto detection = channel.detectBaud(Plan::BAUD_RATES, requestedBaud, [this, &channel]() -> GPSBaudProbe {
        channel.stream().reset(GPSFrameKind::UBX);
        (void) channel.receiveCycle(Plan::BAUD_PROBE_DRAIN);
        channel.stream().reset(GPSFrameKind::UBX);
        if (channel.failed()) {
            return GPSBaudProbe::Stop;
        }
        return probe(channel) ? GPSBaudProbe::Found : GPSBaudProbe::TryNext;
    });
    const auto& identity = _identity;
    // Discovery only polls identity: silence or an unsupported identity must not change receiver settings.
    if (!detection.found) {
        channel.failNoAnswer(detection.probed);
        return false;
    }
    if (identity.board == UBX::Board::unknown) {
        QString detail = QStringLiteral("Unsupported u-blox receiver: hardware version %1").arg(QString::fromLatin1(identity.hardware));
        if (!identity.protocolVersion.isEmpty()) {
            detail += QStringLiteral(", protocol version %1").arg(QString::fromLatin1(identity.protocolVersion));
        }
        channel.failControl(detail);
        return false;
    }
    if (!channel.acceptModel(identity.model, this->identity(), config.expected)) {
        return false;
    }
    if (config.positionOutput) {
        baud = detection.baud;
        return _configurePositionOutput(channel);
    }
    if (_baseStationUnsupported()) {
        const QString model = identity.model.isEmpty() ? QStringLiteral("This u-blox receiver") : QString::fromLatin1(identity.model);
        channel.failControl(QStringLiteral("%1 cannot run as an RTK base station").arg(model));
        return false;
    }
    // Port setup itself changes receiver state. Check for retained observations before the first write.
    if (!_readSurvey(channel)) {
        return false;
    }
    if (config.inspection || config.surveyAction == GPSSurveyAction::Continue || (_hasSurvey() && config.surveyAction == GPSSurveyAction::Protect)) {
        baud = detection.baud;
        return _handleRetainedSurvey(channel, config, baud);
    }
    const unsigned desiredBaud = requestedBaud ? requestedBaud : Plan::BASE_BAUD;
    if (!_setUpPort(channel, detection.baud, desiredBaud)) {
        return false;
    }
    baud = desiredBaud;
    _setMode({.corrections = true}, channel.stream());

    bool deviceConfigured = false;
    if (identity.protocol27) {
        deviceConfigured = _configureDevice(channel);
    } else {
        deviceConfigured = _configureLegacyDevice(channel);
    }
    if (!deviceConfigured) {
        return false;
    }
    if (!_configureBase(channel)) {
        return false;
    }
    _ready = true;
    _mode.navigation = true;
    _monitorSurvey = std::holds_alternative<GPSBaseStationConfig::SurveyIn>(_base.mode);
    return true;
}

bool Protocol::_readSurvey(GPSCommandChannel& channel)
{
    _surveyStatus.reset();
    if (!_send(channel, Msg::NAV_SVIN, {}, {"UBX-NAV-SVIN before configuration", Plan::SURVEY_PROBE_TIMEOUT})) {
        return false;
    }
    const auto result = channel.awaitReply([this] { return _surveyStatus ? GPSCommandOutcome::ReadbackVerified : GPSCommandOutcome::Pending; });
    if (result.outcome == GPSCommandOutcome::TimedOut && _silentSurveyIsIdle(channel)) {
        return true;
    }
    if (!result.succeeded()) {
        channel.failControl(QStringLiteral("Could not verify u-blox survey status before configuration"));
        return false;
    }
    return true;
}

bool Protocol::_silentSurveyIsIdle(GPSCommandChannel& channel)
{
    // ZED-F9P HPG 1.13 can leave NAV-SVIN unanswered in navigation mode. Require independent
    // confirmation from RAM before treating it as idle. A survey, fixed mode or missing reply stays protected.
    if (_surveyStatus || !_identity.protocol27 || _identity.model != "ZED-F9P" || _identity.firmware != "HPG 1.13") {
        return false;
    }
    const auto mode = _readValues(channel, {"UBX-CFG-VALGET disabled time mode", Plan::REPLY_TIMEOUT}, SURVEY_KEYS);
    return mode.succeeded() && _controller.readback().values[0].value == 0 && !_surveyStatus;
}

bool Protocol::_handleRetainedSurvey(GPSCommandChannel& channel, const GPSConfig& config, unsigned baud)
{
    // Only poll the three time-mode settings of a receiver with retained observations.
    const auto limits = _hasSurvey() ? _readSurveyLimits(channel) : std::nullopt;
    if (channel.failed()) {
        return false;
    }
    GPSSurveyInspection survey{.identity = identity(), .baudRate = baud, .duration = std::nullopt, .meanAccuracyMeters = std::nullopt, .limits = limits};
    if (_surveyStatus) {
        survey.active = _surveyStatus->active == 1;
        survey.valid = _surveyStatus->valid == 1 && !survey.active;
        survey.duration = std::chrono::seconds(_surveyStatus->dur);
        survey.meanAccuracyMeters = _surveyStatus->meanAcc * 1e-4;
    }
    if (config.inspection) {
        *config.inspection = survey;
        return true;
    }
    if (!_hasSurvey()) {
        channel.failControl(QCoreApplication::translate("GPSReceiver", "No u-blox survey to continue. Connect again to start a new survey."));
        return false;
    }
    const auto* requested = std::get_if<GPSBaseStationConfig::SurveyIn>(&_base.mode);
    if (config.surveyAction != GPSSurveyAction::Continue || !requested || !matchesSurvey(survey, *requested)) {
        channel.failControl(GPSProtocolError::ConsentRequired);
        channel.setErrorDetail(surveyDescription(survey, requested));
        return false;
    }
    if (!_continueSurvey(channel)) {
        return false;
    }
    _setMode({.navigation = true, .corrections = true}, channel.stream());
    _ready = true;
    _monitorSurvey = true;
    _publishSurvey(*_surveyStatus, channel.context());
    return true;
}

std::optional<GPSBaseStationConfig::SurveyIn> Protocol::_readSurveyLimits(GPSCommandChannel& channel)
{
    if (!_identity.protocol27) {
        if (!_verifyLegacyTimeMode(channel, 1)) {
            return std::nullopt;
        }
        return GPSBaseStationConfig::SurveyIn{.accuracyMeters = _timeModeReadback->svinAccLimit * 1e-4, .duration = std::chrono::seconds(_timeModeReadback->svinMinDur)};
    }

    const auto result = _readValues(channel, {"UBX-CFG-VALGET survey limits", Plan::REPLY_TIMEOUT}, SURVEY_KEYS);
    const auto& values = _controller.readback().values;
    if (!result.succeeded() || values[0].value != 1) {
        return std::nullopt;
    }
    return GPSBaseStationConfig::SurveyIn{.accuracyMeters = values[2].value * 1e-4, .duration = std::chrono::seconds(values[1].value)};
}

bool Protocol::_continueSurvey(GPSCommandChannel& channel)
{
    // Keep the link, navigation rate and time mode intact. Only enable periodic progress reports.
    const bool enabled = _identity.protocol27
        ? _transactValset(channel, {.items = {{Cfg::MSGOUT_UBX_NAV_SVIN, Plan::SURVEY_STATUS_RATE}}}).succeeded()
        : _setMessageRateAcknowledged(channel, Plan::LEGACY_SURVEY_STATUS);
    if (enabled && !_hasSurvey()) {
        channel.failControl(QStringLiteral("The receiver lost its survey while reconnecting"));
        return false;
    }
    return enabled;
}

bool Protocol::probe(GPSCommandChannel& channel)
{
    const auto scope = channel.deadlineScope(Plan::IDENTITY_TIMEOUT);
    _identity.board = UBX::Board::unknown;
    // A late reply to either poll identifies the same link. Never retry a failed write or a rejection.
    for (const auto timeout : {Plan::IDENTITY_TIMEOUT - Plan::IDENTITY_RETRY_WINDOW, Plan::IDENTITY_RETRY_WINDOW}) {
        if (channel.nowUs() >= channel.operationDeadline().untilUs || !_send(channel, Msg::MON_VER, {}, {{}, timeout})) {
            return false;
        }
        const auto reply = _waitForAck(channel, Msg::MON_VER);
        if (reply.outcome != GPSCommandOutcome::TimedOut) {
            return reply.succeeded();
        }
    }
    return false;
}

bool Protocol::_setUpPort(GPSCommandChannel& channel, unsigned detectedBaud, unsigned desiredBaud)
{
    const bool modern = _identity.protocol27;
    if (modern) {
        if (!_transactValset(channel, Plan::uart1Protocols()).succeeded()) {
            return false;
        }
    } else {
        const auto ports = Plan::legacyPorts(detectedBaud);
        if (!_sendAcknowledged(channel, Msg::CFG_PRT, ports)) {
            return false;
        }
    }
    if (desiredBaud == detectedBaud) {
        return true;
    }

    const UBX::Board identifiedBoard = _identity.board;
    const UBX::MessageId command = modern ? Msg::CFG_VALSET : Msg::CFG_PRT;
    if (modern) {
        if (!_writeValset(channel, Plan::uart1Baudrate(desiredBaud))) {
            return false;
        }
    } else {
        const auto ports = Plan::legacyPorts(desiredBaud);
        if (!_send(channel, Msg::CFG_PRT, ports, {{}, Plan::CONFIG_TIMEOUT, false})) {
            return false;
        }
    }
    const auto result = _waitForAck(channel, command);
    const bool acknowledged = result.succeeded();
    if (channel.failed() || result.outcome == GPSCommandOutcome::Rejected) {
        return false;
    }
    if (!channel.setBaudrate(desiredBaud)) {
        channel.failControl(QStringLiteral("The link cannot run at %1 baud").arg(desiredBaud));
        return false;
    }
    if (modern && !acknowledged) {
        // The ACK may be lost in the UART handoff; every later VALSET needs a matching readback.
        _controller.requireConfigurationReadback(command.value());
    }
    channel.stream().reset(GPSFrameKind::UBX);
    if (!probe(channel)) {
        return false;
    }
    if (_identity.board != identifiedBoard || _identity.protocol27 != modern || _controller.lateRejection()) {
        return false;
    }
    if (modern && !acknowledged) {
        return _verifyValset(channel, {"UBX-CFG-VALSET readback", Plan::REPLY_TIMEOUT}).succeeded();
    }
    return true;
}

bool Protocol::_configureDevice(GPSCommandChannel& channel)
{
    const auto profile = UBX::receiverProfile(_identity.board);
    const auto portsAndNavigation = Plan::portsAndNavigation(profile);
    if (!_runPlan(channel, portsAndNavigation)) {
        return false;
    }
    if (!_configureJammingDetection(channel)) {
        return false;
    }
    _secSigSeen = false;
    const auto messageOutput = Plan::messageOutput(profile);
    return _runPlan(channel, messageOutput);
}

bool Protocol::_configureJammingDetection(GPSCommandChannel& channel)
{
    // Firmware with CFG-SEC-JAMDET has detection always on and no CFG-ITFM, so a rejection asks for the older monitor.
    // An unanswered or refused probe leaves the receiver state unknown.
    const auto probe = _transactValset(channel, Plan::jammingDetection());
    if (probe.succeeded()) {
        return true;
    }
    if (probe.outcome != GPSCommandOutcome::Rejected || _valsetsRefused()) {
        if (!channel.failed()) {
            qCWarning(UBXProtocolLog) << "CFG-SEC-JAMDET probe unanswered";
        }
        return false;
    }
    return _runPlan(channel, {Plan::interferenceMonitor()});
}

bool Protocol::_configureLegacyDevice(GPSCommandChannel& channel)
{
    const auto rate = Wire::encode(Plan::LEGACY_SURVEY_RATE);
    const auto navigation = Wire::encode(Plan::LEGACY_NAVIGATION);
    if (!_sendAcknowledged(channel, Msg::CFG_RATE, rate)) {
        return false;
    }
    if (!_sendAcknowledged(channel, Msg::CFG_NAV5, navigation)) {
        return false;
    }
    for (const auto& output : Plan::legacyMessageOutput()) {
        if (!_setMessageRateAcknowledged(channel, output)) {
            return false;
        }
    }
    return true;
}

bool Protocol::_configureBase(GPSCommandChannel& channel)
{
    if (_identity.protocol27) {
        (void) _transactValset(channel, Plan::disableRTCMOutput());
    } else {
        for (const auto& output : Plan::legacyDisableRTCMOutput()) {
            (void) _setMessageRate(channel, output);
        }
    }
    if (const auto* fixed = std::get_if<GPSBaseStationConfig::Fixed>(&_base.mode)) {
        return _configureFixedBase(channel, *fixed);
    }
    // Reapplying survey-in mode does not restart an existing survey.
    const auto* survey = std::get_if<GPSBaseStationConfig::SurveyIn>(&_base.mode);
    if (!survey || !_disableTimeMode(channel) || !_restartNavigation(channel) || !_waitForSurveyStop(channel)) {
        return false;
    }
    if (_identity.protocol27) {
        return _transactValset(channel, Plan::surveyIn(*survey)).succeeded();
    }
    const auto timeMode = Wire::encode(Plan::legacySurveyIn(*survey));
    return _sendAcknowledged(channel, Msg::CFG_TMODE3, timeMode) && _setMessageRateAcknowledged(channel, Plan::LEGACY_SURVEY_STATUS);
}

std::optional<uint32_t> Protocol::_readSetting(GPSCommandChannel& channel, uint32_t key, const QByteArray& label)
{
    const auto result = _readValues(channel, {"UBX-CFG-VALGET " + label, Plan::REPLY_TIMEOUT, false}, std::span(&key, 1));
    if (result.succeeded()) {
        return static_cast<uint32_t>(_controller.readback().values[0].value);
    }
    if (result.outcome != GPSCommandOutcome::Rejected) {
        channel.failControl(QStringLiteral("Could not read the u-blox %1").arg(QString::fromLatin1(label)));
    }
    return std::nullopt;
}

bool Protocol::_configurePositionOutput(GPSCommandChannel& channel)
{
    if (!_identity.protocol27) {
        channel.failControl(QCoreApplication::translate("GPSReceiver", "This u-blox receiver is too old to set up here"));
        return false;
    }
    if (_readSetting(channel, Cfg::TMODE_MODE.id, "time mode").value_or(0) != 0) {
        if (!_disableTimeMode(channel) || !_restartNavigation(channel)) {
            return false;
        }
        (void) _transactValset(channel, Plan::disableRTCMOutput());
    }
    const auto model = channel.failed() ? std::nullopt : _readSetting(channel, Cfg::NAVSPG_DYNMODEL.id, "motion model");
    if (channel.failed()) {
        return false;
    }
    if (model == Plan::STATIONARY_DYNAMIC_MODEL && !_transactValset(channel, Plan::portableNavigation()).succeeded()) {
        return false;
    }
    (void) _transactValset(channel, Plan::correctionInput());
    bool enabled = false;
    for (const auto port : {UBX::MsgOutPort::UART1, UBX::MsgOutPort::USB}) {
        const auto output = Plan::positionOutput(port);
        // The first batch is what a position needs.
        if (_transactValset(channel, output.front()).succeeded()) {
            enabled = true;
            for (const auto& batch : output | std::views::drop(1)) {
                (void) _transactValset(channel, batch);
            }
        }
    }
    if (!enabled) {
        channel.failControl(QCoreApplication::translate("GPSReceiver", "The u-blox receiver did not accept position output"));
    }
    return enabled && !channel.failed();
}

bool Protocol::_configureFixedBase(GPSCommandChannel& channel, const GPSBaseStationConfig::Fixed& fixed)
{
    GPSSurveyReport status{.fixedCheck = GPSFixedBaseCheck{}};
    channel.context().publishSurvey(status);
    (void) channel.flush();
    // Legacy receivers already require a verified exit from time mode before setting a new position.
    if (!_identity.protocol27 && !_disableTimeMode(channel)) {
        return false;
    }
    status.fixedCheck = _checkFixedBase(channel, fixed.position);
    if (channel.failed()) {
        return false;
    }
    if (_identity.protocol27) {
        if (!_transactValset(channel, Plan::fixedBase(fixed)).succeeded()) {
            return false;
        }
    } else {
        const auto timeMode = Wire::encode(Plan::legacyFixedBase(fixed));
        // A late ACK for the disabled-mode poll has the same ID as this write. Verify fixed mode before enabling RTCM.
        if (!_sendAcknowledged(channel, Msg::CFG_TMODE3, timeMode) || !_verifyLegacyTimeMode(channel, 2)) {
            return false;
        }
    }
    if (_activateRTCMOutput(channel) != RTCMActivation::Active) {
        return false;
    }
    status.valid = true;
    status.position = fixed.position;
    channel.context().publishSurvey(status);
    return true;
}

GPSFixedBaseCheck Protocol::_checkFixedBase(GPSCommandChannel& channel, const GPSEllipsoidPosition& position)
{
    constexpr GPSFixedBaseCheck unchecked{.result = GPSFixedBaseCheck::Result::Unchecked};
    // A receiver that refuses to leave time mode cannot supply an independent fix.
    if (_identity.protocol27 && !_disableTimeMode(channel, NakPolicy::Tolerate)) {
        return unchecked;
    }
    if (!_restartNavigation(channel)) {
        return unchecked;
    }
    // Ignore everything received before the restart settled, including the previous site's held position.
    channel.beginCommand({"UBX-NAV-PVT own position", GPSFixedBaseCheck::WAIT, false});
    _measuredPosition.reset();
    _checkingFixedBase = true;
    (void) channel.receiveUntil([this] { return _measuredPosition.has_value(); }, GPSFixedBaseCheck::WAIT);
    _checkingFixedBase = false;
    if (channel.failed()) {
        channel.finishCommand(channel.failureOutcome());
        return unchecked;
    }
    const auto measured = _measuredPosition;
    channel.finishCommand(measured ? GPSCommandOutcome::ReadbackVerified : GPSCommandOutcome::TimedOut);
    if (!measured) {
        return unchecked;
    }
    GPSFixedBaseCheck check = GPSProtocolMath::checkFixedBase(position, *measured);
    check.measuredAccuracyMeters = _measuredAccuracyMeters;
    return check;
}

bool Protocol::_disableTimeMode(GPSCommandChannel& channel, NakPolicy policy)
{
    if (_identity.protocol27) {
        auto disable = Plan::disableTimeMode();
        disable.policy = policy;
        if (!_transactValset(channel, disable).succeeded()) {
            return false;
        }
        return _verifyValset(channel, {"UBX-CFG-VALGET " + QByteArray::number(Cfg::TMODE_MODE.id), Plan::REPLY_TIMEOUT, disable.required()}).succeeded();
    }
    const auto disabled = Wire::encode(UBX::CfgTmode3{});
    return _sendAcknowledged(channel, Msg::CFG_TMODE3, disabled) && _verifyLegacyTimeMode(channel, 0);
}

bool Protocol::_verifyLegacyTimeMode(GPSCommandChannel& channel, uint8_t expected)
{
    _timeModeReadbackPending = true;
    _timeModeReadback.reset();
    const auto label = expected == 1 ? "UBX-CFG-TMODE3 survey readback" : (expected == 0 ? "UBX-CFG-TMODE3 disabled readback" : "UBX-CFG-TMODE3 fixed readback");
    if (!_send(channel, Msg::CFG_TMODE3, {}, {label, Plan::REPLY_TIMEOUT})) {
        _timeModeReadbackPending = false;
        return false;
    }
    const auto result = channel.awaitReply([this, expected] {
        if (_controller.lateRejection()) {
            return GPSCommandOutcome::Rejected;
        }
        if (!_timeModeReadback) {
            return GPSCommandOutcome::Pending;
        }
        return (_timeModeReadback->flags & 0xff) == expected ? GPSCommandOutcome::ReadbackVerified : GPSCommandOutcome::Rejected;
    });
    _timeModeReadbackPending = false;
    return result.outcome == GPSCommandOutcome::ReadbackVerified;
}

bool Protocol::_restartNavigation(GPSCommandChannel& channel)
{
    // Leaving time mode alone can leave navigation at the previous base position. CFG-RST has no reliable ACK;
    // drain old reports until the restart takes effect, or a NEO-F9P can resume the previous survey.
    if (!_send(channel, Msg::CFG_RST, Plan::GNSS_HOT_START, {"UBX-CFG-RST GNSS hot start", Plan::CONFIG_TIMEOUT})) {
        return false;
    }
    (void) channel.receiveUntil([] { return false; }, Plan::GNSS_RESTART_SETTLE);
    if (channel.failed()) {
        channel.finishCommand(channel.failureOutcome());
        return false;
    }
    // A frame that started before the restart settled can finish in the next read with the old site.
    channel.stream().reset(GPSFrameKind::UBX);
    return true;
}

bool Protocol::_waitForSurveyStop(GPSCommandChannel& channel)
{
    _surveyStatus.reset();
    const auto stopped = [this] { return _surveyStatus && !_surveyStatus->valid && !_surveyStatus->active; };
    const uint64_t deadline = GPSDeadline::after(channel.nowUs(), Plan::SURVEY_STOP_TIMEOUT).untilUs;
    while (!stopped() && channel.nowUs() < deadline) {
        if (!_send(channel, Msg::NAV_SVIN, {}, {"UBX-NAV-SVIN stopped", Plan::CONFIG_TIMEOUT})) {
            return false;
        }
        (void) channel.receiveUntil(stopped, Plan::SURVEY_STOP_POLL);
        if (channel.failed()) {
            return false;
        }
    }
    if (!stopped()) {
        channel.finishCommand(GPSCommandOutcome::TimedOut);
        if (_silentSurveyIsIdle(channel)) {
            return true;
        }
        qCWarning(UBXProtocolLog) << "Time mode did not stop";
        return false;
    }
    channel.finishCommand(GPSCommandOutcome::ReadbackVerified);
    return true;
}

Protocol::RTCMActivation Protocol::_activateRTCMOutput(GPSCommandChannel& channel)
{
    if (!_identity.protocol27) {
        return _activateLegacyRTCMOutput(channel);
    }
    const bool activated = _transactValset(channel, Plan::rtcmOutput(_base)).succeeded();
    return activated ? RTCMActivation::Active : RTCMActivation::Failed;
}

Protocol::RTCMActivation Protocol::_activateLegacyRTCMOutput(GPSCommandChannel& channel)
{
    auto& progress = _legacyRTCM;
    // A slow M8 can need several service windows. Bound only attempts that settle no further output.
    const auto resumeLater = [&progress, first = progress.next] {
        progress.stalled = progress.next == first ? progress.stalled + 1 : 0;
        if (progress.stalled < Plan::LEGACY_RTCM_STALL_LIMIT) {
            return RTCMActivation::Unanswered;
        }
        progress = {};
        return RTCMActivation::Failed;
    };
    const auto rate = Wire::encode(Plan::LEGACY_BASE_RATE);
    if (!_send(channel, Msg::CFG_RATE, rate, {{}, Plan::REPLY_TIMEOUT})) {
        progress = {};
        return RTCMActivation::Failed;
    }
    // A CFG-MSG acknowledgement does not name the message, so replies are attributed by their order: the base-rate
    // reply names CFG-RATE and follows any late reply to an earlier activation, and each later command waits for its
    // own. A rate left unanswered is polled; once a poll expires with a reply still to come, later replies cannot be
    // attributed, so no more rates are written and activation depends on the outputs confirmed so far. An unanswered
    // base rate leaves activation to a later service; a rejected one leaves RTCM at the survey rate.
    const auto baseRate = _waitForAck(channel, Msg::CFG_RATE).outcome;
    if (baseRate == GPSCommandOutcome::TimedOut) {
        return resumeLater();
    }
    if (baseRate != GPSCommandOutcome::Acknowledged && baseRate != GPSCommandOutcome::Rejected) {
        progress = {};
        return RTCMActivation::Failed;
    }
    // The base status rates come first; their rejection is ignored, as that of an optional RTCM message.
    const auto status = Plan::legacyBaseStatus();
    const auto rtcm = Plan::legacyRTCMOutput(_base);
    bool unanswered = false;
    for (; progress.next < status.size() + rtcm.size(); ++progress.next) {
        // Send a rate only with time for its poll; a late reply would be credited to the next command.
        if (channel.operationDeadline().remaining(channel.nowUs()) < Plan::CONFIG_TIMEOUT + Plan::REPLY_TIMEOUT) {
            qCDebug(UBXProtocolLog) << "Service budget spent; RTCM activation resumes in the next service";
            return resumeLater();
        }
        const auto output = progress.next < status.size() ? Plan::RTCMOutput{status[progress.next], Plan::RTCMContent::Optional} : rtcm[progress.next - status.size()];
        const auto reply = _confirmMessageRate(channel, output.rate);
        if (reply.outcome == GPSCommandOutcome::TimedOut) {
            unanswered = true;
            break;
        }
        if (reply.outcome != GPSCommandOutcome::Acknowledged && reply.outcome != GPSCommandOutcome::ReadbackVerified && reply.outcome != GPSCommandOutcome::Rejected) {
            progress = {};
            return RTCMActivation::Failed;
        }
        if (reply.outcome != GPSCommandOutcome::Rejected) {
            progress.stationPosition = progress.stationPosition || output.content == Plan::RTCMContent::StationPosition;
            progress.observations = progress.observations || output.content == Plan::RTCMContent::Observations;
        }
        if (!reply.settled) {
            ++progress.next;
            unanswered = true;
            break;
        }
    }
    const bool active = progress.stationPosition && progress.observations;
    if (unanswered) {
        qCWarning(UBXProtocolLog) << "Receiver did not answer a CFG-MSG rate or its poll; later RTCM messages are not"
                                     " configured";
        if (!active) {
            return resumeLater();
        }
    } else if (!active) {
        qCWarning(UBXProtocolLog) << "Receiver rejected the RTCM station position or every observation message";
    }
    progress = {};
    return active ? RTCMActivation::Active : RTCMActivation::Failed;
}

void Protocol::serviceStreaming(GPSCommandChannel& channel)
{
    auto& requests = _requests;
    if (requests.rtcmActivation) {
        const auto activation = _activateRTCMOutput(channel);
        // A slow receiver keeps its session and finished survey: the next service resumes activation. Survey reports
        // decoded meanwhile do not request another.
        requests.rtcmActivation = activation == RTCMActivation::Unanswered;
        if (activation == RTCMActivation::Failed) {
            channel.failControl(QStringLiteral("u-blox receiver did not start RTCM output after the survey-in"));
        }
    }
    if (const uint16_t message = std::exchange(requests.disableMessage, 0)) {
        _disableUnexpectedMessage(channel, message);
    }
}

void Protocol::_disableUnexpectedMessage(GPSCommandChannel& channel, uint16_t message)
{
    const uint64_t now = channel.nowUs();
    if (now <= _lastDisableUs + static_cast<uint64_t>(Plan::DISABLE_MESSAGE_INTERVAL.count())) {
        return;
    }
    if (!_identity.protocol27) {
        _lastDisableUs = now;
        (void) _setMessageRate(channel, {{static_cast<uint8_t>(message), static_cast<uint8_t>(message >> 8)}, Plan::NO_OUTPUT});
        return;
    }
    const auto output = std::ranges::find(Plan::UNEXPECTED_OUTPUT, message, [](const Plan::UnexpectedOutput& entry) { return entry.message.value(); });
    if (output != Plan::UNEXPECTED_OUTPUT.end() && _ready) {
        _lastDisableUs = now;
        (void) _writeValset(channel, Plan::disableMessage(output->key));
    }
}

bool Protocol::_send(GPSCommandChannel& channel, UBX::MessageId message, std::span<const uint8_t> payload, GPSConfigurationStep step)
{
    if (step.command.isEmpty()) {
        step.command = UBX::messageName(message);
    }
    channel.beginCommand(std::move(step));
    // Identity replies can take two seconds, but writing the frame keeps the shorter configuration cap.
    const auto scope = channel.deadlineScope(Plan::CONFIG_TIMEOUT);
    std::array<uint8_t, UBX::FRAME_OVERHEAD + Plan::VALSET_CAPACITY> buffer{};
    const auto frame = UBX::encodeFrame(message, payload, buffer);
    if (frame.empty()) {
        channel.finishCommand(GPSCommandOutcome::TransportError);
        return false;
    }
    return channel.write(frame);
}

bool Protocol::_sendAcknowledged(GPSCommandChannel& channel, UBX::MessageId message, std::span<const uint8_t> payload)
{
    if (!_send(channel, message, payload, {{}, Plan::REPLY_TIMEOUT})) {
        return false;
    }
    return _waitForAck(channel, message).succeeded();
}

GPSConfigurationEvidence Protocol::_waitForAck(GPSCommandChannel& channel, UBX::MessageId message)
{
    auto& controller = _controller;
    const bool valset = message.value() == Msg::CFG_VALSET.value();
    controller.beginAcknowledgement(message.value());
    if (valset && controller.configurationReadbackRequired()) {
        controller.finishAcknowledgement();
        const GPSDeadline commandDeadline = channel.commandDeadline();
        const auto scope = channel.deadlineScope(commandDeadline);
        const auto& command = channel.currentCommand();
        return _verifyValset(channel, {"UBX-CFG-VALSET readback", commandDeadline.remaining(channel.nowUs()), command.required});
    }
    const auto result = channel.awaitReply([&controller] { return controller.acknowledgement(); });
    controller.finishAcknowledgement();
    if (valset && result.outcome == GPSCommandOutcome::TimedOut) {
        _valsetAckAmbiguous = true;
    }
    return result;
}

bool Protocol::_setMessageRate(GPSCommandChannel& channel, UBX::Plan::MessageRate rate, std::chrono::milliseconds timeout)
{
    const auto payload = Wire::encode(UBX::CfgMsg{.msg = rate.message.value(), .rate = rate.rate});
    return _send(channel, Msg::CFG_MSG, payload, {{}, timeout});
}

bool Protocol::_setMessageRateAcknowledged(GPSCommandChannel& channel, UBX::Plan::MessageRate rate)
{
    return _setMessageRateReply(channel, rate, Plan::REPLY_TIMEOUT) == GPSCommandOutcome::Acknowledged;
}

GPSCommandOutcome Protocol::_setMessageRateReply(GPSCommandChannel& channel, UBX::Plan::MessageRate rate, std::chrono::milliseconds timeout)
{
    if (!_setMessageRate(channel, rate, timeout)) {
        return GPSCommandOutcome::TransportError;
    }
    return _waitForAck(channel, Msg::CFG_MSG).outcome;
}

Protocol::RateConfirmation Protocol::_confirmMessageRate(GPSCommandChannel& channel, UBX::Plan::MessageRate rate)
{
    // The poll below settles a reply that takes longer.
    const auto outcome = _setMessageRateReply(channel, rate, Plan::CONFIG_TIMEOUT);
    if (outcome != GPSCommandOutcome::TimedOut) {
        return RateConfirmation{outcome, true};
    }
    auto& controller = _controller;
    const std::array<uint8_t, 2> poll{rate.message.cls, rate.message.id};
    controller.beginRatePoll(rate.message.value());
    if (!_send(channel, Msg::CFG_MSG, poll, {"UBX-CFG-MSG " + UBX::messageName(rate.message) + " readback", Plan::REPLY_TIMEOUT})) {
        controller.finishRatePoll();
        return RateConfirmation{GPSCommandOutcome::TransportError, false};
    }
    // The 3-byte CFG-MSG sets the rate of the port it arrives on, which is UART1 or USB.
    const auto decide = [&controller, expected = rate.rate] {
        if (const auto rates = controller.polledRates()) {
            return (*rates)[Plan::LEGACY_PORT_UART1] == expected || (*rates)[Plan::LEGACY_PORT_USB] == expected ? GPSCommandOutcome::ReadbackVerified : GPSCommandOutcome::Rejected;
        }
        return controller.ratePollRejected() ? GPSCommandOutcome::Rejected : GPSCommandOutcome::TimedOut;
    };
    const auto result = channel.awaitReply([&channel, &controller, decide] {
        const bool expired = channel.nowUs() >= channel.commandDeadline().untilUs;
        return controller.ratePollSettled() || expired ? decide() : GPSCommandOutcome::Pending;
    });
    const bool settled = controller.ratePollSettled();
    controller.finishRatePoll();
    return RateConfirmation{result.outcome, settled};
}

bool Protocol::_runPlan(GPSCommandChannel& channel, const std::vector<UBX::Plan::ValsetBatch>& batches)
{
    for (const auto& batch : batches) {
        if (!batch.included) {
            continue;
        }
        const bool acknowledged = _transactValset(channel, batch).succeeded();
        if (channel.failed() || (!acknowledged && batch.policy == NakPolicy::Fail)) {
            return false;
        }
        if (!acknowledged && batch.policy == NakPolicy::Warn) {
            qCWarning(UBXProtocolLog) << batch.warning;
        }
    }
    return true;
}

bool Protocol::_valsetsRefused() const
{
    return _valsetAckAmbiguous && !_controller.configurationReadbackRequired();
}

void Protocol::_load(const UBX::Plan::ValsetBatch& batch)
{
    _valset = {};
    for (const auto& item : batch.items) {
        if (!item.included) {
            continue;
        }
        if (item.msgOut) {
            const UBX::MsgOutKey family{{item.key}};
            (void) _valset.append(family.port(UBX::MsgOutPort::UART1).id, item.value);
            (void) _valset.append(family.port(UBX::MsgOutPort::USB).id, item.value);
        } else {
            (void) _valset.append(item.key, item.value);
        }
    }
}

bool Protocol::_writeValset(GPSCommandChannel& channel, const UBX::Plan::ValsetBatch& batch)
{
    _load(batch);
    const auto payload = _valset.payload();
    GPSConfigurationStep step{{}, batch.timeout, batch.required()};
    if (payload.empty() || _valsetsRefused()) {
        step.command = UBX::messageName(Msg::CFG_VALSET);
        channel.beginCommand(std::move(step));
        channel.finishCommand(GPSCommandOutcome::Rejected);
        return false;
    }
    return _send(channel, Msg::CFG_VALSET, payload, std::move(step));
}

GPSConfigurationEvidence Protocol::_transactValset(GPSCommandChannel& channel, const UBX::Plan::ValsetBatch& batch)
{
    if (!_writeValset(channel, batch)) {
        return channel.completeCommand(channel.error() == GPSProtocolError::Cancelled ? GPSCommandOutcome::Cancelled : GPSCommandOutcome::TransportError);
    }
    return _awaitValsetAck(channel);
}

GPSConfigurationEvidence Protocol::_awaitValsetAck(GPSCommandChannel& channel)
{
    auto result = _waitForAck(channel, Msg::CFG_VALSET);
    if (result.outcome != GPSCommandOutcome::TimedOut || result.required || _controller.configurationReadbackRequired()) {
        return result;
    }
    // A VALSET acknowledgement does not say which VALSET it answers, so a late one would be taken for the next. The
    // receiver answers in order: the readback reply follows any late reply to this batch, so a late ACK and matching
    // values accept it, a late NAK, other values or a NAK of the readback reject it, and either way nothing of it is
    // left to arrive. Required batches still fail on the timeout.
    result = _verifyValset(channel, {"UBX-CFG-VALSET readback", Plan::REPLY_TIMEOUT, false});
    if (result.outcome == GPSCommandOutcome::ReadbackVerified || result.outcome == GPSCommandOutcome::Rejected) {
        _valsetAckAmbiguous = false;
    }
    return result;
}

GPSConfigurationEvidence Protocol::_readValues(GPSCommandChannel& channel, GPSConfigurationStep step, std::span<const uint32_t> keys, const ConfigurationValues* expected)
{
    auto& controller = _controller;
    std::array<uint8_t, 4 + ConfigurationValues::MAX_KEYS * sizeof(uint32_t)> request{};
    for (size_t i = 0; i < keys.size(); ++i) {
        if (!LittleEndian::write(request, 4 + i * sizeof(uint32_t), keys[i])) {
            channel.beginCommand(step);
            return channel.completeCommand(GPSCommandOutcome::Rejected);
        }
    }
    controller.beginReadback(keys);
    if (!_send(channel, Msg::CFG_VALGET, std::span(request).first(4 + keys.size_bytes()), step)) {
        controller.finishReadback();
        return channel.completeCommand(GPSCommandOutcome::TransportError);
    }
    const auto result = channel.awaitReply([&controller, expected] {
        if (controller.lateRejection() || controller.readbackRejected()) {
            return GPSCommandOutcome::Rejected;
        }
        if (!controller.readbackReady()) {
            return GPSCommandOutcome::Pending;
        }
        return !expected || controller.readback().values == expected->values ? GPSCommandOutcome::ReadbackVerified : GPSCommandOutcome::Rejected;
    });
    controller.finishReadback();
    return result;
}

GPSConfigurationEvidence Protocol::_verifyValset(GPSCommandChannel& channel, GPSConfigurationStep step)
{
    const auto scope = channel.deadlineScope(step.timeout);
    UBX::ConfigurationValueCursor cursor(_valset.entries());
    GPSConfigurationEvidence result;
    while (!cursor.empty()) {
        UBX::ConfigurationValues expected;
        std::array<uint32_t, UBX::ConfigurationValues::MAX_KEYS> keys{};
        while (!cursor.empty() && expected.count < expected.values.size()) {
            const auto entry = cursor.next();
            if (!entry) {
                channel.beginCommand(step);
                return channel.completeCommand(GPSCommandOutcome::Rejected);
            }
            keys[expected.count] = entry->key;
            expected.values[expected.count++] = *entry;
        }
        result = _readValues(channel, step, std::span(keys).first(expected.count), &expected);
        if (result.outcome != GPSCommandOutcome::ReadbackVerified) {
            return result;
        }
    }
    return result;
}

namespace {

QLatin1StringView signature(const GPSFrame& frame)
{
    if (frame.kind == GPSFrameKind::UBX) {
        return QLatin1StringView("UBX frames");
    }
    const std::string_view text = frame.text();
    if (frame.kind != GPSFrameKind::ASCIILine || !text.starts_with("$PUBX,")) {
        return {};
    }
    const auto sentence = NMEA::frame(text);
    return sentence && sentence->hasValidChecksum() ? QLatin1StringView("$PUBX sentences") : QLatin1StringView();
}

}  // namespace

const GPSReceiverFamily FAMILY{
    .type = GPSType::ublox,
    .logCategory = &UBXProtocolLog,
    .stream = {.framers = GPSFrameKind::UBX | GPSFrameKind::RTCM3, .enabled = GPSFrameKind::UBX},
    .baudCandidates = Plan::BAUD_RATES,
    .create = &gpsCreateProtocol<Protocol>,
    .signature = &signature,
};

}  // namespace UBX
