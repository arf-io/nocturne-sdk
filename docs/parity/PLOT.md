# PLOT parity: charts across sampling, reveal, state and material; the material screen

Measured against nocturne-tui-sdk 1.0.0 (native library), cell for cell:
glyph scalar, foreground RGB and background RGB.

## Results

### Chart kinds over every sampling mode, reveal time, state and material

The chart kinds are the old geometric widgets, kinds 6 to 13 in `ui.c`
(`drawWidgets` routes them to `nrDrawPlot`): progress, bars, pie, donut,
scatter, line, digits and edge. They are the only kinds whose command takes
`sampling`, `revealMs` and `replay` (`commands.c` `planWidget` rejects
them on any other kind). Values are not tweened: `changedUs` is recorded
but never drawn, so a mid-reveal change is an instant switch, measured as
such.

**Main matrix: 11 kinds × 7 sampling modes × 8 states × 11 times.**

- **Kinds.** The eight start from their atlas default requests. Three
  variants are added: scatter with the plus marker (`mode: 1`), and pie
  and donut turned by `startAngle: 30` and cut by `sweepAngle: 270`.
- **Sampling.** Every mode the command accepts: `inherit` under the stock
  hybrid scene, under a `cell` scene and under a `half` scene, plus
  `cell`, `half`, `braille` and `hybrid`.
- **States.**
  - enabled
  - disabled (`enabled: false`)
  - pulse (`active: true`)
  - disabled and pulse together
  - selected
  - change (the atlas active value and data arrive at 0.8 s)
  - replay (the same change with `replay: true`)
  - border (`border: rounded`, `padding: 1`)
- **Times.** 0, 0.1, 0.2, 0.4, 0.6, 0.8, 1.0, 1.2, 1.4, 1.6 and 2.4 s,
  across a 1.6 s reveal.

**Pattern-material matrix: 8 kinds × 4 pattern materials × 3 sampling
modes × 2 states × 6 times.**

- **Materials.** The old `material` op with a pattern: plasma, wave,
  concentric and diamond, on asset-lab's palettes.
- **Sampling.** `cell`, `half` and `braille`.
- **States.** Enabled and pulse.
- **Times.** 0, 0.2, 0.6, 1.0, 1.6 and 2.4 s.

The old engine colors every lit dot from the pattern at the dot's own
center, so a chart under a plasma shows about 200 distinct foregrounds.

**Scoring.** All 1,520 cells of rows 1 to 19 of the 80 × 24 screen are
scored: the widget's whole screen. Row 0 and rows 20 to 23 are the old
workbench header and prompt, which the widget sheet does not draw; the
material screen below scores that chrome.

| Kind | Material | Frames | Frames exact | Cells equal |
|---|---|---|---|---|
| progress | none | 616 | 616 | 936,320 / 936,320 |
| bars | none | 616 | 616 | 936,320 / 936,320 |
| pie | none | 616 | 616 | 936,320 / 936,320 |
| donut | none | 616 | 616 | 936,320 / 936,320 |
| scatter | none | 616 | 616 | 936,320 / 936,320 |
| line | none | 616 | 616 | 936,320 / 936,320 |
| digits | none | 616 | 616 | 936,320 / 936,320 |
| edge | none | 616 | 616 | 936,320 / 936,320 |
| scatter, plus marker | none | 616 | 616 | 936,320 / 936,320 |
| pie, start 30, sweep 270 | none | 616 | 616 | 936,320 / 936,320 |
| donut, start 30, sweep 270 | none | 616 | 616 | 936,320 / 936,320 |
| each of the eight kinds | pattern | 144 | 144 | 218,880 / 218,880 |
| **All** | | **7,928** | **7,928** | **12,050,560 / 12,050,560** |

Every state (847 frames each), every sampling mode (968 frames each) and
every pattern (288 frames each) is exact.

The matrix discriminates:

- Each configuration passes through 4 to 11 distinct old frames over the
  reveal.
- Cell, half and braille sampling each yield only their own glyph family
  (█, ▀, braille), so a wrong mode or a missing reveal cannot pass.

Two defects were found and fixed along the way:

- The bordered progress caught a meter sized to the box instead of the
  inner rectangle (an example bug).
- The digits at 1.4 s caught a one-unit OKLCH conversion difference.

### Atlas widgets

`tools/parity/widget_parity.py`: 18 of 18 kinds exact in both atlas
states (rectangle and outside), after every change here.

### Atlas `material`, whole frame

`mixed-materials`, 160 × 52, replayed exactly as the atlas captured it
(cell hash verified for both states), against `examples/mixed-materials`.
All 8,320 cells are scored, nothing excluded: the header, prompt and status
rows count.

| State | Time | Cells equal | Atlas hash |
|---|---|---|---|
| default | 0 s | 8,320 / 8,320 | match |
| advanced | 1.2 s | 8,320 / 8,320 | match |
| sweep | 0, 0.1, 0.2, 0.4, 0.6, 0.8, 1.0, 1.2, 1.4, 1.6, 2.0, 3.0 s | 8,320 / 8,320 each | n/a |

These counts hold even without folding the old engine's empty half blocks
into spaces: only a space's invisible foreground is normalized.

Contact sheets (old left, SDK right):
[charts.png](../gallery/parity/charts.png),
[material-frame.png](../gallery/parity/material-frame.png).

## How to reproduce

```sh
cmake -S . -B build && cmake --build build -j8 && ctest --test-dir build -j8
rm -rf install && cmake --install build --prefix "$PWD/install"
cmake -S examples/widget-sheet -B build-widgets -DCMAKE_PREFIX_PATH="$PWD/install" && cmake --build build-widgets
cmake -S examples/mixed-materials -B build-mixed -DCMAKE_PREFIX_PATH="$PWD/install" && cmake --build build-mixed
export NOCTURNE_TUI_SDK=/path/to/nocturne-tui-sdk
python3 tools/parity/old_widgets.py build-parity/widgets && python3 tools/parity/widget_parity.py
python3 tools/parity/plot_parity.py            # build-parity/plot-parity.json, charts.png (about 90 s)
python3 tools/parity/material_frame_parity.py  # build-parity/material-frame-parity.json, material-frame.png
```

## What the old engine does, and what was missing

`nrDrawPlot` composes every chart the same way:

1. A lit cell's eight samples start as the cell beneath, flattened to one
   color (`flatCell`: the background mixed toward the ink by glyph
   coverage).
2. Under a pattern material, a covered sample's ink is the pattern sampled
   at that sample's center.
3. Covered samples mix their ink over the flattened ground at the widget
   alpha (0.38 when disabled). Uncovered samples keep the ground.
4. `nrResolveSamples` reduces the tile:
   - cell sampling writes a full block of the covered mean over the ground;
   - half sampling writes ▀ over all eight samples;
   - braille and hybrid write the dot mask.
5. Cells without ink are left alone.

Before this work the SDK plot filled its box and averaged ink samples
alone. That matched braille without a material, the only case the atlas
uses, but not cell or half sampling, a disabled widget, a pattern material,
or anything drawn over a backdrop.

The reveal is a smoothstep from creation (or from `replay`):

- bars grow, their color brightened by the revealed level;
- progress extends;
- pies sweep;
- scatter, line, digits and edge are wiped in by sample column.

The SDK had no reveal on digits and no way to color a bar by its revealed
level.

Old lines offset the minor axis from the start, rounded half away from it.
That is exactly `NT_LINE_BRESENHAM`: 0 of 585,728 test segments differ,
while the stock `NT_LINE_ROUNDED` differs on 98,798 of them. The atlas line
matched only because of its geometry. The material screen's line did not
(12 cells).

## Added to the SDK

All additions are additive: new fields at the end of records and new
functions, with zero values keeping the stock behavior.

Tests are in `tests/consumer/plot_ground.c`. Seven targeted breaks of the
new code were each confirmed to fail it.

| Header | Addition |
|---|---|
| `canvas.h` | `NtCellRule` (`NT_CELL_RULE_MEAN`, `NT_CELL_RULE_BLOCK`) and `nt_cell_sample_rule`: cell sampling of a covered tile as a full block of its covered mean over the mean of the colors beneath. `NtSampleOptions` itself is unchanged, so positional initializers elsewhere keep compiling. |
| `paint_mix.h` | `nt_glyph_flatten(glyph, style, mix)`: the one color a cell reads as. This is the fold `nt_paint_mix_cell` already used, now shared and public. |
| `plot.h` | `NtPlotGround` (`kind` `NT_PLOT_GROUND_FILL` or `NT_PLOT_GROUND_BENEATH`, `ink_alpha`, `mix`) and `NtPlotOptions.ground`. |
| `plot.h` | `NtPlotOptions.cell_rule`. |
| `plot.h` | `NtPlotOptions.ink` (`NtPlotInk`): a per-datum color callback seeing `NtPlotInkAt`, with the point as drawn, the reveal progress and the clock, plus a repaint cadence. |
| `plot.h` | `NtPlotOptions.bar_horizontal`: bars run along x, in slots stacked down the rows. |
| `plot.h` | `NtPlotOptions.sample_paint` (`NtPlotPaint`: paint, origin, index, conversion, repaint cadence): every lit sample's ink taken from an `NtPaint` at the sample's center. |
| `plot.h` | `NtDigitsOptions.reveal` (wipe), `.ground`, `.cell_rule` and `.sample_paint`, for the segments face. |

Internally, `src/plot.c` gains `nt_chart_cell`, which takes one tile
through the sample paint, the ground, the ink alpha and the sampler. Plots
and digits share it, along with the reveal sampling and scheduling.

## Examples

- **`examples/widget-sheet`.** Chart options on the command line: sampling,
  reveal, time, disabled, pulse, selected, change, replay, pattern
  material, plus marker, start and sweep, and border (see its README).
  - Progress is now a horizontal-bar plot. It was a `NtProgressOptions`
    ramp, which cannot express cell or half sampling or a reveal.
  - Every chart draws over the cell beneath.
  - Under a pattern material each chart takes `sample_paint`, with
    asset-lab's integer pattern formula (`../asset-lab/source_pattern.c`,
    compiled in) sampled in Q8. The pulse samples the pattern cell by
    cell.
  - The OKLCH inks of the digits and pies use the original converter
    (`nt_color_to_rgba_with`: table trig, linear rounding, 16 chroma
    steps).
- **`examples/mixed-materials`** (new): the material screen.
  - Its environment compiles camera-sky's `sky.c` and `source/` (the old
    wave and star formulas) rather than copying them. `nt_backdrop_render`
    draws a frame on the tree's clock, and a stock `nt_cell_field` lays it
    beneath the widgets.
  - Its chrome repeats the weather catalog's header, prompt and status
    looks as data.

## Residuals

None in scope: every scored cell is equal.

One limit is outside this stream's headers. No stock component mounts an
`nt_backdrop_render` stack on tree time. The example renders the backdrop
into a frame and lays it in with `nt_cell_field`, which is exact, but a
backdrop view component in `backdrop.h` would replace that bridge.
