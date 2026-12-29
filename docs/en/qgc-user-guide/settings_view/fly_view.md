# Fly View Settings

Settings that control the behavior and appearance of the [Fly View](../fly_view/fly_view.md).

## General

- **Use preflight checklist** — enable the pre-flight checklist tab in the main status dropdown
- **Enforce checklist** — prevent arming until all checklist items are complete
- **Enable multi-vehicle panel** — show the multi-vehicle list when more than one vehicle is connected
- **Keep Map Centered On Vehicle** — prevent the map from drifting away from the vehicle position
- **Show RTK base station on map** marks the [selected correction stream's base station](ntrip_rtk.md#corrections-status) with **B** for a physical base or **V** for a virtual reference station. This is off by default to keep the base location private.
- **Show Telemetry Log Replay Status Bar** — display the replay control bar when playing back telemetry logs
- **Show simple camera controls (DIGICAM_CONTROL)** — show basic camera trigger controls for autopilot-connected cameras
- **Update return to home position based on device location** — send the GCS position as the vehicle's home/RTL point. Home keeps its altitude if the [ground station position](gnss_receiver.md#gcs_position) has no altitude above mean sea level.
- **Enable automatic mission start/resume popups** — show mission start and resume prompts automatically
- **Allow Force Arm** — show a **Force Arm** button in the [Flight Status](../fly_view/fly_view_toolbar.md#flight-status) dropdown. Force arming bypasses pre-arm checks, use with caution.

## Guided Commands

- **Minimum Altitude** — lowest altitude allowed for guided mode commands (default: 2 m)
- **Maximum Altitude** — highest altitude allowed for guided mode commands (default: 121.92 m / 400 ft)
- **Go To Location Max Distance** — maximum distance for Go To commands (default: 1000 m)
- **Loiter Radius in Forward Flight Guided Mode** — loiter radius for fixed-wing guided mode (default: 80 m)
- **Require Confirmation for Go To Location in Guided Mode** — require confirmation before executing Go To

## 3D Buildings

- **Path to the OSM file** — local `.osm` file with the [buildings](../fly_view/geoview.md#buildings) to show on the map in 3D
- **Average Height for each level of the buildings** — used for buildings that give a number of levels and no height (default: 3 m, range: 0.5–20 m)

## MAVLink Actions

- **Fly View Actions file** — JSON file defining custom MAVLink actions available in the Fly View
- **Joystick Actions file** — JSON file defining custom MAVLink actions triggered by joystick buttons

## Virtual Joystick

- **Virtual joystick** — enable on-screen virtual thumbsticks for vehicle control
- **Auto-center throttle** — return throttle to center when released
- **Left-handed mode** — swap the throttle and direction sticks

## Instrument Panel

- **Show additional heading indicators on Compass** — display extra heading markers
- **Lock Compass Nose-Up** — keep the compass oriented nose-up instead of rotating with heading
- **Instrument panel style** — choose between Integrated, Horizontal, or Large Vertical layouts
