# Failsafes (ArduPilot)

The Failsafes page configures what the vehicle does when it loses a link, runs low on power or detects a fault.
It also holds the geofence and the arming checks.
It works with ArduPilot 4.5 and later on Copter, Plane, Rover and Sub.

The page only shows settings the connected vehicle has, and only the failsafes that apply to its type.
For example, _Leak_ is shown for Sub only, and _VTOL transition failure_ for QuadPlanes only.
The choices, units and limits of each setting come from the vehicle's parameter metadata.

## Failsafe Rows

Each row shows:

- **Failsafe** — the name, the parameters it uses and a short description.
  The dot next to the name is green when the failsafe is active, and hollow when it is turned off.
  A _Warning only_ chip marks failsafes that only show a message.
- **Cells** — one captioned cell per setting: the trigger (a timeout or threshold), the action, and any options.
  A colored marker next to an action shows how severe it is: warning, hold, mode fallback, return, land or surface, or terminate/disarm.
  ArduPilot numbers the same action differently on each vehicle, so the marker follows the connected vehicle's choices.
  Settings that only take effect after the vehicle reboots are marked _Applies after reboot_.
  Once one is changed from the value it had when the page opened, the mark becomes a _Reboot required_ warning.

Rows are grouped by cause:

- **Power** — one row per enabled battery monitor: the low and critical actions, the voltage and remaining capacity that trigger them, and the minimum voltage and capacity to arm.
  Battery monitors themselves are set up on the [Battery](battery.md) page.
- **Link Loss** — RC loss (throttle failsafe), ground station loss and, for Sub, pilot input loss.
  On Plane, RC loss has a short and a long action, and ground station loss uses the long action.
  On Rover, both link losses share one action.
- **Navigation** — the geofence, position estimate (EKF) loss, dead reckoning (Copter) and terrain data loss (Sub).
  Polygon and circle fences are drawn in Plan View.
- **Vehicle Health** — crash, high vibration (Copter), VTOL transition failure (QuadPlane), and leak, internal pressure and internal temperature (Sub).
- **Failsafe Behavior** — the cases in which a failsafe lets the vehicle carry on, such as continuing a mission in Auto.
- **Arming** — the pre-arm checks and how the vehicle can arm.

::: warning
Disabling arming checks can be dangerous. Only disable checks if you understand the safety implications.
:::

ArduPilot 4.7 replaced `ARMING_CHECK` (checks to run) with `ARMING_SKIPCHK` (checks to skip). The page shows whichever the vehicle has.

Every _Return_ action uses the settings on the [Return & Land](return_land.md) page.
Select **Active** to hide the failsafes that are turned off.
Changes are written to the vehicle immediately and can be made in flight.
