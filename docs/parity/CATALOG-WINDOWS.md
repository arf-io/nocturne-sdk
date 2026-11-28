# CATALOG-WINDOWS: windows, the Window Theatre application and the Spatial Atelier

The WINDOWS family of the catalog vocabulary (`catalog/vocabulary/glue/window.c`):
the old engine's window ops translated into scene elements drawn by the
window-catalog example's formulas through the window stream
(`examples/scene-json/streams/window.c`). Every score below is the whole
frame (header, prompt and status rows included), `compare.visible` only,
against the old native library running the same commands
(`tools/parity/catalog_parity.py`).

## How it draws

- **State.** An old window is more than its authored fields: commands and
  actions move its clocks, pose and selection at the time they run. Each
  window keeps that state as the old `Window`, `WindowContent` and
  `SourceAtelierWindow` records hold it, in an element
  `old.window-state-<id>` (op `catalog.window-state`); `old.windows` holds
  the selection and the application clock. Partial updates, rollback and
  snapshots cover them like any element.
- **One element draws every window.** After every window command, and after
  every shell sync (`catalog_on_shell`, so a later camera, resize,
  environment or prompt is followed), the vocabulary emits one box whose
  paint hook is `window-scene`: generated and Atelier windows far to near
  into one depth buffer, then the dock and the theatre toolbar, over what
  is beneath. With the Spatial Atelier application on, the element sits
  over the chrome layer and draws the application around the windows, as
  the old engine draws it over its own prompt and header.
- **The art stays in the example.** `content.c` and `atelier.c` take the
  screen, camera, poses, documents, palettes and tweens as data instead of
  their fixed test scene; the toolbar and dock draw onto a paint target;
  the new `application.c` draws the application's field, stars and chrome.
  The example's own parity is unchanged (every section of
  `window_parity.py`: 3,502 of 3,502 frames).

## Ops and fields

From `tools/parity/catalog_coverage.py` (fields accepted / fields of the op).
Before this work no op of the family was accepted.

| Op | Now | What draws it |
|---|---|---|
| `window` | 30/41 | geometry, pose, effect, durations, warp parameters, shape and polygon, source presentation (alpha, depth fade, chrome, controls, custom order and glyphs) |
| `window-content` | 30/30 | the generated texture and its palette, label, source index, text, waveform; the Atelier profile, chrome, tools, tool colors, fade floor |
| `remove-window-content` | 1/1 | |
| `window-action` | 7/12 | restore, minimize, close, maximize, roll-up, roll-down, rotate, fade; content and Atelier clocks; effect and duration |
| `window-application` | 17/70 | scene `atelier-windows`: palette window, backdrop style and sampling, gradient and axis motion, star density and glyphs, fps, novaRegularity 0 |
| `remove-window-application` | 0/0 | |

Not accepted, each failing with an error naming it: `window.material`,
`group`, `minColumns`, `maxColumns`, `padding`, `border`, `chromeSize`,
`meshColumns`, `meshRows`, `fadeStartRatio`, `fadeEndRatio` (the legacy
interface panel); the actions `move`, `summon`, `visit`, `read`, `scroll`,
`page-next`, `page-prev`, `background` and the `dx`, `dy`, `forward`,
`group`, `rows` fields; application scenes other than `atelier-windows`, a
change to a running application, and the application's warp, weather and
particle fields; `window-texture`, `remove-window-texture`,
`window-application-event`, `source-modal`, `gather`, `cancel`, `select`,
`node`, `edge`, `layout`, `inspector-scroll`, `model-import`, `model-view`,
`remove-model-view`, `mesh`, `mesh-style`. Two cases pass validation but
fail the frame on which they would show, naming nothing more than
`catalog_run: render:`: a window with no generated content once visible
(the legacy panel is not drawn), and an Atelier nova
(`novaRegularity` above 0, from 20 s on at the default).

## Whole-frame results

| Set | Frames exact |
|---|---|
| effects: 43 window transitions x 4 times (21 generated-content recipes with a source presentation and toolbar; 22 Spatial Atelier recipes) | 172 / 172 |
| window-variations (written: one generated window under minimize/restore, maximize and roll for three effects, all nine other shapes, a swept scope; two Atelier windows under all five actions, the windows and custom chromes with tool colors and glyphs, cloud, polygon, petal and ellipse; the application at plasma/braille, checker/cell and vortex/vertical with other densities, fps and drafts; a later camera move and resize) | 102 / 102 |
| atlas `window`, `modal`, `graph`, `model` | 0 / 8 (see below) |

## Differential validation

`tools/parity/catalog_validation.py` (cases from `window_cases()`): every
case sent to both engines, accept or reject compared.

| Op | Cases | Agree | Old rejects |
|---|---|---|---|
| `window` | 73 | 73 | 44 |
| `window-content` | 69 | 69 | 45 |
| `window-action` | 22 | 22 | 8 |
| `remove-window-content` | 4 | 4 | 2 |
| `window-application` | 25 | 25 | 15 |

The generated table required `window-action.id`; the old engine defaults it
to the selected window, so `generate.py` now lists it (`DEFAULTED_IDS`).

## Added to the SDK

- `<nocturne/panel_mesh.h>` `nt_paint_splat_panels`: splat panels from a
  paint hook or content provider, over what the node sees beneath, as
  `nt_paint_project_meshes` does for meshes. Test: `tests/consumer/panel_mesh.c`
  `splats_through_paint` (texels land over the panel's fill, the node owns
  the writes).

## Atlas entries: where each stops

| Entry | First rejection now | What it needs |
|---|---|---|
| `window` | `window.material` | the legacy interface panel (ui.c drawWindows: material color, readable fade, title, tools, body) and the glass meshes in the world raster (nrDrawWindowsGeometry); the example draws both for this recipe only (`atlas.c`) |
| `modal` | `source-modal`, then `source-stage-component` | the stage components (the stage-sheet example draws all 14 kinds) and the modal layer; `source-stage-component` belongs to no family yet |
| `graph` | `node` | `node`, `edge`, `layout` onto the stock graph scene; the edges are world geometry in the shell's raster (the example draws them with a sky fixed to this recipe), the cards UI over it |
| `model` | `model-view` | the scenic-art model projection (`scenic_art --model`), not a scene-json stream, and a host path for the recipe's model records in `catalog_run` |
