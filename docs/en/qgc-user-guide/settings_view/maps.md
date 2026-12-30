# Maps

Centralized map configuration — provider selection, offline tile management, API tokens, custom tile servers, and cache settings.

## Map Provider

- **Provider** — select the map tile provider (e.g., Bing, Google, Stamen, Mapbox, Esri, Eniro, VWorld, OpenStreetMap)
- **Type** — map type for the selected provider (e.g., Hybrid, Satellite, Street, Terrain). Not shown for a provider with a single map, such as OpenStreetMap, OpenTopoMap and OpenAIP

The map shows the credit of its provider in the bottom left corner. On **Esri** street and satellite maps it names who supplied the data of the area shown, or of the whole map without an internet connection. The **MBTiles** map shows the credits stored in the files you imported. The **CustomURL** map shows none, as its source is your own.

Google and Bing maps have their labels in the [language](general.md#language) of QGroundControl. Tiles that are already cached keep the language they were downloaded in. To replace them after changing the language, delete the **Default Tile Set** below, and download your own tile sets again.

Terrain elevation always comes from QGroundControl's own terrain tiles, so there is no elevation provider to select.

## Offline Maps

Download map tiles for use without an internet connection. You can create multiple tile sets for different locations.

- **Add New Set** — opens a full-screen map where you drag to the area of interest, set the name and zoom range, then click **Download** to cache the tiles. The [tile usage policy](https://operations.osmfoundation.org/policies/tiles/) of OpenStreetMap does not allow this, so its map is not offered. Neither are OpenTopoMap, which asks not to download its tiles in bulk, and NSW Topo
- **Tile set list** — shows all downloaded tile sets with name, tile count, size, and status. **Waiting for the server** means that the server asked for a pause: the download goes on by itself
- **Import** — load a previously exported tile set file, or a ZIP archive that contains one (append to or replace existing tiles)
- **Export** — save selected tile sets to a file for transfer to another device
- **Default Tile Set** — the tiles saved while you looked at maps. Its **Delete** button clears them, and leaves the tile sets you created as they are

### MBTiles Files

**Import** also takes an [MBTiles](https://github.com/mapbox/mbtiles-spec) file (`.mbtiles`), the format in which QGIS, MapTiler, MOBAC and other programs save the tiles of a map.

- The file becomes a tile set of its own, named after the file. With **Replace existing sets** selected, it takes the place of every other tile set and of all cached tiles. A file that cannot be imported leaves them as they were.
- To see its tiles, select the provider **MBTiles** and the type **Imported**. That map shows the tiles of every imported file and never contacts a server, so it is empty where no file has tiles. Where files overlap, it shows the one imported last.
- The tiles must be images (PNG, JPEG, GIF or WebP) in the Web Mercator tile scheme of web maps. Files with vector tiles are refused.

### Offline Terrain Elevation

With **Fetch elevation data** checked, **Add New Set** creates a second tile set, named after the first with "Elevation" appended. It holds QGroundControl's own terrain tiles for the area at every zoom level (0 to 13). Tiles over land average about 48 KB, so a 50 × 50 km area is roughly 7 to 20 MB, depending on latitude and terrain.

- A download is limited to 100,000 elevation tiles, apart from the 100,000 map tiles it may have. If only the elevation is over its limit, choose a smaller area, or uncheck **Fetch elevation data** to download the map alone.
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
