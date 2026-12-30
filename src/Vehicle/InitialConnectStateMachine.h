#pragma once

#include "MAVLinkMessageType.h"
#include "VehicleStateMachine.h"

class Vehicle;
class AsyncFunctionState;
class RetryableRequestMessageState;
class FunctionState;

/// \brief State machine for initial vehicle connection sequence.
///
/// Handles requesting autopilot version, standard modes, component info,
/// parameters, missions, geofence, and rally points in sequence.
///
/// Uses QGCStateMachine's built-in weighted progress tracking where different
/// states contribute different amounts to the overall progress (e.g., parameter
/// loading takes longer than version request).
///
class InitialConnectStateMachine : public VehicleStateMachine
{
    Q_OBJECT

public:
    explicit InitialConnectStateMachine(Vehicle* vehicle, QObject* parent = nullptr);
    ~InitialConnectStateMachine() override;

private:
    // State creation and wiring
    void _createStates();
    void _wireTransitions();
    void _wireProgressTracking();

    // State callbacks
    void _handleAutopilotVersionSuccess(const mavlink_message_t& message);
    void _handleAutopilotVersionFailure();
    void _requestStandardModes(AsyncFunctionState* state);
    void _requestCompInfo(AsyncFunctionState* state);
    void _requestParameters(AsyncFunctionState* state);
    void _onParametersReady(bool ready);
    void _requestMission(AsyncFunctionState* state);
    void _requestGeoFence(AsyncFunctionState* state);
    void _requestRallyPoints(AsyncFunctionState* state);
    void _signalComplete();

    // Skip predicates
    bool _shouldSkipAutopilotVersionRequest() const;
    bool _shouldSkipForArmed() const;
    bool _shouldSkipForLinkType() const;
    bool _hasPrimaryLink() const;
    bool _shouldSkipForPlanLoad();

    QString _lastSkipReason;

    // State pointers for wiring
    RetryableRequestMessageState* _stateAutopilotVersion = nullptr;
    AsyncFunctionState* _stateStandardModes = nullptr;
    AsyncFunctionState* _stateCompInfo = nullptr;
    AsyncFunctionState* _stateParameters = nullptr;
    AsyncFunctionState* _stateMission = nullptr;
    AsyncFunctionState* _stateGeoFence = nullptr;
    AsyncFunctionState* _stateRallyPoints = nullptr;
    FunctionState* _stateComplete = nullptr;
    QGCFinalState* _stateFinal = nullptr;

    static constexpr int _autopilotVersionMaxRetries = 1;
};
