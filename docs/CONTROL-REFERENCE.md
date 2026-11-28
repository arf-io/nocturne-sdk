# Basic control reference

The public headers declare counted UTF-8, copied configuration, typed
values and the tree's ownership rules. Setters update live state and
request paint or layout when needed. For interactive widgets, use `NtMountOptions` to
choose whether they participate in key focus or pointer hit testing. All
control intents carry their source node and can be read with
`nt_control_event_decode` before the queue entry is popped.
[Typed events, ownership and errors](CONTRACTS.md#basic-controls-and-typed-intents)

| Component | Mount, state and defaults | Runnable consumer |
| --- | --- | --- |
| Label | `nt_label_mount`, `nt_label_set`. Copied text and explicit wrap, width, alignment and paint. Display-only. | `composition_consumer`, Field Log heading and status |
| Box layout | `nt_box_layout_mount`, `nt_box_layout_set`. Copied per-child overrides. Zero initialization gives a start-aligned intrinsic row. | `box_layout_consumer`, Field Log root and rows |
| Box or panel | `nt_panel_mount`, `nt_panel_set`. One child. A frame, title and child clip are explicit. | `composition_consumer`, Field Log editor and guide |
| Rule | `nt_rule_mount`, `nt_rule_set`. Horizontal unless requested vertical. ASCII and style are caller choices. Display-only. | `composition_consumer`, Field Log separator |
| Button | `nt_button_mount`, `nt_button_pressed`. Starts released. Enter, Space and captured primary click emit activation. | `controls_consumer`, Field Log Save button |
| Selectable item | `nt_item_mount`, `nt_item_get`, `nt_item_set`. Choose initial selected state. User activation toggles it. | `controls_consumer` |
| Checkbox | `nt_checkbox_mount`, `nt_checkbox_get`, `nt_checkbox_set`. Choose initial checked state. User activation toggles it. | `controls_consumer` |
| List and radio | `nt_choice_mount` with `NT_CHOICE_LIST` or `NT_CHOICE_RADIO`. Set or clear selection, skip disabled rows, and use `visible_rows=0` for the assigned window. | `controls_consumer`, Field Log saved list |
| Select | `nt_choice_mount` with `NT_CHOICE_SELECT`. Starts collapsed. Enter or Space toggles expansion and an enabled row click chooses it. | `controls_consumer` |
| Cursor | `nt_cursor_mount`, `nt_cursor_set`. Caller chooses visibility and interval. Zero interval is steady. | `controls_consumer` |
| Wait | `nt_wait_mount`, `nt_wait_set`. Caller chooses glyph set and interval. Reduced motion uses phase zero. | `controls_consumer` |
| Progress | `nt_progress_mount`, `nt_progress_get`, `nt_progress_set`. Caller supplies value and positive maximum. Horizontal unless requested vertical. | `controls_consumer`, Field Log saved capacity |
| Scrollbar | `nt_scrollbar_mount`, `nt_scrollbar_get`, `nt_scrollbar_set`. Caller supplies extent, viewport and axis. Offset clamps to the available range. Wire its typed changes to your content. | `controls_consumer`, Field Log guide track |
| Editor and reader | `nt_editor_view_mount`, `nt_editor_view_scroll`, `nt_editor_view_offset`. View borrows the buffer. Bind editing commands explicitly. A panel frames it. Optional scrolling keys work for readers. | `editor_consumer`, `editor_history_consumer`, `controls_consumer`, Field Log draft and guide |

`NtControlStyle` uses the stock palette when omitted. Programmatic
setters update state without generating a user-action intent. Validate a
new selection against the configured entries, and check every result
when constructing a tree. See the individual contracts for invalid inputs,
failed allocation behavior, and the lifecycle of borrowed state.
[Stock display contracts](CONTRACTS.md#stock-labels-boxes-panels-and-rules) · [Box layout](CONTRACTS.md#box-layouts) · [Basic controls](CONTRACTS.md#basic-controls-and-typed-intents)

## Change how a stock component looks

Every stock component draws with glyphs and colors that the caller can
replace. A zero value in any of these fields keeps the stock look, so a
zero-initialized options record always paints.

| What to change | Where |
| --- | --- |
| Bar fill glyphs and sub-cell resolution | `NtProgressOptions.ramp`, from `nt_glyph_ramp` or your own steps. `reversed` fills from the far end. |
| Scrollbar track and thumb, at rest and under focus | `NtScrollBarOptions.track_glyph`, `thumb_glyph`, `focused_track_glyph`, `focused_thumb_glyph` |
| Cursor glyph and wait frames | `NtCursorOptions.glyph`, `NtWaitOptions.frames` |
| Rule glyphs, static or travelling | `NtRuleOptions.pattern`, from `nt_glyph_pattern` |
| Panel frame | `NtPanelOptions.glyphs`, from `nt_border_glyphs` (square, rounded, double, heavy, ASCII) or any six strokes |
| Marks beside buttons, items, checkboxes, radios, lists and selects | `NtControlStyle.marks` with `custom_marks` set. Start from `nt_control_marks_default`. An empty mark draws the label alone. |
| Bar layout, pie start and sweep, markers, sample mapping | `NtPlotOptions` |
| Digit face, padding, stroke and per-segment ink | `NtDigitsOptions` |
| ASCII output | the `ascii` flag on the component |

For anything the options do not cover, `nt_tree_set_paint_hook` attaches
an `NtPaintHook` to any mounted node, stock or custom:

- `glyph` runs for each glyph the component writes and can change its
  bytes and colors or drop it.
- `before` and `after` paint beneath and above the component.
- `replace` skips the component's own paint and keeps its measurement,
  layout, input and events.
- `repaint_us` repaints on a cadence under full motion, which animates a
  component that is otherwise static.

```c
static NtResult hue(void *user, NtPaintCell *cell, bool *keep)
{
    (void)user; (void)keep;
    const double degrees = (double)((cell->lead.x * 7 + cell->now / 20000) % 360);
    return nt_color_to_rgba((NtColor){NT_COLOR_OKLCH, {.70, .065, degrees}, 1},
                            NT_GAMUT_CLIP, &cell->style.foreground);
}

NtRuleOptions rule = {.color = ink, .pattern = nt_glyph_pattern("─·_‾-━", 150000)};
nt_rule_mount(tree, parent, mount, rule, &node);
nt_tree_set_paint_hook(tree, node, &(NtPaintHook){.glyph = hue, .repaint_us = 20000});
```

The SDK source checkout has a larger example in `examples/widget-sheet`.
[Skin fixture](../tests/consumer/skin.c)

## Run the fixtures against your installed SDK

Set `sdk` to the absolute path of the extracted SDK. To use fixtures from a
source checkout, set `fixture` to that checkout's `tests/consumer` directory.

```sh
fixture="$sdk/share/nocturne/tests/consumer"
cmake -S "$fixture" -B ./control-fixtures -DCMAKE_PREFIX_PATH="$sdk"
cmake --build ./control-fixtures
ctest --test-dir ./control-fixtures -V -R '^(controls_consumer|editor_consumer|editor_history_consumer|composition_consumer|box_layout_consumer|routing_consumer)$'
```

The controls fixture prints the assertions covered in each section. It
drives real focus, intent, pointer and value changes through the installed
API. Display-only controls exercise paint, resizing and explicit time as
applicable. The terminal example drives the same mounted controls from a
live tty. [Controls fixture](../tests/consumer/controls.c) · [Terminal quickstart](QUICKSTART.md)
