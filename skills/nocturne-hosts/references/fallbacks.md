# Capabilities and fallbacks

What a host decides about colour, glyphs, widths and motion, and what the
SDK does with each decision. From `present.h`, `src/present.c`,
`src/present_internal.h`, `color_reduction.h`, `text.h`, `base.h` and the
scene help (`build-scene/scene_json any.json --help-doc help.json`).

Contents:

- The capability record
- Colour depth
- Seeing a lower colour depth before a user does
- Glyphs the terminal cannot show
- ASCII forms of the stock components
- Widths: never measure by hand
- Motion: the host decides

## The capability record

`NtTerminalCapabilities` (`present.h`): `color` (`NT_COLOR_MONO`,
`NT_COLOR_INDEXED`, `NT_COLOR_TRUECOLOR`), `interactive`, `utf8`,
`half_blocks`, `braille`, `pointer`, `bracketed_paste`, and `width` (an
`NtWidthPolicy`). A terminal host gets a suggestion from its probe
([terminal.md](terminal.md)); a page or a window sets its own (a canvas can
draw every colour and every glyph). The record goes to the presenter, not to
the tree: the tree does not know what terminal it is on and paints what its
options say, and the presenter reduces at output. Anything a screen should do differently on a
poor terminal (an ASCII border, a text cue in place of a colour) is the
host's choice, made by setting options on the tree.

## Colour depth

How the presenter writes a cell's colours (`nt_ansi_cell_colors`): it
flattens the background over the `matte` and the foreground over that, then

- truecolour: `38;2;R;G;B` and `48;2;R;G;B`;
- indexed: the nearest entry of the presenter's palette
  (`nt_palette_nearest`), written as `38;5;N`. The palette is required for
  interactive indexed output, 1 to 256 opaque colours in the terminal's index
  order. `nt_xterm256_palette` fills the reference xterm 256; a 16-colour
  terminal gets a 16-entry palette;
- monochrome: no colour sequences. `docs/COMPATIBILITY.md`: "Monochrome
  output retains glyphs and drops cell colors. Use a text or glyph cue for
  state such as focus, selection or a draft caret". `examples/field-log`
  checks `color == NT_COLOR_MONO` and changes its footer.

Do not assume truecolour. Under `TERM=xterm` or with `NO_COLOR` set the
probe does not say truecolour, and over SSH `COLORTERM` may not reach the
remote shell (not tested here). A design that relies on two close dark
colours (a panel on a background) then becomes one colour.

## Seeing a lower colour depth before a user does

`<nocturne/color_reduction.h>` rewrites every colour of a finished frame to
the nearest colour of a palette: stock `ansi16` and `xterm256`, or any
palette of 1 to 256 colours. Use it as a frame post-process
(`nt_tree_set_post_process(tree, nt_color_reduction_frame, &reduction)`) or
mount a reduction node (`nt_color_reduction_mount`). In a scene document it
is the `color-reduction` op (`reduction` or `colors`), a node that takes no
cells; place it inside a box that has room for a child, and render:

```json
{"op": "color-reduction", "id": "sixteen", "parent": "foot", "reduction": "ansi16"}
```

Observed with the test screen in `../examples/screen.json`: at `ansi16`
the two dark backgrounds both became black and the teal progress bar became
grey. The reduction uses squared distance between encoded sRGB bytes; the
indexed presenter uses `nt_palette_nearest`. Treat a reduction as a preview
of an indexed terminal, not as the same bytes.

## Glyphs the terminal cannot show

The presenter checks every glyph against the capabilities
(`glyph_supported` in `src/present.c`) and writes `?` (or `??` for a
two-column glyph) when the glyph cannot be shown in place:

- anything outside ASCII when `utf8` is false;
- braille (U+2800 to U+28FF) when `braille` is false;
- the half blocks `▀` and `▄` when `half_blocks` is false;
- a glyph whose measured width under `capabilities.width` is not the number
  of columns the frame gave it, and a few clusters terminals are known to
  draw at the wrong width (a lone regional indicator, trailing Jamo).

A lone combining mark is drawn on a dotted circle (U+25CC) so it stays in
its own cell (`frame.h`).

`?` is the last resort, not a design. If a screen is meant to run where
UTF-8 or braille may be missing, switch the components to their ASCII
forms instead.

## ASCII forms of the stock components

Fields named `ascii` exist on the scene ops `panel`, `rule`, `wait`,
`progress`, `scrollbar`, `plot`, `digits` and on a `window`'s panel (listed
from `--help-doc` at this commit; ask it again rather than trusting this
list). In C they are `ascii` members of the options records in
`widgets.h`, `controls.h` and `plot.h`, and the skins have `NT_RAMP_ASCII`
and `NT_BORDER_ASCII` (`skin.h`). A host that finds `utf8` or `braille`
false sends the same commands again with `"ascii": true`; a later command
with the same `id` updates the element.

## Widths: never measure by hand

A cell grid only lines up if every party agrees how many columns each
grapheme takes. `nt_glyph_measure(glyph, policy, &metrics)` (`text.h`)
measures one grapheme cluster under an `NtWidthPolicy` (ambiguous
characters and emoji each one or two columns) with the SDK's pinned Unicode
data (`nt_unicode_version()`). Use it, or the bindings' wrappers
(`MeasureGlyph` in Go, `sdk.measureGlyph` in TypeScript), instead of
`wcwidth`, string length or a font's advance. Labels take a `width` field
for the same policy.

The presenter measures each glyph again under `capabilities.width` and
draws `?` for a mismatch, so the policy the screen was laid out with and
the policy given to the presenter must be the same. The POSIX probe
suggests ambiguous one, emoji two. Where a user's terminal or font draws
ambiguous characters two wide, let the user choose the policy, and pass it
to both the components and the presenter.

## Motion: the host decides

`NtMotionPolicy` is `NT_MOTION_FULL` or `NT_MOTION_REDUCED` (`base.h`). It
is an argument to `nt_tree_tick`, `nt_scene_advance` and
`NtPosixHostOptions.motion`, and components read it in `update` and paint
(`nt_paint_motion`). What each component does with it is the component's
business; `nt_panel_pose_at`, for example, "selects the authored target"
under reduced motion.

There is nothing for a terminal host to probe: `NtTerminalCapabilities`
has no motion field and terminals report no preference. So a terminal
program takes a flag: `--reduced` in `nk_app_run` and the players,
`--reduced-motion` in `examples/field-log`. A page reads the browser's
preference: `site/src/js/host.mjs` follows `matchMedia('(prefers-reduced-motion:
reduce)')` and its changes, and passes it to the module (`nw_reduced`).
A window host can read the platform's accessibility setting through its
toolkit. Whatever the source, pass the same policy on every tick and
advance.
