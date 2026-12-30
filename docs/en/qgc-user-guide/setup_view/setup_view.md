# Vehicle Configuration

::: tip Having trouble?
If QGC won't connect to your vehicle, see [Connection Problems](../troubleshooting/vehicle_connection.md). If parameters fail to load, see [Parameter Download Failures](../troubleshooting/parameter_download.md).
:::

The Vehicle Configuration view is used to configure a new vehicle prior to first flight and/or tune a configured vehicle.

## Search

Use the **search bar** at the top of the configuration sidebar to find any setting by name. As you type, matching settings are shown across all pages — click a result to jump directly to that setting.

## Configuration Pages

To the left of the screen are the available configuration pages, grouped into sections such as Hardware, Safety and System. A page is marked with a red icon if there are still settings needed to be adjusted/specified. You should not fly if any of these are red.

On narrow screens this list is hidden to leave more room for the page. Use the menu button in the toolbar to open it.

::: info
The set of pages shown and the contents of each page may differ based on whether the vehicle is running PX4, ArduPilot or Betaflight firmware.
:::

**Overview**
<br>An overview of all the important configuration options for your vehicle. Overview blocks show a red indicator when settings are not fully configured.

**PX4-specific pages:** [Actuators / Motors](px4/actuators.md), [Airframe](airframe_px4.md), [Battery](px4/battery.md), [Collision](px4/collision.md), [ESC](px4/esc.md), [Failsafes](px4/failsafes.md), [Flight Modes](flight_modes_px4.md), [PID Tuning](tuning_px4.md), [Ports](px4/ports.md), [Radio](radio.md), [Return & Land](px4/return_land.md), [Sensors](sensors_px4.md)

**ArduPilot-specific pages:** [Battery](ardupilot/battery.md), [Collision](ardupilot/collision.md), [ESC](ardupilot/esc.md), [Failsafes](ardupilot/failsafes.md), [Flight Behavior](ardupilot/flight_behavior.md), [Flight Modes](flight_modes_ardupilot.md), [Frame](airframe_ardupilot.md), [Gimbal](camera.md), [Logging](logging_ardupilot.md), [Motors](motors.md), [Ports](ardupilot/ports.md), [Radio](radio.md), [Remote Support](ardupilot/remote_support.md), [Return & Land](ardupilot/return_land.md), [Scripting](ardupilot/scripting.md), [Sensors](sensors_ardupilot.md), [Servo Outputs](ardupilot/servo_outputs.md), [Tuning](tuning_ardupilot.md), [Vehicle-Specific](ardupilot/vehicle_specific.md)

**Betaflight-specific pages:** [Safety](betaflight/safety.md)

**Shared pages:**

**[Joystick](joystick.md)**
<br>Configure a joystick or gamepad for vehicle control.

**[Firmware](firmware.md)**
<br>Flash new firmware onto the flight controller.

**[Parameters](parameters.md)**
<br>View and modify all parameters associated with your vehicle.
