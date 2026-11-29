# Plots

The plot component draws bars, pies, donuts, scatter plots, lines and
edges on a sample grid inside its viewport, and the digits component
draws numbers in four faces. Both reveal over time, draw over the cells
beneath them or over their own fill, and take their colours from data, a
per-datum callback or a sampled paint.

![The mixed-materials screen at 1.2 s: text widgets, donuts in cell, half-block and braille sampling, a progress bar and a braille line over a wave background](../gallery/areas/plots.png)

## Headers and functions

| Header | What it gives you |
|---|---|
| [`<nocturne/plot.h>`](../../include/nocturne/plot.h) | `nt_plot_mount`, `nt_plot_set`, `nt_digits_mount`, `nt_digits_set`; `nt_plot_project` and `nt_plot_clip_segment` for the same geometry outside a tree |
| [`<nocturne/canvas.h>`](../../include/nocturne/canvas.h) | Sampling modes, averaging rules (`NtSampleAverage`), cell rules (`NT_CELL_RULE_MEAN`, `NT_CELL_RULE_BLOCK`) and line rules (`NT_LINE_ROUNDED`, `NT_LINE_BRESENHAM`, `NT_LINE_CUT_BRESENHAM`) |
| [`<nocturne/mix.h>`](../../include/nocturne/mix.h) | `nt_rgba_mix` and `nt_glyph_flatten`: how ink is mixed over the colour a cell shows |
| [`<nocturne/paint_mix.h>`](../../include/nocturne/paint_mix.h) | Mixed fills, mixed text runs (`nt_mix_text_mount`) and mixed frames (`nt_mix_frame_mount`) |
| [`<nocturne/paint_sample.h>`](../../include/nocturne/paint_sample.h) | `NtPaint`: solid, gradient, channel-track and sampler paints that a plot can sample per dot |

Contract: [plot and numeric components](../CONTRACTS.md#plot-and-numeric-components).

## Options

- **Kinds.** `NT_PLOT_BARS`, `NT_PLOT_PIE`, `NT_PLOT_DONUT`,
  `NT_PLOT_SCATTER`, `NT_PLOT_LINE`, `NT_PLOT_EDGES`. Digits take
  `NT_DIGITS_SEGMENTS`, `NT_DIGITS_STROKES`, `NT_DIGITS_BLOCKS` or
  `NT_DIGITS_CELLS` (a face of any size given as data).
- **Sampling.** Cell, half block, braille or hybrid, with the averaging
  rule and cell rule of `<nocturne/canvas.h>`.
- **Reveal.** `NtPlotReveal` gives a start, a duration, an easing and a
  style: a wipe from the leading edge or bars growing from the baseline.
  Pies and donuts sweep.
- **Ground.** `NT_PLOT_GROUND_FILL` draws on the plot's own fill;
  `NT_PLOT_GROUND_BENEATH` mixes ink over whatever is already in each cell,
  at `ink_alpha`.
- **Colour.** Each datum has a colour; `ink` is a callback that sees the
  point as drawn, the reveal progress and the clock; `sample_paint` takes
  every lit sample's colour from an `NtPaint`.
- **Geometry.** Bar fill, gap, snapping and horizontal bars; pie start
  angle, visible sweep, rim inset, hole ratio, radius, centre and a `turn`
  callback for the angle of each sample; sample-centre mapping and the line
  rule for scatter, lines and edges.

## The example

[`examples/mixed-materials`](../../examples/mixed-materials/README.md)
draws one 160 × 52 screen from stock components: a wave background with
stars, four text widgets, three donuts in cell, half-block and braille
sampling revealing over 1.6 s, a progress bar, a braille line, a prompt,
a status line and a header.

```sh
cmake -S examples/mixed-materials -B build-mixed -DCMAKE_PREFIX_PATH="$PWD/install"
cmake --build build-mixed
./build-mixed/mixed_materials --time 1200
./build-mixed/mixed_materials --time 400 --dump frame.tsv
```

The widget sheet exposes the chart options on its command line:

```sh
./build-widgets/widget_sheet donut default --sampling half --reveal 1600 --time 600
./build-widgets/widget_sheet bars default --reveal 1600 --change 800 --replay --time 1200
```

## Tests

| Test | What it checks |
|---|---|
| `plot` ([`tests/consumer/plot.c`](../../tests/consumer/plot.c)) | Geometry, markers, bars and reveal, sectors, clipping, digits, line ink, and measure, layout and paint under a parent |
| `plot_ground` ([`tests/consumer/plot_ground.c`](../../tests/consumer/plot_ground.c)) | The block cell rule, glyph flattening, the beneath ground and ink alpha, per-datum ink, horizontal bars, sampled paint and the digits wipe |
| `stage` ([`tests/consumer/stage.c`](../../tests/consumer/stage.c)) | Line rules, placed pies with a rim inset, block and cell digit faces |
| `mix` ([`tests/consumer/mix.c`](../../tests/consumer/mix.c)) | Every mix and flatten rule of `<nocturne/mix.h>` against reference implementations kept in the test, over every channel pair at 40 coverages and over all braille and block glyphs |
| `paint_mix` ([`tests/consumer/paint_mix.c`](../../tests/consumer/paint_mix.c)) | Mixed fills, text runs and frames, rounding, ink by index and layers |
