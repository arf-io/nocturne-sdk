# Widgets and prompts

The stock widgets are labels, panels, rules, buttons, items, checkboxes,
radio and select choices, cursors, wait indicators, progress bars,
scrollbars, plots, digits and editor views. The prompt is a stock
component for a command line or a framed input band, with caret styles,
typing effects and an optional vim-style modal editor. Status areas show
queued and expiring messages. None of them carries a house style: their
glyphs come from skins, and paint hooks can restyle anything they draw.

![The 18 widget kinds of the widget sheet in their active state](../gallery/areas/widgets.png)

## Headers and functions

| Header | What it gives you |
|---|---|
| [`<nocturne/widgets.h>`](../../include/nocturne/widgets.h) | `nt_label_mount`, `nt_panel_mount`, `nt_rule_mount` and their setters |
| [`<nocturne/controls.h>`](../../include/nocturne/controls.h) | `nt_button_mount`, `nt_item_mount`, `nt_checkbox_mount`, `nt_choice_mount` (radio and select), `nt_cursor_mount`, `nt_wait_mount`, `nt_progress_mount`, `nt_scrollbar_mount`, `nt_editor_view_mount`; `nt_control_event_decode` reads their typed intents |
| [`<nocturne/skin.h>`](../../include/nocturne/skin.h) | Glyph sets: `nt_glyph_ramp`, `nt_glyph_pattern`, `nt_border_glyphs`, and the marks beside buttons, items and choices |
| [`<nocturne/paint.h>`](../../include/nocturne/paint.h), [`<nocturne/component.h>`](../../include/nocturne/component.h) | `NtPaintHook`, installed with `nt_tree_set_paint_hook`: it sees every glyph and fill a node writes and can restyle, add to or replace it. `nt_tree_set_post_process` rewrites the finished frame. |
| [`<nocturne/prompt.h>`](../../include/nocturne/prompt.h) | `nt_prompt_mount`, `nt_prompt_set`, `nt_prompt_draft`, `nt_prompt_input_effects` |
| [`<nocturne/modal_edit.h>`](../../include/nocturne/modal_edit.h) | `nt_modal_editor_create` and its queries: modal editing described as data (modes, key maps, motions, operators, registers, a command line) |
| [`<nocturne/notification.h>`](../../include/nocturne/notification.h) | Expiring notifications (`nt_notification_mount`) and status areas (`nt_status_area_mount`, `nt_status_post`, `nt_status_acknowledge`, `nt_status_dismiss`) |
| [`<nocturne/editor.h>`](../../include/nocturne/editor.h) | The editor buffer under the prompt and editor view: grapheme-aware selection, undo, history and key maps |

Contracts: [stock labels and panels](../CONTRACTS.md#stock-labels-boxes-panels-and-rules),
[controls](../CONTRACTS.md#basic-controls-and-typed-intents),
[notifications and status cards](../CONTRACTS.md#notifications-and-persistent-status-cards),
[editor](../CONTRACTS.md#editor-buffer-and-grapheme-selection).
The [control reference](../CONTROL-REFERENCE.md) lists the keys each control answers.

## Options

- **Skins.** Bar ramps, rule patterns (which can travel forwards or
  backwards), border sets, cursor and scrollbar glyphs, and control marks
  are all fields of the options records.
- **Paint hooks.** A hook's `glyph` and `fill` callbacks see label, button
  and editor text as well as fills; `blend` composites a cell over what is
  beneath it. `nt_tree_set_post_process` rewrites the finished frame.
- **Prompt flow.** Marquee (one row, the caret held on the last column) or
  grow (wrapping between `min_rows` and `max_rows`, scrolling to follow the
  caret). `show` draws the whole text or only the part before the caret.
- **Prompt chrome.** Mixed fill, an optional frame, up to 8 anchored
  labels, a line-number gutter and a first-row mark.
- **Caret.** Tint, glyph or glyph on space; a braille frame pattern; blink
  with a duty cycle; pulse or OKLab hue cycling; a style callback.
- **Input effects.** One record per inserted cluster, with its cell, text,
  time and intensity, for typed, pasted and drafted input. Paste can produce
  one record per cluster, one burst or none.
- **Status areas.** Seven display modes (static, horizontal, vertical,
  fade, pop and the two fades), three layouts (ordered, queue, direct),
  coalescing, dwell derived from text length, important messages that wait
  for acknowledgement, and action buttons that emit an intent.

## The examples

[`examples/widget-sheet`](../../examples/widget-sheet/README.md) mounts each
of 18 widget kinds from stock components on an 80 × 24 screen, in a default
and an active state.

```sh
cmake -S examples/widget-sheet -B build-widgets -DCMAKE_PREFIX_PATH="$PWD/install"
cmake --build build-widgets
./build-widgets/widget_sheet donut active
./build-widgets/widget_sheet rule default --dump rule.tsv
```

`examples/prompt-catalog` draws prompt presentations, caret modes, typing
effects, status areas, indicators, a reader and vim editing, each on an
80 × 24 screen with scripted input on the scene clock.

```sh
cmake -S examples/prompt-catalog -B build-prompt -DCMAKE_PREFIX_PATH="$PWD/install"
cmake --build build-prompt
./build-prompt/prompt_catalog framed-hue 900000
./build-prompt/prompt_catalog typing-embers 1500000 --effects effects.json
./build-prompt/prompt_catalog vim-framed 2000000 --dump vim.tsv
```

The scene names are the `IS("...")` cases in
[`main.c`](../../examples/prompt-catalog/main.c), plus `first-` and one
of the 16 first-prompt presets in
[`first_prompt_data.inc`](../../examples/prompt-catalog/first_prompt_data.inc).
The vim key maps are data in [`vim.inc`](../../examples/prompt-catalog/vim.inc).

## Tests

| Test | What it checks |
|---|---|
| `controls` ([`tests/consumer/controls.c`](../../tests/consumer/controls.c)) | Pointer and key activation, typed intents, press and choice controls, indicators, the editor view, measure and layout of each control, release and refused release |
| `skin` ([`tests/consumer/skin.c`](../../tests/consumer/skin.c)) | Every glyph set, control marks, sample averaging, paint hooks before, after and on text and fills, surface taps, colour reduction and frame post-processing |
| `prompt` ([`tests/consumer/prompt.c`](../../tests/consumer/prompt.c)) | Input effect records landing where their glyph is drawn, paste policies, wide carets, layout and show modes, dispatch, and hosting a modal editor |
| `modal_edit` ([`tests/consumer/modal_edit.c`](../../tests/consumer/modal_edit.c)) | Counts, operators, registers, repeat, rejected keys, the command line and search |
| `status_area` ([`tests/consumer/status_area.c`](../../tests/consumer/status_area.c)) | Queueing, motion modes, action buttons and wait sequences |
| `notification` ([`tests/consumer/notification.c`](../../tests/consumer/notification.c)) | Click and key dismissal, replacement and expiry |
| `editor`, `editor_history` | The buffer, selection, undo and submitted history |
| [`tools/scenes/check_documents.py`](../../tools/scenes/check_documents.py) | The widget documents in `examples/scene-json/widgets/` against `widget_sheet`, and `prompt-typing.json` and `status-modes.json` against `prompt_catalog` |
