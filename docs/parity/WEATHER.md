# Weather parity

The 28 named weather identities, the 4 named surface fields, three
electrical-arc studies and the atlas `emitter`, `field` and `floor` states
of nocturne-tui-sdk 1.0.0, drawn whole by
[`examples/weather-catalog`](../../examples/weather-catalog) through SDK
components, and compared with the old native library cell by cell: glyph
scalar, foreground RGB and background RGB.

![Weather identities, old engine left, SDK right](../gallery/parity/weather.png)
![Surface fields](../gallery/parity/fields.png)
![Electrical arc studies](../gallery/parity/electrical.png)

## Result

- **Every painted study frame is equal on every cell:** 920,000 of
  920,000 cells over 230 frames. Nothing is excluded: the header bar and
  the prompt are SDK components and are scored.
- 36 tail frames past every lifetime match too (144,000 of 144,000), but
  they are empty on both sides and are not counted above.
- The items are the 28 identities and the 4 fields, the snow-settling
  variant (snowglobe with 15 to 16 s lives) and five electrical-arc
  studies. They include repeating, straight (`jitter: 0`) and explicitly
  seeded arcs.
- **Simulated particles match bit for bit:** 347 of 347 states (Q16
  position and velocity, phase, birth step, life). This covers
  silver-squall, snowglobe and the settling variant, whose flakes become
  SDK deposits.
- **Atlas.** `emitter` (autumn), `field` (silk) and `floor` (leaf anatomy)
  replay exactly from `native/recipes.json` (capture hashes match). The SDK
  draws all six states equal on all 8,320 cells. So are all the replays at
  later times:
  - autumn at 3, 5, 8, 12, 15, 17, 20 and 30 s: tumbling leaves, settled
    leaves, and from 17 s the floor's merged deposit tiles (at 30 s, 100
    deposits and 55 tiles holding 80 leaves);
  - autumn with the old `aggregate-reemit` op. One leaf is released at
    17.5 s, while births still run, and scored at 18, 20 and 30 s. A whole
    three-leaf tile is released at 25 s and scored at 26 and 35 s;
  - leaf anatomy at 5, 15, 20 and 30 s, and silk at 3 and 5 s.
- **Atlas particles.** Every autumn replay also compares each live leaf's
  Q16 position and velocity, phase, birth step and life with the old
  engine's, re-emitted leaves included: 548 of 548 states (see the table).
  Sheet: ![Atlas states, old left, SDK right](../gallery/parity/weather-atlas.png)
- **`electrical` atlas:** not reproduced. Its recipe is not in the public
  tree, and no fixture snapshot hashes to its capture.

## Method

**The study scene.** Each item is the catalogue's own study,
`study-<identity>-isolated` from `native/examples/gallery_cases.py`: a
100 x 40 screen, the authored camera and emitter, and the default solid
environment with 150 stars. `tools/parity/old_weather.py` replays it. The
electrical studies use the same screen and camera, with arcs that the
example prints as old commands (`--commands`). The atlas scenes are
160 x 52.

**What the example draws.** The example draws the whole frame:

1. The environment (the solid or plasma field) and the default starfield,
   drawn through `nt_backdrop_render` into the scene's `NtLayerRaster`.
2. Simulated weather, leaves, the floor, electrical arcs and the
   non-source surface fields, drawn into the same raster as tagged
   fragments.
3. The raster's stock one-owner-per-cell rule resolves the cells.
4. The source painters (kinetic, atelier, observatory, corona, studio,
   world, thermal and the source-painted fields) paint `NtCellLayer` cells.
5. SDK components draw the old chrome last, as the original did: the
   header bar, the compact prompt, and the status line and text widgets in
   the atlas scenes.

**Times.** Each item is scored at six times evenly spaced over its painted
span, plus 8 s. The painted span runs from the first to the last 50 ms step
at which the old engine paints anything. Fixed times are used for the
repeating arc and the snow-settling variant.

**Scores** (`build-parity/weather-parity.json`, written by
`tools/parity/weather_parity.py`):

- `full`: every cell equal. The old engine's empty U+2580 with
  fg == bg counts as a space.
- `weather`: the cells either side changed relative to the old scene
  without its weather, used to classify cells.
- `particles`: the simulated identities' particle states, as above.

| Item | Times (s) | All cells | Particle states |
|---|---|---|---|
| `weather/pearl-bloom` | 0.05, 0.73, 1.41, 2.09, 2.77, 3.45, 8 | 28000/28000 | – |
| `surface-field/silk-tide` | 0.05, 0.71, 1.37, 2.03, 2.69, 3.35, 8 | 28000/28000 | – |
| `weather/corona-flare` | 0.05, 0.62, 1.19, 1.76, 2.33, 2.9, 8 | 28000/28000 | – |
| `weather/pinfire` | 0.05, 0.63, 1.21, 1.79, 2.37, 2.95, 8 | 28000/28000 | – |
| `weather/lantern-motes` | 0.05, 0.63, 1.21, 1.79, 2.37, 2.95, 8 | 28000/28000 | – |
| `surface-field/satin-rings` | 0.05, 0.62, 1.19, 1.76, 2.33, 2.9, 8 | 28000/28000 | – |
| `weather/rain-threads` | 0.05, 0.63, 1.21, 1.79, 2.37, 2.95, 8 | 28000/28000 | – |
| `weather/snow-dust` | 0.05, 0.63, 1.21, 1.79, 2.37, 2.95, 8 | 28000/28000 | – |
| `weather/chrysanthemum` | 0.05, 1.03, 2.01, 2.99, 3.97, 4.95, 8 | 28000/28000 | – |
| `weather/branchlight` | 0.05, 1.03, 2.01, 2.99, 3.97, 4.95, 8 | 28000/28000 | – |
| `weather/hearth-spray` | 0.05, 1.03, 2.01, 2.99, 3.97, 4.95, 8 | 28000/28000 | – |
| `surface-field/opal-fronts` | 0.05, 0.27, 0.49, 0.71, 0.93, 1.15, 8 | 28000/28000 | – |
| `weather/wire-rain` | 0.2, 1.15, 2.1, 3.05, 4, 4.95, 8 | 28000/28000 | – |
| `weather/pearl-flurry` | 0.2, 1.15, 2.1, 3.05, 4, 4.95, 8 | 28000/28000 | – |
| `weather/fractured-sun` | 0.05, 0.84, 1.63, 2.42, 3.21, 4, 8 | 28000/28000 | – |
| `weather/livewire` | 0.05, 0.25, 0.45, 0.65, 0.85, 1.05, 8 | 28000/28000 | – |
| `weather/copper-cinders` | 0.05, 0.77, 1.49, 2.21, 2.93, 3.65, 8 | 28000/28000 | – |
| `surface-field/interference-tide` | 0.05, 0.84, 1.63, 2.42, 3.21, 4, 8 | 28000/28000 | – |
| `weather/slantfall` | 0.05, 0.43, 0.81, 1.19, 1.57, 1.95, 8 | 28000/28000 | – |
| `weather/crystalline-drift` | 0.05, 0.84, 1.63, 2.42, 3.21, 4, 8 | 28000/28000 | – |
| `weather/ejecta-shell` | 0.05, 1.03, 2.01, 2.99, 3.97, 4.95, 8 | 28000/28000 | – |
| `weather/starburst` | 0.05, 1.03, 2.01, 2.99, 3.97, 4.95, 8 | 28000/28000 | – |
| `weather/forked-voltage` | 0.05, 1.03, 2.01, 2.99, 3.97, 4.95, 8 | 28000/28000 | – |
| `weather/solar-cinders` | 0.05, 0.93, 1.81, 2.69, 3.57, 4.45, 8 | 28000/28000 | – |
| `weather/leaf-ribbon` | 0.05, 0.93, 1.81, 2.69, 3.57, 4.45, 8 | 28000/28000 | – |
| `weather/storm-volume` | 0.05, 0.92, 1.79, 2.66, 3.53, 4.4, 8 | 28000/28000 | – |
| `weather/snowfall-volume` | 0.05, 1.03, 2.01, 2.99, 3.97, 4.95, 8 | 28000/28000 | – |
| `weather/pressure-shell` | 0.05, 0.97, 1.89, 2.81, 3.73, 4.65, 8 | 28000/28000 | – |
| `weather/thermal-cinders` | 0.05, 1.33, 2.61, 3.89, 5.17, 6.45, 8 | 28000/28000 | – |
| `weather/autumn-drift` | 0.1, 1.37, 2.64, 3.91, 5.18, 6.45, 8 | 28000/28000 | – |
| `weather/silver-squall` | 0.05, 0.7, 1.35, 2, 2.65, 3.3, 8 | 28000/28000 | 89/89 |
| `weather/snowglobe` | 0.05, 1.18, 2.31, 3.44, 4.57, 5.7, 8 | 28000/28000 | 120/120 |
| `weather/snowglobe#settle` | 8, 9.5, 10, 11, 12, 14, 20 | 28000/28000 | 138/138 |
| `electrical/fork` | 0.05, 0.34, 0.63, 0.92, 1.21, 1.5, 8 | 28000/28000 | – |
| `electrical/ladder` | 0.25, 0.45, 0.65, 0.9, 1.95, 3.8, 8 | 28000/28000 | – |
| `electrical/pair` | 0.05, 0.45, 0.85, 1.25, 1.65, 2.05, 8 | 28000/28000 | – |
| `electrical/straight` | 0.05, 0.45, 0.85, 1.25, 1.65, 2.05, 8 | 28000/28000 | – |
| `electrical/seeded` | 0.05, 0.36, 0.67, 0.98, 1.29, 1.6, 8 | 28000/28000 | – |

| Atlas | State | Time (s) | Capture hash | SDK, all cells | Live particles identical | Old floor: deposits / tiles / leaves in tiles |
|---|---|---|---|---|---|---|
| `emitter` | default | 0 | yes | 8320/8320 | 0/0 | 0 / 0 / 0 |
| `emitter` | advanced | 1.2 | yes | 8320/8320 | 13/13 | 0 / 0 / 0 |
| `emitter` | replay-3000ms | 3 | – | 8320/8320 | 31/31 | 0 / 0 / 0 |
| `emitter` | replay-5000ms | 5 | – | 8320/8320 | 51/51 | 0 / 0 / 0 |
| `emitter` | replay-8000ms | 8 | – | 8320/8320 | 67/67 | 14 / 0 / 0 |
| `emitter` | replay-12000ms | 12 | – | 8320/8320 | 73/73 | 48 / 0 / 0 |
| `emitter` | replay-15000ms | 15 | – | 8320/8320 | 73/73 | 78 / 0 / 0 |
| `emitter` | replay-17000ms | 17 | – | 8320/8320 | 70/70 | 100 / 1 / 1 |
| `emitter` | replay-20000ms | 20 | – | 8320/8320 | 47/47 | 100 / 28 / 33 |
| `emitter` | replay-30000ms | 30 | – | 8320/8320 | 0/0 | 100 / 55 / 80 |
| `emitter` | reemit 1 of tile 0 at 17.5 s | 18 | – | 8320/8320 | 73/73 | 100 / 7 / 7 |
| `emitter` | reemit 1 of tile 0 at 17.5 s | 20 | – | 8320/8320 | 47/47 | 100 / 28 / 33 |
| `emitter` | reemit 1 of tile 0 at 17.5 s | 30 | – | 8320/8320 | 0/0 | 100 / 56 / 80 |
| `emitter` | reemit 3 of tile 2 at 25 s | 26 | – | 8320/8320 | 3/3 | 100 / 54 / 77 |
| `emitter` | reemit 3 of tile 2 at 25 s | 35 | – | 8320/8320 | 0/0 | 100 / 54 / 80 |
| `field` | default | 0 | yes | 8320/8320 | – | – |
| `field` | advanced | 1.2 | yes | 8320/8320 | – | – |
| `field` | replay-3000ms | 3 | – | 8320/8320 | – | – |
| `field` | replay-5000ms | 5 | – | 8320/8320 | – | – |
| `floor` | default | 0 | yes | 8320/8320 | – | – |
| `floor` | advanced | 1.2 | yes | 8320/8320 | – | – |
| `floor` | replay-5000ms | 5 | – | 8320/8320 | – | – |
| `floor` | replay-15000ms | 15 | – | 8320/8320 | – | – |
| `floor` | replay-20000ms | 20 | – | 8320/8320 | – | – |
| `floor` | replay-30000ms | 30 | – | 8320/8320 | – | – |
| `electrical` | default | 0 | – | not compared | – | – |
| `electrical` | advanced | 1.2 | – | not compared | – | – |

The floor's tiles, old left, SDK right (autumn at 17, 20 and 30 s; the
re-emission frames at 20, 26 and 35 s):
![Floor tiles](../gallery/parity/weather-floor-tiles.png)

## Reproduce

```sh
cmake -S . -B build && cmake --build build -j8 && ctest --test-dir build -j8
rm -rf install && cmake --install build --prefix "$PWD/install"
cmake -S examples/weather-catalog -B build-weather -DCMAKE_PREFIX_PATH="$PWD/install"
cmake --build build-weather
NOCTURNE_TUI_SDK=/path/to/nocturne-tui-sdk python3 tools/parity/weather_parity.py
./build-weather/weather_catalog weather/snowglobe --time 12 --lifetime 15000,16000
./build-weather/weather_catalog atlas/emitter --time 1.2 --dump autumn.tsv
./build-weather/weather_catalog atlas/emitter --time 26 --reemit 25000:2:3:1.5,4,-0.5
```

`WEATHER_CATALOG` names another example binary for the tool.

## What the SDK gained

- `<nocturne/numeric.h>`: deterministic numerics with no approximating
  libm.
  - `nt_hash32`: lowbias32.
  - `nt_table_sin` / `nt_table_cos`: 4096-segment Q30 table, degrees.
  - `nt_series_sin` / `nt_series_cos`: 12-term Taylor, radians.
  - `nt_series_exp_negative`, `nt_series_pow`, `nt_series_pow_unit`,
    `nt_newton_sqrt`.
  - Compiled with `-ffp-contract=off`, as the original was.
- `<nocturne/cell_layer.h>`: `NtCellLayer`, painting after resolve.
  - Glyph stamps over the flattened cell, tints, braille dots, and braille
    lines with the original clip and rounding.
  - Keyed tile compositing with separate glyph and background weights and
    per-cell placement.
  - `NtCellMix` and `NtCellFlatten` rules.
- `<nocturne/particle.h>`:
  - Deposits: `NtParticleStepping.deposit_limit` sets a per-emitter cap,
    and an integrate that sets `settled` keeps the particle as a deposit,
    read with `nt_particle_emitter_deposits`. Autumn's floor caps at 100,
    snow's at 256.
  - Tiles: `NtParticleStepping.tile_limit` merges settled particles past
    the deposit cap into `NtParticleTile`s. The program callbacks are:
    - `merge` names the tile key (four integers) or refuses the particle;
    - `merged` sets the appearance (`color`, `user`) when a tile opens or
      counts another particle.

    A particle joins the first held tile with its key, or else opens the
    lowest free slot. With no slot free it is dropped, as is overflow when
    the limit is zero. Tiles are read with `nt_particle_emitter_tiles`.
  - Re-emission: `nt_particle_emitter_reemit(emitter, slot, count,
    velocity)` releases particles from a tile into the lowest free slots,
    as copies of the tile's first particle born at the current step. The
    `reemit` callback then adjusts each one by its index. It is all or
    nothing: refusals and callback errors change nothing, and the tile's
    slot is freed at zero.
  - `NtParticleState.serial` counts every creation, births and
    re-emissions. It is the identity the old engine colors by, kept apart
    from the birth ordinal, so a re-emission does not shift the birth
    schedule.
  - `NtParticleRandom`: a selectable random source.
  - `NtParticleProgram`: `evaluate`, `emit_shared`, `emit`, `paint`.
    Primitives are drawn pass by pass by `nt_particle_emitter_paint`.
  - `NtParticleStepping` makes a fixed-step simulation, with `birth`,
    `spawn` and `integrate` callbacks, lowest-free-slot allocation and
    fixed-point quantization, through `nt_particle_emitter_advance` and
    `nt_particle_emitter_states`. The analytic queries refuse a stepped
    emitter.
- `<nocturne/field.h>`: `NtCellField` / `nt_cell_field_paint`, a per-cell
  formula over a rectangle (replace, tint, glyph).
- `<nocturne/layer_raster.h>` (SIM's raster), extended additively:
  - `nt_layer_raster_cell_with` and `nt_layer_raster_frame_with`, a
    replaceable cell rule. The callback sees each cell's eight samples:
    background and kept fragments.
  - `nt_layer_raster_background_at`, so a layer can blend into sample
    backgrounds; the non-source surface fields do.
  - SIM's parity (`tools/parity/sim_parity.py`) reruns unchanged on this
    branch.
- `<nocturne/backdrop.h>`: a view with a `raster` draws its sample stage
  into that `NtLayerRaster`. Fields set backgrounds; dot starfields add
  fragments tagged `star_tag`. Stars and weather then share one fragment
  list per sample. This is the mechanism CAMERA's private list can move
  onto. Two rules differ from that private list:
  - duplicates merge only under a nonzero owner;
  - a field's `sampling`/`contrast` give way to the raster's resolve.
- `<nocturne/spatial.h>`: `NtSpatialCamera.tolerance` accepts a basis
  within a stated distance of orthonormal. A table-sine camera, off by
  about 1e-9, is then used as given instead of renormalized.
- `<nocturne/paint_mix.h>`: the `nt_rgba_mix` contract now says each
  operation rounds in binary64, never fused into a multiply-add (see the
  silk cells below).
- Tests:
  - `tests/consumer/cell_layer.c` and `tests/consumer/particle_program.c`.
  - `tests/consumer/particle_tiles.c`. It covers merging by key, the
    deposit cap, dropping and refusal, re-emission (serials, birth step,
    quantization, rollback on a callback error, no free slot), re-settling
    into a tile, slot reuse and births left unshifted.
  - `tests/consumer/paint_mix.c` gains the silk case: 56 toward 11 at 0.9
    is 16.
  - `tests/consumer/layer_raster.c` (custom resolve, background read).
  - `tests/consumer/backdrop.c` (drawing into a raster).
  - `tests/consumer/spatial.c` (camera tolerance).

## What lives in the example

Formulas and data only: each family's samplers as program callbacks; ring
and tile formulas as cell-field shaders; the leaf, floor, arc and field
curves; the old star look and plasma formula; the chrome looks as
component options; and the ink wheel.

The floor tiles are data and formulas in `volume.c`:
- the key is the 3-unit floor cell of the settled position;
- the tile keeps the opening leaf's ink at that step;
- re-emission seeds from the tile's first seed and the index, and starts
  at a random point of the cell 0.15 above the floor;
- each tile is drawn as two half-block triangles 0.008 above the floor,
  all under owner 3, at opacity `clamp(count * 0.055, 0.08, 0.6)`, after
  the deposits.

The old numeric helpers in `source/old_math.c` are shared with
camera-sky: the table sine, `nrOklch` and `nrMix`.

Random sources:

- The observatory family draws through `nt_particle_random`.
- The other families use their own hash with seeds modified per particle.
  They set the emitter's random source only for stock draws.

## The hue wheel

The source painters index a 360-entry wheel by rounded hue. The wheel is
`nrWindowPaletteSourceTextInk(.83, .10, h)` (`window_palette_source.c`),
which calls `nrWindowPaletteSourceOklch(830, 1000, h*1000)`
(`window_palette_kernel.inc`). That is a Q20 fixed-point OKLCH converter:

- **Inputs.** `L = l*2^20/1000` and `C = c*2^20/10000` as integers. The
  phase is `(h mod 360000)*1024/360000`, truncated.
- **Hue.** a and b are `C*SINE[phase+256]/1000` and `C*SINE[phase]/1000`,
  from a 1024-entry Q1000 sine table, truncated toward zero.
- **LMS.** The LMS rows use integer coefficients over 10^6, truncated, and
  each is cubed as `(v*v/2^20)*v/2^20`.
- **RGB.** The RGB rows use integer coefficients over 10^6.
- **Gamut.** Out of gamut, chroma is bisected over integers for 14 steps
  with `(low+high+1)/2`.
- **Encoding.** Each channel is encoded by binary search over 255 Q20 sRGB
  transfer boundaries (`value > boundary`).

`nt_color_to_rgba(OKLCH(.83, .1, h), NT_GAMUT_REDUCE_CHROMA)` computes in
doubles, so it differs by one unit in one channel on 99 of the 360 hues.
The example therefore ships the original bytes in `palette.inc`,
regenerated by `tools/parity/weather_palette.py`.

The seam is `--wheel sdk`, which builds the same wheel through
`nt_color_to_rgba`. To match the original bytes, the SDK conversion needs a
fixed-point OKLCH option: the integer steps, truncation and table above, the
integer chroma bisection, and the transfer-boundary encoder. The coming
deterministic math module would not be enough by itself, because the
difference is integer rounding, not libm.

## Residuals

None: every scored frame is equal on every cell.

**The former silk residual at 5 s: cells (0, 0) and (61, 0).** Earlier
builds left these cells one unit low in red. The cause has been traced
to the operation:

- **The samples are not the cause.** All eight samples of both cells and
  the resolved cells are byte-identical between the earlier build and
  this one. At (0, 0) the resolved background is 0x382730; at (61, 0) the
  braille foreground is 0x382831.
- **The header fill rounded differently.** It mixes 0x0b1118 in at 0.9,
  and the red channel is `floor(56 + (11 - 56) * 0.9 + 0.5)`.
  - In plain binary64, `(11 - 56) * 0.9` rounds to exactly -40.5, so the
    sum is 15.5 and the result is 16 (0x10). That is the original's
    `nrMix`.
  - The earlier library fused it into one `fmadd` (Apple clang contracts
    by default on arm64). That computes 15.4999999999999982 and gives 15
    (0x0f).
  - `objdump` of the earlier `paint_mix.c.o` shows `fmadd` in
    `nt_rgba_mix` and `nt_paint_mix_fill`; the current object has none.
- **The fix.** The integration branch builds every library source with
  `-ffp-contract=off` (commit 1d4af4e). The header contract and a test
  now hold `nt_rgba_mix` to unfused rounding. Against the earlier library
  the test's case returns 15; against this one, 16.
- **Correction.** The earlier note "the fill rounds identically on both
  sides" was wrong.

## Deviations from the brief

- **Tiles start at 17 s, not 15 s.** The old floor reaches 100 deposits
  between 16 and 17 s; at 15 s and 16 s there are 78 and 89 deposits and
  no tiles. 15 s is scored anyway, with 17 s as the first-tile frame.
- **The example links `Nocturne::spatial` only.** It brings in
  `Nocturne::nocturne`. Linking both listed `libnocturne.a` twice, and
  the linker warned about the duplicate.

- **Electrical arcs.** They are drawn as layer-raster lines with the
  leader, jitter and flicker formulas in the example. The SDK's visual
  branches are 2D cell segments, while these arcs are 3D point graphs with
  a growing leader.
- **The `field` atlas.** Its non-source surface fields are a formula in the
  example that blends into raster backgrounds. That is not `nt_field`.
- **Adjacent defect, not fixed.** `examples/model-view/main.c:142` warns
  "missing field 'ambient' initializer": `NtSpatialLight` grew a field.
  That example is from the 3D stream's commits, not this stream's.
- **Adjacent defect, not fixed.** `examples/surface-lab` does not build
  against the merged tree. `nt_surface_shade` is declared both in
  `shade.h` (WINDOW) and in `simulation.h`; both declarations are on
  `parity/tui-sdk-validation` itself.
- **Overlap with other streams.**
  - `numeric.h` overlaps with the table and series math other streams
    carry.
  - `cell_layer.h` overlaps with CAMERA's `nt_frame_ink_*`.
  - The wheel needs a fixed-point OKLCH option in the SDK.
