# Scenic Art

Scenic Art renders the five original Nocturne landscapes through the SDK:
Pearl Cascade, Copper Causeway, Red Shift, Tidal Glass and Silt.

![Copper Causeway: nocturne-tui-sdk on the left, this example on the right](../../docs/gallery/parity/copper-causeway.png)

The `source/` directory carries the original world-space art sampler and its
fixed-point projection, unchanged except for `#include` paths, from
[nocturne-tui-sdk `b6548007`](https://github.com/arf-io/nocturne-tui-sdk/tree/b6548007cd7ea4b582b1d1aa24f3d0cd7e2e6c7a/native/src)
(MIT, same copyright holder). Everything else is the SDK. There are two
routes from the art to cells:

- **`--raster source`** (default). The original projection emits one
  fragment per covered sample. `nt_canvas_fragment` depth-tests and
  blends each one under an `NtDepthRule` that states the old compositor's
  contract, and `nt_canvas_render_with` reduces each 2 × 4 tile to a
  braille cell. This route reproduces the old frames exactly.
- **`--raster sdk`**. The art's triangles, lines and points are collected
  into a mesh with a color per face, an `NtSpatialLines` set and
  `NtSpatialPoints` sets, and `nt_spatial_rasterize` draws them with the
  original camera. Nothing of the original projection is used. About 99%
  of glyphs match; the rest sit on triangle edges, where the old engine
  rounded to a sixteenth of a sample.

`NtFrame` stores the cells and `NtAnsiPresenter` writes them to the
terminal on both routes.

```sh
cmake -S examples/scenic-art -B build-scenic -DCMAKE_PREFIX_PATH=/path/to/nocturne-install
cmake --build build-scenic
./build-scenic/scenic_art tidal-glass                      # one frame at 1.2 s
./build-scenic/scenic_art pearl-cascade --animate 6        # six seconds in the terminal
./build-scenic/scenic_art tidal-glass --preset winter-swell --time 3000
./build-scenic/scenic_art silt --size 160x48 --dump silt.tsv
./build-scenic/scenic_art copper-causeway --world 160,52,1,-17408,12288,-24576,8960,-5632,0,15872,1,56320,1000,0,2030,800,3072,1,940,1053465,0,0,0,1
```

`--world` and `--detail` take all 24 world fields and all 8 detail fields
as comma-separated Q values, in the original field order. That lets the
example draw exactly the configuration an old Gallery recipe produced.
`tools/parity/atlas_parity.py` does this for the eight landscape states
in the nocturne-tui-sdk component atlas.

`scenic_art <scene> --model records.bin` draws a file of original model
records (the Orbital Loom) through the same projection and canvas instead
of a landscape; see [Model View](../model-view/README.md).

Each tile is reduced by the SDK sampler. The default averaging rule
is `NT_AVERAGE_SRGB_FLOOR`, the integer mean the original raster used, and
with it all 8,320 cells of each 160 × 52 atlas state match the old engine.
`--average linear` selects the stock linear-light rule instead: every
glyph still matches, and cells with mixed dot colors differ by a few RGB
units. [Parity measurements](../../docs/parity/SPATIAL.md)

The old engine also drew its default starfield over these scenes.
`--stars 150` adds it through `<nocturne/backdrop.h>`: the lattice and
look are the old formulas shared with `examples/camera-sky`
(`../camera-sky/source/old_stars.c`), the stars project through this
landscape's own fixed-point raster, `nt_backdrop_render_over` depth-tests
them against the canvas depth plane and resolves the cells they own
through the layer raster, and every other cell encodes exactly as before.
`tools/parity/scenic_stars_parity.py` scores all five landscapes with the
starfield on ([camera parity](../../docs/parity/CAMERA.md)). The Gallery
chrome is not part of this example.

```sh
./build-scenic/scenic_art silt --size 120x36 --stars 150 --time 4000
```
