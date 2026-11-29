# Text transitions

Text effects reveal, hide, move and recolour laid-out text one grapheme
cluster at a time, on a clock the caller supplies. The SDK provides the
scheduling, sampling and painting. A named transition, such as `glyph-rain`
or `station-board`, is a set of options and callbacks that the caller
writes; [`examples/text-transitions`](../../examples/text-transitions/main.c)
holds 36 of them.

![glyph-rain (top) and comet-stitch (bottom) at 0.35, 1.1, 2.3 and 4 s, from the text-transitions example](../gallery/areas/text-transitions.png)

## Headers and functions

| Header | What it gives you |
|---|---|
| [`<nocturne/text_effect.h>`](../../include/nocturne/text_effect.h) | `NtTextEffect`, `nt_text_effect_paint` (onto a surface), `nt_paint_text_effect` (inside a component's paint callback), `nt_text_pose_motion` and `nt_text_pose_noise` (stock pose helpers) |
| [`<nocturne/paint_view.h>`](../../include/nocturne/paint_view.h) | `nt_text_effect_view_mount` and `nt_text_effect_view_set`: a text effect as a mounted component on the tree clock |
| [`<nocturne/text_layout.h>`](../../include/nocturne/text_layout.h) | The layout an effect paints: graphemes, wide glyphs, bidirectional text and wrapping |
| [`<nocturne/color.h>`](../../include/nocturne/color.h), [`<nocturne/timeline.h>`](../../include/nocturne/timeline.h) | `nt_color_to_rgba_quantized`, `nt_rgba_rotate_hue`, and `nt_hash32` for seeded per-glyph values |

The [animated text contract](../CONTRACTS.md#animated-text-effects) defines
sampling, width, clipping and settlement.

## Options

All fields of `NtTextEffect` are zero for the stock behaviour.

- **Visibility and order.** `visibility` is `NT_TEXT_REVEAL`, `NT_TEXT_HIDE`
  or `NT_TEXT_VISIBLE`. `order` walks clusters in logical or visual order,
  forwards or backwards.
- **Timing.** `delay_us`, `duration_us` and a seeded `NtTrackSchedule`
  stagger. `schedule_hook` replaces the schedule with an unquantized start
  and duration per cluster.
- **Glyphs.** `glyphs` keeps the authored glyphs, scrambles them, or flips
  them through an alphabet at a set rate.
- **Pose.** `transform` is a callback that moves, recolours or hides each
  cluster. With `transform_all` it also runs before a cluster starts and
  after it settles.
- **Trails.** `trails.mode` draws earlier-time history layers
  (`NT_TEXT_TRAIL_HISTORY`) or same-time echoes (`NT_TEXT_TRAIL_ECHO`,
  `NT_TEXT_TRAIL_ECHO_RISING`).
- **Colour and ink.** `hue` rotates the foreground in HSL or OKLab, with
  `quantize` choosing the byte rounding. `ink = NT_TEXT_INK_FLATTEN` writes
  opaque ink mixed over the colour the cell already shows, with `mix`
  choosing the rules from `<nocturne/mix.h>`.
- **Placement.** `rounding` rounds sub-cell offsets to nearest, half up or
  down.

[Text effect recipes](../TEXT-RECIPES.md) has a worked reveal and the
per-transition formulas.

## The example

`examples/text-transitions` plays the 36 named transitions with only public
API calls. Each transition is a profile, a pose formula and its parameter
defaults; the alphabets, palette and seeded unit are example data.

```sh
cmake -S examples/text-transitions -B build-text -DCMAKE_PREFIX_PATH="$PWD/install"
cmake --build build-text
./build-text/text_transitions glyph-rain --time-ms 700
./build-text/text_transitions station-board --phase hide --time-ms 500 --dump hide.tsv
./build-text/text_transitions comet-stitch --set trailLength=8 --run 'prism-weave;y=22'
```

Without `--dump` the frame is printed as ANSI text. `--dump` writes one
`x y scalar fg bg` line per cell. `--set` changes a parameter of the first
run, `--run` adds another run, and `--reduced` applies reduced motion.

## Tests

| Test | What it checks |
|---|---|
| `text_effect` ([`tests/consumer/text_effect.c`](../../tests/consumer/text_effect.c)) | Glyph substitution, bidirectional text and settlement, transforms, trails and atomic failure, motion sampling, travel, and the mounted component's measure, layout, update and paint |
| `text_effect_options` ([`tests/consumer/text_effect_options.c`](../../tests/consumer/text_effect_options.c)) | The schedule hook, all-phase transforms, echo and rising-echo trails, rounding, flattened ink, OKLab hue with quantization, easings, recolouring and validation; each case also shows the stock path behaving differently |
| [`tools/scenes/check_documents.py`](../../tools/scenes/check_documents.py) | `examples/scene-json/scenes/text-glyph-rain.json` renders the same cells as `text_transitions glyph-rain` at 300, 600 and 1100 ms |
