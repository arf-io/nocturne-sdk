# Camera and Sky

Camera rigs, scripted flight and sky backdrops built on
`<nocturne/camera_rig.h>` and `<nocturne/backdrop.h>`.

The SDK supplies the machinery: rig state and input mapping, flight plans,
path autopilot, pointer picking, field encodings, star lattices,
projection, trails, star fragments in a layer raster and cell painting
through cell layers. The looks are data and callbacks in this example:

- `sky.c` holds the formulas: six environment styles and their OKLCH
  palette, the default starfield (table sine, Newton root, twinkle, halo
  dot), the WorldStarfield source sky, fifteen Kinetic application
  backgrounds with their twinkling cell stars and warp starfield, the
  sampler's floating contrast rule and two colour mixes.
- `poses.c` interprets pose scripts: lines that place a camera, drive a rig
  or a flight plan and print the composed pose.
- `source/` holds the numeric tables, math helpers and window palette the
  formulas share with other examples.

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
sine, its own warp starfield). `scripts/` holds 25 pose scripts covering
the rigs, actions, flights, path travel and pointer grabs. `--dump` writes
`x y scalar fg bg` per cell. The pose script prints the composed and
carrier pose (position, yaw, pitch, roll) at each `print`; its commands
are listed at the top of `poses.c`.

[Camera and backdrops](../../docs/areas/camera.md) describes the SDK side.
