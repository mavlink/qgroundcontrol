# Line of Sight Height Tiles

The [Line of Sight](../../qgc-user-guide/plan_view/plan_line_of_sight.md) check in Plan View can use local tree and building heights in addition to the terrain model.
This page describes how to prepare a tile set for _QGroundControl_.

## File Location

Select the directory containing `coverage.json` in [Plan View Settings](../../qgc-user-guide/settings_view/plan_view.md).
Store the PNG files in the same directory tree using the Web Mercator XYZ tile scheme at zoom level 13.
Tile and pixel coordinates increase eastwards and southwards from the top left.
Samples are at pixel centers.
Relative to the northwest corner of a tile, the first sample is at `(0.5, 0.5)` and the last at `(255.5, 255.5)`.

```text
coverage.json
13/
    4290/
        2868.png
```

Each file, including `coverage.json`, must be no larger than 1 MiB.

## Coverage File

The following example lists one tile.
Replace the checksum with the SHA-256 digest of your PNG file.

```json
{
    "format": "qgc-sight-rgba-v1",
    "zoom": 13,
    "tiles": {
        "13/4290/2868.png": "c7c5af7fc1833c3c499a838a5b36d29c88d1b74155c31f63c1b0ed0129282e1b"
    }
}
```

| Key | Description |
| --- | --- |
| `format` | Format identifier. Must be `"qgc-sight-rgba-v1"`. |
| `zoom` | Integer zoom level. Must be `13`. |
| `tiles` | Object mapping relative paths (`13/x/y.png`) to lowercase hexadecimal SHA-256 digests of the encoded PNG files. |

Use forward slashes in the paths on all platforms.
Recalculate the digest after writing each PNG, even if only its compression settings have changed.

## Tile Format

Each tile is a 256 × 256 pixel RGBA PNG with 8 bits per channel.
Store heights in whole meters.
The channels contain numerical data, so avoid color correction and alpha premultiplication.

| Channel | Description |
| --- | --- |
| Red | Tree canopy height above ground. |
| Green | Building height above ground. |
| Blue | Estimated height already included in the terrain model. Subtract this value from the terrain elevation to estimate ground elevation. |
| Alpha | `255` for known heights. Use `0` for missing data. The reader treats any value other than `255` as unknown. |

Use `(0, 0, 0, 255)` for a cell known to contain open ground.
Using `(0, 0, 0, 0)` marks the cell as unknown.

## Example

Consider a terrain elevation of 405 m above sea level and the pixel `(20, 8, 5, 255)`.

- Ground elevation of 400 m (405 m minus the 5 m correction).
- Canopy elevation of 420 m and roof elevation of 408 m.
- Obstruction elevation of 420 m, the highest of the terrain, canopy and roof elevations.

The observer's height is added to the estimated ground elevation at home.
The check calculates the obstruction elevation at each pixel before interpolating between pixels.
It leaves the terrain used for mission altitudes and clearance warnings unchanged.

## Missing Data

If a tile is absent from the coverage file, cannot be read or fails its checksum, the check treats it as unavailable.
Plan View includes sections that depend on unavailable heights in the **Not checked** percentage.
If no part of the route can be checked, Plan View reports that there is no result.

## Implementation

- `TerrainBlock::loadObstacles()` in `src/Terrain/TerrainSight.cc` reads the manifest and verifies each tile before decoding it.
- `TerrainBlock::heightAtPixel()` in `src/Terrain/TerrainSight.h` calculates ground and obstruction elevations for each pixel.
- `test/UnitTestFramework/Fixtures/SightObstacleTile.h` shows how to write a tile and its coverage file using Qt.
