# PROMPT parity: prompt, cursor, typing weather, status, indicator, reader

Every scene below is rendered by `examples/prompt-catalog` (stock SDK
components; the old look is options, data and callbacks in the example) and
compared cell by cell (glyph scalar, foreground RGB, background RGB) with the
old native library replaying the same commands. Cells are normalized as in
`widget_parity.py`: the old empty upper-half block with equal colors is a
space.

**Result: 699 of 699 frames are 100% equal, across 82 scenes. In the four
vim key sequences the text, caret, selection, mode, command line and
message equal the old engine's after all 272 keys. The input-effect records
equal the old engine's in all 11 typing scenes.**

Contact sheets (old left, SDK right):
- `docs/gallery/parity/prompt.png`: 80 x 24 scenes and vim sequences
- `docs/gallery/parity/prompt-first.png`: the 16 first-prompt presets and their input paths (96 x 40)
- `docs/gallery/parity/prompt-atlas.png`: the 160 x 52 atlas recipes

## Reproduce

```sh
cmake -S . -B build && cmake --build build -j8 && ctest --test-dir build -j8
rm -rf install && cmake --install build --prefix "$PWD/install"
cmake -S examples/prompt-catalog -B build-prompt-catalog -DCMAKE_PREFIX_PATH="$PWD/install"
cmake --build build-prompt-catalog
NOCTURNE_TUI_SDK=<old repo> python3 tools/parity/prompt_parity.py      # [scene ...]
```

Scores go to `build-parity/prompt-parity.json` (per scene and time: equal
cells, the first mismatches, and the effect-record comparison). Scene scripts
live in `tools/parity/prompt_scenes.py`; the example defines the same names.

## Results

Times are milliseconds. Effects: SDK records / old records, compared as
(x, y, time) in order. Vim rows count keys: one frame and one state per key.

| scene | times | exact frames | equal cells | effects / states |
|---|---|---|---|---|
| `compact-empty` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `compact-text` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `compact-scroll` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `compact-middle` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `compact-select` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `compact-grow` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `compact-vim-inline` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `compact-vim-full` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `cursor-bar` | 0, 613 | 2/2 | 3840/3840 | — |
| `cursor-block` | 0, 613 | 2/2 | 3840/3840 | — |
| `cursor-half` | 0, 613 | 2/2 | 3840/3840 | — |
| `cursor-underline` | 0, 613 | 2/2 | 3840/3840 | — |
| `cursor-braille` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `cursor-custom` | 0, 613 | 2/2 | 3840/3840 | — |
| `cursor-blink` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `cursor-pulse` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `cursor-cycle` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `framed-marquee` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `framed-scroll` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `framed-grow` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `framed-hue` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `framed-select` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `framed-plain` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `framed-vim-inline` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `framed-vim-full` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `typing-embers` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | 23/23 equal |
| `typing-burst` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | 7/7 equal |
| `typing-off` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | 5/5 equal |
| `typing-fields` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | 29/29 equal |
| `atlas-prompt-cursor` | 0, 613 | 2/2 | 3840/3840 | 15/15 equal |
| `atlas-prompt-typing` | 350, 0, 137, 613 | 4/4 | 7680/7680 | 16/16 equal |
| `status-modes` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `status-queue` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `status-actions` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `status-bar` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `status-direct` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `indicator` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `atlas-status` | 0, 1200, 137, 613, 2450 | 5/5 | 41600/41600 | — |
| `atlas-indicator` | 0, 1200, 137, 613, 2450 | 5/5 | 41600/41600 | — |
| `reader-top` | 0, 613 | 2/2 | 3840/3840 | — |
| `reader-paged` | 0, 613 | 2/2 | 3840/3840 | — |
| `reader-end` | 0, 613 | 2/2 | 3840/3840 | — |
| `reduced-compact-empty` | 137, 450, 1200 | 3/3 | 5760/5760 | — |
| `reduced-cursor-braille` | 137, 450, 1200 | 3/3 | 5760/5760 | — |
| `reduced-cursor-blink` | 137, 450, 1200 | 3/3 | 5760/5760 | — |
| `reduced-cursor-pulse` | 137, 450, 1200 | 3/3 | 5760/5760 | — |
| `reduced-status-modes` | 137, 450, 1200 | 3/3 | 5760/5760 | — |
| `reduced-indicator` | 137, 450, 1200 | 3/3 | 5760/5760 | — |
| `compact-scalar` | 0, 137, 350, 613, 1200, 2450 | 0/6 | 11514/11520 | — |
| `typing-scalar` | 0, 137, 350, 613, 1200, 2450 | 0/6 | 11514/11520 | 9/9 equal |
| `compact-grapheme` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `compact-grow-full-row` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `compact-vim-full-long` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `first-black-creme` | 0, 37, 100, 613, 1200, 1777, 2400 | 7/7 | 26880/26880 | — |
| `first-typed-black-creme` | 0, 37, 100, 613, 1200, 1777, 2400 | 7/7 | 26880/26880 | 16/16 equal |
| `first-lavender-hush` | 0, 37, 100, 613, 1200, 1777, 2400 | 7/7 | 26880/26880 | — |
| `first-sage-embers` | 0, 37, 100, 613, 1200, 1777, 2400 | 7/7 | 26880/26880 | — |
| `first-liquid-linen` | 0, 37, 100, 613, 1200, 1777, 2400 | 7/7 | 26880/26880 | — |
| `first-typed-liquid-linen` | 0, 37, 100, 613, 1200, 1777, 2400 | 7/7 | 26880/26880 | 16/16 equal |
| `first-diagonal-silk` | 0, 37, 100, 613, 1200, 1777, 2400 | 7/7 | 26880/26880 | — |
| `first-tidepool` | 0, 37, 100, 613, 1200, 1777, 2400 | 7/7 | 26880/26880 | — |
| `first-iris` | 0, 37, 100, 613, 1200, 1777, 2400 | 7/7 | 26880/26880 | — |
| `first-dusk-plasma` | 0, 37, 100, 613, 1200, 1777, 2400 | 7/7 | 26880/26880 | — |
| `first-nebula` | 0, 37, 100, 613, 1200, 1777, 2400 | 7/7 | 26880/26880 | — |
| `first-chromatic-type` | 0, 37, 100, 613, 1200, 1777, 2400 | 7/7 | 26880/26880 | — |
| `first-typed-chromatic-type` | 0, 37, 100, 613, 1200, 1777, 2400 | 7/7 | 26880/26880 | 16/16 equal |
| `first-quiet-machinery` | 0, 37, 100, 613, 1200, 1777, 2400 | 7/7 | 26880/26880 | — |
| `first-typed-quiet-machinery` | 0, 37, 100, 613, 1200, 1777, 2400 | 7/7 | 26880/26880 | 16/16 equal |
| `first-small-pocket` | 0, 37, 100, 613, 1200, 1777, 2400 | 7/7 | 26880/26880 | — |
| `first-pearl-signal` | 0, 37, 100, 613, 1200, 1777, 2400 | 7/7 | 26880/26880 | — |
| `first-split-light` | 0, 37, 100, 613, 1200, 1777, 2400 | 7/7 | 26880/26880 | — |
| `first-braille-field` | 0, 37, 100, 613, 1200, 1777, 2400 | 7/7 | 26880/26880 | — |
| `first-plasma-360` | 0, 37, 100, 613, 1200, 1777, 2400 | 7/7 | 26880/26880 | — |
| `vim-compact` | 109 keys | 109/109 | 209280/209280 | states 109/109 |
| `vim-full` | 42 keys | 42/42 | 80640/80640 | states 42/42 |
| `vim-framed` | 76 keys | 76/76 | 145920/145920 | states 76/76 |
| `vim-framed-full` | 45 keys | 45/45 | 86400/86400 | states 45/45 |
| `compact-grapheme-marks` | 0, 137, 350, 613, 1200, 2450 | 6/6 | 11520/11520 | — |
| `first-select-black-creme` | 0, 37, 100, 613, 1200, 1777, 2400 | 7/7 | 26880/26880 | — |
| `first-cursor-nebula` | 0, 37, 100, 613, 1200, 1777, 2400 | 7/7 | 26880/26880 | — |
| `first-layer` | 0, 37, 100, 613, 1200, 1777, 2400 | 7/7 | 13440/13440 | — |

The `reduced-*` scenes add the old `accessibility` `reducedMotion` setting and
tick the SDK with `NT_MOTION_REDUCED`. Steady scenes are sampled at two times;
the first-prompt presets at 0, 37, 100, 613, 1200, 1777 and 2400 ms.

**The lone combining mark.** `compact-scalar` and `typing-scalar` lay out
one column per scalar, as the old default prompt does, with "Cafe" + U+0301.
The old engine writes the lone mark U+0301 into a cell of its own (x 6,
y 21). A frame cell holds a lone mark as given, and the terminal presenter
draws it on a dotted circle so it stays in its cell. A prompt draws the
dotted circle itself by default; `NtPromptOptions.bare_marks` stores the
mark alone, which is what the example sets and what the old engine's cell
holds. Those 12 frames were one cell short before this option existed.

### Atlas entries

| atlas state | how it is compared |
|---|---|
| `prompt/cursor`, `prompt/typing-weather` | exact atlas commands (old cell hash verified against `CAPTURES.json`): `atlas-prompt-cursor`, `atlas-prompt-typing` |
| `status/default`, `status/advanced` | Gallery recipe `notifications` (hash verified): `atlas-status` |
| `indicator/default`, `indicator/advanced` | Gallery recipe `status` (hash verified): `atlas-indicator` |
| `prompt/default`, `prompt/advanced` | **Not reproducible.** Recipe `screen-prompt-marquee-isolated` is not in the public old tree. The marquee it shows is covered by the `compact-*` scenes. |
| `reader/default`, `reader/advanced` | **Not reproducible.** Recipe `input-workflow-reader-owner-isolated` is not in the public old tree. The reader is covered by `reader-*`. |

### What the backdrop is

The `typing-*`, `atlas-prompt-*` and `atlas-status`/`atlas-indicator` scenes
contain layers other streams own: stars, the scene environment (plasma, wave),
`surface-field/silk-tide` fields, the typing-weather particle layer and the
`text/instant-ink` text. For those scenes the example paints an old frame as
data beneath its own components (`--backdrop`), and every cell of the frame is
scored. That frame is made as follows:

- **Status and indicator recipes.** The same recipe without its `area`,
  `status` and `indicator` commands. The SDK draws the areas, messages,
  buttons, indicators and the bottom status bar.
- **Prompt scenes.** The same script with the prompt kept active but drawing
  nothing: alpha 0, an empty document, cursor `none`. The prompt must stay
  active because the old engine shrinks its 3D viewport by the prompt's rows,
  so deactivating it moves the stars. A hidden prompt still draws its `>`
  mark, and the fill would tint that cell after the mark had already folded
  in what lay beneath. So that single cell comes from a render with the
  prompt deactivated: fields do not move, and the scenes have no star there.

**Typing weather.** The link is verified exactly:

- the old weather events are read from the native snapshot (located by their
  `PromptAppearance` record);
- the old field spawns are read from `info().fields`.

The ember, spark and silk-tide images themselves come from the backdrop.
Drawing them from these records is the WEATHER stream's particle work and
the field owner's work.

## What was added to the SDK

- **`<nocturne/paint_mix.h>`** (new). The old look mixes each channel in
  encoded sRGB with an exact coverage, and folds a replaced glyph's ink into
  the background. The surface only blends in linear light with byte alpha.
  - `NtTint`, `nt_rgba_mix`
  - glyph classes: `NtGlyphInk`, `nt_glyph_ink`, overridable through `NtMixOptions.classify`
  - `nt_paint_mix_fill`: tints shade ink, all ink or none, and can erase text or everything
  - `nt_paint_mix_glyph`: routed through the node's glyph hook
  - `nt_paint_peek`
- **`<nocturne/prompt.h>`** (new). `nt_prompt_mount/set/draft/input_effects`.
  - Flow: marquee (caret held on the last column) or grow (cluster wrap,
    `min_rows`/`max_rows`/`extra_rows`, caret-following scroll), with text insets.
  - Chrome:
    - mixed fill with `NtMixOptions`
    - optional frame (`NtBorderGlyphs`, mixed ink)
    - up to 8 anchored labels (titles, buttons, status rows, corner marks, the `>` mark; drawn below or above the body)
    - line-number gutter, a first-row prefix mark
  - Text: per-cluster ink callback (hue cycling), newline glyph, selection tint.
  - Caret (`NtCaretOptions`):
    - tint, glyph or glyph-on-space
    - frame pattern (braille)
    - blink with duty
    - pulse or OKLab hue-cycle ink
    - separate glyph and tint coverage
    - a style callback (breathing)
  - Input effects (`NtInputEffectOptions`, `NtInputEffect`):
    - one record per inserted cluster for typed, pasted and drafted input
    - fields: frame cell, text, tree time, intensity, serial
    - paste each/burst/off
    - per-edit limit, queue capacity
    - optional deletion and submission records
    - off-frame cells report the clamped caret cell
- **`<nocturne/notification.h>` status areas.** `nt_status_area_mount/set`,
  `nt_status_post/record/acknowledge/dismiss`, `nt_status_event_decode`,
  `NT_INTENT_STATUS`.
  - Area: mixed fill and frame, padding, margin.
  - Modes: static, horizontal, vertical, fade, pop, horizontal-fade, vertical-fade.
  - Layouts: ordered, queue (priority, gap, dwell from activation), direct.
  - Messages: count and replace-queued coalescing, derived dwell, important plus acknowledge.
  - Action buttons: styles for fresh and used buttons; pressing one emits an
    intent carrying its value.
  - Per-glyph ink callback; reduced motion; nesting through the tree.
- **`NtWaitOptions`** gains:
  - `sequence`: an owned frame list of any length, one cluster per frame
  - `ink`/`ink_alpha`: the frame mixed over the cell
- **`nt_color_to_rgba_quantized`** with `NT_QUANTIZE_LINEAR` (`color.h`): byte choice by
  linear-light distance, which the old hue-cycled text needs to match exactly.
- **Layers in `paint_mix.h`** (for the first-prompt surfaces):
  - `NtMixRounding` on `NtMixOptions` and `nt_rgba_mix_rounded`: nearest
    (stock) or truncated permille, as integer renderers mix; it drives every
    mix including the fold of a replaced glyph.
  - `nt_paint_mix_cell`: a glyph over a per-glyph scrim.
  - A generative layer whose callback decides each cell from position, time
    and the cell beneath: since the consolidation this is the shade view
    (`nt_shade_view_mount` with an `NtCellShade`); see CONSOLIDATION.md.
  - `nt_mix_text_mount/set` and `nt_mix_frame_mount/set`: mixed text runs and
    frames with a per-cell ink callback (frame index: x on top, w+h+x on the
    bottom, y on the left, w+y on the right).
- **More prompt options:**
  - `unit` (`NT_PROMPT_CLUSTER` stock, `NT_PROMPT_SCALAR`),
    `size_by_text_rows`, `overhang_rows` (see Deviations made options).
  - `show` (all, before-caret tail, before-caret head) and `center`.
  - `text_scrim`, `text_mix` (classes and rounding for text, labels, caret).
  - `modal` (a hosted modal editor) and `NtPromptLabel.source` (text, mode
    label, status: command line or message).
  - `selection_above` (tint a selection after its text) and
    `NtCaretOptions.erase_hidden` (clear the caret's cell while blinked off).
- **`<nocturne/modal_edit.h>`** (new): modal editing as data.
  - `NtModalMode`: key map, label, inserts/counts/registers/command-line
    flags, return mode, optional caret.
  - `NtModalBinding`: chord, action (move, operator, command, register
    prefix, command line, mode change), value, big words, extend, collapse,
    not-after-operator, next mode.
  - Motions: character, rows (resolved by the hosting view), document ends,
    line start/first/last/end, word next/previous/end (classifier callback).
  - Operators delete/change/yank over motions, linewise on their own key or
    rows; counts with a limit; registers by scalar (lower writes, upper
    appends, discard, unnamed); repeat of the last deletion; put
    charwise/linewise; open lines; undo/redo with the old caret rules
    (`nt_modal_editor_history`); a command line with a search prefix and an
    `execute` callback; messages. Rejected keys change nothing
    (`nt_modal_editor_last_result`).
- **`nt_editor_replace`** (`editor.h`): replace a range and leave a given
  selection; undo restores the selection before.
- **Tests:** consumer tests `paint_mix` (also rounding, scrim cells and the
  three layers), `prompt` (effect records land where their glyph is drawn;
  paste policies, limits, draft diffs; show modes; unit, sizing, overhang;
  modal hosting), `modal` (counts, operators, registers, repeat, rejection,
  command line, search, `nt_editor_replace`) and `status_area`.

The reader needed no new SDK API. It is a stock panel, viewport, column and
labels, plus a `before` hook that calls `nt_paint_mix_fill` to own its ink
plane. The header bar is a label with the same kind of hook.

## First-prompt surfaces

The old `prompt-source` kernel (`first_prompt.c`, `first_prompt_kernel.inc`)
draws the whole screen: an integer material field (five effects, four pixel
modes, three color modes, grain, focus bands) with twinkling stars beneath one
of four layouts. The prompt layout has muted lines, a `>` mark and the input
row. The playground has hue-indexed boxes, a menu, a value, bars, a braille
graph, the input row and an optional modal. The ribbon centres hue-cycled
text over a wave, and the scope shows a graph and a bar.

All 16 Gallery presets are scored at 7 times, and four of them (`black-creme`,
`liquid-linen`, `chromatic-type`, `quiet-machinery`) also take typed keys and
a paste on the clock. Their effect records equal the old field spawns. The
kernel's formulas and preset values are example data
(`examples/prompt-catalog/first_prompt.inc`, `first_prompt_data.inc`). They
paint only through the SDK:
- a cell field for the material, stars, graph, wave, dimming and modal panel;
- mixed text runs for labels, marks and bars;
- mixed frames for boxes;
- the prompt for the input row and cursor.

## Vim modal editing

The old command set, read from `commands.c` (the key handler,
`vimWordDestination`, the register store, `nrPromptFramedKey` and
`promptFramedEx`):
- **Normal mode:**
  - counts up to 9999; registers `"` with `a`–`z`, `A`–`Z` (append), `_` and `"`;
  - `h j k l`, `w b e W B E`, `0 ^ $`, arrows, Home and End;
  - `d c y` over those motions or linewise (`dd cc yy`, `j`, `k`), with `cw` acting as `ce`;
  - `x X s D C` with counts and never joining lines; `p P`, charwise or linewise; `o O`; `i a I A`;
  - `u` and Ctrl-Z/Ctrl-R undo and redo; `.` repeats `x X D d`; Escape; Backspace and Delete;
  - Ctrl-A/Ctrl-E go to the document ends; shift-arrows select.
- **Insert mode:** text, Enter, arrows and the shared keys.
- **Framed command line:** `:` and `/` with Backspace, Escape and Enter; `n`
  searches again. Ex commands: `q q! wq x w undo redo`, `set (no)number`, `set (no)nu`,
  `help` and a line number.
- **No visual mode:** `NR_PROMPT_SOURCE_VIM_VISUAL` is never assigned.

All of this is data in `examples/prompt-catalog/vim.inc`: three
`NtModalMode` records with their bindings, and the ex commands as the
`execute` callback.

Four sequences (`vim-compact`, `vim-full`, `vim-framed`, `vim-framed-full`;
109, 42, 76 and 45 keys) cover:
- counts, operators, registers, repeat and undo/redo;
- rejected keys, which the old engine refuses and the SDK also refuses with
  nothing changed;
- row motion over wrapped rows, the command line, search and messages;
- `:set nonu`, which removes the gutter, and `:q`, which closes to the framed marquee;
- a non-ASCII é.

The old typing would also spawn its field glow, which belongs to another
layer and is compared in the typing scenes. The vim scenes therefore turn
prompt weather off.

## Deviations made options

The three earlier differences are now options. Each has its own scored scene
that reaches the old behavior exactly:

| behavior | option | stock | scene | why the stock choice |
|---|---|---|---|---|
| one effect record and one column per scalar | `unit = NT_PROMPT_SCALAR` | clusters at their measured width (`NT_PROMPT_CLUSTER`) | `compact-scalar`, `typing-scalar` (stock matches old `layout: grapheme` in `compact-grapheme`) | A cluster is what a person sees and edits. Scalar columns split é and draw wide characters in half their width. |
| a prompt sized by its text rows: a caret wrapping past an exactly full last row scrolls instead of growing | `size_by_text_rows = true` | count the caret's row | `compact-grow-full-row` | Growing keeps every typed character visible. The old choice scrolls the first row out at the moment of typing. |
| the caret's scroll window one row taller than what is drawn: the old full band's last scroll row hides under its border | `overhang_rows = 1` | 0 | `compact-vim-full-long` (and `compact-vim-full`) | With no overhang the caret's row is always drawn and text never meets the frame. The old choice can hide the caret. |

The old grapheme presentation draws only the first scalar of a cluster;
the stock SDK draws the whole cluster. The old way is a glyph hook in the
example that keeps a cluster's first scalar (`compact-grapheme-marks`, exact
with é and ä written as combining sequences).

## Not reproduced

- **The two atlas pairs whose recipes are absent** (see above).
- **Named features the old engine does not have.** A grep of
  `prompt_source.c`, `prompt_framed.c`, `prompt_appearance.c`,
  `prompt_layout.c`, `first_prompt.c` and `ui.c` finds no placeholder, no
  suffix mark, no caret trail, no history hint and no per-mode cursor shape.
  Modes can still carry a caret (`NtModalMode.caret`).
- **First-prompt layers placed at the prompt or a widget.** The cells
  placement is scored (`first-layer`: a 56 x 16 rectangle, glyph alpha 0.85,
  paper alpha 0.55, a visible frame, all 7 times). The `"prompt"` and
  `{widget}` regions only choose a different rectangle and are not scored.
- **A caret inside a cluster.** The old scalar unit can put a caret between
  e and U+0301; the SDK editor keeps carets on cluster boundaries.

## Notes

- **Pulse period.** The old cursor pulse takes the cosine of `phase * 2π` in
  degrees. The example therefore passes a period `180/π` times longer.
- **First-prompt input paths.** `first-select-black-creme` shows a selection
  tinted after the kernel's text (`selection_above`). `first-cursor-nebula`
  shows a prompt-appearance bar that replaces the kernel cursor and clears
  its cell while blinked off (`caret.erase_hidden`). Both are exact.
- **Rejected keys are consumed.** A key the modal editor rejects changes
  nothing, but the prompt still consumes it (`nt_modal_editor_last_result` reports
  the rejection). The old engine returned an error to its caller. The key
  therefore does not reach host shortcuts.
- **Glyph hooks see restyled glyphs.** `nt_paint_mix_fill` rewrites the ink of
  glyphs beneath through the surface, so a node's glyph hook (which listens on
  the surface) also sees those lower-layer glyphs when it tints them.
- **Redo caret.** The old undo swaps snapshots, so redo returns to the caret
  held at the undo. `nt_modal_editor_history` keeps those carets. The editor's own
  `nt_editor_redo` restores the selection after the edit.
