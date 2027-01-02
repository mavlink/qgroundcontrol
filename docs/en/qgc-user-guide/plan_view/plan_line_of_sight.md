# Plan View - Line of Sight

A mission can clear a ridge and still take the vehicle out of sight behind it.
In [Plan View](plan_view.md), use **Line of sight** to see which parts of the planned flight path may be hidden from the [planned home position](plan_view.md#planned_home).

<p align="center">
  <img src="../../../assets/plan/line_of_sight/line_of_sight_overview.jpg" alt="A route around a hill with the sections hidden from home marked in magenta on the map and in the terrain profile" width="600" style="margin-inline: auto" />
</p>

::: warning
An unmarked section of the route may still be out of sight.
The check uses terrain data by default and can miss nearby trees, buildings and other obstructions.
Check the view from the launch site and each observer position before flying.
The result does not establish visual line of sight (VLOS) or radio coverage.
:::

## Check a Mission

1. Set the planned home position to the launch point.
   The check assumes you will be standing there, with your eyes 2 m above the ground.
   You can change **Eye height for the line of sight check** in [Plan View Settings](../settings_view/plan_view.md).
1. Select the **Mission** tab and open the [terrain panel](plan_view.md#stats_terrain).
   If the panel is hidden, select **Stats** in [Plan Tools](plan_view.md#plan_tools).
1. Select **Line of sight** (the eye button) and then **Profile**.
   Check the magenta sections on the map and in the profile, and look for any distance listed as **Not checked**.
1. [Adjust the plan](#hidden_stretch) and check the result again.
   The display updates as you move home, edit waypoints or change a survey.

The check is off when _QGroundControl_ starts.
On a small screen you can collapse the panel and keep the markings on the map.
Select **Line of sight** again to turn the check off.
The button is hidden for rovers, boats and submarines.

::: tip
To use the check offline, download an [offline tile set](../settings_view/maps.md#offline-terrain-elevation) with **Fetch elevation data** enabled.
Include the area between the observer, Home and the route.
:::

## Check from Another Position {#observer}

Use the observer pin to compare viewpoints without moving the launch point or changing the mission.

1. Turn on **Line of sight** and select **Stand somewhere else**.
   A magenta pin with an eye appears below the **H** marker.
   The result still refers to Home.
1. Drag the eye to the place you want to check.
   The magenta sections on the map and in **Profile** now show the parts hidden from that position.
   The setting **Eye height for the line of sight check** applies at the pin.
1. Check the view back to Home as well.
   **Home is not in sight** means the model blocks the line between the observer's eye and the ground at Home.
   **View to Home unknown** means that line could not be checked.
   The line to Home adds nothing to the route length or the climb estimate.
1. Select **Back to Home** to remove the pin and check from Home again.

Moving the pin leaves Home, waypoint altitudes and the clearance check unchanged.
Until you drag the pin it follows Home.
Once you have moved it, changing Home leaves the observer in place and recalculates the route.
Turning the check off hides the pin until you turn it on again.
Opening a different plan clears the pin. It is never saved in a plan.

To compare a second observer's view, move the pin to each position in turn.
The panel shows one viewpoint at a time. It does not combine the results.
Check the surroundings at each site. In a wooded area the terrain model may place the observer above the treetops.
When using [local tree and building heights](#obstacles), include the area between the pin, Home and the route.

## Read the Terrain Profile

<p align="center">
  <img src="../../../assets/plan/line_of_sight/line_of_sight_panel.jpg" alt="The Profile view shows 2457 m hidden from home and a maximum height shortfall of 68 m" width="600" style="margin-inline: auto" />
</p>

In **Profile**, the upper edge of the magenta shading shows the lowest altitude visible from Home or the observer pin in the model.
Where the flight path falls below that edge, the vertical gap shows how far below the sight line the vehicle would be.
_QGroundControl_ marks a section as hidden when the gap exceeds 1 m.

- **Hidden from Home** — The distance hidden and its percentage of the entire route, including climbs and descents.
  In the example, the terrain hides 2457 m of a 9.4 km route (26%).
- **Climb needed** — The largest height shortfall along the checked path, excluding legs that start or end on the ground.
  The panel displays **more than 120 m** for larger values.
  Do not use this value as a target altitude.
- **Not checked** — The percentage of the route for which the check has insufficient data.
  This can include missing terrain, unknown waypoint altitudes, gaps in local height data and the return leg of a **Jump to item** command.

Switch to **Clearance** to check the height above the terrain directly below the vehicle.
A mission can have sufficient [terrain clearance](plan_view.md#terrain_clearance) even where the view from home is blocked.

## Include Trees and Buildings {#obstacles}

If you have [local tree and building height tiles](../../qgc-dev-guide/file_formats/line_of_sight.md), you can include them in the check.
_QGroundControl_ does not download this data.

1. Open [Plan View Settings](../settings_view/plan_view.md).
1. Enable **Include trees and buildings**.
1. In **Tree and building data folder**, select the folder that contains `coverage.json` and the `13` subfolder.
   On mobile devices, enter the absolute path to a folder that _QGroundControl_ can read.
1. Return to **Plan View** and check that the panel displays **Includes mapped trees and buildings**.

These settings apply to all plans on the device.
They do not change the mission, waypoint altitudes or terrain data sent to the vehicle.

<p align="center">
  <img src="../../../assets/plan/line_of_sight/line_of_sight_obstacles.jpg" alt="The same mission with local tree and building heights included. The estimated hidden distance increases to 5919 m." width="600" style="margin-inline: auto" />
</p>

In this example the estimated hidden distance increases from 2457 m to 5919 m.
The minimum terrain clearance remains the same.

The screenshots use a custom shaded relief map drawn from [QGroundControl's elevation data](../fly_view/geoview.md#imagery-and-terrain).
The example uses canopy heights from Meta and World Resources Institute and building data from [© OpenStreetMap contributors](https://www.openstreetmap.org/copyright).

## Adjust the Plan {#hidden_stretch}

In this terrain-only example, the model omits the nearby building and underestimates the height of the trees.
Even after climbing above the ridge, the vehicle can still be hidden by the building.

<p align="center">
  <img src="../../../assets/plan/line_of_sight/line_of_sight_side_view.svg" alt="Side view of a hill blocking the view from home. A taller obstacle near the observer can still block the view of a vehicle flying above the ridge." width="600" style="margin-inline: auto" />
</p>

- **Change the launch point.** Drag the **H** marker to another location where you can launch and observe the flight.
  Changing the ground elevation at home changes the altitude above sea level of waypoints with relative altitudes.
  Check the terrain clearance again.
- **Change the route.** Move waypoints to the near side of a ridge, or split the mission into flights from different launch points.
- **Review the altitude.** Check the height above ground along the entire route and the applicable altitude limits.
  For example, where the ground is 50 m below home, a waypoint 70 m above home is 120 m above the ground.

::: warning
A return after loss of radio contact may follow a different path.
Check the return path and altitude separately for [PX4](../setup_view/px4/return_land.md) or [ArduPilot](../setup_view/ardupilot/return_land.md).
:::

## Limitations

- **Nearby obstacles.** For a vehicle 2 km away and 120 m above eye level, the sight line passes just 6 m above eye level at a distance of 100 m.
  A single tree or building there can block the view.
- **Height data.** Terrain samples may miss narrow obstructions or include part of the tree canopy.
  Building heights may be estimated from the number of floors, and trees may have grown or been removed since the survey.
- **Flight path.** The check follows the path shown in the terrain profile.
  The vehicle may fly a different path during turns, loiters, landing or return.
- **Visibility.** Distance, lighting and weather also affect how well you can see the vehicle.

## Troubleshooting

- **No result** — Check that the planned home position has an altitude and that terrain data is available between home and the route.
  If you enabled local heights, check the data folder and its coverage.
  Turn the option off to compare with terrain alone.
- **The mission is too large to check** — The check can use up to 200 terrain tiles.
  The area each tile covers decreases towards the poles.
  Try checking shorter sections of the route.
