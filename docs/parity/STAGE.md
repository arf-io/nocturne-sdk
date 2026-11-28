# Stage components and areas

The old engine has a second widget system next to its 18 interface widgets:
the 14 source-stage component kinds (`native/src/source_stage_components.c`,
drawn by `stage_native.c`) over the source-stage scene background
(`source_stage_scene.c`), and the layout areas with their status messages
(`area_geometry.c`, `ui.c` `drawStatus`).
[`examples/stage-sheet`](../../examples/stage-sheet/README.md) mounts all of
it from stock SDK components, and
[`tools/parity/stage_parity.py`](../../tools/parity/stage_parity.py) compares
every cell (glyph, foreground, background) with the old native library.

**Result: every compared frame is identical.** 2,632 frames and 5,110,400
cells: 2,183 frames of the 14 kinds and materials, 227 area frames, 212
scene-background frames (112 of them with source-stage `quantize`), and both atlas entries at their two atlas states
(capture hashes verified) plus three more times each. In the atlas frames
the SDK draws every cell: the scene field, sky, stars, header, prompt,
indicators, areas and components.

![Old engine (left of each pair) and Stage Sheet (right)](../gallery/parity/stage.png)
![Old areas (left) and SDK areas (right)](../gallery/parity/area.png)

## How it is run

Each case is one live tree, as an application drives it: the example sets
what follows the clock (tweens, plot data, posted messages), ticks, and
publishes only when `nt_tree_pending` reports a change, through every time
in order. `--fresh` builds a new tree per frame for the kind and area
cases instead; both give the same result (scene and atlas runs are
unaffected by the flag). The live mode found two scheduling defects that per-frame
rendering cannot see: hooks that read the clock without a repaint cadence
(fixed in the example), and status areas that did not schedule their own
updates after a post (fixed in `status_area.c`, see below).

## What was compared

The cases are enumerated from the old source. Animated cases run at four
or more times.

- **Kinds:** all 16 style values for box, button, rule (and its vertical
  form), progress and scatter; cursor styles 0 to 9, the glyph override,
  the braille spinner and the tint over text; item states 0 to 3 and state
  3 dimming everywhere; the four color animations with their hue
  parameters; value tweens, bar growth and the pie sweep; reveal; digit
  zoom 1 to 4; ink and fill opacity; clamped data, substituted glyphs,
  degenerate and overflowing geometry, nodes past the screen edge;
  braille joining braille, fills over text, text over fills.
- **Materials:** all 12 old pattern kinds (with loop, mirror and
  hard-stop palettes, focus modes, rotation modes, reverse) on text, box,
  progress, bars, line, scatter, pie, donut, digits, cursor and a
  translucent fill, at 4 times each; a material slot without a pattern;
  material alpha tracks (loop, reverse with smoothing, ease-in, random,
  smooth-random) scaling glyph, fill, dot and cursor-tint opacity, with a
  pattern, and stepping per node id under the `characters` scope.
- **Areas:** every border at three opacities, padding 0/2/4, materials 1
  to 3, nested areas clipped by their parents, bottom-anchored and
  off-screen areas, a fill over stage components, all seven status modes
  including `pop` at eight times, ordered messages with margins 0 to 2 and
  a late post, queues with gaps 300 and 800 ms, priorities, derived dwell
  and a late post, count and replace-queued coalescing, the direct layout,
  and `hideEmpty` on and off as a message expires.
- **Scene background:** pixel modes 0 to 3 (cells, half blocks, vertical
  halves, braille dither) with plasma, wave, aurora and concentric
  patterns, dense twinkling stars, frequent novas with their ripple rings,
  explicit ripple and nova events, motion off, and a shifted origin, with
  components on top, at 4 times. The scene palette in every color mode
  (palette, HSV with a hue offset, RGB sine), wrap (loop, mirror, hard
  stops), easing and a single color, through colorAnimation 2 text and a
  pie.
- **Quantize:** the scene's `quantize` 1 (ANSI 16) and 2 (xterm cube, greys,
  ANSI 16) over every pixel mode with two patterns and no components, over
  a sheet of eleven components (text, box, button, progress, item, rule,
  pie, line, scatter, digits, cursor, with translucent fills and hue
  animation) in every pixel mode, and over the HSV and RGB-sine palettes,
  at 4 times each. The reduction runs on the whole frame, so every cell's
  glyph foreground and background is compared after it (sampled frames hold
  11 to 44 distinct colors after, against 700 to 1,100 before).
- **Atlas:** `stage` replays `pearl-fleet-original` (82 components, scene
  clock 0 to 1680 ms) and `area` replays `status` at 160 x 52 (wave sky,
  60 stars, workbench header and prompt, two indicators, three areas).

| Section | Cases | Frames exact | Cells equal |
|---|---:|---:|---:|
| `text` | 18 | 57 / 57 | 109,440 / 109,440 |
| `box` | 77 | 144 / 144 | 276,480 / 276,480 |
| `rule` | 106 | 509 / 509 | 977,280 / 977,280 |
| `button` | 71 | 122 / 122 | 234,240 / 234,240 |
| `item` | 27 | 95 / 95 | 182,400 / 182,400 |
| `cursor` | 39 | 163 / 163 | 312,960 / 312,960 |
| `progress` | 79 | 154 / 154 | 295,680 / 295,680 |
| `bars` | 19 | 62 / 62 | 119,040 / 119,040 |
| `pie` | 8 | 12 / 12 | 23,040 / 23,040 |
| `donut` | 7 | 11 / 11 | 21,120 / 21,120 |
| `scatter` | 68 | 92 / 92 | 176,640 / 176,640 |
| `line` | 15 | 30 / 30 | 57,600 / 57,600 |
| `digits` | 22 | 73 / 73 | 140,160 / 140,160 |
| `edge` | 9 | 30 / 30 | 57,600 / 57,600 |
| pattern materials and material alpha | 156 | 623 / 623 | 1,196,160 / 1,196,160 |
| overlap | 3 | 6 / 6 | 11,520 / 11,520 |
| areas and messages | 40 | 227 / 227 | 435,840 / 435,840 |
| scene background and palettes | 25 | 100 / 100 | 192,000 / 192,000 |
| scene `quantize` 1 and 2 | 28 | 112 / 112 | 215,040 / 215,040 |
| atlas `stage` (default, advanced, 80, 560, 1680 ms) | | 5 / 5 | 34,560 / 34,560 |
| atlas `area` (default, advanced, 0.4, 2.5, 4 s) | | 5 / 5 | 41,600 / 41,600 |

## How each part is built

| Part | Stock component | Old look from |
|---|---|---|
| text | `nt_label_mount`, cluster wrap | glyph hook: color per text index (`NtPaintCell.sequence`), reveal drops glyphs |
| box, button | framed `nt_panel_mount` + label | `nt_border_glyphs`, color by border position |
| item | `nt_item_mount` | state glyph as `NtControlMarks`, `NtControlStyle.wrap` |
| rule | `nt_rule_mount` | the old glyph sets as `NtGlyphPattern`, `backward` travel every 150 ms |
| cursor | `nt_cursor_mount`, `nt_wait_mount` | cursor glyphs, eight-frame braille spinner, pulse in the hook |
| progress, bars | `nt_progress_mount` | ramps, value from `nt_tween_sample` |
| scatter, line, edge | `nt_plot_mount` | `NT_LINE_CUT_BRESENHAM`, `NT_AVERAGE_NEWEST`, `sample_centers`, plus marker |
| pie, donut | `nt_plot_mount` | `radius`, `center`, `turn` (the old sine-table angle), `visible_degrees` |
| digits | `nt_digits_mount` | `NT_DIGITS_CELLS` with the old 4 x 5 face as data, `scale` |
| colors | `NtPaint` sampled per index | solid, or a sampler with the old HSV, palette or OKLCH formula |
| materials | `NtPaint` samplers, `nt_material_sample`, `NtPaintTrack` | the old pattern record (shared with `examples/asset-lab`) and alpha track |
| areas, messages | `nt_status_area_mount`, `nt_status_post` | the old area fill, frame and text colors as tints |
| scene background | `nt_backdrop_mount` | a FIELD layer in the scene's grid and a PAINT layer for stars and novas |
| sky | `nt_backdrop_mount` | the camera-sky example's environment layers |
| quantize 1 and 2 | `nt_tree_set_post_process` | `nt_frame_map_colors` with `nt_palette_nearest_encoded` over the old palettes as data |
| header, prompt, indicators | label, `nt_prompt_mount`, `nt_wait_mount` | the prompt stream's old options |

## What the example still carries, and why it is data

Everything left in `examples/stage-sheet` is an old formula or old data,
handed to SDK mechanisms through callbacks:

- **Compositing.** The old stage rule mixes in integer permille, truncated
  toward the source, over a flattened background, and braille dots join
  the dots beneath. `paint_mix.h` rounds to nearest, so it cannot stand in.
  The rule is an `NtPaintHook.blend` callback.
- **Colors.** The integer HSV, palette and fixed-point OKLCH formulas are
  `NtPaint` sampler callbacks. The SDK's own color conversions work in
  double precision and round differently.
- **Pie angle, reveal, cursor pulse, edge marker path, smoothstep tween.**
  These are the old arithmetic, as callbacks or values set per frame. The
  timing comes from `nt_tween_sample`.
- **Scene background, pattern material, skies.** These are old formulas
  behind backdrop layers and paint samplers. The pattern sampler and the
  environment skies are shared with the asset-lab and camera-sky examples.
- **Placement.** Node offsets and the glyph-to-index maps are data.

## What was added to the SDK

| Header | Addition |
|---|---|
| `paint.h` | `NtPaintHook.blend` with `NtPaintBlend`: a per-node compositor that sees the cell beneath and stores its result exactly. `NtPaintCell.sequence`. |
| `surface.h` | `NtSurfaceTap.blend` with `NtSurfaceBlend`. |
| `canvas.h` | `NtCanvasPixel.stamp`, `NT_AVERAGE_NEWEST`, `NtLineRule` (`ROUNDED`, `BRESENHAM`, `CUT_BRESENHAM`), `nt_canvas_line_with`. |
| `plot.h` | `NtPlotOptions.line_rule`, `radius`, `center`, `turn`, `turn_user`. `NT_DIGITS_BLOCKS` and `NT_DIGITS_CELLS` with `NtDigitsCellFace` and `NtDigitsCell` (any slot size, glyph and segment per face cell), `NtDigitsOptions.text`, `scale`, `low_glyph`, `high_glyph`, `cells`. |
| `skin.h` | `NtGlyphPattern.backward`. |
| `controls.h` | `NtControlStyle.wrap`. |
| `layout.h` | `NtBoxLayout.offset`. |
| `backdrop.h` | `nt_backdrop_mount`, `nt_backdrop_set`, `NtBackdropOptions`: backdrop layers as a component on the tree clock. |
| `notification.h` (fix) | `nt_status_post`, `nt_status_dismiss` and `nt_status_area_set` re-arm the area's update, so a host that sleeps until the next update sees messages fade and expire. |

Tests: `tests/consumer/stage.c` (compositor, newest average, line rules,
placed pie and rim inset, block and cell digit faces, backward pattern,
wrapping item, layout offset, status area wake-up) and
`tests/consumer/backdrop_view.c`.

## Quantize

The old engine reduces every cell color of the finished frame
(`nrSourceStageQuantize`, `stQuantize`). Stage Sheet installs it with
`nt_tree_set_post_process`; the pass calls `nt_frame_map_colors`, and each
color goes through `nt_palette_nearest_encoded` over a palette the example
holds as data. Quantize 1 is the 16 ANSI colors. Quantize 2 is the 216
cube colors in index order, then the 24 greys (8 + 10 i), then the ANSI
colors. The SDK search takes the lowest index on equal distances, which is
the old "first best wins, a later entry only when strictly nearer". The
old cube step picks the nearest level per channel, the lower on a tie; the
lowest-index nearest cube color is that same choice, since the nearest
colors are the products of each channel's nearest levels. This was checked
over all 16,777,216 colors for both modes (the old arithmetic copied from
`stQuantize` against the SDK call): 0 mismatches. Nothing is
hand-rolled in the example beyond the palettes.

## Dependencies and shared code

- `examples/stage-sheet` compiles `examples/asset-lab/source_pattern.c`
  (old pattern materials) and `examples/camera-sky/sky.c` with its
  `source/` files (old environment skies). `camera_sky_layers` was added
  to camera-sky to hand its layers to `nt_backdrop_mount`.
- The header, prompt and indicator options are the prompt stream's
  (`examples/prompt-catalog`), copied into Stage Sheet's own `main.c`.
  So is the old palette ramp (`palette_phase`), which asset-lab keeps
  private.
- A stock label over half blocks does not fold the half block's coverage
  into its background the way old text did. prompt-catalog's header
  matched only because it sat on a recorded backdrop. Stage Sheet's header
  folds it with a `blend` hook built on `nt_glyph_ink` and `nt_rgba_mix`.
  The general fix, a mixed-glyph mode for labels and text paint, belongs
  with `paint_mix.h`.

## Not done

- **Sine easing on material alpha tracks** is not in the cases. ASSETS
  measured `NtPaintTrack` sine easing as differing from the old table sine
  in the last bits.
- **Status action buttons and important messages** are measured by the
  prompt stream, not here.

## Reproduce

```sh
cmake -S . -B build && cmake --build build -j8 && ctest --test-dir build -j8
rm -rf install && cmake --install build --prefix "$PWD/install"
cmake -S examples/stage-sheet -B build-stage -DCMAKE_PREFIX_PATH="$PWD/install" && cmake --build build-stage
NOCTURNE_TUI_SDK=/path/to/nocturne-tui-sdk python3 tools/parity/stage_parity.py
```

A full run takes about two minutes. It writes
`build-parity/stage-parity.json` (every frame, with the first differing
cells if any) and both contact sheets. `--only SUBSTRING` limits the run to
matching cases (`--only atlas` for the atlas replays), and `--fresh`
renders each frame from a new tree.
