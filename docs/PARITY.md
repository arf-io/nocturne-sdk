# Parity with nocturne-tui-sdk

This SDK must be able to reproduce the look, animation, components and
screens of
[nocturne-tui-sdk 1.0.0](https://github.com/arf-io/nocturne-tui-sdk/tree/b6548007cd7ea4b582b1d1aa24f3d0cd7e2e6c7a)
(`b6548007`), at the same quality or better. This page is the index of what
has been measured. Every number comes from a running build of this SDK
compared cell by cell (glyph, foreground, background) with a render from the
old native library.

The rule the work is held to:

- The SDK supplies every root capability, and every part of a stock
  component can be restyled, augmented or replaced.
- Art and presets are not part of the SDK. Named effects, palettes and old
  formulas live in `examples/` as data and callbacks over the public API.
- When an example has to hand-roll a capability, that is a defect in the
  SDK, and the capability moves into the SDK.
- "Reproduced" means measured, not described.

## Measured results

| Area | What is compared | Result | Report |
|---|---|---|---|
| Widgets | The 18 old widget kinds, both atlas states | 18 of 18 exact | [Widgets](#widgets) |
| Charts | 11 chart kinds × 7 sampling modes × 8 states across a 1.6 s reveal; pattern materials | 7,928 of 7,928 frames | [PLOT](parity/PLOT.md) |
| Stage widgets | 14 stage kinds in 724 cases; status areas; scene backgrounds; 16 and 256 colour reduction | 2,622 of 2,622 frames | [STAGE](parity/STAGE.md) |
| Landscapes | Pearl Cascade, Copper Causeway, Tidal Glass, Silt, Red Shift: atlas states, default configuration, with stars | 8,320 of 8,320 cells per atlas state; every other frame exact | [SPATIAL](parity/SPATIAL.md) |
| 3D model | Orbital Loom, 4,608 triangles | 2,560 of 2,560 cells through the old projection; 2,532 same glyph through `nt_model_view_mount` | [SPATIAL](parity/SPATIAL.md) |
| Text transitions | All 36, show and hide, 8 times each | 576 of 576 frames | [TEXT](parity/TEXT.md) |
| Windows | All 43 transitions flat and posed in 3D; 15 backgrounds; chrome; modal; content transitions; the Atelier renderer; the atlas frame | every result exact (11.6 million cells) | [WINDOW](parity/WINDOW.md) |
| Weather and fields | 28 weather identities, 4 surface fields, electrical arcs, floor tiles; whole frames | 1,272,000 of 1,272,000 cells | [WEATHER](parity/WEATHER.md) |
| Camera and sky | Rigs, flight plans, pointer grabs; 134 skies and starfields | every sky frame exact; poses within 5e-7 | [CAMERA](parity/CAMERA.md) |
| Prompt | Compact, framed and first-prompt presets, cursors, typing effects, status, reader, vim modal editing | 699 of 699 frames; 272 of 272 key states | [PROMPT](parity/PROMPT.md) |
| Simulation | Float, surface, flow, waterfall, channel, thickness, foam, and seven studies of deposits, wind, floor collisions, rate emitters, end styles, spawn shapes and late sinks; state and whole frames, all through one stock component | 1,084,320 of 1,084,320 cells; state identical | [SIM](parity/SIM.md), [SIMVIEW](parity/SIMVIEW.md) |
| 3D graphs | Layout in 49 cases; nine scenes with selection, inspector and scrolling | positions bit-equal; 1,056,000 of 1,056,000 cells | [GRAPH](parity/GRAPH.md) |
| Assets and math | TheDraw, TrueType and CFF text, cell art, 24 materials, palettes; bundled math | every scored cell equal; sin, cos, tan, atan, atan2, exp bit-identical | [ASSETS](parity/ASSETS.md) |
| JSON layer | Expressions, conditions, triggers, schedules; widgets, one scene per area and seven simulation scenes from JSON | 406 of 406 cases; 18 of 18 widgets; 22 of 22 scenes byte-identical to C | [DECL](parity/DECL.md) |

Contact sheets for every row are in [`docs/gallery/parity/`](gallery/parity),
old engine on the left of each pair.

![Widgets](gallery/parity/widgets.png)

### Where the SDK differs

- **The model view and the landscapes through the SDK's own 3D raster.**
  About 99% of glyphs match. The old engine snaps projected vertices to a
  sixteenth of a sample; `nt_spatial_rasterize` does not round them. The
  exact old frames remain available through the old projection drawing into
  `nt_canvas_fragment`.

### What could not be replayed

Five atlas captures come from recipes that are not in the public old tree:
`prompt`, `reader`, `cell-art`, `flow` and `electrical`. Each is covered by
equivalent scenes built from the same old commands and scored against the
old engine running them; the reports say which.

## Importing old commands

The Gallery can replay old JSON through the example catalog vocabulary.
Rendering a component directly and translating an old project exercise
different entry points. The replay report lists accepted operations, field
coverage, unsupported commands and whole-frame scores by scene. [Catalog
replay](parity/CATALOG.md) · [Screen commands](parity/CATALOG-SCREEN.md) ·
[Window commands](parity/CATALOG-WINDOWS.md) · [World commands](parity/CATALOG-WORLD.md)

## The old component atlas

The old atlas has 49 entries and 100 captured states.

| Status | Entries |
|---|---|
| Whole frame exact, drawn entirely by the SDK | the 18 widgets, `pearl-cascade`, `copper-causeway`, `tidal-glass`, `silt`, `model`, `graph`, `emitter`, `field`, `floor`, `background`, `surface`, `float`, `path`, `indicator`, `area`, `stage`, `modal`, `material` |
| The component exact; old header, prompt or backdrop rows not yet composed with it | `window`, `text`, `status`, `camera`, `flight` |
| Capture not replayable; equivalent scenes exact | `prompt`, `reader`, `cell-art`, `flow`, `electrical` |
| Composed projects | `project-signal-desk`, `project-flight-deck`, `project-tidal-console` |

## Widgets

[`examples/widget-sheet`](../examples/widget-sheet/README.md) mounts only
stock components, using each old atlas request's geometry, data, colours
and clock. The old look comes from options on those components.

| Entry | Built from | What gives the old look |
|---|---|---|
| `widget-text` | `nt_label_mount` | Stock. |
| `widget-box` | fill-only `nt_panel_mount` | Stock. |
| `widget-rule` | `nt_rule_mount` | A travelling glyph pattern; a paint hook recolours each glyph through `nt_color_to_rgba_with` with the table math source. |
| `widget-button`, `widget-item`, `widget-select` | `nt_button_mount`, `nt_item_mount`, `NT_CHOICE_SELECT` | Empty marks in `NtControlStyle.marks`. |
| `widget-cursor` | `nt_cursor_mount` | `NtCursorOptions.glyph`. |
| `widget-progress`, `widget-bars` | `NT_PLOT_BARS` | Bar slot layout, `bar_horizontal`, per-bar colours. |
| `widget-pie`, `widget-donut` | `NT_PLOT_PIE`, `NT_PLOT_DONUT` | Start angle, rim inset, hole ratio, the rounded sRGB average. |
| `widget-scatter`, `widget-line`, `widget-edge` | `NT_PLOT_SCATTER`, `NT_PLOT_LINE`, `NT_PLOT_EDGES` | Sample-centre mapping, the Bresenham line rule. |
| `widget-digits` | `nt_digits_mount` | The seven-segment face with a per-segment ink. |
| `widget-checkbox`, `widget-radio` | `nt_checkbox_mount`, `NT_CHOICE_RADIO` | Stock. |
| `widget-scrollbar` | `nt_scrollbar_mount` | Stock track and thumb. |

## What the SDK gained

Each report lists its additions in full. In outline:

- **Looks on stock components:** glyph skins (`skin.h`), a paint hook that
  sees every glyph and fill a component writes (`paint.h`), a frame
  post-process (`component.h`), materials on any component (`material.h`).
- **Sampling and mixing:** averaging rules and a depth plane on the canvas
  (`canvas.h`), one mix and flatten rule set (`mix.h`), mixing over the
  frame (`paint_mix.h`), cell layers and shades (`cell_layer.h`,
  `shade.h`).
- **3D:** mesh colours, translucent layers, lines, points, light and a
  shader callback (`spatial_mesh.h`), a model view (`model_view.h`), a
  per-sample fragment compositor (`layer_raster.h`), camera rigs
  (`camera_rig.h`), backdrops and starfields (`backdrop.h`), 3D graphs
  (`graph_spatial.h`), ribbons (`spatial_ribbon.h`).
- **Motion and effects:** text effect options (`text_effect.h`), panel
  meshes and window chrome (`panel_mesh.h`, `window_chrome.h`), a modal
  layer stack (`modal.h`), stepped 3D particles with programs
  (`particle.h`), one deposit store with tiles, retention and fade
  (`deposit.h`), flow, foam, sweeps and surface response (`simulation.h`),
  and a mountable simulation scene (`simulation_view.h`).
- **Input:** a prompt component (`prompt.h`), modal editing
  (`modal_edit.h`), a stock editor key map (`editor.h`), status areas
  (`notification.h`).
- **Assets and determinism:** TheDraw, TrueType and CFF fonts, palettes,
  cell art (`tdf.h`, `outline_font.h`, `palette.h`, `cell_art.h`), and
  bundled math behind one `NtMath` source (`numeric.h`).
- **Data-driven scenes:** JSON, expressions and the scene layer (`json.h`,
  `expression.h`, `scene.h`), with an op for every mountable component.

The [consolidation notes](parity/CONSOLIDATION.md) list every identifier
that was renamed or removed along the way.

## Gallery and Workshop

[`gallery/`](../gallery/README.md) builds two single-file pages with the
SDK embedded as WebAssembly: a Gallery that plays every catalogue entry
live with controls generated from the component field tables, and a
Workshop that composes scenes and exports runnable programs.

![Gallery](gallery/gallery.png)

## Reproduce

```sh
# Old engine, once
cd nocturne-tui-sdk && sh build-native.sh --native-only
# Everything here (needs Python 3 with Pillow)
export NOCTURNE_TUI_SDK=/path/to/nocturne-tui-sdk
python3 tools/parity/run_all.py      # builds the SDK and every example, runs every comparison
python3 tools/parity/summary.py      # one line per score file; marks anything not equal
```

`run_all.py` takes tool names to run a subset and `--skip-build` to reuse
the builds. Scores land in `build-parity/`, logs in `build-parity/logs/`.
