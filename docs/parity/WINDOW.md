# Window stream parity

Old engine: the nocturne-tui-sdk 1.0.0 native library. New: `examples/window-catalog`, built on the installed SDK and using only public headers. Every cell is compared as (glyph scalar, fg RGB, bg RGB). Two normalizations apply: the old engine paints empty cells as an upper half block whose fg equals its bg, and a space's foreground is invisible, so both count as a space over their background.

## Reproduce

```sh
cmake -S . -B build && cmake --build build -j8 && ctest --test-dir build -j8
rm -rf install && cmake --install build --prefix "$PWD/install"
cmake -S examples/window-catalog -B build-window -DCMAKE_PREFIX_PATH="$PWD/install" && cmake --build build-window
NOCTURNE_TUI_SDK=<old repo> python3 tools/parity/window_parity.py              # every section
NOCTURNE_TUI_SDK=<old repo> python3 tools/parity/window_parity.py atlas content  # or some
```

Scores are in `build-parity/window-parity.json`. Contact sheets (old left, SDK right) are in `docs/gallery/parity/`: `window-transitions.png`, `window-transition-frames.png`, `window-transitions-posed.png`, `window-styles.png`, `window-chrome.png`, `window-modal.png`, `window-atlas.png`, `window-content.png` and `window-atelier.png`.

## Summary

| Item | Frames compared | Cells scored per frame | Frames at 100% |
|---|---:|---:|---:|
| 43 window transitions x native/source geometry x enter/exit x 6 times | 1032 | 2400 | 1032 |
| The same 43, posed in 3D under a pitched camera, alone and overlapping a second window, x 2 families x enter/exit x 3 times | 1032 | 2400 | 1032 |
| 15 Window Theatre backdrops (6 times with half blocks; vertical, braille, cell at 1.2 s) | 135 | 3216 | 135 |
| Window Theatre toolbar: mac, windows, gnome, custom, sizes 5 to 15 by 3 to 6 | 8 | 3216 | 8 |
| Atlas `modal`, default and advanced | 2 | 4000 | 2 |
| Atlas `window`, default and advanced plus five entrance times | 7 | 8000 | 7 |
| Generated-content windows: 43 transitions (12 times), maximize, roll, read, ten shapes | 630 | 4800 | 630 |
| Atelier windows: 43 transitions (12 times), maximize, roll, fade, close, four chrome profiles, twelve shapes | 648 | 4800 | 648 |

In total 3494 of 3494 frames match the original on every scored cell.

## Transitions

One 30 x 14 window carries a 24 x 10 texture with varied glyphs, foregrounds, backgrounds and blank texels (`texture_cells()` in `tools/parity/old_windows.py`, mirrored by `paint_texture()` in the example). It sits 40 units from a 60 degree camera on an 80 x 30 screen and enters (from hidden) or leaves (from shown) over one second, with a dock tab beneath. The frames are at 100, 250, 400, 550, 700 and 850 ms. "Native" is the engine's own geometry (`sourceGeometry:false`, mesh 12 x 8). "Source" is the preserved RC2 geometry (`sourceGeometry:true`, mesh 8 x 12, or 6 x 4 for shard-burst).

| Identity | Algorithm / profile | Native enter | Native exit | Source enter | Source exit |
|---|---:|---:|---:|---:|---:|
| `glass-dissolve` | 0 / 0 | 6/6 | 6/6 | 6/6 | 6/6 |
| `elastic-pop` | 1 / 0 | 6/6 | 6/6 | 6/6 | 6/6 |
| `lamp-genie` | 2 / 0 | 6/6 | 6/6 | 6/6 | 6/6 |
| `scroll-up` | 3 / 0 | 6/6 | 6/6 | 6/6 | 6/6 |
| `scroll-down` | 4 / 0 | 6/6 | 6/6 | 6/6 | 6/6 |
| `rail-left` | 5 / 0 | 6/6 | 6/6 | 6/6 | 6/6 |
| `rail-right` | 6 / 0 | 6/6 | 6/6 | 6/6 | 6/6 |
| `rail-top` | 7 / 0 | 6/6 | 6/6 | 6/6 | 6/6 |
| `rail-bottom` | 8 / 0 | 6/6 | 6/6 | 6/6 | 6/6 |
| `center-aperture` | 9 / 0 | 6/6 | 6/6 | 6/6 | 6/6 |
| `northwest-aperture` | 10 / 0 | 6/6 | 6/6 | 6/6 | 6/6 |
| `northeast-aperture` | 11 / 0 | 6/6 | 6/6 | 6/6 | 6/6 |
| `southwest-aperture` | 12 / 0 | 6/6 | 6/6 | 6/6 | 6/6 |
| `southeast-aperture` | 13 / 0 | 6/6 | 6/6 | 6/6 | 6/6 |
| `circular-iris` | 14 / 0 | 6/6 | 6/6 | 6/6 | 6/6 |
| `shard-burst` | 15 / 0 | 6/6 | 6/6 | 6/6 | 6/6 |
| `concertina` | 16 / 0 | 6/6 | 6/6 | 6/6 | 6/6 |
| `portal-fold` | 17 / 0 | 6/6 | 6/6 | 6/6 | 6/6 |
| `orbital-bloom` | 18 / 0 | 6/6 | 6/6 | 6/6 | 6/6 |
| `venetian` | 19 / 0 | 6/6 | 6/6 | 6/6 | 6/6 |
| `ribbon-unfurl` | 20 / 0 | 6/6 | 6/6 | 6/6 | 6/6 |
| `silk-dissolve` | 0 / 1 | 6/6 | 6/6 | 6/6 | 6/6 |
| `center-bloom` | 9 / 1 | 6/6 | 6/6 | 6/6 | 6/6 |
| `northwest-bloom` | 10 / 1 | 6/6 | 6/6 | 6/6 | 6/6 |
| `northeast-bloom` | 11 / 1 | 6/6 | 6/6 | 6/6 | 6/6 |
| `southwest-bloom` | 12 / 1 | 6/6 | 6/6 | 6/6 | 6/6 |
| `southeast-bloom` | 13 / 1 | 6/6 | 6/6 | 6/6 | 6/6 |
| `circle-bloom` | 14 / 1 | 6/6 | 6/6 | 6/6 | 6/6 |
| `reel-up` | 3 / 1 | 6/6 | 6/6 | 6/6 | 6/6 |
| `reel-down` | 4 / 1 | 6/6 | 6/6 | 6/6 | 6/6 |
| `pocket-left` | 5 / 1 | 6/6 | 6/6 | 6/6 | 6/6 |
| `pocket-right` | 6 / 1 | 6/6 | 6/6 | 6/6 | 6/6 |
| `pocket-top` | 7 / 1 | 6/6 | 6/6 | 6/6 | 6/6 |
| `pocket-bottom` | 8 / 1 | 6/6 | 6/6 | 6/6 | 6/6 |
| `spring-pop` | 1 / 1 | 6/6 | 6/6 | 6/6 | 6/6 |
| `ribbon-genie` | 2 / 1 | 6/6 | 6/6 | 6/6 | 6/6 |
| `fragment-scatter` | 15 / 1 | 6/6 | 6/6 | 6/6 | 6/6 |
| `accordion-fold` | 16 / 1 | 6/6 | 6/6 | 6/6 | 6/6 |
| `origami` | 21 / 1 | 6/6 | 6/6 | 6/6 | 6/6 |
| `vortex-fold` | 22 / 1 | 6/6 | 6/6 | 6/6 | 6/6 |
| `ribbon-unspool` | 23 / 1 | 6/6 | 6/6 | 6/6 | 6/6 |
| `petal-bloom` | 24 / 1 | 6/6 | 6/6 | 6/6 | 6/6 |
| `gravity-well` | 25 / 1 | 6/6 | 6/6 | 6/6 | 6/6 |

### Posed in 3D

The camera is at (0, 12, 48), pitched -9 degrees. The window is at (6, 2, -4) with yaw 25, pitch -10 and roll 5. In the "pair" scene a second, still, textured window sits at (-6, 6, -14) with yaw -30, pitch 8 and roll -4, overlapping it from behind. Both draw far to near along the view into one shared `NtMeshDepth`, with two dock tabs. All 43 identities are measured in both families, entering and leaving, at 250, 550 and 850 ms in both scenes, and every frame matches.

## Backdrops

The Window Theatre application backdrop (`window-application`, `backgroundStyle`) on a 100 x 40 screen with the default palette and the palette window hidden. Fourteen styles are a stock panel whose `NtPanelOptions.background` is the example's subcell field shade (`nt_shade_subcells`), on tree time. Warp is rendered by `nt_backdrop_render`: the field as a paint layer, then 420 stars flying at 5 units/s with 65 ms braille trails as a starfield list layer. Scored cells exclude the application's own chrome rows: header, rule, theatre caption, selection line, rule, prompt and footer (rows 1, 3, 5, 29, 35, 36, 38), and the 28 x 3 dock tab at row 31. The toolbar rows are scored in the chrome section.

| Style | Half blocks, 6 times | Vertical | Braille | Cell |
|---|---:|---:|---:|---:|
| `linear` | 6/6 | 1/1 | 1/1 | 1/1 |
| `double-axis` | 6/6 | 1/1 | 1/1 | 1/1 |
| `wave` | 6/6 | 1/1 | 1/1 | 1/1 |
| `plasma` | 6/6 | 1/1 | 1/1 | 1/1 |
| `caustics` | 6/6 | 1/1 | 1/1 | 1/1 |
| `vortex` | 6/6 | 1/1 | 1/1 | 1/1 |
| `contours` | 6/6 | 1/1 | 1/1 | 1/1 |
| `aurora` | 6/6 | 1/1 | 1/1 | 1/1 |
| `woven` | 6/6 | 1/1 | 1/1 | 1/1 |
| `moire` | 6/6 | 1/1 | 1/1 | 1/1 |
| `tunnel` | 6/6 | 1/1 | 1/1 | 1/1 |
| `diamond` | 6/6 | 1/1 | 1/1 | 1/1 |
| `bilinear` | 6/6 | 1/1 | 1/1 | 1/1 |
| `checker` | 6/6 | 1/1 | 1/1 | 1/1 |
| `warp` | 6/6 | 1/1 | 1/1 | 1/1 |

## Chrome

The theatre toolbar of the selected window's source presentation: four controls in profile order. Each has a rounded frame in its action color, a 0x1e2938 face at 88%, and the text "glyph label". Controls come from `nt_window_chrome_mount`, laid over the backdrop with the original stage blend. The old stage painter draws `?` for glyphs outside its permitted set; the example's blend carries that rule. Narrow controls wrap their text by cluster (the 5-column gnome state).

| State | Cells | Exact |
|---|---:|---:|
| `mac` | 3216 | 100.00% |
| `windows` | 3216 | 100.00% |
| `gnome` | 3216 | 100.00% |
| `custom` | 3216 | 100.00% |
| `custom-left-close,background,maximize,minimize-✕,◆,↑,↓` | 3216 | 100.00% |
| `mac-15-6` | 3216 | 100.00% |
| `windows-12-4` | 3216 | 100.00% |
| `gnome-5-3` | 3216 | 100.00% |

## Modal

The atlas `modal` entry (recipe `source-modal-center`). The replay's cell hash matches `CAPTURES.json`. The example mounts an SDK modal stack and pushes one dismissible layer at the box rectangle. Its content composites a stock rounded panel (title inset 2, body label) and the selected action row with the original stage blend.

| State | Old hash matches atlas | Exact |
|---|---|---:|
| `modal-default` | True | 100.00% |
| `modal-advanced` | True | 100.00% |

## Atlas `window`

Recipe `windows` on 160 x 52. Three windows enter over 600 ms (ribbon-genie, orbital-bloom and petal-bloom) over the plasma environment with 250 stars, under a camera at (0, 12, 48) pitched -9 degrees. The SDK draws it as follows:
- **Sky, stars and glass.** One `NtLayerRaster` holds them all. `nt_backdrop_render` draws the plasma samples and the default starfield into it through `NtBackdropView.target`, with the starfield tagged as detail at priority 2 in braille. The glass meshes are `nt_layer_raster_triangle` faces at 28% and `nt_layer_raster_line` outlines at 80%, tagged as half-block fills through an `NtLayerCamera` of the scene camera. The raster's own resolve decides every cell.
- **Readable panels.** Each panel is a stock framed panel with title and body labels plus `nt_window_chrome` tools, laid over the scene with the original interface blend at the readable alpha.
- **Dock.** One translucent tab per window.

Scored outside the header and prompt rows (0 and 49), which are the workbench's chrome:

| State | Time | Old hash matches atlas | Cells | Exact |
|---|---:|---|---:|---:|
| `window-default` | 0 ms | True | 8000 | 100.00% |
| `window-150ms` | 150 ms |  | 8000 | 100.00% |
| `window-300ms` | 300 ms |  | 8000 | 100.00% |
| `window-450ms` | 450 ms |  | 8000 | 100.00% |
| `window-600ms` | 600 ms |  | 8000 | 100.00% |
| `window-advanced` | 1200 ms | True | 8000 | 100.00% |
| `window-3s` | 3000 ms |  | 8000 | 100.00% |

## Generated content

One 34 x 18 window with `window-content` (the label "pearl", the default palette) on a 120 x 40 screen under the RC2 camera at (0, 0, 62) with a 67 degree field of view. Its texture is laid together from stock components (a rounded box, an inset title label, the document, a canvas scope and the footer label) over the palette gradient, with the stage blend. The window is a panel mesh through the RC2 geometry and camera, clipped to rows 9 to 28.
- **Clock:** the content visibility clock runs smoothstep over 850 ms times the distance to travel.
- **Maximize:** tweens toward a camera-facing rectangle 34 units ahead.
- **Roll:** roll-up and roll-down run to 0.16 visibility and back with the scroll-up geometry.
- **Read:** the reader replaces the window with a full-screen panel.
- **Coverage:** every transition through minimize and restore at 1.0 to 1.75 s and 3.15 to 3.9 s, the scripts, and all ten shapes.
- **Scope:** the window's 128 waveform samples are example data drawn point to point with `nt_canvas_line`. A sine waveform (`-sine` cases) checks sloped segments against the original clipped Bresenham.

| Case | Frames | Exact |
|---|---:|---:|
| `glass-dissolve-minimize-restore-rectangle` | 12 | 12/12 |
| `elastic-pop-minimize-restore-rectangle` | 12 | 12/12 |
| `lamp-genie-minimize-restore-rectangle` | 12 | 12/12 |
| `scroll-up-minimize-restore-rectangle` | 12 | 12/12 |
| `scroll-down-minimize-restore-rectangle` | 12 | 12/12 |
| `rail-left-minimize-restore-rectangle` | 12 | 12/12 |
| `rail-right-minimize-restore-rectangle` | 12 | 12/12 |
| `rail-top-minimize-restore-rectangle` | 12 | 12/12 |
| `rail-bottom-minimize-restore-rectangle` | 12 | 12/12 |
| `center-aperture-minimize-restore-rectangle` | 12 | 12/12 |
| `northwest-aperture-minimize-restore-rectangle` | 12 | 12/12 |
| `northeast-aperture-minimize-restore-rectangle` | 12 | 12/12 |
| `southwest-aperture-minimize-restore-rectangle` | 12 | 12/12 |
| `southeast-aperture-minimize-restore-rectangle` | 12 | 12/12 |
| `circular-iris-minimize-restore-rectangle` | 12 | 12/12 |
| `shard-burst-minimize-restore-rectangle` | 12 | 12/12 |
| `concertina-minimize-restore-rectangle` | 12 | 12/12 |
| `portal-fold-minimize-restore-rectangle` | 12 | 12/12 |
| `orbital-bloom-minimize-restore-rectangle` | 12 | 12/12 |
| `venetian-minimize-restore-rectangle` | 12 | 12/12 |
| `ribbon-unfurl-minimize-restore-rectangle` | 12 | 12/12 |
| `silk-dissolve-minimize-restore-rectangle` | 12 | 12/12 |
| `center-bloom-minimize-restore-rectangle` | 12 | 12/12 |
| `northwest-bloom-minimize-restore-rectangle` | 12 | 12/12 |
| `northeast-bloom-minimize-restore-rectangle` | 12 | 12/12 |
| `southwest-bloom-minimize-restore-rectangle` | 12 | 12/12 |
| `southeast-bloom-minimize-restore-rectangle` | 12 | 12/12 |
| `circle-bloom-minimize-restore-rectangle` | 12 | 12/12 |
| `reel-up-minimize-restore-rectangle` | 12 | 12/12 |
| `reel-down-minimize-restore-rectangle` | 12 | 12/12 |
| `pocket-left-minimize-restore-rectangle` | 12 | 12/12 |
| `pocket-right-minimize-restore-rectangle` | 12 | 12/12 |
| `pocket-top-minimize-restore-rectangle` | 12 | 12/12 |
| `pocket-bottom-minimize-restore-rectangle` | 12 | 12/12 |
| `spring-pop-minimize-restore-rectangle` | 12 | 12/12 |
| `ribbon-genie-minimize-restore-rectangle` | 12 | 12/12 |
| `fragment-scatter-minimize-restore-rectangle` | 12 | 12/12 |
| `accordion-fold-minimize-restore-rectangle` | 12 | 12/12 |
| `origami-minimize-restore-rectangle` | 12 | 12/12 |
| `vortex-fold-minimize-restore-rectangle` | 12 | 12/12 |
| `ribbon-unspool-minimize-restore-rectangle` | 12 | 12/12 |
| `petal-bloom-minimize-restore-rectangle` | 12 | 12/12 |
| `gravity-well-minimize-restore-rectangle` | 12 | 12/12 |
| `lamp-genie-maximize-rectangle` | 12 | 12/12 |
| `glass-dissolve-roll-rectangle` | 12 | 12/12 |
| `glass-dissolve-read-rectangle` | 6 | 6/6 |
| `lamp-genie-minimize-restore-rounded` | 6 | 6/6 |
| `lamp-genie-minimize-restore-ellipse` | 6 | 6/6 |
| `lamp-genie-minimize-restore-hexagon` | 6 | 6/6 |
| `lamp-genie-minimize-restore-diamond` | 6 | 6/6 |
| `lamp-genie-minimize-restore-capsule` | 6 | 6/6 |
| `lamp-genie-minimize-restore-ticket` | 6 | 6/6 |
| `lamp-genie-minimize-restore-squircle` | 6 | 6/6 |
| `lamp-genie-minimize-restore-petal` | 6 | 6/6 |
| `lamp-genie-minimize-restore-wave` | 6 | 6/6 |
| `lamp-genie-minimize-restore-rectangle-sine` | 12 | 12/12 |
| `lamp-genie-maximize-rectangle-sine` | 12 | 12/12 |
| `lamp-genie-minimize-restore-ellipse-sine` | 6 | 6/6 |

## Atelier windows

Two windows with `window-content` `profile:"atelier"` on a 120 x 40 screen under the RC2 camera. Window 1 shows the live scope and footer; window 2 shows the table. Each texture comes from stock window chrome (the tool strip, middle-column glyphs, 22% faces), a title label, a rule recolored by a paint hook, a canvas scope and table labels, laid together with the Atelier painter. Each window is then drawn as an SDK splat panel through the Atelier warp, with backgrounds capped at 5 x 4 cells and rows 4 to 32. Visibility, maximize, fade and the rolled body run on their own tweens. Window 1 runs the script.

| Case | Frames | Exact |
|---|---:|---:|
| `glass-dissolve-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `elastic-pop-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `lamp-genie-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `scroll-up-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `scroll-down-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `rail-left-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `rail-right-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `rail-top-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `rail-bottom-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `center-aperture-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `northwest-aperture-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `northeast-aperture-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `southwest-aperture-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `southeast-aperture-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `circular-iris-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `shard-burst-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `concertina-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `portal-fold-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `orbital-bloom-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `venetian-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `ribbon-unfurl-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `silk-dissolve-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `center-bloom-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `northwest-bloom-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `northeast-bloom-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `southwest-bloom-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `southeast-bloom-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `circle-bloom-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `reel-up-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `reel-down-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `pocket-left-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `pocket-right-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `pocket-top-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `pocket-bottom-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `spring-pop-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `ribbon-genie-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `fragment-scatter-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `accordion-fold-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `origami-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `vortex-fold-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `ribbon-unspool-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `petal-bloom-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `gravity-well-minimize-restore-mac-rectangle` | 12 | 12/12 |
| `silk-dissolve-maximize-mac-rectangle` | 12 | 12/12 |
| `silk-dissolve-roll-mac-rectangle` | 12 | 12/12 |
| `silk-dissolve-fade-mac-rectangle` | 12 | 12/12 |
| `silk-dissolve-close-restore-mac-rectangle` | 12 | 12/12 |
| `ribbon-genie-minimize-restore-windows-rectangle` | 6 | 6/6 |
| `ribbon-genie-minimize-restore-gnome-rectangle` | 6 | 6/6 |
| `ribbon-genie-minimize-restore-custom-rectangle` | 6 | 6/6 |
| `petal-bloom-minimize-restore-mac-rounded` | 6 | 6/6 |
| `petal-bloom-minimize-restore-mac-ellipse` | 6 | 6/6 |
| `petal-bloom-minimize-restore-mac-hexagon` | 6 | 6/6 |
| `petal-bloom-minimize-restore-mac-diamond` | 6 | 6/6 |
| `petal-bloom-minimize-restore-mac-capsule` | 6 | 6/6 |
| `petal-bloom-minimize-restore-mac-ticket` | 6 | 6/6 |
| `petal-bloom-minimize-restore-mac-squircle` | 6 | 6/6 |
| `petal-bloom-minimize-restore-mac-petal` | 6 | 6/6 |
| `petal-bloom-minimize-restore-mac-wave` | 6 | 6/6 |
| `petal-bloom-minimize-restore-mac-cloud` | 6 | 6/6 |
| `petal-bloom-minimize-restore-mac-polygon` | 6 | 6/6 |

## Added to the SDK

- `<nocturne/panel_mesh.h>`:
  - `nt_surface_project_meshes` and `nt_paint_project_meshes`: textured quad grids placed by a vertex callback. They use perspective-correct texture coordinates, nearest source cells, a shared depth buffer with tolerance, and a per-cell shade seeing source and destination.
  - `nt_surface_splat_panels` (`NtPanelSplat`, `NtSplatPlace` with a neighbour flag, `NtSplatShade`, `max_extent`): forward-mapped panels whose backgrounds cover the gap to the diagonal neighbour and whose glyphs land on their own cell.
  - Arithmetic is separately rounded.
- `<nocturne/shade.h>`: `nt_surface_shade` and `nt_paint_shade` rewrite a region from what is drawn beneath it. `nt_shade_subcells` (`NtSubcellPaint`: cell, upper/lower, left/right and braille with a threshold callback) paints any field.
- `<nocturne/widgets.h>`:
  - `NtPanelOptions.background`: a shade drawn over the fill and beneath the frame.
  - `NtPanelOptions.title_inset`.
- `<nocturne/window_chrome.h>`: title-bar controls with shared layout and hit geometry, a mountable component, `NT_INTENT_WINDOW_CHROME`, and text placement `FRAMED`, `CENTERED` or `MIDDLE`.
- `<nocturne/modal.h>`: a modal stack. Each layer covers the stack, captures pointers, has a backdrop shade, and turns Escape into `NT_INTENT_MODAL_DISMISS`.
- **Modal-aware focus in the tree** (`component_input.c`, `component.c`). A node can be a focus scope with a focus to restore. The topmost eligible scope confines Tab traversal, and focus outside it moves to its first focusable descendant whenever input is pruned (every publish). Removing a scope, by `nt_modal_dismiss` or by plain `nt_tree_remove`, restores the focus saved at push. The restore is applied before the scope settles, and each move is notified (focus loss and gain, captured gestures cancelled). Modal layers are scopes, so `nt_modal_settle` is no longer needed after each dispatch; it stays as an immediate form.
- Consumer tests: `tests/consumer/panel_mesh.c` (meshes and splats), `shade.c`, `modal.c` (scoped Tab, automatic entry, restore on removal, nested layers), `window_chrome.c`.
- The atlas scene and the warp backdrop need no backdrop additions of this stream: the layer raster (`layer_raster.h`) and the backdrop's `target` cover owned fragments, priorities and projected triangles and lines.

The example keeps all the art. That covers the transition formulas in both families and the Atelier warp, the original arithmetic, the original texture, stage, interface and Atelier blends, palettes, backdrop fields, the stars and starfields, chrome profiles, content layouts, the window action models, and the scene data.

## Notes

- `examples/window-catalog/old_math.h` forwards to `<nocturne/numeric.h>` and `<nocturne/color.h>`:
  - the table sine and cosine, the series sine and cosine, Newton roots, the series power and the hash;
  - the two interface mixes, via `nt_cell_mix`;
  - OKLCh and OKLab, via `nt_color_to_rgba_with` with the table trig source, linear quantization and 16 chroma steps.
  The Atelier warp uses the bundled fdlibm `nt_sin`, `nt_cos` and `nt_atan2`.
- Still local, because `numeric.h` has no equal method:
  - the compensated sine of the RC2 window equations (`old_source_sin_precise`);
  - the texture path's 24-step Newton root and its 9- and 10-term series;
  - the old floor and random helpers;
  - `palette.c`'s fixed-point OKLCh converter (integer Q20 tables, unlike any SDK conversion).
- Stock labels write spaces as glyphs under `NT_WRAP_CLUSTER` and `NT_WRAP_WORD`, but drop them under `NT_WRAP_NONE`, leaving background-only cells. Where text lies over other ink, as when the Atelier footer crosses the scope, only the first behaves like the original painters, so the example uses cluster wrap. The difference is in text painting (another stream's area) and is reported, not changed here.
