# Stage components

A stage is a screen described as a list of positioned nodes: text, boxes,
rules, buttons, items, cursors, progress bars, bar charts, pies, donuts,
scatter plots, lines, digits and edges, together with status areas,
materials, a patterned scene background and an optional colour reduction.
The background is one of the SDK's 12 stage backgrounds
([`<nocturne/stage_background.h>`](../../include/nocturne/stage_background.h))
and the reduction one of its colour reductions
([`<nocturne/color_reduction.h>`](../../include/nocturne/color_reduction.h)).
[`examples/stage-sheet`](../../examples/stage-sheet/README.md) builds each
node from stock components and shows which options and hooks give it its
look.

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
| scene background | `nt_backdrop_mount` | `nt_stage_layers`: the stage background's field layer and its star paint layer |
| colour reduction | `nt_tree_set_post_process` | `nt_color_reduction_frame` over the stock `ansi16` or `xterm256` reduction |

## Stage backgrounds

`nt_stage_background_stock(name, &record)` fills a record; change any
member, then `nt_stage_create` and `nt_stage_layers` give two backdrop layers
for `nt_backdrop_mount`, a layer view or `nt_backdrop_render`. Each name is
the stock record with that pattern kind:

| Name | Look |
|---|---|
| `solid` | The base color alone under the stars and ripples |
| `linear` | Bands sweeping across the columns |
| `diagonal` | Bands sweeping along the diagonal |
| `wave` | Bands bent by a sine running down the rows |
| `rotating-linear` | Bands turning about a pivot |
| `plasma` | Four sines across the columns, rows, diagonal and rings, drifting apart |
| `concentric` | Rings spreading from the focus |
| `moire` | Two close sines beating against each other |
| `aurora` | Curtains hanging from the top, bending in a slow wave |
| `interference` | Three crossing sines |
| `chevrons` | Zigzag bands |
| `diamond` | Diamonds widening from the focus |

The record says the rest: the grid (half blocks, side-by-side halves, whole
cells in an ink, or dithered braille), the star lattice (density, period,
duty, attack, peak, glyphs and colours), novas (chance, cycle, life and
glyphs), ripples (speed, width, life, opacity and rings) and up to 128
impulses, each a ripple or a nova at a place and time. The two formulas,
`nt_stage_field_scalar` and `nt_stage_stars_paint`, are public, so either
can be wrapped or replaced in the layers.

## Stage inks and the digit face

`<nocturne/stage_look.h>` holds the colour animations stage nodes use, as
an `NtPaint` sampler over an `NtStageInk` record that inks each glyph or dot
by its index and the clock: `solid`, `hsv` (integer HSV), `palette` (a
palette paint walked along the glyphs, the pattern material's by default)
and `oklch` (fixed-point OKLCH, chroma bisected into gamut). `dim` keeps a
third of the colour over the base, as a stage node in state 3 shows, and
`pulse` mixes it with `nt_stage_pulse`, a 1.6 s sine, as a stage cursor
breathes. `nt_stage_digit_face` is the four-by-five cell digit face; unlike
`NT_DIGITS_BLOCKS`, which draws the same strokes, it numbers the segments
top, upper left, upper right, middle, lower left, lower right, bottom and
leaves `:` and `.` blank. The prompt's caret breathes with the SDK's
`nt_caret_breathe`.

## Colour reductions

`nt_color_reduction("ansi16", &r)` or `"xterm256"`, or
`nt_color_reduction_palette` for a palette of its own, then either
`nt_tree_set_post_process(tree, nt_color_reduction_frame, &r)` or
`nt_color_reduction_mount`, a node that reduces its tree while it is
mounted. Every glyph colour and background goes to the nearest palette
colour, the earliest on a tie; `xterm256` searches its cube and greys before
the VGA colours.

## In a scene

A `backdrop` takes `stage` (one of the 12 names) and `stageOptions` (the
record's members, `pattern` as a material's `stockOptions`, `impulses` as a
list); its own `layers` then draw on cells over it. A `color-reduction`
element (`reduction`: `ansi16` or `xterm256`, or `colors`) reduces every
frame while it exists. A `paint` resource takes `stageInk` (one of the four
inks) and `stageInkOptions`; as a material's ink with `indexStep` 1 it walks
along a label's glyphs. A `digits` element takes `"face": "stage"`. The Studio's STAGE shelf has five stage backgrounds,
three reductions, three inked texts, a pulsing caret and stage digits.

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
[`<nocturne/backdrop.h>`](../../include/nocturne/backdrop.h),
[`<nocturne/stage_background.h>`](../../include/nocturne/stage_background.h),
[`<nocturne/color_reduction.h>`](../../include/nocturne/color_reduction.h),
[`<nocturne/stage_look.h>`](../../include/nocturne/stage_look.h) and
[`<nocturne/notification.h>`](../../include/nocturne/notification.h).

The example's own code is the composition handed to those mechanisms: an
integer permille compositor as a `blend` hook, the glyph index each role
inks by and the reveal, the pie angle, and the node placements; its colours
are the SDK's stage inks, its cursor the SDK's pulse, its digits the SDK's
stage face. Its rule glyph sets, item marks, cursor glyphs, spinner frames
and progress ramps are SDK data it fills in (`nt_glyph_pattern`,
`nt_mark_text`, `nt_glyph_text`, `NtGlyphRamp`). Its `kind=scene` fields set the members of
a stage background record and its `quantize` picks a stock reduction.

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
| `stage_background` ([`tests/consumer/stage_background.c`](../../tests/consumer/stage_background.c)) | Every name, a pinned frame, motion, parameters, refusals, copied impulses, replaced formulas, and the backdrop's `stage` field drawing the C frames |
| `stage_look` ([`tests/consumer/stage_look.c`](../../tests/consumer/stage_look.c)) | Every ink, colours pinned to the example's own formulas, motion, dim and pulse, the sampler under reduced motion, a palette of its own, refusals, the digit face, and the `stageInk` paint and `stage` digits face drawing the C frames |
| `color_reduction` ([`tests/consumer/color_reduction.c`](../../tests/consumer/color_reduction.c)) | Both stock palettes in their search order, nearest and tie rules, the post-process and its map, the reduction node's lifecycle, and the scene element through update, removal, reset and restore |
| [`tools/scenes/check_documents.py`](../../tools/scenes/check_documents.py) | `stage-sheet.json` renders the same cells as `stage_sheet --nodes` at 0, 0.7 and 1.5 s, and the four `stage-background-*.json` documents the same cells as `stage_sheet kind=scene` at 0, 1.3 and 5.2 s |
