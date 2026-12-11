# Drawing: cells, finer than cells, colour and text

Contents

- What a paint callback can call
- Finer than a cell
- Colour that is computed or moves
- Text
- Changing how an existing component looks

## What a paint callback can call

`<nocturne/paint.h>` is the core: `nt_paint_glyph(paint, lead, glyph,
columns, style)`, `nt_paint_fill(paint, rect, colour)`,
`nt_paint_erase_glyph`, `nt_paint_clip`, and `nt_paint_time` /
`nt_paint_motion` (the tree's time and motion policy as of the latest
tick, so a look can follow time without a clock). Coordinates are
node-local; the context clips and assigns the node as the owner of what it
writes. A glyph wider than one cell is written at its lead with
`columns = 2`.

Many other headers paint into the same context. List them:

```sh
grep -n "NtPaintContext \*" include/nocturne/*.h | grep -v "(\*"
```

At this commit that finds, among others, `nt_paint_mix_glyph` and
`nt_paint_mix_fill` (translucent ink over what is beneath,
`<nocturne/paint_mix.h>`), `nt_paint_styled_text`, `nt_paint_cell_art`,
`nt_paint_shade`, `nt_paint_text_effect`, `nt_field_draw`,
`nt_particle_emitter_draw`, `nt_layer_raster_paint` and
`nt_paint_project_panels`. Reuse one of these before drawing by hand.

## Finer than a cell

A cell stands for a 2 by 4 tile of samples. The SDK reduces a tile to a
glyph and two colours; you choose the reduction.

- **Per cell, no allocation.** Fill an `NtCellSamples` (eight
  `NtCanvasPixel` in row-major order, top-left first, each with a colour
  and a `covered` flag, and eight background colours), call
  `nt_cell_sample_with(&tile, (NtSampleOptions){mode, average}, &out)`,
  and paint `out.glyph` with `out.style`. Modes are `NT_SAMPLE_CELL`,
  `NT_SAMPLE_HALF_BLOCK`, `NT_SAMPLE_BRAILLE` and `NT_SAMPLE_HYBRID`;
  averages are listed in `<nocturne/canvas.h>`. The level example does
  exactly this. With half blocks every cell came back as `▀` with the top
  half as foreground and the bottom half as background, so the colours
  carry the shape. `nt_cell_sample_rule` adds the block rule for cell
  sampling.
- **A canvas** (`nt_canvas_create`, lines, triangles, fills, depth-tested
  fragments) when you draw primitives. It allocates: create and draw it
  when the data changes, keep it in state, and in paint read it back per
  cell with `nt_canvas_cell(canvas, cell, render, &sampled)`.
  `nt_canvas_render` makes a whole `NtFrame` instead.
- **A cell layer** (`<nocturne/cell_layer.h>`) when you work in resolved
  cells: glyph stamps, tints, braille dots and lines that accumulate, and
  layers composited onto each other. Its mixing follows
  `<nocturne/mix.h>`; pass the same `NtMixRules` to `nt_rgba_mix` and
  `nt_glyph_flatten` if you compute colours yourself so they agree.
- **A plot** already samples bars, pies, donuts, scatter, lines and edges
  to half blocks or braille (`plot` op, `<nocturne/plot.h>`). Check it
  before writing a chart.

## Colour that is computed or moves

- `<nocturne/color.h>`: `nt_color_from_rgba`, `nt_color_convert`,
  `nt_color_to_rgba`, and `nt_color_mix(a, b, progress, interpolation,
  &out)` in any space (OKLab and OKLCH keep lightness even). The level
  example colours its fill by height with an OKLab mix between its empty
  colour and its ink.
- `<nocturne/paint_sample.h>`: an `NtPaint` is a solid, gradient, palette
  ramp, channel tracks or a sampler, sampled at a position, time and index
  (`nt_paint_sample_rgba`, `nt_paint_sample_index_rgba`). Use it when the
  colour should be data the caller supplies.
- `<nocturne/material.h>`: `nt_material_hook(&record)` turns paints into a
  paint hook that recolours any node, stock or custom, without changing
  its code. In a scene this is the `material` resource and the common
  `material` field.
- Library code uses the bundled math (`nt_sin` and the rest), never the C
  library's (`python3 tools/use_bundled_math.py --check`). An example in
  your own repository may use either.

## Text

Do not measure or split UTF-8 yourself. Build an `NtTextLayout` from the
text when it changes (`nt_text_layout_create` from an `NtText`, or
`nt_text_layout_create_borrowed` over bytes you keep alive), keep it in
state, and in paint walk `nt_text_layout_cluster`: each `NtClusterView`
has the glyph bytes, its position and its `columns`, so wide glyphs,
combining marks and emoji arrive measured. The level example's caption
does this; with the caption `水位` the text dump shows two two-column
glyphs at the right place.

`nt_paint_styled_text(paint, position, layout, options, styles)` paints a
whole layout with spans and style sheets; its `styles` argument must not
be NULL (it returns INVALID_ARGUMENT, read in `src/style.c`). Zero is not
stock for the width policy: `NtWidthPolicy` members are `NT_WIDTH_ONE` or
`NT_WIDTH_TWO` (`<nocturne/base.h>`), and a layout created with a zero
policy was refused with `NT_RESULT_INVALID_ARGUMENT`. Set both, as the
level example does with `{NT_WIDTH_ONE, NT_WIDTH_TWO}`. For a single glyph,
`nt_glyph_measure` gives its columns under a width policy.

`tools/render/cells2png.py` draws a glyph only if its font has it; on a
machine without a CJK font the PNG shows boxes for wide glyphs that the
frame holds correctly. Check text in the dump or on a terminal.

## Changing how an existing component looks

Before writing a component to get a different look, see what the stock one
takes ([finding-and-using.md](finding-and-using.md) "A look is data"):
skin fields in its options record, a paint hook (`glyph`, `fill`,
`before`, `after`, `replace`, `repaint_us`, `blend`), a material, or a
post-process over the whole frame (`nt_tree_set_post_process`). A paint
hook with `replace` keeps the component's measurement, layout, input and
intents and draws everything itself, which is often all a "new
component" needed.
