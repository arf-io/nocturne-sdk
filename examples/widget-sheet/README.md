# Widget Sheet

Widget Sheet mounts 19 widget kinds from stock SDK components: label,
panel, rule, button, item, cursor, progress, plot, digits, checkbox, choice
and scrollbar. Each kind has a default and an active state, drawn on one
80 × 24 frame with the widget at column 8, row 5.

![The widget kinds in their active state](../../docs/gallery/areas/widgets.png)

```sh
cmake -S examples/widget-sheet -B build-widgets -DCMAKE_PREFIX_PATH=/path/to/nocturne-install
cmake --build build-widgets
./build-widgets/widget_sheet donut active
./build-widgets/widget_sheet checkbox default --dump checkbox.tsv
./build-widgets/widget_sheet donut default --sampling half --reveal 1600 --time 600
./build-widgets/widget_sheet bars default --reveal 1600 --change 800 --replay --time 1200
```

Kinds: `text box rule button item cursor progress meter bars pie donut
scatter line digits edge checkbox radio select scrollbar`. States: `default` and
`active`.

The eight chart kinds (meter, bars, pie, donut, scatter, line, digits,
edge) take the plot options: `--sampling cell|half|braille|hybrid|inherit`,
`--reveal MS` (smoothstep from time zero), `--time MS`, `--disabled` (ink at
0.38), `--pulse` (the `active` flag's breathing fill, the SDK's `pulse-fill` look), `--selected`,
`--change MS` (the active state's value and data arrive mid-reveal),
`--replay` (the change restarts the reveal), `--pattern KIND:PALETTE
--palettes FILE` (a pattern material of `<nocturne/pattern_material.h>`,
dot by dot), `--plus` (scatter's plus marker),
`--start DEG --sweep DEG` (pie and donut) and `--border` (a rounded
border with one cell of padding).

`progress` mounts the stock progress control, the same one the `progress` op
of a scene document mounts. `meter` is a plot of one bar that looks like it
and has its own documents, `meter-default.json` and `meter-active.json`.
`--change` also moves the progress value to the active state's, and `--pulse`,
`--selected` and `--border` change the fill and border around it. The plot
options `--sampling`, `--reveal`, `--disabled`, `--plus`, `--start` and `--sweep` are
accepted for `progress` and do not change what it draws.

The documents in `examples/scene-json/widgets` give the sheet's default and
active states at time zero, and `tools/scenes/check_documents.py` compares them
cell for cell. The sheet's flags `--reveal`, `--disabled`, `--pulse`,
`--sampling`, `--selected`, `--change`, `--replay`, `--pattern`, `--plus`,
`--start`, `--sweep`, `--border` and `--time` have no counterpart in a
document, so those frames are not compared: that is a known difference, not a
checked equality.

The example mounts only stock components. The look comes from their
options, which is where an application would change it too:

| Kind | Option that sets the look |
|---|---|
| rule | `NtRuleOptions.pattern` for the travelling glyphs, and the SDK's `rule-hue` look (`nt_rule_hue_hook`) |
| button, item, select | `NtControlStyle.marks` with the marks emptied |
| cursor | `NtCursorOptions.glyph` |
| progress | `nt_progress_mount`: a braille-ramp bar growing right in the top row, 35 of 100 (80 when active) |
| meter | a plot of one horizontal bar (`bar_horizontal`) in the top row, growing with the reveal |
| scrollbar | stock track and thumb glyphs; `NtScrollBarOptions` takes any others |
| bars | `bar_fill`, `bar_gap`, `bar_snap`, grow reveal, the SDK's `bar-ink` look (`nt_bar_ink`) brightening with the revealed level |
| pie, donut | `start_degrees`, `rim_inset`, `hole_ratio` |
| scatter, line, edge | `sample_centers`, `line_rule` `NT_LINE_BRESENHAM` |
| every chart | `ground` `NT_PLOT_GROUND_BENEATH` (disabled: `ink_alpha` 0.38), `cell_rule` `NT_CELL_RULE_BLOCK`, `sample_paint` under a pattern material |
| digits | `NT_DIGITS_SEGMENTS` with the SDK's `segment-hue` look (`nt_segment_hue_ink`) |

The same donut in cell, half-block and braille sampling, chosen with
`--sampling`:

![One donut in cell, half-block and braille sampling](../../docs/gallery/look-samplings.png)

[Widgets and prompts](../../docs/areas/widgets-and-prompts.md) and
[Plots](../../docs/areas/plots.md) describe the SDK side.
