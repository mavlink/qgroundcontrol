#include "APMLoggingComponent.h"

#include "Fact.h"

APMLoggingComponent::APMLoggingComponent(Vehicle* vehicle, AutoPilotPlugin* autopilot, QObject* parent)
    : VehicleComponent(vehicle, autopilot, AutoPilotPlugin::UnknownVehicleComponent, parent)
    , _name(tr("Logging"))
{}

QString APMLoggingComponent::description() const
{
    return tr("Configure where the vehicle logs, what it logs and when.");
}

QStringList APMLoggingComponent::searchKeywords() const
{
    return {tr("Log"), tr("Dataflash"), tr("SD card"), tr("Log bitmask"), tr("Replay"), tr("Disarmed")};
}

QUrl APMLoggingComponent::setupSource() const
{
    return QUrl::fromUserInput(QStringLiteral("qrc:/qml/QGroundControl/AutoPilotPlugins/APM/APMLoggingComponent.qml"));
}

QStringList APMLoggingComponent::summaryChangedTriggerList() const
{
    return {"LOG_BACKEND_TYPE", "LOG_DISARMED"};
}

QList<VehicleSummaryItem> APMLoggingComponent::summaryItems() const
{
    QList<VehicleSummaryItem> items;

    if (Fact* const backends = _parameterFact(QStringLiteral("LOG_BACKEND_TYPE"))) {
        items.append(_bitmaskSummaryItem(backends, tr("Backends"), tr("None"), VehicleSummaryItem::Attention));
    }
    if (Fact* const disarmed = _parameterFact(QStringLiteral("LOG_DISARMED"))) {
        items.append({tr("While Disarmed"), disarmed->enumStringValue(), disarmed->rawValue().toInt() == 0 ? VehicleSummaryItem::Muted : VehicleSummaryItem::Normal});
    }

    return items;
}
