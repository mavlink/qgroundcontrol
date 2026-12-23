#include "APMTuningComponent.h"

#include "Fact.h"

APMTuningComponent::APMTuningComponent(Vehicle* vehicle, AutoPilotPlugin* autopilot, QObject* parent)
    : VehicleComponent(vehicle, autopilot, AutoPilotPlugin::UnknownVehicleComponent, parent)
    , _name(tr("Tuning"))
{}

QString APMTuningComponent::description() const
{
    return tr("Configure flight response, AutoTune and in-flight tuning.");
}

QStringList APMTuningComponent::searchKeywords() const
{
    return {tr("PID"), tr("Sensitivity"), tr("AutoTune"), tr("Motor spin"), tr("Tuning knob")};
}

QUrl APMTuningComponent::setupSource() const
{
    return QUrl::fromUserInput(QStringLiteral("qrc:/qml/QGroundControl/AutoPilotPlugins/APM/APMTuningComponent.qml"));
}

QStringList APMTuningComponent::summaryChangedTriggerList() const
{
    return {"ATC_RAT_RLL_P", "AUTOTUNE_AXES", "TUNE"};
}

QList<VehicleSummaryItem> APMTuningComponent::summaryItems() const
{
    QList<VehicleSummaryItem> items;

    if (Fact* const sensitivity = _parameterFact(QStringLiteral("ATC_RAT_RLL_P"))) {
        items.append({tr("Roll/Pitch Sensitivity"), sensitivity->cookedValueString()});
    }
    if (Fact* const axes = _parameterFact(QStringLiteral("AUTOTUNE_AXES"))) {
        items.append(_bitmaskSummaryItem(axes, tr("AutoTune Axes"), tr("None"), VehicleSummaryItem::Muted));
    }
    if (Fact* const knob = _parameterFact(QStringLiteral("TUNE"))) {
        items.append({tr("Tuning Knob"), knob->enumStringValue(), knob->rawValue().toInt() == 0 ? VehicleSummaryItem::Muted : VehicleSummaryItem::Normal});
    }

    return items;
}
