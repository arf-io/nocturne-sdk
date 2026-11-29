# Assets: fonts, cell art, palettes, materials and numerics

The SDK reads TheDraw fonts and draws their lettering as cell art, reads
TrueType and CFF fonts and draws text by coverage on the sample grid,
decodes ANSI art, reads named palettes, and paints any node through a
material: a colour that can vary with position, index and time. The
bundled math gives the same bits on every platform, so a frame drawn from
the same inputs is the same everywhere.

![TheDraw lettering from the asset-lab example's own font, and cell art composited over half blocks, braille and text](../gallery/areas/assets.png)

## Headers and functions

| Header | What it gives you |
|---|---|
| [`<nocturne/tdf.h>`](../../include/nocturne/tdf.h) | `nt_tdf_decode` (every font of a `.tdf` file: colour, block and outline), `nt_tdf_font_count`, `nt_tdf_font_info`, `nt_tdf_render` into cell art, `nt_cp437_scalar` |
| [`<nocturne/outline_font.h>`](../../include/nocturne/outline_font.h) | `nt_outline_font_decode` (TrueType `glyf` and CFF outlines), metrics, kerning, `nt_outline_text_measure`, `nt_outline_text_draw` onto an `NtCanvas` |
| [`<nocturne/cell_art.h>`](../../include/nocturne/cell_art.h) | `NtCellArt`, `nt_cell_art_decode_ansi`, `nt_cell_art_from_words`, `nt_surface_cell_art`, `nt_paint_cell_art`, and the component `nt_cell_art_mount` |
| [`<nocturne/palette.h>`](../../include/nocturne/palette.h) | `nt_palette_set_decode_json` (the `palettes.json` format), `nt_palette_set_find`, `nt_color_parse_hex`, `nt_palette_xterm` |
| [`<nocturne/material.h>`](../../include/nocturne/material.h), [`<nocturne/paint_sample.h>`](../../include/nocturne/paint_sample.h) | `nt_material_hook` paints everything a node writes, text included, from an `NtPaint`; `NtPaintTrack` and channel paints for colours that move |
| [`<nocturne/numeric.h>`](../../include/nocturne/numeric.h) | `nt_sin`, `nt_cos`, `nt_tan`, `nt_atan`, `nt_atan2`, `nt_exp`, `nt_log`, `nt_pow`, `nt_cbrt`, `nt_hypot` and more from fdlibm 5.3; table and series trigonometry; `NtMath` to choose a source per component |

## TheDraw fonts and tdfiglet

A TheDraw `.tdf` file is a chain of fonts, each drawing the characters
`!` to `~` as cells of CP437 characters: colour fonts store a character and
a DOS attribute per cell, block fonts a character drawn in the caller's
colours, outline fonts a code that the caller's style maps to box-drawing
characters. `nt_tdf_render` lays a line of text out in one font, with
extra spacing, a space width, ink and paper, transparent blanks and iCE
colours.

The reader follows the font layout documented by
[tdfiglet](https://github.com/arf-io/tdfiglet), the SDK author's fork of the
tdfiglet figlet for TheDraw fonts. It renders colour, block and outline
fonts in the terminal, reads files that hold several fonts (`-L` lists
them), decodes descenders, and documents the file format in its
[`docs/TDF-CLASSIC.md`](https://github.com/arf-io/tdfiglet/blob/master/docs/TDF-CLASSIC.md).
Both read the same font types and iCE colours. tdfiglet is the quick way to
look through a collection of `.tdf` files and pick a font before loading
it here.

## Options

- **Cell art.** Opacity, and the flatten and mix rules of `<nocturne/mix.h>`
  that decide how art mixes over the cell beneath.
- **Outline text.** A coverage threshold or alpha, oversampling, aspect,
  tracking and kerning; 16 scanlines per sample row by default.
- **Materials.** The sample origin, the `NtRgbaConversion` (gamut policy,
  byte rounding, chroma steps), the repaint cadence, and mix rules for fills
  and glyphs.
- **Numerics.** The libraries build with `-ffp-contract=off -fno-fast-math`
  (`/fp:precise` on MSVC). Callers that carry their own formulas should use
  the same flags. `tools/use_bundled_math.py --check` reports any libm call
  in `src/` that the bundled math does not cover.

## The example

`examples/asset-lab` builds its own TheDraw and TrueType fonts from a 3 × 5
letter design, so no third-party font is needed.

```sh
cmake -S examples/asset-lab -B build-asset -DCMAKE_PREFIX_PATH="$PWD/install"
cmake --build build-asset
./build-asset/asset_lab                      # everything, to the terminal
./build-asset/asset_lab tdf NOCTURNE --dump tdf.tsv
./build-asset/asset_lab ttf Nocturne
./build-asset/asset_lab cell-art 0.5
./build-asset/asset_lab materials            # the material names
./build-asset/asset_lab material oklch-hue 1250000
./build-asset/asset_lab write-tdf lab.tdf    # the example's font, for other tools
```

## Tests

| Test | What it checks |
|---|---|
| `tdf` ([`tests/consumer/tdf.c`](../../tests/consumer/tdf.c)) | Decoding each font kind, lettering, release and malformed input |
| `outline_font` ([`tests/consumer/outline_font.c`](../../tests/consumer/outline_font.c)) | Table reading, glyphs, drawing, release and malformed input |
| `cell_art` ([`tests/consumer/cell_art.c`](../../tests/consumer/cell_art.c)) | ANSI and word decoding, budgets, malformed input and composition inside a tree |
| `palette` ([`tests/consumer/palette.c`](../../tests/consumer/palette.c)) | Decoding, lookup, malformed JSON and release |
| `material` ([`tests/consumer/material.c`](../../tests/consumer/material.c)) | Math sources, tracks, channel colours, the material hook on a running tree and mixing |
| `numeric` ([`tests/consumer/numeric.c`](../../tests/consumer/numeric.c)) | Pinned result bits for every bundled function, and C99 Annex F special values |
| [`tools/scenes/check_documents.py`](../../tools/scenes/check_documents.py) | `tdf-text.json` and `material-label.json` render the same cells as `asset_lab tdf` and `asset_lab material` |

The decoder tests also feed truncated and bit-flipped input and fail
allocations one at a time. Configure with `-DNOCTURNE_SANITIZE=ON` to run
them under the address and undefined-behaviour sanitizers.
