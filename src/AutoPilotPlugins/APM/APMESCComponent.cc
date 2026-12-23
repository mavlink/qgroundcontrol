#include "APMESCComponent.h"

#include "Fact.h"

APMESCComponent::APMESCComponent(Vehicle* vehicle, AutoPilotPlugin* autopilot, QObject* parent)
    : VehicleComponent(vehicle, autopilot, AutoPilotPlugin::KnownESCVehicleComponent, parent)
    , _name(tr("ESC"))
{}

QString APMESCComponent::description() const
{
    return tr("Configure and calibrate Electronic Speed Controllers.");
}

QString APMESCComponent::iconResource() const
{
    return QStringLiteral("/qmlimages/EscIndicator.svg");
}

QStringList APMESCComponent::searchKeywords() const
{
    return {tr("DShot"), tr("OneShot"), tr("PWM"), tr("Motor spin"), tr("ESC calibration"), tr("BLHeli")};
}

QUrl APMESCComponent::setupSource() const
{
    return QUrl::fromUserInput(QStringLiteral("qrc:/qml/QGroundControl/AutoPilotPlugins/APM/APMESCComponent.qml"));
}

QString APMESCComponent::_motorPrefix() const
{
    return _parameterFact(QStringLiteral("MOT_PWM_TYPE")) ? QStringLiteral("MOT_") : QStringLiteral("Q_M_");
}

QStringList APMESCComponent::summaryChangedTriggerList() const
{
    return {"MOT_PWM_TYPE", "Q_M_PWM_TYPE", "SERVO_DSHOT_ESC"};
}

QList<VehicleSummaryItem> APMESCComponent::summaryItems() const
{
    QList<VehicleSummaryItem> items;

    Fact* const outputType = _parameterFact(_motorPrefix() + QStringLiteral("PWM_TYPE"));
    if (!outputType) {
        return items;
    }
    items.append({tr("Output"), outputType->enumStringValue()});

    // Rover numbers the DShot output types one higher than the other vehicles, so match them by name
    if (outputType->enumStringValue().startsWith(QStringLiteral("DShot"))) {
        if (Fact* const escType = _parameterFact(QStringLiteral("SERVO_DSHOT_ESC"))) {
            items.append({tr("DShot ESC"), escType->enumStringValue(), escType->rawValue().toInt() == 0 ? VehicleSummaryItem::Muted : VehicleSummaryItem::Normal});
        }
    }

    return items;
}
