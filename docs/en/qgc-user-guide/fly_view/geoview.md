# GeoMap Engine (Tech Preview)

:::warning
The GeoMap engine is an experimental technology preview and is under active development. Expect missing features and rough edges.
It is too early to report issues against this feature — there is still too much work left to do.
:::

The GeoMap engine is a new map engine for QGroundControl that renders a single, seamless 2D/3D map: satellite/street imagery draped over real terrain elevation, with Google Earth-style camera controls. When enabled it replaces the map in the [Fly View](fly_view.md), displaying your vehicles, the planned mission (with waypoint markers, connecting path drawn in red where a leg passes below the terrain, and drop lines showing each waypoint's height above the terrain), the flown flight path, the launch location, and the ground station position — all in true 3D.

:::info
Map interaction (click-to-goto, orbit, ROI, and other map click actions, including dragging the orbit and loiter circles) works in both 2D and 3D modes. All other Fly View controls (arm, takeoff, guided actions, instruments, and so on) work as usual.
:::

The long-term goal is for the GeoMap engine to eventually replace all map usage throughout QGroundControl, including the Plan view, providing one consistent 2D/3D map experience everywhere.

## Enabling the GeoMap Engine

The GeoMap engine is disabled by default. To enable it, go to **Application Settings > Fly View** and turn on **Use GeoMap engine (preview)**, then restart QGroundControl. After the restart the Fly View map is rendered by the GeoMap engine.

### Plan View

The [Plan View](../plan_view/plan_view.md) map can use the GeoMap engine too. Go to **Application Settings > Plan View**, turn on **Use GeoMap engine (preview)** under **Experimental**, then restart QGroundControl. The setting is only available with the tabbed Plan panel.

In this preview the Plan View displays the plan on the GeoMap: mission items and path, the planned home position, and the geofence and rally points. Clicking the map sets the home position and inserts waypoints, ROIs and rally points as usual, and clicking a mission item marker selects that item. Drag the marker of the selected waypoint to move it. Dragging other items, editing fence polygons and circles, and editing patterns directly on the map are not supported yet, use the Plan panel instead.

## View Controls

Camera gestures follow Google Earth semantics: the ground point under the cursor when a gesture starts stays pinned under the cursor throughout the gesture.

- **Mouse:**
  - **Pan**: Left-drag. The terrain point you grabbed follows the cursor.
  - **Orbit (rotate)**: Right-drag or middle-drag. The view rotates around the ground point you pressed on (marked by a pivot ring): left/right changes heading, up/down changes tilt between top-down and near-horizontal.
  - **Zoom**: Scroll wheel or trackpad scroll. Zooms toward/away from the point under the cursor.
- **Touch:**
  - **Pan**: Single-finger drag.
  - **Zoom**: Two-finger pinch, centered on the pinch point.
  - **Rotate**: Two-finger twist.

### Keyboard Support

Keyboard modifiers provide alternatives to the multi-button mouse gestures (useful with one-button mice and trackpads):

- **Shift + left-drag**: Orbit, same as right/middle-drag.
- **Ctrl + left-drag**: First-person look. The camera stays in place and the view rotates, like turning your head — drag toward where you want to look. On macOS both **Ctrl** and **Cmd** work.

### 2D/3D Modes

- The **3D/2D** button in the top-right switches between modes. Switching animates the camera tilt and flattens/raises the terrain; 2D mode behaves like a traditional top-down map (tilt is locked).
- The **compass** button rotates with the current heading; click it to animate the view back to north-up.

## Imagery and Terrain

The GeoMap engine drapes the same map imagery you have selected in **Application Settings > Maps** over its terrain surface. Terrain elevation comes from QGroundControl's own terrain tiles, which are built from the Copernicus DEM: a height sample about every 30 m, and every 90 m where the 30 m data has no coverage.

- Produced using Copernicus WorldDEM-30 © DLR e.V. 2010-2014 and © Airbus Defence and Space GmbH 2014-2018 provided under COPERNICUS by the European Union and ESA; all rights reserved.
- Produced using Copernicus WorldDEM-90 © DLR e.V. 2010-2014 and © Airbus Defence and Space GmbH 2014-2018 provided under COPERNICUS by the European Union and ESA; all rights reserved.

Parts of the floating ice shelves around Antarctica read as sea level (0 m), because the source data has no ice surface there.

To have the terrain of an area without an internet connection, download an [offline tile set](../settings_view/maps.md#offline-terrain-elevation) of it with **Fetch elevation data** checked.
