# Fly View Toolbar

## Views

The "Q" icon on the left of the toolbar allows you to select between additional top level views:

- **[Plan Flight](../plan_view/plan_view.md):** Used to create missions, geo-fences and rally points
- **Analyze Tools:** A set of tools for things like log download, geo-tagging images, or viewing telemetry.
- **Vehicle Configuration:** The various options for the initial configuration of a new vehicle.
- **Application Settings:** Settings for the QGroundControl application itself.

When a newer stable version of QGroundControl is available, a blue update badge is shown at the top right of the "Q" icon, and the views dropdown shows an **Update** button which opens the download page. A message about the new version is shown once per new version. The check only runs in stable builds.

## Toolbar Indicators

Next are multiple toolbar indicators for vehicle status. The dropdowns for each toolbar indicator provide additional detail on status. You can also expand the indicators to show additional application and vehicle settings associated with the indicator. Press the ">" button to expand.

### Flight Status <img src="../../../assets/fly/toolbar/main_status_indicator.png" alt="Flight Status indicator" style="height: 1.15em; vertical-align: text-bottom;" />

The Flight Status indicator shows an icon for the type of the connected vehicle. The color behind it shows whether the vehicle is ready to fly or not. Click the icon to open the dropdown, which shows the status as text at the top. The vehicle can be in one of the following states:

- **Ready** (_green background_) - Vehicle is ready to fly
- **Ready** (_yellow background_) - Vehicle is ready to fly in the current flight mode. But there are warnings which may cause problems.
- **Not Ready** (_red background_) - Vehicle reports that it would not arm, an enforced [Pre-Flight Checklist](fly_tools.md#preflight_checklist) is incomplete, or, for vehicles which report neither, a sensor is unhealthy or vehicle setup is incomplete.
- **Not Ready** (_yellow background_) - QGroundControl is still syncing with the vehicle after connecting, waiting for the vehicle's first health and arming check report, or the vehicle's health report does not cover the current flight mode.
- **Armed** - Vehicle is armed and ready to Takeoff. An **Armed** badge is shown on the icon while the vehicle is on the ground.
- **Flying** - Vehicle is in the air and flying.
- **Landing** - Vehicle is in the process of landing.
- **Comms Lost** (_red background_) - QGroundControl has lost communication with the vehicle. This status is also shown as text next to the icon.

While armed, flying or landing the background is green, yellow if there are warnings or the vehicle's readiness is not known, or red if the vehicle reports a problem that would prevent arming.

When no vehicle is connected, the indicator shows **Disconnected - Click to manually connect** instead of an icon.

When the vehicle reports that it would not accept them, **Arm**, **Takeoff** and **Start Mission** are shown disabled. Takeoff and Start Mission are checked against the flight mode they use, so they can be disabled while the vehicle is ready to arm in its current mode.

The Flight Status indicator dropdown fills the window and also gives you access to:

- **Arm** - Arming a vehicle starts the motors in preparation for takeoff. You will only be able to arm the vehicle if it is safe and ready to fly. Generally you do not need to manually arm the vehicle. You can simply takeoff or start a mission and the vehicle will arm itself.
- **Disarm** - Disarming a vehicle stops the motors. For aircraft it is only available when the vehicle is on the ground. Generally you do not need to explicitly disarm as vehicles will disarm automatically after landing, or shortly after arming if you do not take off.
- **Emergency Stop** - Replaces **Disarm** while an aircraft is flying. It is a red button which you must press and hold to confirm. It stops the motors while in the air. For emergency use only, your vehicle will crash! Ground vehicles and submarines keep the normal **Disarm** button.
- **Force Arm** - Arms the vehicle while bypassing pre-arm checks. Only shown when **Allow Force Arm** is enabled in [Fly View Settings](../settings_view/fly_view.md).
- **Reboot Vehicle** - Shown when the vehicle needs a reboot (see [Vehicle Reboot Required](#vehicle-reboot-required)).
- **Firmware update available** - Shown when the vehicle is not running the latest stable firmware (see [Firmware Update Available](#firmware-update-available)).
- **Vehicle Messages** - The messages sent by the vehicle. Unread messages are shown in bold. Use **Mark as Read** to mark them all as read, or **Clear** to delete them.

In the cases of warnings or not ready state you can click the indicator to display the dropdown which will show the reason(s) why. The toggle on the right expands each error with additional information and possible solutions.

Once each issue is resolved it will disappear from the UI. When all issues blocking arming have been removed you should now be ready to fly.

#### Acknowledging Warnings

With PX4 health and arming checks, press **Acknowledge All Warnings** on the **Overall Status** tab once you have reviewed the warnings, for example high wind or magnetic interference. Acknowledged warnings stay in the list, dimmed and marked **Acknowledged**, but no longer count toward the **Warning** status label or the yellow **Ready** background, so a new warning still gets your attention.

An acknowledgement is kept while the warning persists, even if values in its message (such as the wind speed) change or you switch flight modes. It is cleared if the warning becomes an error or is resolved, so the warning shows again if it comes back. Errors cannot be acknowledged, and acknowledging never affects whether the vehicle can arm. Acknowledgements are not kept after the vehicle disconnects.

### Flight Mode <img src="../../../assets/fly/toolbar/flight_modes_indicator.png" alt="Flight Mode indicator" style="height: 1.15em; vertical-align: text-bottom;" />

The Flight Mode indicator shows you the current flight mode. The dropdown allows you to switch between flight modes. The expanded page allows you to:

- Configure vehicle land settings
- Set global geo-fence settings
- Add/Remove flight modes from the displayed list

### Flight Status Badges

![Flight Status badges](../../../assets/fly/toolbar/main_status_indicator_badges.png)

Small badges can appear along the top of the Flight Status indicator: a blue update icon when newer stable vehicle firmware is available, an **Armed** badge while the vehicle is armed on the ground, an orange **Reboot** badge when the vehicle needs a reboot, and a status label showing the most severe issue across the dropdown tabs. Click the indicator to open the dropdown and act on them.

While QGroundControl is still loading the vehicle's parameters, plan and other information after connecting, a **Vehicle Sync** badge (_yellow_) replaces all of the other badges. Progress is shown as a line along the bottom of the toolbar. **Arm**, **Takeoff** and **Start Mission** are disabled until the sync completes, and joystick **Arm** and **Toggle Arm** buttons will not arm the vehicle. **Force Arm** is not locked out by the sync.

The status label shows the worst of:

- **Error** (_red_) - Unread critical vehicle messages, or health and arming check errors.
- **Warning** (_orange_) - Unread warning or notice messages, health and arming check warnings, or an incomplete [Pre-Flight Checklist](fly_tools.md#preflight_checklist) while the vehicle is disarmed. When the incomplete checklist is the only warning, the label reads **Pre-Flight** instead. Otherwise a separate **Pre-Flight** label is shown beside the **Warning** or **Error** label.
- **Info** (_blue_) - Other unread vehicle messages.

#### Vehicle Messages

Opening the dropdown does not mark messages as read. Press **Mark as Read** in the message list to clear their contribution to the status label while keeping the messages, or use **Clear** to delete the messages. Health and arming check errors and an incomplete checklist keep the label shown until they are resolved. Health and arming check warnings keep it shown until they are resolved or [acknowledged](#acknowledging-warnings).

In the dropdown message list, unread messages are shown in bold and read messages in normal weight. Critical messages are shown in red and warnings and notices in orange. New messages are always unread, even after earlier ones were marked as read.

Critical messages are also shown in a **Vehicle Alert** popup below the toolbar. Up to 5 messages are shown at once, fewer if the window is too short to fit them. If more arrive the popup title changes to **Vehicle Alert - Click to see more**, clicking it opens the Flight Status dropdown. The popup closes automatically after 10 seconds, or when you click it.

#### Vehicle Reboot Required

Some parameter changes and sensor calibrations only take effect after the vehicle reboots. When you make such a change an orange **Reboot** badge is shown next to the status label, and stays there until the vehicle is rebooted. You can make several changes and reboot once at the end.

When a parameter change needs a reboot, a message also reminds you that the change will not take effect until the vehicle is rebooted. The message is not repeated for further changes made within 2 minutes.

To reboot, open the Flight Status dropdown and press and hold **Reboot Vehicle**. The vehicle can only be rebooted while disarmed. If it is armed, the button is replaced by a reminder to disarm first.

#### Firmware Update Available

When the vehicle connects, QGroundControl checks whether it is running the latest stable firmware release. The check only applies to official (non-development) firmware. If a newer stable release is available a blue update icon is shown at the top of the Flight Status indicator, and the dropdown shows the current and latest stable versions.

A message about the out of date firmware is shown once for each new stable release. Press **Acknowledge and Hide** in the dropdown to hide the update icon. It stays hidden, across reconnects and restarts, until a newer stable release is available. The dropdown still shows the version information.

To update the firmware use [Vehicle Configuration > Firmware](../setup_view/firmware.md).

If the vehicle runs firmware older than the [minimum supported version](../getting_started/supported_firmware.md), a separate warning is shown each time it connects.

### GPS <img src="../../../assets/fly/toolbar/gps_indicator.png" alt="GPS indicator" style="height: 1.15em; vertical-align: text-bottom;" />

The GPS indicator shows satellite and GNSS status in the toolbar, and the dropdown provides additional GPS details.

While the vehicle reports GPS, the indicator shows its satellite count and HDOP. Otherwise it shows the connected [GNSS receiver](../settings_view/gnss_receiver.md): the satellites it uses and its fix, or the state of a configured base station.
The vertical label shows _RTK_ for a fixed RTK solution and _Float_ for a float solution, even if corrections reach the vehicle independently of QGC.
With corrections enabled, other vehicle fixes show _GNSS_ in orange. The label also turns orange while waiting for corrections or when the active vehicle's high-latency primary link prevents forwarding.
Without vehicle GPS telemetry, _RTK_ indicates a configured correction source and _GNSS_ indicates a connected receiver without corrections.
If the main receiver is disconnected, the indicator can show the [position receiver](../settings_view/gnss_receiver.md#position_receiver)'s satellites and fix.
When both ground receivers are connected, the main receiver takes priority.
Either ground receiver can turn the label orange by reporting jamming, spoofing, or an antenna fault.

When the vehicle reports GPS resilience telemetry (authentication, spoofing, or jamming state), icons next to the indicator show the worse of the vehicle's GPS receivers, and the dropdown lists the state of each receiver that reports it.

The dropdown also shows the status of each enabled ground receiver, the selected correction stream, the NTRIP connection with a **Connect** button once a caster is configured, and the ground station position.
The correction stream lists RTCM message types, counts, rates, observed constellations, and the distance to the base station when known. Open [RTK Corrections](../settings_view/ntrip_rtk.md) for the base coordinates.
Expand the dropdown for the [GNSS Receiver](../settings_view/gnss_receiver.md#receiver) settings.

### Video

The Video indicator appears while a video source is set up, whether its video plays or not. It shows the frame rate and the stream's bitrate (a USB camera's resolution), and turns orange while a stream loses packets, drops frames or falls well below the camera's frame rate. While no video plays it shows why instead: **Waiting**, **Reconnecting**, **Stopped** or **Disabled while disarmed**. The dropdown shows the [video statistics](video.md#video-statistics) of the video stream and of a thermal stream, or of the USB camera, and of the streams in [tiles](video.md#video-tiles). The expanded page changes the video settings that apply to a running stream, restarts the video, and opens the video settings.

### Battery <img src="../../../assets/fly/toolbar/battery_indicator.png" alt="Battery indicator" style="height: 1.15em; vertical-align: text-bottom;" />

The Battery indicator shows you a configurable colored battery icon for remaining charge. It can also be configured to show percent remaining, voltage or both. The expanded page allows you to:

- Set what value(s) you want displayed in the battery icon
- Configure the icon coloring
- Set up the low battery failsafe

### Remote ID <img src="../../../assets/fly/toolbar/remote_id_indicator.png" alt="Remote ID indicator" style="height: 1.15em; vertical-align: text-bottom;" />

The Remote ID indicator appears when Remote ID is available on the active vehicle. Its color indicates overall Remote ID health, and the dropdown shows Remote ID status details.
If **Operator Location** is red, the reason is shown below the flags. Select the flag to open its settings.

To declare an emergency for the active vehicle, press and hold **EMERGENCY** in the dropdown for about a second.
Remote ID then broadcasts the **Emergency Text** from the [Remote ID settings](../settings_view/remote_id.md#self-id). To cancel it, press and hold **Clear Emergency** for 3 seconds.

### ESC <img src="../../../assets/fly/toolbar/esc_indicator.png" alt="ESC indicator" style="height: 1.15em; vertical-align: text-bottom;" />

The ESC indicator appears when ESC telemetry is available from the vehicle. It shows overall ESC health and online motor count, and opens a detailed ESC status page.

### Joystick <img src="../../../assets/fly/toolbar/joystick_indicator.png" alt="Joystick indicator" style="height: 1.15em; vertical-align: text-bottom;" />

The Joystick indicator appears when a joystick/gamepad is detected. The dropdown shows device status and connection details.

### Telemetry RSSI <img src="../../../assets/fly/toolbar/telemetry_rssi_indicator.png" alt="Telemetry RSSI indicator" style="height: 1.15em; vertical-align: text-bottom;" />

The Telemetry RSSI indicator appears when telemetry signal information is available. It provides local/remote RSSI and additional radio link quality details.

### RC RSSI <img src="../../../assets/fly/toolbar/rc_rssi_indicator.png" alt="RC RSSI indicator" style="height: 1.15em; vertical-align: text-bottom;" />

The RC RSSI indicator appears when RC signal information is available. It shows current RC link strength and opens a page with RC RSSI details.

### Gimbal <img src="../../../assets/fly/toolbar/gimbal_indicator.png" alt="Gimbal indicator" style="height: 1.15em; vertical-align: text-bottom;" />

The Gimbal indicator appears in the toolbar when the vehicle supports the [MAVLink Gimbal Protocol v2](https://mavlink.io/en/services/gimbal_v2.html). It displays the current gimbal status and provides controls for gimbal operation.

#### Gimbal Status Display

The toolbar indicator shows:

- **Pitch angle** - Current pitch position in degrees
- **Yaw value** - Either local yaw (relative to vehicle heading) or azimuth (absolute earth frame), depending on settings
- **Yaw Lock status** - Visual indicator showing whether yaw lock is enabled or disabled
  - **Yaw Lock (Locked icon)** - Gimbal yaw is locked to earth frame (maintains absolute heading)
  - **Yaw Follow (Follow icon)** - Gimbal yaw follows vehicle body frame (rotates with vehicle)

#### Gimbal Controls

Clicking the gimbal indicator opens a dropdown panel with the following controls:

##### Quick controls

- **Center** - Points the gimbal forward (0° pitch, 0° yaw relative to vehicle)
- **Tilt 90** - Points the gimbal straight down (-90° pitch)
- **Point Home** - Points the gimbal towards the home position
- **Retract** - Sets gimbal to retracted position. This is not supported by all gimbals.
- **Yaw Lock/Unlock** - More info below
- **Gimbal Control Acquisition** - More info below

##### Yaw Lock Mode Toggle

Toggle between two yaw control modes:

- **Yaw Lock** - Gimbal maintains a fixed heading relative to earth/north. When the vehicle rotates, the gimbal counter-rotates to maintain its absolute heading.
- **Yaw Follow** - Gimbal yaw is relative to the vehicle body. When the vehicle rotates, the gimbal rotates with it.

##### Gimbal Control Acquisition

If the option "Show Acquire/Release control button" is set, a new **Acquire/Release Control** button will appear

- Click to request control from the current operator, or to release control if we have it.
- Control is typically needed before sending gimbal commands. If not in control, **it will be requested automatically** when sending other commands.

#### Yaw Lock Behavior with Center and Tilt 90 Commands

By default, the Center and Tilt 90 buttons preserve the current yaw lock status:

- In Yaw Follow mode, both commands are sent relative to the vehicle and the gimbal stays in Yaw Follow mode.
- In Yaw Lock mode, the gimbal stays in Yaw Lock mode. Center points the gimbal at the current vehicle heading and holds that earth heading, and Tilt 90 points the gimbal straight down while keeping its current earth heading.

**Example**: If you're in Yaw Lock mode and press "Center", the gimbal points forward and then keeps that absolute earth heading when the vehicle rotates, instead of switching to Yaw Follow mode.

To make these commands always switch the gimbal to Yaw Follow mode, turn off the setting "Preserve yaw lock status on tilt 90 and center commands, don't force yaw follow".

### VTOL Transitions <img src="../../../assets/fly/toolbar/vtol_indicator.png" alt="VTOL indicator" style="height: 1.15em; vertical-align: text-bottom;" />

For VTOL vehicles, a VTOL transition status indicator is shown when applicable. It indicates the current VTOL mode/state and provides transition-related status information.

### MAVLink Signing

The MAVLink Signing indicator appears when signing keys have been configured (see [MAVLink 2 Signing](../settings_view/telemetry.md#signing)).
It shows a lock icon that indicates whether MAVLink 2 message signing is active on the current vehicle connection:

- **Locked (green):** Signing is active — the vehicle's incoming packets matched a stored key, or a key was manually enabled.
- **Unlocked:** Signing is not active on the current connection.

The dropdown shows the signing status, the name of the active key (if any), and the number of saved keys.
Expanding the indicator provides full key management: you can enable a key on the vehicle, disable the active key, delete unused keys, or add new keys.

### Multi-Vehicle Selector <img src="../../../assets/fly/toolbar/multi_vehicle_indicator.png" alt="Multi-Vehicle indicator" style="height: 1.15em; vertical-align: text-bottom;" />

The Multi-Vehicle selector appears when more than one vehicle is connected. It allows you to quickly switch the active vehicle from the toolbar.

### APM Support Forwarding <img src="../../../assets/fly/toolbar/apm_support_indicator.png" alt="APM Support Forwarding indicator" style="height: 1.15em; vertical-align: text-bottom;" />

On ArduPilot, an APM Support Forwarding indicator appears when MAVLink traffic forwarding to a support server is enabled.
