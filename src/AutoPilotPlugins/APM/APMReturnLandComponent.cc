#include "APMReturnLandComponent.h"

#include "Fact.h"
#include "Vehicle.h"

APMReturnLandComponent::APMReturnLandComponent(Vehicle* vehicle, AutoPilotPlugin* autopilot, QObject* parent)
    : VehicleComponent(vehicle, autopilot, AutoPilotPlugin::UnknownVehicleComponent, parent)
    , _name(tr("Return & Land"))
{}

QString APMReturnLandComponent::description() const
{
    return tr("Configure how the vehicle returns home and lands.");
}

QString APMReturnLandComponent::iconResource() const
{
    return QStringLiteral("/InstrumentValueIcons/home.svg");
}

QStringList APMReturnLandComponent::searchKeywords() const
{
    return {tr("RTL"), tr("Return to launch"), tr("Return altitude"), tr("SmartRTL"), tr("QRTL"), tr("Land speed"), tr("Landing"), tr("Flare")};
}

QUrl APMReturnLandComponent::setupSource() const
{
    return QUrl::fromUserInput(QStringLiteral("qrc:/qml/QGroundControl/AutoPilotPlugins/APM/APMReturnLandComponent.qml"));
}

QStringList APMReturnLandComponent::summaryChangedTriggerList() const
{
    return {"RTL_ALT", "RTL_ALT_M", "RTL_ALT_FINAL", "RTL_ALT_FINAL_M", "RTL_ALTITUDE", "RTL_AUTOLAND", "Q_RTL_MODE", "RTL_SPEED"};
}

QList<VehicleSummaryItem> APMReturnLandComponent::summaryItems() const
{
    QList<VehicleSummaryItem> items;

    // ArduPilot 4.7 renamed the Copter altitudes from centimeters (RTL_ALT) to meters (RTL_ALT_M). zeroText is shown
    // for an altitude of 0.
    const auto addCopterAltitude = [this, &items](const char* newName, const char* oldName, const QString& caption, const QString& zeroText, const QString& format) {
        const Fact* const newFact = _parameterFact(QLatin1String(newName));
        const Fact* const fact = newFact ? newFact : _parameterFact(QLatin1String(oldName));
        if (!fact) {
            return;
        }
        const QString value = newFact ? _valueWithUnits(fact) : _centimetersWithUnits(fact);
        items.append({caption, fact->rawValue().toDouble() == 0 ? zeroText : format.arg(value)});
    };

    addCopterAltitude("RTL_ALT_M", "RTL_ALT", tr("Return Altitude"), tr("Current altitude"), QStringLiteral("%1"));
    addCopterAltitude("RTL_ALT_FINAL_M", "RTL_ALT_FINAL", tr("At Home"), tr("Land"), tr("Hold at %1"));

    if (const Fact* const planeAlt = _parameterFact(QStringLiteral("RTL_ALTITUDE"))) {
        items.append({tr("Return Altitude"), planeAlt->rawValue().toDouble() < 0 ? tr("Current altitude") : _valueWithUnits(planeAlt)});
    }
    if (Fact* const autoLand = _parameterFact(QStringLiteral("RTL_AUTOLAND"))) {
        items.append({tr("Auto Land"), autoLand->enumStringValue(), autoLand->rawValue().toInt() == 0 ? VehicleSummaryItem::Muted : VehicleSummaryItem::Normal});
    }
    if (Fact* const vtolReturn = _parameterFact(QStringLiteral("Q_RTL_MODE"))) {
        items.append({tr("VTOL Return"), vtolReturn->enumStringValue(), vtolReturn->rawValue().toInt() == 0 ? VehicleSummaryItem::Muted : VehicleSummaryItem::Normal});
    }

    if (_vehicle->rover()) {
        if (const Fact* const speed = _parameterFact(QStringLiteral("RTL_SPEED"))) {
            items.append({tr("Return Speed"), speed->rawValue().toDouble() == 0 ? tr("Cruise speed") : _valueWithUnits(speed)});
        }
    }

    return items;
}
