#pragma once

#include "VehicleComponent.h"

class APMESCComponent : public VehicleComponent
{
    Q_OBJECT

public:
    explicit APMESCComponent(Vehicle* vehicle, AutoPilotPlugin* autopilot, QObject* parent = nullptr);

    QStringList setupCompleteChangedTriggerList() const final { return QStringList(); }
    QString name() const final { return _name; }
    QString description() const final;
    QString section() const final { return hardwareSection(); }
    QString iconResource() const final;
    QStringList searchKeywords() const final;
    bool requiresSetup() const final { return false; }
    bool setupComplete() const final { return true; }
    QUrl setupSource() const final;
    QUrl summaryQmlSource() const final { return QUrl(); }
    QList<VehicleSummaryItem> summaryItems() const final;
    QStringList summaryChangedTriggerList() const final;
    bool allowSetupWhileArmed() const final { return true; }

private:
    /// QuadPlane names its VTOL motor parameters Q_M_ where the other vehicles use MOT_
    QString _motorPrefix() const;

    const QString _name;
};
