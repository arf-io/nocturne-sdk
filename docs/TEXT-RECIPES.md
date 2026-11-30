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

## The 36 named transitions

`<nocturne/text_transition.h>` holds 36 stock transitions, selected by
name. Each is an ordinary effect record over public options, which is what
`nt_text_transition_effect` returns:

```c
const NtTextEffect effect = {
    .visibility = hide ? NT_TEXT_HIDE : NT_TEXT_REVEAL,
    .seed = seed,
    .trails = {.count = trail_length, .decay = 1, .mode = NT_TEXT_TRAIL_ECHO},
    .transform = nt_text_transition_transform,   /* the per-transition pose formula */
    .context = run,
    .schedule_hook = nt_text_transition_schedule, /* delay and duration per cluster, unquantized */
    .transform_all = true,           /* poses before onset and after settling too */
    .ink = NT_TEXT_INK_FLATTEN,      /* opaque encoded-sRGB ink over the cell's apparent color */
    .rounding = NT_TEXT_ROUND_HALF_UP,
};
```

How they are built (profile 0 is `NT_TEXT_TRANSITION_SCATTERED`, profile 1
`NT_TEXT_TRANSITION_SEQUENCED`):

- **Clock.** The schedule hook returns `start_us` and `duration_us` from the
  transition's formula. That is `delay + floor(rank / batch) * stagger`, plus a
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
    Profile 1 hides show the authored glyph in place.
- **Echo trails.** For skyfall, constellation, prism-weave, comet-stitch
  and orbital, layer n moves by `(-wind * .15 * n, -/+ .45 * n)` and its
  opacity is multiplied by `away / (n + 2)`.
- **Color.** The base foreground is the options' ink, stock
  OKLCH(.76, .08, 190), which is `0x71c2bc`. The hue shift
  rotates OKLab a/b by a table sine and cosine, and the transform
  passes the result as the pose's `recolor` color. Opacity then mixes that
  color into the backdrop.
  - The table is `round(sin(2πi/4096) · 2^30)`, linearly interpolated.
  - The conversion uses `nt_color_convert` and `nt_color_to_rgba_quantized`
    with chroma reduction and `NT_QUANTIZE_LINEAR`.
  - `NT_TEXT_HUE_OKLAB` with `NT_QUANTIZE_LINEAR` does the same rotation with
    libm trigonometry, which can round one channel differently.

[`recipes/text.tsv`](recipes/text.tsv) lists the per-identity formula for each
algorithm and profile. In it, `r` and `b` are seeded
units, `p` is eased progress, `raw` is linear progress and `away` is `1 - p`
for show or `p` for hide.

| Catalogue reference | Algorithm / profile |
|---|---:|
| `text/direct-ink` | 0 / 0 |
| `text/ink-dissolve` | 1 / 0 |
| `text/glyph-rain` | 2 / 0 |
| `text/cipher-resolve` | 3 / 0 |
| `text/station-board` | 4 / 0 |
| `text/ribbon-left` | 5 / 0 |
| `text/ribbon-right` | 6 / 0 |
| `text/travelling-line` | 7 / 0 |
| `text/satellite-type` | 8 / 0 |
| `text/star-map-type` | 9 / 0 |
| `text/prism-stitch` | 10 / 0 |
| `text/gravity-loom` | 11 / 0 |
| `text/scanline-type` | 12 / 0 |
| `text/elastic-type` | 13 / 0 |
| `text/keystep` | 14 / 0 |
| `text/curtain-type` | 15 / 0 |
| `text/glyph-fall` | 16 / 0 |
| `text/ash-type` | 17 / 0 |
| `text/instant-ink` | 0 / 1 |
| `text/velvet-dissolve` | 1 / 1 |
| `text/skyfall-type` | 2 / 1 |
| `text/static-resolve` | 3 / 1 |
| `text/departure-board` | 4 / 1 |
| `text/weft-left` | 5 / 1 |
| `text/weft-right` | 6 / 1 |
| `text/rising-ink` | 18 / 1 |
| `text/falling-ink` | 16 / 1 |
| `text/ticker-type` | 7 / 1 |
| `text/iris-type` | 19 / 1 |
| `text/constellation-type` | 9 / 1 |
| `text/prism-weave` | 20 / 1 |
| `text/ink-tide` | 21 / 1 |
| `text/comet-stitch` | 22 / 1 |
| `text/orbital-type` | 8 / 1 |
| `text/folded-type` | 23 / 1 |
| `text/zipper-type` | 24 / 1 |

The [animated text contract](CONTRACTS.md#animated-text-effects) defines
sampling, grapheme width, clipping and settlement. The [installed text effect
consumer](../tests/consumer/text_effect.c) exercises recipes in both mounted and
surface paint paths, and the [options consumer](../tests/consumer/text_effect_options.c)
covers the options above.
