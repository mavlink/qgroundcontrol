#include "APMPortsComponent.h"

#include "Fact.h"

namespace {

// Keep in sync with APMPortsRows.js
constexpr int kMaxSerialPorts = 10;

QString serialParam(int port, const char* suffix)
{
    return QStringLiteral("SERIAL%1_%2").arg(port).arg(QLatin1String(suffix));
}

}  // namespace

APMPortsComponent::APMPortsComponent(Vehicle* vehicle, AutoPilotPlugin* autopilot, QObject* parent)
    : VehicleComponent(vehicle, autopilot, AutoPilotPlugin::UnknownVehicleComponent, parent)
    , _name(tr("Ports"))
{}

QString APMPortsComponent::description() const
{
    return tr("Configure what each serial port is used for and its baud rate.");
}

QString APMPortsComponent::iconResource() const
{
    return QStringLiteral("/InstrumentValueIcons/link.svg");
}

QStringList APMPortsComponent::searchKeywords() const
{
    return {tr("Serial"), tr("UART"), tr("Telemetry"), tr("Baud rate"), tr("Protocol"), tr("GPS port")};
}

QUrl APMPortsComponent::setupSource() const
{
    return QUrl::fromUserInput(QStringLiteral("qrc:/qml/QGroundControl/AutoPilotPlugins/APM/APMPortsComponent.qml"));
}

QStringList APMPortsComponent::summaryChangedTriggerList() const
{
    QStringList params;
    for (int port = 0; port < kMaxSerialPorts; port++) {
        params << serialParam(port, "PROTOCOL");
    }
    return params;
}

QList<VehicleSummaryItem> APMPortsComponent::summaryItems() const
{
    QList<VehicleSummaryItem> items;
    for (int port = 0; port < kMaxSerialPorts; port++) {
        Fact* const protocol = _parameterFact(serialParam(port, "PROTOCOL"));
        if (!protocol) {
            continue;
        }
        const bool unused = protocol->rawValue().toInt() == -1;
        items.append({tr("Serial %1").arg(port), protocol->enumStringValue(), unused ? VehicleSummaryItem::Muted : VehicleSummaryItem::Normal});
    }
    return items;
}
