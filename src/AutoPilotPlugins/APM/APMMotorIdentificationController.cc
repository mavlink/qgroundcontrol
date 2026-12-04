#include "APMMotorIdentificationController.h"

#include <cmath>
#include <utility>

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QtMath>

#include "AppMessages.h"
#include "Fact.h"
#include "JsonParsing.h"
#include "ParameterManager.h"
#include "QGCLoggingCategory.h"
#include "Vehicle.h"
#include "VehicleLinkManager.h"

QGC_LOGGING_CATEGORY(APMMotorIdentificationControllerLog, "AutoPilotPlugins.APMMotorIdentificationController")

APMMotorIdentificationController::APMMotorIdentificationController(QObject* parent)
    : FactPanelController(parent)
{
    _pulseTimer.setInterval(_pulseIntervalMsDefault);
    (void) connect(&_pulseTimer, &QTimer::timeout, this, &APMMotorIdentificationController::_pulseCurrentMotor);

    if (!_vehicle) {
        return;
    }
    (void) connect(_vehicle, &Vehicle::mavCommandResult, this, &APMMotorIdentificationController::_mavCommandResult);
    (void) connect(_vehicle->vehicleLinkManager(), &VehicleLinkManager::communicationLostChanged, this,
                   &APMMotorIdentificationController::_communicationLostChanged);

    // Rover also has FRAME_CLASS/FRAME_TYPE, with values which match Copter layouts
    if (_vehicle->rover()) {
        return;
    }

    ParameterManager* const parameterManager = _vehicle->parameterManager();
    static const QString frameClassParam = QStringLiteral("FRAME_CLASS");
    static const QString frameTypeParam = QStringLiteral("FRAME_TYPE");
    if (!parameterManager->parameterExists(ParameterManager::defaultComponentId, frameClassParam) ||
        !parameterManager->parameterExists(ParameterManager::defaultComponentId, frameTypeParam)) {
        return;
    }

    const int frameClass =
        parameterManager->getParameter(ParameterManager::defaultComponentId, frameClassParam)->rawValue().toInt();
    const int frameType =
        parameterManager->getParameter(ParameterManager::defaultComponentId, frameTypeParam)->rawValue().toInt();
    const std::optional<Layout> layout = loadLayout(frameClass, frameType);
    if (!layout) {
        qCDebug(APMMotorIdentificationControllerLog) << "No layout"
                                                     << "FRAME_CLASS:" << frameClass << "FRAME_TYPE:" << frameType;
        return;
    }
    _layout = *layout;
}

APMMotorIdentificationController::~APMMotorIdentificationController()
{
    // Not running by the time the stop is sent, so a stop which fails isn't handled as a failed run
    _stopMotor(std::exchange(_currentMotor, -1));
}

std::optional<APMMotorIdentificationController::Layout> APMMotorIdentificationController::loadLayout(int frameClass,
                                                                                                     int frameType)
{
    // A resource of QGC, of some tens of KiB
    constexpr qint64 kMaxMotorLayoutsFileBytes = 1024 * 1024;
    QJsonDocument layoutsDocument;
    QString errorString;
    if (!JsonParsing::readJsonFile(QStringLiteral(":/json/APMMotorLayouts.json"), layoutsDocument, errorString,
                                   kMaxMotorLayoutsFileBytes)) {
        qCWarning(APMMotorIdentificationControllerLog) << "Unable to load motor layouts:" << errorString;
        return std::nullopt;
    }

    const QJsonArray layouts = layoutsDocument.object().value(QStringLiteral("layouts")).toArray();
    for (const QJsonValue& layoutValue : layouts) {
        const QJsonObject layoutObject = layoutValue.toObject();
        if ((layoutObject.value(QStringLiteral("class")).toInt() != frameClass) ||
            (layoutObject.value(QStringLiteral("type")).toInt() != frameType)) {
            continue;
        }

        Layout layout;
        for (const QJsonValue& motorValue : layoutObject.value(QStringLiteral("motors")).toArray()) {
            const QJsonObject motorObject = motorValue.toObject();
            const double roll = motorObject.value(QStringLiteral("roll")).toDouble();
            const double pitch = motorObject.value(QStringLiteral("pitch")).toDouble();
            // A tricopter's tail servo is in the motor test order but has no roll or pitch factor
            if ((roll == 0.0) && (pitch == 0.0)) {
                continue;
            }

            // The factors are scaled per axis, so this only approximates the motor's direction from the centre. That
            // is enough to place it on the diagram.
            double angle = qRadiansToDegrees(std::atan2(-roll, pitch));
            if (angle < 0.0) {
                angle += 360.0;
            }
            for (const double otherAngle : layout.angles) {
                if (_angleDifference(angle, otherAngle) < 1.0) {
                    qCDebug(APMMotorIdentificationControllerLog)
                        << "Motors share a position in frame" << frameClass << frameType;
                    return std::nullopt;
                }
            }

            layout.motorNumbers.append(motorObject.value(QStringLiteral("number")).toInt());
            layout.testOrders.append(motorObject.value(QStringLiteral("testOrder")).toInt());
            layout.angles.append(angle);
        }
        return layout;
    }

    return std::nullopt;
}

int APMMotorIdentificationController::motorFunction(int motorNumber)
{
    // ArduPilot SRV_Channel::Function: Motor1-8 are 33-40, Motor9-12 are 82-85
    if ((motorNumber >= 1) && (motorNumber <= 8)) {
        return 32 + motorNumber;
    }
    if ((motorNumber >= 9) && (motorNumber <= _maxMotorNumber)) {
        return 73 + motorNumber;
    }
    return -1;
}

int APMMotorIdentificationController::motorNumberForFunction(int function)
{
    for (int motorNumber = 1; motorNumber <= _maxMotorNumber; motorNumber++) {
        if (motorFunction(motorNumber) == function) {
            return motorNumber;
        }
    }
    return -1;
}

QMap<int, int> APMMotorIdentificationController::remapServoFunctions(const QList<int>& motorNumbers,
                                                                     const QList<int>& selectedPositions,
                                                                     const QMap<int, int>& servoFunctions)
{
    // The motor driven by an output spun at the selected position, so the output takes the function of the motor
    // which belongs there
    QMap<int, int> functionMap;
    for (int motor = 0; motor < selectedPositions.count(); motor++) {
        const int position = selectedPositions[motor];
        if ((motor >= motorNumbers.count()) || (position < 0) || (position >= motorNumbers.count())) {
            return {};
        }

        const int function = motorFunction(motorNumbers[motor]);
        const int newFunction = motorFunction(motorNumbers[position]);
        // -1 is also the SERVOn_FUNCTION value for GPIO, so it must never be used to match or assign an output
        if ((function == -1) || (newFunction == -1)) {
            return {};
        }
        functionMap[function] = newFunction;
    }

    QMap<int, int> newFunctions;
    for (auto it = servoFunctions.constBegin(); it != servoFunctions.constEnd(); ++it) {
        const int newFunction = functionMap.value(it.value(), it.value());
        if (newFunction != it.value()) {
            newFunctions[it.key()] = newFunction;
        }
    }
    return newFunctions;
}

QVariantList APMMotorIdentificationController::positionAngles() const
{
    QVariantList angles;
    for (const double angle : _layout.angles) {
        angles.append(angle);
    }
    return angles;
}

double APMMotorIdentificationController::minPositionGap() const
{
    double minGap = 360.0;
    for (int i = 0; i < _layout.angles.count(); i++) {
        for (int j = i + 1; j < _layout.angles.count(); j++) {
            minGap = qMin(minGap, _angleDifference(_layout.angles[i], _layout.angles[j]));
        }
    }
    return minGap;
}

double APMMotorIdentificationController::_angleDifference(double angle1, double angle2)
{
    // Angles just either side of the nose are close across the 0/360 wrap
    const double difference = std::abs(angle1 - angle2);
    return qMin(difference, 360.0 - difference);
}

int APMMotorIdentificationController::motorTestNumber(int motor) const
{
    return _layout.testOrders.value(motor, -1);
}

QVariantList APMMotorIdentificationController::selectedPositions() const
{
    QVariantList positions;
    for (const int position : _selectedPositions) {
        positions.append(position);
    }
    return positions;
}

bool APMMotorIdentificationController::orderCorrect() const
{
    if (!complete()) {
        return false;
    }

    for (int motor = 0; motor < _selectedPositions.count(); motor++) {
        if (_selectedPositions[motor] != motor) {
            return false;
        }
    }
    return true;
}

QStringList APMMotorIdentificationController::remapChanges() const
{
    QStringList changes;
    if (!complete() || orderCorrect()) {
        return changes;
    }

    const auto motorName = [](int function) { return tr("Motor %1").arg(motorNumberForFunction(function)); };

    const QMap<int, int> servoFunctions = _servoFunctions();
    const QMap<int, int> newFunctions = remapServoFunctions(_layout.motorNumbers, _selectedPositions, servoFunctions);
    for (auto it = newFunctions.constBegin(); it != newFunctions.constEnd(); ++it) {
        changes.append(
            tr("%1: %2 to %3")
                .arg(_servoFunctionParam(it.key()), motorName(servoFunctions[it.key()]), motorName(it.value())));
    }
    return changes;
}

void APMMotorIdentificationController::start(int throttlePercent)
{
    if (!supported() || running()) {
        qCWarning(APMMotorIdentificationControllerLog) << "Unable to start identification"
                                                       << "supported:" << supported() << "running:" << running();
        return;
    }
    if ((throttlePercent <= 0) || (throttlePercent > 100)) {
        qCWarning(APMMotorIdentificationControllerLog) << "Invalid throttle:" << throttlePercent;
        return;
    }
    // Pulses sent now would only reach the vehicle, and spin a motor, once the link came back
    if (_vehicle->vehicleLinkManager()->communicationLost()) {
        qCWarning(APMMotorIdentificationControllerLog) << "Unable to start identification, communication lost";
        return;
    }

    _throttlePercent = throttlePercent;
    _selectedPositions.clear();
    emit selectedPositionsChanged();

    _setCurrentMotor(0);
    _pulseCurrentMotor();
    _pulseTimer.start();
}

void APMMotorIdentificationController::selectPosition(int position)
{
    if (!running()) {
        qCDebug(APMMotorIdentificationControllerLog) << "Not running";
        return;
    }
    if ((position < 0) || (position >= motorCount()) || _selectedPositions.contains(position)) {
        qCDebug(APMMotorIdentificationControllerLog) << "Ignoring unavailable position:" << position;
        return;
    }
    // In the gap before a motor's first pulse nothing is spinning, so there is nothing to have seen
    if (!_motorPulsing) {
        qCDebug(APMMotorIdentificationControllerLog) << "Ignoring position selected before the motor pulsed";
        return;
    }

    _stopMotor(_currentMotor);
    // A stop which can't be sent fails straight away and cancels the run
    if (!running()) {
        return;
    }
    _selectedPositions.append(position);

    if (_selectedPositions.count() == motorCount()) {
        _pulseTimer.stop();
        _setCurrentMotor(-1);
    } else {
        // Leave a gap before the next motor so the two pulses can't be confused
        _setCurrentMotor(_currentMotor + 1);
        _pulseTimer.start();
    }
    emit selectedPositionsChanged();
}

void APMMotorIdentificationController::cancel()
{
    _pulseTimer.stop();
    // The run is ended before the stop is sent. A stop which can't be sent fails straight away, and handling that
    // failure while still running would cancel again, without end.
    const int motor = _currentMotor;
    _setCurrentMotor(-1);
    if (!_selectedPositions.isEmpty()) {
        _selectedPositions.clear();
        emit selectedPositionsChanged();
    }
    _stopMotor(motor);
}

void APMMotorIdentificationController::remapMotors()
{
    if (!complete() || !_vehicle) {
        qCWarning(APMMotorIdentificationControllerLog) << "Identification not complete";
        return;
    }
    // ArduPilot can start using a changed output function while running, which would change outputs under a powered
    // motor
    if (_vehicle->armed()) {
        qCWarning(APMMotorIdentificationControllerLog) << "Unable to remap motors while armed";
        return;
    }

    const QMap<int, int> newFunctions =
        remapServoFunctions(_layout.motorNumbers, _selectedPositions, _servoFunctions());
    for (auto it = newFunctions.constBegin(); it != newFunctions.constEnd(); ++it) {
        qCDebug(APMMotorIdentificationControllerLog) << _servoFunctionParam(it.key()) << "->" << it.value();
        _vehicle->parameterManager()
            ->getParameter(ParameterManager::defaultComponentId, _servoFunctionParam(it.key()))
            ->setRawValue(it.value());
    }

    cancel();
}

void APMMotorIdentificationController::_pulseCurrentMotor()
{
    if (!running() || !_vehicle) {
        return;
    }

    qCDebug(APMMotorIdentificationControllerLog)
        << "Pulsing motor:" << motorTestNumber(_currentMotor) << "throttle:" << _throttlePercent;
    _setMotorPulsing(true);
    // A failed pulse is reported by _mavCommandResult
    _vehicle->motorTest(motorTestNumber(_currentMotor), _throttlePercent, _pulseDurationSecs, false);
}

void APMMotorIdentificationController::_mavCommandResult(quint32 vehicleId, int /*targetComponent*/, int command,
                                                         int ackResult, int failureCode)
{
    if (!running() || !_vehicle || (vehicleId != static_cast<quint32>(_vehicle->id())) ||
        (command != MAV_CMD_DO_MOTOR_TEST)) {
        return;
    }
    // A stop sent before the previous pulse was acknowledged is dropped as a duplicate. The pulse then just runs
    // out on its own.
    if ((ackResult == MAV_RESULT_ACCEPTED) || (failureCode == Vehicle::MavCmdResultFailureDuplicateCommand)) {
        return;
    }

    // Carrying on would start a motor without warning as soon as the vehicle accepts the test again
    qCWarning(APMMotorIdentificationControllerLog) << "Motor test failed, identification cancelled"
                                                   << "result:" << ackResult << "failureCode:" << failureCode;
    cancel();
    QGC::showAppMessage(tr("Motor identification stopped because the vehicle did not accept the motor test."));
}

void APMMotorIdentificationController::_communicationLostChanged(bool communicationLost)
{
    if (communicationLost && running()) {
        qCDebug(APMMotorIdentificationControllerLog) << "Communication lost, identification cancelled";
        cancel();
    }
}

void APMMotorIdentificationController::_stopMotor(int motor)
{
    if ((motor != -1) && _vehicle) {
        _vehicle->motorTest(motorTestNumber(motor), 0, 0, false);
    }
}

void APMMotorIdentificationController::_setMotorPulsing(bool motorPulsing)
{
    if (motorPulsing != _motorPulsing) {
        _motorPulsing = motorPulsing;
        emit motorPulsingChanged();
    }
}

void APMMotorIdentificationController::_setCurrentMotor(int motor)
{
    if (motor != _currentMotor) {
        const bool wasRunning = running();
        _currentMotor = motor;
        _setMotorPulsing(false);
        emit currentMotorChanged();
        if (running() != wasRunning) {
            emit runningChanged();
        }
    }
}

QMap<int, int> APMMotorIdentificationController::_servoFunctions() const
{
    QMap<int, int> servoFunctions;
    if (!_vehicle) {
        return servoFunctions;
    }

    ParameterManager* const parameterManager = _vehicle->parameterManager();
    for (int servo = 1; servo <= _maxServoOutputs; servo++) {
        const QString param = _servoFunctionParam(servo);
        if (parameterManager->parameterExists(ParameterManager::defaultComponentId, param)) {
            servoFunctions[servo] =
                parameterManager->getParameter(ParameterManager::defaultComponentId, param)->rawValue().toInt();
        }
    }
    return servoFunctions;
}

QString APMMotorIdentificationController::_servoFunctionParam(int servo)
{
    return QStringLiteral("SERVO%1_FUNCTION").arg(servo);
}
