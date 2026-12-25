#include "APMBatteryComponent.h"

#include "Fact.h"

APMBatteryComponent::APMBatteryComponent(Vehicle* vehicle, AutoPilotPlugin* autopilot, QObject* parent)
    : VehicleComponent(vehicle, autopilot, AutoPilotPlugin::KnownPowerVehicleComponent, parent)
    , _name(tr("Battery"))
{}

QString APMBatteryComponent::batteryLabel(int index)
{
    if (index <= 8) {
        return QString::number(index + 1);
    }
    return QString(QChar('A' + index - 9));
}

QString APMBatteryComponent::batteryPrefix(int index)
{
    if (index == 0) {
        return QStringLiteral("BATT_");
    }
    return QStringLiteral("BATT%1_").arg(batteryLabel(index));
}

QString APMBatteryComponent::description() const
{
    return tr("Configure battery monitors, capacity and voltage and current calibration.");
}

QString APMBatteryComponent::iconResource() const
{
    return QStringLiteral("/qmlimages/Battery.svg");
}

QStringList APMBatteryComponent::searchKeywords() const
{
    return {tr("Power"), tr("Battery monitor"), tr("Capacity"), tr("Voltage multiplier"), tr("Amps per volt"), tr("Current sensor"), tr("Power module")};
}

QUrl APMBatteryComponent::setupSource() const
{
    return QUrl::fromUserInput(QStringLiteral("qrc:/qml/QGroundControl/AutoPilotPlugins/APM/APMBatteryComponent.qml"));
}

QStringList APMBatteryComponent::summaryChangedTriggerList() const
{
    QStringList params;
    for (int index = 0; index < maxBatteries; index++) {
        params << batteryPrefix(index) + QStringLiteral("MONITOR") << batteryPrefix(index) + QStringLiteral("CAPACITY");
    }
    return params;
}

QList<VehicleSummaryItem> APMBatteryComponent::summaryItems() const
{
    // Battery 1 is always listed, the others while their monitor is enabled
    QList<int> shownBatteries;
    for (int index = 0; index < maxBatteries; index++) {
        const Fact* const monitor = _parameterFact(batteryPrefix(index) + QStringLiteral("MONITOR"));
        if (monitor && (index == 0 || monitor->rawValue().toInt() != 0)) {
            shownBatteries.append(index);
        }
    }

    // A single battery needs no box of its own
    const bool grouped = shownBatteries.size() > 1;

    QList<VehicleSummaryItem> items;
    for (const int index : shownBatteries) {
        const QString group = grouped ? tr("Battery %1").arg(batteryLabel(index)) : QString();
        Fact* const monitor = _parameterFact(batteryPrefix(index) + QStringLiteral("MONITOR"));
        const bool enabled = monitor->rawValue().toInt() != 0;
        items.append({tr("Monitor"), monitor->enumStringValue(), enabled ? VehicleSummaryItem::Normal : VehicleSummaryItem::Muted, group});

        // ArduPilot hides a disabled monitor's other parameters
        const Fact* const capacity = _parameterFact(batteryPrefix(index) + QStringLiteral("CAPACITY"));
        if (enabled && capacity) {
            const bool unset = capacity->rawValue().toInt() == 0;
            items.append({tr("Capacity"), unset ? tr("Not set") : _valueWithUnits(capacity), unset ? VehicleSummaryItem::Attention : VehicleSummaryItem::Normal, group});
        }
    }

    return items;
}
