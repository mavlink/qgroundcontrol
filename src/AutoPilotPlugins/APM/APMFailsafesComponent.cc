#include "APMFailsafesComponent.h"

#include <optional>

#include "APMBatteryComponent.h"
#include "Fact.h"

APMFailsafesComponent::APMFailsafesComponent(Vehicle* vehicle, AutoPilotPlugin* autopilot, QObject* parent)
    : VehicleComponent(vehicle, autopilot, AutoPilotPlugin::KnownSafetyVehicleComponent, parent)
    , _name(tr("Failsafes"))
{}

QString APMFailsafesComponent::description() const
{
    return tr("Configure what the vehicle does when it loses a link, runs low on power or detects a fault, and the geofence and arming checks.");
}

QString APMFailsafesComponent::iconResource() const
{
    return QStringLiteral("/InstrumentValueIcons/exclamation-outline.svg");
}

QStringList APMFailsafesComponent::searchKeywords() const
{
    return {
        tr("RC loss"),     tr("Throttle failsafe"), tr("Radio"), tr("Ground station"), tr("GCS"),   tr("Telemetry"), tr("Geofence"), tr("Fence"),
        tr("Low battery"), tr("Critical battery"),  tr("EKF"),   tr("Dead reckoning"), tr("Crash"), tr("Vibration"), tr("Leak"),     tr("Arming checks"),
        tr("Pre-arm"),
    };
}

QUrl APMFailsafesComponent::setupSource() const
{
    return QUrl::fromUserInput(QStringLiteral("qrc:/qml/QGroundControl/AutoPilotPlugins/APM/APMFailsafesComponent.qml"));
}

QStringList APMFailsafesComponent::summaryChangedTriggerList() const
{
    QStringList params{"FS_THR_ENABLE",    "THR_FAILSAFE", "FS_ACTION",      "FS_GCS_ENABLE", "FS_GCS_ENABL",  "FENCE_ENABLE",
                       "FENCE_AUTOENABLE", "FENCE_ACTION", "FS_LEAK_ENABLE", "ARMING_CHECK",  "ARMING_SKIPCHK"};
    for (int index = 0; index < APMBatteryComponent::maxBatteries; index++) {
        const QString prefix = APMBatteryComponent::batteryPrefix(index);
        params << prefix + QStringLiteral("MONITOR") << prefix + QStringLiteral("FS_LOW_ACT") << prefix + QStringLiteral("FS_CRT_ACT");
    }
    return params;
}

QList<VehicleSummaryItem> APMFailsafesComponent::summaryItems() const
{
    QList<VehicleSummaryItem> items;

    // offValue is the raw action value which turns the failsafe off, if it has one
    const auto addAction = [this, &items](const QString& param, const QString& caption, std::optional<int> offValue) {
        Fact* const fact = _parameterFact(param);
        if (!fact) {
            return false;
        }
        items.append({caption, fact->enumStringValue(), fact->rawValue().toInt() == offValue ? VehicleSummaryItem::Muted : VehicleSummaryItem::Normal});
        return true;
    };

    int enabledBatteries = 0;
    for (int index = 0; index < APMBatteryComponent::maxBatteries; index++) {
        const Fact* const monitor = _parameterFact(APMBatteryComponent::batteryPrefix(index) + QStringLiteral("MONITOR"));
        if (monitor && monitor->rawValue().toInt() != 0) {
            enabledBatteries++;
        }
    }
    for (int index = 0; index < APMBatteryComponent::maxBatteries; index++) {
        const QString prefix = APMBatteryComponent::batteryPrefix(index);
        const Fact* const monitor = _parameterFact(prefix + QStringLiteral("MONITOR"));
        if (!monitor || monitor->rawValue().toInt() == 0) {
            continue;
        }
        const QString battery = enabledBatteries > 1 ? tr("Battery %1 ").arg(APMBatteryComponent::batteryLabel(index)) : QString();
        addAction(prefix + QStringLiteral("FS_LOW_ACT"), battery + tr("Low"), std::nullopt);
        addAction(prefix + QStringLiteral("FS_CRT_ACT"), battery + tr("Critical"), std::nullopt);
    }

    if (!addAction(QStringLiteral("FS_THR_ENABLE"), tr("RC Loss"), 0)) {
        // Plane's THR_FAILSAFE 2 detects the loss without acting on it
        if (Fact* const thrFailsafe = _parameterFact(QStringLiteral("THR_FAILSAFE"))) {
            items.append({tr("RC Loss"), thrFailsafe->enumStringValue(), thrFailsafe->rawValue().toInt() == 1 ? VehicleSummaryItem::Normal : VehicleSummaryItem::Muted});
        }
    }
    if (!addAction(QStringLiteral("FS_GCS_ENABLE"), tr("GCS Loss"), 0)) {
        addAction(QStringLiteral("FS_GCS_ENABL"), tr("GCS Loss"), 0);
    }
    // Rover's RC and GCS failsafes share one action
    addAction(QStringLiteral("FS_ACTION"), tr("Failsafe Action"), 0);

    const Fact* const fenceEnable = _parameterFact(QStringLiteral("FENCE_ENABLE"));
    const Fact* const fenceAutoEnable = _parameterFact(QStringLiteral("FENCE_AUTOENABLE"));
    const bool fenceOn = (fenceEnable && fenceEnable->rawValue().toInt() != 0) || (fenceAutoEnable && fenceAutoEnable->rawValue().toInt() != 0);
    if (fenceEnable && !fenceOn) {
        items.append({tr("Geofence"), tr("Disabled"), VehicleSummaryItem::Muted});
    } else if (fenceEnable) {
        addAction(QStringLiteral("FENCE_ACTION"), tr("Geofence"), std::nullopt);
    }

    addAction(QStringLiteral("FS_LEAK_ENABLE"), tr("Leak"), 0);

    // ArduPilot 4.7 replaced ARMING_CHECK, where bit 0 runs every check, with ARMING_SKIPCHK, where no bit set does
    if (const Fact* const armingCheck = _parameterFact(QStringLiteral("ARMING_CHECK"))) {
        const bool all = armingCheck->rawValue().toInt() & 1;
        items.append({tr("Arming Checks"), all ? tr("All") : tr("Some disabled"), all ? VehicleSummaryItem::Normal : VehicleSummaryItem::Attention});
    } else if (const Fact* const skipCheck = _parameterFact(QStringLiteral("ARMING_SKIPCHK"))) {
        const bool all = skipCheck->rawValue().toInt() == 0;
        items.append({tr("Arming Checks"), all ? tr("All") : tr("Some disabled"), all ? VehicleSummaryItem::Normal : VehicleSummaryItem::Attention});
    }

    return items;
}
