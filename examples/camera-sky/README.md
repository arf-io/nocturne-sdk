# Camera and Sky

Camera rigs, scripted flight and sky backdrops reproducing the original
Nocturne camera and skies with `<nocturne/camera_rig.h>` and
`<nocturne/backdrop.h>`.

The SDK supplies the machinery: rig state and input mapping, flight plans,
path autopilot, pointer picking, field encodings, star lattices,
projection, trails, star fragments in a layer raster and cell painting
through cell layers. Everything that makes it look like the
old engine lives here as data and callbacks:

- `sky.c` carries the old formulas: the six environment styles and their
  OKLCH palette, the default starfield (table sine, Newton root, twinkle,
  halo dot), the WorldStarfield source sky, the fifteen Kinetic application
  backgrounds with their twinkling cell stars and warp starfield, the
  sampler's floating contrast rule and the two old color mixes.
- `poses.c` is a pose script interpreter; the parity tool writes the same
  scenario as old-engine commands, so both sides read one definition.
- `source/` carries the original numeric tables, math helpers and window
  palette from nocturne-tui-sdk (MIT, same copyright holder).

```sh
cmake -S examples/camera-sky -B build-camera -DCMAKE_PREFIX_PATH=/path/to/nocturne-install
cmake --build build-camera
./build-camera/camera_sky sky plasma --time 1200                 # an environment style
./build-camera/camera_sky sky stars --stars 450 --star-far 155 --flight eased --time 12000
./build-camera/camera_sky sky source --flight banked --time 4000 # the Oblique Flight sky
./build-camera/camera_sky sky app-tunnel --size 136x44 --app-sampling braille
./build-camera/camera_sky sky app-warp --size 136x44 --dump warp.tsv
./build-camera/camera_sky sky app-warp --size 136x44 --app-scene observatory --time 7000
./build-camera/camera_sky poses examples/camera-sky/scripts/rig-crane.pose
printf 'camera 0 0 0 -18 8 12\ncruise 14 28 12\ntime 1200000\nprint\n' | ./build-camera/camera_sky poses
```

Sky names: `solid linear plasma wave caustic contours` (environment
styles), `stars` (the default starfield), `source` (the WorldStarfield),
`app-STYLE` for `linear double-axis wave plasma caustics vortex contours
aurora woven moire tunnel diamond bilinear checker warp`. Flights:
`cruise banked flat climb-roll-dive eased`. `--app-scene observatory`
selects the Observatory variant of the application backgrounds (library
sine, its own warp starfield). `scripts/` holds every parity scenario as a
pose script (regenerate with `tools/parity/camera_poses.py --write-scripts`). `--dump` writes
`x y scalar fg bg` per cell. The pose script prints the composed and
carrier pose (position, yaw, pitch, roll) at each `print`; its commands
are listed at the top of `poses.c`.

[Parity measurements](../../docs/parity/CAMERA.md)
