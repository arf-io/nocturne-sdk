# ASSETS parity: decoders, materials and platform-identical math

This stream covers TheDraw fonts, TrueType type on the sample grid,
palettes, cell art and the original engine's materials. It also bundles
the math that makes frames identical on every platform. The atlas entries
`cell-art` and `material` belong to it.

## What the original engine does

- **Cell art.** The original has a `cell-art` op: at most 2048 cells per
  slot, scalar 0 is transparent, background or overlay layer, alpha. The
  op mixes ink and background with a flattened copy of the cell beneath,
  in `render.c` `drawCellArt`. Art was imported through `parseAnsi` in
  `integrations/tdfiglet_bridge.py`.
- **TheDraw.** The original has no in-core decoder. An external tdfiglet
  fork turned a `.tdf` into ANSI, and `parseAnsi` turned that into
  cell-art. Neither the fork nor any font ships in the old tree.
- **TrueType.** The original never draws type into cells. Its Python host
  passes HarfBuzz outlines to SVG. There is no cell-level reference.
- **Materials.** Two models:
  - `nrPaint` covers eight spaces, tracks, gradients and indexed colors.
  - The all-integer pattern sampler in `source_material_sampler.c` has 12
    kinds.
- **Palettes.** The original reads its palettes from `native/palettes.json`.
- **Math.** The original bundles fdlibm sin, cos, tan, atan, atan2 and exp.

## Measured results

Reproduce with:

```sh
NOCTURNE_TUI_SDK=<old tree> python3 tools/parity/assets_parity.py
```

This writes `build-parity/assets-parity.json`. Both sides read one
definition: `asset_lab old …` prints the original commands for each scene
the SDK renders. The scene score covers every cell except the original's
status row and prompt rows.

| Item | Old engine oracle | Result |
|---|---|---|
| Cell art over ▀, braille, █ and text, opacity 1, .75, .5, .25, 0 | original `cell-art` op | 280/280 scene and 21/21 art cells at every opacity |
| Cell art in the background layer under the 0.3-alpha text widget | original `cell-art` + `widget` | 1520/1520 scene, 180/180 widget cells |
| Cell art over that widget | same | 1520/1520, 180/180 |
| Cell art as an 80 × 24 screen's background layer behind the widget, header bar and stock prompt, fading and sliding at 0, 0.6, 1.2 s | original `cell-art`, `widget`, chrome | **1920/1920 every frame cell**, all 3 times |
| The same with the art in the overlay layer | same | 1920/1920, all 3 times |
| 12 channel materials (OKLCH ×2, OKLab, HSL, HSB, RGB, linear RGB, CMYK, indexed, gradient, random, smooth random) on the text widget's label, through the material hook on a running tree, at 0, 0.4, 1.2 and 3 s | original `material` op and widget | 180/180 widget cells, all 48 states |
| 12 pattern materials (solid … diamond, palettes from palettes.json) on the text widget's label | original `material.pattern` | 180/180, all 48 states |
| The same 12 on the rule widget | same | 180/180, all 48 states |
| Pattern materials as the SDK's own fields (`NtPaintField` + `NtPaletteRamp`) instead of the callback: solid, linear, concentric, diamond, chevrons | same | solid 180/180; the others 9–40 of 240 rule glyph colors exact, every difference 1–3 units (see residuals) |
| TheDraw "NOCTURNE" (color font), drawn by the SDK | original `cell-art` of the same cells | 360/360 scene and 168/168 art cells |
| TheDraw layout | tdfiglet's printstr fed to the original `parseAnsi` | 168/168 cells, same size |
| TrueType "ARF", braille | original `cell-art` of the same cells | 572/572 scene and 400/400 art cells |
| TrueType coverage, A–Z | FreeType 2.15 via Pillow, coverage ≥ 0.5 | IoU 0.951 (FreeType auto-hints this unhinted font) |
| CFF coverage, three test glyphs | FreeType 2.15 via Pillow | IoU 0.991; every SDK sample is a FreeType sample |
| ANSI import | original `parseAnsi`, 6000 generated cases | 6000/6000 equal, including error class |
| palettes.json | Python json | 48/48 palettes identical |
| Paint tracks with `NT_MATH_TABLE` | original `nrTrack`, 40,000 cases | bit-identical for every boundary and all seven easings |
| OKLCH to bytes with `NT_MATH_TABLE`, linear-light rounding, 16 chroma steps | original `nrLabColor` | 25,000/25,000 |
| widget-sheet rule (OKLCH hue per cell) | old widget atlas | 100% both states (was 59/60 colors); all 18 widget kinds now 100% |
| sin, cos, tan, atan, atan2, exp | original `nrOriginal*` | 20,000/20,000 each, bit-identical |
| expm1, log, log1p, pow, cbrt, hypot | 60-digit decimal reference | at most 0.82 ulp |
| Atlas `material` backdrop: the wave environment and 75 stars through `nt_backdrop_render` (CAMERA's sky art, viewport 160 × 48) | `mixed-materials` without its widgets and status | 7520/7520 cells of rows 1–47 at 0 and 1.2 s |
| Atlas `material`, whole frame | `mixed-materials` (hash verified) | **not assembled**, see below |
| Atlas `cell-art`, default and advanced | recipe `screen-cell-art-background-isolated` | cannot replay (withheld); covered by the two art-screen rows above |

Contact sheets (old left, SDK right):
[assets.png](../gallery/parity/assets.png) and
[materials.png](../gallery/parity/materials.png).

### Residuals and gaps

- **Atlas `material`, whole frame: not done.** The old replay matches the
  atlas hash. 7769 / 6893 of its 8320 cells are the wave environment and
  stars, which the SDK reproduces exactly (row above). The rest are four
  text widgets, three 0.74-inner-radius donuts in cell, half-block and
  braille sampling revealing over 1.6 s, a cell-sampled progress bar at
  0.1 fill, a braille line plot, the bottom status message and the chrome.
  The recipe uses no `material` op; every one of those is a stock
  widget in the default material. Composing them is not finished: the
  donut reveal and its cell and half-block sampling are plot-component
  fidelity that has not been matched against the original, and the
  status line needs PROMPT's status bar over the backdrop. The label text
  over the hybrid braille backdrop needs the glyph mix rule added here.
- **Pattern materials as SDK fields.** Only solid is exact. The original
  quantizes at three points the float fields do not: cell coordinates in
  Q8 with truncating division by the scale, the phase in whole 1024ths of
  the period, and the palette blend in thousandths (then integer
  smoothstep, then a per-channel mix truncated toward zero). Wave,
  rotating linear, plasma, moiré, aurora and interference also add sines
  from a 1024-step table rounded to thousandths and scaled to the phase
  unit (±1000/1024 of a cycle, not ±1). These kinds genuinely need the
  callback carrying the original integer formula
  (`examples/asset-lab/source_pattern.c`); diagonal has no field of the
  same geometry.
- **WEATHER's 360-hue ink wheel stays data.** It is not the `nrLabColor`
  path: `tools/parity/weather_palette.py` takes it from the original's
  integer `nrWindowPaletteSourceFixedOklch`. With the table trig source,
  linear rounding and 16 chroma steps, `nt_color_to_rgba_with` gives
  258/360 of its entries; matching it needs that fixed-point converter.
- **TrueType versus FreeType.** Not a cell parity claim: the original has
  no cell renderer. FreeType auto-hints the unhinted lab font (whole stems
  move one sample in 'S'). The hinting-free CFF test glyphs agree to
  0.991, with FreeType adding 14 edge samples.
- **libm swap.** With `tools/use_bundled_math.py` applied (79 calls in 22
  files at the first round), every score was unchanged. Not rerun on this
  branch, per the coordinator.

## Added to the SDK

- `<nocturne/numeric.h>` adds `nt_sin`, `nt_cos`, `nt_tan`, `nt_atan`,
  `nt_atan2`, `nt_exp`, `nt_expm1`, `nt_log`, `nt_log1p`, `nt_pow`,
  `nt_cbrt` and `nt_hypot` from fdlibm 5.3, in `src/fdlibm/`. The Sun
  notices are kept and installed as `fdlibm-NOTICE.txt`. Two deviations
  from fdlibm:
  - pow follows C99 Annex F for `pow(+1, y)` and `pow(-1, ±inf)`.
  - TheDraw lettering deviates from tdfiglet in three places, none present
    in the measured font: `&` is an end marker that takes no cell (tdf.md
    semantics; tdfiglet draws it), byte 0xFF is a space (tdfiglet gives
    U+00A0), and bytes below 0x20 are spaces (as tdfiglet). Glyph data
    that overruns its declared box is rejected; tdfiglet writes out of
    bounds.
  - atan2 keeps the original engine's sign of an underflowed quotient, so
    `atan2(-tiny, +huge)` is `+0`.

  `src/nt_math.h` holds the policy: operations IEEE 754 rounds exactly
  (sqrt, fma, floor, ceil, round, trunc, fmod, remainder, remquo, fabs,
  fmin, fmax, copysign, frexp, ldexp, scalbn, modf, nearbyint, nextafter)
  stay on libm.
- **Determinism flags.** The libraries build with `-ffp-contract=off
  -fno-fast-math`, or `/fp:precise` on MSVC. The math also requires
  `FLT_EVAL_METHOD == 0`, which is a compile error otherwise; 32-bit x86
  needs `-msse2 -mfpmath=sse`. An application that carries its own
  formulas should use the same flags. Turning the flags on changed no
  widget or atlas parity score, and all 55 existing tests still pass.
- **`tools/use_bundled_math.py`** rewrites the libm calls in `src/`
  (79 calls in 22 files at the first round) and reports any uncovered use. Run on a
  copy of this tree, the result builds, passes all tests and leaves the
  widget and atlas parity outputs byte-identical. A second run changes
  nothing.
- **`<nocturne/cell_art.h>`** adds:
  - `NtArtCell`, `NtCellArt` and `nt_cell_art_decode_ansi`;
  - `nt_cell_art_from_words` for the original command's cells;
  - `nt_surface_cell_art`, `nt_paint_cell_art` and the stock leaf
    `nt_cell_art_mount` / `_update`;
  - options for opacity, base (`FLATTEN`, `BACKGROUND`) and mix
    (`ENCODED`, `LINEAR`).
- **`<nocturne/tdf.h>`** adds:
  - `nt_tdf_decode` for every font of a file (color, block, outline);
  - `nt_tdf_render` into cell art, with extra spacing, space width, ink
    and paper, a caller outline style, transparent blanks and iCE
    colors;
  - `nt_cp437_scalar`.
- **`<nocturne/outline_font.h>`** reads TrueType glyf fonts: head, maxp,
  hhea, hmtx, short and long loca, cmap 4 and 12, simple and composite
  glyphs, and kern format 0. It draws text onto `NtCanvas` by
  nonzero-winding coverage, with a threshold or as alpha, plus
  oversampling, aspect, tracking and kerning.
  - Composite components are placed by x/y offset or by point matching.
  - CFF outlines (`OTTO`): the original host drew OpenType outlines
    through HarfBuzz `hb_font_draw_glyph` with a `cubic_to` callback
    (`native/hosts/python/font_shaper.py`), so CFF fonts are read: CFF 1,
    name- or CID-keyed (FDSelect 0 and 3), Type 2 charstrings with local
    and global subroutines, hint masks (skipped) and all flex forms
    (`src/outline_cff.c`).
  - Coverage is exact along each scanline, with 16 scanlines per sample
    row by default.
  - Not supported: CFF2, the retired Type 2 arithmetic and storage
    operators and seac accents, collections, hinting, GPOS and shaping.
- **`<nocturne/palette.h>`** adds `nt_palette_set_decode_json` (the
  palettes.json format), `nt_color_parse_hex` and `nt_palette_xterm`.
- **`<nocturne/paint_sample.h>`** gains (additive):
  - `NtPaintTrack` (initial, step, rate, range, period, boundary,
    easing, seed, and a trig source for sine easing) and
    `nt_paint_track_sample`;
  - `NT_PAINT_CHANNELS` (`NtPaintChannels`): tracks in any space, an
    alpha track, per-index scope, hue step, cyclic stops and indexed
    palettes;
  - `NT_PAINT_SAMPLER` (`NtPaintSampler`), a caller callback;
  - `nt_paint_sample_index` and `nt_paint_sample_index_rgba`.
- **`<nocturne/color.h>`** gains `NtRgbaConversion` and
  `nt_color_to_rgba_with`: byte rounding (`NT_QUANTIZE_ENCODED` or
  `NT_QUANTIZE_LINEAR`, nearest in linear light from a fixed table) and the
  chroma bisection count.
- **`<nocturne/color.h>`** gains a trig source and `NtRgbaConversion.trig`
  for the OKLCH hue (since the consolidation `NtMath` in `numeric.h`,
  `nt_math_sin`, `nt_math_cos`, `nt_math_valid` and
  `NtRgbaConversion.math`; see CONSOLIDATION.md).
- **`<nocturne/material.h>`** adds `NtMaterialHook`, `nt_material_hook`
  and `nt_material_sample`. They apply any paint to everything a node
  writes, label, button, panel and editor text included (offered through
  the surface tap), sampled at `origin + local` with a chosen
  `NtRgbaConversion`, and repaint on the hook's cadence so the material
  animates on a running tree. `NtMixRule` (on the same hook) writes the
  node's fills and single-column glyphs with `paint_mix.h`: an exact
  fill coverage that tints half blocks and braille, and glyphs that fold
  the coverage of the glyph they replace. The hook record is now written
  while its node paints (`painting`), so `nt_material_hook` takes a
  non-const pointer. Nothing in `surface.c`, `widgets.c` or
  `component_layout.c` changed.

Every decoder has malformed-input tests:

- truncation at every byte;
- 20,000–30,000 seeded bit-flip rounds;
- targeted corruptions: loca order, cmap overrun, component cycles,
  glyph box overrun, huge ANSI parameters, depth limits and duplicates;
- allocation failure injected at every allocation, with leak counts.

All of them pass under `NOCTURNE_SANITIZE=ON`.

## Example

`examples/asset-lab` uses only public headers. It builds its own TheDraw
and TrueType fonts from a 3×5 letter design, so no third-party font is
needed. The original pattern formula and palette choices are example
data. Run `asset_lab` with no arguments for everything on the terminal,
or see the usage comment for each scene and `--dump`.
