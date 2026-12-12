#include "BetaflightSafetyComponent.h"

#include "Fact.h"

BetaflightSafetyComponent::BetaflightSafetyComponent(Vehicle* vehicle, AutoPilotPlugin* autopilot, QObject* parent)
    : VehicleComponent(vehicle, autopilot, AutoPilotPlugin::KnownSafetyVehicleComponent, parent)
    , _name(tr("Safety"))
{}

QString BetaflightSafetyComponent::description() const
{
    return tr(
        "Configure what the vehicle does when it loses the ground station or the radio link, and how the "
        "autopilot lands.");
}

QString BetaflightSafetyComponent::iconResource() const
{
    return QStringLiteral("/InstrumentValueIcons/exclamation-outline.svg");
}

QStringList BetaflightSafetyComponent::searchKeywords() const
{
    return {
        tr("Failsafe"), tr("GCS"),     tr("Ground station"), tr("Data link loss"), tr("Radio"),
        tr("RC loss"),  tr("Landing"), tr("Geofence"),       tr("Fence"),
    };
}

QUrl BetaflightSafetyComponent::setupSource() const
{
    return QUrl::fromUserInput(
        QStringLiteral("qrc:/qml/QGroundControl/AutoPilotPlugins/Betaflight/BetaflightSafetyComponent.qml"));
}

QStringList BetaflightSafetyComponent::summaryChangedTriggerList() const
{
    return {QStringLiteral("GCS_FS_ACTION"), QStringLiteral("AP_RX_LOSS")};
}

QList<VehicleSummaryItem> BetaflightSafetyComponent::summaryItems() const
{
    QList<VehicleSummaryItem> items;

    Fact* const gcsAction = _parameterFact(QStringLiteral("GCS_FS_ACTION"));
    if (gcsAction) {
        const bool gcsFailsafeOff = gcsAction->rawValue().toInt() == 0;
        items.append({tr("GCS Loss"), gcsAction->enumStringValue(),
                      gcsFailsafeOff ? VehicleSummaryItem::Muted : VehicleSummaryItem::Normal});
    }

    Fact* const rxLoss = _parameterFact(QStringLiteral("AP_RX_LOSS"));
    if (rxLoss) {
        items.append({tr("Link Loss In Autopilot"), rxLoss->enumStringValue()});
    }

    return items;
}
