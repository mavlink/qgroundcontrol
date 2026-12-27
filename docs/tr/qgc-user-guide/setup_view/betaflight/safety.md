# Safety (Betaflight)

The Safety page sets what the vehicle does when it loses the ground station or the radio link, and how the autopilot lands.
Each group only appears when the connected vehicle's firmware has those settings.
Changes take effect immediately and are saved to the vehicle; changes made while armed are saved when the vehicle disarms.
The **Active** filter shows settings enabled by the current action values.
Colored dots distinguish warning, return, and land actions.

## Ground Station Loss

- **Action**: what the vehicle does when it stops receiving ground station heartbeats. _OFF_ turns the ground station failsafe off, leaving link loss to the receiver failsafe. _AUTO-LAND_ lands where the vehicle is. _GPS-RESCUE_ flies home.
- **Timeout**: how long the vehicle waits without a heartbeat before the action starts.

## Autopilot

- **Link loss**: what the vehicle does when the radio link is lost while it flies a mission. _DISABLE_ uses the ground station loss action, or the standard Betaflight failsafe when that action is _OFF_. _CONTINUE_ finishes the mission. _LAND_ lands where the vehicle is.
- **Landing altitude**: the altitude at which the vehicle starts its final landing.
- **Landing descent rate**: how fast the vehicle descends when landing.
- **Maximum distance from home**: how far the vehicle may fly from home while it flies a mission. It is not checked in any other flight mode, including Guided. _0_ turns the geofence off.
- **Geofence action**: what the vehicle does when it reaches the maximum distance from home: _LAND_ or _RTH_ (return to home).

The [Overview](../summary.md) page shows the ground station loss action, the link loss action, and the geofence status and action.
