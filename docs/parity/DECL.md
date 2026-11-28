# DECL: the declarative layer

A JSON command, value, expression, condition, trigger, style, resource and
schedule layer over the component SDK. Every stock component has an op. The
contract is in `docs/SCENE.md`.

## What was added to the SDK

| Header | Contents |
|---|---|
| `<nocturne/json.h>` | Strict, bounded reader: depth, token and byte limits; error offsets; unique keys after unescaping; strict UTF-8 and surrogates. Exact binary64 decimal conversion with the original's 800-digit sticky rounding and its 1e100 limit. Exact-expansion number writer. Comma-tracking writer. `nt_base64_decode` (meshes, fonts and art carried in documents). |
| `<nocturne/expression.h>` | `NtStore`, slot-stable typed values (number, boolean, string, json). The numeric formula and data expression languages, with all 15 numeric operators, 12 data operators, 15 units, paths, pointers, intent fields and intent paths. Schmitt condition trees. Payload pointers. Host extension leaves. |
| `<nocturne/scene.h>` | `NtScene`: create, destroy, tree, command, error, advance (whole or in chunks), time, render, dispatch, info, help, snapshot, restore, host node names. A table-driven op registry: element, command and resource ops; 18 field types (with `tuple` and `resource`); the required, list, dynamic, nullable and bounded flags. Named callbacks with per-use parameters and instances (`make`/`release`). A resource table with dependencies. `nt_scene_register_stock`: 60 ops (17 command, 34 element, 9 resource). |
| `<nocturne/scene_spatial.h>` (spatial library) | `nt_scene_register_spatial`: mesh and image resources; model view, 3D graph, backdrop (starfields, fields, camera poses, flight plans and rigs) and layer view elements. Public scene API only. |
| `<nocturne/scene_graph.h>` (graph library) | `nt_scene_register_graph`: the graph view op. |
| `<nocturne/paint_view.h>`, `<nocturne/layer_view.h>` | Mountable components for text effects, shades, panel meshes and the layered raster, so these have element ops. |
| Setters | `nt_button_configure`, `nt_item_configure`, `nt_checkbox_configure`, `nt_editor_view_configure`, `nt_window_workspace_set`, `nt_window_set_behavior`, `nt_panel_content_set`, `nt_modal_layer_set`; `nt_tree_set_mount_options`, `nt_tree_mount_options`, `nt_tree_hover`, `nt_tree_pressed`. |

Sources: `src/scene.c`, `src/scene_values.c`, `src/scene_stock.c`,
`src/scene_views.c`, `src/scene_assets.c`, `src/scene_fields.h`,
`src/scene_spatial.c` (spatial library), `src/scene_graph.c` (graph
library), `src/paint_view.c`, `src/layer_view.c`, plus the setters above.

Tests: `tests/consumer/json.c`, `expression.c`, `scene.c`, `scene_graph.c`,
`scene_layer.c` (setters, rollback of live state, tuples, resources, reset,
chunks, pointer states, editor snapshots, host intents, callback
instances) and `scene_vocabulary.c` (every public mount function has an op;
help lists every op and field).

Example: `examples/scene-json`, one runner source built five times
(`scene_json`, `_window`, `_sky`, `_weather`, `_float`), 36 widget
documents, 16 stream documents in `scenes/` and a resume demonstration.

Tools: `decl_parity.py`, `scene_parity.py`, `scene_documents.py` (writes the
stream documents), `decl_inventory.py`, `celldiff.py`.

## Results

### Stream scenes through JSON (`scene_parity.py --streams-only`)

Each document reproduces a stream's C example. Formulas are the example's
own source, compiled into the runner and registered by name
(`examples/scene-json/streams/*.c`); everything else is document data.
Cells compared field by field (glyph, fg, bg) over the whole frame.

| Scene | Example | Times | Differing cells |
|---|---|---|---|
| text transition | text-transitions `glyph-rain` | 300, 600, 1100 ms | 0, 0, 0 |
| model view of an OBJ | asset-lab knot | 0, 900, 1800 ms | 0, 0, 0 |
| prompt with typing effects | prompt-catalog | 0.3, 0.9, 1.5 s | 0, 0, 0 |
| status area | prompt-catalog status modes | 0.3, 0.9, 1.5 s | 0, 0, 0 |
| TheDraw text | asset-lab | 0, 500, 1000 ms | 0, 0, 0 |
| material on a label | material oklch-hue | 0.35, 1.25, 2.05 s | 0, 0, 0 |
| 3D graph, and its source layout | graph-3d | 0, 0.4, 1.2 s | 0, 0, 0 (each) |
| stage sheet | stage-sheet | 0, 700, 1500 ms | 0, 0, 0 |
| window transition with glass | window-catalog `lamp-genie` | 0.25, 0.5, 0.9 s | 0, 0, 0 |
| backdrop with stars | camera-sky | 0, 1000, 2500 ms | 0, 0, 0 |
| camera flight | camera-sky `banked` | 2, 6, 12 s | 0, 0, 0 |
| weather, analytic identity | weather-catalog `rain-threads` | 0.6, 1.2, 2.4 s | 0, 0, 0 |
| weather, stepped identity | weather-catalog `snowglobe` | 0.6, 1.2, 2.4 s | 0, 0, 0 |
| surface field | weather-catalog `silk-tide` | 0.6, 1.2, 2.4 s | 0, 0, 0 |
| float/surface simulation | surface-flow-float `float` | 0.5, 1.5, 3 s | 0, 0, 0 |

`stream scenes byte-identical: 16/16`, also with the SDK and runners built
with AddressSanitizer. The float scene also matches when drawn at 0.4, 1.1
and 2.0 s before the 3 s dump, so stepping in pieces equals one run.

**What is data and what is a formula, per scene.** Window: backdrop art,
texture frame, mesh grid, depth and dock layout are data; transition
placement and glass are the catalogue's formulas. Sky: layer grid,
sampling, lattice, tags, lens, pose and flight plan are data; field and star
formulas are camera-sky's. Weather: camera, emitter, seeds, stars,
background and chrome (prompt, labels, caret, header layout) are data;
identity formulas and the header painter are the catalogue's. **Float:**
the layer view, raster, chrome layout and time are data, but the scene's
composition (surfaces, waves, bodies, emitter) is built in C by the
example's `build_float`, and the provider steps the simulation. This row
proves the layer-view route, not a declarative simulation (see Not done).

### Widget atlas through the JSON route (`scene_parity.py`)

The 18 atlas widgets as documents (`examples/scene-json/widgets/`): 17 at
100% in both states; `rule` at 99.44% (one cell, one channel, one step,
from `nt_color_to_rgba` rounding, the same residual as the widget-sheet
example). `scores identical to widget_parity.py: True`, and every JSON
render is byte-identical to the widget-sheet dump.

### Expression, trigger and schedule conformance (`decl_parity.py`)

The same command sequences go to the original engine and to `NtScene`.
Compared: accepted steps, values, types, descriptors, trigger state, events
and pending schedules. 406 cases, 3992 steps, all matching, with and without
`--chunk` (results in `build-parity/decl-parity.json`).

| Group | Matching | Coverage |
|---|---|---|
| numeric | 47/47 | every operator: valid, wrong arity, out of range, typed operand |
| units | 226/226 | all 15×15 unit pairs, plus an unknown unit |
| leaves | 18/18 | literals, bounds, typed paths, pointers, intent leaves without an event |
| data | 30/30 | all 12 data operators, lazy `if`, deep equality, payload bounds |
| conditions | 30/30 | 7 comparisons × hysteresis; all/any/not; invalid trees |
| edges | 14/14 | rising/falling/change/level × debounce × cooldown |
| triggers | 16/16 | formulas, typed targets, guards, chains, reauthoring, capacity |
| events | 9/9 | intentValue, intent fields, intentPath, guards, ack, path rules, capacity |
| schedules | 6/6 | ordering, validation, past times, batch, failure at run time, in-use |
| chunks | 1/1 | an advance failing after 240 steps keeps the first chunk |
| batch | 4/4 | deferred tick, rollback, nesting, the 64-command limit |
| values | 5/5 | define kinds, set kinds, readonly, capacity, slot reuse |

**The harness discriminates.** By mutation: rounding with `>` instead of
`>=` failed 4 cases; hysteresis regardless of the leaf's state failed 6.
The `chunks` case run with the whole advance mismatches (`/z` is 7 in the
original, 0 in the SDK); with `advance_chunk_steps` 240 it matches.

### Killed and resumed, across processes

Process A runs `resume/part1.json` to 150 ms, snapshots and exits; B
restores, runs `part2.json` to 500 ms; C runs `full.json` straight. At the
snapshot: triggers mid-debounce, a queued schedule, undelivered events, a
clicked checkbox, an art resource with a cell-art consumer, and an editor
typed into through input and focused.

```
scene_json resume/part1.json --time 150 --snapshot snap.json
scene_json resume/part2.json --restore snap.json --time 500 --dump resumed.tsv --info resumed.json
scene_json resume/full.json --time 500 --dump straight.tsv --info straight.json
cmp resumed.tsv straight.tsv   -> frames identical
cmp resumed.json straight.json -> info identical
snapshot resources [{"id": "badge", "op": "art", ...}]
live.saved {"note": {"text": "xyzab", ...}} focus note
final values {'/level': 2, '/count': 3, '/clicks': 1, '/heard': 4, '/caption': 'scheduled'}
```

With `live.saved` deleted from the snapshot, the resumed frame differs in 5
cells (the editor shows its initial `ab`), so the saved state is what
carries the edit.

### Old command contract vs the field model (`decl_inventory.py`)

All 1,686 fields of the original's 157 ops: 1,685 map onto one field type.
The nine fixed-length tuple lists (`Vector3[]`, cell triples, polygon
pairs) are now `tuple` lists. One field remains JSON with a check: the
material gradient's rows of variable length.

## Reproduce

```sh
cmake -S . -B build && cmake --build build -j8 && ctest --test-dir build -j8
rm -rf install && cmake --install build --prefix "$PWD/install"
for e in scene-json:scene widget-sheet:widgets text-transitions:text window-catalog:window camera-sky:sky \
         weather-catalog:weather surface-flow-float:float graph-3d:graph3d stage-sheet:stage asset-lab:asset \
         model-view:model prompt-catalog:prompt; do
  cmake -S examples/${e%%:*} -B build-${e##*:} -DCMAKE_PREFIX_PATH="$PWD/install" && cmake --build build-${e##*:}; done
export NOCTURNE_TUI_SDK=/path/to/nocturne-tui-sdk
python3 tools/parity/scene_documents.py   # regenerate the stream documents
python3 tools/parity/scene_parity.py      # widget atlas and stream scenes through JSON
python3 tools/parity/decl_parity.py       # conformance (add --chunk for the original's advance)
python3 tools/parity/decl_inventory.py
```

## Deviations and decisions

- **Vocabulary.** The value layer keeps the original op names and JSON
  (define … remove-style-rule). Component and resource ops are the SDK's
  own, one per stock component, with fields mirroring its options record.
- **Advance.** `nt_scene_advance` is all-or-nothing by default.
  `NtSceneOptions.advance_chunk_steps` (240 for the original) commits each
  chunk, so a failure in a later chunk keeps the earlier ones.
- **Setters, not remounts.** Button, item, checkbox, workspace, editor and
  content update in place, keeping node, focus and pressed state; only a
  change of component kind (or of content shape) mounts again. With the
  setter path replaced by a remount, `scene_layer` fails. Unchanged
  property-backed fields keep their live value; a rolled-back realization
  restores the live state input made (without it the test fails).
- **Hover and pressed.** Style selectors take `hovered` and `pressed`: the
  element nearest above the tree's hover or press node. The original's
  differences: it clears hover on pointer cancel (the SDK keeps the last
  hover; it clears only the press); it matches only widgets, windows, graph
  nodes and the prompt (the SDK matches any element); under a modal it
  clears both (in the SDK the modal's own nodes are hit, so nothing under
  it is hovered — the same for elements below).
- **Host intents.** Intents from nodes the host mounted become events
  `/host/<name>/<what>` (`nt_scene_name_node`) or `/host/node/<what>` with
  payload `{slot, generation}`.
- **Resources.** A resource table: ids, kinds, dependencies, refcounted
  objects. Dependencies must exist before consumers; a resource in use
  cannot be removed (remove consumers first); replacing a resource
  re-realizes the elements using it in the same transaction, and a
  resource other resources depend on cannot be replaced (the original has
  no counterpart to compare with). Snapshots carry
  resource commands in creation order.
- **Reset** restores the full initial scene: model, resources, and a fresh
  tree (equal to a new scene, by test).
- **`focus` takes effect at the next render** (the element needs published
  geometry). The request belongs to the transaction: a failed transaction
  drops it (`scene_layer` focus case; it failed before the fix).
- **Help is large.** The full help document exceeds the stock JSON token
  limit; readers need larger limits (the tests use 4 Mi tokens).
- **Editor undo history** is not in snapshots; text and carets are.
- **Runner builds.** Example sources that define the same helper names
  (e.g. two `old_math.c`) cannot link into one program, so the runner is
  one source built per example family. Stream glue compiles an example's
  `main.c` with `#define main <name>_main` to reach its static formulas
  instead of copying them.
- **Edits to other streams' sources** (output verified unchanged by their
  own parity tools): text-transitions, prompt-catalog and graph-3d moved
  formulas into shared files (`transitions.c`, `looks.c`, `graph3d_art.c`);
  surface-flow-float's `draw.c` gained `draw_layers` (`sim_parity`: 72
  frames, 560,160 cells exact).

## Not done

- **Declarative simulation view.** `<nocturne/simulation.h>` has no
  mountable component, so there is no op holding surfaces, waves, bodies
  and emitters as data. The float scene composes them in C behind a
  provider. It needs a simulation view component (or an
  `nt_scene_register_simulation` op family) owned with the simulation
  stream. `scene_vocabulary` cannot catch this, as it checks mount
  functions only.
- **One float scene at a time.** The float provider inherits the example's
  static particle program, which points at the most recently prepared
  scene; two float elements, or a re-realization that rolls back, would
  leave one instance's emitter pointing at the other's scene.
- **Variable-length tuple rows** (the material gradient) are JSON with a
  check.
