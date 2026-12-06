#pragma once

#include <QtCore/QPointer>

#include "RemoteControlCalibrationController.h"

class Joystick;

class JoystickConfigController : public RemoteControlCalibrationController
{
    Q_OBJECT
    QML_ELEMENT
    Q_MOC_INCLUDE("Joystick.h")

#ifdef QGC_UNITTEST_BUILD
    friend class JoystickVehicleTest;
#endif

public:
    JoystickConfigController(QObject* parent = nullptr);
    ~JoystickConfigController();

    // clang-format off
    Q_PROPERTY(Joystick* joystick READ joystick WRITE _setJoystick NOTIFY joystickChanged REQUIRED)
    // clang-format on

    Joystick* joystick() const;

    // Overrides from RemoteControlCalibrationController
    void start() final override;

signals:
    void joystickChanged(Joystick* joystick);

private slots:
    void _setJoystick(Joystick* joystick);

private:
    // Overrides from RemoteControlCalibrationController
    void _saveStoredCalibrationValues() override;
    void _readStoredCalibrationValues() override;
    bool _stickFunctionEnabled(StickFunction stickFunction) override;

    // QPointer: the joystick is deleted and recreated when its raw-joystick mode changes
    QPointer<Joystick> _joystick;
};
