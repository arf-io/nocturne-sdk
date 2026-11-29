# Weather, particles and fields

Particle emitters run either analytically (a particle's state is a
function of time) or as a fixed-step simulation with birth, spawn and
integrate callbacks. Settled particles become deposits, and deposits can
merge into tiles and be released again. Optical fields (ripple trains
and analytic waves) can be sampled for motion or colour or drawn into
cell backgrounds. Cell layers paint glyphs, tints, braille dots and lines
over a resolved frame. A weather identity, such as `rain-threads` or
`snowglobe`, is a set of these settings and callbacks;
[`examples/weather-catalog`](../../examples/weather-catalog/main.c) holds 28
of them, 4 surface fields and 5 electrical-arc studies.

![Four weather identities from the weather catalog: pearl-bloom, starburst and autumn-drift at 3 s, snowglobe at 2.4 s](../gallery/areas/weather.png)

## Headers and functions

| Header | What it gives you |
|---|---|
| [`<nocturne/particle.h>`](../../include/nocturne/particle.h) | `nt_particle_emitter_create`, `_sample` (analytic), `_advance` and `_states` (stepped), `_paint`, `_draw`, `_reemit`, `_insert`, `_remove`, `_restore`; `nt_particle_view_mount` |
| [`<nocturne/particle_effect.h>`](../../include/nocturne/particle_effect.h) | Ready recipes (`NT_PARTICLE_RECIPE_BURST`, `_NOVA`, `_GLITTER`, `_RAIN`, `_SNOW`, `_EMBERS`, `_LEAVES`, `_SPARKS`, `_FIREWORK`) and `nt_particle_effect_mount` |
| [`<nocturne/deposit.h>`](../../include/nocturne/deposit.h) | `NtDeposits`: per-surface caps, tiles merged by key, retention and fade, captures |
| [`<nocturne/field.h>`](../../include/nocturne/field.h) | `nt_field_sample`, `nt_field_color`, `nt_field_draw`, `nt_ripple_field_default`, `nt_wave_field_default` |
| [`<nocturne/cell_layer.h>`](../../include/nocturne/cell_layer.h) | `NtCellLayer`: `nt_cell_layer_glyph`, `_tint`, `_dot`, `_line`, `_fill`, keyed tile compositing with `nt_cell_layer_composite` |
| [`<nocturne/numeric.h>`](../../include/nocturne/numeric.h) | Deterministic numerics: `nt_hash32`, table and series sine and cosine, series powers, a Newton square root |

Contracts: [particle emission and trails](../CONTRACTS.md#seeded-particle-emission-motion-and-trails),
[deposits](../CONTRACTS.md#deposits-tiles-and-re-emission),
[visual recipes](../CONTRACTS.md#visual-particle-recipes-and-branches),
[optical fields](../CONTRACTS.md#optical-fields-ripple-trains-and-analytic-waves).

## Options

- **Stepping.** `NtParticleStepping` sets the step rate and fixed-point
  quantum and holds the deposit store. `NtParticleProgram` supplies
  `evaluate`, `emit` and `paint`, and for stepped emitters `birth`, `spawn`,
  `integrate`, `settle` and `reemit`; `NtParticleRandom`
  chooses the random source.
- **Deposits.** A settled particle is kept as a deposit up to a cap, then
  merged into a tile by a key the caller names. `nt_particle_emitter_reemit`
  releases particles from a tile.
- **Fields.** Ripple trains with speed, width, strength and lifetime;
  analytic waves; a falloff and palette for colour.
- **Cell layers.** Glyph stamps over the flattened cell, tints, braille dots
  and lines, and tiles with separate glyph and background weights, all
  under the mix rules of `<nocturne/mix.h>`.

## The example

`examples/weather-catalog` draws each identity on a 100 × 40 study screen:
a solid background with the default starfield, the weather in the same
layer raster, and a header and prompt drawn by stock components.

```sh
cmake -S examples/weather-catalog -B build-weather -DCMAKE_PREFIX_PATH="$PWD/install"
cmake --build build-weather
./build-weather/weather_catalog --list
./build-weather/weather_catalog weather/rain-threads --time 2.4
./build-weather/weather_catalog weather/snowglobe --time 16 --particles states.tsv
./build-weather/weather_catalog surface-field/silk-tide --time 1.2 --dump field.tsv
```

`--list` prints the 40 names: 28 `weather/` identities, 4 `surface-field/`
fields, 5 `electrical/` studies and 3 `atlas/` screens.

## Tests

| Test | What it checks |
|---|---|
| `particles` ([`tests/consumer/particles.c`](../../tests/consumer/particles.c)) | Schedules and motion, seeding, limits, the mounted view, dropped births, allocation and exact motion boundaries |
| `particle_program` ([`tests/consumer/particle_program.c`](../../tests/consumer/particle_program.c)) | Births and stepped programs |
| `particle_tiles` ([`tests/consumer/particle_tiles.c`](../../tests/consumer/particle_tiles.c)) | Merging by key, the deposit cap, refusal, re-emission and captures |
| `particle_effects` ([`tests/consumer/particle_effects.c`](../../tests/consumer/particle_effects.c)) | Radial and sway motion, glitter and the recipes, the mounted effect, branch timing and drawing |
| `deposits` ([`tests/consumer/deposits.c`](../../tests/consumer/deposits.c)) | Caps, slots, piles and captures |
| `fields` ([`tests/consumer/fields.c`](../../tests/consumer/fields.c)) | Optical falloff, the ripple clock and precision, wave precision, palettes and paint |
| `cell_layer` ([`tests/consumer/cell_layer.c`](../../tests/consumer/cell_layer.c)) | Numerics, mixing, painting and fields on a cell layer |
| [`tools/scenes/check_documents.py`](../../tools/scenes/check_documents.py) | `weather-rain-threads.json`, `weather-snowglobe.json` and `surface-field-silk-tide.json` against `weather_catalog` at 0.6, 1.2 and 2.4 s |
