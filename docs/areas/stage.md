# Stage components

A stage is a screen described as a list of positioned nodes: text, boxes,
rules, buttons, items, cursors, progress bars, bar charts, pies, donuts,
scatter plots, lines, digits and edges, together with status areas,
materials, a patterned scene background and an optional colour reduction.
There is no stage component in the SDK. [`examples/stage-sheet`](../../examples/stage-sheet/README.md)
builds each node from stock components and shows which options and hooks
give it its look.

![A Stage Sheet screen at 1.6 s: text, a box, a donut, a pie, a rule, a progress bar and cell digits](../gallery/areas/stage.png)

## What each node is made of

| Node kind | Stock component | Look supplied through |
|---|---|---|
| text | `nt_label_mount`, cluster wrap | a glyph hook that colours by text index (`NtPaintCell.sequence`) and drops glyphs for the reveal |
| box, button | framed `nt_panel_mount` and a label | `nt_border_glyphs`, colour by border position |
| item | `nt_item_mount` | the state glyph as `NtControlMarks`, `NtControlStyle.wrap` |
| rule | `nt_rule_mount` | glyph sets as `NtGlyphPattern`, travelling backwards every 150 ms |
| cursor | `nt_cursor_mount`, `nt_wait_mount` | cursor glyphs, an eight-frame braille spinner, a pulse in the hook |
| progress, bars | `nt_progress_mount` | ramps, the value from `nt_tween_sample` |
| scatter, line, edge | `nt_plot_mount` | `NT_LINE_CUT_BRESENHAM`, `NT_AVERAGE_NEWEST`, sample centres, a plus marker |
| pie, donut | `nt_plot_mount` | `radius`, `center`, `turn`, `visible_degrees` |
| digits | `nt_digits_mount` | `NT_DIGITS_CELLS` with a 4 × 5 face as data, `scale` |
| areas and messages | `nt_status_area_mount`, `nt_status_post` | fill, frame and text colours as tints |
| scene background | `nt_backdrop_mount` | a field layer in the scene's grid and a paint layer for stars and novas |
| colour reduction | `nt_tree_set_post_process` | `nt_frame_map_colors` with `nt_palette_nearest_encoded` over 16-colour and 256-colour palettes held as data |

## Headers involved

[`<nocturne/paint.h>`](../../include/nocturne/paint.h) (`NtPaintHook.blend`,
a per-node compositor that sees the cell beneath),
[`<nocturne/surface.h>`](../../include/nocturne/surface.h) (`NtSurfaceTap.blend`),
[`<nocturne/canvas.h>`](../../include/nocturne/canvas.h) (`NT_AVERAGE_NEWEST`,
line rules, `nt_canvas_line_with`),
[`<nocturne/plot.h>`](../../include/nocturne/plot.h) (placed pies, digit faces),
[`<nocturne/skin.h>`](../../include/nocturne/skin.h) (`NtGlyphPattern.backward`),
[`<nocturne/controls.h>`](../../include/nocturne/controls.h) (`NtControlStyle.wrap`),
[`<nocturne/layout.h>`](../../include/nocturne/layout.h) (`NtBoxLayout.offset`),
[`<nocturne/backdrop.h>`](../../include/nocturne/backdrop.h) and
[`<nocturne/notification.h>`](../../include/nocturne/notification.h).

The example's own code is formulas and data handed to those mechanisms:
an integer permille compositor as a `blend` hook, integer HSV, palette and
fixed-point OKLCH colour samplers, the pie angle, the reveal and the cursor
pulse, and the node placements.

## The example

```sh
cmake -S examples/stage-sheet -B build-stage -DCMAKE_PREFIX_PATH="$PWD/install"
cmake --build build-stage
./build-stage/stage_sheet kind=progress x=8 y=5 width=37 height=3 style=1 value=910 fromValue=120 \
    changedMs=50 durationMs=1300 colorAnimation=1 --time 470
./build-stage/stage_sheet --nodes nodes.txt --size 144x48 --time 1200 --dump cells.tsv
```

One node per argument list, or one per line with `--nodes`. Lines can also
define status areas and messages, pattern materials, the scene background
(`kind=scene`), the environment sky, the header bar, the prompt and wait
indicators. The comment at the top of
[`main.c`](../../examples/stage-sheet/main.c) lists every key. The example
draws its pattern materials with `<nocturne/pattern_material.h>` and the skies of
`examples/camera-sky`, and needs the `spatial` component.

## Tests

| Test | What it checks |
|---|---|
| `stage` ([`tests/consumer/stage.c`](../../tests/consumer/stage.c)) | The blend compositor, newest averaging, line rules, a fixed turn and placed pie, block and cell digit faces, the backward pattern, wrapping items, layout offsets, and status areas waking the host after a post |
| `backdrop_view` ([`tests/consumer/backdrop_view.c`](../../tests/consumer/backdrop_view.c)) | The backdrop component on the tree clock |
| [`tools/scenes/check_documents.py`](../../tools/scenes/check_documents.py) | `stage-sheet.json` renders the same cells as `stage_sheet --nodes` at 0, 0.7 and 1.5 s |
