# CAMERA stream: camera rigs, flight, paths, skies

Old engine: nocturne-tui-sdk 1.0.0 native library. New: the
`examples/camera-sky` example over `<nocturne/camera_rig.h>` and
`<nocturne/backdrop.h>`. Every number below comes from
`tools/parity/camera_parity.py` (`build-parity/camera-parity.json`).
Contact sheets, old left and SDK right: `docs/gallery/parity/camera.png`
and `docs/gallery/parity/backgrounds.png`.

## Reproduce

```sh
cmake -S . -B build && cmake --build build -j8 && ctest --test-dir build -j8
rm -rf install && cmake --install build --prefix "$PWD/install"
cmake -S examples/camera-sky -B build-camera -DCMAKE_PREFIX_PATH="$PWD/install" && cmake --build build-camera
NOCTURNE_TUI_SDK=/path/to/nocturne-tui-sdk python3 tools/parity/camera_parity.py
```

Cells are compared as (scalar, foreground RGB, background RGB) after the
usual normalization: a space, or a half block whose foreground equals its
background, counts as a space over its background.

## Summary

| family | items | samples | result |
|---|---|---|---|
| camera rigs, actions, flight plans, path travel, pointer grabs (poses) | 25 scenarios | 166 poses | every pose equal at the old `info()` precision (6 decimals) |
| environment styles, default starfield, WorldStarfield | 14 items | 6 times each | 100% of 8,320 cells at every time |
| Kinetic application backgrounds (15 styles x 4 encodings) | 60 items | 6 times each | 100% of the 3,264 cells outside the application chrome rows |
| Observatory application backgrounds and warp (15 x 4) | 60 items | 6 times each | 100% of all 5,984 cells |
| atlas `camera`, `flight` | 4 states | atlas times | 100% outside the Workbench chrome rows |
| atlas `background` | 2 states | atlas times | 100% outside chrome and surface-field cells |
| atlas `path` | 1 entry | 7 times | node position exact |
| the five landscapes with the default starfield on | 5 scenes | 4 times each | 100% of the 4,080 visible cells |

## Poses

Each scenario (`tools/parity/camera_scenarios.py`) is written once and
turned into old commands and into the example's pose script. The old
engine reports poses through `info()` with six decimals, so a difference
below 5e-7 is equality at that precision. Composed and carrier poses are
both compared (the composed pose includes the head mount and chase aim).

| scenario | prints | max position error | max angle error (deg) |
|---|---|---|---|
| rig-orbit | 6 | 4.8e-07 | 4.9e-07 |
| rig-orbit-anchor | 6 | 4.3e-07 | 4.6e-07 |
| rig-head | 6 | 0.0e+00 | 5.0e-07 |
| rig-dolly | 6 | 4.1e-07 | 0.0e+00 |
| rig-crane | 6 | 4.5e-07 | 0.0e+00 |
| rig-chase | 6 | 4.1e-07 | 4.7e-07 |
| rig-spacecraft | 6 | 4.9e-07 | 4.7e-07 |
| rig-remap | 6 | 4.7e-07 | 4.7e-07 |
| actions | 6 | 4.7e-07 | 0.0e+00 |
| flight-banked | 7 | 4.9e-07 | 1.1e-07 |
| flight-flat | 7 | 4.9e-07 | 0.0e+00 |
| flight-climb-roll-dive | 8 | 5.0e-07 | 3.3e-07 |
| flight-cruise | 6 | 4.7e-07 | 0.0e+00 |
| flight-cruise-look | 6 | 4.7e-07 | 3.9e-07 |
| flight-orbit-stable | 6 | 4.9e-07 | 4.6e-07 |
| flight-orbit-escape | 6 | 4.6e-07 | 4.4e-07 |
| flight-orbit-falling | 6 | 4.4e-07 | 4.4e-07 |
| flight-eased | 8 | 4.9e-07 | 0.0e+00 |
| flight-eased-orbits | 9 | 4.8e-07 | 4.9e-07 |
| rig-chase-path | 7 | 4.5e-07 | 4.3e-07 |
| grab-empty | 8 | 4.6e-07 | 4.5e-07 |
| grab-mesh | 10 | 4.9e-07 | 5.0e-07 |
| grab-anchor | 6 | 4.8e-07 | 5.0e-07 |
| grab-crane-pan | 6 | 4.7e-07 | 0.0e+00 |
| path-camera | 6 | 0.0e+00 | 0.0e+00 |

Rigs cover orbit, anchored orbit, head, dolly, crane (pivot, boom, pan of
the pivot), chase of a point and of a node travelling a path, spacecraft
(input drives the head), remapped axes (look-z, inverted pan-y at 0.25,
orbit-z at 2). Actions are turn, dolly, local move and fit. Flight covers
the four Oblique Flight recipes, look and rig input during a cruise (the
plan's origin moves and look accumulates), the three orbit laws including
the falling clamp at radius 2, the eased Flight recipe (cruise, coordinated
turn, climb, flat turn) and eased orbit/escape/falling steps. Step
boundaries (9, 15, 27 s for climb-roll-dive) and times past the end are
included.

Pointer grabs (`grab-*`): the old engine is rendered, then pressed, dragged
and released through its `pointer` command; the example's pose script
does the same with `grab`, `drag` and `release`. The grab depth is the
nearest drawn fragment over the pointer cell's eight samples, read from a
layer raster the pose script draws the same mesh into
(`nt_layer_raster_nearest`), else the orbit target's depth; the grab point
is the pointer ray at that depth (`nt_camera_pointer_point`) and becomes
the orbit pivot and the new target. `grab-mesh` depends on the pick: with
the mesh left out of the SDK side its poses move by up to 0.22 units.
`grab-anchor` and `grab-crane-pan` show the anchor and the crane pivot
overriding the pick, as in the old engine.

## Skies (no chrome)

Old renders use canvas presentation with the prompt off, so nothing but
the sky is drawn; the example gets the same viewport.

| item | times (ms) | cells equal (minimum over times) |
|---|---|---|
| environment-solid | 0, 400, 1200, 2500, 4000, 7000 | 8320 / 8320 |
| environment-linear | 0, 400, 1200, 2500, 4000, 7000 | 8320 / 8320 |
| environment-plasma | 0, 400, 1200, 2500, 4000, 7000 | 8320 / 8320 |
| environment-wave | 0, 400, 1200, 2500, 4000, 7000 | 8320 / 8320 |
| environment-caustic | 0, 400, 1200, 2500, 4000, 7000 | 8320 / 8320 |
| environment-contours | 0, 400, 1200, 2500, 4000, 7000 | 8320 / 8320 |
| starfield | 0, 400, 1200, 2500, 4000, 7000 | 8320 / 8320 |
| starfield-dense | 0, 400, 1200, 2500, 4000, 7000 | 8320 / 8320 |
| starfield-plasma | 0, 400, 1200, 2500, 4000, 7000 | 8320 / 8320 |
| starfield-eased-flight | 0, 1200, 7000, 12000, 21000, 30000 | 8320 / 8320 |
| source-sky-cruise | 0, 400, 1200, 2500, 4000, 7000 | 8320 / 8320 |
| source-sky-banked | 0, 400, 1200, 2500, 4000, 7000 | 8320 / 8320 |
| source-sky-flat | 0, 400, 1200, 2500, 4000, 7000 | 8320 / 8320 |
| source-sky-climb-roll-dive | 0, 400, 1200, 2500, 4000, 7000 | 8320 / 8320 |

`application-<style>-<encoding>`: all fifteen styles (linear, double-axis,
wave, plasma, caustics, vortex, contours, aurora, woven, moire, tunnel,
diamond, bilinear, checker, warp) in all four encodings (half, vertical,
braille, cell), each at 0, 0.4, 1.2, 2.5, 7 and 15 s: 3,264 of 3,264 cells
equal at every time. The old scene is the Kinetic window application with
its palette window parked behind the camera. Its own chrome (rows 1, 3, 5,
33, 35, 36, 37, 39, 40, 42 of 44: header, rules, selection line, dock,
prompt, footer) is the window stream's and is excluded; every difference
in a full-frame diff lies in those rows. The automatic novas of the
application weather start at 20 s and are outside this scope.

`observatory-<style>-<encoding>`: the same fifteen styles and four
encodings in the Observatory scene, which draws no chrome, so every one of
the 5,984 cells is scored: equal at all six times for all 60 items. The
Observatory uses the library sine, a 0.65 twinkle weight and its own warp
starfield (80-unit box, camera at the origin, sequential source rotations,
depth 0.2 to 150, a trail along the travel or, when the trail's far end
does not project, a single braille dot).

## The starfield over the landscapes

`tools/parity/scenic_stars_parity.py` renders each landscape with the old
engine's default environment, starfield on (150 stars, reach 150, seed
2030), and `scenic_art --stars 150`. The SDK side draws the landscape into
its depth canvas as before, then `nt_backdrop_render_over` draws the
starfield over it: the lattice and look are the old formulas
(`examples/camera-sky/source/old_stars.c`, shared), each star projects
through the landscape's own fixed-point raster, a `visible` callback runs
the old depth test against the canvas depth plane, the star fragments go
to a layer raster, and every cell no star owns encodes exactly as the
landscape canvas would. The 34 rows between the old workbench chrome are
scored. The depth test is measured too: with `visible` forced to pass,
stars show through the terrain and 36 cells differ from the old engine
(Copper Causeway 4, Tidal Glass 2 and Silt 3 per frame; Pearl Cascade and
Red Shift have no star behind terrain at these cameras).
`scenic_art --stars` with `--raster sdk` or `--model` is rejected: the
starfield is composed over the source landscape only.

| scene | times (ms) | cells equal (minimum) | cells the stars change in the old engine |
|---|---|---|---|
| pearl-cascade | 0, 1200, 4000, 9000 | 4080 / 4080 | 27 |
| copper-causeway | 0, 1200, 4000, 9000 | 4080 / 4080 | 23 |
| red-shift | 0, 1200, 4000, 9000 | 4080 / 4080 | 27 |
| tidal-glass | 0, 1200, 4000, 9000 | 4080 / 4080 | 25 |
| silt | 0, 1200, 4000, 9000 | 4080 / 4080 | 24 |

## Atlas entries

Each state is replayed from `docs/current/components.json` exactly and its
cell hash checked against `docs/current/images/CAPTURES.json`.

| entry | state | atlas hash | equal outside chrome | equal, all cells | notes |
|---|---|---|---|---|---|
| background | default | yes | 7653 / 7840 | 7813 / 8320 | 187 field cells; 7653 / 7653 outside chrome and fields; SDK = old render without the field ops on 7840 / 7840 |
| background | advanced | yes | 6879 / 7840 | 7039 / 8320 | 961 field cells; 6879 / 6879 outside chrome and fields; SDK = old render without the field ops on 7840 / 7840 |
| camera | default | yes | 7840 / 7840 | 7930 / 8320 |  |
| camera | advanced | yes | 7840 / 7840 | 7930 / 8320 |  |
| flight | default | yes | 7840 / 7840 | 7918 / 8320 |  |
| flight | advanced | yes | 7840 / 7840 | 7918 / 8320 |  |

Chrome rows are 0 (title bar), 49 (prompt) and 51 (status line) of 52;
they belong to the status and prompt streams. In `camera` and `flight` every
other cell is equal; the 390 or 402 differing cells are all in those rows.
The excluded rows do not hide sky: the chrome-free `source-sky-*` items
above render the same skies with every row scored, all equal.
The `background` state (`silk`) adds two surface fields (silk-tide and
opal-fronts) and a prompt draft. The surface fields belong to the WEATHER
stream (its `examples/weather-catalog/fields.c`): an old-versus-old render without the two `field` ops isolates exactly the
field cells (187 at 0 s, 961 at 1.2 s); outside those and the chrome every
cell is equal, and the SDK render equals the field-free old render on all
7,840 non-chrome cells.

The `path` entry shows the Shared Ocean scene, whose ocean, floats, rain
and card are other components. Its path travel moves the card's node along
a closed square at 3 units/s; the SDK path sampler (`nt_flight_path_pose`
over `NtSpatialPath`) gives the node position:

| time (us) | old node position | SDK |
|---|---|---|
| 0 | [-6.0, 2.0, -6.0] | [-6.0, 2.0, -6.0] |
| 1200000 | [-2.4, 2.0, -6.0] | [-2.4, 2.0, -6.0] |
| 2500000 | [1.5, 2.0, -6.0] | [1.5, 2.0, -6.0] |
| 4000000 | [6.0, 2.0, -6.0] | [6.0, 2.0, -6.0] |
| 8000000 | [6.0, 2.0, 6.0] | [6.0, 2.0, 6.0] |
| 16000000 | [-6.0, 2.0, -6.0] | [-6.0, 2.0, -6.0] |
| 21000000 | [6.0, 2.0, -3.0] | [6.0, 2.0, -3.0] |

## What the SDK gained

`<nocturne/camera_rig.h>` (in `Nocturne::spatial`):

- `NtCameraPose` (position, yaw, pitch, roll), `nt_camera_pose_basis`,
  `nt_camera_pose_to_spatial`, `nt_camera_pose_orient`,
  `nt_camera_wrap_degrees`; `NtCameraMath` (now `NtMath`, see CONSOLIDATION.md), a per-call trigonometry hook
  (sine, cosine, arc tangent, square root) so table or polynomial math can
  be reproduced exactly.
- Rigs: `NtCameraRig` with kind (orbit, head, dolly, crane, chase,
  spacecraft), mode, input-to-head, three `NtCameraAxis` mappings (action,
  invert, sensitivity, disable), pan scale, head mount, crane pivot and
  boom, chase offset/reference/free aim, anchor, `NtCameraLimits` (pitch,
  distance) and a post-process callback. `nt_camera_rig_init`,
  `nt_camera_rig_axes`, `nt_camera_rig_input`, `nt_camera_rig_set_crane`,
  `nt_camera_rig_attach`, `nt_camera_rig_compose`.
- Actions: `nt_camera_turn`, `nt_camera_move`, `nt_camera_dolly`,
  `nt_camera_fit`.
- Damping and inertia: `nt_camera_pose_damp` (frame-rate independent,
  shortest angle), `NtCameraInertia` / `nt_camera_inertia_step`.
- Flight: `NtFlightPlan` (steps, cruise, orbit), `NtFlightStep` (cruise,
  turn, climb, dive, roll, orbit with approach, aim, growth and bob as
  data), constant-rate (exact integrals) and eased (any `NtEasing`, Simpson
  quadrature) profiles, `NtFlightOrbit` laws, look overlay and pitch
  clamps; `nt_flight_pose`, `nt_flight_duration`, `nt_flight_manual`,
  `nt_flight_path_pose` (autopilot with tangent heading and bank).

`<nocturne/backdrop.h>` (in `Nocturne::spatial`):

- `nt_backdrop_render` over ordered `NtBackdropLayer`s: field layers
  (scalar and color callbacks; sample grid through the SDK sampler, half,
  vertical, cell, or dithered braille with a threshold callback; an
  optional contrast callback for the braille/hybrid classifier), starfields
  (lattice with sphere or capped-cube culling and optional mirrored z, or a
  list; generator, look, projection and visibility callbacks; glyph marks
  with trails from a previous camera or a moving star, painted through
  `<nocturne/cell_layer.h>` under `NtCellPaintRules`; dot marks as tagged
  fragments in an `NtLayerRaster` whose options are caller data), per-cell
  layers and a paint escape hatch that receives the `NtCellLayer`. Zero
  records are stock.
- `nt_backdrop_render_over`: the same over a scene canvas; cells no star
  owns encode exactly as `nt_canvas_cell` would.
- `nt_backdrop_project` and `nt_star_hash` are the stock projection and
  star generator.

`<nocturne/layer_raster.h>`: `nt_layer_raster_nearest` (nearest stored
fragment of a sample, for picking). `<nocturne/camera_rig.h>`:
`NtCameraPointer` and `nt_camera_pointer_point` (the world point under a
pointer at a picked depth).

- Tests: `tests/consumer/camera_rig.c`, `tests/consumer/backdrop.c`
  (including the scene-canvas route), `tests/consumer/layer_raster.c`
  (`nearest`).

No preset is in the SDK: the six environment styles, the fifteen Kinetic
styles, palettes, star formulas, axis gains (0.65; pan 0.5, 0.6, 2), the
orbit-step constants and the flight recipes are all in the example.

## Residuals and limits

- None inside the scope above: every scored cell and pose is equal.
- Excluded, with cause: Workbench and Kinetic chrome rows (status, prompt,
  window streams), the `silk` surface fields (WEATHER stream; isolated by
  an old-versus-old diff), the Shared Ocean scene around the path (float,
  surface, weather and graph components), application weather and novas
  (from 20 s; the weather stream's painters).
- Damping, inertia and path autopilot orientation have no old-engine
  counterpart; they are covered by unit tests only.
- The cell painters are WEATHER's `<nocturne/cell_layer.h>`; the backdrop's
  own `nt_frame_ink_*` and `NtCellInk` were removed (glyph, dot, segment,
  flatten and mix map to `nt_cell_layer_glyph`, `_dot`, `_line`,
  `nt_cell_flatten` and `nt_cell_mix`; the old two mixes are
  `NT_CELL_MIX_WEIGHTED` and `NT_CELL_MIX_DELTA`). Star dots go through
  SIM's `NtLayerRaster`; backdrop keeps no fragment list of its own.
