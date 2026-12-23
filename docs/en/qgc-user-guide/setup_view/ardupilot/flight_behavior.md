# Flight Behavior (ArduPilot)

The Flight Behavior page configures how a Copter or Sub responds to the pilot and how fast it flies missions.
The page only shows settings the connected vehicle has.
Changes are written to the vehicle immediately and can be made in flight.

ArduPilot 4.7 renamed most of these Copter settings and changed their units, for example `WPNAV_SPEED` in cm/s became `WP_SPD` in m/s.
The page shows whichever name the vehicle has.

## Manual Flight

- **Lean angle** — the maximum lean angle, and the lean angle in Loiter.
- **Climb and descent** — the maximum climb and descent speeds and the vertical acceleration in the altitude-holding modes, the takeoff altitude, and the throttle stick behavior.
- **Yaw** — the maximum yaw rate and expo.
- **Loiter** — the maximum speed, acceleration and braking in Loiter.

## Missions

- **Waypoint navigation** — the default horizontal, climb and descent speeds, acceleration, arrival radius and yaw behavior in Auto and Guided.
