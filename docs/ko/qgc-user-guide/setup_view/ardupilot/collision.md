# Collision (ArduPilot)

The Collision page configures obstacle avoidance, the proximity sensor that finds obstacles, path planning around them, and avoidance of ADS-B traffic.
It is shown when the vehicle has avoidance or ADS-B avoidance settings.

The page only shows settings the connected vehicle has, and only those that apply to its type.
The choices, units and limits of each setting come from the vehicle's parameter metadata.
Changes are written to the vehicle immediately and can be made in flight.

## Obstacles

- **Avoidance** (Copter, Rover, Sub) — what to avoid (the fence, proximity sensor obstacles or beacon fence), whether to stop or slide along obstacles, the margin, and how fast the vehicle may back away.
  ArduPilot 4.7 renamed `AVOID_ANGLE_MAX` (centidegrees) to `AVOID_ANG_MAX` (degrees); the page shows whichever the vehicle has.
- **Proximity sensor** (Copter, Rover, Sub) — the 360 degree sensor type, orientation, yaw correction and range.
- **Path planning** (Copter, Rover) — the planner that finds a path around obstacles and fences in Auto, Guided and RTL.

## Traffic

- **Traffic avoidance** — the warning and avoidance actions for aircraft reported by an ADS-B receiver.

Select **Enabled** to hide the features that are turned off.
Geofence breach actions are on the [Failsafes](failsafes.md) page.
