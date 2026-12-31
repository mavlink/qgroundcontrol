#include "VehicleComponent.h"

#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <QtQuick/QQuickItem>

#include "Fact.h"
#include "ParameterManager.h"
#include "QGCLoggingCategory.h"
#include "Vehicle.h"

QGC_LOGGING_CATEGORY(VehicleComponentLog, "AutoPilotPlugins.VehicleComponent");

VehicleComponent::VehicleComponent(Vehicle* vehicle, AutoPilotPlugin* autopilot, AutoPilotPlugin::KnownVehicleComponent KnownVehicleComponent, QObject* parent)
    : QObject(parent)
    , _vehicle(vehicle)
    , _autopilot(autopilot)
    , _KnownVehicleComponent(KnownVehicleComponent)
{
    // qCDebug(VehicleComponentLog) << Q_FUNC_INFO << this;

    if (!vehicle || !autopilot) {
        qCWarning(VehicleComponentLog) << "Internal error";
    }

    (void) connect(this, &VehicleComponent::setupCompleteChanged, this, &VehicleComponent::summaryItemsChanged);
}

VehicleComponent::~VehicleComponent()
{
    // qCDebug(VehicleComponentLog) << Q_FUNC_INFO << this;
}

void VehicleComponent::addSummaryQmlComponent(QQmlContext* context, QQuickItem* parent)
{
    if (!context) {
        qCWarning(VehicleComponentLog) << "Internal error";
        return;
    }

    QQmlComponent component = new QQmlComponent(context->engine(), QUrl::fromUserInput("qrc:/qml/VehicleComponentSummaryButton.qml"), this);
    if (component.status() == QQmlComponent::Error) {
        qCWarning(VehicleComponentLog) << component.errors();
        return;
    }

    QQuickItem* const item = qobject_cast<QQuickItem*>(component.create(context));
    if (!item) {
        qCWarning(VehicleComponentLog) << "Internal error";
        return;
    }

    item->setParentItem(parent);
    item->setProperty("vehicleComponent", QVariant::fromValue(this));
}

void VehicleComponent::setupTriggerSignals()
{
    // Watch for changed on trigger list params
    for (const QString& paramName : setupCompleteChangedTriggerList()) {
        if (_vehicle->parameterManager()->parameterExists(ParameterManager::defaultComponentId, paramName)) {
            Fact* const fact = _vehicle->parameterManager()->getParameter(ParameterManager::defaultComponentId, paramName);
            (void) connect(fact, &Fact::valueChanged, this, &VehicleComponent::_triggerUpdated);
        }
    }

    for (const QString& paramName : summaryChangedTriggerList()) {
        if (_vehicle->parameterManager()->parameterExists(ParameterManager::defaultComponentId, paramName)) {
            Fact* const fact = _vehicle->parameterManager()->getParameter(ParameterManager::defaultComponentId, paramName);
            (void) connect(fact, &Fact::valueChanged, this, &VehicleComponent::summaryItemsChanged);
        }
    }
}

Fact* VehicleComponent::_parameterFact(const QString& name) const
{
    ParameterManager* const parameterManager = _vehicle->parameterManager();
    if (!parameterManager->parameterExists(ParameterManager::defaultComponentId, name)) {
        return nullptr;
    }

    return parameterManager->getParameter(ParameterManager::defaultComponentId, name);
}

QString VehicleComponent::_valueWithUnits(const Fact* fact)
{
    const QString units = fact->cookedUnits();
    return units.isEmpty() ? fact->cookedValueString() : fact->cookedValueString() + QLatin1Char(' ') + units;
}

VehicleSummaryItem VehicleComponent::_bitmaskSummaryItem(const Fact* fact, const QString& caption, const QString& noneText, VehicleSummaryItem::State noneState)
{
    if (fact->rawValue().toInt() == 0) {
        return {caption, noneText, noneState};
    }
    return {caption, fact->selectedBitmaskStrings().join(QStringLiteral(", "))};
}

QString VehicleComponent::_centimetersWithUnits(const Fact* fact)
{
    const double distance = FactMetaData::metersToAppSettingsHorizontalDistanceUnits(fact->rawValue().toDouble() / 100.0).toDouble();
    return QStringLiteral("%1 %2").arg(QString::number(distance, 'f', 1), FactMetaData::appSettingsHorizontalDistanceUnitsString());
}

QString VehicleComponent::_centimetersPerSecondWithUnits(const Fact* fact)
{
    const double speed = FactMetaData::metersSecondToAppSettingsSpeedUnits(fact->rawValue().toDouble() / 100.0).toDouble();
    return QStringLiteral("%1 %2").arg(QString::number(speed, 'f', 1), FactMetaData::appSettingsSpeedUnitsString());
}
