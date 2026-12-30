#pragma once

#include <QtCore/QLoggingCategory>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

#include "FirmwareFlightMode.h"

class Vehicle;
class VehicleReadinessPX4Test;
class VehicleReadinessTest;

Q_DECLARE_LOGGING_CATEGORY(VehicleReadinessLog)

/// \brief Whether the vehicle would accept the Arm, Takeoff and Start Mission guided actions.
///
/// Guided actions and the toolbar share this readiness. The firmware plugin supplies each action's flight modes.
/// Every action is locked out until initial connect completes. After that readiness uses the best
/// source available on the vehicle:
///   1. libevents health and arming checks (mode aware: arming checks while disarmed, mode
///      requirements while armed)
///   2. The SYS_STATUS prearm check bit (current mode only)
///   3. SYS_STATUS sensor health and vehicle setup, which only feeds the pre-flight status and never blocks actions
/// Readiness is a prediction. The vehicle has the final say on every command.
class VehicleReadiness : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("")

    // clang-format off
    Q_PROPERTY(bool   canArm          READ canArm          NOTIFY readinessChanged)
    Q_PROPERTY(bool   canTakeoff      READ canTakeoff      NOTIFY readinessChanged)
    Q_PROPERTY(bool   canStartMission READ canStartMission NOTIFY readinessChanged)
    Q_PROPERTY(Status status          READ status          NOTIFY readinessChanged)
    // clang-format on

public:
    explicit VehicleReadiness(Vehicle* vehicle);

    enum class Status
    {
        Unknown,  ///< Waiting for a health report the vehicle is expected to send, or the current mode is unknown to it
        NotReady,
        Ready,
        Syncing,  ///< Initial connect is still in progress, so every action is locked out
    };
    Q_ENUM(Status)

    bool canArm() const { return _result.canArm; }

    bool canTakeoff() const { return _result.canTakeoff; }

    bool canStartMission() const { return _result.canStartMission; }

    Status status() const { return _result.status; }

    /// Re-evaluates readiness. Vehicle calls this once the firmware's subclass is fully constructed.
    void update();

signals:
    void readinessChanged();

protected:
    using GuidedAction = GuidedActionFlightModes::Action;
    using ActionFlightModes = GuidedActionFlightModes;

    virtual ActionFlightModes _actionFlightModes(GuidedAction action) const;

    /// Per action overrides of the generic readiness. Each is given the generic answer, which firmware can keep,
    /// tighten or replace to match how its plugin performs the action. The initial connect lockout and an enforced
    /// pre-flight checklist still apply afterwards.
    /// @{
    virtual bool _canArm(bool genericCanArm) const { return genericCanArm; }

    virtual bool _canTakeoff(bool genericCanTakeoff) const { return genericCanTakeoff; }

    virtual bool _canStartMission(bool genericCanStartMission) const { return genericCanStartMission; }

    virtual Status _status(Status genericStatus) const { return genericStatus; }

    /// @}

    Vehicle* _vehicle = nullptr;

private:
    friend class VehicleReadinessPX4Test;
    friend class VehicleReadinessTest;

    /// libevents mode groups of an action's flight modes. -1 when unknown, which falls back to the current mode.
    struct ActionModeGroups
    {
        int armModeGroup = -1;
        int targetModeGroup = -1;
    };

    struct Inputs
    {
        bool armed = false;
        bool checklistBlocksArming = false;
        bool initialConnectComplete = false;
        bool healthReportWaitExpired = false;         ///< Stop waiting for a health report which has not arrived

        bool healthAndArmingChecksSupported = false;  ///< Vehicle metadata lists the libevents health protocol
        bool healthAndArmingChecksReported = false;   ///< A libevents health report has been received
        int currentModeGroup = -1;
        ActionModeGroups takeoff{};
        ActionModeGroups startMission{};
        quint64 canArmModeGroups = 0;
        quint64 canRunModeGroups = 0;

        bool prearmCheckAvailable = false;
        bool prearmCheckPassed = false;

        bool sensorsHealthy = false;
        bool setupComplete = false;
    };

    struct Result
    {
        bool canArm = false;
        bool canTakeoff = false;
        bool canStartMission = false;
        Status status = Status::Unknown;

        bool operator==(const Result& other) const = default;
    };

    static Result _evaluate(const Inputs& inputs);
    /// Lockouts which firmware overrides cannot lift. The initial connect lockout takes precedence over an enforced
    /// checklist.
    static void _applyLockouts(Result& result, const Inputs& inputs);
    Inputs _gatherInputs() const;
    ActionModeGroups _actionModeGroups(GuidedAction action) const;
    int _modeGroup(const QString& flightMode) const;

    void _healthReportWaitTimeout();

    /// How long after initial connect to wait for a health report before falling back to other sources
    static constexpr int _healthReportWaitMs = 10000;

    Result _result;
    QTimer _healthReportWaitTimer;
    bool _healthReportWaitExpired = false;
};
