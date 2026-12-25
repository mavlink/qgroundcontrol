#include "APMFlightBehaviorComponent.h"

#include "Fact.h"

APMFlightBehaviorComponent::APMFlightBehaviorComponent(Vehicle* vehicle, AutoPilotPlugin* autopilot, QObject* parent)
    : VehicleComponent(vehicle, autopilot, AutoPilotPlugin::UnknownVehicleComponent, parent)
    , _name(tr("Flight Behavior"))
{}

QString APMFlightBehaviorComponent::description() const
{
    return tr("Configure lean angle, pilot climb and yaw limits, and loiter and waypoint speeds.");
}

QString APMFlightBehaviorComponent::iconResource() const
{
    return QStringLiteral("/qmlimages/TuningComponentIcon.png");
}

QStringList APMFlightBehaviorComponent::searchKeywords() const
{
    return {tr("Lean angle"), tr("Angle max"), tr("Climb speed"), tr("Descent speed"), tr("Yaw rate"), tr("Loiter speed"), tr("Waypoint speed"), tr("Takeoff altitude")};
}

QUrl APMFlightBehaviorComponent::setupSource() const
{
    return QUrl::fromUserInput(QStringLiteral("qrc:/qml/QGroundControl/AutoPilotPlugins/APM/APMFlightBehaviorComponent.qml"));
}

QStringList APMFlightBehaviorComponent::summaryChangedTriggerList() const
{
    return {"ATC_ANGLE_MAX", "ANGLE_MAX", "LOIT_SPEED_MS", "LOIT_SPEED", "WP_SPD", "WPNAV_SPEED"};
}

QList<VehicleSummaryItem> APMFlightBehaviorComponent::summaryItems() const
{
    QList<VehicleSummaryItem> items;

    // ArduPilot 4.7 renamed these speeds and changed them from cm/s to m/s
    const auto addValue = [this, &items](const char* newName, const char* oldName, const QString& caption) {
        if (const Fact* const fact = _parameterFact(QLatin1String(newName))) {
            items.append({caption, _valueWithUnits(fact)});
        } else if (const Fact* const oldFact = _parameterFact(QLatin1String(oldName))) {
            items.append({caption, _centimetersPerSecondWithUnits(oldFact)});
        }
    };

    // QGC converts "centi-degrees" but not ANGLE_MAX's "cdeg"
    if (const Fact* const angleMax = _parameterFact(QStringLiteral("ATC_ANGLE_MAX"))) {
        items.append({tr("Max Lean Angle"), _valueWithUnits(angleMax)});
    } else if (const Fact* const oldAngleMax = _parameterFact(QStringLiteral("ANGLE_MAX"))) {
        items.append({tr("Max Lean Angle"), tr("%1 deg").arg(oldAngleMax->rawValue().toDouble() / 100.0)});
    }
    addValue("LOIT_SPEED_MS", "LOIT_SPEED", tr("Loiter Speed"));
    addValue("WP_SPD", "WPNAV_SPEED", tr("Waypoint Speed"));

    return items;
}
