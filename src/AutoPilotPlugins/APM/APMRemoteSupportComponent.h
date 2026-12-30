#pragma once

#include "VehicleComponent.h"

class APMRemoteSupportComponent : public VehicleComponent
{
    Q_OBJECT

public:
    explicit APMRemoteSupportComponent(Vehicle* vehicle, AutoPilotPlugin* autopilot, QObject* parent = nullptr);

    QStringList setupCompleteChangedTriggerList() const final { return QStringList(); }

    QString name() const final { return _name; }
    QString description() const final { return tr("Configure forwarding of MAVLink telemetry to a support engineer."); }
    QString section() const final { return systemSection(); }
    QString iconResource() const final { return QStringLiteral("/qmlimages/ForwardingSupportIcon.svg"); }
    bool requiresSetup() const final { return false; }
    bool setupComplete() const final { return true; }
    QUrl setupSource() const final { return QUrl::fromUserInput(QStringLiteral("qrc:/qml/QGroundControl/AutoPilotPlugins/APM/APMRemoteSupportComponent.qml")); }
    QUrl summaryQmlSource() const final { return QUrl(); }

private:
    const QString _name = tr("Remote Support");
};
