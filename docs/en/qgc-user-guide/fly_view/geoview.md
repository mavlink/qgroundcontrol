# Fly View Map

The [Fly View](fly_view.md) map renders satellite/street imagery over real terrain elevation in a seamless 2D/3D view, with Google Earth-style camera controls. It displays your vehicles, the active vehicle's mission (with waypoint markers, a connecting path drawn in red where a leg passes below the terrain, and drop lines showing each waypoint's height above the terrain), the flown flight path, the launch location, and the ground station position.

:::info
Map interaction (click-to-goto, orbit, ROI, and other map click actions, including dragging the orbit and loiter circles) works in both 2D and 3D modes.
:::

The [Plan View](#plan-view) map uses the same GeoMap engine. The long-term goal is for it to replace the remaining map usage in QGroundControl, providing one consistent 2D/3D map experience everywhere.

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

In 3D, the map credits the terrain in its bottom left corner, next to the credit of the imagery. The notices in full:

- Produced using Copernicus WorldDEM-30 © DLR e.V. 2010-2014 and © Airbus Defence and Space GmbH 2014-2018 provided under COPERNICUS by the European Union and ESA; all rights reserved.
- Produced using Copernicus WorldDEM-90 © DLR e.V. 2010-2014 and © Airbus Defence and Space GmbH 2014-2018 provided under COPERNICUS by the European Union and ESA; all rights reserved.

Parts of the floating ice shelves around Antarctica read as sea level (0 m), because the source data has no ice surface there.

To have the terrain of an area without an internet connection, download an [offline tile set](../settings_view/maps.md#offline-terrain-elevation) of it with **Fetch elevation data** checked.

## Buildings

The Fly View map can show the buildings of an area in 3D mode. Export the area from [OpenStreetMap](https://www.openstreetmap.org/export) as an `.osm` file, and select the file in [Fly View Settings](../settings_view/fly_view.md#_3d-buildings). On Android and iOS, select **Browse** and then **Import** to copy the file from the device to QGroundControl first.

## Plan View

The [Plan View](../plan_view/plan_view.md) map uses the GeoMap engine too, with the same view controls.

The Plan View map displays the plan, mission path, home position, fences, and rally points. Clicking the map sets the home position or adds a mission item or rally point. Clicking a mission marker or the home marker selects it, and dragging the selected mission, home, or rally marker moves it. On the Plan tab the home marker can be dragged without selecting it. Click the **+** on the leg arriving at the selected mission item to insert a waypoint in the middle of that leg. The ground station position is not shown. On the Fence tab, click a fence to select it; when fences overlap, the smallest is selected. Drag the breach return point or the selected fence's handles to edit them. A circle has center and radius handles; a polygon has center and vertex handles. Click the **+** on a polygon edge to add a vertex. The vertex and center menus can remove a vertex or set its position. The toolbar can replace the selected polygon with a rectangle (**Basic**) or circle (**Circular**), trace a polygon from map clicks (**Trace**), or load a KML or SHP file. While a Survey or Structure Scan is selected, its area or structure polygon is edited on the map with the same polygon handles and toolbar, and the centerline of a selected Corridor Scan with the equivalent polyline tools. The points and loiter circle of the selected landing pattern can be dragged.
