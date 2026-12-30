#pragma once

#include "VehicleComponent.h"

class APMFlightBehaviorComponent : public VehicleComponent
{
    Q_OBJECT

public:
    explicit APMFlightBehaviorComponent(Vehicle* vehicle, AutoPilotPlugin* autopilot, QObject* parent = nullptr);

    QStringList setupCompleteChangedTriggerList() const final { return QStringList(); }
    QString name() const final { return _name; }
    QString description() const final;
    QString section() const final { return flightSection(); }
    QString iconResource() const final;
    QStringList searchKeywords() const final;
    bool requiresSetup() const final { return false; }
    bool setupComplete() const final { return true; }
    QUrl setupSource() const final;
    QUrl summaryQmlSource() const final { return QUrl(); }
    QList<VehicleSummaryItem> summaryItems() const final;
    QStringList summaryChangedTriggerList() const final;
    bool allowSetupWhileArmed() const final { return true; }
    bool allowSetupWhileFlying() const final { return true; }

private:
    const QString _name;
};
