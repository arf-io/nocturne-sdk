# Parity: 3D drawing, landscapes and models

Scope: the depth-tested sample surface, the 3D raster, the stock model
view, and the atlas entries `pearl-cascade`, `copper-causeway`,
`tidal-glass`, `silt` and `model`, plus Red Shift.

## Results

| Item | Route | Cells equal to the old engine |
|---|---|---:|
| Four landscapes, eight atlas states (160 × 52) | Original projection drawing into `nt_canvas_fragment` | 8,320 / 8,320 each |
| The same eight states | `nt_spatial_rasterize` (`scenic_art --raster sdk`) | 7,096–7,409 exact; 8,230–8,264 same glyph |
| Five landscapes at the schema defaults (120 × 36 viewport), three times each | Original projection | 4,080 / 4,080 visible cells each |
| Orbital Loom model, both atlas states (80 × 32) | Original projection (`scenic_art --model`) | 2,560 / 2,560 |
| Orbital Loom model | `nt_model_view_mount` on the exported OBJ | 2,392 exact; 2,532 same glyph |

The two routes differ in one way. The old engine projects in fixed
point: it snaps each projected vertex to a sixteenth of a sample and
truncates its camera transform to three decimal digits. The SDK raster
does not round. The cells that differ lie on triangle edges, where a
sample falls on the other side of an edge that moved by less than a
sixteenth of a sample. Mean foreground distance on matching glyphs is
0.9 to 4.9 RGB units.

At the schema defaults the old engine's workbench presentation draws the
landscape into a 120 × 36 viewport and covers its first and last rows
with chrome, so the comparison uses the 34 rows between.

![Copper Causeway, old engine left, SDK right](../gallery/parity/copper-causeway.png)

![Orbital Loom, old engine left, nt_model_view_mount right](../gallery/parity/model.png)

![The model view's draw modes](../gallery/parity/model-modes.png)

## What the SDK gained

**Depth on the canvas** (`<nocturne/canvas.h>`)

- `nt_canvas_depth_clear`, `nt_canvas_depth`, `nt_canvas_fragment`.
- `NtDepthRule`: which direction is nearer (`NtDepthCompare`), how a
  fragment mixes (`NtFragmentMix`: the stock compositor, or integer sRGB
  interpolation rounded or rounded down), an opacity ratio with any
  denominator, a depth-write threshold so translucent fragments leave the
  depth behind them, and a `blend` callback that replaces the mix.
- `nt_canvas_render_with` and `nt_canvas_cell` take the averaging rule
  (`NtSampleAverage`) and a coverage rule. `NT_COVERAGE_CONTRAST` reads a
  sample in the background color as empty, as the old engine did.

**The 3D raster** (`<nocturne/spatial_mesh.h>`)

- Mesh colors per vertex and per face; OBJ `v x y z r g b` colors.
- Translucency: fragments below full alpha are kept per sample, nearest
  first, and mixed back to front (`layers`, `composite`).
- `NtSpatialLines` and `NtSpatialPoints`: depth-tested lines and discs
  with per-point color, a depth bias, and a radius in samples or world
  units.
- `NtSpatialLight`: flat light in world space or following the camera.
- `shade`: a callback that recolors or discards every fragment.
- `nt_spatial_raster_frame_with` and `nt_spatial_raster_paint_with` take
  the averaging rule.
- Triangles are binned by sample tile, about three times faster on a
  4,608-triangle model.
- The OBJ decoder accepts the nonplanar and self-crossing polygons that
  exporters write; `nt_spatial_mesh_decode_obj_with` can reject them.

**A stock model view** (`<nocturne/model_view.h>`)

- `nt_model_view_mount`: a mesh on screen from one call, with a fitted
  orbit camera, face, wire, combined and point modes, turning, light,
  extra depth-tested geometry, and `nt_model_view_hit` for picking.

**The paint hook sees everything** (`<nocturne/paint.h>`,
`<nocturne/surface.h>`)

- `NtSurfaceTap` on `NtSurfaceView` is offered every glyph and fill
  written through a view. A node's `NtPaintHook` listens there, so its
  `glyph` callback receives label, button and editor text, text effects
  and sampled rasters, and a new `fill` callback receives background
  fills.

## Examples

- [`examples/scenic-art`](../../examples/scenic-art/README.md): the five
  landscapes. It carries the original art and, for the exact route, the
  original fixed-point projection. It has no compositor or sampler of its
  own.
- [`examples/model-view`](../../examples/model-view/README.md): any OBJ
  through `nt_model_view_mount`.

## Reproduce

```sh
cmake -S . -B build && cmake --build build && cmake --install build --prefix "$PWD/install"
cmake -S examples/scenic-art -B build-scenic -DCMAKE_PREFIX_PATH="$PWD/install" && cmake --build build-scenic
cmake -S examples/model-view -B build-model -DCMAKE_PREFIX_PATH="$PWD/install" && cmake --build build-model
export NOCTURNE_TUI_SDK=/path/to/nocturne-tui-sdk
python3 tools/parity/atlas_parity.py     # build-parity/atlas-parity.json
python3 tools/parity/scenic_parity.py    # build-parity/scenic-parity.json
python3 tools/parity/model_parity.py     # build-parity/model-parity.json, model.png, model-modes.png
```

Tests: `tests/consumer/depth.c`, `tests/consumer/model_view.c`,
`tests/consumer/spatial_mesh.c`, and the paint-hook cases in
`tests/consumer/skin.c`.
