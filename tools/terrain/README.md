# Terrain Tiles

`tools/terrain/` builds QGC's elevation tiles, served at
`https://terrain.assets.qgroundcontrol.com/terrarium/{z}/{x}/{y}.png`
([#15090](https://github.com/mavlink/qgroundcontrol/issues/15090)). The entry point is
[`../terrain_tiles.py`](../terrain_tiles.py).

The tiles serve three consumers, and the third drives the format:

- **GeoMap display:** the 3D terrain surface, through `TerrariumTileFetcher`.
- **Mission planning:** terrain heights at coordinates and along paths, through `TerrainElevation`
  (`src/Terrain`), which reads the z13 tiles.
- **Vehicle terrain:** `TerrainProtocolHandler` answers ArduPilot's `TERRAIN_REQUEST` with
  `TERRAIN_DATA` sampled from these tiles
  ([#15252](https://github.com/mavlink/qgroundcontrol/issues/15252)). The vehicle caches that data
  on its SD card, and this is the only way these tiles reach a vehicle.

## Output Format

| Property | Value |
| -------- | ----- |
| Projection | Web Mercator (EPSG:3857) slippy tiles, `y` increasing southward |
| Zooms | z0–z13; a z13 pixel is 19 m at the equator, 13.5 m at 45° |
| Tile | 256×256 RGB PNG, terrarium encoding: `height = R*256 + G + B/256 - 32768` m |
| Pixel convention | Pixel `(px, py)` covers `[px, px+1) / 256` of its tile; its value is the height at the pixel center |
| Height step | Rounded to the nearest 0.25 m |
| Heights | Copernicus DSM (surface incl. canopy, buildings, snow and ice), meters above the EGM2008 geoid |
| Ocean | Exactly 0 m; all-ocean tiles share one byte-identical 757-byte PNG |
| Metadata | Next to `terrarium/`: `ATTRIBUTION.txt` and `tilejson.json` (TileJSON 3.0.0 with the data `version` and an update `notice`, plus `encoding`, `height_step_m`, `sea_level_m`, `vertical_datum`, `surface`) |

## Running

You need `uv`, the `terrain` dependency group, and, for uploads, the AWS CLI with write access to
the bucket and permission to create CloudFront invalidations. `rasterio` ships wheels only for
macOS 15+, glibc 2.28+ and Windows; elsewhere it builds from source against GDAL. `check`, `stats`
and `diff` do not use it. Run any command with `--help` for its options.

```bash
TT="uv run --project tools --group terrain python tools/terrain_tiles.py"

# Build and verify a sample
$TT generate --out build/terrain --area all
$TT validate --out build/terrain

# Full build
$TT generate --out build/terrain --all --retries 2
$TT overviews --out build/terrain
$TT check --out build/terrain                              # Every tile; required for production
$TT validate --out build/terrain --sample-jobs 200 --workers 16
$TT validate --out build/terrain --tile 13/6033/3419       # Is a check finding in the source?
$TT stats --out build/terrain
$TT diff --out build/terrain --against build/terrain-previous --list changed.txt

# Publish (dry run first; then drop --dryrun)
$TT upload --out build/terrain --prefix validation --data-version 0.1.0 --profile qgc-terrain --dryrun
$TT upload --out build/terrain --production --data-version X.Y.Z \
    --notice "What was wrong and what to do" --profile qgc-terrain --dryrun

# Verify what was published
$TT verify-upload --out build/terrain --production --profile qgc-terrain
$TT fetch --out build/published --sample-jobs 200
$TT validate --out build/published --workers 8
```

- Run a full build on EC2 (see [Size and Cost Estimates](#size-and-cost-estimates)). Run it in
  us-west-2, next to the bucket; it does not need to be next to the source buckets in
  eu-central-1. From a home connection a job can take 10–100 s.
- Nothing is written to a log file, so pipe long runs through `tee`.
- Generation resumes: a rerun skips jobs with a done marker in `<out>/_done/` and retries failed
  ones, whose tracebacks are in `<out>/_failed/`. A source read that stalls fails its job.
- `--retries N` reruns failed jobs, and those a crashed worker left unrun, up to N more times.
- Use `--force` to regenerate, and always after changing `terrarium.PNG_COMPRESS_LEVEL`: `check`
  rejects all-sea tiles that are not byte-identical to the current shared one.
- `validate` caches tile lists in `<out>/_source/` and ArduPilot cells (~10 MB each) in
  `<out>/_reference/ardupilot/`.

## Publishing and Updates

> **Warning:** there is one production tile tree, and it is overwritten in place. Every production
> upload with a new version also costs every user their downloaded terrain: QGC deletes its cached
> tiles and the offline tile sets holding them, and downloads nothing again by itself. Publish only
> to correct an error, never for a routine improvement.

The tree is at the root of the private `qgc-terrain-assets` bucket (us-west-2), served only through
the CloudFront distribution `E2AZ33YAOTUR6`, without ACLs. A second copy is not kept (~1.8 TB).
Test uploads go under a folder (`--prefix validation`, one lowercase path segment), served at
`https://terrain.assets.qgroundcontrol.com/validation/terrarium/...`.

`upload` runs three steps and stops at the first failure:

1. **Tiles:** `aws s3 sync` with a one-day max-age, `--workers` processes at once (default 16, or
   the CPU count if lower), one per `<zoom>/<x>` directory. Failed directories are listed, and a
   rerun retries them. Remote tiles missing locally are deleted only with `--mirror`, which is
   refused for production.
2. **CloudFront invalidation** of `<target>/terrarium/*`, waiting until it completes.
3. **Metadata:** `ATTRIBUTION.txt`, then `tilejson.json` with `version` (`--data-version`) and the
   `notice`, both with a five-minute max-age.

The order matters. If CloudFront could still serve an old tile once the new version is visible, a
client would cache it under the new version for good. So if the invalidation fails or times out, no
metadata is uploaded; rerun `upload` to finish.

A production upload is also refused without:

- **A complete build:** every z9 job done, and the z0 tile newer than the newest job. Otherwise the
  world's low zooms would be replaced by mostly sea level, or stale ones.
- **A higher version:** above the `version` in the live `tilejson.json` (read from S3). A reused
  version would skip every client's refresh.
- **A passing [check](#whole-build-check)** newer than the overviews.
- **`--notice TEXT`**, which QGC shows when it discards its cache.

**Data version** is `MAJOR.MINOR.PATCH`. QGC only compares it for equality, once at startup. A
format change is not a version update (see [Design Decisions](#design-decisions)).

**Notice:** say what was wrong, where and since when, and what to do (re-plan terrain-following
missions; ArduPilot users clear `/APM/TERRAIN`). Each upload replaces the notice, so restate in
later notices any guidance users must still act on.

**After an upload**, run both of these:

- `verify-upload` compares every local tile's MD5 with the object's ETag (`aws s3 sync` exiting 0
  is otherwise the only evidence). Extra remote objects are counted but do not fail it. Run it
  before the instance and its build are gone; a full tree takes an estimated hour.
- `fetch` downloads the z13 tiles of jobs through CloudFront (`--sample-jobs N` or `--job Z/X/Y`)
  into a directory of its own, for `validate`. This is the only check of what clients receive.

**Publishing a fix:**

1. Fix the generator and add a regression test (see [Unit Tests](#unit-tests)).
2. Regenerate, run `overviews`, then `check`, and `validate` the affected areas and a random sample.
3. `diff` against the previous build to confirm only the intended tiles changed.
4. Upload to a test prefix and inspect it, then `upload --production` with a higher version and a
   notice.
5. `verify-upload --production`, then `fetch` and `validate` a random sample and the fixed jobs.

## Validation

`validate` checks completed jobs for accuracy and exits nonzero on any problem. Run it on the
sample areas before a global run, on a random sample before a production upload, and on a `fetch`ed
sample after it. Without `--job` or `--sample-jobs` it validates every completed job. Each worker
needs about 1–1.5 GB of memory (`--workers`, default 1).

| Check | Compares | Fails when |
| ----- | -------- | ---------- |
| Copernicus source | `--samples` z13 pixels per job (default 400), half near 1° cell borders, against a bilinear sampler independent of the generator | Error above 50 m |
| ArduPilot AW3D30 | Every pixel against ArduPilot's SRTM1 cells from `terrain.ardupilot.org` | Land written as sea > 1% of land; pixels more than 50 m too low > 5% of land with slope < 0.5; horizontal offset > 40 m |
| Tilezen | Sub-pixel offset on rugged tiles | Never (informational) |

In the source check, expect a mean around 0.06 m and a max of 0.125 m (rounding only). Jobs on a
spacing-band or GLO-90 border show up to ~15 m, because the sampler leaves out neighbors on a
different lattice.

### Whole-build Check

`validate` samples; `check` reads **every** tile, so a fault in an unsampled job cannot reach
production. It reports:

- **Structure:** every tile of a completed job and every parent exists, is a readable 256×256 RGB
  PNG on 0.25 m steps within −500..9000 m, and is the shared sea PNG if all sea.
- **Seams:** at every tile boundary, including between jobs and across the antimeridian, a mean jump
  above 3× the mean step beside it (+0.5 m).
- **Jumps:** neighboring pixels more than 1,000 m apart (or 2× the pixel's ground size at coarse
  zooms).
- **Holes:** at z13, up to four sea-level pixels enclosed by land 25 m or higher (pixels within two
  of a tile edge are not judged).

Overview tiles with missing children get the structure checks only. A full build takes roughly 40
minutes on 64 vCPUs.

Findings that are in the source are listed in [`accepted_findings.txt`](accepted_findings.txt)
(`--accepted`; its header gives the line format). Each is accepted only up to the size it was
reviewed at, and `check` names entries that no longer occur so you can remove them.

**Add a finding only after `validate --tile Z/X/Y` reports it as in the source.** That compares
every pixel behind the finding with the source height of that very pixel (within 1 m). A passing
`validate --job` is not enough: it samples 400 of 16.7M pixels and never reads coarser tiles.

### Comparing Builds

`diff --out NEW --against OLD` compares two local builds tile by tile and reports identical,
changed, added, removed and unreadable tiles per zoom. `--list FILE` writes the changed and added
paths. Keep the previous build (its volume, or a synced copy) before regenerating.

### Expected Differences Between Datasets

These come from the datasets, not the pipeline:

- **~8–20 m horizontal offset, mostly north–south**, between Copernicus and both AW3D30 and Tilezen.
- **A few meters of bias** (different sensors and epochs).
- **Tens of meters on cliffs, coastlines, snow and ice.** Above 5,000 m Copernicus is more than 50 m
  below AW3D30 on up to 3.3% of gentle land; below that, under 0.2%.
- **Sea level on Antarctic ice shelves.** Copernicus gives 0 m over parts of floating shelves. Job
  `9/126/408` fails the land-as-sea limit for this reason, though its tiles match the source.
- **An offset over the limit on flat ice.** Job `9/234/408` fits a 50 m offset although its heights
  agree with AW3D30: the surface is too flat for the fit to mean much.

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
| `taveuni-180e`, `taveuni-180w` | Land on both sides of the antimeridian |

## Size and Cost Estimates

Planning estimates for a full z0–z13 build. Run a small `--bbox` build and upload it to a test
prefix first, and read the rates from the `[progress]` lines.

| | Amount |
| --- | ------ |
| Objects | 89.5M (every key exists, ocean included) |
| Land tiles | ~1.75 TB |
| Ocean tiles | ~35 GB |
| Total size | **~1.8 TB** |
| Disk | ~1.8 TB, all at once: a production upload takes one complete local build |
| Instance | c7gd.16xlarge (64 vCPU, 128 GiB, 2×1.9 TB NVMe, $2.903/hour); a c7gd.8xlarge's 1.9 TB is too tight |
| Generation time | ~11 hours (projected, not measured) |
| Upload time | Not measured with parallel syncs; a single sync took 40 hours. S3 may throttle above ~3,500 PUTs/s until it has scaled |

| Cost (AWS list prices, late 2026; recheck) | |
| --- | --- |
| One-time: S3 PUT requests | ~$450 |
| One-time: EC2 generation and upload | ~$32 and up to ~$116 |
| One-time total | **~$480–600** (reading Copernicus and same-region transfer are free) |
| Monthly: S3 storage | ~$41 |
| Monthly: CloudFront | Free up to 1 TB and 10M requests; then ~$4 per 1M z13 tile requests. Requests run out first |

## Source Data

[Copernicus DEM](https://registry.opendata.aws/copernicus-dem/) on AWS Open Data, read over HTTPS as
Cloud Optimized GeoTIFFs:

- **GLO-30** (`copernicus-dem-30m`, eu-central-1): 26,450 1°×1° cells.
- **GLO-90** (`copernicus-dem-90m`) fills the 25 cells GLO-30 omits (Armenia, Azerbaijan and their
  borders). Without it those mountains would be written as sea level.
- Cells absent from both `tileList.txt` files are ocean. Inside a cell, ocean is 0 m, not nodata.

Pixel centers sit on whole multiples of the resolution (GeoTIFF `AREA_OR_POINT=Point`). A pixel
centered on a whole degree belongs to the cell south (top row) or east (first column) of it.
Latitude spacing is 1″ everywhere in GLO-30; longitude spacing widens with latitude:

| Latitude | 0–50° | 50–60° | 60–70° | 70–80° | 80–85° | 85–90° |
| -------- | ----- | ------ | ------ | ------ | ------ | ------ |
| Longitude spacing | 1″ | 1.5″ | 2″ | 3″ | 5″ | 10″ |

GLO-90 cells are 3″×3″.

The Copernicus attribution notices are in `metadata.ATTRIBUTION_NOTICES` and are published as
`ATTRIBUTION.txt` and `tilejson.json` `attribution`.

## Pipeline

The unit of work is one **z9 job** (16×16 z13 tiles); 262,144 cover the globe. `generate` writes
z9–z13 per job ([`generate.py`](generate.py)), and `overviews` builds z0–z8 from z9. A job with no
source cells writes the shared sea PNG. These rules keep the output correct:

- Cell selection wraps longitude, so jobs at ±180° read the cell across the antimeridian.
- Cells on the same source lattice are merged by exact pixel copy, so interpolation is continuous
  across 1° edges.
- Different lattices (longitude bands, GLO-90) are never merged directly, which would shift the
  coarser data by up to a pixel. Each pixel is interpolated once, from the lattice of its own cell.
- Voids (source nodata) within ~3 km of data are interpolated. A larger void **fails the job**
  instead of being written as sea level. Ocean (no cell) is never filled.
- GDAL does all georeferencing from exact tile bounds.
- Lower zooms average decoded heights, never encoded RGB, and round only when encoding.
- In `overviews`, missing children count as sea level.

## Design Decisions

Changing any of these changes the format older QGC builds read, so it cannot be published in place:
it needs a new path (e.g. `terrarium2/`) and a QGC release.

- **Source: Copernicus only, no lidar overlay.** One dataset feeds both map and vehicle with no
  mixed-source seams. Tilezen's higher-resolution lidar is regional and frozen around 2017.
- **Max zoom z13.** The source is ~30 m; z12 pixels undersample it below ~37° latitude, which
  matters for vehicles using `TERRAIN_SPACING = 30`.
- **Height step 0.25 m.** ArduPilot rounds again to whole meters, so this changes ~4% of
  `TERRAIN_DATA` values by 1 m (never more, no bias), while halving tile size by removing noise
  digits. A 1 m step was rejected: the double rounding errs by up to ~1 m and changes 14%.
- **Vertical datum EGM2008, unconverted.** ArduPilot's data uses EGM96; the difference is a median
  0.2 m, 99% within 2.5 m, at most ~9.5 m. ArduPilot's arming correction (`TERRAIN_OFS_MAX`) absorbs
  a local offset.
- **Surface model.** Copernicus is a DSM, as is ArduPilot's AW3D30, so trees and buildings are part
  of the surface.

## Required QGC Client Changes

QGC reads these tiles through `QGCTerrainElevationProvider`
(`src/MapTiles/Providers/ElevationMapProvider.h`) for GeoMap, offline tile sets, mission planning
and vehicle terrain ([#15506](https://github.com/mavlink/qgroundcontrol/issues/15506)). Any client
of the tiles must do the following. QGC does all of it except the grid point positions in item 7.

1. **URL and zoom.** Zooms 0 to 13; derive deeper zooms from the z13 ancestor.
2. **Own cache identity.** QGC's tile cache keys on provider and x/y/z and never expires tiles, so
   these tiles need their own provider key (`QGC Terrain`, permanent cache id 42). The retired
   Tilezen ids (`UrlFactory::kRetiredCacheIds`) are deleted from caches and never reused.
3. **Follow the data version** (`TerrainDataMonitor`, `QGCTileCacheDatabase::updateDataVersion`):
   - Fetch `tilejson.json` once at startup. Fetch no tile from the network before that succeeds, or
     it would be cached under the wrong version. If it fails, keep the cache and stored version,
     keep serving cached tiles, and retry when a tile is next needed from the network.
   - Store the version in the tile cache database, not in settings. If the published `version`
     differs, delete this provider's cached tiles and offline tile sets and record the new version in
     one transaction. With no recorded version, just record it. Download nothing again
     automatically.
   - Never discard silently: show the `notice` in a dialog that needs acknowledging, since saved
     plans, missions and vehicle SD card terrain are not fixed by deleting tiles. Say that data was
     corrected even without a notice.
   - Import terrain from another tile cache only if it records the same version.
4. **403 is a failure, not ocean.** Every key exists, and missing keys return 403 (not 404) because
   CloudFront cannot list the bucket. Never cache or decode a 403 as sea level.
5. **Attribution.** Credit the Copernicus notice; QGC does so in the user guide
   (`docs/en/qgc-user-guide/fly_view/geoview.md`).
6. **Vertical datum.** Heights are above EGM2008; compare vehicle or GPS altitudes in the same datum.
7. **Vehicle terrain** ([#15252](https://github.com/mavlink/qgroundcontrol/issues/15252)):
   - Round heights to the nearest meter for `int16`; truncating reports ground low, the unsafe
     direction.
   - Open: QGC's grid point positions differ from `AP_Terrain`'s by up to half a grid spacing at 60°
     latitude ([#15515](https://github.com/mavlink/qgroundcontrol/issues/15515), background in
     [#15252](https://github.com/mavlink/qgroundcontrol/issues/15252#issuecomment-6255256391)).
     `TerrainProtocolHandlerTest` pins QGC's current positions.
   - Updated tiles never reach a vehicle's SD card cache unless ArduPilot raises
     `TERRAIN_VERSION_MINOR_MIN` or the user clears `/APM/TERRAIN`. Coordinate a bug affecting
     vehicle terrain with ArduPilot.
   - QGC never writes ArduPilot `.DAT` files; that would mean tracking ArduPilot's block format.

## Safeguards Against Known Terrain Bugs

ArduPilot's terraingen shipped conversion bugs that put wrong terrain on vehicles
([#15252](https://github.com/mavlink/qgroundcontrol/issues/15252)). Keep these protections and
their tests when changing the pipeline.

| Bug class | Prevention | Caught by |
| --------- | ---------- | --------- |
| Land written as 0 m after an ocean tile (state leaking between tiles) | Fresh arrays per job; GLO-90 fills GLO-30's gaps; coverage by whole cells | Unit tests, source check, ArduPilot land-as-sea, `check` seams |
| Voids written as 0 m | Voids interpolated; unfillable voids fail the job | Unit tests, `check` seams |
| Clamped interpolation at 1° cell edges | Same-lattice cells merged into one grid | Unit test, source check on cell borders |
| Land written as 0 m along the antimeridian (found here, fixed) | Cell selection wraps longitude | Unit test, `taveuni-*` areas, `check` seams |
| Horizontal drift from two-step offset math | GDAL georeferencing from exact bounds; mixed lattices warped | Unit tests, source check, ArduPilot offset |
| Old bad data indistinguishable from fixed data | Rising data version, published after invalidation; clients clear caches | `upload` order, version and notice tests |

## Unit Tests

- [`../tests/terrain/test_terrain.py`](../tests/terrain/test_terrain.py) (stdlib only): tile math, cell selection,
  job scheduling, CLI checks, upload safeguards, `verify-upload` and `fetch`.
- [`../tests/terrain/test_terrain_pipeline.py`](../tests/terrain/test_terrain_pipeline.py) (needs the `terrain`
  group, skips without it): generation, validation, `check` and `diff`. Core tests generate from
  synthetic cells holding a linear height ramp, which bilinear interpolation reproduces exactly, so
  every output pixel is checked with no network.
- [`../tests/common/test_net.py`](../tests/common/test_net.py): the download retry policy.

```bash
cd tools && uv run --group test --group terrain pytest -q tests/terrain/test_terrain.py tests/terrain/test_terrain_pipeline.py
```

## Open Items

- Confirm the Copernicus licence attribution wording (`metadata.ATTRIBUTION_NOTICES`). QGC has no
  in-app credit unless that review asks for one.
- Settle vehicle terrain grid point positions
  ([#15515](https://github.com/mavlink/qgroundcontrol/issues/15515)).
- Upload only changed tiles: `aws s3 sync` re-uploads every regenerated tile, even byte-identical
  ones (~$450 in PUTs). `diff --list` already produces the list.
- Enable S3 versioning on the bucket, expiring old versions after ~30 days, so an update can be
  rolled back.
- Confirm the uploading identity (and EC2 instance role) may create invalidations on
  `E2AZ33YAOTUR6`.
