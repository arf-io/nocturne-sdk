# Text transitions: measured parity

All 36 named text transitions of nocturne-tui-sdk 1.0.0 are reproduced cell
for cell (glyph scalar, foreground RGB and background RGB) by
[`examples/text-transitions`](../../examples/text-transitions/main.c). The
example calls only the public SDK API. It supplies the old formulas,
parameter defaults, alphabets, material palette, sine table and seeded unit
as data and callbacks.

**Result: 576 of 576 frames exact, 6,081 of 6,081 ink cells equal**, with 0
mismatched cells. That covers the 36 identities × show and hide × 8 times.

A further 187 cases are also exact: 977 frames and 12,615 ink cells. They
cover:
- other seeds
- wrapped multi-line text
- a sweep of every non-default parameter the example accepts
- half-cell ties
- hue quantization
- reduced motion

The `text` atlas entry is exact at 9 times.

![old engine left, SDK right, each identity at 700 ms](../gallery/parity/text-transitions.png)

The animation below plays four identities through all eight frames,
old on the left and the SDK on the right:
[`text-transitions.gif`](../gallery/parity/text-transitions.gif).

## How it was measured

```sh
cmake -S . -B build && cmake --build build -j8
cmake --install build --prefix "$PWD/install"
cmake -S examples/text-transitions -B build-text -DCMAKE_PREFIX_PATH="$PWD/install"
cmake --build build-text
NOCTURNE_TUI_SDK=<old repo> python3 tools/parity/text_parity.py   # or: ... text_parity.py glyph-rain iris-type
```

- **Scene.** The old side runs the native library in a 120 × 40 viewport.
  It uses `environment` style solid `0x101319` with no stars and
  `{"op":"text","id":1,"text":"Nocturne Ink 2030","effect":...,"x":30,"y":18,"width":60,"phase":...,"seed":2030}`.
  Every other parameter is the old default. The example draws the same run
  on a frame filled with the same color.
- **Times.** 0, 120, 350, 700, 1100, 1600, 2300 and 4000 ms. These cover
  the start, the stagger, early, middle and late progress, the longest
  jittered end, and the settled state.
- **Normalization.** The old engine fills empty cells with U+2580 where
  fg == bg. Those cells and spaces become an empty cell of their background.
- **Scored region.** Rows 1 to 36. Row 0 is the old status bar, and rows
  37 to 39 are the old prompt. The old engine draws both after the text
  layer.
- **Headline metric.** Equal cells over *ink cells*: cells that are
  non-empty on either side. Whole-region equality is also recorded.
- **Output.** Per-frame scores, with the first mismatches when any, are in
  `build-parity/text-parity.json`.
- **Discrimination checks.**
  - Comparing glyph-rain at 350 ms against the SDK at 700 ms gives 22
    mismatches. Using seed 7 against seed 2030 gives 16.
  - The ablations below show each new SDK option failing when it is reverted.

## Results per identity

Each cell entry is "equal cells / ink cells (exact frames of 8)", summed
over the eight frames.

| Identity | Profile / algorithm | Show | Hide | Reduced motion (700 ms) |
|---|---:|---:|---:|---:|
| `text/direct-ink` | 0 / 0 | 120 / 120 (8/8) | 0 / 0 (8/8) | exact |
| `text/ink-dissolve` | 0 / 1 | 84 / 84 (8/8) | 82 / 82 (8/8) | exact |
| `text/glyph-rain` | 0 / 2 | 83 / 83 (8/8) | 82 / 82 (8/8) | exact |
| `text/cipher-resolve` | 0 / 3 | 89 / 89 (8/8) | 93 / 93 (8/8) | exact |
| `text/station-board` | 0 / 4 | 89 / 89 (8/8) | 92 / 92 (8/8) | exact |
| `text/ribbon-left` | 0 / 5 | 95 / 95 (8/8) | 25 / 25 (8/8) | exact |
| `text/ribbon-right` | 0 / 6 | 94 / 94 (8/8) | 26 / 26 (8/8) | exact |
| `text/travelling-line` | 0 / 7 | 77 / 77 (8/8) | 57 / 57 (8/8) | exact |
| `text/satellite-type` | 0 / 8 | 84 / 84 (8/8) | 82 / 82 (8/8) | exact |
| `text/star-map-type` | 0 / 9 | 83 / 83 (8/8) | 80 / 80 (8/8) | exact |
| `text/prism-stitch` | 0 / 10 | 84 / 84 (8/8) | 82 / 82 (8/8) | exact |
| `text/gravity-loom` | 0 / 11 | 81 / 81 (8/8) | 81 / 81 (8/8) | exact |
| `text/scanline-type` | 0 / 12 | 78 / 78 (8/8) | 82 / 82 (8/8) | exact |
| `text/elastic-type` | 0 / 13 | 83 / 83 (8/8) | 82 / 82 (8/8) | exact |
| `text/keystep` | 0 / 14 | 95 / 95 (8/8) | 25 / 25 (8/8) | exact |
| `text/curtain-type` | 0 / 15 | 73 / 73 (8/8) | 72 / 72 (8/8) | exact |
| `text/glyph-fall` | 0 / 16 | 84 / 84 (8/8) | 82 / 82 (8/8) | exact |
| `text/ash-type` | 0 / 17 | 87 / 87 (8/8) | 82 / 82 (8/8) | exact |
| `text/instant-ink` | 1 / 0 | 120 / 120 (8/8) | 0 / 0 (8/8) | exact |
| `text/velvet-dissolve` | 1 / 1 | 91 / 91 (8/8) | 74 / 74 (8/8) | exact |
| `text/skyfall-type` | 1 / 2 | 137 / 137 (8/8) | 112 / 112 (8/8) | exact |
| `text/static-resolve` | 1 / 3 | 95 / 95 (8/8) | 78 / 78 (8/8) | exact |
| `text/departure-board` | 1 / 4 | 96 / 96 (8/8) | 79 / 79 (8/8) | exact |
| `text/weft-left` | 1 / 5 | 76 / 76 (8/8) | 69 / 69 (8/8) | exact |
| `text/weft-right` | 1 / 6 | 79 / 79 (8/8) | 70 / 70 (8/8) | exact |
| `text/rising-ink` | 1 / 18 | 91 / 91 (8/8) | 74 / 74 (8/8) | exact |
| `text/falling-ink` | 1 / 16 | 91 / 91 (8/8) | 74 / 74 (8/8) | exact |
| `text/ticker-type` | 1 / 7 | 82 / 82 (8/8) | 66 / 66 (8/8) | exact |
| `text/iris-type` | 1 / 19 | 67 / 67 (8/8) | 59 / 59 (8/8) | exact |
| `text/constellation-type` | 1 / 9 | 139 / 139 (8/8) | 123 / 123 (8/8) | exact |
| `text/prism-weave` | 1 / 20 | 138 / 138 (8/8) | 121 / 121 (8/8) | exact |
| `text/ink-tide` | 1 / 21 | 90 / 90 (8/8) | 74 / 74 (8/8) | exact |
| `text/comet-stitch` | 1 / 22 | 135 / 135 (8/8) | 124 / 124 (8/8) | exact |
| `text/orbital-type` | 1 / 8 | 136 / 136 (8/8) | 122 / 122 (8/8) | exact |
| `text/folded-type` | 1 / 23 | 91 / 91 (8/8) | 73 / 73 (8/8) | exact |
| `text/zipper-type` | 1 / 24 | 91 / 91 (8/8) | 74 / 74 (8/8) | exact |

Some low counts are expected:
- Direct-ink and instant-ink hide at once, so their hide frames have no ink.
- Ribbon and keystep hides remove the line in under 400 ms, which leaves
  little ink.

Those frames are still scored over the whole region, and every region is
exact.

### Extra cases

Each extra case uses the same scene and times, and the same scoring.

| Identity | Case | Phases | Equal / ink cells | Exact frames |
|---|---|---|---:|---:|
| glyph-rain, cipher-resolve, station-board, iris-type, comet-stitch, ash-type, star-map-type, curtain-type | seed 7 | show, hide | 1433 / 1433 | 128/128 |
| the same eight | wrapped text `"Two lines\nof ink that wrap here"` at width 12 | show, hide | 2292 / 2292 | 128/128 |
| `text/glyph-rain` | each of the 10 easings | show, hide | 1601 / 1601 | 160/160 |
| `text/comet-stitch` | each of the 10 easings | show, hide | 2558 / 2558 | 160/160 |
| `text/ribbon-left` | reverseOrder | show, hide | 120 / 120 | 16/16 |
| `text/ribbon-right` | reverseOrder (the old engine reverses twice) | show, hide | 120 / 120 | 16/16 |
| `text/prism-weave` | reverseOrder | show, hide | 262 / 262 | 16/16 |
| `text/ink-dissolve` | randomOrder | show, hide | 164 / 164 | 16/16 |
| `text/weft-left` | randomOrder | show, hide | 144 / 144 | 16/16 |
| `text/keystep` | batchSize 3 | show, hide | 120 / 120 | 16/16 |
| `text/cipher-resolve` | delayMs 250 | show, hide | 173 / 173 | 16/16 |
| `text/departure-board` | delayMs 250 | show, hide | 169 / 169 | 16/16 |
| `text/station-board` | lowercase alphabet (uppercase targets not found) | show, hide | 179 / 179 | 16/16 |
| `text/departure-board` | lowercase alphabet (targets appended) | show, hide | 175 / 175 | 16/16 |
| `text/static-resolve` | alphabet `.:+*#` | show, hide | 175 / 175 | 16/16 |
| `text/orbital-type` | material 1 | show, hide | 258 / 258 | 16/16 |
| `text/ink-dissolve` | material 0 | show, hide | 166 / 166 | 16/16 |
| `text/glyph-rain` | profile-0 trails (trailLength 2) | show, hide | 267 / 267 | 16/16 |
| `text/satellite-type` | profile-0 trails (trailLength 2) | show, hide | 271 / 271 | 16/16 |
| `text/comet-stitch` | trailLength 8 | show, hide | 529 / 529 | 16/16 |
| `text/gravity-loom` | distance 7, scatter 11, wind -3, cycles 2, overshoot 1.5, variation 1.2 | show, hide | 165 / 165 | 16/16 |
| `text/elastic-type` | distance 7, overshoot 2.5, durationMs 900, staggerMs 60, jitterMs 80 | show, hide | 155 / 155 | 16/16 |
| `text/cipher-resolve` | scrambleHz 60 | show, hide | 182 / 182 | 16/16 |
| `text/prism-stitch` | hueSpread -45 | show, hide | 166 / 166 | 16/16 |
| `text/curtain-type` | half-cell ties: no jitter or variation, 600–672 ms | show | 52 / 52 | 4/4 |
| `text/direct-ink` | 67-character text, hueSpread 7.1 | show | 58 / 58 | 1/1 |
| `text/ink-dissolve` | 67-character text, hueSpread 7.1 | show | 121 / 121 | 4/4 |

In the wrapped text, a newline takes a code-point index, a stagger slot and
a hash input, but it is not drawn. The text also wraps at a column. Reduced
motion (`accessibility` `reducedMotion: true`) is exact for all 72 identity
and phase pairs.

### The `text` atlas entry

The atlas entry is the `Ink Choreography` recipe: plasma with 160 stars,
`text/prism-weave` and `text/comet-stitch` with material 3, at 160 × 52 and
seed 2030. Replaying it reproduces the atlas cell hashes exactly. To isolate
the text layer, the old engine also renders the same scene without its
`text` commands. The example paints both runs onto that frame
(`--backdrop`), so the background (3,787 half-block plasma cells plus
braille stars) is the old engine's on both sides. Rendering plasma itself
belongs to the environment work.

| State | Time (ms) | Text-layer cells | Mismatches | Region equal |
|---|---:|---:|---:|---:|
| `default` (atlas) | 0 | 0 | 0 | 1.0 |
| `advanced` (atlas) | 1200 | 125 | 0 | 1.0 |
| recipe timeline | 200 | 39 | 0 | 1.0 |
| recipe timeline | 500 | 85 | 0 | 1.0 |
| recipe timeline | 800 | 126 | 0 | 1.0 |
| recipe timeline | 1600 | 122 | 0 | 1.0 |
| recipe timeline | 2200 | 97 | 0 | 1.0 |
| recipe timeline | 3000 | 76 | 0 | 1.0 |
| recipe timeline | 5000 | 72 | 0 | 1.0 |

## What was added to the SDK

All additions are zero-initialized to the stock behavior. They are tested in
[`tests/consumer/text_effect_options.c`](../../tests/consumer/text_effect_options.c).
Each new behavior was also checked by reverting it in the source, and the
test failed every time.

**`<nocturne/text_effect.h>`, new `NtTextEffect` fields**

- `schedule_hook` (`NtTextSchedule`, `NtTextSlot`): replaces each cluster's
  slot with an unquantized `start_us` and `duration_us`. Before this, the
  only schedule was the SDK's own seeded `NtTrackSchedule`, which cannot
  express another engine's jitter and duration variation.
- `transform_all`: calls the transform for every cluster in every phase.
  Reduced motion reports a finished cluster. The old engine keeps a hue
  gradient on settled text, and shows scrambled or flipped glyphs at full
  opacity before a hide's delay.
- `trails.mode = NT_TEXT_TRAIL_ECHO`: draws same-time echo layers just
  before their own cluster. The echo pose starts as the cluster's final pose,
  and echoes are skipped while that pose is invisible. The stock history
  trails are earlier-time samples drawn in a separate pass.
- `rounding`: `NT_TEXT_ROUND_HALF_UP` and `NT_TEXT_ROUND_FLOOR` round the
  absolute frame coordinate. Stock rounds the offset half away from zero.
- `ink = NT_TEXT_INK_FLATTEN`: writes opaque ink mixed in encoded sRGB from
  the cell's apparent color, with double opacity and half-up bytes. Any
  positive opacity replaces the glyph. The apparent color is the
  background, or for block and braille cells their mean color.
- `hue = NT_TEXT_HUE_OKLAB` and `quantize`: rotate the foreground in the
  OKLab a/b plane, with linear-light quantization.

**`NtTextPose`:** `recolor` and `color` give per-glyph foreground and
background control, before hue and opacity. `placed` makes the offset the
cluster's cell in the painted view (absolute placement, so a pose computed
in screen cells is floored exactly as computed), and `stamp` makes FLATTEN
ink write at zero opacity (the old source paint writes invisible trail dots
that replace what is beneath). `NT_TEXT_TRAIL_ECHO_RISING` draws echo
layers from one up to count whatever the current pose's opacity, and the
sample carries the paint's `motion` policy. The scene's `text-effect` op
takes `effect.mix` (`rounding`, `flatten`) and the `echo-rising` trail
mode. Tested in `text_effect_options.c` `rising_echoes()`; reverting the
rising order fails it (line 240).

**`NtTextEffectSample`, new fields:** `phase`, `start_us`, `span_us`,
`age_us` and `trail`.

**`<nocturne/color.h>`**
- `NtQuantize`
- `nt_color_to_rgba_quantized`
- `nt_rgba_rotate_hue` (HSL or OKLCH)

**`<nocturne/animation.h>`**
- `NT_CUBIC_IN_OUT` and `NT_BOUNCE_OUT` in `NtEasing`. They are accepted
  everywhere an `NtEasing` is.
- `nt_ease_back_out(overshoot, ...)`, which is not clamped.

**`<nocturne/timeline.h>`:** `nt_hash32`, a stable lowbias32 avalanche. The
example builds the old seeded unit from it.

**Why the example rotates hue itself.** The old engine takes sine and
cosine from a 4096-step table, `round(sin(2πi/4096) · 2^30)`, with linear
interpolation. The example regenerates that table as data and uses it for
every angle.
- For hue, it rotates OKLab a/b with that table, using SDK conversion,
  chroma reduction and linear-light quantization. It passes the result as
  the pose color.
- `NT_TEXT_HUE_OKLAB` uses libm. In the whole corpus that differs in one
  cell: comet-stitch with ease-out at 1600 ms, glyph `0`, red 0x4c vs 0x4b.
  There the rotated red channel's linear value is 0.1604951077, which is
  2.3e-9 above the byte midpoint, while libm's rotation lands below it.

**Ablation.** Each option was reverted to stock, one at a time, and the
whole harness was rerun. That is the 576 main frames, the 187 extra cases
and the 9 atlas times.

| Reverted | Main frames exact (of 576) | Main mismatched cells | Identities affected | Extra cases failing (of 187) | Atlas times failing (of 9) |
|---|---:|---:|---:|---:|---:|
| none | 576 | 0 | 0 | 0 | 0 |
| `recolor` off: no hue at all | 339 | 2,912 | 21 | 118 | 7 |
| `ink` to OVER | 294 | 2,810 | 31 | 106 | 8 |
| `trails.mode` to HISTORY | 516 | 1,242 | 5, all trail users | 33 | 7 |
| `transform_all` off | 459 | 1,362 | 19 | 90 | 0 |
| `quantize` to ENCODED | 576 | 0 | 0 | 5 (6 cells) | 0 |
| `rounding` to NEAREST | 576 | 0 | 0 | 1 (the half-cell ties, 4 cells) | 0 |
| libm trig instead of the old table | 576 | 0 | 0 | 1 (the cell above) | 0 |

## Residuals and limits

- There is no residual on any measured cell.
- The phase models `source` (glyph-fall, ash-type) and `source-paint` are
  reproduced (`--set phaseModel=...`): all 36 identities in source paint,
  show and hide, at the eight times (576 frames, 72 cases in the extra
  results), and the source phase of glyph-fall and ash-type (64 frames),
  every frame exact. Source paint is its own drawing path in the old engine
  (`text_transition.c` `sourceTextGlyph`): the source series trigonometry,
  floor placement in screen cells, a profile run laid out by code point and
  wrapped at the screen width less ten, clipped to rows 5 to height - 9,
  the source text wheel (lightness .83, chroma .1, hue 13 per code point
  plus 12 degrees a second), the weighted mix over the cell with only the
  four half blocks folded, and middle-dot trails drawn before the glyph in
  rising order even at zero opacity. The SDK gained three general options
  for it (below).
- Retargeting was not measured. That is a second `text` command on a live
  run, which blends from the previous pose.
- The old `sine` easing uses the table cosine, while `NT_SINE` uses libm.
  Both easing sweeps are exact.
- The old power function in the hue shift is a series, while the SDK uses
  `cbrt`. No measured cell differs.
- The old gamut map is a 16-step chroma bisection. The SDK uses
  `NT_GAMUT_REDUCE_CHROMA` with 40 steps. Every measured hue lies inside
  sRGB, so the two never diverged here.
