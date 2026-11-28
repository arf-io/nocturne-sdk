# SIM: surfaces, flow, weather on surfaces, and floating bodies

Atlas entries `surface`, `flow` and `float`, the original waterfall
assembly (`native/examples/waterfall_scene.py`) and three studies of the
remaining flow and foam operations. Example:
[`examples/surface-flow-float`](../../examples/surface-flow-float/README.md).
Tool: `tools/parity/sim_parity.py`, which writes
`build-parity/sim-parity.json` (git-ignored, like every stream's) and the
contact sheets `docs/gallery/parity/{float,surface,flow,waterfall,channel,thickness,foam,float_100x40}.png`.
The sheets show the old engine on the left and the SDK on the right, at
0, 0.5, 1.2, 2 and 4 s.

## Results

Nine times per scene: 0, 0.25, 0.5, 0.75, 1, 1.2, 2, 3 and 4 s. Every
frame is the whole screen, with nothing removed and nothing excluded. It
includes particles and their rings, leaf deposits and tiles, the node
card, the header, the prompt and the status line.

| Scene | Particles (exact) | Deposits, tiles | State compared | Values | Largest difference | Cells |
|---|---|---|---|---|---|---|
| `float` | 99/99 | none | bodies, foam, surface | 7,227 | 0 | 74,880/74,880 |
| `surface` | 604/604 | 57/57, 8/8 | surfaces | 36 | 0 | 74,880/74,880 |
| `flow` | 43/43 | none | flow ports, surface, water cells | 108 | 0 | 74,880/74,880 |
| `waterfall` | 83/83 | none | ports, sink, surfaces, thickness, water cells, volume faces | 1,881 | 0; every face bit for bit | 74,880/74,880 |
| `channel` | none | none | ports, sink, surfaces | 117 | 0 | 74,880/74,880 |
| `thickness` | none | none | port, surface, thickness, volume faces | 1,530 | 0; every face bit for bit | 74,880/74,880 |
| `foam` | none | none | foam with transfers, surface | 6,930 | 0 | 74,880/74,880 |
| `float_100x40` | 99/99 | none | bodies, foam, surface | 7,227 | 0 | 36,000/36,000 |

The counts in the table are summed over the nine times. Each time's row
is in the JSON.

- **Particles**: each live particle in slot order. The tuple is id,
  emitter, phase (falling or ring), Q16 position and velocity, birth step
  and life. Equal means the whole tuple is equal.
- **Deposits and tiles**: id, emitter, surface (and triangle and count for
  a tile), position, normal and tile corners. The old engine reports
  positions to 6 decimals only (`info()`), so positions are compared to
  that precision.
- **State values**, all at full precision from the old engine:
  - surface wetness and heat, from the snapshot;
  - foam density, generated, decayed, saturated and transferred in and
    out, from `surface_foam_transport`;
  - water cells, from `water_sample`;
  - bodies, from `float_body`;
  - flow ports (volume and rate) and sinks (received, stored, wetness),
    from the old `nrFlowVolumes` and `nrFlowSinkVolumes` read through the
    library;
  - thickness rate and depth, from `flow_thickness`;
  - every face of a flow volume, from `surface_triangles`, compared as
    hexadecimal floats.
  Each comparison takes the largest absolute difference.
- **Cells**: glyph scalar, foreground and background of every cell. A
  space's foreground is not compared. The old empty U+2580 with fg == bg
  counts as a space.
- **Single impacts** (`impact_check`): one old droplet on a flat collector
  (wetness 0.025, foam 0.16) and one lantern mote (heat 0.146). They equal
  `nt_surface_response_wet`, `_heat` and `nt_foam_impact` bit for bit.

### The studies' cells depend on their operations

A full score proves an operation only if the cells change without it.
This table runs the old engine with one operation removed and counts the
cells that differ from the full run, at the nine times.

| Removed | Cells that change (0 … 4 s) |
|---|---|
| `foam`: `surface-foam-transport` | 0, 444, 1082, 1657, 1967, 2131, 2274, 2511, 2521 |
| `thickness`: both `flow-thickness-settings` | 0, 0, 0, 0, 0, 0, 54, 67, 65 |
| `thickness`: the `flow-rate` change | 0, 0, 0, 0, 0, 0, 273, 247, 247 |
| `channel`: sink evaporation (`evaporationUs` 0) | 0, 0, 0, 0, 146, 175, 182, 182, 182 |
| `channel`: both `flow-rate` changes | 0, 0, 0, 0, 0, 0, 359, 359, 359 |

### Atlas hashes

- `float` and `surface`: the old recipes reproduce the atlas capture
  hashes at 0 and 1.2 s. The SDK frames equal those old frames, so the
  SDK reproduces the atlas frames.
- `flow`: the atlas recipe `scenic-spatial-water-isolated` comes from a
  fixture generator excluded from the public tree. `components.json`
  carries only its id and times, and no file carries its commands.
  - The `flow` scene here is a reconstruction from
    `native/tests/test_surface_water.py`. Its hashes differ from the
    atlas at 0 s (atlas `137d40…`, reconstruction `3909c7…`) and at
    1.2 s (`dcdd2a…` against `cd390d…`).
  - So the `flow` score above is against the reconstruction run by the
    old engine, not against the atlas.
  - The atlas PNG differs from the reconstruction in measurable ways:
    - background `0x0f1929` (reconstruction `0x0b1424`);
    - an active prompt;
    - floor lines at x = -5, 0 and 5, in cells 26, 80 and 133, which
      gives an orthographic span of about 15;
    - z lines 56 samples apart, which gives a pitch of about -31.7°;
    - triangles 43 cells wide and 66 samples deep, which at that pitch
      means about 5.9 units deep, not the test's 4.
  - With the geometry unknown, the fit was not pursued further. A
    t = 0 hash match needs every static parameter exact.

## How the chain works

**Emitter.** The old weather emitters of a scene run as one
`NtParticleProgram` on one stepped emitter (120 Hz, Q16 quantum, 32760
limit):

- `birth` merges every emitter's schedule in the old order: per step, in
  emitter order, then ordinal. Count emitters spread their births over
  each running cycle. Spray emitters follow the flow: whole droplets of
  `fraction * delivered / particleVolume`, with delivered volume from
  `nt_flow_sample`.
- `spawn` makes the old draws for life, size, angle, leaf shape, position
  by shape and velocity spread.
- `integrate` applies gravity and drag toward the gusting wind, leaf
  flutter and lift, and cinder heat lift, then moves the particle.

**Collision.** `nt_particle_sweep` moves the particle for the step against
its emitter's colliders:

- fixed triangles for the collectors, basins and cells;
- wave triangles for the ocean, swept with the original Taylor
  trigonometry;
- up to 4 contacts, resuming 0.001 off each face.

The contact callback carries the old rules:

- rain wets the surface (`nt_surface_response_wet`), adds foam
  (`nt_foam_impact`), fills a spray particle's water cell
  (`nt_water_cell_receive`) and becomes a ring for 72 steps;
- cinders heat the surface (`nt_surface_response_heat`) and bounce with
  the surface's restitution and friction;
- leaves deposit into `NtSurfaceDeposits`: individually while the
  surface holds fewer than its cap, else merged into a tile on the struck
  triangle.

**Surfaces.**

- Wetness and heat decay per step (`nt_surface_response_step`).
- Foam is sourced by curvature and decays (`nt_foam_step`), then drifts
  (`nt_foam_transport`).
- Spheres float on the lifted facets (`nt_water_facets_sample_with`,
  `nt_float_sphere_step`).
- Flow stages are `nt_flow_sample` with `NT_FLOW_STEP_EXPONENTIAL`.
- A sink is the flow with one more reservoir of the evaporation time;
  stored water is that stage's `retained`.
- Thickness is `nt_flow_section_sample` (`NT_FLOW_SECTION_BINARY64`) and
  the faces of `nt_flow_prism`, placed by `nt_flow_prism_place`.

**Drawing.** Each frame is drawn in the old order:

- the environment, through `nt_backdrop_render` into the layer raster;
- the floor;
- the mesh, with alpha from the stage rate over the reference flux, and
  darkened by the wetter of the sink and the water cell;
- the floating bodies;
- the particles, rings, deposits and tiles, with the old owners, roles,
  priorities and samplings.

The scene is then a component that paints the raster
(`nt_layer_raster_paint`). Over it are drawn:

- the node card, placed with `nt_layer_camera_project`;
- the status line, an `NtStatusArea` in material 2's ink;
- the compact prompt, an `NtPrompt` whose caret breathes with the table
  sine;
- the header bar.

## What reality forced, and where it lives

- **Old numerics.** Bit-exact agreement needs the original's evaluation
  order and its Newton square root. The order is the same with fused
  multiply-add off. The square root is a choice of the call:
  - `square_root` in `NtRibbonOptions` and `NtSurfaceSweepOptions`;
  - `nt_water_facets_sample_with`;
  - `nt_newton_sqrt` from `numeric.h`.

  With the C library's square root, the floating spheres were one unit
  in the last place off (2.2e-16) and ribbon vertices 1–4 ulps off. With
  the Newton square root both are exact.
- **Flow response.** The stock uniformized flow differs from the original
  by up to 2e-14. `NT_FLOW_STEP_EXPONENTIAL` is the original's method:
  each input contributes a difference of unit-step responses, from a
  scaled-and-squared 24-term Taylor exponential. The test checks it
  against the original's volumes and rates bit for bit. Water cells can
  evaporate by the same response.
- **Depth rounding.** The original divides the rate by `width * speed`
  rounded first. `NT_FLOW_SECTION_BINARY64` does the same; the stock
  rounds once from exact arithmetic.
- **Volume faces.** The original stores the top faces at full depth and
  moves them by `direction * (depth - maxDepth)`. `nt_flow_prism_place`
  does exactly that. `nt_flow_section_point` (dry + depth × weight)
  rounds differently and is left as it is.

## Added to the SDK

`<nocturne/simulation.h>` (sources `simulation_flow.c`,
`simulation_contact.c`, `simulation_deposits.c`, `simulation_surface.c`):

- `NtFlow.method` (`NT_FLOW_UNIFORMIZED`, `NT_FLOW_STEP_EXPONENTIAL`),
  `series_terms` and `scaling_norm`.
- `NtFlowSection.arithmetic` (`NT_FLOW_SECTION_EXACT`, `_BINARY64`).
- `nt_flow_prism`, `nt_flow_prism_place`, `NtFlowPrismFace` and
  `NtFlowPrismRole`. The bottoms come first, then each source's top and
  boundary walls, wound outward, with per-vertex depth weights.
- `NtSurfaceCollider`, `NtSurfaceSweepOptions`, `NtSurfaceHit` and
  `nt_surface_sweep`: the earliest contact with fixed or wave-lifted
  triangles.
- `NtParticleSweepOptions`, `NtContactResponse` and `NtParticleSweep`, and
  `nt_particle_sweep`: one step's contacts, with a response callback
  (stop, or reflect with restitution and friction relative to the
  surface's velocity).
- `NtSurfaceDeposits` (`nt_surface_deposits_create`, `_set_rules`, `_add`,
  `_advance`, `_get`, `_tile`, `_count`, `_fade`, `_destroy`) and
  `NtSurfaceDepositRules`. It provides per-surface individual and tile
  caps, merge-to-tile keyed by triangle, normal, group and kind, retention
  and fade, and lowest-free-slot reuse.
- `NtFoamTransfer`, `nt_foam_transport`.
- `NtWaterCellOptions.method`.
- `nt_water_facets_sample_with`.

`<nocturne/layer_raster.h>` (additive):

- `nt_layer_raster_paint` paints a raster into a component.
- `nt_layer_camera_project` projects a point as the drawing functions do.

`<nocturne/spatial_ribbon.h>`:

- `NtRibbonOptions.interpolation` (`NT_RIBBON_LINEAR`,
  `NT_RIBBON_CATMULL_ROM`) and `subdivisions` (zero gives 8, at most 64).
  These are the original's `interpolation: catmull-rom` with
  `subdivisions`.
- `NtRibbonOptions.square_root`.

Tests:

- `tests/consumer/surface_contact.c`:
  - flow volumes and rates, and every flow-volume face, equal to the
    original's;
  - sweeps, contacts, deposits, foam transport and facet normals.
- `tests/consumer/spatial_ribbon.c`: Catmull-Rom vertices equal to the
  original's.
- `tests/consumer/layer_raster.c`: raster painted into a tree, and
  projection.

## Deviations

- **Leaf deposits use `NtSurfaceDeposits`, not the stepped emitter's
  deposit list.** That list (`NtParticleStepping.deposit_limit`,
  `nt_particle_emitter_deposits`) is append-only under one global limit.
  The original surface deposits need things it does not have:
  - a per-surface individual cap;
  - merging into tiles keyed by triangle and normal;
  - retention with lowest-free-slot reuse, which decides slots and so
    owners;
  - the contact normal and triangle.

  `surface` uses all of these: 16 individual deposits and 4 tiles by 3 s,
  all matched. Folding the two together is possible: the store could take
  the settling particle state and its `NtSurfaceHit`. That is left to the
  coordinator.
- **The node card** is painted with the paint-mix functions, not a stock
  panel. The panel's fill and border are opaque styles. The card is a
  0.91 tinted mix over the scene, and its border and text are mixed at a
  distance fade.
- **The waterfall's screen.** `waterfall_scene.py` installs into a
  caller's scene. The caller here chooses the camera ((10, 7, 12), yaw
  -35, pitch -18, fov 60) and an environment with no stars. The default
  150 stars are not drawn in this scene.
- **Stock flow bits.** `simulation_flow.c` now compiles without fused
  multiply-add. This changes the last bits of the stock uniformized path
  too. Its tests pass unchanged.
- **The recorded-impact replay** (`--impacts`) is kept in the example as
  a diagnostic. No score uses it.

## What remains

- **Not in the particle program.** These scenes do not use the following,
  so the program does not implement them:
  - rate-based emitters;
  - deposit re-entrainment by wind (the waterfall basin keeps the default
    6, which is harmless here because rain never deposits);
  - floor collisions;
  - end styles;
  - the uniform-ellipsoid shape.
- **Implemented but never compared with the old engine:**
  - snow drawing;
  - deposit retention, fade and slot reuse (covered by the unit test
    only);
  - the wave sweep's vertical-projection branch;
  - contact exhaustion.
- **Sinks and sprays created after time 0.** They are modelled only as
  created at time 0. The old engine also subtracts the volumes received
  and stored when one is created.
- **Collider tie order.** The sweep scans colliders in order, where the
  old engine walked a bounding-volume hierarchy. A chain of near-ties
  within 1e-12 could therefore resolve differently. None was observed.

## Reproduce

```sh
cmake -S . -B build && cmake --build build -j8 && ctest --test-dir build
rm -rf install && cmake --install build --prefix "$PWD/install"
cmake -S examples/surface-flow-float -B build-sff -DCMAKE_PREFIX_PATH="$PWD/install" && cmake --build build-sff
NOCTURNE_TUI_SDK=/path/to/nocturne-tui-sdk python3 tools/parity/sim_parity.py [scene ...]
```
