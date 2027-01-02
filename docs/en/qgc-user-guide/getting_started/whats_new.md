# What's New

This page highlights user-facing changes since the last stable release (V5.1).

## Fly View Map

Fly View now uses the GeoMap 2D/3D map, with your selected map imagery draped over terrain elevation and Google Earth-style camera controls.
It displays vehicles, the active vehicle's mission, the flown flight path, and launch and ground station locations.
With several vehicles connected, only the active vehicle's mission is drawn, where the earlier map drew the mission of every vehicle.
Map click actions work in both 2D and 3D. See [Fly View Map](../fly_view/geoview.md) for details.

## Fly View

### Click to ROI Altitude

The **ROI at location** map click action now supports setting the ROI altitude.
An altitude slider (meters above home, defaulting to 0 = ground level) is shown before you confirm the ROI, so the vehicle can point at an elevated target instead of only ground points.

### Vehicle Messages Read/Unread

Vehicle messages now have a read/unread state. Unread messages are shown in bold in the **Flight Status** indicator's message list.
Press **Mark as Read** to mark them read while keeping the messages, instead of having to delete them. **Clear** still deletes them.
See [Vehicle Messages](../fly_view/fly_view_toolbar.md#vehicle-messages) for details.

### Compact Toolbar

The Fly View toolbar is smaller and partly see-through, and controls sit closer to the window edges, which leaves more space for video and the map to show through.
An icon for the vehicle type replaces the status text, such as **Ready** or **Flying**. The color behind the icon shows the status, and clicking it shows the text at the top of the dropdown.
The text is still shown in the toolbar when no vehicle is connected or communication is lost.
See [Flight Status](../fly_view/fly_view_toolbar.md#flight-status) for details.

### Camera Panel

Camera, gimbal and video settings are now in one panel, with a tab for each.
The camera strip, now in the top right corner below the toolbar, opens it, and now also shows the video's frame rate and the gimbal's status, in place of the **Video** and **Gimbal** toolbar indicators.
Gimbal angles are no longer shown there, but can be added to the instrument panel.
The arrow tab on the photo and video controls hides them together with the camera strip.
Zoom the camera by turning the mouse wheel or pinching with two fingers on the video.
A camera's thermal stream is now a video stream like any other: it can be shown in a [tile](../fly_view/video.md#video-tiles), and a tap on the tile makes it the main picture. The thermal view modes are gone.
On a vehicle with several gimbals, selecting a camera now also selects the gimbal it is on, when the camera reports it.
See [Camera Tools](../fly_view/camera_tools.md) for details.

### Full Screen

The arrow tab on the tool strip hides everything over the video or the map, and brings it back. It replaces the full screen button on the video.
See [Full Screen](../fly_view/video.md#full-screen) for details.

### Compass Strip

The video in the main view now has a compass strip at the top, which also shows the directions of home, the next waypoint, travel and the camera, and the distance to home.
See [Compass Strip](../fly_view/video.md#compass-strip) for details.

### Map and Video Tiles

The map and all videos are now tiles in one strip in the bottom left corner of the Fly View. Tap a tile to show it in the main view.
This replaces the video switcher window. As with that window, you can resize or hide the tiles, and detach one to a window of its own.
There is no longer a limit to the number of tiles: the strip scrolls when they don't fit. The **Video Tiles** setting is gone.
By default each of the vehicle's cameras is shown with its current stream. Turn on the new **Show All Streams of Each Camera** video setting to see their other streams too, or turn off **Show All Cameras** to see only the current camera. The tiles' videos also play while the map has the main view, so each takes some of the link's bandwidth.
See [Tiles](../fly_view/video.md#video-tiles) for details.

### Video Scaling

The video now shows the whole picture by default, with black bars where its shape differs from the window's. Before, it filled the window's height, which could cut off its sides.
The **Video Scaling** setting replaces **Video Display Fit**. Choose **Fill Window** to have no bars and cut off what doesn't fit. **Fit Width** and **Fit Height** are gone, and change to **Whole Picture**.
See [Video Display](../settings_view/video.md#video-display) for details.

### Point the Gimbal from the Video

Hold on a spot of the video to point the gimbal at it, or drag to move it.
This replaces the **On-Screen Control** settings: it is always available when the vehicle has a gimbal, and a single click no longer moves the gimbal.
See [Point the gimbal from the video](../fly_view/camera_tools.md#gimbal_video) for details.

### Target Tracking

The tracking button now lets you choose one target each time you press it. It turns green while the camera has a target.
Tracking ends when you press it again, move the gimbal or the camera loses the target.
See [Track a target](../fly_view/camera_tools.md#tracking) for details.

### Flight Status Severity Label

The red count of critical messages on the **Flight Status** indicator is replaced by a label showing the most severe issue: **Error**, **Warning** or **Info**.
It combines unread vehicle messages, health and arming checks, and an incomplete pre-flight checklist, so it stays shown until those issues are resolved, not just until messages are marked read.
See [Flight Status Badges](../fly_view/fly_view_toolbar.md#flight-status-badges) for details.

## Plan View

### Terrain Clearance

The terrain panel now shows how close the mission gets to the ground, and where.
It names the places where the mission hits the terrain or is under a minimum clearance, 20 m by default, and takes you there with a click.
The same parts of the flight path are colored on the map, and the button that opens the panel shows a warning while it is closed.
You can zoom in on the chart, point at it to mark a place on the map, and switch to the height above sea level.
See [Terrain Clearance](../plan_view/plan_view.md#terrain_clearance) for details.

### Elapsed Time and Cumulative Distance

The mission statistics now show the estimated time and the distance flown from the start of the mission to the selected waypoint.
Mission time estimates now also include the hold time of timed loiters and spline waypoints.
See [Mission Stats / Terrain Panel](../plan_view/plan_view.md#stats_terrain) for details.

### Line of Sight

Plan View can highlight sections of a mission hidden from the planned home position on the map and in the terrain profile.
The check uses terrain data and can also include local tree and building heights.
See [Line of Sight](../plan_view/plan_line_of_sight.md) for details.

## Minimum Supported Firmware Versions

QGroundControl now supports PX4 1.14 and ArduPilot 4.5 (ArduCopter, ArduPlane, ArduRover and ArduSub), and newer versions of each.
A vehicle with older firmware still connects, but a warning that its version is unsupported and untested is shown.
Workarounds for older versions are removed, so some setup pages and commands may no longer work correctly with them.
See [Supported Firmware Versions](supported_firmware.md) for details.

## Vehicle Setup

### Firmware Update

Updating firmware now takes you through four steps on one page: **Connect**, **Choose**, **Review** and **Install**.
You can see the stable, beta and development versions for your board side by side, and check what will be installed before anything on the device is changed.
The release notes of the selected version are shown next to it.
If the installation fails, the page tells you whether the old firmware was erased and what to do next.
See [Loading Firmware](../setup_view/firmware.md) for details.

### Joystick

The Joystick page now has four tabs: **Calibration**, **Buttons**, **Settings** and **Advanced**. The channel and button monitor stays below them.
A calibrated joystick opens on the **Buttons** tab.

The deadband is now a percentage that you enter for each axis on the **Calibration** tab, from 0 to 50. It replaces the **Deadband** setting and is no longer measured during calibration.

**Your earlier deadbands are not kept.** After updating, the deadband of every axis is 0, so a noisy stick, or one that doesn't return exactly to its center, can send small commands with your hands off it. Check your joystick and set the deadbands again before you fly. You don't have to recalibrate.

See [Deadband](../setup_view/joystick.md#deadband) for details.

### Betaflight Safety Overview

The Betaflight Safety overview now includes geofence status and action alongside ground station and autopilot link-loss actions.
Disabled actions and geofences are muted; an enabled geofence shows whether it lands or returns home.
See [Safety (Betaflight)](../setup_view/betaflight/safety.md) for details.

## Maps

### iOS: Clear the Map Cache After Updating

Map tiles cached by V5.1 on iOS are stored under different map type numbers than this version uses.
After updating, the map can show tiles of a different map type than the one selected, and offline tile sets are listed under the wrong map type.
Terrain elevation is not affected.

To fix this, delete the cache once: in **Application Settings > Maps**, under **Offline Maps**, open **Default Tile Set** and press **Delete**.
This also deletes the tile sets you created, so download those again afterwards.
See [Maps](../settings_view/maps.md#offline-maps) for details. Other platforms are not affected.

### Import Zipped Tile Sets

**Import** under **Offline Maps** now also takes a ZIP archive that contains an exported tile set file, so you no longer have to unpack it first.
See [Maps](../settings_view/maps.md#offline-maps) for details.

### Max Memory Cache Setting Removed

The **Max memory cache** setting is removed from the Maps settings. It applied to the earlier map only.

### Terrain Elevation From QGroundControl's Own Terrain Tiles

Terrain heights for mission planning, the terrain profile and the terrain sent to a vehicle now come from QGroundControl's own terrain tiles, built from the Copernicus DEM. The GeoMap engine renders from the same tiles.

- **Planned heights can change.** A height is now interpolated between the data points around it, where it used to be that of the nearest 30 m cell, and the earlier source differs from the Copernicus DEM on steep terrain. On flat and moderate terrain heights stay within about a meter. On very steep terrain they can move by 10 m or more: check existing plans that use terrain heights there.
- **The Elevation Provider setting is removed.** There is one source of terrain elevation.
- **Offline elevation tile sets serve planning.** **Fetch elevation data** in a new offline tile set downloads these tiles, which give mission planning, a vehicle's terrain and the GeoMap engine their terrain without an internet connection.
- **Elevation tile sets from V5.1 are removed.** They hold data of the earlier source. The first start of this version removes them and names them in a message: create them again.

See [Offline Terrain Elevation](../settings_view/maps.md#offline-terrain-elevation) for details.

## Telemetry Logs

### Log Files Named for Flight Start

Telemetry logs (`.tlog`) are now named for the time recording started, instead of the time the log was saved at disconnect.
See [Telemetry Logs from Vehicle](../settings_view/general.md#telemetry_logs) for details.

## Custom Builds

### Fly View Map Items

`QGCCorePlugin::customMapItems` is removed, because Fly View no longer displays QtLocation map items.
Custom builds must provide GeoMap items through `customGeoMapItems` and replace any custom layer code that adds QtLocation items directly to the map.
See [Fly View Customization](../../qgc-dev-guide/custom_build/fly_view.md#map-items).

### Qt Location Map Removed

The `FlightMap` QML control and the `QGroundControl` Qt Location map plugin are removed: every map in QGC is now a GeoMap.
Custom QML which uses `FlightMap`, or a Qt Location `Map` with `Plugin { name: "QGroundControl" }`, must move to `GeoMapView` (`src/GeoMap/GeoMapView.qml`), and its Qt Location map items to GeoMap items.
The `HeightIndicator` QML control is removed with it: `GeoMapMissionHeightBadge` (`src/GeoMap/GeoMapMissionHeightBadge.qml`) is its GeoMap equivalent.
`QGeoFileTileCacheQGC` and `QGeoTileFetcherQGC` are removed as well: custom C++ uses `QGCMapEngine::cacheTile`, `QGCMapEngine::createFetchTileTask` and `UrlFactory::getNetworkRequest`.
The map tile code moved from `src/QtLocationPlugin` to `src/MapTiles`. Its log categories are now named `MapTiles.*`, and the `UrlFactory` functions lost the `Qt` in their names (`getQtMapIdFromProviderType` is `getMapIdFromProviderType`, `getMapProviderFromQtMapId` is `getMapProviderFromMapId`, `getProviderTypeFromQtMapId` is `getProviderTypeFromMapId`).

### Terrain Query Classes Replaced

`TerrainAtCoordinateQuery`, `TerrainPathQuery`, `TerrainPolyPathQuery` and `TerrainAreaQuery` are removed, along with the `elevationMapProvider` setting and `QGroundControl.elevationProviderName`.
Custom code that needs terrain heights uses `TerrainElevation` (`src/Terrain/TerrainElevation.h`): `requestHeights` and `requestPathHeights` answer through a callback, and `heightsIfLoaded` answers at once.

### Custom Settings Pages

Custom builds can now add their own pages to Application Settings, and replace, reposition, or remove the stock pages, using the same JSON-driven page generation as regular QGC — no hand-written settings QML required.
See [Generated Settings Pages](../../qgc-dev-guide/views/settings_generation.md#custom-build-settings-pages) in the developer guide for details.

### Compression API

- `namespace Compression` (`Compression.h`) replaces `QGCCompression`.
  It decompresses a stream with `decompressFileToFile()`, `decompressFileToMemory()` and `decompressDataToMemory()`, and extracts an archive with `extractArchive()`.
  Each returns a `Compression::Outcome` in place of a `bool` or the data and `lastError()`, and every read into memory takes a size limit.
  The functions of `CompressionJob` run an extraction or a decompression on a worker thread, as a `BackgroundJob`.
- `QGCArchiveWatcher`, `QGCArchiveModel`, `QGCArchiveFile`, `QGCDecompressDevice` and `QGCArchiveDeviceBase` are removed, and so are archive listing, and the archive functions and properties of `FTPController`.
- The build options `QGC_ENABLE_ZSTD`, `QGC_ENABLE_LZMA` (legacy `.lzma` streams), `QGC_ENABLE_7ZIP` and `QGC_ENABLE_TAR` are new and off by default, like `QGC_ENABLE_BZIP2` and `QGC_ENABLE_LZ4`: a default build reads gzip, xz and ZIP only.
- `QGC_USE_SYSTEM_LIBS` now uses an installed zlib, liblzma or libarchive that is at least as new as QGroundControl needs, where it built the bundled copy without a word.
