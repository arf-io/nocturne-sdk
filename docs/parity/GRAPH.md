# GRAPH parity: graphs laid out and drawn in 3D

Ground truth is the original engine's native library replaying the
`work-graph` recipe (atlas entry `graph`: `default` at 0 s, `advanced` at
1.2 s) at 160 x 52, its two graph layouts (`layout` and `layout
profile:"source"`), its `select` command and its pointer input.

## Results

Every frame is compared on the whole screen, 8320 cells, nothing
excluded (`build-parity/graph-parity.json`; contact sheet
`docs/gallery/parity/graph.png`, old engine on the left, SDK on the right).
The SDK frame is `examples/graph-3d`. It mounts the stock graph view with
environment stars underneath, and over it the stock header bar, compact
prompt (with its breathing caret) and status line. Node hits are checked
on every one of the 7680 graph cells (rows 1..48): the old engine stamps
each card cell, and each linked inspector cell, with the node's ID, and
`nt_graph_scene_hit` must name the same node.

| scene | what it exercises | times (s) | cells equal | node hits equal |
|---|---|---|---|---|
| atlas | the recipe as recorded: measured grid layout, full cards, 800 ms smootherstep from the creation grid | 0, .10, .25, .40, .55, .70, .80, 1.2 | 8320/8320 at each | 7680/7680 at each |
| source | the layout command switched to the packed (LayoutJob) profile: compact cards with the ◇ glyph, label cut with …, width scaled by depth | same 8 | 8320/8320 at each | 7680/7680 at each |
| overlap | five more edges 3 → 4, one per remaining kind: six translucent owners on the same samples | same 8 | 8320/8320 at each | 7680/7680 at each |
| select | `select` node 3 at 1.0 s (`nt_graph_scene_select`, then the narrowed options): the graph rearranges around the node over 900 ms, a 38-column inspector opens, the view narrows to 122 columns | 1.0, 1.1, 1.25, 1.4, 1.6, 1.9, 2.2 | 8320/8320 at each | 7680/7680 at each |
| click | a primary press on node 5's card at 1.0 s | same 7 | 8320/8320 at each | 7680/7680 at each |
| link | select 3, then at 1.5 s a press on a child's label in the inspector, which selects node 4 | 1.5, 1.6, 1.75, 1.9, 2.1, 2.4, 2.6 | 8320/8320 at each | 7680/7680 at each |
| source-select | the source profile with node 3 selected: ◆ marker, width up to 30, five rows, double border | 1.0 to 2.2 (as select) | 8320/8320 at each | 7680/7680 at each |
| source-click | the source profile, a press on node 6's compact card | 1.0 to 2.2 | 8320/8320 at each | 7680/7680 at each |
| scroll | node 8 with 50 lines of detail, selected at 1.0 s; `inspector-scroll` +3 at 1.2 s, +40 at 1.4 s (clamped to the overflow), -2 at 1.8 s | 1.0, 1.2, 1.3, 1.4, 1.6, 1.8, 2.2 | 8320/8320 at each | 7680/7680 at each |

Each scene was checked to be doing what it claims:
- **overlap:** the scene depends on the old "store 6, keep 3"
  rule. With `kept_layers = 6`, 7 to 38 cells per frame differ.
- **link:** the press changes the old frame by 3212 cells against
  selecting node 3 alone, and the SDK still matches it cell for cell.
- **scroll:** in the old frame, +3 rows moves 237 cells, and +40 and +30
  give the same frame, so the clamp is exercised.

Node positions (`layouts` in the JSON) cover 49 cases and 452 nodes:

- **Packed (LayoutJob) cases:**
  - Each mode, in 2D and 3D, top-to-bottom and left-to-right.
  - A tree, and a graph with cycles, a self loop, disconnected components
    and IDs whose decimal order differs from their numeric order.
  - The defaults, 0 and 800 iterations, and every control at a range end.
  - Node sizes; edge weights 100, 0.01, 2, 3, 0.37, 55 and 7.5.
  - Pins, including coincident pins.
- **Grid (measured layout) cases:** all modes, in 2D and 3D, with pins;
  spacing 5 and 120; 512 iterations.
- **Result:** every coordinate prints equal to 1e-6, and each position's
  24 bytes were found in the old snapshot, where the engine stores its
  target doubles. A trivial value such as 0 or 12 could match that byte
  search by chance.

How close each set of kernels comes:

| kernels | packed | grid |
|---|---|---|
| The SDK's stock kernels: fdlibm `nt_sin`/`nt_cos`, a compensated hypot, a correctly rounded square root | bit-equal in 35/35 cases | 5/14 bit-equal, 12/14 printed-equal; worst 1.17e-5 world units (tangle radial, table sine against fdlibm) |
| The C library's | 35/35 bit-equal | the same as stock |
| The original kernels, which the example passes (grid only: `nt_table_sin`/`nt_table_cos`, `nt_newton_sqrt`) | 35/35 bit-equal | 14/14 bit-equal |

The packed layout's original kernels are the SDK's stock ones, so it
needs no callback.

The current old library does not reproduce the recorded atlas hash for
`advanced` (`45ebcbf7...`; the live render is `a10f52b2...`). It does for
`default` (`aa40be69...`). CAPTURES.json records a different library hash
for this recapture, so the comparison uses the live library.

## What the SDK provides

`<nocturne/graph_spatial.h>` (spatial library):

- `nt_graph_spatial_layout` has three kinds:
  - `PACKED`, the original LayoutJob: strongly connected ranks, barycentre
    sweeps, component packing and seeded force relaxation with collision
    and weighted springs.
  - `GRID`, the measured layout: ranks found by removing sources, on a
    pitch raised by node extents.
  - `CALLBACK`, user placement.

  Its other parameters:
  - Modes layered, force and radial; axis down or across; flat (2D).
  - Every control, per-node pins and extents, per-edge weights.
  - Numeric kernels (`NtGraphSpatialMath`, now `NtMath`; see CONSOLIDATION.md). The stock kernels are
    platform-exact: bundled fdlibm, a compensated hypot and a correctly
    rounded square root.
- `nt_graph_scene_mount`, `_set`, `_select`, `_selection`, `_hit`,
  `_positions` and `nt_graph_scene_card_size` form the 3D graph view:
  - **Edges** are drawn through `NtLayerRaster`, one owner per edge
    (`edge_tag`), with an optional dot (`tip_size`). An `underlay` callback
    draws into the same raster first; the example draws its stars there.
  - **Cards** (`NtGraphSceneCard`) carry text rows with colour, indent,
    width, gap and node link; four-sided padding; width and height bounds;
    `NtBorderGlyphs`; fill and ink opacity; and placement. Fixed leading rows
    stay put while the rest scroll under them, clipped. They are drawn far
    to near with `<nocturne/paint_mix.h>`, so a fill tints braille and
    half-block ink and a glyph replaces a cell over the colour it showed.
  - **Card text** is laid out with `<nocturne/text_layout.h>` cluster wrap.
    Wide clusters take two columns and combining marks stay on their base.
  - **Callbacks and overlays:** a `card` callback restyles any card each
    frame. `overlays` are cards drawn over everything; the example's
    inspector is one, with linked rows.
  - **Focus (`NtGraphSceneFocus`):** a selection rearranges the graph in the
    view plane, with parents above the node, children below, siblings, then
    the rest. Nodes ease there from where they are, and back when the
    selection clears.
  - **Pointer:** a primary press on a card or a linked row selects it and
    emits `NT_INTENT_GRAPH_SCENE_SELECTION`, which
    `nt_graph_scene_event_decode` reads.
  - **Hits** return a node, an edge (by the cell's owner) or an overlay.
- `<nocturne/paint_mix.h>`: `NtMixOptions.width`. Under a nonzero width
  policy, `nt_paint_mix_cell` and `nt_paint_mix_glyph` measure the cluster
  and write a wide one across two columns, in the lead cell's mixed
  colours. A zero policy keeps the old behaviour of one column per glyph,
  which the prompt test relies on. The graph view passes each card's
  policy. This is the PROMPT stream's file; the addition is additive and
  `nt_paint_mix_cell` stays the single entry point.

Stars reach the graph's layer raster through the stock backdrop: the
example's `underlay` calls `nt_backdrop_render` with a lattice starfield,
`NtBackdropView.target` set to the view's raster, and `star_tag` set to the
original star owner. The `nt_backdrop_star_fragments` function from the
previous round is gone, because `target` does the same job.

The raster rules this stream had added to `<nocturne/spatial_mesh.h>`
(viewport, screen stepping, fragment rule, nearest-owner coverage, point
feather and snap) are removed. They duplicated `NtLayerRaster`, which now
draws every graph. `spatial_raster.c` is back to the shared version with
the coordinator's fixes.

The example carries only data and formulas: the work-graph records, card
rows and colours, the kind hue, the depth fade, the star look and the
original kernels, chosen from `<nocturne/numeric.h>` and `<nocturne/color.h>`.
The private ports (`old_math.h`) are gone; each SDK replacement was
checked equal bit for bit:
- **Table sine and cosine:** `nt_table_sin`/`nt_table_cos`, compared on
  32769 angles.
- **Newton square root:** `nt_newton_sqrt`, compared on 26810 values.
- **Old OKLCH:** an OKLab colour, with a and b from the table sine, through
  `nt_color_to_rgba_with` (`NT_GAMUT_REDUCE_CHROMA`, `NT_QUANTIZE_LINEAR`,
  16 chroma steps). Compared on 139860 colours.
- **Hash:** `nt_hash32`.
- **Smoothstep:** `nt_ease(NT_SMOOTH)`.

Three small formulas stay in the example, because they are the old look
rather than a capability:
- The 24-bit hashed unit value.
- The star placement, brightness and twinkle.
- The star projection, truncated to a sample.

Tests:
- `tests/consumer/graph_spatial.c` covers the layout contracts.
- `tests/consumer/graph_scene.c` covers:
  - card measurement with wide and combining text, and minimum height;
  - stars drawn into a caller's raster as a backdrop target;
  - cards, transitions, edge hits and selection styling;
  - the focus arrangement and its return, and selection by pointer;
  - overlays with linked rows and a two-column glyph.
- I deliberately broke the focus rows, the link hits, the wide-glyph path,
  the star sink and the selection change one at a time. The test failed on
  each.

## Not covered, and why

- **Wide and combining card text is not scored against the old engine.** The
  old engine writes one scalar per cell: 漢字 takes columns 23 and 24, and
  U+0301 sits in its own cell 27. Its output for such text is broken by
  construction, so there is nothing to match. The SDK lays it out
  correctly, and the test covers it.
- **No PgUp/PgDn key binding.** Inspector scrolling is reproduced and
  scored: the example applies the old `inspector-scroll` steps to the
  overlay's `scroll`, clamped to the same overflow. Binding PgUp/PgDn to
  those steps is application input handling, and the example does not
  dispatch keys.

## Conflicts to resolve on the next merge

- **Removed public API on a merged branch** (all of it from this stream):
  the `spatial_mesh.h` members `viewport`, `stepping`, `fragments` and
  `coverage`; `NtSpatialViewport`; `nt_spatial_viewport_point`;
  `NtSpatialLines.opacity`; and the new `NtSpatialPoints` fields. Nothing
  in this tree's `docs/`, `src/`, `examples/`, `tests/` or `tools/` refers to
  them; other branches may.
- **`NtGraphSceneOptions` and `NtGraphSceneCard` changed shape.** `padding`
  is now `NtBoxInsets`. `view`, `raster`, `edge_tag`, `tip_size` and
  `underlay` replace the camera, projection, raster rules, tip style and
  extra geometry. Rows, overlays, focus, scrolling and height bounds are
  new.
- **Additive edits to other streams' files:** `paint_mix.h` and
  `paint_mix.c` (PROMPT).

## Reproduce

```sh
cmake -S . -B build && cmake --build build -j8 && ctest --test-dir build -j8
rm -rf install && cmake --install build --prefix "$PWD/install"
cmake -S examples/graph-3d -B build-graph3d -DCMAKE_PREFIX_PATH="$PWD/install" && cmake --build build-graph3d
NOCTURNE_TUI_SDK=/path/to/nocturne-tui-sdk python3 tools/parity/graph_parity.py
```
