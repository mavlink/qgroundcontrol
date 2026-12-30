#pragma once

#include "VehicleComponent.h"

class APMBatteryComponent : public VehicleComponent
{
    Q_OBJECT

public:
    explicit APMBatteryComponent(Vehicle* vehicle, AutoPilotPlugin* autopilot, QObject* parent = nullptr);

    /// Parameter prefix of a 0-based ArduPilot battery instance: BATT_, BATT2_ to BATT9_, then BATTA_ to BATTG_.
    /// Keep in sync with APMBatteryRows.js.
    static QString batteryPrefix(int index);
    /// Name ArduPilot gives a 0-based battery instance: 1 to 9, then A to G
    static QString batteryLabel(int index);
    static constexpr int maxBatteries = 16;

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
    bool allowSetupWhileFlying() const final { return true; }

private:
    const QString _name;
};
