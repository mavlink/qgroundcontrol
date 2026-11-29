# Maps

Centralized map configuration — provider selection, offline tile management, API tokens, custom tile servers, and cache settings.

## Map Provider

- **Provider** — select the map tile provider (e.g., Bing, Google, Stamen, Mapbox, Esri, Eniro, VWorld)
- **Type** — map type for the selected provider (e.g., Hybrid, Satellite, Street, Terrain)
- **Elevation Provider** — source for terrain elevation data (e.g., Copernicus)

## Offline Maps

Download map tiles for use without an internet connection. You can create multiple tile sets for different locations.

- **Add New Set** — opens a full-screen map where you drag to the area of interest, set the name and zoom range, then click **Download** to cache the tiles
- **Tile set list** — shows all downloaded tile sets with name, tile count, size, and status
- **Import** — load a previously exported tile set file (append to or replace existing tiles)
- **Export** — save selected tile sets to a file for transfer to another device

### Offline Terrain Elevation

With **Fetch elevation data** checked, **Add New Set** creates a second tile set, named after the first with "Elevation" appended. It holds QGroundControl's own terrain tiles for the area at every zoom level (0 to 13). Tiles over land average about 48 KB, so a 50 × 50 km area is roughly 7 to 20 MB, depending on latitude and terrain.

- The [GeoMap engine](../fly_view/geoview.md) renders its terrain from these tiles when there is no internet connection.
- Mission planning does not read them yet. It takes terrain heights from the **Elevation Provider** above, which are available offline only where they were fetched while online, or are in an elevation tile set created by an earlier version.
- When QGroundControl's terrain data is updated, cached terrain of the old version is removed, in offline tile sets too. Tile sets that were complete download their terrain again automatically, which needs an internet connection. A tile set that was not complete, or whose download is interrupted, is left as it is: open it and press **Resume Download**.
- **Import** takes terrain tiles from a file that records the same terrain data version as this installation has. An installation that has not yet checked the terrain data version, which it does when it is online, has none: it takes the terrain of a file that records one, along with that version, but only when the import replaces the existing tiles. In every other case the terrain is left out, because it could hold errors that have since been corrected, and QGroundControl reports how many tiles were left out. Download the terrain of those areas again.

## Tokens

API tokens for accessing additional map providers:

- **TianDiTu** — token for TianDiTu maps
- **Mapbox** — access token for Mapbox
- **Esri** — token for Esri/ArcGIS maps
- **VWorld** — token for VWorld maps (South Korea)
- **OpenAIP** — token for OpenAIP aeronautical data

## Mapbox Login

Required when using Mapbox as the map provider:

- **Account** — Mapbox account name
- **Map Style** — custom Mapbox style URL

## Custom Map URL

Configure a custom tile server using a URL template with `{x}`, `{y}`, and `{z}` (or `{zoom}`) substitutions:

- **Server URL** — tile server URL template (e.g., `https://tiles.example.com/{z}/{x}/{y}.png`)

## Tile Cache

- **Max disk cache** — maximum disk space for cached map tiles (default: 1024 MB, range: 1–262144 MB)
- **Max memory cache** — maximum RAM for in-memory tile cache (default: 128 MB desktop / 16 MB mobile, range: 1–1024 MB). Changes require a restart.
