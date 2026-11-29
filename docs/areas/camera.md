# Camera and backdrops

Camera rigs turn input into camera poses for orbit, head, dolly, crane,
chase and spacecraft cameras. Flight plans move a camera through cruises,
turns, climbs, dives, rolls and orbits on an explicit clock. Backdrops are
ordered layers of fields and starfields drawn under or into a scene, as a
frame, over a depth canvas, into a layer raster, or as a mounted
component. The palettes, star formulas and flight recipes are the
caller's; [`examples/camera-sky`](../../examples/camera-sky/README.md)
carries a set of them.

![Four camera-sky backdrops: the caustic and contours environment styles, and the moire and woven application backgrounds in braille](../gallery/areas/camera.png)

## Headers and functions

| Header | What it gives you |
|---|---|
| [`<nocturne/camera_rig.h>`](../../include/nocturne/camera_rig.h) | `NtCameraPose` and its basis; rigs (`nt_camera_rig_init`, `_axes`, `_input`, `_set_crane`, `_attach`, `_compose`); actions (`nt_camera_turn`, `_move`, `_dolly`, `_fit`); damping and inertia (`nt_camera_pose_damp`, `nt_camera_inertia_step`); flight (`nt_flight_pose`, `nt_flight_duration`, `nt_flight_manual`, `nt_flight_path_pose`); `nt_camera_pointer_point` |
| [`<nocturne/backdrop.h>`](../../include/nocturne/backdrop.h) | `nt_backdrop_render`, `nt_backdrop_render_over` (over a scene canvas), `nt_backdrop_mount` and `nt_backdrop_set` (a component on the tree clock), `nt_backdrop_project`, `nt_star_hash` |
| [`<nocturne/numeric.h>`](../../include/nocturne/numeric.h) | `NtMath`: the trigonometry and square root a rig, flight or backdrop uses |

## Options

- **Rigs.** Kind and mode, three input axes each mapped to an action with
  inversion, sensitivity or disabling, pan scale, head mount, crane pivot
  and boom, chase offset and free aim, an anchor, pitch and distance limits,
  and a post-process callback.
- **Flight plans.** Steps of cruise, turn, climb, dive, roll and orbit,
  each with approach, aim, growth and bob as data. Constant-rate profiles
  integrate exactly; eased profiles take any `NtEasing`. A look overlay and
  pitch clamps apply on top. `nt_flight_path_pose` follows a spatial path
  with tangent heading and bank.
- **Field layers.** Scalar and colour callbacks sampled at cell, half,
  vertical or braille resolution, with an optional dither threshold and a
  contrast callback for the braille classifier.
- **Starfields.** A lattice with sphere or capped-cube culling, or a list;
  generator, look, projection and visibility callbacks; glyph marks with
  trails from an earlier camera or a moving star, or dot marks written as
  tagged fragments into an `NtLayerRaster`.

## The example

`examples/camera-sky` renders six environment styles, the default
starfield, a moving source sky and fifteen application backgrounds, and
runs pose scripts through the rigs and flight plans.

```sh
cmake -S examples/camera-sky -B build-sky -DCMAKE_PREFIX_PATH="$PWD/install"
cmake --build build-sky
./build-sky/camera_sky sky plasma --time 1200
./build-sky/camera_sky sky stars --stars 450 --star-far 155 --flight eased --time 12000
./build-sky/camera_sky sky app-tunnel --size 136x44 --app-sampling braille
./build-sky/camera_sky poses examples/camera-sky/scripts/rig-crane.pose
printf 'camera 0 0 0 -18 8 12\ncruise 14 28 12\ntime 1200000\nprint\n' | ./build-sky/camera_sky poses
```

Sky names are `solid linear plasma wave caustic contours`, `stars`,
`source` and `app-` followed by one of `linear double-axis wave plasma
caustics vortex contours aurora woven moire tunnel diamond bilinear
checker warp`. Flights are `cruise banked flat climb-roll-dive eased`.
[`scripts/`](../../examples/camera-sky/scripts) holds 25 pose scripts; the
script language is described at the top of
[`poses.c`](../../examples/camera-sky/poses.c).

## Tests

| Test | What it checks |
|---|---|
| `camera_rig` ([`tests/consumer/camera_rig.c`](../../tests/consumer/camera_rig.c)) | Rigs, actions, damping, inertia, flight plans, path flight and pointer picking |
| `backdrop` ([`tests/consumer/backdrop.c`](../../tests/consumer/backdrop.c)) | Field and starfield layers, drawing over a scene canvas and into a layer raster |
| `backdrop_view` ([`tests/consumer/backdrop_view.c`](../../tests/consumer/backdrop_view.c)) | The mounted backdrop on the tree clock |
| [`tools/scenes/check_documents.py`](../../tools/scenes/check_documents.py) | `sky-stars.json` and `sky-flight.json` render the same cells as `camera_sky sky stars` (without and with `--flight banked`) |
