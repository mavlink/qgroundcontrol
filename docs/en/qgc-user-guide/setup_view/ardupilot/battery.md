# Battery (ArduPilot)

The Battery page sets up the battery monitors: one row per battery ArduPilot supports, up to 16.
The low and critical battery levels and actions are on the [Failsafes](failsafes.md) page.

Each row shows the monitor type and the battery capacity.
ArduPilot hides a disabled monitor's other settings, so they appear after choosing a monitor type and rebooting the vehicle.
Select **In Use** (the default) to show only enabled batteries; the first battery is always shown.

Calibration settings appear for the monitor types that use them:

- **Voltage multiplier** — for monitors with an analog voltage input.
- **Amps per volt** and **Current offset** — for monitors with an analog current input.
- **Batteries to sum** — for a monitor that sums other batteries.
- **ESCs to read** — for a monitor that reads ESC telemetry.

## Voltage and Current Calibration

_QGroundControl_ can calculate the voltage multiplier and amps per volt from measurements:

1. Measure the battery voltage with a multimeter.
1. Click **Calculate** next to _Voltage multiplier_, enter the measured voltage and click **Calculate**.
1. Measure the current drawn from the battery.
1. Click **Calculate** next to _Amps per volt_, enter the measured current and click **Calculate**.

**Calculate** is available while the vehicle reports telemetry for that battery and the setting is above 0.
