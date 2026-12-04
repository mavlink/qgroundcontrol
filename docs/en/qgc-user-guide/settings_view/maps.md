# Maps

Centralized map configuration — provider selection, offline tile management, API tokens, custom tile servers, and cache settings.

## Map Provider

- **Provider** — select the map tile provider (e.g., Bing, Google, Stamen, Mapbox, Esri, Eniro, VWorld)
- **Type** — map type for the selected provider (e.g., Hybrid, Satellite, Street, Terrain)

Terrain elevation always comes from QGroundControl's own terrain tiles, so there is no elevation provider to select.

## Offline Maps

Download map tiles for use without an internet connection. You can create multiple tile sets for different locations.

- **Add New Set** — opens a full-screen map where you drag to the area of interest, set the name and zoom range, then click **Download** to cache the tiles
- **Tile set list** — shows all downloaded tile sets with name, tile count, size, and status
- **Import** — load a previously exported tile set file (append to or replace existing tiles). A file that isn't a
  tile set file is refused, and an import that can't replace the tiles leaves the existing ones as they were. You can
  also pick an archive that holds one tile set file (`.zip`): its tile set file is unpacked first, beside the
  offline map cache, so the disk of the cache needs room for it. An archive that holds more than one tile set file
  is refused, and so is one whose tile set would unpack to more than 20 times the size of the archive (64 MiB at
  least). `.7z` and TAR archives (`.tar`, `.tar.gz` and the like) need a build of QGroundControl with the option
  `QGC_ENABLE_7ZIP` or `QGC_ENABLE_TAR`
- **Export** — save selected tile sets to a file for transfer to another device

### Offline Terrain Elevation

With **Fetch elevation data** checked, **Add New Set** creates a second tile set, named after the first with "Elevation" appended. It holds QGroundControl's own terrain tiles for the area at every zoom level (0 to 13). Tiles over land average about 48 KB, so a 50 × 50 km area is roughly 7 to 20 MB, depending on latitude and terrain.

- The [GeoMap engine](../fly_view/geoview.md) renders its terrain from these tiles when there is no internet connection.
- Mission planning reads its terrain heights from the tiles of the highest zoom level, as does the terrain QGroundControl sends to a vehicle. An elevation tile set therefore gives both their terrain for its area when there is no internet connection.
- Elevation tile sets created by V5.1 and earlier hold data of the terrain source used before, which is no longer read. They are removed the first time this version starts, and a message names them: create them again.
- QGroundControl checks the version of its terrain data when it starts. A new version is published only to correct an error in the data. When that happens, cached terrain of the old version is removed, along with every elevation tile set, and a message names them. Nothing is downloaded again automatically: create those tile sets again, which needs an internet connection.
- Terrain is not downloaded until that check has succeeded. If QGroundControl started without an internet connection, the check is made again when terrain is next needed.
- **Import** takes terrain tiles only from a file that records the same terrain data version as this installation has. Otherwise the terrain is left out, because it could hold errors that have since been corrected, and QGroundControl reports how many tiles were left out. An installation that has not yet checked the terrain data version has none, so it leaves out all imported terrain. Download the terrain of those areas again.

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
