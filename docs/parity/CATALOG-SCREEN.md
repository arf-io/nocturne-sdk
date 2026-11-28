# CATALOG-SCREEN: the screen-plane ops of the old vocabulary

The SCREEN family of the catalog vocabulary (`catalog/`, see
`docs/parity/CATALOG.md`): text and its transitions, materials, cell art,
status areas and indicators, the prompt, its document and input, and the
widget's material and blending. Glue: `catalog/vocabulary/glue/text.c`,
`assets.c`, `prompt.c`, `stage.c` (with `screen.h`), and `core.c` (widget),
all compiled in the core family.

## Results

Whole frame against the old engine (nocturne-tui-sdk 1.0.0) running the same
commands, `compare.visible` only, nothing excluded
(`tools/parity/catalog_parity.py`). Frames exact of frames compared:

| Group | Entry | Frames exact | Cells equal | First rejection |
|---|---|---|---|---|
| effects | 36 text transition studies (source paint) | 144/144 | 576000/576000 | |
| atlas | text, material, area, indicator, status (2 states each) | 10/10 | 83200/83200 | |
| atlas | prompt | 1/2 | 1920/3840 | typing-weather: `prompt-appearance.weather` (typing weather, not drawn) |
| atlas | widget-* (18 entries) | 36/36 | 69120/69120 | |
| atlas | stage, model | 0/4 | 0 | `source-stage`, then `floor`; `model-view` (not this family) |
| atlas-withheld | prompt, cell-art (written) | 4/4 | 33280/33280 | |
| atlas-withheld | reader (written: window, F6, PageDown) | 0/2 | 0 | `window` (WINDOWS family), then `key` F6 |
| widget-variations | 17 sequences x 3 times (4 new: rules, scrollbars, charts and materials over the stars) | 51/51 | 80784/80784 | |
| screen-variations | 12 written sequences x 3 times (new group) | 36/36 | 111900/111900 | |

The screen-variations group: layered cell art with slot reuse after
removal, prompt editing (input, paste, Backspace, Left, Ctrl-E, typed keys
with a pulsing blinking block cursor), drafted and typed text spawning the
old silk-tide fields, the grow and inactive prompt, the notifications recipe
over a solid screen, a queued status lifecycle with ack, dismiss and purge,
indicators inside and outside an area, canonical text in a moving HSL
material, source paint through a gradient material, glyph-fall in the
source phase, and a resize after text, status and prompt.

**Differential validation** (`tools/parity/catalog_validation_screen.py`):
194 cases (valid and invalid commands of text, material, prompt, draft,
input, paste, key, prompt-appearance, pause, area, status, ack-status,
dismiss, purge-status, indicator, cell-art, remove-cell-art) sent to both
engines; accept/reject agrees in 194.

**Text transitions in the example** (`tools/parity/text_parity.py`): the
576 canonical frames stay exact, and the source-paint model (all 36 x show
and hide x 8 times) and the source phase of glyph-fall and ash-type are
exact too (docs/parity/TEXT.md).

## What was added to the SDK

| Where | Addition | Test |
|---|---|---|
| `text_effect.h` | `NtTextPose.placed` (offset is the cell in the painted view), `NtTextPose.stamp` (FLATTEN ink writes at zero opacity), `NT_TEXT_TRAIL_ECHO_RISING`, `NtTextEffectSample.motion` | `text_effect_options.c` `rising_echoes()`; reverting the rising order fails line 240 |
| scene `text-effect` | `effect.mix` (`rounding`, `flatten`), trail mode `echo-rising` | `scene_mix_choices.c` `text_effect_mix()` |
| scene `wait` | `sequence`, `ink`, `inkAlpha` (NtWaitOptions' existing fields) | `scene_mix_choices.c` `wait_ink()`; dropping `sequence` fails line 119 |
| scene `layer-view` | up to 1024 draws and paints (was 64; the old engine has 192 fields) | not covered by a consumer test |

The example `text-transitions` gained the source and source-paint phase
models, a material ink callback (`TtInk`), `tt_effect`, `tt_hue_shift`, the
old 2048-point text capacity, and links camera-sky's source text wheel.

## Deviations and decisions

- **Input is not routed through `nt_scene_dispatch`.** The old document is
  mirrored as code points (`old.prompt-state`) and every `draft`, `input`,
  `paste` and editing `key` edits it as `commands.c` does, then shows it in
  the shell's stock prompt as an accepted draft with `keys: []`. That keeps
  every edit inside the scene transaction (rollback and snapshots cover
  it) and gives the old semantics exactly; dispatch would apply the SDK's
  key map to a live tree outside the transaction.
- **Shell layer order** (`vocabulary.c` `shell_sync`): world, background
  cell art, text, content (widgets), status areas, indicators, chrome
  (prompt, header), overlay cell art, as `render.c`/`ui.c` draw. Windows
  belong between content and status.
- **The prompt view** (`old.prompt-view`) carries the shell prompt's options
  and the rows it takes from the scene viewport; `shell_sync` applies both.
  `catalog_shell_follow` lets glue re-emit size-dependent elements after a
  shell emission (text runs, areas, indicators, the prompt view).
- **`pause`** is implemented here (paused false; paused true fails by name)
  because nearly every recipe ends with it. If another branch implements it
  too, `catalog_implement` registers the op twice: keep one.
- **Static materials only** for widgets, areas and indicators (their stock
  components take one ink); a moving, per-character or blended slot fails
  by name, and so does changing a slot a live widget, area or indicator
  uses. Text follows any material, moving ones included.
- **Rejected by name, not drawn yet:** text retargeting (a second `text` on
  a live id), typing weather events, the vim modes, the framed prompt,
  grapheme and bidi prompt layouts, F1/F6/PageUp/PageDown/ArrowUp/ArrowDown/
  SelectAll/history keys and shift selection, the cursor indicator,
  `replace-queued` coalescing and replacing a message by id.

## Not reached

`layout`, `dock-page`, `source-stage`, `source-stage-component`,
`remove-source-stage-component`, `state-register`/`-update`/`-unregister`,
`clear`, `clear-instance`, `character-rule`/`-region` and their removals,
`prompt-source`, `notification-action`, `accessibility`, `pointer`, `wheel`
still fail by name; so do `material.pattern`, the framed-only prompt fields
and `prompt.layout`/`ambiguousWidth`/`direction`.

## Reproduce

```sh
cmake -S . -B build && cmake --build build -j4 && cmake --install build --prefix "$PWD/install"
cmake -S catalog -B build-catalog -DCMAKE_PREFIX_PATH="$PWD/install" && cmake --build build-catalog -j4
NOCTURNE_TUI_SDK=<old tree> python3 tools/parity/catalog_parity.py --group effects,atlas,atlas-withheld,widget-variations,screen-variations
NOCTURNE_TUI_SDK=<old tree> python3 tools/parity/catalog_validation_screen.py
```
