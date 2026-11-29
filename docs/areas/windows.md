# Windows

Windows are panels that float, dock, minimize and maximize inside a
workspace, with title-bar controls and modal layers above them. Their
transitions are drawn by projecting the window's cells: a flat affine
projection, a textured grid of quads, or a forward-mapped "splat" panel
for warps that fold the window over itself. Every transition formula and
blend is supplied by the caller. [`examples/window-catalog`](../../examples/window-catalog/main.c)
supplies 43 of them.

![Three window transitions from the window catalog, entering at 400 ms: lamp-genie, portal-fold and venetian](../gallery/areas/windows.png)

## Headers and functions

| Header | What it gives you |
|---|---|
| [`<nocturne/window.h>`](../../include/nocturne/window.h) | `nt_window_workspace_mount`, `nt_window_mount`, `nt_window_set`, `nt_window_animate`, `nt_window_focus`, `nt_window_set_behavior`, `nt_window_set_panel`; `nt_panel_content_mount` for a caller-authored content provider. A workspace holds up to 64 windows. |
| [`<nocturne/window_chrome.h>`](../../include/nocturne/window_chrome.h) | Title-bar controls: `nt_window_chrome_layout` and `nt_window_chrome_hit` for geometry, `nt_window_chrome_mount` for a leaf that paints them and emits `NT_INTENT_WINDOW_CHROME` |
| [`<nocturne/modal.h>`](../../include/nocturne/modal.h) | A modal stack: `nt_modal_stack_mount`, `nt_modal_push`, `nt_modal_dismiss`, `nt_modal_settle`. A layer captures pointers outside its content, keeps Tab inside it, and turns Escape into `NT_INTENT_MODAL_DISMISS`. Up to 8 layers. |
| [`<nocturne/panel_transform.h>`](../../include/nocturne/panel_transform.h) | Affine panel projection through a fixed viewport with a per-cell remap: `nt_surface_project_panels`, `nt_paint_project_panels`, `nt_panel_pose_at` |
| [`<nocturne/panel_mesh.h>`](../../include/nocturne/panel_mesh.h) | `nt_surface_project_meshes`: a grid of quads placed by a vertex callback, perspective-correct texture lookup, a shared depth buffer and a per-cell shade. `nt_surface_splat_panels`: each source cell placed by a callback, its background stretched to its diagonal neighbour so a fold does not tear. |
| [`<nocturne/shade.h>`](../../include/nocturne/shade.h) | `nt_surface_shade` and `nt_paint_shade` rewrite a region from what is drawn beneath it (glass, dims, scanlines); `nt_shade_subcells` paints a field at cell, half-block or braille resolution |

Contracts: [window workspace](../CONTRACTS.md#window-workspace-and-panel-content-providers),
[panel projection](../CONTRACTS.md#panel-projection-and-transitions),
[chrome, modal layers, meshes and shades](../CONTRACTS.md#window-chrome-modal-layers-panel-meshes-and-shades).

## Options

- **Placement.** `NtWindowPlacement` holds a floating rectangle, a mode
  (normal, minimized, maximized) and a dock side with its extent. The
  floating rectangle is kept across dock and mode changes.
- **Animation.** `nt_window_animate` tweens a window to a destination
  rectangle with any `NtEasing`.
- **Chrome.** Up to 8 controls, each with an action (close, minimize,
  maximize, background or custom), a glyph, a label, ink and an optional
  frame. Controls run from the left or right side; titles are framed,
  centred or placed in the middle.
- **Meshes.** The vertex callback places each grid point and can hide it.
  The shade callback decides each written cell and sees both the source
  cell and what is already drawn. Depth is optional and shared across calls.
- **Splats.** `max_extent` caps how far a background stretches; the shade
  sees the background and glyph passes separately.
- **Shades.** `NtCellShade` receives the cell beneath and writes the cell
  to draw. `nt_shade_tint` and `nt_shade_glyph` are ready-made operations.

[Panel transition recipes](../PANEL-RECIPES.md) list the 43 transition
formulas and show how a reveal is built from a pose and a remap.

## The example

`examples/window-catalog` draws transitions, Window Theatre backdrops,
title-bar chrome, a modal layer, a three-window screen and windows with
generated content.

```sh
cmake -S examples/window-catalog -B build-window -DCMAKE_PREFIX_PATH="$PWD/install"
cmake --build build-window
./build-window/window_catalog transition lamp-genie native enter 400000
./build-window/window_catalog transition portal-fold source exit 550000 posed --dump portal.tsv
./build-window/window_catalog background aurora 1200000 braille
./build-window/window_catalog chrome mac 60 20
./build-window/window_catalog modal 600000
./build-window/window_catalog content lamp-genie maximize 1500000
```

A transition draws one 30 × 14 window entering or leaving over one second
on an 80 × 30 screen. `native` and `source` are two geometry families with
different equations and mesh sizes; `posed` tilts the window in 3D under a
pitched camera. The transition names are listed in
[`transitions.c`](../../examples/window-catalog/transitions.c).

## Tests

| Test | What it checks |
|---|---|
| `window` ([`tests/consumer/window.c`](../../tests/consumer/window.c)) | Content providers' paint, update, events and disposal; bounds; pointer drag; animation endpoints; rounding and chrome |
| `window_chrome` ([`tests/consumer/window_chrome.c`](../../tests/consumer/window_chrome.c)) | Control layout from either side, hit testing, painting and the chrome intent |
| `modal` ([`tests/consumer/modal.c`](../../tests/consumer/modal.c)) | Pointer capture, scoped Tab, focus moved in on publish and restored on removal, nested layers, backdrop dims |
| `panel_transform` ([`tests/consumer/panel_transform.c`](../../tests/consumer/panel_transform.c)) | Affine and inverse mapping at cell boundaries, remaps, contribution thresholds, whole-glyph placement, transactions and the mounted component |
| `panel_mesh` ([`tests/consumer/panel_mesh.c`](../../tests/consumer/panel_mesh.c)) | Identity copy, perspective, depth and visibility, shading and atomic failure, splat placement and overrides, both surface and paint entry points |
| `shade` ([`tests/consumer/shade.c`](../../tests/consumer/shade.c)) | Region rewrites, wide glyphs, atomic failure, tints, panel backgrounds, fields and subcell painting |
| `window_terminal` ([`tests/consumer/window_terminal.py`](../../tests/consumer/window_terminal.py)) | A moving notification and a docked panel through the POSIX host in a real pseudo-terminal |
| [`tools/scenes/check_documents.py`](../../tools/scenes/check_documents.py) | `window-lamp-genie.json` renders the same cells as `window_catalog transition lamp-genie native enter` at 250, 500 and 900 ms |
