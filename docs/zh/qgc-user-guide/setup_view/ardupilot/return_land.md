# Return & Land (ArduPilot)

The Return & Land page configures how the vehicle returns home and how it lands.
Every _RTL_ action uses these settings, including the failsafes on the [Failsafes](failsafes.md) page and the RTL flight mode.
Sub has no return mode, so the page is not shown for it.

The page only shows settings the connected vehicle has, and only those that apply to its type.
The choices, units and limits of each setting come from the vehicle's parameter metadata.
Changes are written to the vehicle immediately and can be made in flight.

ArduPilot 4.7 renamed many Copter settings and changed their units, for example `RTL_ALT` in centimeters became `RTL_ALT_M` in meters.
The page shows whichever name the vehicle has.

## Return

- **Return** — the altitude the vehicle returns at, and for Copter the minimum climb, cone slope and speed.
  On Copter _0_ returns at the current altitude, and on Plane _-1_ does.
  Plane also sets the loiter radius at home and whether to land automatically with a landing sequence.
- **At home** (Copter) — how long to loiter above home, then whether to land (_0_) or hold at the final altitude.
- **VTOL return** (QuadPlane) — whether RTL lands vertically, and the QRTL altitudes.
- **Smart return** (Copter, Rover) — how many points SmartRTL keeps to retrace its path (_0_ disables it).

## Landing

- **Landing** (Copter) — the descent speed, the altitude the final descent starts from, the final descent speed, and whether the pilot can reposition while landing.
- **Landing** (Plane) — the landing type, the flare and pre-flare settings, and whether raising the throttle aborts a landing.
- **VTOL landing** (QuadPlane) — the final descent altitude and speed.
