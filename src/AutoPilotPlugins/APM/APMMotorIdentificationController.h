#pragma once

#include <optional>

#include <QtCore/QList>
#include <QtCore/QLoggingCategory>
#include <QtCore/QMap>
#include <QtCore/QStringList>
#include <QtCore/QTimer>
#include <QtCore/QVariantList>
#include <QtQmlIntegration/QtQmlIntegration>

#include "FactPanelController.h"

Q_DECLARE_LOGGING_CATEGORY(APMMotorIdentificationControllerLog)

/// Pulses one ArduCopter motor at a time and records which frame position the user saw spinning. The positions come
/// from the layout for FRAME_CLASS/FRAME_TYPE, in motor test order, so position N is where motor N belongs. A wrong
/// motor order is fixed by reassigning SERVOn_FUNCTION.
class APMMotorIdentificationController : public FactPanelController
{
    Q_OBJECT
    QML_ELEMENT

    // clang-format off
    /// false: the vehicle is a Rover, or its frame is unknown or has motors which share a position
    Q_PROPERTY(bool         supported      READ supported      CONSTANT)
    Q_PROPERTY(int          motorCount     READ motorCount     CONSTANT)
    /// Angle of each position in degrees, clockwise from the nose
    Q_PROPERTY(QVariantList positionAngles READ positionAngles CONSTANT)
    /// Smallest angle between two positions in degrees, for sizing the diagram so they don't overlap
    Q_PROPERTY(double       minPositionGap READ minPositionGap CONSTANT)

    Q_PROPERTY(bool         running           READ running           NOTIFY runningChanged)
    /// Motor being pulsed, -1 when not running
    Q_PROPERTY(int          currentMotor      READ currentMotor      NOTIFY currentMotorChanged)
    /// true: the current motor has been sent its first pulse, so its position can be selected
    Q_PROPERTY(bool         motorPulsing      READ motorPulsing      NOTIFY motorPulsingChanged)
    /// Position the user selected for each motor, in motor order
    Q_PROPERTY(QVariantList selectedPositions READ selectedPositions NOTIFY selectedPositionsChanged)
    Q_PROPERTY(bool         complete          READ complete          NOTIFY selectedPositionsChanged)
    Q_PROPERTY(bool         orderCorrect      READ orderCorrect      NOTIFY selectedPositionsChanged)
    /// One line for each SERVOn_FUNCTION which remapMotors() changes
    Q_PROPERTY(QStringList  remapChanges      READ remapChanges      NOTIFY selectedPositionsChanged)
    // clang-format on

public:
    explicit APMMotorIdentificationController(QObject* parent = nullptr);
    ~APMMotorIdentificationController() override;

    struct Layout
    {
        QList<int> motorNumbers;  ///< MotorN output function number of each motor, in motor test order
        QList<int> testOrders;    ///< Motor test number of each motor
        QList<double> angles;     ///< Angle of each motor, clockwise from the nose
    };

    /// Starts pulsing the first motor at the specified throttle
    Q_INVOKABLE void start(int throttlePercent);

    /// Records the position of the motor being pulsed and moves on to the next motor
    Q_INVOKABLE void selectPosition(int position);

    /// Stops the motor being pulsed and discards the selections
    Q_INVOKABLE void cancel();

    /// Reassigns SERVOn_FUNCTION so each identified motor is driven as the motor ArduPilot expects at its position,
    /// then discards the selections so identification can be run again to confirm
    Q_INVOKABLE void remapMotors();

    /// @return Motor number sent in MAV_CMD_DO_MOTOR_TEST for the motor, numbered from 1
    Q_INVOKABLE int motorTestNumber(int motor) const;

    /// @return Layout from ArduPilot's motor matrix, nullopt if the frame is unknown or two of its motors share a
    ///         position: coaxial frames, and the rear motors of a quad V-tail or A-tail
    [[nodiscard]] static std::optional<Layout> loadLayout(int frameClass, int frameType);

    /// @param motorNumbers MotorN number of each motor, in motor test order
    /// @param selectedPositions Position the user selected for each motor
    /// @param servoFunctions Current SERVOn_FUNCTION value keyed by n
    /// @return New SERVOn_FUNCTION value keyed by n, only for outputs which change
    [[nodiscard]] static QMap<int, int> remapServoFunctions(const QList<int>& motorNumbers,
                                                            const QList<int>& selectedPositions,
                                                            const QMap<int, int>& servoFunctions);

    /// @return SERVOn_FUNCTION value for MotorN, -1 if out of range
    [[nodiscard]] static int motorFunction(int motorNumber);

    /// @return N for the SERVOn_FUNCTION value of MotorN, -1 if the value isn't a motor function
    [[nodiscard]] static int motorNumberForFunction(int function);

    bool supported() const { return !_layout.testOrders.isEmpty(); }

    int motorCount() const { return static_cast<int>(_layout.testOrders.count()); }

    QVariantList positionAngles() const;

    double minPositionGap() const;

    bool running() const { return _currentMotor != -1; }

    int currentMotor() const { return _currentMotor; }

    bool motorPulsing() const { return _motorPulsing; }

    QVariantList selectedPositions() const;

    bool complete() const { return supported() && (_selectedPositions.count() == motorCount()); }

    bool orderCorrect() const;

    QStringList remapChanges() const;

    void setPulseIntervalMs(int intervalMs) { _pulseTimer.setInterval(intervalMs); }

signals:
    void runningChanged();
    void currentMotorChanged();
    void motorPulsingChanged();
    void selectedPositionsChanged();

private slots:
    void _pulseCurrentMotor();
    void _mavCommandResult(quint32 vehicleId, int targetComponent, int command, int ackResult, int failureCode);
    void _communicationLostChanged(bool communicationLost);

private:
    void _stopMotor(int motor);
    void _setCurrentMotor(int motor);
    void _setMotorPulsing(bool motorPulsing);
    QMap<int, int> _servoFunctions() const;
    static QString _servoFunctionParam(int servo);
    /// @return Angle between two directions in degrees, the short way round
    static double _angleDifference(double angle1, double angle2);

    static constexpr int _pulseDurationSecs = 1;
    static constexpr int _pulseIntervalMsDefault = 1500;
    static constexpr int _maxServoOutputs = 32;
    static constexpr int _maxMotorNumber = 12;

    Layout _layout;
    int _throttlePercent = 0;
    int _currentMotor = -1;
    bool _motorPulsing = false;
    QList<int> _selectedPositions;
    QTimer _pulseTimer;
};
