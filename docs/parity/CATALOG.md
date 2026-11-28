# CATALOG: the old engine's commands on NtScene

The catalog vocabulary (`catalog/`) puts every op of the old engine's
command contract on an `NtScene` under its old name, with its old fields,
and translates the ops it implements into the scene's own element ops,
driving stock components and the examples' named callbacks. It is not part
of the SDK and adds no preset to it. See `catalog/README.md` for the layout.

## What was added to the SDK

| Header | Addition | Test |
|---|---|---|
| `<nocturne/scene.h>` | `nt_scene_context_element_count`, `nt_scene_context_element_at`, `nt_scene_context_authored`: a command op reads the elements of the trial model and the fields earlier commands authored on one, so an op translating another vocabulary can update an element from what was authored before (the old engine's partial updates). | `tests/consumer/scene_layer.c` `authored()`: merged reads across transactions, enumeration, and a failing transaction that read the trial leaves the snapshot unchanged. With the read returning nothing, the test fails (line 605). |

## Results

Every comparison is the whole frame (header, prompt and status rows
included), raw cells with `compare.visible` only, against the old engine
(nocturne-tui-sdk 1.0.0 native library) running the same commands. Atlas
states replay the exact sequence whose old render hashes to the atlas
capture (`captureMatch`; all 84 replayable states and the 6 project states
are hash-verified).

The [frame table](#atlas-effects-and-projects) lists the measured result
and the first rejected operation for each scene. The [coverage
table](#coverage) lists which fields each importer accepts. Detailed
reports describe the [screen](CATALOG-SCREEN.md), [window](CATALOG-WINDOWS.md)
and [world](CATALOG-WORLD.md) command families.

**How the vocabulary draws.** The shell (header, prompt, environment)
is the old default world: the weather stream's environment and default
starfield under the old camera, its header formula and the stock prompt
with the old compact options, in the viewport rows the old engine uses
(`native/src/viewport.c`). Widgets mount stock components with the
widget-sheet example's looks; the old compositing rules that differ from a
stock component's are hooks over it (the old glyph mix over what is beneath
for text, the old fill mixing half blocks and braille, the cursor's breathing
background, the mark gap of checkbox and radio, the old pie angle through
the plot's `turn` callback). Weather identities and surface fields draw
through the weather stream's formulas in the same raster.

## Deviations and decisions

- **Records hold old objects.** An old object is an element whose fields
  are the old command's, merged; the scene's merge gives the old partial
  updates, and rollback, snapshot and restore cover the old state.
  Translating ops read records through the new `nt_scene_context_authored`.
- **Renamed stock ops.** On a catalog scene the stock `prompt`, `window`,
  `material`, `mesh`, `model-view`, `cell-art` and `reset` are `sdk.<name>`;
  the old names are the old ops. A catalog scene is opt-in (`catalog_register_*`,
  `gw_create_catalog`), so stock documents and the Workshop are unaffected.
- **Host ops.** The old `time` op is the host's advance (`catalog_command`).
  The screen vocabulary handles prompt input, paste and a subset of editing keys.
  Pointer and wheel commands remain unsupported by the legacy importer.
- **Fixed-value fields.** Some example formulas accept selected fields only at
  the study value. Coverage reports those as `fieldsFixedValue`. A simulation
  scene also checks whether it can reproduce the requested emitter optics.
- **`time.budget`** is not honored: the scene advances in 240-step chunks
  whatever the budget.
- **`style-rule`, `define.binding`, `bind.binding`** are the scene's own:
  old-shaped selectors and bindings (old families and ids) are rejected by
  the scene, so coverage does not count those fields.
- **Validation.** Ranges are the old engine's (`native/src/commands.c`) for
  the ops implemented; the generated tables mark only ids required, because
  the old engine keeps a field's current value when it is absent.
- **Widget fill over a solid screen.** Components that write their own
  background (rule, scrollbar, charts' cells, the cursor's foreground) take
  the widget fill as mixed over the solid environment color. Over the
  starfield the text kinds and the fill itself are exact (variations
  `text-over-stars`, `cursor-over-stars`); a chart or rule over a star would
  show the solid mix in that cell. Not measured.
- **Linking.** `catalog/cmake` compiles each example family with a
  generated header that prefixes its external symbols (nm), as the Gallery
  module does for wasm, so one runner holds every family.

## Import limitations

The three Workshop v1 fixtures can be imported and exported again. Their
old command sequences still contain operations that the catalog rejects.
The frame table records the result of rendering those sequences against
the original engine. The Workshop tests also cover editing, serialization
and export. [Project format](../../gallery/PROJECT.md)

Run `tools/parity/catalog_validation.py` and
`tools/parity/catalog_validation_screen.py` to compare acceptance and
rejection on the two engines. Unsupported cases are listed separately.
For a required visual match, pass `--require-exact` to
`tools/parity/catalog_parity.py` with the group and optional case filter.

## Atlas, effects and projects

`tools/parity/catalog_parity.py` (writes `build-parity/catalog-parity.json`, contact sheets `docs/gallery/parity/catalog-*.png`).

<!-- parity:begin -->
- **atlas**: 57 of 84 frames exact; 237440 of 432704 cells equal.
- **atlas-withheld**: 8 of 10 frames exact; 66560 of 83200 cells equal.
- **effects**: 444 of 444 frames exact; 2117248 of 2117248 cells equal.
- **projects**: 0 of 6 frames exact; 0 of 28800 cells equal.
- **screen-variations**: 36 of 36 frames exact; 111900 of 111900 cells equal.
- **simulation**: 198 of 198 frames exact; 1434240 of 1434240 cells equal.
- **widget-variations**: 51 of 51 frames exact; 80784 of 80784 cells equal.
- **window-variations**: 102 of 102 frames exact; 488360 of 488360 cells equal.
- **world-variations**: 168 of 168 frames exact; 527360 of 527360 cells equal.

| Group | Entry | State | Time (ms) | Size | Cells equal | Capture hash | Note |
|---|---|---|---|---|---|---|---|
| atlas | area | advanced | 1200 | 160x52 | 8320/8320 (100.00%) | match |  |
| atlas | area | default | 0 | 160x52 | 8320/8320 (100.00%) | match |  |
| atlas | background | advanced | 1200 | 160x52 | 8320/8320 (100.00%) | match |  |
| atlas | background | default | 0 | 160x52 | 8320/8320 (100.00%) | match |  |
| atlas | camera | advanced | 1200 | 160x52 | 8320/8320 (100.00%) | match |  |
| atlas | camera | default | 0 | 160x52 | 8320/8320 (100.00%) | match |  |
| atlas | copper-causeway | advanced | 1200 | 160x52 | 0/8320 (0.00%) | match | catalog_run: command: $: old op scene-art not supported by the catalog vocabulary |
| atlas | copper-causeway | default | 0 | 160x52 | 0/8320 (0.00%) | match | catalog_run: command: $: old op scene-art not supported by the catalog vocabulary |
| atlas | emitter | advanced | 1200 | 160x52 | 0/8320 (0.00%) | match | catalog_run: command: $.count: only the value weather/autumn-drift's study gives is drawn by the catalog vocabulary |
| atlas | emitter | default | 0 | 160x52 | 0/8320 (0.00%) | match | catalog_run: command: $.count: only the value weather/autumn-drift's study gives is drawn by the catalog vocabulary |
| atlas | field | advanced | 1200 | 160x52 | 8320/8320 (100.00%) | match |  |
| atlas | field | default | 0 | 160x52 | 8320/8320 (100.00%) | match |  |
| atlas | flight | advanced | 1200 | 160x52 | 8320/8320 (100.00%) | match |  |
| atlas | flight | default | 0 | 160x52 | 8320/8320 (100.00%) | match |  |
| atlas | float | advanced | 1200 | 160x52 | 0/8320 (0.00%) | match | catalog_run: command: $: old op node not supported by the catalog vocabulary |
| atlas | float | default | 0 | 160x52 | 0/8320 (0.00%) | match | catalog_run: command: $: old op node not supported by the catalog vocabulary |
| atlas | floor | advanced | 1200 | 160x52 | 0/8320 (0.00%) | match | catalog_run: command: $.environment.style: background styles of a simulation are not drawn by the catalog vocabulary so far |
| atlas | floor | default | 0 | 160x52 | 0/8320 (0.00%) | match | catalog_run: command: $.environment.style: background styles of a simulation are not drawn by the catalog vocabulary so far |
| atlas | graph | advanced | 1200 | 160x52 | 0/8320 (0.00%) | match | catalog_run: command: $: old op node not supported by the catalog vocabulary |
| atlas | graph | default | 0 | 160x52 | 0/8320 (0.00%) | match | catalog_run: command: $: old op node not supported by the catalog vocabulary |
| atlas | indicator | advanced | 1200 | 160x52 | 8320/8320 (100.00%) | match |  |
| atlas | indicator | default | 0 | 160x52 | 8320/8320 (100.00%) | match |  |
| atlas | material | advanced | 1200 | 160x52 | 8320/8320 (100.00%) | match |  |
| atlas | material | default | 0 | 160x52 | 8320/8320 (100.00%) | match |  |
| atlas | modal | advanced | 1200 | 100x40 | 0/4000 (0.00%) | match | catalog_run: command: $: old op source-modal not supported by the catalog vocabulary |
| atlas | modal | default | 0 | 100x40 | 0/4000 (0.00%) | match | catalog_run: command: $: old op source-modal not supported by the catalog vocabulary |
| atlas | model | advanced | 1200 | 80x32 | 0/2560 (0.00%) | match | catalog_run: command: $: old op model-view not supported by the catalog vocabulary |
| atlas | model | default | 0 | 80x32 | 0/2560 (0.00%) | match | catalog_run: command: $: old op model-view not supported by the catalog vocabulary |
| atlas | path | advanced | 1200 | 160x52 | 0/8320 (0.00%) | match | catalog_run: command: $: old op node not supported by the catalog vocabulary |
| atlas | path | default | 0 | 160x52 | 0/8320 (0.00%) | match | catalog_run: command: $: old op node not supported by the catalog vocabulary |
| atlas | pearl-cascade | advanced | 1200 | 160x52 | 0/8320 (0.00%) | match | catalog_run: command: $: old op scene-art not supported by the catalog vocabulary |
| atlas | pearl-cascade | default | 0 | 160x52 | 0/8320 (0.00%) | match | catalog_run: command: $: old op scene-art not supported by the catalog vocabulary |
| atlas | prompt | cursor | 0 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | prompt | typing-weather | 350 | 80x24 | 0/1920 (0.00%) | match | catalog_run: command: $: typing weather (prompt-appearance.weather) is not drawn by the catalog vocabulary so far |
| atlas | silt | advanced | 1200 | 160x52 | 0/8320 (0.00%) | match | catalog_run: command: $: old op scene-art not supported by the catalog vocabulary |
| atlas | silt | default | 0 | 160x52 | 0/8320 (0.00%) | match | catalog_run: command: $: old op scene-art not supported by the catalog vocabulary |
| atlas | stage | advanced | 1200 | 144x48 | 0/6912 (0.00%) | match | catalog_run: command: $.commands[1]: old op source-stage not supported by the catalog vocabulary |
| atlas | stage | default | 0 | 144x48 | 0/6912 (0.00%) | match | catalog_run: command: $.commands[1]: old op source-stage not supported by the catalog vocabulary |
| atlas | status | advanced | 1200 | 160x52 | 8320/8320 (100.00%) | match |  |
| atlas | status | default | 0 | 160x52 | 8320/8320 (100.00%) | match |  |
| atlas | surface | advanced | 1200 | 160x52 | 8320/8320 (100.00%) | match |  |
| atlas | surface | default | 0 | 160x52 | 8320/8320 (100.00%) | match |  |
| atlas | text | advanced | 1200 | 160x52 | 8320/8320 (100.00%) | match |  |
| atlas | text | default | 0 | 160x52 | 8320/8320 (100.00%) | match |  |
| atlas | tidal-glass | advanced | 1200 | 160x52 | 0/8320 (0.00%) | match | catalog_run: command: $: old op scene-art not supported by the catalog vocabulary |
| atlas | tidal-glass | default | 0 | 160x52 | 0/8320 (0.00%) | match | catalog_run: command: $: old op scene-art not supported by the catalog vocabulary |
| atlas | widget-bars | active | 650 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-bars | default | 0 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-box | active | 650 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-box | default | 0 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-button | active | 650 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-button | default | 0 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-checkbox | active | 650 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-checkbox | default | 0 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-cursor | active | 650 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-cursor | default | 0 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-digits | active | 650 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-digits | default | 0 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-donut | active | 650 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-donut | default | 0 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-edge | active | 650 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-edge | default | 0 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-item | active | 650 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-item | default | 0 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-line | active | 650 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-line | default | 0 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-pie | active | 650 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-pie | default | 0 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-progress | active | 650 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-progress | default | 0 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-radio | active | 650 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-radio | default | 0 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-rule | active | 650 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-rule | default | 0 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-scatter | active | 650 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-scatter | default | 0 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-scrollbar | active | 650 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-scrollbar | default | 0 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-select | active | 650 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-select | default | 0 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-text | active | 650 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | widget-text | default | 0 | 80x24 | 1920/1920 (100.00%) | match |  |
| atlas | window | advanced | 1200 | 160x52 | 0/8320 (0.00%) | match | catalog_run: command: $.material: old field not supported by the catalog vocabulary |
| atlas | window | default | 0 | 160x52 | 0/8320 (0.00%) | match | catalog_run: command: $.material: old field not supported by the catalog vocabulary |
| atlas-withheld | cell-art | written | 0 | 160x52 | 8320/8320 (100.00%) | - |  |
| atlas-withheld | cell-art | written | 1200 | 160x52 | 8320/8320 (100.00%) | - |  |
| atlas-withheld | electrical | written | 0 | 160x52 | 8320/8320 (100.00%) | - |  |
| atlas-withheld | electrical | written | 1200 | 160x52 | 8320/8320 (100.00%) | - |  |
| atlas-withheld | flow | written | 0 | 160x52 | 8320/8320 (100.00%) | - |  |
| atlas-withheld | flow | written | 1200 | 160x52 | 8320/8320 (100.00%) | - |  |
| atlas-withheld | prompt | written | 0 | 160x52 | 8320/8320 (100.00%) | - |  |
| atlas-withheld | prompt | written | 1200 | 160x52 | 8320/8320 (100.00%) | - |  |
| atlas-withheld | reader | written | 0 | 160x52 | 0/8320 (0.00%) | - | catalog_run: command: $.key: the help modal, the window reader, history, vertical motion and selection keys are not drawn by the catalog vocabulary so far |
| atlas-withheld | reader | written | 1200 | 160x52 | 0/8320 (0.00%) | - | catalog_run: command: $.key: the help modal, the window reader, history, vertical motion and selection keys are not drawn by the catalog vocabulary so far |
| effects | surface-field/interference-tide | SurfaceField | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | surface-field/interference-tide | SurfaceField | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | surface-field/interference-tide | SurfaceField | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | surface-field/interference-tide | SurfaceField | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | surface-field/opal-fronts | SurfaceField | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | surface-field/opal-fronts | SurfaceField | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | surface-field/opal-fronts | SurfaceField | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | surface-field/opal-fronts | SurfaceField | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | surface-field/satin-rings | SurfaceField | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | surface-field/satin-rings | SurfaceField | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | surface-field/satin-rings | SurfaceField | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | surface-field/satin-rings | SurfaceField | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | surface-field/silk-tide | SurfaceField | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | surface-field/silk-tide | SurfaceField | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | surface-field/silk-tide | SurfaceField | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | surface-field/silk-tide | SurfaceField | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/ash-type | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/ash-type | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/ash-type | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/ash-type | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/cipher-resolve | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/cipher-resolve | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/cipher-resolve | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/cipher-resolve | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/comet-stitch | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/comet-stitch | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/comet-stitch | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/comet-stitch | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/constellation-type | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/constellation-type | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/constellation-type | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/constellation-type | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/curtain-type | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/curtain-type | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/curtain-type | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/curtain-type | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/departure-board | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/departure-board | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/departure-board | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/departure-board | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/direct-ink | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/direct-ink | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/direct-ink | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/direct-ink | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/elastic-type | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/elastic-type | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/elastic-type | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/elastic-type | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/falling-ink | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/falling-ink | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/falling-ink | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/falling-ink | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/folded-type | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/folded-type | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/folded-type | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/folded-type | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/glyph-fall | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/glyph-fall | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/glyph-fall | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/glyph-fall | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/glyph-rain | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/glyph-rain | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/glyph-rain | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/glyph-rain | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/gravity-loom | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/gravity-loom | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/gravity-loom | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/gravity-loom | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/ink-dissolve | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/ink-dissolve | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/ink-dissolve | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/ink-dissolve | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/ink-tide | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/ink-tide | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/ink-tide | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/ink-tide | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/instant-ink | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/instant-ink | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/instant-ink | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/instant-ink | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/iris-type | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/iris-type | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/iris-type | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/iris-type | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/keystep | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/keystep | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/keystep | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/keystep | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/orbital-type | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/orbital-type | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/orbital-type | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/orbital-type | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/prism-stitch | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/prism-stitch | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/prism-stitch | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/prism-stitch | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/prism-weave | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/prism-weave | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/prism-weave | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/prism-weave | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/ribbon-left | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/ribbon-left | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/ribbon-left | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/ribbon-left | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/ribbon-right | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/ribbon-right | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/ribbon-right | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/ribbon-right | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/rising-ink | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/rising-ink | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/rising-ink | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/rising-ink | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/satellite-type | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/satellite-type | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/satellite-type | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/satellite-type | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/scanline-type | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/scanline-type | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/scanline-type | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/scanline-type | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/skyfall-type | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/skyfall-type | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/skyfall-type | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/skyfall-type | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/star-map-type | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/star-map-type | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/star-map-type | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/star-map-type | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/static-resolve | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/static-resolve | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/static-resolve | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/static-resolve | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/station-board | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/station-board | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/station-board | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/station-board | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/ticker-type | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/ticker-type | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/ticker-type | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/ticker-type | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/travelling-line | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/travelling-line | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/travelling-line | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/travelling-line | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/velvet-dissolve | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/velvet-dissolve | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/velvet-dissolve | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/velvet-dissolve | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/weft-left | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/weft-left | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/weft-left | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/weft-left | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/weft-right | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/weft-right | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/weft-right | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/weft-right | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/zipper-type | TextTransition | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/zipper-type | TextTransition | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/zipper-type | TextTransition | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | text/zipper-type | TextTransition | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/autumn-drift | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/autumn-drift | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/autumn-drift | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/autumn-drift | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/branchlight | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/branchlight | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/branchlight | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/branchlight | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/chrysanthemum | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/chrysanthemum | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/chrysanthemum | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/chrysanthemum | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/copper-cinders | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/copper-cinders | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/copper-cinders | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/copper-cinders | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/corona-flare | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/corona-flare | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/corona-flare | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/corona-flare | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/crystalline-drift | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/crystalline-drift | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/crystalline-drift | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/crystalline-drift | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/ejecta-shell | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/ejecta-shell | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/ejecta-shell | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/ejecta-shell | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/forked-voltage | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/forked-voltage | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/forked-voltage | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/forked-voltage | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/fractured-sun | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/fractured-sun | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/fractured-sun | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/fractured-sun | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/hearth-spray | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/hearth-spray | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/hearth-spray | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/hearth-spray | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/lantern-motes | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/lantern-motes | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/lantern-motes | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/lantern-motes | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/leaf-ribbon | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/leaf-ribbon | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/leaf-ribbon | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/leaf-ribbon | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/livewire | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/livewire | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/livewire | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/livewire | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/pearl-bloom | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/pearl-bloom | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/pearl-bloom | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/pearl-bloom | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/pearl-flurry | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/pearl-flurry | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/pearl-flurry | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/pearl-flurry | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/pinfire | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/pinfire | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/pinfire | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/pinfire | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/pressure-shell | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/pressure-shell | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/pressure-shell | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/pressure-shell | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/rain-threads | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/rain-threads | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/rain-threads | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/rain-threads | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/silver-squall | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/silver-squall | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/silver-squall | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/silver-squall | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/slantfall | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/slantfall | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/slantfall | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/slantfall | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/snow-dust | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/snow-dust | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/snow-dust | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/snow-dust | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/snowfall-volume | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/snowfall-volume | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/snowfall-volume | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/snowfall-volume | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/snowglobe | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/snowglobe | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/snowglobe | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/snowglobe | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/solar-cinders | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/solar-cinders | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/solar-cinders | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/solar-cinders | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/starburst | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/starburst | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/starburst | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/starburst | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/storm-volume | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/storm-volume | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/storm-volume | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/storm-volume | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/thermal-cinders | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/thermal-cinders | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/thermal-cinders | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/thermal-cinders | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/wire-rain | ParticleEmitter | 300 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/wire-rain | ParticleEmitter | 900 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/wire-rain | ParticleEmitter | 1600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | weather/wire-rain | ParticleEmitter | 2600 | 100x40 | 4000/4000 (100.00%) | - |  |
| effects | window-transition/accordion-fold | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/accordion-fold | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/accordion-fold | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/accordion-fold | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/center-aperture | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/center-aperture | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/center-aperture | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/center-aperture | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/center-bloom | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/center-bloom | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/center-bloom | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/center-bloom | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/circle-bloom | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/circle-bloom | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/circle-bloom | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/circle-bloom | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/circular-iris | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/circular-iris | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/circular-iris | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/circular-iris | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/concertina | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/concertina | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/concertina | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/concertina | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/elastic-pop | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/elastic-pop | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/elastic-pop | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/elastic-pop | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/fragment-scatter | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/fragment-scatter | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/fragment-scatter | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/fragment-scatter | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/glass-dissolve | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/glass-dissolve | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/glass-dissolve | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/glass-dissolve | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/gravity-well | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/gravity-well | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/gravity-well | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/gravity-well | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/lamp-genie | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/lamp-genie | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/lamp-genie | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/lamp-genie | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/northeast-aperture | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/northeast-aperture | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/northeast-aperture | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/northeast-aperture | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/northeast-bloom | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/northeast-bloom | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/northeast-bloom | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/northeast-bloom | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/northwest-aperture | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/northwest-aperture | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/northwest-aperture | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/northwest-aperture | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/northwest-bloom | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/northwest-bloom | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/northwest-bloom | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/northwest-bloom | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/orbital-bloom | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/orbital-bloom | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/orbital-bloom | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/orbital-bloom | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/origami | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/origami | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/origami | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/origami | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/petal-bloom | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/petal-bloom | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/petal-bloom | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/petal-bloom | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/pocket-bottom | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/pocket-bottom | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/pocket-bottom | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/pocket-bottom | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/pocket-left | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/pocket-left | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/pocket-left | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/pocket-left | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/pocket-right | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/pocket-right | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/pocket-right | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/pocket-right | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/pocket-top | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/pocket-top | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/pocket-top | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/pocket-top | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/portal-fold | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/portal-fold | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/portal-fold | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/portal-fold | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/rail-bottom | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/rail-bottom | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/rail-bottom | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/rail-bottom | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/rail-left | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/rail-left | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/rail-left | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/rail-left | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/rail-right | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/rail-right | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/rail-right | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/rail-right | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/rail-top | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/rail-top | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/rail-top | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/rail-top | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/reel-down | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/reel-down | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/reel-down | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/reel-down | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/reel-up | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/reel-up | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/reel-up | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/reel-up | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/ribbon-genie | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/ribbon-genie | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/ribbon-genie | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/ribbon-genie | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/ribbon-unfurl | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/ribbon-unfurl | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/ribbon-unfurl | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/ribbon-unfurl | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/ribbon-unspool | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/ribbon-unspool | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/ribbon-unspool | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/ribbon-unspool | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/scroll-down | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/scroll-down | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/scroll-down | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/scroll-down | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/scroll-up | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/scroll-up | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/scroll-up | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/scroll-up | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/shard-burst | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/shard-burst | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/shard-burst | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/shard-burst | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/silk-dissolve | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/silk-dissolve | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/silk-dissolve | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/silk-dissolve | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/southeast-aperture | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/southeast-aperture | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/southeast-aperture | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/southeast-aperture | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/southeast-bloom | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/southeast-bloom | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/southeast-bloom | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/southeast-bloom | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/southwest-aperture | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/southwest-aperture | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/southwest-aperture | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/southwest-aperture | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/southwest-bloom | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/southwest-bloom | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/southwest-bloom | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/southwest-bloom | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/spring-pop | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/spring-pop | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/spring-pop | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/spring-pop | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/venetian | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/venetian | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/venetian | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/venetian | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/vortex-fold | WindowTransition | 300 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/vortex-fold | WindowTransition | 900 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/vortex-fold | WindowTransition | 1600 | 136x44 | 5984/5984 (100.00%) | - |  |
| effects | window-transition/vortex-fold | WindowTransition | 2600 | 136x44 | 5984/5984 (100.00%) | - |  |
| projects | flight-deck | advanced | 2000 | 120x40 | 0/4800 (0.00%) | match | catalog_run: command: $: old op reset not supported by the catalog vocabulary |
| projects | flight-deck | default | 800 | 120x40 | 0/4800 (0.00%) | match | catalog_run: command: $: old op reset not supported by the catalog vocabulary |
| projects | signal-desk | advanced | 1850 | 120x40 | 0/4800 (0.00%) | match | catalog_run: command: $: old op reset not supported by the catalog vocabulary |
| projects | signal-desk | default | 650 | 120x40 | 0/4800 (0.00%) | match | catalog_run: command: $: old op reset not supported by the catalog vocabulary |
| projects | tidal-console | advanced | 2100 | 120x40 | 0/4800 (0.00%) | match | catalog_run: command: $: old op reset not supported by the catalog vocabulary |
| projects | tidal-console | default | 900 | 120x40 | 0/4800 (0.00%) | match | catalog_run: command: $: old op reset not supported by the catalog vocabulary |
| screen-variations | art-layers | replay | 0 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | art-layers | replay | 600 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | art-layers | replay | 1400 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | indicator-in-area | replay | 0 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | indicator-in-area | replay | 600 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | indicator-in-area | replay | 1400 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | prompt-editing | replay | 0 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | prompt-editing | replay | 600 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | prompt-editing | replay | 1400 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | prompt-fields | replay | 0 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | prompt-fields | replay | 600 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | prompt-fields | replay | 1400 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | prompt-grow | replay | 0 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | prompt-grow | replay | 600 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | prompt-grow | replay | 1400 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | prompt-inactive | replay | 0 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | prompt-inactive | replay | 600 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | prompt-inactive | replay | 1400 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | resize-after | replay | 0 | 70x30 | 2100/2100 (100.00%) | - |  |
| screen-variations | resize-after | replay | 600 | 70x30 | 2100/2100 (100.00%) | - |  |
| screen-variations | resize-after | replay | 1400 | 70x30 | 2100/2100 (100.00%) | - |  |
| screen-variations | status-lifecycle | replay | 0 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | status-lifecycle | replay | 600 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | status-lifecycle | replay | 1400 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | status-recipe-solid | replay | 0 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | status-recipe-solid | replay | 600 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | status-recipe-solid | replay | 1400 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | text-canonical-material | replay | 0 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | text-canonical-material | replay | 600 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | text-canonical-material | replay | 1400 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | text-glyph-fall-source | replay | 0 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | text-glyph-fall-source | replay | 600 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | text-glyph-fall-source | replay | 1400 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | text-source-gradient | replay | 0 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | text-source-gradient | replay | 600 | 100x32 | 3200/3200 (100.00%) | - |  |
| screen-variations | text-source-gradient | replay | 1400 | 100x32 | 3200/3200 (100.00%) | - |  |
| simulation | atlas-float | replay | 0 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | atlas-float | replay | 250 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | atlas-float | replay | 500 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | atlas-float | replay | 750 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | atlas-float | replay | 1000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | atlas-float | replay | 1200 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | atlas-float | replay | 2000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | atlas-float | replay | 3000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | atlas-float | replay | 4000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | atlas-surface | replay | 0 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | atlas-surface | replay | 250 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | atlas-surface | replay | 500 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | atlas-surface | replay | 750 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | atlas-surface | replay | 1000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | atlas-surface | replay | 1200 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | atlas-surface | replay | 2000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | atlas-surface | replay | 3000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | atlas-surface | replay | 4000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | channel | replay | 0 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | channel | replay | 250 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | channel | replay | 500 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | channel | replay | 750 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | channel | replay | 1000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | channel | replay | 1200 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | channel | replay | 2000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | channel | replay | 3000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | channel | replay | 4000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | ellipsoid | replay | 0 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | ellipsoid | replay | 250 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | ellipsoid | replay | 500 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | ellipsoid | replay | 750 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | ellipsoid | replay | 1000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | ellipsoid | replay | 1200 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | ellipsoid | replay | 2000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | ellipsoid | replay | 3000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | ellipsoid | replay | 4000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | endings | replay | 0 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | endings | replay | 250 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | endings | replay | 500 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | endings | replay | 750 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | endings | replay | 1000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | endings | replay | 1200 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | endings | replay | 2000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | endings | replay | 3000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | endings | replay | 4000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | floor | replay | 0 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | floor | replay | 250 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | floor | replay | 500 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | floor | replay | 750 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | floor | replay | 1000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | floor | replay | 1200 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | floor | replay | 2000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | floor | replay | 3000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | floor | replay | 4000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | flow | replay | 0 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | flow | replay | 250 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | flow | replay | 500 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | flow | replay | 750 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | flow | replay | 1000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | flow | replay | 1200 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | flow | replay | 2000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | flow | replay | 3000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | flow | replay | 4000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | foam | replay | 0 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | foam | replay | 250 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | foam | replay | 500 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | foam | replay | 750 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | foam | replay | 1000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | foam | replay | 1200 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | foam | replay | 2000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | foam | replay | 3000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | foam | replay | 4000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | full | replay | 0 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | full | replay | 250 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | full | replay | 500 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | full | replay | 750 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | full | replay | 1000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | full | replay | 1200 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | full | replay | 2000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | full | replay | 3000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | full | replay | 4000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | geometry | replay | 0 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | geometry | replay | 250 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | geometry | replay | 500 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | geometry | replay | 750 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | geometry | replay | 1000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | geometry | replay | 1200 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | geometry | replay | 2000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | geometry | replay | 3000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | geometry | replay | 4000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | late | replay | 0 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | late | replay | 250 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | late | replay | 500 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | late | replay | 750 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | late | replay | 1000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | late | replay | 1200 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | late | replay | 2000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | late | replay | 3000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | late | replay | 4000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | late-world | replay | 0 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | late-world | replay | 250 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | late-world | replay | 500 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | late-world | replay | 750 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | late-world | replay | 1000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | late-world | replay | 1200 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | late-world | replay | 2000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | late-world | replay | 3000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | late-world | replay | 4000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | rate | replay | 0 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | rate | replay | 250 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | rate | replay | 500 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | rate | replay | 750 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | rate | replay | 1000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | rate | replay | 1200 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | rate | replay | 2000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | rate | replay | 3000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | rate | replay | 4000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | relift | replay | 0 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | relift | replay | 250 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | relift | replay | 500 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | relift | replay | 750 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | relift | replay | 1000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | relift | replay | 1200 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | relift | replay | 2000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | relift | replay | 3000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | relift | replay | 4000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | retention | replay | 0 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | retention | replay | 250 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | retention | replay | 500 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | retention | replay | 750 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | retention | replay | 1000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | retention | replay | 1200 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | retention | replay | 2000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | retention | replay | 3000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | retention | replay | 4000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | thickness | replay | 0 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | thickness | replay | 250 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | thickness | replay | 500 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | thickness | replay | 750 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | thickness | replay | 1000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | thickness | replay | 1200 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | thickness | replay | 2000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | thickness | replay | 3000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | thickness | replay | 4000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | updates | replay | 0 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | updates | replay | 250 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | updates | replay | 500 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | updates | replay | 750 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | updates | replay | 1000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | updates | replay | 1200 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | updates | replay | 2000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | updates | replay | 3000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | updates | replay | 4000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | waterfall | replay | 0 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | waterfall | replay | 250 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | waterfall | replay | 500 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | waterfall | replay | 750 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | waterfall | replay | 1000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | waterfall | replay | 1200 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | waterfall | replay | 2000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | waterfall | replay | 3000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | waterfall | replay | 4000 | 160x52 | 8320/8320 (100.00%) | - |  |
| simulation | weather-arc | replay | 0 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-arc | replay | 250 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-arc | replay | 500 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-arc | replay | 750 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-arc | replay | 1000 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-arc | replay | 1200 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-arc | replay | 2000 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-arc | replay | 3000 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-arc | replay | 4000 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-burst | replay | 0 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-burst | replay | 250 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-burst | replay | 500 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-burst | replay | 750 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-burst | replay | 1000 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-burst | replay | 1200 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-burst | replay | 2000 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-burst | replay | 3000 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-burst | replay | 4000 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-material | replay | 0 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-material | replay | 250 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-material | replay | 500 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-material | replay | 750 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-material | replay | 1000 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-material | replay | 1200 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-material | replay | 2000 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-material | replay | 3000 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-material | replay | 4000 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-pressure-shell | replay | 0 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-pressure-shell | replay | 250 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-pressure-shell | replay | 500 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-pressure-shell | replay | 750 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-pressure-shell | replay | 1000 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-pressure-shell | replay | 1200 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-pressure-shell | replay | 2000 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-pressure-shell | replay | 3000 | 80x30 | 2400/2400 (100.00%) | - |  |
| simulation | weather-pressure-shell | replay | 4000 | 80x30 | 2400/2400 (100.00%) | - |  |
| widget-variations | bars-reveal | replay | 0 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | bars-reveal | replay | 420 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | bars-reveal | replay | 1300 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | bordered-scatter | replay | 0 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | bordered-scatter | replay | 420 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | bordered-scatter | replay | 1300 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | charts-over-stars | replay | 0 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | charts-over-stars | replay | 420 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | charts-over-stars | replay | 1300 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | cursor-over-stars | replay | 0 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | cursor-over-stars | replay | 420 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | cursor-over-stars | replay | 1300 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | digits-five | replay | 0 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | digits-five | replay | 420 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | digits-five | replay | 1300 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | donut-inner | replay | 0 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | donut-inner | replay | 420 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | donut-inner | replay | 1300 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | line-six | replay | 0 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | line-six | replay | 420 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | line-six | replay | 1300 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | materials-over-stars | replay | 0 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | materials-over-stars | replay | 420 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | materials-over-stars | replay | 1300 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | pie-turned | replay | 0 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | pie-turned | replay | 420 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | pie-turned | replay | 1300 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | progress-range | replay | 0 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | progress-range | replay | 420 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | progress-range | replay | 1300 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | pulse-disabled | replay | 0 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | pulse-disabled | replay | 420 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | pulse-disabled | replay | 1300 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | rule-mode | replay | 0 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | rule-mode | replay | 420 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | rule-mode | replay | 1300 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | rule-over-stars | replay | 0 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | rule-over-stars | replay | 420 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | rule-over-stars | replay | 1300 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | scrollbar-half | replay | 0 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | scrollbar-half | replay | 420 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | scrollbar-half | replay | 1300 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | scrollbar-over-stars | replay | 0 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | scrollbar-over-stars | replay | 420 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | scrollbar-over-stars | replay | 1300 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | text-over-stars | replay | 0 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | text-over-stars | replay | 420 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | text-over-stars | replay | 1300 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | update-kind | replay | 0 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | update-kind | replay | 420 | 72x22 | 1584/1584 (100.00%) | - |  |
| widget-variations | update-kind | replay | 1300 | 72x22 | 1584/1584 (100.00%) | - |  |
| window-variations | application-checker-cell | replay | 300 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | application-checker-cell | replay | 1450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | application-checker-cell | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | application-plasma-braille | replay | 300 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | application-plasma-braille | replay | 1450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | application-plasma-braille | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | application-vortex-vertical | replay | 300 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | application-vortex-vertical | replay | 1450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | application-vortex-vertical | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-close-restore | replay | 1300 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-close-restore | replay | 1750 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-close-restore | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-cloud | replay | 1300 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-cloud | replay | 1750 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-cloud | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-custom | replay | 1300 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-custom | replay | 1750 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-custom | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-ellipse | replay | 1300 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-ellipse | replay | 1750 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-ellipse | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-fade | replay | 1450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-fade | replay | 2000 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-fade | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-maximize | replay | 1450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-maximize | replay | 2000 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-maximize | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-minimize-restore | replay | 1300 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-minimize-restore | replay | 1750 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-minimize-restore | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-petal | replay | 1300 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-petal | replay | 1750 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-petal | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-polygon | replay | 1300 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-polygon | replay | 1750 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-polygon | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-roll | replay | 1400 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-roll | replay | 2000 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-roll | replay | 3400 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-windows | replay | 1300 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-windows | replay | 1750 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | atelier-windows | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-capsule | replay | 1300 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-capsule | replay | 1750 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-capsule | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-circular-iris-maximize | replay | 1450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-circular-iris-maximize | replay | 2000 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-circular-iris-maximize | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-circular-iris-minimize-restore | replay | 1300 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-circular-iris-minimize-restore | replay | 1750 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-circular-iris-minimize-restore | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-circular-iris-roll | replay | 1400 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-circular-iris-roll | replay | 2000 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-circular-iris-roll | replay | 3400 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-diamond | replay | 1300 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-diamond | replay | 1750 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-diamond | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-ellipse | replay | 1300 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-ellipse | replay | 1750 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-ellipse | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-hexagon | replay | 1300 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-hexagon | replay | 1750 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-hexagon | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-lamp-genie-maximize | replay | 1450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-lamp-genie-maximize | replay | 2000 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-lamp-genie-maximize | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-lamp-genie-minimize-restore | replay | 1300 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-lamp-genie-minimize-restore | replay | 1750 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-lamp-genie-minimize-restore | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-lamp-genie-roll | replay | 1400 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-lamp-genie-roll | replay | 2000 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-lamp-genie-roll | replay | 3400 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-later-camera-resize | replay | 600 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-later-camera-resize | replay | 900 | 110x38 | 4180/4180 (100.00%) | - |  |
| window-variations | content-later-camera-resize | replay | 1450 | 110x38 | 4180/4180 (100.00%) | - |  |
| window-variations | content-petal | replay | 1300 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-petal | replay | 1750 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-petal | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-rounded | replay | 1300 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-rounded | replay | 1750 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-rounded | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-shard-burst-maximize | replay | 1450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-shard-burst-maximize | replay | 2000 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-shard-burst-maximize | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-shard-burst-minimize-restore | replay | 1300 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-shard-burst-minimize-restore | replay | 1750 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-shard-burst-minimize-restore | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-shard-burst-roll | replay | 1400 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-shard-burst-roll | replay | 2000 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-shard-burst-roll | replay | 3400 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-sine-maximize | replay | 1450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-sine-maximize | replay | 2000 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-sine-maximize | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-squircle | replay | 1300 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-squircle | replay | 1750 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-squircle | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-ticket | replay | 1300 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-ticket | replay | 1750 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-ticket | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-wave | replay | 1300 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-wave | replay | 1750 | 120x40 | 4800/4800 (100.00%) | - |  |
| window-variations | content-wave | replay | 3450 | 120x40 | 4800/4800 (100.00%) | - |  |
| world-variations | arc-defaults | replay | 100 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | arc-defaults | replay | 450 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | arc-defaults | replay | 1200 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | arc-defaults | replay | 2600 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | arc-moved-camera | replay | 100 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | arc-moved-camera | replay | 450 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | arc-moved-camera | replay | 1200 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | arc-moved-camera | replay | 2600 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | arc-removed | replay | 100 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | arc-removed | replay | 450 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | arc-removed | replay | 1200 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | arc-removed | replay | 2600 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | arc-repeat-seeded | replay | 100 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | arc-repeat-seeded | replay | 450 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | arc-repeat-seeded | replay | 1200 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | arc-repeat-seeded | replay | 2600 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | arc-straight-slow | replay | 100 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | arc-straight-slow | replay | 450 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | arc-straight-slow | replay | 1200 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | arc-straight-slow | replay | 2600 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | camera-near-far | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | camera-near-far | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | camera-ortho-arc | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | camera-ortho-arc | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | camera-ortho-floor | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | camera-ortho-floor | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | camera-ortho-off | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | camera-ortho-off | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | camera-ortho-wide | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | camera-ortho-wide | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | camera-roll-back | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | camera-roll-back | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | canvas-contours | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | canvas-contours | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-atlas-pair | replay | 100 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-atlas-pair | replay | 450 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-atlas-pair | replay | 1200 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-atlas-pair | replay | 2600 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-controls | replay | 100 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-controls | replay | 450 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-controls | replay | 1200 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-controls | replay | 2600 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-defaults | replay | 100 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-defaults | replay | 450 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-defaults | replay | 1200 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-defaults | replay | 2600 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-drift-surface | replay | 100 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-drift-surface | replay | 450 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-drift-surface | replay | 1200 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-drift-surface | replay | 2600 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-optics-opal | replay | 100 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-optics-opal | replay | 450 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-optics-opal | replay | 1200 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-optics-opal | replay | 2600 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-optics-satin | replay | 100 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-optics-satin | replay | 450 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-optics-satin | replay | 1200 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-optics-satin | replay | 2600 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-optics-silk | replay | 100 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-optics-silk | replay | 450 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-optics-silk | replay | 1200 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-optics-silk | replay | 2600 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-optics-tide | replay | 100 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-optics-tide | replay | 450 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-optics-tide | replay | 1200 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-optics-tide | replay | 2600 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-paint-drift | replay | 100 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-paint-drift | replay | 450 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-paint-drift | replay | 1200 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-paint-drift | replay | 2600 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-paint-moved | replay | 100 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-paint-moved | replay | 450 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-paint-moved | replay | 1200 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-paint-moved | replay | 2600 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-paint-opal | replay | 100 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-paint-opal | replay | 450 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-paint-opal | replay | 1200 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-paint-opal | replay | 2600 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-paint-satin | replay | 100 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-paint-satin | replay | 450 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-paint-satin | replay | 1200 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-paint-satin | replay | 2600 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-paint-tide | replay | 100 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-paint-tide | replay | 450 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-paint-tide | replay | 1200 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-paint-tide | replay | 2600 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-removed | replay | 100 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-removed | replay | 450 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-removed | replay | 1200 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-removed | replay | 2600 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-rings | replay | 100 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-rings | replay | 450 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-rings | replay | 1200 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | field-rings | replay | 2600 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | flight-banked-sky | replay | 100 | 160x52 | 8320/8320 (100.00%) | - |  |
| world-variations | flight-banked-sky | replay | 450 | 160x52 | 8320/8320 (100.00%) | - |  |
| world-variations | flight-banked-sky | replay | 1200 | 160x52 | 8320/8320 (100.00%) | - |  |
| world-variations | flight-banked-sky | replay | 2600 | 160x52 | 8320/8320 (100.00%) | - |  |
| world-variations | flight-climb-sky | replay | 100 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | flight-climb-sky | replay | 450 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | flight-climb-sky | replay | 1200 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | flight-climb-sky | replay | 2600 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | flight-cruise-sky | replay | 100 | 160x52 | 8320/8320 (100.00%) | - |  |
| world-variations | flight-cruise-sky | replay | 450 | 160x52 | 8320/8320 (100.00%) | - |  |
| world-variations | flight-cruise-sky | replay | 1200 | 160x52 | 8320/8320 (100.00%) | - |  |
| world-variations | flight-cruise-sky | replay | 2600 | 160x52 | 8320/8320 (100.00%) | - |  |
| world-variations | flight-cruise-stars | replay | 100 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | flight-cruise-stars | replay | 450 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | flight-cruise-stars | replay | 1200 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | flight-cruise-stars | replay | 2600 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | floor-braille | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | floor-braille | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | floor-camera | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | floor-camera | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | floor-canvas | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | floor-canvas | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | floor-cell | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | floor-cell | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | floor-default | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | floor-default | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | floor-half | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | floor-half | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | floor-height | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | floor-height | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | floor-hidden-again | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | floor-hidden-again | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | floor-hybrid | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | floor-hybrid | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | original-floor-braille | replay | 100 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | original-floor-braille | replay | 450 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | original-floor-braille | replay | 1200 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | original-floor-braille | replay | 2600 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | original-floor-half | replay | 100 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | original-floor-half | replay | 450 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | original-floor-half | replay | 1200 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | original-floor-half | replay | 2600 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | original-floor-wrapped | replay | 100 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | original-floor-wrapped | replay | 450 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | original-floor-wrapped | replay | 1200 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | original-floor-wrapped | replay | 2600 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | original-still-sky | replay | 100 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | original-still-sky | replay | 450 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | original-still-sky | replay | 1200 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | original-still-sky | replay | 2600 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | sampling-braille | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | sampling-braille | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | sampling-cell | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | sampling-cell | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | sampling-half | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | sampling-half | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | stars-far | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | stars-far | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | stars-near | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | stars-near | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | style-caustic | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | style-caustic | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | style-contours | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | style-contours | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | style-floor | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | style-floor | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | style-linear | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | style-linear | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | style-plasma | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | style-plasma | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | style-solid | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | style-solid | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | style-wave | replay | 0 | 96x30 | 2880/2880 (100.00%) | - |  |
| world-variations | style-wave | replay | 700 | 96x30 | 2880/2880 (100.00%) | - |  |
<!-- parity:end -->

## Coverage

`tools/parity/catalog_coverage.py` (writes `build-parity/catalog-coverage.json`).

<!-- coverage:begin -->
75 of 157 ops accepted (51 with every field); 778 of 1686 fields supported, 53 more accepted only at the value the example art draws. 405 of 405 unsupported top-level fields probed are rejected with an error naming them.

| Op | Route | Fields accepted | Drives |
|---|---|---|---|
| `accessibility` | unsupported | 0/2 | - |
| `ack-intent` | scene | 1/1 | Retire a delivered event. |
| `ack-status` | catalog | 1/1 | the old message table |
| `aggregate-reemit` | unsupported | 0/3 | - |
| `area` | catalog | 17/17 | status-area (nt_status_area_mount) at the resolved place and clip; box offsets |
| `atelier-style` | catalog | 0/21 | the weather identity's style, as its study authors it |
| `batch` | scene | 1/1 | Run commands with one deferred value tick. |
| `bind` | scene | 1/5 | Bind a value to an element field, or unbind. |
| `brake` | unsupported | 0/0 | - |
| `burst-style` | unsupported | 0/7 | - |
| `camera` | catalog | 15/15 | the world's camera: catalog-environment, catalog-floor, weather draws (perspective or orthographic) |
| `camera-action` | unsupported | 0/10 | - |
| `camera-controls` | unsupported | 0/34 | - |
| `camera-input` | unsupported | 0/2 | - |
| `cancel` | unsupported | 0/3 | - |
| `cancel-schedule` | scene | 1/1 | Cancel a pending command. |
| `cell-art` | catalog | 8/8 | art (nt_cell_art_from_words), sdk.cell-art (nt_cell_art_mount: nearest mix over the flattened cell), box offsets |
| `character-region` | unsupported | 0/12 | - |
| `character-rule` | unsupported | 0/36 | - |
| `clear` | unsupported | 0/1 | - |
| `clear-deposits` | unsupported | 0/1 | - |
| `clear-instance` | unsupported | 0/1 | - |
| `clear-surface` | unsupported | 0/2 | - |
| `clear-surface-foam` | unsupported | 0/1 | - |
| `corona-style` | catalog | 0/6 | the weather identity's style, as its study authors it |
| `define` | scene | 4/8 | Create a typed value. |
| `dismiss` | catalog | 1/1 | status-area messages (nt_status_dismiss) |
| `dock-page` | unsupported | 0/1 | - |
| `draft` | catalog | 3/3 | sdk.prompt draft; field (silk-tide at each drafted glyph) |
| `edge` | unsupported | 0/3 | - |
| `electrical-arc` | catalog | 13/14 | layer-view draw catalog-electrical (weather-catalog electrical_arc_draw) |
| `emit-intent` | scene | 3/3 | Deliver a host event to event rules, then run one value tick. |
| `emitter` | catalog | 42/59 | in a simulation: simulation-view emitters (float-weather painters); otherwise: layer-view draws and paints: weather-samples, weather-paint (weather-catalog identity formulas) |
| `emitter-colliders` | unsupported | 0/4 | - |
| `emitter-style` | unsupported | 0/6 | - |
| `environment` | catalog | 14/16 | panel fill; layer-view raster sampling; weather-environment (solid background, default starfield) |
| `export-surface-fluid` | unsupported | 0/1 | - |
| `field` | catalog | 22/23 | layer-view draw catalog-field (weather-catalog surface_field_blend: band, rings, source optics) and paint catalog-field-paint (surface_field_paint: the source painters) |
| `flight` | catalog | 23/23 | the world's camera as an NtFlightPlan (nt_flight_pose) sampled at the frame time; the source sky's trail |
| `float-body` | catalog | 11/11 | simulation-view bodies (spheres) |
| `float-hull` | unsupported | 0/7 | - |
| `floor` | catalog | 16/16 | in a simulation: simulation-view floor; otherwise: see world.c |
| `flow` | catalog | 3/6 | simulation-view flows: stages and rate history |
| `flow-rate` | catalog | 2/2 | simulation-view flow rate history |
| `flow-sink` | catalog | 5/5 | simulation-view sinks |
| `flow-spray` | catalog | 4/4 | simulation-view emitter sprayFlow, sprayFraction, particleVolume, sprayUs |
| `flow-surface` | catalog | 4/4 | simulation-view surface flow, flowStage, referenceFlux |
| `flow-thickness` | catalog | 5/5 | simulation-view thickness |
| `flow-thickness-settings` | catalog | 3/3 | simulation-view thickness changes |
| `forces` | unsupported | 0/6 | - |
| `gather` | unsupported | 0/1 | - |
| `indicator` | catalog | 8/8 | wait (nt_wait_mount: sequence, mixed ink) at the area-relative cell |
| `input` | catalog | 1/1 | the old document; sdk.prompt draft; field (silk-tide at each typed glyph) |
| `inspector-scroll` | unsupported | 0/1 | - |
| `key` | catalog | 6/6 | the old document's editing keys (insert, Enter, Backspace, Delete, Left, Right, Home, End, Ctrl-A/E, Escape); sdk.prompt draft |
| `kinetic-style` | catalog | 0/22 | the weather identity's style, as its study authors it |
| `layout` | unsupported | 0/26 | - |
| `look` | unsupported | 0/3 | - |
| `material` | catalog | 29/62 | catalog.material-state; nt_paint_sample_index_rgba (channel paint, NT_MATH_TABLE) for text and widgets; opaque static simulation inks |
| `material-thermal` | unsupported | 0/5 | - |
| `mesh` | catalog | 4/10 | simulation-view triangles and meshSampling |
| `mesh-style` | catalog | 4/4 | simulation-view triangle colors, alphas and meshSampling |
| `model-import` | catalog | 9/17 | simulation-view triangles |
| `model-view` | unsupported | 0/24 | - |
| `node` | unsupported | 0/17 | - |
| `notification-action` | unsupported | 0/2 | - |
| `observatory-overlay` | unsupported | 0/6 | - |
| `observatory-style` | catalog | 0/6 | the weather identity's style, as its study authors it |
| `paste` | catalog | 1/1 | the old document; sdk.prompt draft; field (silk-tide at each pasted glyph) |
| `path-travel` | unsupported | 0/9 | - |
| `pause` | catalog | 1/1 | the old clock (unpaused only) |
| `pointer` | unsupported | 0/6 | - |
| `prompt` | catalog | 8/26 | shell prompt (sdk.prompt): flow, insets, fill, rows; scene viewport rows |
| `prompt-appearance` | catalog | 15/15 | sdk.prompt caret (glyph shapes, blink, pulse and cycle ink) |
| `prompt-source` | unsupported | 0/65 | - |
| `purge-status` | catalog | 1/1 | the old message table |
| `remove-atelier-style` | unsupported | 0/1 | - |
| `remove-cell-art` | catalog | 1/1 | remove, remove-resource |
| `remove-character-region` | unsupported | 0/1 | - |
| `remove-character-rule` | unsupported | 0/1 | - |
| `remove-corona-style` | unsupported | 0/1 | - |
| `remove-electrical-arc` | catalog | 1/1 | remove of the arc's record |
| `remove-field` | catalog | 1/1 | remove of the field's element |
| `remove-float-body` | catalog | 1/1 | simulation-view bodies |
| `remove-float-hull` | unsupported | 0/1 | - |
| `remove-flow-surface` | catalog | 1/1 | simulation-view surface flow binding |
| `remove-flow-thickness` | catalog | 1/1 | simulation-view thickness |
| `remove-kinetic-style` | unsupported | 0/1 | - |
| `remove-material-thermal` | unsupported | 0/1 | - |
| `remove-model-view` | unsupported | 0/0 | - |
| `remove-observatory-style` | unsupported | 0/1 | - |
| `remove-path-travel` | unsupported | 0/1 | - |
| `remove-scene-art` | unsupported | 0/0 | - |
| `remove-source-stage-component` | unsupported | 0/1 | - |
| `remove-studio-style` | unsupported | 0/1 | - |
| `remove-style-rule` | scene | 1/1 | Remove a style rule. |
| `remove-surface-thermal-link` | unsupported | 0/1 | - |
| `remove-surface-water-link` | unsupported | 0/1 | - |
| `remove-thermal-style` | unsupported | 0/1 | - |
| `remove-trigger` | scene | 1/1 | Remove a rule. |
| `remove-value` | scene | 1/1 | Remove an unreferenced value. |
| `remove-window-application` | catalog | 0/0 | window-scene: the application is removed |
| `remove-window-content` | catalog | 1/1 | window-scene: the window loses its generated content |
| `remove-window-texture` | unsupported | 0/1 | - |
| `remove-world-style` | unsupported | 0/1 | - |
| `reset` | unsupported | 0/2 | - |
| `resize` | catalog | 2/2 | shell layout: box, layer-view, prompt, header sizes |
| `resume` | unsupported | 0/1 | - |
| `ribbon` | catalog | 13/13 | nt_ribbon_triangles (the original square root) into simulation-view triangles |
| `scene-art` | unsupported | 0/35 | - |
| `schedule` | scene | 3/3 | Run one command at a future time. |
| `select` | unsupported | 0/5 | - |
| `set` | scene | 53/53 | Write a value and run one value tick. |
| `source-modal` | unsupported | 0/14 | - |
| `source-stage` | unsupported | 0/69 | - |
| `source-stage-component` | unsupported | 0/29 | - |
| `state-register` | unsupported | 0/7 | - |
| `state-unregister` | unsupported | 0/1 | - |
| `state-update` | unsupported | 0/3 | - |
| `status` | catalog | 16/21 | status-area messages (nt_status_post); the old message table |
| `stop` | unsupported | 0/3 | - |
| `stop-surface-fluid` | unsupported | 0/1 | - |
| `studio-style` | catalog | 0/14 | the weather identity's style, as its study authors it |
| `style-rule` | scene | 61/96 | Override element fields while a guard holds, by selector and priority. |
| `surface` | catalog | 20/20 | simulation-view surfaces: response, darkening, heat tint, contact, deposit rules |
| `surface-fluid` | unsupported | 0/3 | - |
| `surface-fluid-angular` | unsupported | 0/5 | - |
| `surface-foam` | catalog | 7/7 | simulation-view surface foam |
| `surface-foam-transport` | catalog | 2/2 | simulation-view surface current |
| `surface-thermal` | unsupported | 0/6 | - |
| `surface-thermal-link` | unsupported | 0/4 | - |
| `surface-thermal-power` | unsupported | 0/2 | - |
| `surface-thermal-settings` | unsupported | 0/4 | - |
| `surface-thermal-transfer` | unsupported | 0/3 | - |
| `surface-water` | catalog | 3/3 | simulation-view surface water cells |
| `surface-water-add` | unsupported | 0/2 | - |
| `surface-water-link` | unsupported | 0/5 | - |
| `surface-water-reemit` | unsupported | 0/3 | - |
| `surface-water-settings` | unsupported | 0/3 | - |
| `surface-water-thermal` | unsupported | 0/2 | - |
| `surface-water-transfer` | unsupported | 0/4 | - |
| `surface-waves` | catalog | 2/2 | simulation-view surface waves |
| `text` | catalog | 29/29 | text-effect (nt_text_effect_view_mount); catalog-text: text-transitions formulas, old material ink |
| `thermal-style` | catalog | 0/4 | the weather identity's style, as its study authors it |
| `time` | unsupported | 0/2 | - |
| `trigger` | scene | 129/129 | Register a rule that writes a value or runs commands when its condition holds. |
| `waterfall` | catalog | 9/9 | simulation-view triangles (the falling sheet) and surface flow bindings |
| `weather-author` | unsupported | 0/63 | - |
| `wheel` | unsupported | 0/4 | - |
| `widget` | catalog | 25/28 | nt_label_mount nt_rule_mount nt_button_mount nt_item_mount nt_checkbox_mount nt_choice_mount nt_cursor_mount nt_scrollbar_mount nt_plot_mount nt_digits_mount nt_mix_frame_mount nt_paint_mix_fill; widget-sheet looks |
| `window` | catalog | 30/41 | box paint hook window-scene (window-catalog generated windows through the RC2 geometry and camera, dock, theatre toolbar) |
| `window-action` | catalog | 7/12 | window-scene: visibility, maximize and roll clocks of the old window actions |
| `window-application` | catalog | 17/70 | window-scene application: window-catalog backdrop field, Atelier stars and chrome over the chrome layer |
| `window-application-event` | unsupported | 0/5 | - |
| `window-content` | catalog | 30/30 | window-scene: generated texture (palette gradient, framed title, document, scope, footer) |
| `window-texture` | unsupported | 0/5 | - |
| `world-style` | catalog | 0/7 | the weather identity's style, as its study authors it |
<!-- coverage:end -->
