#include "APMCollisionComponent.h"

#include "Fact.h"

APMCollisionComponent::APMCollisionComponent(Vehicle* vehicle, AutoPilotPlugin* autopilot, QObject* parent)
    : VehicleComponent(vehicle, autopilot, AutoPilotPlugin::UnknownVehicleComponent, parent)
    , _name(tr("Collision"))
{}

QString APMCollisionComponent::description() const
{
    return tr("Configure obstacle avoidance, proximity sensors, path planning and traffic avoidance.");
}

QString APMCollisionComponent::iconResource() const
{
    return QStringLiteral("/InstrumentValueIcons/radar.svg");
}

QStringList APMCollisionComponent::searchKeywords() const
{
    return {tr("Avoidance"), tr("Obstacle"), tr("Proximity"), tr("Lidar"), tr("BendyRuler"), tr("Dijkstra"), tr("ADS-B"), tr("Traffic")};
}

QUrl APMCollisionComponent::setupSource() const
{
    return QUrl::fromUserInput(QStringLiteral("qrc:/qml/QGroundControl/AutoPilotPlugins/APM/APMCollisionComponent.qml"));
}

QStringList APMCollisionComponent::summaryChangedTriggerList() const
{
    return {"AVOID_ENABLE", "PRX1_TYPE", "OA_TYPE", "AVD_ENABLE"};
}

QList<VehicleSummaryItem> APMCollisionComponent::summaryItems() const
{
    QList<VehicleSummaryItem> items;

    const auto addChoice = [this, &items](const char* param, const QString& caption) {
        Fact* const fact = _parameterFact(QLatin1String(param));
        if (fact) {
            items.append({caption, fact->enumStringValue(), fact->rawValue().toInt() == 0 ? VehicleSummaryItem::Muted : VehicleSummaryItem::Normal});
        }
    };

    if (Fact* const avoid = _parameterFact(QStringLiteral("AVOID_ENABLE"))) {
        items.append(_bitmaskSummaryItem(avoid, tr("Avoidance"), tr("Disabled"), VehicleSummaryItem::Muted));
    }
    addChoice("PRX1_TYPE", tr("Proximity Sensor"));
    addChoice("OA_TYPE", tr("Path Planning"));
    addChoice("AVD_ENABLE", tr("Traffic Avoidance"));

    return items;
}
