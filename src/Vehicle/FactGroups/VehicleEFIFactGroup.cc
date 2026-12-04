#include "VehicleEFIFactGroup.h"

#include "MAVLinkLib.h"
#include "Vehicle.h"

namespace {

// ArduPilot reports an unavailable EFI temperature as 0 K converted to degC (-273.15). The threshold sits just
// above that so float rounding of the sentinel cannot slip past it; no real reading is that cold.
constexpr float EFI_TEMPERATURE_UNAVAILABLE_MAX_DEGC = -273.0F;

double efiTemperatureOrNaN(float degC)
{
    return (degC <= EFI_TEMPERATURE_UNAVAILABLE_MAX_DEGC) ? qQNaN() : degC;
}

// MAVLink EFI_STATUS: zero in ignition_voltage / fuel_pressure means "unknown".
double efiNonZeroOrNaN(float value)
{
    return (value == 0.0F) ? qQNaN() : value;
}

}  // namespace

VehicleEFIFactGroup::VehicleEFIFactGroup(QObject *parent)
    : FactGroup(1000, QStringLiteral(":/json/Vehicle/EFIFact.json"), parent)
{
    _addFact(&_healthFact);
    _addFact(&_ecuIndexFact);
    _addFact(&_rpmFact);
    _addFact(&_fuelConsumedFact);
    _addFact(&_fuelFlowFact);
    _addFact(&_engineLoadFact);
    _addFact(&_sparkTimeFact);
    _addFact(&_throttlePosFact);
    _addFact(&_baroPressFact);
    _addFact(&_intakePressFact);
    _addFact(&_intakeTempFact);
    _addFact(&_cylinderTempFact);
    _addFact(&_ignTimeFact);
    _addFact(&_exGasTempFact);
    _addFact(&_injTimeFact);
    _addFact(&_throttleOutFact);
    _addFact(&_ptCompFact);
    _addFact(&_ignVoltageFact);
    _addFact(&_fuelPressureFact);

    _healthFact.setRawValue(qQNaN());
    _ecuIndexFact.setRawValue(qQNaN());
    _rpmFact.setRawValue(qQNaN());
    _fuelConsumedFact.setRawValue(qQNaN());
    _fuelFlowFact.setRawValue(qQNaN());
    _engineLoadFact.setRawValue(qQNaN());
    _sparkTimeFact.setRawValue(qQNaN());
    _throttlePosFact.setRawValue(qQNaN());
    _baroPressFact.setRawValue(qQNaN());
    _intakePressFact.setRawValue(qQNaN());
    _intakeTempFact.setRawValue(qQNaN());
    _cylinderTempFact.setRawValue(qQNaN());
    _ignTimeFact.setRawValue(qQNaN());
    _exGasTempFact.setRawValue(qQNaN());
    _injTimeFact.setRawValue(qQNaN());
    _throttleOutFact.setRawValue(qQNaN());
    _ptCompFact.setRawValue(qQNaN());
    _ignVoltageFact.setRawValue(qQNaN());
    _fuelPressureFact.setRawValue(qQNaN());
}

void VehicleEFIFactGroup::handleMessage(Vehicle *vehicle, const mavlink_message_t &message)
{
    Q_UNUSED(vehicle);

    switch (message.msgid) {
    case MAVLINK_MSG_ID_EFI_STATUS:
        _handleEFIStatus(message);
        break;
    default:
        break;
    }
}

void VehicleEFIFactGroup::_handleEFIStatus(const mavlink_message_t &message)
{
    mavlink_efi_status_t efi{};
    mavlink_msg_efi_status_decode(&message, &efi);

    health()->setRawValue(efi.health);
    ecuIndex()->setRawValue(efi.ecu_index);
    rpm()->setRawValue(efi.rpm);
    fuelConsumed()->setRawValue(efi.fuel_consumed);
    fuelFlow()->setRawValue(efi.fuel_flow);
    engineLoad()->setRawValue(efi.engine_load);
    throttlePos()->setRawValue(efi.throttle_position);
    sparkTime()->setRawValue(efi.spark_dwell_time);
    baroPress()->setRawValue(efi.barometric_pressure);
    intakePress()->setRawValue(efi.intake_manifold_pressure);
    intakeTemp()->setRawValue(efiTemperatureOrNaN(efi.intake_manifold_temperature));
    cylinderTemp()->setRawValue(efiTemperatureOrNaN(efi.cylinder_head_temperature));
    ignTime()->setRawValue(efi.ignition_timing);
    injTime()->setRawValue(efi.injection_time);
    exGasTemp()->setRawValue(efiTemperatureOrNaN(efi.exhaust_gas_temperature));
    throttleOut()->setRawValue(efi.throttle_out);
    ptComp()->setRawValue(efi.pt_compensation);
    ignVoltage()->setRawValue(efiNonZeroOrNaN(efi.ignition_voltage));
    fuelPressure()->setRawValue(efiNonZeroOrNaN(efi.fuel_pressure));

    _setTelemetryAvailable(true);
}
