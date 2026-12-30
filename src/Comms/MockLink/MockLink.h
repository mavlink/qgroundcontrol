#pragma once

#include <array>
#include <atomic>
#include <functional>
#include <optional>

#include <QtCore/QElapsedTimer>
#include <QtCore/QList>
#include <QtCore/QMap>
#include <QtCore/QPair>
#include <QtCore/QSet>
#include <QtPositioning/QGeoCoordinate>

#include "BetaflightCustomMode.h"
#include "LinkInterface.h"
#include "MAVLinkEnums.h"
#include "MAVLinkMessageType.h"
#include "MockConfiguration.h"
#include "MockLinkMissionItemHandler.h"
#include "MockLinkPX4Calibration.h"
#include "MockLinkRTK.h"
#include "PX4/px4_custom_mode.h"
#include "QGCMAVLinkTypes.h"
#include "QGCMutex.h"

class MockLinkCamera;
class MockLinkFTP;
class MockLinkGimbal;
class MockLinkWorker;
class MockVideoStreamServer;
class QThread;

class MockLink : public LinkInterface
{
    Q_OBJECT
    friend class MAVLinkSystemIdTest;
    friend class MockLinkFTP;
    friend class StandardModesTest;

public:
    explicit MockLink(SharedLinkConfigurationPtr& config, QObject* parent = nullptr);
    virtual ~MockLink();

    void run1HzTasks();
    void run10HzTasks();
    /// Sends the next messages of each running transfer
    /// @return False when no transfer is left
    bool runTransferBatch();
    void sendStatusTextMessages();
    void sendBootStatusTextMessages();

    bool shouldSendStatusText() const { return _sendStatusText; }

    /// How closely new links imitate a vehicle. Test runs start faster and leave out what gets in their way.
    struct Behavior
    {
        bool sendRcChannels = true;  ///< Off for tests that simulate RC themselves
        int homePositionDelay = 10;  ///< 1 Hz ticks without a home position
        int gpsPositionDelay = 100;  ///< 10 Hz ticks without a GPS position
        int paramsPerBatch = 1;      ///< Parameters of a list sent at each step of the transfer
    };
    static Behavior behavior;

    bool isConnected() const final { return _connected; }
    bool startsInitialConnect() const final { return _initialConnect; }
    void disconnect() final;

    Q_INVOKABLE void setCommLost(bool commLost) { _commLost = commLost; }
    Q_INVOKABLE void simulateConnectionRemoved();

    /// Returns once the worker thread has finished the tasks already under way, so whatever they sent is queued for
    /// its receivers. Must not be called from the worker thread.
    void waitForWorkerIdle();

    quint32 vehicleId() const { return _vehicleSystemId; }
    MAV_AUTOPILOT getFirmwareType() const { return _firmwareType; }

    double vehicleLatitude() const { return _vehicleLatitude; }
    double vehicleLongitude() const { return _vehicleLongitude; }
    double vehicleAltitudeAMSL() const { return _vehicleAltitudeAMSL; }

    /// Configured home position, before the per-vehicle offset applied to the vehicle position
    QGeoCoordinate homeCoordinate() const { return _homeCoordinate; }

    bool signingEnabled() const { return _signingEnabled; }

    /// Sends the specified mavlink message to QGC
    void respondWithMavlinkMessage(const mavlink_message_t& msg);

    /// Sends a STATUSTEXT message to QGC
    ///     @param severity MAV_SEVERITY value
    void sendStatusTextMessage(uint8_t severity, const QString& text);

    /// Replace the periodic calibration tick with explicit steps on the link worker.
    void enableManualCalibration() { _manualCalibration = true; }
    void advanceCalibration(int ticks = 1);

    /// Test API: places the simulated vehicle into the given pose during calibration
    void setCalibrationPose(MockLinkPX4Calibration::Pose pose) const { _mockLinkPX4Calibration->setPose(pose); }

    /// Test API: the simulated PX4 calibration which is running fails and stops, as the firmware does
    bool failCalibration() const { return _mockLinkPX4Calibration->fail(); }

    /// Test API: makes the simulated PX4 barometer calibration report that it has no GPS
    void setBaroCalibrationFails(bool fails) { _baroCalibrationFails = fails; }

    /// Test API: makes the simulated PX4 level horizon calibration report that the vehicle moved
    void setLevelCalibrationFails(bool fails) { _levelCalibrationFails = fails; }

    /// Test API: makes the simulated PX4 gyroscope calibration report that the vehicle moved
    void setGyroCalibrationFails(bool fails) { _gyroCalibrationFails = fails; }

    /// Test API: makes the simulated PX4 refuse the large vehicle compass calibration command, as it does when armed
    void setLargeVehicleCalibrationRejected(bool rejected) { _largeVehicleCalibrationRejected = rejected; }

    /// Test API: makes the simulated vehicle refuse motor tests, as ArduPilot does when its checks fail
    void setMotorTestRejected(bool rejected) { _motorTestRejected = rejected; }

    /// Test API: what a test can change in the simulated vehicle
    struct TestState
    {
        QMap<int, QMap<QString, QVariant>> params;
        uint8_t baseMode = 0;
        uint32_t customMode = 0;
    };
    TestState testState() const { return {_mapParamName2Value, _mavBaseMode, _mavCustomMode}; }

    /// Test API: puts @a state back, ends the failures simulated by MockLink itself and forgets what was received, for a
    /// test fixture which keeps one vehicle for several tests. The FTP server, camera, gimbal, calibration pose and
    /// signing are not touched.
    void restoreTestState(const TestState& state);

    MockLinkFTP* mockLinkFTP() const;
    MockLinkCamera* mockLinkCamera() const { return _mockLinkCamera; }
    MockLinkGimbal* mockLinkGimbal() const { return _mockLinkGimbal; }

    /// Test API: pins the simulated vehicle attitude (degrees) in place of the default sinusoid.
    /// Heading reported by Vehicle::heading() is truncated to whole degrees, so pass integral yaw.
    void setVehicleAttitudeOverrideDeg(float rollDeg, float pitchDeg, float yawDeg);
    void clearVehicleAttitudeOverride();

    /// Set the armed state of the simulated vehicle
    void setArmed(bool armed)
    {
        if (armed) {
            _mavBaseMode |= MAV_MODE_FLAG_SAFETY_ARMED;
        } else {
            _mavBaseMode &= ~MAV_MODE_FLAG_SAFETY_ARMED;
        }
    }
    bool armed() const { return (_mavBaseMode & MAV_MODE_FLAG_SAFETY_ARMED) != 0; }

    /// Sets a failure mode for unit testing
    ///     @param failureMode Type of failure to simulate
    ///     @param failureAckResult Error to send if one the ack error modes
    void setMissionItemFailureMode(MockLinkMissionItemHandler::FailureMode_t failureMode, MAV_MISSION_RESULT failureAckResult) const
    {
        _missionItemHandler->setFailureMode(failureMode, failureAckResult);
    }

    /// Called to send a MISSION_ACK message while the MissionManager is in idle state
    void sendUnexpectedMissionAck(MAV_MISSION_RESULT ackType) const { _missionItemHandler->sendUnexpectedMissionAck(ackType); }

    /// Called to send a MISSION_ITEM message while the MissionManager is in idle state
    void sendUnexpectedMissionItem() const { _missionItemHandler->sendUnexpectedMissionItem(); }

    /// Called to send a MISSION_REQUEST message while the MissionManager is in idle state
    void sendUnexpectedMissionRequest() const { _missionItemHandler->sendUnexpectedMissionRequest(); }

    void sendUnexpectedCommandAck(MAV_CMD command, MAV_RESULT ackResult);

    /// Reset the state of the MissionItemHandler to no items, no transactions in progress.
    void resetMissionItemHandler() const { _missionItemHandler->reset(); }

    /// Test-only: the mission item stored at seq, as written by the GCS
    mavlink_mission_item_int_t missionItem(uint16_t seq) const { return _missionItemHandler->missionItem(seq); }

    /// Test-only: seeds a simple multirotor mission (takeoff, waypoint, RTL) onto the simulated vehicle.
    void loadSimpleMultirotorMission() const { _missionItemHandler->loadSimpleMultirotorMission(); }

    /// Returns the filename for the simulated log file. Only available after a download is requested.
    QString logDownloadFile() const
    {
        QGCMutexLocker locker(_logDownloadMutex);
        return _logDownloadFilename;
    }

    /// Vehicle-side channel used to encode outgoing (mock vehicle -> QGC) messages. Signing state lives here.
    uint8_t outgoingMavlinkChannel() const { return _outgoingMavlinkChannel; }

    void clearReceivedMavCommandCounts()
    {
        _receivedMavCommandCountMap.clear();
        _receivedMavCommandByCompCountMap.clear();
        _lastReceivedMavCommandMap.clear();
        _receivedRequestMessageByCompAndMsgCountMap.clear();
    }
    int receivedMavCommandCount(MAV_CMD command) const { return _receivedMavCommandCountMap.value(command, 0); }
    int receivedMavCommandCount(MAV_CMD command, int compId) const { return _receivedMavCommandByCompCountMap.value(command).value(compId, 0); }
    bool lastReceivedMavCommand(MAV_CMD command, mavlink_message_t& message) const
    {
        const auto it = _lastReceivedMavCommandMap.constFind(command);
        if (it == _lastReceivedMavCommandMap.cend()) {
            return false;
        }
        message = it.value();
        return true;
    }
    int receivedRequestMessageCount(int compId, int messageId) const { return _receivedRequestMessageByCompAndMsgCountMap.value(compId).value(messageId, 0); }
    void clearReceivedRequestMessageCounts()
    {
        _receivedRequestMessageCountMap.clear();
        _receivedRequestMessageByCompAndMsgCountMap.clear();
    }
    int receivedRequestMessageCount(uint32_t messageId) const { return _receivedRequestMessageCountMap.value(messageId, 0); }
    void clearReceivedMavlinkMessageCounts()
    {
        _receivedMavlinkMessageCountMap.clear();
        _lastReceivedMavlinkMessageMap.clear();
        _hashCheckRequestCount = 0;
        _missionItemHandler->clearRequestListCounts();
    }
    int receivedMavlinkMessageCount(uint32_t messageId) const { return _receivedMavlinkMessageCountMap.value(messageId, 0); }
    /// Returns the last received message with the given id. Returns false if none received.
    bool lastReceivedMavlinkMessage(uint32_t messageId, mavlink_message_t& message) const
    {
        if (!_lastReceivedMavlinkMessageMap.contains(messageId)) {
            return false;
        }
        message = _lastReceivedMavlinkMessageMap.value(messageId);
        return true;
    }
    void setBlockedPlanLists(const QList<MAV_MISSION_TYPE>& types) const { _missionItemHandler->setBlockedPlanLists(types); }
    int receivedMissionRequestListCount(MAV_MISSION_TYPE type) const { return _missionItemHandler->requestListCount(type); }

    /// Unit test support: bumps the AVAILABLE_MODES_MONITOR sequence number, which unlocks the
    /// delayed flight mode and causes QGC to re-query standard modes.
    void bumpAvailableModesMonitorSequence() { ++_availableModesMonitorSeqNumber; }

    /// Unit test support: change the AVAILABLE_MODES sequence immediately before sending this index.
    void setAvailableModesSequenceBumpAtIndex(uint8_t index, bool repeat = false)
    {
        _availableModesSequenceBumpAtIndex = index;
        _availableModesSequenceBumpRepeatedly = repeat;
    }

    /// Unit test support: sends every vehicle->QGC message twice, as when two links receive the same traffic.
    void setDuplicateResponses(bool duplicate) { _duplicateResponses = duplicate; }

    enum RequestMessageFailureMode_t
    {
        FailRequestMessageNone,
        FailRequestMessageCommandAcceptedMsgNotSent,
        FailRequestMessageCommandUnsupported,
        FailRequestMessageCommandNoResponse,
    };
    void setRequestMessageFailureMode(RequestMessageFailureMode_t failureMode) { _requestMessageFailureMode = failureMode; }

    /// Block or unblock REQUEST_MESSAGE responses for a specific message ID.
    /// When blocked, MockLink silently drops the request (no ACK, no message).
    void setRequestMessageNoResponse(uint32_t messageId, bool noResponse = true)
    {
        QGCMutexLocker locker(_requestMessageNoResponseMutex);
        if (noResponse) {
            _requestMessageNoResponseIds.insert(messageId);
        } else {
            _requestMessageNoResponseIds.remove(messageId);
        }
    }

    /// Ignore MAV_CMD_SET_MESSAGE_INTERVAL requests for a specific message ID, as if the command were lost.
    void setSetMessageIntervalNoAck(uint16_t messageId, bool noAck = true)
    {
        QGCMutexLocker locker(_setMessageIntervalMutex);
        if (noAck) {
            _setMessageIntervalNoAckIds.insert(messageId);
        } else {
            _setMessageIntervalNoAckIds.remove(messageId);
        }
    }

    /// Answer MAV_CMD_SET_MESSAGE_INTERVAL requests for a specific message ID with this result, rather than
    /// accepting only the messages MockLink streams.
    void setSetMessageIntervalResult(uint16_t messageId, MAV_RESULT result)
    {
        QGCMutexLocker locker(_setMessageIntervalMutex);
        _setMessageIntervalResults.insert(messageId, result);
    }

    /// Answer MAV_CMD_REQUEST_MESSAGE for MESSAGE_INTERVAL with the interval last accepted for the message.
    /// Otherwise MockLink reports MESSAGE_INTERVAL as unsupported.
    void setReportMessageIntervals(bool report)
    {
        QGCMutexLocker locker(_setMessageIntervalMutex);
        _reportMessageIntervals = report;
    }

    enum ParamSetFailureMode_t
    {
        FailParamSetNone,               ///< Normal behavior
        FailParamSetNoAck,              ///< Do not send PARAM_VALUE ack
        FailParamSetFirstAttemptNoAck,  ///< Skip ack on first attempt, respond to retry
        FailParamSetParamError,         ///< Respond with PARAM_ERROR (VALUE_OUT_OF_RANGE) instead of PARAM_VALUE
    };
    void setParamSetFailureMode(ParamSetFailureMode_t mode)
    {
        _paramSetFailureMode = mode;
        _paramSetFailureFirstAttemptPending = (mode == FailParamSetFirstAttemptNoAck);
    }

    enum ParamRequestReadFailureMode_t
    {
        FailParamRequestReadNone,                    ///< Normal behavior
        FailParamRequestReadNoResponse,              ///< Do not respond to PARAM_REQUEST_READ
        FailParamRequestReadFirstAttemptNoResponse,  ///< Skip response on first attempt, respond to retry
        FailParamRequestReadParamError,              ///< Respond with PARAM_ERROR (DOES_NOT_EXIST) instead of PARAM_VALUE
    };
    void setParamRequestReadFailureMode(ParamRequestReadFailureMode_t mode)
    {
        _paramRequestReadFailureMode = mode;
        _paramRequestReadFailureFirstAttemptPending = (mode == FailParamRequestReadFirstAttemptNoResponse);
    }

    void setHashCheckNoResponse(bool noResponse) { _hashCheckNoResponse = noResponse; }

    /// Controls whether SYS_AUTOSTART is also reset when a MAV_CMD_PREFLIGHT_STORAGE
    /// param1=2 (reset params to defaults) command is received. Defaults to false so
    /// the simulated airframe doesn't change.
    void setResetSysAutostartOnParamReset(bool reset) { _resetSysAutostartOnParamReset = reset; }

    void setStorageCommandNoAck(bool noAck) { _storageCommandNoAck = noAck; }

    /// Returns the number of standalone PARAM_REQUEST_READ requests for _HASH_CHECK received
    int hashCheckRequestCount() const { return _hashCheckRequestCount; }
    /// Index-based PARAM_REQUEST_READs received, in arrival order: (componentId, paramIndex)
    QList<QPair<int, int>> paramRequestReadIndexLog() const { return _paramRequestReadIndexLog; }

    /// Target component of each PARAM_REQUEST_LIST received, in arrival order
    QList<int> paramRequestListTargetLog() const { return _paramRequestListTargetLog; }

    /// What MockLink sends in batches after a request
    enum class Transfer
    {
        ParameterList,
        StandardModes,
        LogData,
    };
    /// False once the last message is sent, or when the transfer is cancelled
    bool transferInProgress(Transfer transfer) const;
    /// Batches sent since the link was made, which stays the same while no transfer is running
    int transferBatchCount() const { return _transferBatchCount; }

    /// Change a float parameter value directly on MockLink (for testing cache invalidation)
    void setMockParamValue(int componentId, const QString& paramName, float value);

    /// Simulates ArduPilot streaming MAG_CAL_REPORT(MAG_CAL_FAILED) after a failed onboard
    /// compass cal. Like real ArduPilot, the failed report keeps streaming until
    /// MAV_CMD_DO_CANCEL_MAG_CAL is received; MAV_CMD_DO_START_MAG_CAL does not stop it.
    void startAPMStaleFailedMagCalReportStreaming();

    /// Returns true while the stale failed MAG_CAL_REPORT stream is active
    bool apmStaleFailedMagCalReportStreamingActive() const;

    /// When enabled, MAV_CMD_DO_START_MAG_CAL is rejected with MAV_RESULT_FAILED
    /// instead of starting the compass cal simulation.
    void setAPMMagCalStartFailureMode(bool fail) { _apmMagCalStartFailureMode = fail; }

    enum TakeoffFailureMode_t
    {
        FailTakeoffNone,        ///< Normal behavior
        FailTakeoffRejected,    ///< MAV_RESULT_TEMPORARILY_REJECTED, as PX4 sends when it cannot enter Takeoff
        FailTakeoffNoResponse,  ///< Do not ack MAV_CMD_NAV_TAKEOFF
    };

    void setTakeoffFailureMode(TakeoffFailureMode_t mode) { _takeoffFailureMode = mode; }

    /// Result for MAV_CMD_PREFLIGHT_REBOOT_SHUTDOWN with REBOOT_SHUTDOWN_ACTION_REBOOT_TO_ROM_BOOTLOADER. The default,
    /// MAV_RESULT_UNSUPPORTED, is what firmware without it sends. std::nullopt sends no ack, like a vehicle which
    /// resets before it can reply.
    void setRebootToRomBootloaderResult(std::optional<MAV_RESULT> result) { _rebootToRomBootloaderResult = result; }

    /// Result for ArduPilot's legacy form of it: MAV_CMD_PREFLIGHT_REBOOT_SHUTDOWN with the
    /// VehicleTypes::kApmLegacyRomBootloaderParam values. std::nullopt sends no ack.
    void setRebootToRomBootloaderLegacyResult(std::optional<MAV_RESULT> result) { _rebootToRomBootloaderLegacyResult = result; }

    /// Change an int32 parameter value directly on MockLink. Used to simulate the
    /// firmware storing calibration results (e.g. CAL_MAG0_ID).
    void setInt32ParamValue(int componentId, const QString& paramName, int32_t value) { _mapParamName2Value[componentId][paramName] = QVariant::fromValue(value); }

    /// Change a float parameter value directly on MockLink, like setInt32ParamValue
    void setFloatParamValue(int componentId, const QString& paramName, float value) { _mapParamName2Value[componentId][paramName] = QVariant::fromValue(value); }

    /// Returns the current MockLink-side value of a parameter, including PX4 unused parameters. Used by unit
    /// tests to verify that PARAM_SET writes reached the simulated firmware.
    QVariant paramValue(int componentId, const QString& paramName) const;

    /// Override the OPEN_DRONE_ID_ARM_STATUS the simulated RID device sends at 1Hz, sending the new status
    /// immediately when connected. status is a MAV_ODID_ARM_STATUS value.
    void setRemoteIDArmStatus(uint8_t status, const QString& error);

    /// Sets the MAV_SYS_STATUS_PREARM_CHECK enabled and health bits in the 1Hz SYS_STATUS, sending the new status
    /// immediately when connected
    void setPrearmCheck(bool enabled, bool passed);

    /// Parameter file loaded for an ArduPilot vehicle: the newest SITL parameter set no newer than @p firmwareVersion,
    /// else the oldest. A null or 0.0.0 version gives the newest set.
    static QString apmParamFile(MAV_TYPE vehicleType, const QVersionNumber& firmwareVersion);

    /// ArduPilot releases with a parameter set for the vehicle type, newest first
    static QStringList apmParamSetVersions(MAV_TYPE vehicleType);

    static MockLink* startPX4MockLink(MockConfiguration::Options options = MockConfiguration::OptionNone,
                                      MockConfiguration::FailureMode_t failureMode = MockConfiguration::FailNone,
                                      MockConfiguration::VideoStreamType videoStreamType = MockConfiguration::VideoStreamNone);
    /// Starts a MockLink from a fully caller-configured MockConfiguration (ownership transfers to LinkManager)
    static MockLink* startMockLink(MockConfiguration* mockConfig) { return _startMockLink(mockConfig); }
    static MockLink* startPX4MockLinkWithMission(MockConfiguration::Options options = MockConfiguration::OptionNone,
                                                 MockConfiguration::FailureMode_t failureMode = MockConfiguration::FailNone);
    static MockLink* startBetaflightMockLink(MockConfiguration::Options options = MockConfiguration::OptionNone,
                                             MockConfiguration::FailureMode_t failureMode = MockConfiguration::FailNone);
    static MockLink* startGenericMockLink(MockConfiguration::Options options = MockConfiguration::OptionNone,
                                          MockConfiguration::FailureMode_t failureMode = MockConfiguration::FailNone,
                                          MockConfiguration::VideoStreamType videoStreamType = MockConfiguration::VideoStreamNone);
    static MockLink* startNoInitialConnectMockLink(MockConfiguration::Options options = MockConfiguration::OptionNone,
                                                   MockConfiguration::FailureMode_t failureMode = MockConfiguration::FailNone);
    static MockLink* startAPMArduCopterMockLink(MockConfiguration::Options options = MockConfiguration::OptionNone,
                                                MockConfiguration::FailureMode_t failureMode = MockConfiguration::FailNone,
                                                MockConfiguration::VideoStreamType videoStreamType = MockConfiguration::VideoStreamNone);
    static MockLink* startAPMArduPlaneMockLink(MockConfiguration::Options options = MockConfiguration::OptionNone,
                                               MockConfiguration::FailureMode_t failureMode = MockConfiguration::FailNone,
                                               MockConfiguration::VideoStreamType videoStreamType = MockConfiguration::VideoStreamNone);
    static MockLink* startAPMArduSubMockLink(MockConfiguration::Options options = MockConfiguration::OptionNone,
                                             MockConfiguration::FailureMode_t failureMode = MockConfiguration::FailNone,
                                             MockConfiguration::VideoStreamType videoStreamType = MockConfiguration::VideoStreamNone);
    static MockLink* startAPMArduRoverMockLink(MockConfiguration::Options options = MockConfiguration::OptionNone,
                                               MockConfiguration::FailureMode_t failureMode = MockConfiguration::FailNone,
                                               MockConfiguration::VideoStreamType videoStreamType = MockConfiguration::VideoStreamNone);

    /// Thread-safe snapshot of the video stream actually being served (VideoStreamNone/empty
    /// when none is served). Safe to call from the worker thread while _connect()/disconnect()
    /// mutate the served state on the main thread. MockLinkCamera advertises
    /// VIDEO_STREAM_INFORMATION consistent with this snapshot.
    void servedVideoStream(MockConfiguration::VideoStreamType& type, QString& uri) const;

    /// Whether the simulated camera @p compId transmits its stream @p streamId, as MAV_CMD_VIDEO_START_STREAMING and
    /// MAV_CMD_VIDEO_STOP_STREAMING left it. False without a simulated camera.
    bool cameraStreamTransmitted(uint8_t compId, uint8_t streamId) const;

    /// Video stream type the configuration requested (immutable after construction).
    MockConfiguration::VideoStreamType requestedVideoStreamType() const { return _requestedVideoStreamType; }

    // Special commands for testing Vehicle::sendMavCommandWithHandler
    static constexpr MAV_CMD MAV_CMD_MOCKLINK_ALWAYS_RESULT_ACCEPTED = MAV_CMD_USER_1;
    static constexpr MAV_CMD MAV_CMD_MOCKLINK_ALWAYS_RESULT_FAILED = MAV_CMD_USER_2;
    static constexpr MAV_CMD MAV_CMD_MOCKLINK_SECOND_ATTEMPT_RESULT_ACCEPTED = MAV_CMD_USER_3;
    static constexpr MAV_CMD MAV_CMD_MOCKLINK_SECOND_ATTEMPT_RESULT_FAILED = MAV_CMD_USER_4;
    static constexpr MAV_CMD MAV_CMD_MOCKLINK_NO_RESPONSE = MAV_CMD_USER_5;
    static constexpr MAV_CMD MAV_CMD_MOCKLINK_NO_RESPONSE_NO_RETRY = static_cast<MAV_CMD>(MAV_CMD_USER_5 + 1);
    static constexpr MAV_CMD MAV_CMD_MOCKLINK_RESULT_IN_PROGRESS_ACCEPTED = static_cast<MAV_CMD>(MAV_CMD_USER_5 + 2);
    static constexpr MAV_CMD MAV_CMD_MOCKLINK_RESULT_IN_PROGRESS_FAILED = static_cast<MAV_CMD>(MAV_CMD_USER_5 + 3);
    static constexpr MAV_CMD MAV_CMD_MOCKLINK_RESULT_IN_PROGRESS_NO_ACK = static_cast<MAV_CMD>(MAV_CMD_USER_5 + 4);

signals:
    void writeBytesQueuedSignal(const QByteArray& bytes);
    void highLatencyTransmissionEnabledChanged(bool highLatencyTransmissionEnabled);
    /// Emitted for every MAV_CMD_PREFLIGHT_REBOOT_SHUTDOWN received
    void rebootShutdownCommandReceived(float param1, float param2, float param3, float param4);

private slots:
    /// Called when QGC wants to write bytes to the MAV
    void _writeBytes(const QByteArray& bytes) final;
    void _writeBytesQueued(const QByteArray& bytes);

private:
    typedef struct
    {
        const char* name;
        uint8_t standard_mode;
        uint32_t custom_mode;
        bool canBeSet;
        bool advanced;
    } FlightMode_t;

    bool _connect() final;
    bool _allocateMavlinkChannel(MAVLinkChannelPool& channels, SigningKeyStore& keys) final;
    void _freeMavlinkChannel(MAVLinkChannelPool& channels) final;

    bool _incomingMavlinkChannelIsSet() const;
    bool _outgoingMavlinkChannelIsSet() const;

    void _loadParams();
    void _resetParamsToDefaults();
    void _applyAPMFreshFlashState();

    /// Convert from a parameter variant to the float value from mavlink_param_union_t
    float _floatUnionForParam(int componentId, const QString& paramName);
    uint32_t _computeParamHash(int componentId) const;
    void _setParamFloatUnionIntoMap(int componentId, const QString& paramName, float paramFloat);

    /// Handle incoming bytes which are meant to be interpreted by the NuttX shell
    void _handleIncomingNSHBytes(const char* bytes, int cBytes);
    /// Handle incoming bytes which are meant to be handled by the mavlink protocol
    void _handleIncomingMavlinkBytes(const uint8_t* bytes, int cBytes);
    /// Updates counters for received mavlink messages and commands
    void _updateIncomingMessageCounts(const mavlink_message_t& msg);
    void _handleIncomingMavlinkMsg(const mavlink_message_t& msg);
    void _handleHeartBeat(const mavlink_message_t& msg);
    void _handleSetMode(const mavlink_message_t& msg);
    void _handleParamRequestList(const mavlink_message_t& msg);
    void _handleParamSet(const mavlink_message_t& msg);
    void _handleParamRequestRead(const mavlink_message_t& msg);
    bool _shouldSkipParamSend(int componentId, const QString& paramName, int paramIndex) const;
    bool _shouldSkipParamRead(int componentId, const QString& paramName, int paramIndex);
    bool _hasNonDefaultParamComponent() const;
    void _handleFTP(const mavlink_message_t& msg);
    void _handleCommandLong(const mavlink_message_t& msg);
    void _handleCommandInt(const mavlink_message_t& msg);
    void _handleInProgressCommandLong(const mavlink_command_long_t& request);
    void _handleCommandLongSetMessageInterval(const mavlink_command_long_t& request, bool& acccepted);
    void _handleManualControl(const mavlink_message_t& msg);
    void _handleRCChannelsOverride(const mavlink_message_t& msg);
    void _handlePreFlightCalibration(const mavlink_command_long_t& request);
    void _handleTakeoff(const mavlink_command_long_t& request);
    void _handleLogRequestList(const mavlink_message_t& msg);
    void _handleLogErase(const mavlink_message_t& msg);
    void _handleLogRequestData(const mavlink_message_t& msg);
    void _handleLogRequestEnd(const mavlink_message_t& msg);
    void _handleParamMapRC(const mavlink_message_t& msg);
    void _handleSetupSigning(const mavlink_message_t& msg);
    void _sendParamError(int componentId, const char* paramId, int16_t paramIndex, uint8_t errorCode);
    void _sendPX4UnusedParamValue(const QString& paramName);
    void _handleRequestMessage(const mavlink_command_long_t& request, bool& accepted, bool& noAck);
    void _handleRequestMessageAutopilotVersion(const mavlink_command_long_t& request, bool& accepted);
    void _handleRequestMessageDebug(const mavlink_command_long_t& request, bool& accepted, bool& noAck);
    void _handleRequestMessageAvailableModes(const mavlink_command_long_t& request, bool& accepted);
    void _handleRequestMessageMessageInterval(const mavlink_command_long_t& request, bool& accepted);

    void _sendHeartBeat();
    void _sendCompanionHeartBeat();
    void _sendHighLatency2();
    void _sendHomePosition();
    void _sendGpsRawInt();
    void _sendGlobalPositionInt();
    void _sendExtendedSysState();
    void _sendVibration();
    void _sendSysStatus();
    void _sendBatteryStatus();
    void _sendNamedValueFloats();
    void _sendDistanceSensors();
    void _sendChunkedStatusText(uint16_t chunkId, bool missingChunks);
    void _sendStatusTextMessages();
    void _respondWithAutopilotVersion();
    void _sendRCChannels();
    void _sendADSBVehicles();
    void _sendGeneralMetaData();
    void _sendRemoteIDArmStatus();
    /// Queues send onto the worker thread, where it runs only while connected over a normal-latency link
    void _runOnWorkerWhenConnected(const std::function<void()>& send);
    void _sendEscInfo();
    void _sendEscStatus();
    void _sendRadioStatus();
    void _sendAvailableModesMonitor();
    void _sendAttitudeQuaternion();
    void _sendAttitudeTarget();
    void _sendLocalPositionNed();
    void _sendPositionTargetLocalNed();

    /// Call after setting up the state of a transfer
    void _startTransfers();
    void _cancelTransfers();
    void _endParamRequestList() QGC_REQUIRES(_paramRequestListMutex);
    void _paramRequestListWorker();
    void _logDownloadWorker();
    void _availableModesWorker();
    void _calibrationTick();
    void _apmCompassCalWorker();
    void _apmAccelCalWorker();
    void _sendAvailableMode(uint8_t modeIndexOneBased);
    int _availableModesCount() const;
    void _moveADSBVehicle(int vehicleIndex);

    static MockLink* _startMockLinkWorker(const QString& configName, MAV_AUTOPILOT firmwareType, MAV_TYPE vehicleType, MockConfiguration::Options options,
                                          MockConfiguration::FailureMode_t failureMode, MockConfiguration::VideoStreamType videoStreamType = MockConfiguration::VideoStreamNone);
    static MockLink* _startMockLink(MockConfiguration* mockConfig);
    /// The next automatic vehicle ID, starting over at the end of the range and never QGC's own.
    /// @param increment false to give the next vehicle the same ID
    static quint32 _allocateSystemId(bool increment);

    void _startVideoStreamServer();
    void _stopVideoStreamServer();

    /// Creates a file with random contents of the specified size.
    /// @return Fully qualified path to created file
    static QString _createRandomFile(uint32_t byteCount);
    QString _createLogContentsFile(const QString& logName);

    QThread* _workerThread = nullptr;
    MockLinkWorker* _worker = nullptr;

    const MockConfiguration* _mockConfig = nullptr;
    const MAV_AUTOPILOT _firmwareType = MAV_AUTOPILOT_PX4;
    const MAV_TYPE _vehicleType = MAV_TYPE_QUADROTOR;
    const bool _sendStatusText = false;
    const bool _apmStartFreshParams = false;
    const bool _enableCamera = false;
    const bool _enableGimbal = false;
    const bool _enableProximity = false;
    const bool _enableADSB = _mockConfig->enableADSB();
    const MockConfiguration::FailureMode_t _failureMode = MockConfiguration::FailNone;
    const bool _stayMavlinkV1 = false;                             ///< Test-only: never upgrade outgoing traffic to MAVLink v2
    const bool _ftpCapability = false;                             ///< Test-only: advertise MAV_PROTOCOL_CAPABILITY_FTP
    const bool _sendRadioStatusEnabled = true;                     ///< Stream RADIO_STATUS at 1Hz (marks the link as a radio link)
    const bool _companionParams = _mockConfig->companionParams();  ///< Test-only: companion param component
    const bool _initialConnect = _mockConfig->initialConnect();    ///< Test-only: the vehicle skips the connect sequence
    const quint32 _vehicleSystemId = 0;
    const QGeoCoordinate _homeCoordinate = MockConfiguration::homeCoordinate(_mockConfig->homeLocationEnum());
    const double _defaultVehicleLatitude = _homeCoordinate.latitude();
    const double _defaultVehicleLongitude = _homeCoordinate.longitude();
    const double _defaultVehicleHomeAltitude = _homeCoordinate.altitude();
    const double _vehicleLatitude = 0.0;
    const double _vehicleLongitude = 0.0;
    // These are just set for reporting the fields in _respondWithAutopilotVersion()
    // and ensuring that the Vehicle reports the fields in Vehicle::firmwareBoardVendorId etc.
    // They do not control any mock simulation (and it is up to the Custom build to do that).
    const uint16_t _boardVendorId = 0;
    const uint16_t _boardProductId = 0;
    const QVersionNumber _firmwareVersion;
    MockLinkMissionItemHandler* const _missionItemHandler = nullptr;
    MockLinkCamera* const _mockLinkCamera = nullptr;
    MockLinkGimbal* const _mockLinkGimbal = nullptr;
    MockLinkRTK _mockLinkRTK;
    MockLinkPX4Calibration* const _mockLinkPX4Calibration = nullptr;
    std::atomic<bool> _manualCalibration = false;
    std::atomic<bool> _baroCalibrationFails = false;
    std::atomic<bool> _levelCalibrationFails = false;
    std::atomic<bool> _gyroCalibrationFails = false;
    std::atomic<bool> _largeVehicleCalibrationRejected = false;
    std::atomic<bool> _motorTestRejected = false;
    MockLinkFTP* const _mockLinkFTP = nullptr;

    // Written by test thread, read by worker thread in _sendAttitudeQuaternion; one lock so a frame never mixes old and new angles
    struct AttitudeOverride
    {
        bool enabled = false;
        float rollRad = 0.0f;
        float pitchRad = 0.0f;
        float yawRad = 0.0f;
    };
    mutable QGCMutex _attitudeOverrideMutex;
    AttitudeOverride _attitudeOverride QGC_GUARDED_BY(_attitudeOverrideMutex);

    const MockConfiguration::VideoStreamType _requestedVideoStreamType = MockConfiguration::VideoStreamNone;
    MockVideoStreamServer* _videoStreamServer = nullptr;
    // Served state is written on the connect/disconnect thread and read from the worker
    // thread (MockLinkCamera), so it is guarded by _videoStreamMutex.
    mutable QGCMutex _videoStreamMutex;
    MockConfiguration::VideoStreamType _servedVideoStreamType QGC_GUARDED_BY(_videoStreamMutex) = MockConfiguration::VideoStreamNone;
    QString _videoStreamUri QGC_GUARDED_BY(_videoStreamMutex);

    uint8_t _incomingMavlinkChannel = MAVLinkChannelPool::InvalidChannel;
    QGCMutex _incomingMavlinkMutex;
    /// Outgoing (vehicle-side) channel; signing state lives here, decoupled from QGC's incoming parser channel.
    uint8_t _outgoingMavlinkChannel = MAVLinkChannelPool::InvalidChannel;

    mavlink_signing_t _mockSigning{};
    mavlink_signing_streams_t _mockSigningStreams{};

    bool _connected = false;
    bool _inNSH = false;

    uint8_t _mavBaseMode = MAV_MODE_FLAG_MANUAL_INPUT_ENABLED | MAV_MODE_FLAG_CUSTOM_MODE_ENABLED;
    uint32_t _mavCustomMode = PX4CustomMode::MANUAL;

    QElapsedTimer _runningTime;
    static constexpr int32_t _batteryMaxTimeRemaining = 15 * 60;
    int8_t _battery1PctRemaining = 100;
    int32_t _battery1TimeRemaining = _batteryMaxTimeRemaining;
    MAV_BATTERY_CHARGE_STATE _battery1ChargeState = MAV_BATTERY_CHARGE_STATE_OK;
    int8_t _battery2PctRemaining = 100;
    int32_t _battery2TimeRemaining = _batteryMaxTimeRemaining;
    MAV_BATTERY_CHARGE_STATE _battery2ChargeState = MAV_BATTERY_CHARGE_STATE_OK;

    double _vehicleAltitudeAMSL = _defaultVehicleHomeAltitude;
    std::atomic<bool> _commLost = false;
    static constexpr uint8_t _prearmCheckEnabled = 1 << 0;
    static constexpr uint8_t _prearmCheckPassed = 1 << 1;
    std::atomic<uint8_t> _prearmCheck = 0;  ///< One atomic so SYS_STATUS never sees half of a setPrearmCheck() update
    std::atomic<bool> _duplicateResponses = false;
    std::atomic<TakeoffFailureMode_t> _takeoffFailureMode = FailTakeoffNone;
    std::optional<MAV_RESULT> _rebootToRomBootloaderResult = MAV_RESULT_UNSUPPORTED;
    std::optional<MAV_RESULT> _rebootToRomBootloaderLegacyResult = MAV_RESULT_ACCEPTED;
    bool _mavlinkV2Upgraded = false;  ///< True once outgoing traffic has switched from v1 to v2
    bool _signingEnabled = false;
    bool _highLatencyTransmissionEnabled = true;

    int _sendHomePositionDelayCount = behavior.homePositionDelay;
    int _sendGPSPositionDelayCount = behavior.gpsPositionDelay;
    uint64_t _gpsRawIntTimeTick = 0;          ///< Stands in for GPS_RAW_INT's timestamp
    uint32_t _globalPositionIntTimeTick = 0;  ///< Stands in for GLOBAL_POSITION_INT's timestamp

    int _currentParamRequestListComponentIndex QGC_GUARDED_BY(_paramRequestListMutex) =
        -1;                                                                              ///< Current component index for param request list workflow, -1 for no request in progress
    int _currentParamRequestListParamIndex QGC_GUARDED_BY(_paramRequestListMutex) = -1;  ///< Current parameter index for param request list workflow
    QList<int> _paramRequestListComponentIds QGC_GUARDED_BY(_paramRequestListMutex);     ///< Cached component IDs for param list iteration (avoids repeated keys() calls)
    QStringList _paramRequestListParamNames QGC_GUARDED_BY(_paramRequestListMutex);      ///< Cached param names for current component (avoids repeated keys() calls)
    /// Protects _paramRequestListComponentIds and _paramRequestListParamNames from race conditions between:
    ///   - Main thread: _handleParamRequestList() modifying cache on incoming MAV_CMD_PARAM_REQUEST_LIST
    ///   - Worker thread: _paramRequestListWorker() reading cache for each batch
    mutable QGCMutex _paramRequestListMutex;

    // Mavlink standard modes worker information
    int _availableModesWorkerNextModeIndex QGC_GUARDED_BY(_availableModesWorkerMutex) = 0;  ///< 0: inactive; otherwise the next one-based streaming index
    /// Protects _availableModesWorkerNextModeIndex from check-then-set and read-modify-write races:
    ///   - Main thread: _handleRequestMessageAvailableModes() checking/starting a stream
    ///   - Worker thread: _availableModesWorker() incrementing index for each batch
    mutable QGCMutex _availableModesWorkerMutex;
    /// Sequence number sent in AVAILABLE_MODES_MONITOR. Written from the test (main) thread via
    /// bumpAvailableModesMonitorSequence, read from the worker thread.
    std::atomic<uint8_t> _availableModesMonitorSeqNumber = 0;
    std::atomic<uint8_t> _availableModesSequenceBumpAtIndex = 0;
    std::atomic<bool> _availableModesSequenceBumpRepeatedly = false;

    QString _logDownloadFilename QGC_GUARDED_BY(_logDownloadMutex);             ///< Filename for log download which is in progress
    bool _logsErased = false;                                                   ///< Set by LOG_ERASE, LOG_REQUEST_LIST reports no logs
    uint16_t _logDownloadId QGC_GUARDED_BY(_logDownloadMutex) = 0;              ///< Log id being served, echoed in LOG_DATA
    uint32_t _logDownloadSize QGC_GUARDED_BY(_logDownloadMutex) = 0;            ///< Size of the log being served
    uint32_t _logDownloadCurrentOffset QGC_GUARDED_BY(_logDownloadMutex) = 0;   ///< Current offset we are sending from
    uint32_t _logDownloadBytesRemaining QGC_GUARDED_BY(_logDownloadMutex) = 0;  ///< Number of bytes still to send, 0 = send inactive
    /// Protects log download state from race conditions between:
    ///   - Main thread: _handleLogRequestData() writing offset/count when new request arrives
    ///   - Worker thread: _logDownloadWorker() reading/modifying offset/remaining for each batch
    mutable QGCMutex _logDownloadMutex;
    std::atomic<int> _transferBatchCount = 0;

    RequestMessageFailureMode_t _requestMessageFailureMode = FailRequestMessageNone;
    mutable QGCMutex _requestMessageNoResponseMutex;
    QSet<uint32_t> _requestMessageNoResponseIds QGC_GUARDED_BY(_requestMessageNoResponseMutex);
    mutable QGCMutex _setMessageIntervalMutex;
    QSet<uint16_t> _setMessageIntervalNoAckIds QGC_GUARDED_BY(_setMessageIntervalMutex);
    QHash<uint16_t, MAV_RESULT> _setMessageIntervalResults QGC_GUARDED_BY(_setMessageIntervalMutex);
    QHash<uint16_t, int32_t> _acceptedMessageIntervalsUs QGC_GUARDED_BY(_setMessageIntervalMutex);
    bool _reportMessageIntervals = false;
    ParamSetFailureMode_t _paramSetFailureMode = FailParamSetNone;
    bool _paramSetFailureFirstAttemptPending = false;
    ParamRequestReadFailureMode_t _paramRequestReadFailureMode = FailParamRequestReadNone;
    bool _paramRequestReadFailureFirstAttemptPending = false;
    bool _hashCheckNoResponse = false;
    int _hashCheckRequestCount = 0;
    QList<QPair<int, int>> _paramRequestReadIndexLog;
    QList<int> _paramRequestListTargetLog;
    bool _paramRequestListHashCheckSent = false;
    bool _resetSysAutostartOnParamReset = false;
    std::atomic<bool> _storageCommandNoAck = false;

    // Periodic OPEN_DRONE_ID_ARM_STATUS content (overridable via setRemoteIDArmStatus).
    // Written by the test (main) thread, read by the 1Hz worker: guarded by _remoteIDArmStatusMutex.
    QGCMutex _remoteIDArmStatusMutex;
    uint8_t _remoteIDArmStatus QGC_GUARDED_BY(_remoteIDArmStatusMutex) = MAV_ODID_ARM_STATUS_GOOD_TO_ARM;
    QString _remoteIDArmStatusError QGC_GUARDED_BY(_remoteIDArmStatusMutex) = QStringLiteral("No Error");

    // APM compass calibration worker state
    // Protects _apmCompassCalProgress: main thread writes 0 to start/stop,
    // worker thread reads/increments each 100ms tick.
    mutable QGCMutex _apmCompassCalMutex;
    int _apmCompassCalProgress QGC_GUARDED_BY(_apmCompassCalMutex) = -1;  ///< -1 = inactive, 0-100 = progress pct
    bool _apmStaleFailedMagCalReportStreaming = false;                    ///< Streaming MAG_CAL_REPORT(FAILED) from a previous failed cal
    bool _apmMagCalStartFailureMode = false;                              ///< Reject MAV_CMD_DO_START_MAG_CAL with MAV_RESULT_FAILED

    // APM accel calibration worker state
    // Protects _apmAccelCalPos: main thread writes the starting pos,
    // worker thread reads and advances through the sequence.
    QGCMutex _apmAccelCalMutex;
    /// Each position the firmware sends to QGC in sequence
    static constexpr ACCELCAL_VEHICLE_POS kAPMAccelCalPosSequence[] = {
        ACCELCAL_VEHICLE_POS_LEVEL, ACCELCAL_VEHICLE_POS_LEFT, ACCELCAL_VEHICLE_POS_RIGHT, ACCELCAL_VEHICLE_POS_NOSEDOWN, ACCELCAL_VEHICLE_POS_NOSEUP, ACCELCAL_VEHICLE_POS_BACK,
    };
    int _apmAccelCalPosIndex QGC_GUARDED_BY(_apmAccelCalMutex) = -1;    ///< -1 = inactive, 0..5 = current pos, 6 = done
    bool _apmAccelCalGotAck QGC_GUARDED_BY(_apmAccelCalMutex) = false;  ///< GCS clicked Next

    struct RCChannelOverride
    {
        enum class State
        {
            Ignore,
            Overridden,
            Released
        } state = State::Ignore;
        uint16_t value = 0;
    };
    static constexpr int kRcChannelOverrideChannelCount = 18;
    std::array<RCChannelOverride, kRcChannelOverrideChannelCount> _rcChannelOverrides;

    QMap<MAV_CMD, int> _receivedMavCommandCountMap;
    QMap<MAV_CMD, QMap<int, int>> _receivedMavCommandByCompCountMap;
    QMap<MAV_CMD, mavlink_message_t> _lastReceivedMavCommandMap;
    QMap<uint32_t, int> _receivedRequestMessageCountMap;
    QMap<int, QMap<int, int>> _receivedRequestMessageByCompAndMsgCountMap;
    QMap<uint32_t, int> _receivedMavlinkMessageCountMap;
    QMap<uint32_t, mavlink_message_t> _lastReceivedMavlinkMessageMap;
    QMap<int, QMap<QString, QVariant>> _mapParamName2Value;
    QMap<int, QMap<QString, MAV_PARAM_TYPE>> _mapParamName2MavParamType;
    QMap<int, QMap<QString, QVariant>> _mapParamName2Default;  ///< Firmware defaults, for parameter sets that have them
    /// PX4 only streams parameters a module has looked up. These autopilot int32 parameters exist on the vehicle
    /// but are left out of the parameter list, while reads and writes by name are still answered.
    QMap<QString, int32_t> _px4UnusedParams;

    struct ADSBVehicle
    {
        QGeoCoordinate coordinate;
        double angle = 0.0;
        double altitude = 0.0;                      ///< Store unique altitude for each vehicle
    };
    QList<ADSBVehicle> _adsbVehicles;               ///< Store data for multiple ADS-B vehicles
    QList<QGeoCoordinate> _adsbVehicleCoordinates;  ///< List for multiple vehicles
    static constexpr int _numberOfVehicles = 5;     ///< Number of ADS-B vehicles
    double _adsbAngles[_numberOfVehicles]{};        ///< Array for angles of each vehicle

    static constexpr quint32 _firstVehicleSystemId = 128;
    static constexpr quint32 _lastVehicleSystemId = 254;  ///< MAVLink v1 has one byte, and 255 is the usual GCS ID
    static quint32 _nextVehicleSystemId;

    static constexpr const char* _failParam = "COM_FLTMODE6";

    static constexpr uint8_t _vehicleComponentId = MAV_COMP_ID_AUTOPILOT1;
    static constexpr uint8_t _companionComponentId = MAV_COMP_ID_ONBOARD_COMPUTER;

    // Simulated DroneCAN node exposed as its own param component (FailMissingParamOnAllRequestsNonDefaultComponent and friends)
    static constexpr uint8_t _nonDefaultParamComponentId = 125;
    static constexpr const char* _nonDefaultFailParam = "BATT_MONITOR";
    static constexpr int _sharedFailParamIndex = 1;          ///< FailMissingParamSharedIndexAcrossComponents: index missing on both components
    static constexpr int _nonDefaultStreamedParamCount = 2;  ///< FailNonDefaultComponentDead/Lossy: params that make it through the stream
    QSet<QPair<int, int>> _nonDefaultReadAttempted;          ///< FailNonDefaultComponentLossy: (component, index) reads already dropped once

    static constexpr uint16_t _logDownloadLogId = 0;         ///< Id of siumulated log file
    static constexpr uint32_t _logDownloadFileSize = 1000;   ///< Size of simulated log file

    static constexpr bool _mavlinkStarted = true;

    /// ArduPilot calibration-indicator parameters whose firmware default is 0 (uncalibrated).
    /// Used by _resetParamsToDefaults() and MockLinkFTP::_generateParamPck() to keep both
    /// sites in sync.
    inline static const QSet<QString> kAPMCalOffsetParams = {
        QStringLiteral("COMPASS_OFS_X"),  QStringLiteral("COMPASS_OFS_Y"),  QStringLiteral("COMPASS_OFS_Z"),  QStringLiteral("COMPASS_OFS2_X"),
        QStringLiteral("COMPASS_OFS2_Y"), QStringLiteral("COMPASS_OFS2_Z"), QStringLiteral("COMPASS_OFS3_X"), QStringLiteral("COMPASS_OFS3_Y"),
        QStringLiteral("COMPASS_OFS3_Z"), QStringLiteral("INS_ACCOFFS_X"),  QStringLiteral("INS_ACCOFFS_Y"),  QStringLiteral("INS_ACCOFFS_Z"),
    };

    static QList<FlightMode_t> _availableFlightModes;
    static QList<FlightMode_t> _apmCopterAvailableFlightModes;
    static QList<FlightMode_t> _apmPlaneAvailableFlightModes;
    static QList<FlightMode_t> _apmRoverAvailableFlightModes;
    static QList<FlightMode_t> _apmSubAvailableFlightModes;
    static QList<FlightMode_t> _betaflightAvailableFlightModes;

    /// Returns the flight mode list appropriate for the simulated firmware/vehicle type
    const QList<FlightMode_t>& _flightModeList() const;

    std::atomic<bool> _disconnectedEmitted{false};
};
