#pragma once

#include <QtCore/QTimer>

#include "VehicleComponent.h"

class MotorComponent : public VehicleComponent
{
    Q_OBJECT

    // clang-format off
    /// true: a motor test started from the setup page may still be running on the vehicle. Kept here so that it
    /// outlives the page, which is recreated each time it is shown.
    Q_PROPERTY(bool motorTestActive READ motorTestActive NOTIFY motorTestActiveChanged)
    // clang-format on

public:
    explicit MotorComponent(Vehicle* vehicle, AutoPilotPlugin* autopilot, QObject* parent = nullptr);

    QStringList setupCompleteChangedTriggerList() const override { return QStringList(); }
    QString name() const override { return _name; }
    QString description() const override { return tr("Motors Setup is used to manually test motor control and direction."); }
    QString section() const override { return hardwareSection(); }
    QString iconResource() const override { return QStringLiteral("/qmlimages/MotorComponentIcon.svg"); }
    bool requiresSetup() const override { return false; }
    bool setupComplete() const override { return true; }
    QUrl setupSource() const override { return QUrl::fromUserInput(QStringLiteral("qrc:/qml/QGroundControl/AutoPilotPlugins/Common/MotorComponent.qml")); }
    QUrl summaryQmlSource() const override { return QUrl(); }

    bool motorTestActive() const { return _motorTestTimer.isActive(); }

    /// The vehicle stops a motor test by itself after the timeout it was started with
    Q_INVOKABLE void motorTestStarted(int timeoutSecs);
    Q_INVOKABLE void motorTestStopped();

signals:
    void motorTestActiveChanged();

private:
    const QString _name;
    QTimer _motorTestTimer;
};
