# Widget Sheet

Widget Sheet mounts each of the 18 nocturne-tui-sdk widget kinds from
stock SDK components: label, panel, rule, button, item, cursor, progress,
plot, digits, checkbox, choice and scrollbar. Each one uses the geometry
and colors of the old component atlas request. It renders one 80 × 24
frame.

![Old atlas widgets beside stock SDK widgets](../../docs/gallery/parity/widgets.png)

```sh
cmake -S examples/widget-sheet -B build-widgets -DCMAKE_PREFIX_PATH=/path/to/nocturne-install
cmake --build build-widgets
./build-widgets/widget_sheet donut active
./build-widgets/widget_sheet checkbox default --dump checkbox.tsv
./build-widgets/widget_sheet donut default --sampling half --reveal 1600 --time 600
./build-widgets/widget_sheet bars default --reveal 1600 --change 800 --replay --time 1200
```

Kinds: `text box rule button item cursor progress bars pie donut scatter
line digits edge checkbox radio select scrollbar`. States: `default` and
`active`.

The eight chart kinds (progress, bars, pie, donut, scatter, line, digits,
edge) take the old plot options: `--sampling cell|half|braille|hybrid|inherit`,
`--reveal MS` (smoothstep from time zero), `--time MS`, `--disabled` (ink at
0.38), `--pulse` (the old `active` flag's breathing fill), `--selected`,
`--change MS` (the active state's value and data arrive mid-reveal),
`--replay` (the change restarts the reveal), `--pattern KIND:PALETTE
--palettes FILE` (the old pattern material, dot by dot; builds
`../asset-lab/source_pattern.c` in), `--plus` (scatter's plus marker),
`--start DEG --sweep DEG` (pie and donut) and `--border` (the old rounded
border with one cell of padding).

The example mounts only stock components. The old look comes from their
options, which is where an application would change it too:

| Kind | Option that sets the look |
|---|---|
| rule | `NtRuleOptions.pattern` for the travelling glyphs, and a paint hook for the hue |
| button, item, select | `NtControlStyle.marks` with the marks emptied |
| cursor | `NtCursorOptions.glyph` |
| progress | a plot of one horizontal bar (`bar_horizontal`) in the top row, growing with the reveal |
| scrollbar | stock track and thumb glyphs; `NtScrollBarOptions` takes any others |
| bars | `bar_fill`, `bar_gap`, `bar_snap`, grow reveal, `ink` brightening with the revealed level |
| pie, donut | `start_degrees`, `rim_inset`, `hole_ratio` |
| scatter, line, edge | `sample_centers`, `line_rule` `NT_LINE_BRESENHAM` |
| every chart | `ground` `NT_PLOT_GROUND_BENEATH` (disabled: `ink_alpha` 0.38), `cell_rule` `NT_CELL_RULE_BLOCK`, `sample_paint` under a pattern material |
| digits | `NT_DIGITS_SEGMENTS` with an `NtDigitsInk` per segment |

All eighteen kinds match the old atlas cell for cell in both states, and
the chart kinds match across every sampling mode, reveal time and state
(`tools/parity/plot_parity.py`, [PLOT.md](../../docs/parity/PLOT.md)). The
[parity report](../../docs/PARITY.md#widgets) has the measurements.
