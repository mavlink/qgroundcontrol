# Terrain Tiles

`tools/terrain/` builds QGC's elevation tiles, served at
`https://terrain.assets.qgroundcontrol.com/terrarium/{z}/{x}/{y}.png`
([#15090](https://github.com/mavlink/qgroundcontrol/issues/15090)). The entry point is
[`../terrain_tiles.py`](../terrain_tiles.py).

The tiles serve three consumers, and the format decisions below are driven by the third:

- **GeoMap display:** the 3D terrain surface, through `TerrariumTileFetcher`.
- **Mission planning:** terrain heights at coordinates and along paths, through
  `TerrainElevation` (`src/Terrain`), which reads the z13 tiles.
- **Vehicle terrain:** `TerrainProtocolHandler` answers ArduPilot's `TERRAIN_REQUEST` with
  `TERRAIN_DATA` sampled from these tiles through `TerrainElevation`
  ([#15252](https://github.com/mavlink/qgroundcontrol/issues/15252)). The vehicle also caches
  that data on its SD card, so this is the only way these tiles reach a vehicle. QGC never writes
  ArduPilot `.DAT` files.

## Output Format

| Property | Value |
| -------- | ----- |
| Projection | Web Mercator (EPSG:3857) slippy tiles, `y` increasing southward |
| Zooms | z0–z13; a z13 pixel is 19 m at the equator, 13.5 m at 45° |
| Tile | 256×256 RGB PNG, terrarium encoding: `height = R*256 + G + B/256 - 32768` m |
| Pixel convention | Pixel `(px, py)` covers `[px, px+1) / 256` of its tile; its value is the height at the pixel center, matching `TerrariumTileFetcher` |
| Height step | 0.25 m: heights are rounded to the nearest quarter meter |
| Heights | Copernicus DSM (surface incl. canopy, buildings, snow and ice) in meters above the EGM2008 geoid |
| Ocean | Exactly 0 m; all-ocean tiles share one byte-identical 757-byte PNG |
| Metadata | `tilejson.json` (TileJSON 3.0.0 with the data `version` and an update `notice`, plus `encoding`, `height_step_m`, `vertical_datum`, `surface`) and `ATTRIBUTION.txt`, next to `terrarium/` |

The tiles decode with today's terrarium client, but switching QGC to them takes more than a new
URL; see [Required QGC Client Changes](#required-qgc-client-changes).

## Required QGC Client Changes

QGC reads these tiles through `QGCTerrainElevationProvider`
(`src/QtLocationPlugin/Providers/ElevationMapProvider.h`) for GeoMap, offline tile sets, mission
planning and vehicle terrain
([#15506](https://github.com/mavlink/qgroundcontrol/issues/15506)). The list below is what a
client of the tiles must do. Known to be open in QGC: the grid point positions of item 7
([#15515](https://github.com/mavlink/qgroundcontrol/issues/15515)).

1. **URL and zoom.** Read
   `https://terrain.assets.qgroundcontrol.com/terrarium/{z}/{x}/{y}.png`, zooms 0 to 13. Derive
   deeper zooms from the z13 ancestor.
   - Done: `QGCTerrainElevationProvider::kMaxZoom` and `TerrariumTileFetcher::kMaxTileZoom` are
     13, held equal by a compile-time check.
2. **A cache identity of its own.** QGC's tile cache keys tiles by provider type and x/y/z
   (`UrlFactory::getTileHash`), ignores HTTP cache headers, and never expires a tile; only the
   cache size limit evicts them. Reusing the `Terrarium` provider key would mix users' cached
   Tilezen tiles with these. Give the new source its own provider key, or clear the old one's
   tiles on upgrade.
   - Done: `QGCTerrainElevationProvider`, key `QGC Terrain`, with the permanent cache id 42
     (`MapProvider::cacheId()`). Cache ids are set per provider and never reused, so adding or
     removing a provider does not relabel the tiles users already have. The Tilezen provider is
     removed and its id retired (`UrlFactory::kRetiredCacheIds`): the cache deletes its tiles
     when it opens.
3. **Follow the data version, and tell the user.** Tiles are updated in place when a generator
   bug is fixed (see [Publishing and Updates](#publishing-and-updates)), and the tile cache
   would otherwise keep the old ones indefinitely. A new version is published only to correct
   an error, so a client treats every version change as one.
   - Fetch `tilejson.json` once, at startup. Fetch no tile from the network before that check
     has succeeded: the cache would take it for a tile of the version it has recorded. Cached
     tiles are used all the while. If the check fails, try again when a tile is next needed
     from the network, not on a timer: a ground station does not run for days.
   - Keep the version the cached tiles belong to in the tile cache database, with the tiles,
     not in the application settings: settings can be cleared on their own, after which stale
     tiles would pass for current ones. If the published `version` differs, delete this
     provider's cached tiles and its offline tile sets, and record the new
     version in one transaction. Download nothing again in their place: the user decides what
     to fetch anew. With no recorded version, just record it.
   - Never discard tiles silently: show the `notice` text in a dialog that stays until the
     user acknowledges it, because data that already left the cache (saved plans with terrain
     altitudes, missions on a vehicle, vehicle SD card terrain) is not fixed by deleting tiles.
     If a newer version arrives without a notice, still say that terrain data was corrected.
   - If the fetch fails, keep the cache and the stored version. Users flying offline keep the
     old tiles until QGC next starts online.
   - Take terrain from an imported tile cache only if it records the same version as this
     cache does. Otherwise leave it out and say how many tiles were left out. An export
     records the version of the terrain it holds.
   - Done: `TerrainDataMonitor` (`src/Terrain`) and `QGCTileCacheDatabase::updateDataVersion`
     (table `DataVersions`). Only if tiles were deleted does the user see the dialog: a user
     with no terrain downloaded is told nothing. QGC words the dialog itself (an error was
     corrected, downloaded terrain and the named offline tile sets were removed, plans and
     vehicle terrain are not fixed) and quotes the notice text after "What changed:", so a
     notice need only say what was wrong and anything particular to it that users must do.
4. **403 is a failure, not ocean.** Every key exists in a full upload, and missing keys return
   403 (not 404) because CloudFront cannot list the bucket. A 403 must not be cached or decoded
   as sea level.
5. **Attribution.** Credit the Copernicus notice (`tilejson.json` `attribution`, or
   `ATTRIBUTION.txt`) in the user guide, where GeoMap's terrain is credited
   (`docs/en/qgc-user-guide/fly_view/geoview.md`). There is no in-app credit unless the licence
   review asks for one (see [Open Items](#open-items)).
   - Done: the user guide carries the Copernicus notices in place of the Tilezen credit.
6. **Vertical datum.** Heights are above EGM2008 (`vertical_datum` in `tilejson.json`). Anything
   that compares them with vehicle or GPS altitudes must use the same datum.
7. **Vehicle terrain ([#15252](https://github.com/mavlink/qgroundcontrol/issues/15252)).**
   `TerrainProtocolHandler` answers `TERRAIN_REQUEST` from these tiles:
   - Done: heights are rounded to the nearest meter when converting to `int16`; truncating
     reports ground up to 1 m low, the unsafe direction.
   - Done: `TerrainProtocolHandlerTest` checks the order and rounding of the heights sent for a
     request. The generator's validation checks the tiles, not the points QGC samples from them.
   - Still to do: grid point positions. QGC steps from the corner the request names, where
     `AP_Terrain` places each point by a single flat-earth offset from the whole-degree corner.
     The two differ by up to half a grid spacing at 60° latitude, and the test pins QGC's
     positions as they are until that is settled:
     [#15515](https://github.com/mavlink/qgroundcontrol/issues/15515). Background in
     [#15252](https://github.com/mavlink/qgroundcontrol/issues/15252#issuecomment-6255256391).
   - The vehicle caches `TERRAIN_DATA` on its SD card, stamping each block with the firmware's
     `TERRAIN_VERSION_MINOR_MIN`. Updated tiles never reach those caches: only ArduPilot raising
     that minimum, or users clearing `/APM/TERRAIN`, replaces them. A bug that affects vehicle
     terrain needs coordinating with ArduPilot.
   - Keep QGC out of writing `.DAT` files. Doing so would mean tracking ArduPilot's block
     format and its `version_minor` stamp.

## Design Decisions

Each decision with the evidence for it. Changing one changes the tile format, which older QGC
builds would misread, so it cannot be published in place: it needs a new path (e.g.
`terrarium2/`) and a QGC release.

### Source: Copernicus only, no lidar overlay

Copernicus GLO-30 everywhere, with GLO-90 for the 25 cells GLO-30 omits. Tilezen's
higher-resolution lidar (US, parts of the EU, NZ) is not overlaid: the same single dataset then
feeds both the map and the vehicle, there are no mixed-source seams, and Tilezen is frozen around
2017.

### Max zoom: z13

The source is ~30 m everywhere. z12 pixels (38 m at the equator, 33 m at 30°) undersample it
below ~37° latitude, which also matters for vehicles using `TERRAIN_SPACING = 30`. z13 (19 m at
the equator) holds the full source resolution at every latitude.

### Height step: 0.25 m

ArduPilot stores and transmits terrain as whole meters (`int16`) on a `TERRAIN_SPACING` grid
(default 100 m, 30 m with SRTM1 data). Planned `TERRAIN_DATA` samples these tiles bilinearly
and rounds to whole meters, so the stored step and that rounding stack. Simulating that path on
~2.6M land points of the sample areas:

| Stored step | `TERRAIN_DATA` values changed by 1 m | Worst error vs exact | Mean bias | Mean land z12 tile |
| ----------- | ------------------------------------ | -------------------- | --------- | ------------------ |
| 1/256 m (full precision) | 0% | 0.50 m | 0 | 113 KB |
| 1/16 m | 1% | 0.53 m | 0 | 75 KB |
| **0.25 m** | **4%** | **0.63 m** | **0** | **53 KB** |
| 0.5 m | 8% | 0.75 m | 0 | 42 KB |
| 1 m | 14% | 0.98 m | 0 | 31 KB |

"Changed" means the whole-meter value differs from rounding the unrounded height. Rounding is to
the nearest step, so no option biases terrain low, the unsafe direction. 0.25 m adds at most
12.5 cm, small against Copernicus's own accuracy (< 4 m absolute, < 2 m relative on gentle
slopes, 90% of points) and the 2–3 m bias between Copernicus and ArduPilot's data. It removes
noise digits that make up about half of a full-precision tile. 1 m was rejected because the
double rounding reaches ~1 m. A 0.25 m step is also too small to show as banding in GeoMap's
lighting.

### Vertical datum: EGM2008, unconverted

Copernicus heights are above the EGM2008 geoid; ArduPilot's SRTM/AW3D30 data uses EGM96.
Measured differences: median 0.2 m globally, 95% within 1.1 m, 99% within 2.5 m, at most ~9.5 m
(Antarctica); 0.1–2.3 m at the sample areas. ArduPilot's arming correction (`TERRAIN_OFS_MAX`)
absorbs a constant local offset, GPS receivers use various geoid models anyway, and the Auterion
source QGC read before these tiles was EGM2008 too. Recorded in `tilejson.json`.

### Surface model

Copernicus is a DSM, as is ArduPilot's AW3D30 and the Auterion source QGC read before. Trees,
buildings and snow are part of the surface.

## Source Data

[Copernicus DEM](https://registry.opendata.aws/copernicus-dem/) on AWS Open Data, read directly
over HTTPS as Cloud Optimized GeoTIFFs:

- **GLO-30** (`copernicus-dem-30m`, eu-central-1): 26,450 1°×1° cells.
- **GLO-90** (`copernicus-dem-90m`) fills the 25 cells GLO-30 omits (Armenia, Azerbaijan and
  their borders). Without it those mountains would be written as sea level.
- Cells absent from both `tileList.txt` files are ocean. Inside a cell, ocean is stored as 0 m,
  not nodata.

Each cell's pixel centers sit on whole multiples of its resolution (GeoTIFF
`AREA_OR_POINT=Point`; GDAL reports the half-pixel area overhang). A pixel centered on a whole
degree is the top row (or first column) of the cell south (or east) of it. Latitude spacing is
1″ (30.9 m) everywhere in GLO-30; longitude spacing widens with latitude so ground spacing stays
near 30 m:

| Latitude | 0–50° | 50–60° | 60–70° | 70–80° | 80–85° | 85–90° |
| -------- | ----- | ------ | ------ | ------ | ------ | ------ |
| Longitude spacing | 1″ | 1.5″ | 2″ | 3″ | 5″ | 10″ |

GLO-90 cells are 3″×3″. Where a GLO-90 cell lies north of a GLO-30 cell, their pixel areas leave
a one-row gap; the reverse overlaps.

## Pipeline

The unit of work is one **z9 job tile** (16×16 z13 tiles, 4096×4096 px); 262,144 jobs cover the
globe and run in a process pool. Per job ([`generate.py`](generate.py)):

1. **Select cells** intersecting the job plus a small buffer ([`copernicus.py`](copernicus.py)).
   Longitudes wrap at the antimeridian: a job ending at 180°E also reads the cell at 180°W,
   placed 360° east, so its last pixels interpolate across the line instead of becoming sea
   level. No cells: write the shared sea PNG for all 341 tiles and stop.
2. **Group** the cells by source lattice (a longitude band, or GLO-90) and merge each group into
   a grid on its own lattice, padded past the job edge by the 100-pixel void-fill radius and
   four of its pixels. A grid's extent depends only on its resolution, so every job around a
   cell sees the same data.
   - Cells sharing a resolution are merged by exact pixel copy (same lattice), which keeps
     bilinear interpolation continuous across 1° cell edges instead of clamping at each file's
     edge.
   - Each cell is pasted from a whole-pixel window read; a cell off its group's lattice fails the
     job. `rasterio.merge` computed windows a hair off whole pixels, so GDAL resampled every read
     (about 45 s of a real Alps job, now about 0.2 s).
   - Different lattices are never merged directly: rasterio rounds coarser source windows to
     whole pixels, shifting that data by up to a pixel (~23 m at 60°N).
   - A group's missing nodes (the neighboring band or GLO-90 cell) are resampled from the other
     groups with plain bilinear, so the cell blends with its neighbors only within a pixel of
     their shared edge.
3. **Fill voids.** Any node of a group inside one of its own cells (by whole 1° cells, not file
   extents) that still has no height is a void: source nodata. Voids within 100 source pixels
   (~3 km) of data are interpolated. A larger void **fails the job** rather than being written
   as sea level. Ocean (no cell) is never filled. A node inside another group's cell that the
   resampling left without a height is a void too: on the finer lattice, a GLO-90 cell has
   such nodes below its last row, and at a corner the cell diagonally across reads them.
4. **Warp** each group to the 4096×4096 Web Mercator grid with exact z13 pixel bounds, bilinear,
   and take every pixel from the group whose cell contains it. Each pixel is therefore
   interpolated once, from native data, whatever its neighbors read: resampling all cells onto
   one lattice would interpolate a cell twice in a job that also reads a finer neighbor, and
   not in the job next to it.
5. **Cut** z13 tiles from the grid, then build z12..z9 by 2×2 averaging the float heights (never
   the encoded RGB, whose encoding is not linear). Heights are rounded to the 0.25 m step only
   when each tile is encoded.
6. **Mark** the job done in `<out>/_done/` with its status (`ocean` or the cell count), so
   reruns resume. A job that fails leaves its traceback in `<out>/_failed/` instead, removed once
   a later run completes it.

`overviews` then builds z8..z0 from the z9 tiles by decoding, averaging and re-encoding; missing
children count as sea level. Each zoom's tiles are built in a process pool (`--workers`, default
every CPU) before the next coarser zoom starts.

## Publishing and Updates

There is one production tile tree, at the root of the private `qgc-terrain-assets` bucket
(us-west-2, served only through the CloudFront distribution `E2AZ33YAOTUR6`, no ACLs). It is
updated in place: a generator fix overwrites the affected tiles rather than publishing a second
copy of the ~1.8 TB tree. Test uploads go under a folder instead (`--prefix validation`), which
serves at `https://terrain.assets.qgroundcontrol.com/validation/terrarium/...`.

`upload` (`--production` or `--prefix NAME`, plus a required `--data-version`) runs three steps,
stopping at the first failure:

1. **Tiles:** `aws s3 sync` with a one-day max-age, as `--workers` processes at once (default
   16, or the CPU count if lower), each syncing one `<zoom>/<x>` directory: a single sync is
   held to about 600 tiles a second by one CPU core. A sync that fails (S3 throttling, say) does
   not stop the others: the failed directories are listed and the upload ends there, before the
   invalidation, for a rerun to retry them. The first `--workers` syncs run to the end on
   their own; if every one of them fails, the rest are not started.
   Remote tiles missing locally are deleted only with `--mirror`, which is refused for
   production: a full build writes every key, and a partial one would wipe the rest. A mirror
   runs as one sync of the whole tree, since only that removes remote directories that no
   longer exist locally. The syncs' line per transferred tile is replaced by a count: a
   `[progress]` line a minute with the rate, also while `aws` prints nothing (comparing an
   already uploaded tree), then a `[summary]` line. A dry run is one sync that lists every
   tile, and `aws` failures still print.
2. **CloudFront invalidation** of `<target>/terrarium/*`, waiting until it completes.
3. **Metadata:** `ATTRIBUTION.txt`, then `tilejson.json` with `version` set to `--data-version`
   and the `notice`, both with a five-minute max-age. `tilejson.json` goes last, so the new
   version appears only once everything else is in place.

The order is the safeguard. QGC clears its cached tiles when the data version changes (see
[Required QGC Client Changes](#required-qgc-client-changes)). If CloudFront could still serve
an old tile after the new version is visible, a client would fetch and cache it under the new
version for good. If the invalidation fails or its wait times out, the metadata is not uploaded;
rerun `upload` to finish.

Before anything is uploaded to production, `upload` also refuses:

- **A partial build:** every z9 job must have a done marker, and the z0 tile must be newer than
  the newest one. Overviews of a partial build would replace the world's z0–z8 tiles with mostly
  sea level, and overviews older than the jobs would publish stale low zooms.
- **A version that does not rise:** `--data-version` must be higher than the `version` in the
  live `tilejson.json` (read from S3, not CloudFront). Reusing a version would skip every
  client's cache refresh. Rerunning after a failed invalidation is fine: that run never
  published its version.
- **An unchecked build:** a passing [whole-build check](#whole-build-check) must be newer than
  the overviews, so every tile was checked after the last change.

**Data version:** `MAJOR.MINOR.PATCH` in TileJSON's `version` field, compared numerically. QGC
only checks it for equality, once at startup. Format changes are not updates (see
[Design Decisions](#design-decisions)).

**Every production upload costs every user their downloaded terrain.** QGC treats a version
change as the correction of an error: it deletes its cached tiles and the offline tile sets that
hold them, and downloads nothing again by itself. Publish only to correct an error, not for a
routine improvement.

**Notice:** production uploads require `--notice TEXT`, which QGC shows when it discards its
cached tiles for the new version. Say what was wrong, where and since when, and what to do
(re-plan terrain-following missions; ArduPilot users clear `/APM/TERRAIN`, since updated tiles
never replace vehicle terrain caches). Each upload replaces the notice, so a client that skips a
release never sees the skipped notice: restate any guidance users must still act on in later
notices.

**After an upload**, two checks cover what the steps above take on trust:

- `verify-upload` (`--production` or `--prefix NAME`) compares every tile of the local build
  with the bucket. `aws s3 sync` exiting with 0 is otherwise the only word that the bucket holds
  the build. It lists each `<zoom>/<x>` directory, `--workers` at once (default 16), each in
  its own process, and compares each tile's MD5 with the object's ETag, which for these
  single-part uploads is the MD5 of what S3 stored. It exits nonzero if a tile is missing or
  different, a directory could not be compared, or the build has no tiles. Objects the build
  does not have are counted but do not fail it, including any nested below a tile directory:
  without `--mirror`, a test prefix keeps the tiles of earlier uploads. Run
  it before the instance and its build are gone. It has not been timed on a full build: on a
  laptop, 16 workers listed about 40,000 objects a second and 8 hashed about 26,000 tiles a
  second, which puts a full tree near an hour. Hashing in threads was slower than in one.
- `fetch` downloads the z13 tiles of jobs through CloudFront into a directory of its own
  (`--sample-jobs N` random land jobs, or `--job Z/X/Y`), which `validate` then reads like a
  build. This is the only check of what clients receive, and it needs no local build. A job is
  marked only when all 256 of its tiles arrived, and is downloaded again on every run, since
  its tiles may have been republished. The directory records where it was fetched from
  (`_fetched_from`); one holding other tiles, generated or fetched from another prefix, is
  refused, and `generate` refuses a fetched directory. Fetching named jobs needs none of the
  `terrain` group's packages; sampling and `validate` do.

The first publication (1.0.0, November 2026) had 89,478,485 objects, a complete z0–z13
pyramid with none missing. A fetched sample of 200 land jobs matched the source (80,000 pixels,
worst job mean 0.09 m) and failed the ArduPilot comparison in two Antarctic jobs, both
[expected differences](#expected-differences-between-datasets): an ice shelf, and an offset fit
on nearly flat ice.

**Publishing a fix:**

1. Fix the generator and add a regression test (see [Unit Tests](#unit-tests)).
2. Regenerate, run `overviews`, then `check`, and `validate` the affected areas and a random
   sample.
3. `diff` the new build against the previous one to confirm the fix changed only what it should
   (see [Comparing Builds](#comparing-builds)).
4. Upload to a test prefix and inspect it, then `upload --production` with a higher
   `--data-version` and a notice.
5. `verify-upload --production`, then `fetch` and `validate` a random sample and the fixed jobs.

Missing keys return **403**, not 404: CloudFront's access to the bucket excludes listing.

### Modules

| Module | Purpose |
| ------ | ------- |
| [`tilemath.py`](tilemath.py) | Web Mercator tile bounds and lon/lat conversions; `MAX_ZOOM`, `JOB_ZOOM` (pure Python) |
| [`heights.py`](heights.py) | Sea level and the 0.25 m height step, shared by the encoder and the metadata (pure Python) |
| [`copernicus.py`](copernicus.py) | Cell naming, tile lists, GLO-30/GLO-90 cell map, cell selection |
| [`terrarium.py`](terrarium.py) | Terrarium encode/decode, 0.25 m rounding, height averaging, PNG I/O |
| [`generate.py`](generate.py) | Per-lattice grids, void fill, warp, pyramid, overviews, process pool |
| [`jobs.py`](jobs.py) | Tile paths (`TILES_DIR`), job done markers and failure records, progress lines, the spawned process pool, bounded job scheduling and validation job selection (pure Python) |
| [`validate.py`](validate.py) | Source, ArduPilot and Tilezen checks, their pass/fail thresholds, per-job worker pool |
| [`check.py`](check.py) | Whole-build check of every tile: structure, seams, height jumps |
| [`compare.py`](compare.py) | Tile-by-tile comparison of two builds |
| [`stats.py`](stats.py) | Tile count and size report per zoom |
| [`ardupilot.py`](ardupilot.py) | Independent numpy reader for ArduPilot's SRTM1 `.hgt` cells |
| [`metadata.py`](metadata.py) | `tilejson.json` and `ATTRIBUTION.txt` contents |
| [`upload.py`](upload.py) | `aws` commands for tile sync, CloudFront invalidation and metadata; cache policy; comparison of the build with the bucket |
| [`published.py`](published.py) | Download of published jobs for validation (pure Python) |
| [`cli.py`](cli.py) | `generate`, `overviews`, `validate`, `stats`, `check`, `diff`, `upload`, `verify-upload`, `fetch` subcommands |

## Safeguards Against Known Terrain Bugs

ArduPilot's terraingen shipped several conversion bugs that put wrong terrain on vehicles
([#15252](https://github.com/mavlink/qgroundcontrol/issues/15252)). Each class and how this
pipeline handles it, plus one class this pipeline had itself (the antimeridian):

| Bug class | Risk here | Prevention | Caught by |
| -------------- | --------- | ---------- | --------- |
| Land written as 0 m after an ocean tile (state leaking between tiles) | Missing cells or gaps read as ocean | Each job starts from fresh arrays in its own process; GLO-90 fills GLO-30's gaps; coverage is by whole cells | Unit tests; source check; ArduPilot land-as-sea count; `check` seams on every tile |
| Voids written as 0 m | Source nodata becomes sea level | Voids interpolated; unfillable voids fail the job | Unit tests (small void filled, large void fails, ocean untouched); `check` seams on every tile |
| Wrong interpolation at 1° cell edges | Clamping at each file's edge | Cells of one lattice merged into one grid per job | Unit test (exact ramp across borders); source check samples cell borders |
| Land written as 0 m along the antimeridian (found in this pipeline, fixed) | The cell across 180° never read, so the last pixels had no data on one side | Cell selection wraps longitudes; that cell is placed 360° away | Unit test (exact ramp up to 180°E); `taveuni-180e`/`taveuni-180w` sample areas; `check` seams across 180° |
| Horizontal drift from two-step offset math | Misregistered pixels, worse at high latitude | GDAL does all georeferencing from exact tile bounds; mixed lattices warped, not merged | Unit tests (exact ramp across a longitude band); source check; ArduPilot offset |
| Old bad data indistinguishable from fixed data | Stale tiles in CloudFront and client caches | Data version in `tilejson.json`, required to rise and published only after the CloudFront invalidation completes; QGC clears its tile cache when the version changes and shows the required notice | `upload` order, version and notice tests |

## Validation

`terrain_tiles.py validate` checks completed jobs and exits nonzero on any problem. Run it on
the sample areas before a global run, on a random sample of jobs before uploading to
production, and on a `fetch`ed sample of the published tiles after it (see
[Publishing and Updates](#publishing-and-updates)):

- No option validates every completed job; `--sample-jobs N` validates N random land jobs
  (reproducible with `--seed`; ocean jobs have nothing to compare); `--job Z/X/Y` (repeatable)
  validates specific jobs.
- Each worker decodes and checks one job at a time and only the result rows are kept, so memory
  stays around 1–1.5 GB per worker regardless of job count. `--workers N` (default 1) validates N
  jobs at once, each in its own process; the checks mostly wait on downloads, so this divides the
  wall time of a `--sample-jobs` run by about N. Source samples are seeded by `--seed` and the
  job, so results do not depend on the worker count.
- A job whose tiles cannot be read, or a source or ArduPilot check that fails outright (e.g. a
  download that outlasts its retries), is reported as a problem for that job and the run
  continues; a failed Tilezen check only prints a warning. Downloads (`common.net`) retry
  connection errors, timeouts and 5xx, 408 and 429 responses; other HTTP errors fail at once.

1. **Copernicus source (correctness of our pipeline).** Decoded z13 pixels against a
   point-bilinear sampler written independently of the generator: it reads the 2×2 source
   pixels around each pixel center directly, crossing into the east/south neighbor cell at
   edges. Each job gets exactly `--samples` samples (default 400): half within two pixels of
   the 1° cell borders it crosses, the rest uniform (all uniform if it crosses none). z13 pixels
   are finer than the source everywhere, so the expected error is the rounding alone: mean
   ~0.06 m, max 0.125 m. Jobs on a spacing band or GLO-90 border show a few meters, up to ~15 m,
   because the sampler leaves out neighbors on a different lattice. **Fails above 50 m**, which
   only a pipeline bug produces.
2. **ArduPilot AW3D30 (independent dataset).** Every pixel of the job against ArduPilot's SRTM1
   cells from `terrain.ardupilot.org` (JAXA AW3D30 repackaged as `.hgt`), read by a plain-numpy
   pixel-is-point sampler that shares no georeferencing code with the generator. Reports bias,
   land written as sea, pixels more than 50 m too low (the unsafe direction), and a least-squares
   horizontal offset in meters, reported as `n/a` on terrain too planar to tell a shift from a
   vertical bias. Too-low pixels are only judged where the slope is under 0.5; on
   steeper ground the datasets' horizontal offset alone produces such differences. **Fails** if
   land-as-sea exceeds 1% of land, too-low exceeds 5% of gentle land, or the offset exceeds
   40 m.
3. **Tilezen (informational).** Sub-pixel offset of the dataset GeoMap read before these tiles,
   on the most rugged z13 tiles: how far terrain moved when the client switched.

### Whole-build Check

`validate` measures accuracy on a sample of jobs. `check` reads **every** tile, so a fault in a
job the sample missed cannot reach an upload; a production upload requires a passing check newer
than the overviews. Modeled on the tools ArduPilot added after the terraingen bugs
(`offline_check.py`, `find_steep.py`), it reports:

- **Structure:** each tile of a completed job and every parent of an existing tile exists, is a
  readable 256×256 RGB PNG, has heights on the 0.25 m steps within −500..9000 m, and is the
  shared sea PNG if it is all sea.
- **Seams:** at every tile boundary, including between independently generated jobs and across
  the antimeridian, the mean jump across the boundary must stay within 3× the mean step beside it
  (+0.5 m for rounding). A seam is reported with that mean jump. Real terrain is as steep across a boundary as beside it; a misplaced,
  stale or zeroed tile is not.
- **Jumps:** neighboring pixels more than 1,000 m apart (or 2× the pixel's ground size at coarse
  zooms, where pixels average large areas), inside a tile and across its east and south edges.
  A jump is reported with the largest and the number of pixel pairs over the limit.
- **Holes:** at z13, up to four sea-level pixels enclosed by land 25 m or higher: land the
  generator gave no height. The jump limit only sees these above 1,000 m. Pixels within two
  of a tile's edge are not judged.

Findings that are in the source rather than made by the generator are listed in
[`accepted_findings.txt`](accepted_findings.txt) (`--accepted`), each up to the size it was
reviewed at: `check` prints them as `accepted:` and passes with them. Anything larger, new, or
of another kind in the same tile still fails; so does one more pair over the jump limit in a
tile whose jumps are listed, and a jump to a neighbor where only jumps inside the tile are.
On a whole build that passes it also names the accepted findings that no longer occur, which
should then leave the list.

Add a finding only after `validate --tile Z/X/Y` reports it as in the source. That compares
every pixel a finding was decided from (each pair of a jump, the two lines on each side of a
seam, the 5×5 neighborhood of each pixel of a hole) with the height the source gives that very
pixel: the bilinear sample at a z13 pixel's center, and for a coarser pixel the mean over the
z13 pixels it covers. A finding within 1 m is in the source; a generator fault is off by the
size of the finding. A passing `validate --job` is not enough: it samples 400 of a job's 16.7M
z13 pixels, so it can miss a few of them, and it never reads a coarser tile.

The first global build (November 2026) had 46: 38 jumps in the highest ranges and on steep
islands, and 8 seams along field or forest edges in flat country and at island coasts. It also
had the one fault the list must never hold: two pixels of land at 0 m at each corner where one
GLO-90 cell meets three GLO-30 cells, fixed in the generator. `validate --tile` put the pixels
behind all 46, the 330 pairs of the jumps included, within 0.19 m of the source, and those of
the four corner tiles 1,523 to 2,725 m from it. A scan of that build's 27.8M land tiles with
the hole rule found three of those four corners and nothing else; the fourth lies in the two
pixels at a tile's edge that the rule does not judge.

Overview tiles with missing children (a partial build, filled with sea level by design) get the
structural checks only. Each job reads the edge tiles of its east and south neighbors, so memory
stays per job. It costs about 1.5 ms of CPU per tile (measured on the sample areas), so roughly
40 minutes on 64 vCPUs for a full build. On the sample areas the check passes, and it caught each
of three faults planted in real tiles (two swapped z13 tiles, a z13 tile zeroed on land, a z12
tile copied from another continent) on all four sides.

### Comparing Builds

`diff --out NEW --against OLD` compares two local builds tile by tile: per zoom, how many tiles
are identical, changed (with the largest height change), added, removed or unreadable, then the
largest changes. An unreadable tile counts as changed instead of stopping the run; `check` says
why. `--list FILE` streams the changed and added tile paths to a file, which is what an upload
of only the changes would send (see [Open Items](#open-items)). Both builds must be local; the
previous one is gone once its instance is, so keep its volume or sync it down before
regenerating.

### Expected Differences Between Datasets

- **~8–20 m horizontal offset, mostly north–south.** Copernicus sits about 0.3–0.45 of a 1″
  pixel north of both AW3D30 and Tilezen. Comparing the raw Copernicus cells to AW3D30 on their
  native grids, with none of this code involved, shows the same offset, so it is a property of
  the datasets, not the pipeline.
- **A few meters of bias.** Different sensors and epochs (TanDEM-X radar 2011–2015, JAXA
  optical stereo 2006–2011).
- **Tens of meters on cliffs, coastlines, snow and ice.** Raw Copernicus is more than 50 m below
  AW3D30 on up to 3.3% of gentle land above 5,000 m near Everest (radar penetration into snow,
  glacier change, AW3D30 void fill), but under 0.2% below 5,000 m. Hence the 5% limit for
  too-low pixels; real failures are far above it.
- **Sea level on Antarctic ice shelves.** Copernicus gives 0 m over parts of floating ice
  shelves where AW3D30 has the ice surface. In job 9/126/408 (72.5°S 91°W) that is 2.4% of
  AW3D30's land, typically 17 m and at most 64 m high, which fails the land-as-sea limit. The
  tiles there match the source to 0.12 m, so only another source could change it. How much of
  the Antarctic coast this covers has not been measured.
- **An offset over the limit on flat ice.** Job 9/234/408 (72.5°S 15°W) fits a 50 m offset
  while its heights agree with AW3D30 (median −1.5 m, 99% within 11 m): the surface slopes
  0.12 m per pixel, too little for the fit to mean much.

Run against tiles from the first version of this pipeline, which treated GLO-30's missing cells
as ocean, the validator flagged the Aragats job: 97.6% of its land written as sea.

### Sample Areas

`generate --area all` builds 17 jobs covering:

| Area | Covers |
| ---- | ------ |
| `alps`, `everest`, `aconcagua` | High relief, each hemisphere, high-altitude snow and ice |
| `sf-coast` | Coastline and open ocean |
| `kansas` | Flat plains |
| `jotunheimen`, `svalbard` | 2″ and 3″ longitude bands, fjords, glaciers |
| `oslo-60n` | A job spanning the 1.5″/2″ band boundary |
| `aragats` | Inside a GLO-90 gap-fill cell |
| `armenia-40n` | GLO-90 north of GLO-30, where the pixel areas leave a gap to fill |
| `caucasus-42n` | GLO-30 north of GLO-90, where the pixel areas overlap |
| `taveuni-180e`, `taveuni-180w` | Land crossed by the antimeridian: the jobs either side of 180° |

## Size and Cost Estimates

For a full z0–z13 build. These are planning estimates for the infrastructure sign-off in
[#15090](https://github.com/mavlink/qgroundcontrol/issues/15090); measure a trial run on the
real instance before relying on the run time.

### Size

Mean tile sizes measured on the sample areas (`stats`) at Pillow's `optimize=True`; tiles are
now written at zlib level 6, about 4% larger. The samples are land-heavy and mountainous, so
these are upper estimates; flat land and ice compress better.

| Zoom | 13 | 12 | 11 | 10 | 9 |
| ---- | -- | -- | -- | -- | - |
| Mean land tile | 37 KB | 48 KB | 61 KB | 74 KB | 84 KB |
| Land tiles (approx.) | 32.5M | 8.1M | 2.0M | 0.5M | 0.13M |
| Total | 1,190 GB | 390 GB | 125 GB | 37 GB | 11 GB |

z13 tiles compress best because they upsample the ~30 m source. "Land tiles" are tiles touching
a Copernicus cell (8.1M at z12, counted; the other zooms scale by 4). Web Mercator stretches
Greenland and Antarctica, so this is about half of each zoom.

| | Amount |
| --- | ------ |
| Objects, z0–z13 | 89.5M (every key exists, ocean included) |
| Land tiles | ~1.75 TB |
| Ocean tiles | ~46M × 757 B ≈ 35 GB |
| Total | **~1.8 TB** |

### Cost

AWS list prices assumed (S3 and CloudFront checked October 2026, EC2 November 2026; check again
before a run): S3 Standard us-west-2 $0.023/GB-month and $0.005 per 1,000 PUT; c7gd.16xlarge
in us-west-2 $2.903/hour (64 vCPU, 128 GiB, 2×1.9 TB NVMe); CloudFront $0.085/GB and $0.01
per 10,000 HTTPS requests beyond the always-free 1 TB and 10M requests a month. The instance
runs in us-west-2, next to the bucket, so the upload crosses no region.

| One-time | Basis | Cost |
| -------- | ----- | ---- |
| S3 PUT requests | 89.5M objects | ~$450 |
| Transfer to the bucket | Same region (us-west-2) | $0 |
| Reading Copernicus | AWS Open Data in eu-central-1, not requester-pays | $0 |
| EC2 c7gd.16xlarge, generation | ~11 hours, projected (see below) | ~$32 |
| EC2 c7gd.16xlarge, upload | Not measured yet; 40 hours with a single sync | up to ~$116 |
| **Total** | | **~$480–600** |

| Ongoing | Basis | Cost |
| ------- | ----- | ---- |
| S3 storage | ~1.8 TB | ~$41/month |
| CloudFront within the free tier | ≤ 1 TB and ≤ 10M requests a month | $0 |
| CloudFront beyond the free tier | Per 1M z13 tile requests (~37 GB) | ~$4 |

Requests run out before bytes: 10M free requests is about 370 GB of z13 tiles.

**Run time.** Measured in November 2026 on a c7gd.16xlarge (64 vCPU Graviton3) in us-west-2
with Pillow 13.0.0, on 455 jobs over central Europe:

- **Generation** is bound by PNG encoding, not by source reads. Reading and warping a land job
  took under 5 CPU-seconds, also from us-west-2. Its 341 tiles took 86 more at Pillow's
  `optimize=True`, the setting then in use: about 40 land jobs a minute, some 50 hours for the
  ~127k land jobs. At zlib level 6 (`terrarium.PNG_COMPRESS_LEVEL`) a tile encodes in 43 ms
  instead of 269 ms for 3.7% more bytes, which projects to about 20 CPU-seconds a land job and
  11 hours. That projection, and the time of the ocean jobs, are not measured yet.
- **Upload:** one `aws s3 sync` managed 625 tiles a second with
  `s3.max_concurrent_requests` at 256, using one CPU core fully while the other 63 idled: 40
  hours for 89.5M objects. `upload` therefore runs `--workers` syncs at once. Their combined
  rate is not measured yet, and S3 may throttle a prefix above about 3,500 PUTs a second until
  it has scaled.

Run a small `--bbox` and upload it to a test prefix before a global run, and read both rates
from the `[progress]` lines.

**Disk.** Tiles are written locally, then uploaded, so the run needs ~1.8 TB of scratch.
A c7gd.8xlarge (1.9 TB NVMe, ~$1.68/hour) is too tight; use a c7gd.16xlarge. Uploading in
batches and deleting is not an option: a production upload takes one complete local build.

For comparison, the original #15090 estimate (z12, full precision) was 22.4M objects, ~$112 in
PUT fees and ~400 GB.

## Unit Tests

[`../tests/test_terrain.py`](../tests/test_terrain.py) (stdlib only) covers tile math, cell
naming and selection, GLO-90 gap filling in the cell map, bounded job scheduling, the CLI's
argument checks, the upload targets, cache policy, publish order and production checks, the
comparison of a build with the bucket (missing, changed and extra objects, a failed listing),
and the fetch of published jobs (marked only when complete, downloaded again on a rerun,
refused where other tiles are);
[`../tests/test_net.py`](../tests/test_net.py) covers the download retry policy. [`../tests/test_terrain_pipeline.py`](../tests/test_terrain_pipeline.py) needs the
`terrain` group and skips without it. Its core tests write small synthetic Copernicus-style
cells holding a **linear height ramp** in lon/lat: bilinear interpolation reproduces a linear
field exactly, so every generated pixel must equal the analytic ramp at its center. That checks
mosaic, lattice alignment, warp and Mercator math together, with no network. Cases:

- Same-resolution cells: exact across 1° borders.
- Same-resolution merge: reads only whole-pixel windows and matches `rasterio.merge` bit for bit
  on bounds where its windows are fractional; a cell off the lattice is rejected.
- Cells in two longitude bands: exact across the band boundary, and a job's heights do not
  change when the cells it buffers include another lattice (checked on a nonlinear field, which
  a ramp cannot do).
- GLO-90 beside GLO-30: the lattice gap is filled, never sea, also at a corner where one
  GLO-90 cell meets three GLO-30 cells.
- Missing cells stay sea level, and void filling never spreads land into them.
- Small voids are interpolated; unfillable voids fail the job.
- Rounding: nearest 0.25 m step, error at most half a step, no bias; near-zero tiles become sea.
- The validation sampler interpolates across east and south cell edges; source samples match the
  requested count, and a job with none to compare is reported instead of crashing.
- A broken worker pool counts every unfinished job as failed; in `validate`, `check` and `diff`
  a failing or broken worker is reported as a problem instead of ending the run.
- A failed job keeps its worker's traceback until a rerun completes it, and is listed in the
  run's summary; the tile sync prints a count instead of a line per tile. Progress lines keep
  coming while every job is still running and while the sync prints nothing.
- The tile sync runs one process per tile directory and finishes the others when one fails,
  withholding the invalidation; it stops early only when every sync of the first batch
  fails, and syncs the whole tree in one process for a mirror.
- `--retries` reruns only the failed jobs and those a broken worker pool left, the jobs in
  flight when it broke last and without a failure record, and stops counting a job as failed
  once an attempt completes it. A failure record that cannot be written or removed does not
  end the run.
- Validation gates: each source and ArduPilot threshold at and past its limit, a planted
  land-as-sea block found by the ArduPilot comparison, and the exit status that follows; the
  ArduPilot cell cache keeps downloads and 404s on disk and raises other HTTP errors.
- `check`, `stats` and `diff` run with rasterio unavailable.
- The antimeridian: a job ending at 180°E matches the ramp exactly up to its last pixel, the
  validation sampler interpolates across 180°, and `check` finds a seam planted across it.
- The whole-build check: each structural fault is reported; seams are flagged only when the jump
  dwarfs the steps beside it (not on steep real slopes); planted faults (missing tile, seam
  inside a job, seam between jobs, jump, missing parent) are found and block the passed marker;
  partial-build overviews are not flagged. Sea-level holes are found below the jump limit and
  told from coasts, bays and channels; accepted findings pass up to their size and only for
  their kind, a jump only with the pairs it was reviewed with. A finding the source has (a
  cliff averaged into a z9 tile) is told from one the generator made (plateau pixels written
  as sea level) by its own pixels. `diff` counts identical, changed, added, removed and
  unreadable tiles and streams the changed and added ones to the list file.
- Encoding round trip, clamping, averaging heights not RGB, pyramid placement, overviews,
  TileJSON contents, offset fit recovery, and `.hgt` parsing.

```bash
cd tools && uv run --group test --group terrain pytest -q tests/test_terrain.py tests/test_terrain_pipeline.py
```

## Running

```bash
TT="uv run --project tools --group terrain python tools/terrain_tiles.py"
$TT generate --out build/terrain --area all
$TT validate --out build/terrain
$TT validate --out build/terrain --sample-jobs 200 --workers 16   # After a global run
$TT validate --out build/terrain --tile 13/6033/3419 --workers 16 # Is this check finding in the source?
$TT overviews --out build/terrain
$TT stats --out build/terrain
$TT check --out build/terrain                         # Every tile; required for production
$TT diff --out build/terrain --against build/terrain-previous --list changed.txt
$TT upload --out build/terrain --prefix validation --data-version 0.1.0 --profile qgc-terrain --dryrun
$TT upload --out build/terrain --production --data-version 1.0.0 --notice "Initial terrain data" --profile qgc-terrain --dryrun
$TT verify-upload --out build/terrain --production --profile qgc-terrain   # Is the build in the bucket?
$TT fetch --out build/published --sample-jobs 200                          # What clients get
$TT validate --out build/published --workers 8
```

- Run the global `generate --all` on EC2. From us-west-2 a land job's source reads and warp
  took under 5 s, so the instance need not be in eu-central-1 next to the source buckets; from
  a home connection a job can take 10–100 s.
- `generate` spawns its workers instead of forking them (still the Linux default on Python
  3.12): a worker forked while the progress thread prints could inherit a held lock and hang.
- GDAL's block cache is capped at 512 MB per process (`GDAL_ENV`); its default, 5% of physical
  RAM, would be multiplied by every pool worker.
- A source read that stalls (no connection within 30 s, or under 1 byte/s for 60 s) fails its job
  instead of hanging the run; GDAL's defaults never time out. Rerun to retry it.
- `check`, `stats` and `diff` need only numpy and Pillow, not rasterio.
- Generation is resumable: rerunning skips jobs with a done marker (`--force` regenerates).
  A build started before a change to `terrarium.PNG_COMPRESS_LEVEL` needs `--force`: `check`
  rejects all-sea tiles that are not byte-identical to the current shared one.
  Failed jobs leave no marker and are retried on the next run.
- `--retries N` reruns the failed jobs, and those a crashed worker left unrun, up to N more
  times in a new worker pool, each after a 30-second pause, so an unattended run survives a
  stalled source read or a worker killed for memory. The jobs queued or running when a pool
  broke are all named and retried last: one of them may have killed its worker. A job that fails
  every attempt (an unfillable void) still fails the run, and a `[done]` line gives the total.
- `generate` prints a line per job, a `[progress]` line a minute (jobs done as land, ocean,
  skipped and failed, and land jobs per minute, which set the pace), also while no job
  finishes, then a `[summary]` line and
  the failed jobs. A record still in `<out>/_failed/` after a rerun that attempted its job
  means the job failed again. Nothing is written to a log file: pipe long runs through `tee`.
- `validate` caches tile lists in `<out>/_source/` and ArduPilot cells (~10 MB each) in
  `<out>/_reference/ardupilot/`.
- Always `--dryrun` an upload first: it lists the tiles to upload and, with `--mirror`, the
  tiles to delete. A dry run skips the CloudFront invalidation.
- For a full upload, set `--workers` (see [Size and Cost Estimates](#size-and-cost-estimates)).

## Open Items

- Confirm the Copernicus licence attribution wording (`metadata.ATTRIBUTION_NOTICES`).
- Global-run disk: ~1.8 TB of output needs a ≥ 3.8 TB instance (c7gd.16xlarge), since a
  production upload takes one complete local build.
- The validation sampler leaves out neighbors on a different lattice at band and GLO-90 edges
  (renormalizing the rest), so it is approximate within one source pixel of those lines.
- Upload only changed tiles. Regenerated tiles are newer than their S3 copies, so `aws s3 sync`
  re-uploads every one of them, even byte-identical ones: ~$450 in PUTs for a full
  regeneration. `diff --list` already produces the changed and added tiles against a local copy
  of the previous build; what remains is uploading from that list (or comparing local MD5s with
  S3 ETags, which needs no previous build).
- Enable S3 versioning on the bucket, with previous versions expiring after ~30 days, so an
  update can be rolled back. Only objects an update changed keep an extra copy.
- Confirm the uploading identity (and the EC2 instance role) may create CloudFront invalidations
  on `E2AZ33YAOTUR6`.
- Make the [Required QGC Client Changes](#required-qgc-client-changes) before switching QGC to
  these tiles.
