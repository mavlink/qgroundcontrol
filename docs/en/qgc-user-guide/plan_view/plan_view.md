# Plan View

::: tip Having trouble?
If missions fail to upload or download, see [Plan Upload/Download Failures](../troubleshooting/plan_upload_download.md). For mission resume issues, see [Resume Mission Failures](../troubleshooting/resume_mission.md).
:::

The _Plan View_ is used to plan _autonomous missions_ for your vehicle, and upload them to the vehicle. Once the mission is [planned](#plan_mission) and sent to the vehicle, you switch to the [Fly View](../fly_view/fly_view.md) to fly the mission.

It is also used to configure the [GeoFence](plan_geofence.md) and [Rally Points](plan_rally_points.md) if these are supported by the firmware.

## UI Overview {#ui_overview}

The main elements of the UI are:

- **Map:** Displays the numbered indicators for the current mission, including the [Planned Home](#planned_home).
  Click on the indicators to select them (for editing) or drag them around to reposition them.
  Flight path lines and direction arrows show the planned route between waypoints.
- **Plan Toolbar:** Located at the top of the view with buttons for **Open**, **Save**, **Upload**, and **Clear**.
  A hamburger menu (☰) provides additional options such as _Save as KML_ and _Download_ (load plan from vehicle).
  The **Save** and **Upload** buttons are highlighted when there are unsaved or un-uploaded changes.
- **[Plan Tools](#plan_tools):** A vertical tool strip on the left side of the map used to add mission items (Takeoff, Waypoint, Pattern, ROI, Return/Land) and toggle the stats panel.
- **[Plan Editor Panel](#plan_editor_panel):** A tabbed panel on the right side with **Plan**, **Mission**, **Fence**, and **Rally** tabs containing the plan settings and the mission item, GeoFence, and rally point editors.
  The selected tab also sets what is edited on the map.
- **Mission Stats / Terrain Panel:** A panel at the bottom of the map that can toggle between a chart of the mission's clearance to the terrain and mission statistics (selected waypoint info, total distance, max telemetry distance, estimated flight time, and battery info).

## Planning a Mission {#plan_mission}

At a very high level, the steps to create a mission are:

1. Change to _Plan View_.
2. Add waypoints or commands to the mission and edit as needed.
3. Upload the mission to the vehicle.
4. Change to _Fly View_ and fly the mission.

The following sections explain some of the details in the view.

## Planned Home Position {#planned_home}

The _Planned Home_ shown in _Plan View_ is used to set the approximate start point when planning a mission (i.e. when a vehicle may not even be connected to QGC).
It is used by QGC to estimate mission times and to draw waypoint lines.

Set the planned home position by clicking in the map while the **Plan** tab of the [Plan Editor Panel](#plan_editor_panel) is selected.
You should move/drag the planned home position to roughly the location where you plan to takeoff.
The altitude for the planned home position is determined automatically from terrain data.

:::tip
The Fly View displays the _actual_ home position set by the vehicle firmware when it arms (this is where the vehicle will return in Return/RTL mode).
:::

## Plan Tools {#plan_tools}

The plan tools are a vertical tool strip on the left side of the map, used for adding mission items. The tools are only visible while the **Mission** tab of the [Plan Editor Panel](#plan_editor_panel) is selected. The main tools (top to bottom) are described below.

### Takeoff

Inserts a takeoff command into the mission. This tool is available for all vehicle types except rovers.

For PX4 VTOL vehicles, choose **VTOL takeoff** to climb and transition to fixed-wing flight, or
**Multicopter takeoff** to remain in multicopter mode. The VTOL takeoff remains the default choice.

### Pattern

The [Pattern](pattern.md) tool simplifies the creation of missions for flying complex geometries, including [surveys](../plan_view/pattern_survey.md) and [structure scans](../plan_view/pattern_structure_scan_v2.md).
If multiple pattern types are available for the vehicle, clicking the button opens a dropdown to select from Survey, Corridor Scan, Structure Scan, and landing patterns.

### Waypoint

Click the **Waypoint** tool to toggle waypoint-on-click mode. While active, clicking on the map will add a new mission waypoint at the clicked location.
The tool stays active until you click it again to deactivate.
Once you have added a waypoint, you can select it and drag it around to reposition it.

### ROI

Toggles Region of Interest mode. When active, clicking on the map sets an ROI location.
This tool is only visible if the vehicle firmware supports ROI mode.

### Return / Land

Adds a return or land command to the mission. The label varies by vehicle type:

- **Multicopters:** _Return_
- **Fixed-wing:** _Land_ (or _Alt Land_ if a land item already exists in the mission)

### Stats

Toggles the [Mission Stats / Terrain panel](#stats_terrain) at the bottom of the map. Only visible when that panel is currently hidden.
The button shows a warning sign when the mission hits the terrain or gets closer to it than the minimum clearance.

## File Operations {#file}

File operations are located in the **Plan Toolbar** at the top of the view:

- **Open** — Load a plan from a file.
- **Save** — Save the current plan to a file. Highlighted when there are unsaved changes.
- **Upload** — Upload the plan to the vehicle. Highlighted when the plan has un-uploaded changes.
- **Clear** — Remove all mission items, geofence, and rally points. If connected to a vehicle, also clears them from the vehicle.
- **Hamburger menu** (☰) — Additional options:
  - _Save as..._ — Save the plan to a new file.
  - _Save as KML_ — Export the plan as a KML file.
  - _Download_ — Download the current plan from the vehicle (only available when connected).

When a vehicle connects, its plan is loaded automatically only if the editor is empty, has no unsaved changes, and has no manually placed home position.
Edits made while the initial download is in progress are kept, including a home position placed before any mission items are added.
Otherwise the current plan and its firmware and vehicle type are kept, including when the vehicle changes or disconnects. Use _Download_ to replace it with the vehicle's plan.

::: info
Before you fly a mission you must upload it to the vehicle.
:::

## Plan Editor Panel {#plan_editor_panel}

The Plan Editor Panel is a tabbed panel on the right side of the view.
The tabs are on its left edge: **Plan**, **Mission**, **Fence**, and **Rally**.
On short screens the tab names are replaced by icons.
The panel can be closed or opened using the toggle button at the bottom of its left edge.

The selected tab is also the active map editing layer: the map elements of the selected tab can be edited, and the others are dimmed.

- A new or empty plan opens on the **Plan** tab. A plan which has items opens on the **Mission** tab.
- The **Mission**, **Fence**, and **Rally** tabs are disabled until the [planned home position](#planned_home) is set.
- A warning dot is shown on the **Mission** tab while the mission has incomplete items.

The **Mission**, **Fence**, and **Rally** tabs show a list with an inspector for the selected entry below it.
You can drag the divider between them to resize the list.
On short screens the list and the inspector take turns filling the tab: selecting an entry opens its inspector, which has **Back**, **Previous**, and **Next** buttons.

### Plan Tab {#plan_info}

The Plan tab contains the plan-level settings.
While this tab is selected, clicking in the map sets the planned home position.

The **Plan** group shows:

- **File** — The name of the currently loaded plan file (`<Untitled>` if the plan has not been saved yet).
- **Firmware** and **Vehicle** — Firmware and vehicle type selectors. An empty editor uses the connected vehicle's type; a kept plan retains its existing type. When planning offline, set these before adding mission items, a GeoFence, or rally points so that the correct options are available.
- **Home** — Whether the planned home position is set, and its altitude (AMSL), which is determined automatically from terrain data. If terrain data is not available you can enter the altitude. This is only the _planned_ home position for estimating mission times and drawing waypoint lines — the actual home position is set by the vehicle when it arms.

#### Start from a Template

For an empty plan, the **Start from a template** group offers buttons which create a plan for you, such as a survey.
The buttons are enabled once the planned home position is set.
Choose **No Template** to add the mission items yourself.

#### Defaults {#defaults}

The **Defaults** group sets plan-wide values that apply to new mission items:

- **Alt Frame** — Select the altitude reference frame for waypoints.
- **Altitude** — The default altitude for the first mission item added (subsequent items take their initial altitude from the previous item). Changing this value when items already exist will prompt to update all items to the new altitude.
- **Flight Speed** — Set a flight speed that differs from the default mission speed.
- **Expected Vehicle Speeds** — Cruise speed (fixed-wing) and/or hover, ascent, and descent speeds (multi-rotor/VTOL), used for estimating mission time. They do not affect the flight speed for the mission.

#### Transform {#transform}

The **Transform mission...** button in the **Tools** group opens a dialog with tools to adjust the entire mission after it has been created:

- **Offset Mission** — Shift the mission by a specified distance in the East, North, and Up directions. Optionally include takeoff and/or landing items in the offset.
- **Reposition Mission** — Move the mission to a new location specified by geographic coordinates (Lat/Lon), UTM, MGRS, or the current vehicle position.
- **Rotate Mission** — Rotate the mission clockwise by a specified number of degrees. Optionally include takeoff and/or landing items in the rotation.

### Mission Tab {#mission_items}

The Mission tab lists all mission items (waypoints, commands, patterns, etc.) in order.
The [Plan Tools](#plan_tools) are shown while this tab is selected.

The line at the top of the tab shows the mission distance, the estimated flight time, and the number of incomplete items.
The **Alt** button next to it shows the default altitude for new items; click it to open the [Defaults](#defaults) on the Plan tab.

Each row of the list shows the item's sequence number, its command, and its altitude if it has one.

- Click a row, or the item on the map, to select the item and show its editor in the inspector.
- Click **Change...** in the inspector to change the item type. A dialog shows "Basic Commands" by default; use the **Category** dropdown to see all available commands.
- The inspector's **hamburger menu** (☰) has options such as _Show all values_, _Move to vehicle position_, _Move to previous item position_, and _Edit position_.
- The **delete button** (trash icon) removes the item.
- Items that are incomplete or missing required values show a **?** instead of their sequence number and are marked _Incomplete_.

::: info
The list of available commands depends on firmware and vehicle type.
Examples include: Waypoint, Start image capture, Jump to item (to repeat mission), and other commands.
:::

#### Initial Camera Settings

The first row of the list (**H**) is the planned home position.
Selecting it allows you to set camera options before any mission items take place.
This includes camera actions (take photos by time/distance, start/stop video recording) and gimbal control.

### Fence Tab {#geofence}

The Fence tab allows you to define [GeoFence](plan_geofence.md) boundaries:

- **+ Polygon** and **+ Circle** add a polygon or circular fence to the map and to the list.
- Select a fence in the list to edit it on the map and in the inspector, where it can be switched between _Include_ and _Exclude_, given a radius (circular fences), or deleted.
- **Breach Return Point:** ArduPilot planes can use an optional point after a fence breach when `FENCE_ACTION` is Guided. The vehicle flies to it at the altitude of `FENCE_RET_ALT`.

### Rally Tab {#rally_points}

The Rally tab displays and manages [Rally Points](plan_rally_points.md).
While this tab is selected, clicking in the map adds a rally point.
When a rally point is selected, its position and altitude fields are shown in the inspector for editing.

## Mission Stats / Terrain Panel {#stats_terrain}

A panel at the bottom of the map provides two toggleable views:

- **Terrain** — Shows how close the mission gets to the ground, and where. See [Terrain Clearance](#terrain_clearance).
- **Mission Statistics** — Displays details for the selected waypoint (altitude difference, azimuth, distance to previous waypoint, cumulative distance and elapsed time from the start of the mission, gradient, heading) and for the total mission (distance, max telemetry distance, estimated flight time). For fixed wing and VTOL the total also shows the steepest descent and climb between waypoints in forward flight. It leaves out legs to items where the vehicle lands vertically or changes altitude only by circling, the first leg after an ArduPilot fixed wing takeoff, and the legs inside patterns such as surveys and landings. ArduPilot changes altitude on the way to a loiter, so those legs count. It shows `-.-` while the altitude of a waypoint is unknown because its terrain height is not available, and for missions with a **Change Altitude** command in forward flight. The number of batteries required is also shown in custom builds that provide battery data for the vehicle.

Toggle buttons on the left side of the panel let you switch between the terrain and mission statistics views, or collapse the panel entirely.

### Terrain Clearance {#terrain_clearance}

The terrain chart has two views of the mission against the distance from its start:

- **Clearance** — Height above the ground. The dashed line is the minimum clearance. Parts which are far above it are drawn as a dotted line along the top edge.
- **Profile** — Height above sea level, with the terrain below the path.

A survey or other pattern shows as a named green bar below the chart, over the stretch it takes.

The line above the chart sums up the result, with the worst place first:

- **Hit** (red) — The path is at or below the ground.
- **Low** (orange in the chart, yellow on the map) — The path is closer to the ground than the minimum clearance. The minimum is 20 m unless you change **Minimum Terrain Clearance** in the [Plan View settings](../settings_view/plan_view.md).
- **Terrain missing** (hatched) — There is no terrain data, so the clearance is not known.

Click a result to go to that place in the chart and on the map. Click it again to go to the next one.
The warnings only inform you: the plan can still be saved and uploaded.

In the chart you can:

- Point at the chart, or drag on a touch screen, to see the values at a place and mark it on the map.
- Click the chart or the row of waypoint numbers to select the nearest waypoint.
- Zoom with the mouse wheel or by pinching. A button above the chart shows the whole mission again.
- Drag a zoomed chart to scroll it, with two fingers on a touch screen.
- Drag the handle at the top of the panel to make it taller.

Keep these limits in mind when you judge the clearance:

- Only the ground directly below the path is checked, not slopes to the side.
- Trees, buildings and power lines may not be in the terrain data.
- Terrain heights are sampled at intervals, so something narrow can be missed.
- Altitudes relative to home depend on the planned home altitude. If you launch from a place 20 m lower, the whole path relative to home is 20 m lower as well.
- Takeoff and landing are only checked for hits, and not within 10 m of the place where the vehicle takes off or lands.
- The flight back to the launch point at the end of a mission is not checked, because the vehicle chooses that path.
- Rovers and submarines only get the profile, without any check.

## Troubleshooting

### Mission (Plan) Upload/Download Failures {#plan_transfer_fail}

Plan uploading and downloading can fail over a noisy communication link (affecting missions, GeoFence, and rally points).
If a failure occurs you should see a status message in the QGC UI similar to:

> Mission transfer failed. Retry transfer. Error: Mission write mission count failed, maximum retries exceeded.

The loss rate for your link can be viewed in [App Settings > Telemetry](../settings_view/telemetry.md).
The loss rate should be in the low single digits (i.e. maximum of 2 or 3):

- A loss rate in the high single digits can lead to intermittent failures.
- Higher loss rates often lead to 100% failure.

There is a much smaller possibility that issues are caused by bugs in either flight stack or QGC.
To analyze this possibility you can turn on [Console Logging](../troubleshooting/console_logging.md) for Plan upload/download and review the protocol message traffic.
