#pragma once

#include "VehicleComponent.h"

class PX4ReturnLandComponent : public VehicleComponent
{
    Q_OBJECT

public:
    PX4ReturnLandComponent(Vehicle* vehicle, AutoPilotPlugin* autopilot, QObject* parent = nullptr);

    // Virtuals from VehicleComponent
    QStringList setupCompleteChangedTriggerList() const final { return QStringList(); }

    QString name() const final { return _name; }

    QString description() const final;
    QString section() const final { return safetySection(); }
    QString iconResource() const final;
    QStringList searchKeywords() const final;

    bool requiresSetup() const final { return false; }

    bool setupComplete() const final { return true; }

    QUrl setupSource() const final;

    QUrl summaryQmlSource() const final { return QUrl(); }

    QList<VehicleSummaryItem> summaryItems() const final;

    QStringList summaryChangedTriggerList() const final { return {QStringLiteral("RTL_RETURN_ALT"), QStringLiteral("RTL_DESCEND_ALT"), QStringLiteral("RTL_LAND_DELAY")}; }

    bool allowSetupWhileArmed() const final { return true; }

    bool allowSetupWhileFlying() const final { return true; }

private:
    const QString _name;
};
