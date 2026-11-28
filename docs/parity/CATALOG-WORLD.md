# CATALOG-WORLD: the old default world, weather, sky and camera ops

The WORLD family of the catalog vocabulary (`catalog/vocabulary/world.c`,
`glue/weather.c`, `glue/sky.c`): the old engine's world ops translated onto
the shell's layer view, drawn by the weather-catalog and camera-sky
examples' formulas. Every score below is the whole frame (header, prompt
and status rows included), `compare.visible` only, against the old native
library running the same commands (`tools/parity/catalog_parity.py`).

## Ops and fields

From `tools/parity/catalog_coverage.py` (fields accepted / fields of the op).

| Op | First pass | Now | What draws it |
|---|---|---|---|
| `floor` | rejected | 16/16 | `floor_draw` (weather-catalog atlas.c): grid and matte at height, alpha, sampling; receiver fields checked against the weather formulas' floor when an emitter exists |
| `environment` | 6/16 (style solid only) | 14/16 | `environment_style` (all six render.c styles), `starFar`, sampling, presentation; source sky through `catalog-sky` (camera-sky SKY_SOURCE) |
| `camera` | 7/15 | 15/15 | classic and original profiles, `span`, `orthographic`, merged near/far |
| `flight` | rejected | 23/23 | original profile: steps, cruise, orbit as an `NtFlightPlan` (`catalog_camera_pose`) |
| `field` / `remove-field` | 0/23 (study values only) | 22/23, 1/1 | `surface_field_blend` (band, falloff, interference, continuous, drift, declared surface, rings, source optics 1-4), `surface_field_paint` (the source painters at any centre, width, speed, strength, life, id, seed, rings) |
| `electrical-arc` / `remove-electrical-arc` | rejected | 13/14, 1/1 | `electrical_arc_draw`, the arc as data |
| `resize` | 2/2 | 2/2 | shell |

Not accepted, each failing with an error naming it: `environment.occlusionTint`
and `occludedDots`; `field.material`; `electrical-arc.material` other than 2;
the default-profile `flight`; world geometry (floor, arcs, emitters) under a
flight; the source sky over other world content; a camera pose during a
flight. `emitter` and the seven weather style ops are unchanged from the
first pass (fields only at each study's values).

Whole vocabulary: 26 -> 31 ops accepted, 301 -> 393 fields supported.

## Whole-frame results

| Set | Frames exact |
|---|---|
| world-variations (written sequences: floor in every sampling, heights, cameras; six styles, starFar, sampling, canvas; arcs incl. removal and repeat; orthographic and near/far cameras; 15 field cases; original-profile poses; cruise, banked and climb-roll-dive flights over the source sky and the default stars) | 168 / 168 |
| atlas-withheld `electrical` (rewritten so the old engine accepts it: root parent -1) | 2 / 2 |
| effects: 28 weather identities x 4 times | 112 / 112 |
| effects: 4 surface fields x 4 times (now through `catalog-field-paint`) | 16 / 16 |
| atlas widget entries, widget-variations | 36 / 36, 39 / 39 (unchanged) |

weather-catalog's own tool (`weather_parity.py`) is unchanged after the
`floor_draw`, `environment_style`, `electrical_arc_draw` and
`surface_field_paint` refactors: 1,064,000 / 1,064,000 study cells and
208,000 / 208,000 atlas cells.

## Atlas entries: where each stops now

| Entry | First rejection before | Now |
|---|---|---|
| `camera`, `flight` | `camera.navigation` | `status` (not WORLD) |
| `floor` | `environment.style` | `emitter.birthFadeMs` (WORLD, not done) |
| `background`, `field` | `environment.style` | `prompt` (not WORLD) |
| `emitter`, `surface` | `material` | `material` (not WORLD) |
| `area`, `indicator`, `status`, `text`, `window`, `material` | `environment.style` | `area`, `area`, `material`, `text`, `window`, `status` |
| `pearl-cascade`, `copper-causeway`, `tidal-glass`, `silt`, `modal` | `floor` | `prompt` |
| `path`, `float` | `camera.orthographic` | `prompt` |
| 43 window transitions | `floor` | `prompt` |

## Differential validation

`tools/parity/catalog_validation.py`: each case runs on a fresh old scene
and a fresh catalog scene; accept/reject of the last command must agree.
255 cases (floor 48, electrical-arc 49, camera 47, field 70, flight 27,
environment sky 14), 154 of them rejected by the old engine: 255 agree,
0 disagree, 0 accepted-by-old-but-unsupported.

## Measured residual, refused rather than drawn

Floor geometry under a flight: `flight-banked-floor` at 0.1 s missed 225
of 2,880 cells, `flight-orbit-floor-half` 105 to 468 per time, all on the
floor's far rows (row 10 of 30: same braille masks, foregrounds off by
alpha, e.g. old 394e4e, new 476663). The same floor under the same
original-profile pose without a flight is exact (`original-floor-half`,
`original-floor-braille`), as are the default stars and source sky under
every flight, so the miss is in the sampled pose (`nt_flight_pose` against
the old `nrOriginalCameraAtTime`) at a precision the far grid lines
expose. Not resolved; the vocabulary refuses geometry under a flight.

## Reproduce

```sh
export NOCTURNE_TUI_SDK=/path/to/nocturne-tui-sdk
python3 tools/parity/catalog_parity.py --group world-variations
python3 tools/parity/catalog_parity.py --group atlas-withheld --only electrical
python3 tools/parity/catalog_validation.py
python3 tools/parity/catalog_coverage.py
```
