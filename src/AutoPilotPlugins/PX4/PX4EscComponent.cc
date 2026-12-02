#include "PX4EscComponent.h"

#include <algorithm>

#include "Fact.h"

namespace {

// Keep in sync with PX4EscRows.js timerParams()
constexpr int kTimerGroupCount = 8;
constexpr int kEscMotorCount = 12;
// Output protocol values from -8 to -6 are bidirectional DShot
constexpr int kBidirectionalDShotMax = -6;

}  // namespace

PX4EscComponent::PX4EscComponent(Vehicle* vehicle, AutoPilotPlugin* autopilot, QObject* parent)
    : VehicleComponent(vehicle, autopilot, AutoPilotPlugin::UnknownVehicleComponent, parent)
    , _name(tr("ESC"))
{}

QString PX4EscComponent::description() const
{
    return tr("Calibrate PWM ESCs and configure DShot and DroneCAN ESC settings.");
}

QString PX4EscComponent::iconResource() const
{
    return QStringLiteral("/InstrumentValueIcons/bolt.svg");
}

QStringList PX4EscComponent::searchKeywords() const
{
    return {
        tr("Electronic speed controller"), tr("Calibration"), tr("Motor"), tr("PWM"), tr("DShot"), tr("DroneCAN"),
    };
}

QUrl PX4EscComponent::setupSource() const
{
    return QUrl::fromUserInput(QStringLiteral("qrc:/qml/QGroundControl/AutoPilotPlugins/PX4/PX4EscComponent.qml"));
}

QStringList PX4EscComponent::summaryChangedTriggerList() const
{
    QStringList triggers{"DSHOT_BIDIR_EN", "MOT_POLE_COUNT", "CA_ROTOR_COUNT"};
    for (int i = 0; i < kTimerGroupCount; i++) {
        triggers.append(QStringLiteral("PWM_MAIN_TIM%1").arg(i));
        triggers.append(QStringLiteral("PWM_AUX_TIM%1").arg(i));
    }
    for (int motor = 1; motor <= kEscMotorCount; motor++) {
        triggers.append(QStringLiteral("DSHOT_MOT_POL%1").arg(motor));
    }

    return triggers;
}

QList<VehicleSummaryItem> PX4EscComponent::summaryItems() const
{
    // Output protocol values of -1 and above are PWM or OneShot, below -1 are DShot
    bool pwm = false;
    bool dshot = false;
    bool bidirectionalDShot = false;
    for (int i = 0; i < kTimerGroupCount; i++) {
        for (const QString& prefix : {QStringLiteral("PWM_MAIN_TIM"), QStringLiteral("PWM_AUX_TIM")}) {
            const Fact* const protocol = _parameterFact(prefix + QString::number(i));
            if (!protocol) {
                continue;
            }
            const int value = protocol->rawValue().toInt();
            if (value < -1) {
                dshot = true;
                bidirectionalDShot = bidirectionalDShot || value <= kBidirectionalDShotMax;
            } else {
                pwm = true;
            }
        }
    }

    QList<VehicleSummaryItem> items;
    if (dshot && pwm) {
        items.append({tr("Output"), tr("DShot and PWM")});
    } else if (dshot) {
        items.append({tr("Output"), tr("DShot")});
    } else if (pwm) {
        items.append({tr("Output"), tr("PWM")});
    }

    if (dshot) {
        Fact* const bidirectional = _parameterFact(QStringLiteral("DSHOT_BIDIR_EN"));
        if (bidirectional) {
            items.append({tr("Bidirectional DShot"), bidirectional->enumStringValue(),
                          bidirectional->rawValue().toInt() == 0 ? VehicleSummaryItem::Muted
                                                                 : VehicleSummaryItem::Normal});
        } else {
            // PX4 v1.18 dropped DSHOT_BIDIR_EN: a bidirectional DShot protocol on a timer turns it on
            items.append({tr("Bidirectional DShot"), bidirectionalDShot ? tr("Enabled") : tr("Disabled"),
                          bidirectionalDShot ? VehicleSummaryItem::Normal : VehicleSummaryItem::Muted});
        }
        const Fact* const poles = _parameterFact(QStringLiteral("MOT_POLE_COUNT"));
        if (poles) {
            items.append({tr("Motor Poles"), poles->cookedValueString()});
        } else {
            const QString motorPoles = _motorPoleSummary();
            if (!motorPoles.isEmpty()) {
                items.append({tr("Motor Poles"), motorPoles});
            }
        }
    }

    return items;
}

QString PX4EscComponent::_motorPoleSummary() const
{
    const Fact* const rotorCount = _parameterFact(QStringLiteral("CA_ROTOR_COUNT"));
    const int motorCount = rotorCount && rotorCount->rawValue().toInt() > 0
                               ? std::min(rotorCount->rawValue().toInt(), kEscMotorCount)
                               : kEscMotorCount;

    QString summary;
    for (int motor = 1; motor <= motorCount; motor++) {
        const Fact* const poles = _parameterFact(QStringLiteral("DSHOT_MOT_POL%1").arg(motor));
        if (!poles) {
            continue;
        }
        const QString value = poles->cookedValueString();
        if (summary.isEmpty()) {
            summary = value;
        } else if (value != summary) {
            return tr("Mixed");
        }
    }

    return summary;
}
