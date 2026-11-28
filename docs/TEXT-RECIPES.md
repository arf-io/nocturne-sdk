# Text effect recipes

Use the same layout for measuring, caret mapping and effect painting. For
each frame, set `NtTextPaintOptions.elapsed_us` from your playback clock,
choose full or reduced motion, and draw onto the current scene. Use
`nt_paint_text_effect` in component paint callbacks.

This reveal gives each visible grapheme a 75 ms fade, with starts 24 ms
apart in logical reading order. While the fade runs, the accent glyphs
rotate every 15 ms. A grapheme with no matching-width accent keeps its
authored glyph.

```c
#include <nocturne/text_effect.h>

NtResult paint_title(const NtSurfaceView *surface, const NtTextLayout *layout,
                     NtTimeUs elapsed, NtMotionPolicy motion)
{
    static const NtByteView alphabet[] = {{"*", 1}, {"+", 1}, {".", 1}};
    const NtTextEffect effect = {
        .duration_us = 75000,
        .schedule = {.stagger_us = 24000},
        .opacity_easing = NT_EASE_OUT,
        .glyphs = {NT_TEXT_FLIPBOARD, alphabet, 3, 15000, 0},
        .seed = 42
    };
    const NtTextPaintOptions paint = {
        .base = {.color = {.foreground = {218, 221, 224, 255}}},
        .elapsed_us = elapsed,
        .motion = motion
    };
    return nt_text_effect_paint(surface, (NtCellPoint){2, 1}, layout, &paint, &effect);
}
```

Set `visibility` to `NT_TEXT_HIDE` to run an exit, and schedule its start
from the caller's clock. A trail example is `.trails = {2, 16000, .5}`,
which draws history layers 16 ms apart.

## Reproducing the original 36 transitions

The source checkout's `examples/text-transitions` plays all 36 named
nocturne-tui-sdk text transitions. It matches the original engine cell for
cell, as measured in the source checkout's `docs/parity/TEXT.md`. The
formulas, defaults, alphabets and palette are example data. The effect
record that carries them uses only public options:

```c
const NtTextEffect effect = {
    .visibility = hide ? NT_TEXT_HIDE : NT_TEXT_REVEAL,
    .seed = seed,
    .trails = {.count = trail_length, .decay = 1, .mode = NT_TEXT_TRAIL_ECHO},
    .transform = transform,          /* the per-identity pose formula */
    .context = run,
    .schedule_hook = schedule,       /* delay and duration per cluster, unquantized */
    .transform_all = true,           /* poses before onset and after settling too */
    .ink = NT_TEXT_INK_FLATTEN,      /* opaque encoded-sRGB ink over the cell's apparent color */
    .rounding = NT_TEXT_ROUND_HALF_UP,
};
```

Ingredients of the original look:

- **Clock.** The schedule hook returns `start_us` and `duration_us` from the
  original formula. That is `delay + floor(rank / batch) * stagger`, plus a
  seeded jitter for profile 0, and the duration divided (profile 0) or
  multiplied (profile 1) by a seeded variation. The transform reads
  `sample->progress` as raw progress and `sample->age_us` as the time since
  onset. It eases progress itself, with smooth easing (`NT_SMOOTH`) as the
  default.
- **Seeded unit.** `nt_hash32(seed ^ ((index + 1) * 0x9e3779b9)) / 2^32`.
  The index is the code-point index, and a newline takes one.
- **Phases.** With `transform_all`, the transform sees `NT_DELAYED`,
  `NT_RUNNING` and `NT_FINISHED`.
  - A finished cluster settles at opacity 1 (show) or 0 (hide). For
    profile 0 it keeps its hue `index * hueSpread`.
  - Before onset, profile 0 hides already show their substituted glyphs.
    Profile 1 hides show the original glyph in place.
- **Echo trails.** For skyfall, constellation, prism-weave, comet-stitch
  and orbital, layer n moves by `(-wind * .15 * n, -/+ .45 * n)` and its
  opacity is multiplied by `away / (n + 2)`.
- **Color.** The base foreground is the material color, for example
  OKLCH(.76, .08, 190) for material 2, which is `0x71c2bc`. The hue shift
  rotates OKLab a/b by the old table sine and cosine, and the transform
  passes the result as the pose's `recolor` color. Opacity then mixes that
  color into the backdrop.
  - The old table is `round(sin(2πi/4096) · 2^30)`, linearly interpolated.
  - The conversion uses `nt_color_convert` and `nt_color_to_rgba_quantized`
    with chroma reduction and `NT_QUANTIZE_LINEAR`.
  - `NT_TEXT_HUE_OKLAB` with `NT_QUANTIZE_LINEAR` gives the same result with
    libm trigonometry. In the measured corpus it differs from the old engine
    in one cell.

[`recipes/text.tsv`](recipes/text.tsv) lists the per-identity formula for each
algorithm and profile, with its measured result. In it, `r` and `b` are seeded
units, `p` is eased progress, `raw` is linear progress and `away` is `1 - p`
for show or `p` for hide.

| Catalogue reference | Algorithm / profile | Measured |
|---|---:|---|
| `text/direct-ink` | 0 / 0 | cell-exact, show and hide |
| `text/ink-dissolve` | 1 / 0 | cell-exact, show and hide |
| `text/glyph-rain` | 2 / 0 | cell-exact, show and hide |
| `text/cipher-resolve` | 3 / 0 | cell-exact, show and hide |
| `text/station-board` | 4 / 0 | cell-exact, show and hide |
| `text/ribbon-left` | 5 / 0 | cell-exact, show and hide |
| `text/ribbon-right` | 6 / 0 | cell-exact, show and hide |
| `text/travelling-line` | 7 / 0 | cell-exact, show and hide |
| `text/satellite-type` | 8 / 0 | cell-exact, show and hide |
| `text/star-map-type` | 9 / 0 | cell-exact, show and hide |
| `text/prism-stitch` | 10 / 0 | cell-exact, show and hide |
| `text/gravity-loom` | 11 / 0 | cell-exact, show and hide |
| `text/scanline-type` | 12 / 0 | cell-exact, show and hide |
| `text/elastic-type` | 13 / 0 | cell-exact, show and hide |
| `text/keystep` | 14 / 0 | cell-exact, show and hide |
| `text/curtain-type` | 15 / 0 | cell-exact, show and hide |
| `text/glyph-fall` | 16 / 0 | cell-exact, show and hide |
| `text/ash-type` | 17 / 0 | cell-exact, show and hide |
| `text/instant-ink` | 0 / 1 | cell-exact, show and hide |
| `text/velvet-dissolve` | 1 / 1 | cell-exact, show and hide |
| `text/skyfall-type` | 2 / 1 | cell-exact, show and hide |
| `text/static-resolve` | 3 / 1 | cell-exact, show and hide |
| `text/departure-board` | 4 / 1 | cell-exact, show and hide |
| `text/weft-left` | 5 / 1 | cell-exact, show and hide |
| `text/weft-right` | 6 / 1 | cell-exact, show and hide |
| `text/rising-ink` | 18 / 1 | cell-exact, show and hide |
| `text/falling-ink` | 16 / 1 | cell-exact, show and hide |
| `text/ticker-type` | 7 / 1 | cell-exact, show and hide |
| `text/iris-type` | 19 / 1 | cell-exact, show and hide |
| `text/constellation-type` | 9 / 1 | cell-exact, show and hide |
| `text/prism-weave` | 20 / 1 | cell-exact, show and hide |
| `text/ink-tide` | 21 / 1 | cell-exact, show and hide |
| `text/comet-stitch` | 22 / 1 | cell-exact, show and hide |
| `text/orbital-type` | 8 / 1 | cell-exact, show and hide |
| `text/folded-type` | 23 / 1 | cell-exact, show and hide |
| `text/zipper-type` | 24 / 1 | cell-exact, show and hide |

The [animated text contract](CONTRACTS.md#animated-text-effects) defines
sampling, grapheme width, clipping and settlement. The [installed text effect
consumer](../tests/consumer/text_effect.c) exercises recipes in both mounted and
surface paint paths, and the [options consumer](../tests/consumer/text_effect_options.c)
covers the options above.
