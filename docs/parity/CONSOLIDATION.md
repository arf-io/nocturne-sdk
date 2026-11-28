# Consolidation

One public mechanism per concept, every caller moved onto it, the duplicate
deleted, and not one rendered cell changed. Base: the integration branch
`parity/tui-sdk-validation` with every stream merged.

## The gate

Before the first change every example was built against a fresh install and
every `tools/parity/*_parity.py` run; the whole `build-parity/` tree (score
JSON and every SDK-side dump, 12,860 files) was frozen as the baseline. After
each step the tools whose examples changed were rerun, and at the end all of
them. The comparison is stricter than the scores: every file must be
byte-identical to the baseline (text_parity names its dumps by Python's
randomized `hash()`, so those 1,553 dumps are compared as a multiset of
contents per name), and a run must have rewritten every SDK-side file (only
the old engine's cached renders may predate it). Binaries the tools compile
are not compared.

| Tool | Baseline | After every step |
|---|---|---|
| widget_parity | 18/18 kinds exact | identical |
| plot_parity | 7,928/7,928 frames | identical |
| material_frame_parity | 14/14 frames | identical |
| text_parity | 576/576 frames | identical |
| prompt_parity | 687/699 frames, 272/272 vim states | identical |
| window_parity | every result 1.0 | identical |
| camera_parity | every sky ratio 1.0, pose errors within 5e-7 | identical |
| atlas_parity, scenic_parity | 8,320/8,320 on all eight states | identical |
| scenic_stars_parity | 20/20 frames | identical |
| model_parity | 2,560 exact through the source projection; 2,392 exact, 2,532 same glyph through the model view | identical |
| weather_parity | 266 study frames, 25 atlas rows equal | identical |
| sim_parity | every whole frame equal | identical |
| graph_parity | every ratio 1.0, 49 layout cases bit-equal | identical |
| stage_parity | 2,183 kind, 227 area, 212 scene frames; atlas rows equal | identical |
| assets_parity | as in ASSETS.md | identical |
| scene_parity, decl_parity | 406/406 conformance; widget scores identical to widget_parity; 16/16 stream scenes byte-identical | identical |

`ctest`: 92 tests at the start, 95 now (the three added below), all passing.

The second pass (items 2, 3 and 4) froze a new baseline the same way, from
`tools/parity/run_all.py` on the merged integration branch: 12,326 SDK-side
files byte-identical after each step and at the end, the 1,553 text dumps
matched by content, every tool's summary line unchanged. Every step changed
the library, so every step reran every tool. `ctest` has 97 tests (`mix`
and `scene_mix_choices` added; the cell layer and shade tests extended),
`tools/use_bundled_math.py --check` reports zero, and the web Gallery builds
and passes its 60 Node tests (one run of seven failed one test, unnamed in
the summary captured, and did not recur). Every example builds clean,
without warnings, under `-Wall -Wextra -Wpedantic`.

## 6. Name hygiene

- **Mechanism:** `public_headers_c` and `public_headers_cpp` compile every
  public header in one C99 and one C++11 translation unit with
  `-Wall -Wextra -Wpedantic -Werror`; `public_names` reads every header and
  fails when two headers declare one identifier (macro, function, typedef,
  tag or enum constant) or names equal up to case and underscores. The
  header list is globbed, in-tree and in the installed consumer project.
  The scanner agrees exactly with a clang AST inventory (2,340 names, 76
  headers); a planted duplicate typedef fails both tests. Clang accepts a
  repeated identical prototype silently, which is why `public_names` exists.
- **Renamed:** `NtSurfaceShade` (the record of `nt_surface_response_shade`,
  unrelated to `nt_surface_shade`) to `NtSurfaceResponseShade`; the layer
  raster's camera `NtLayerView` and `nt_layer_view_project` to `NtLayerCamera`
  and `nt_layer_camera_project` (`nt_layer_view_*` is the layer view
  component); `NtLayerCellView`, the argument of `NtLayerResolve`, to
  `NtLayerResolveCell` (it read as a view of cell_layer.h's `NtLayerCell`);
  `NT_GLYPH_TEXT`, `_EMOJI`, `_ISOLATED_MARK`, `_REPLACEMENT` to
  `NT_GLYPH_PRESENTATION_*` (against skin.h's `nt_glyph_text`).
- **`nt_cell_field_*`:** the paint_mix.h half is gone (item 3); the prefix is
  field.h's alone.
- **Kept as one family across two headers:** `nt_paint_project_meshes`,
  `nt_surface_project_meshes` (panel_mesh.h) beside `_panels`
  (panel_transform.h); `nt_scene_register_*` (scene, scene_graph,
  scene_spatial); `NT_INTENT_GRAPH_SELECTION` / `_SCENE_SELECTION`;
  `nt_tree_peek_intent` / `nt_tree_peek_event_intent`; `nt_event_emit` /
  `_fields`; `NtTextEffect*` / `nt_text_effect_view_*`; `NtPaintCell` (a
  hook's cell) beside the verb phrase `nt_paint_cell_art`.

## 7. Records that grew

- Every positional initializer of a public record in `src/`, `tests/` and
  `examples/` names its fields: 3,504 sites in 247 files, found with
  clang-query (an `InitListExpr` of a record declared in `include/nocturne`
  without a designator) and rewritten mechanically. `{0}` stays. Macro
  parameters that shared a field's name (`help`, `name`, `kind`, ...) gained
  a trailing underscore first so the designators survive expansion.
- Proof: every translation unit was compiled to an object before and after.
  All 277 SDK and example objects are byte-identical; the 58 test objects
  that differ have identical code (with symbolic relocations) and sections,
  and differ only in `CHECK` condition strings, which match once the
  designators are removed.
- **Scoped out:** the fixed tuples `NtVec3`, `NtPoint`, `NtCellPoint`,
  `NtCellSize`, `NtCellRect`, `NtRgba`, `NtByteView`, `NtByteSpan` (6,785
  sites), whose fields are positional by meaning and will not grow.
  `src/windows_host.c` and other non-macOS branches were not compiled here
  and keep about ten positional initializers.
- Every example builds with `-Wall -Wextra -Wpedantic` (three did not enable
  them) and links each library once, so the linker reports no duplicate.

## 1. One math source

- **Mechanism:** `NtMath` in `numeric.h`: a `source` (`NT_MATH_STOCK`,
  `NT_MATH_TABLE`, `NT_MATH_BUNDLED`), a `unit` (`NT_ANGLE_DEGREES`,
  `NT_ANGLE_RADIANS`) for the members' angles, and members `sine`, `cosine`,
  `arc_tangent`, `square_root`, `length` (a three-vector) with `user`. A
  non-NULL member replaces that function; the rest come from `source`; a
  component working in the other unit converts. `nt_math_sin`,
  `nt_math_cos`, `nt_math_valid`.
- **Removed:** `NtTrig`, `NtTrigSource`, `NT_TRIG_*`, `nt_trig_sin`,
  `nt_trig_cos`, `nt_trig_valid` (color.h); `NtCameraMath` (camera_rig.h);
  `NtGraphSpatialMath` (graph_spatial.h); `NtWaveTrig` (simulation.h); the
  bare `double (*)(double)` square roots of `NtSurfaceSweepOptions`,
  `NtRibbonOptions` and `nt_water_facets_sample_with`.
- **Moved:** colour conversion and eased paint tracks (`.trig` is now
  `.math`), camera rigs, flight and backdrops, graph layouts (`sin`, `cos`,
  `sqrt`, `hypot` are now `sine`, `cosine`, `square_root`, `length`), angular
  waves, surface and particle sweeps, water facets and ribbons; the scene
  layer's `trig`, `camera-math` and `graph-math` keep their JSON names.
  Examples: asset-lab, widget-sheet, mixed-materials, window-catalog,
  scene-json, graph-3d, camera-sky, weather-catalog, surface-flow-float.
- **Deviation from the brief:** there is no single libm-free stock.
  `NT_MATH_STOCK` is each component's own stock, kept verbatim, because one
  shared stock changes bits: the camera converts degrees as
  `x * PI / 180`, colour and graph as `x * (PI / 180)`, a different double
  for many angles; the graph's stock is the bundled fdlibm while camera,
  colour, track, wave, sweep, ribbon and facet stocks call the C library.
  `NT_MATH_BUNDLED` is the libm-free choice a caller can make.

## 3. Per-cell formulas (the mounted case only)

- `nt_cell_field_mount` / `_set` with `NtCellFieldOptions` and
  `NtCellFieldCell` (paint_mix.h) duplicated `nt_shade_view_mount` with
  `NtCellShade` (paint_view.h, shade.h) and are removed with the
  `cell-field` scene op. The prompt catalogue's nine formulas, the mixed
  materials backdrop and the paint_mix test write the same cells through
  `NtCellShade`.

## 2. One mix and flatten rule set (second pass)

- **Mechanism:** `<nocturne/mix.h>`. `NtMixRounding` is every channel mix
  in use: `NT_MIX_ROUND_STOCK` (the carrying record's own stock),
  `_ROUND_NEAREST` (`floor(c + (t - c) a + 1/2)`), `_ROUND_WEIGHTED`
  (`floor(c (1 - a) + t a + 1/2)`), `_TRUNCATE_PERMILLE`, `_LINEAR_LIGHT`,
  and the integer ratio rules `_RATIO_NEAREST` and `_RATIO_FLOOR`.
  `NtFlatten` is every glyph coverage in use: `NT_FLATTEN_STOCK`,
  `_COVERAGE` (full block, upper and lower halves, braille eighths),
  `_HALF_BLOCKS` (the four half blocks) and `_BACKGROUND`. `NtMixRules`
  carries both, a `scale` (coverage units per whole, for the ratio rules)
  and the two custom-rule callbacks: `classify` (`NtGlyphInkFn`, a custom
  flatten) and `mix` (`NtMixFn`, a custom mix). The pure functions are
  `nt_rgba_mix` and `nt_glyph_flatten`, with `nt_glyph_ink` and
  `nt_mix_rules_valid`.
- **Zero stays each record's stock**, as `NT_MATH_STOCK` does: paint mix,
  text, cell art, plot and the pure functions read STOCK as nearest and
  coverage; the cell layer as weighted and half blocks; a canvas depth
  rule's STOCK is the compositor.
- **Removed:** the private mixes and flattens of `paint_mix.c`,
  `cell_layer.c`, `text_paint.c` (the text effect's apparent color),
  `cell_art.c` and `canvas.c`; `nt_rgba_mix_rounded`, `nt_cell_mix`,
  `nt_cell_flatten`, `NtCellMix`, `NtCellFlatten`, `NtCellPaintRules`,
  `NtArtBase`, `NtArtMix`, `NtFragmentMix`. `NtMixRule` (material.h) is
  `NtMaterialMix`: it is a pair of mix options, not a rule.
- **Moved:** the paint mix and its layers, prompt and status areas, graph
  scene cards and plot grounds (`NtMixOptions.rules`), the cell layer and
  everything painting through it (backdrops, particle layers, the weather
  tiles), the text effect's FLATTEN ink (`NtTextEffect.mix`, new, zero is
  the former rule), cell art (`NtCellArtOptions.mix`), canvas fragments
  (`NtDepthRule.mix`), the scene layer (choice tables now map each JSON
  name to its constant; no JSON name changed). Examples: asset-lab,
  camera-sky, mixed-materials, prompt-catalog, scenic-art, stage-sheet,
  weather-catalog, widget-sheet, window-catalog (renames only).
- **Proof beyond the gate:** `mix` (ctest) keeps every former rule verbatim
  and checks the shared functions against it: about 72 million channel
  comparisons
  (every channel pair at 40 coverages, a lattice at 280 more, ratios
  at eleven scales) and 1.16 million flattens (all braille, every block
  element, ASCII, under each rule pair). A mutation (weighted computed as
  nearest) fails it, so the two rules are not one. `scene_mix_choices`
  renders mix-text under each rounding name and cell art under each base
  and mix name and checks every cell against the rule the name maps to
  (the gate's scenes use only the default names); swapping one table
  entry fails it. The backdrop's cell rules (`scene_spatial.c`) and the
  material and plot-ground mix options (`scene_assets.c`, the same
  rounding table) have no such test.
- **Collapsed:** the cell layer's DELTA, the text effect's mix and cell
  art's ENCODED are bit-identical to nearest (truncating a nonnegative
  value is its floor), so all three are `NT_MIX_ROUND_NEAREST`. The cell
  layer's half-block flatten mixed foreground toward background, the
  others background toward foreground; at one half both orders are exact
  for nearest and weighted, so `NtFlatten` has one direction.
- **Kept, deliberately:** `NtPaintHook.blend` and `NtSurfaceTap.blend`
  decide a whole cell (glyph, both colors, braille dots joined), which no
  channel rule can express; `NtDepthRule.blend` sees depths. `NtCellRule`
  (canvas.h) turns samples into a cell, the inverse of a flatten.
  `NtTextRounding` rounds positions. `NtSampleAverage` averages samples.
  The graph scene had no replaceable mix left (the graph stream removed
  `NtGraphSceneMix`); its cards use the paint mix.

## 3. Per-cell formulas (the rest)

- **Mechanism:** one callback, `NtCellShade`, with entry points for a frame
  (`nt_surface_shade`, `nt_paint_shade`, the shade view) and, new, for a
  cell layer (`nt_cell_layer_shade`). `NtShadeSample` gained `cell` (the
  cell in its target) and `rules` (the target's mix rules with its stock
  resolved). The cell field's three operations are `nt_shade_tint` and
  `nt_shade_glyph` (replace is writing `*out`), built on item 2's
  functions; its geometry is `nt_field_offset` with `NtFieldCenter`.
- **Removed:** `NtCellField`, `NtCellFieldSample`, `NtCellFieldPaint`,
  `nt_cell_field_paint` and `src/cell_field.c`. `field.h` no longer
  includes `cell_layer.h`.
- **Moved:** the weather catalogue's six cell-field formulas (satin and
  band in fields, corona, glow and kinetic's core as shade callbacks;
  studio's tile, which only replaced cells, now sets them directly), the
  cell layer and shade tests.

## 4. Fragment compositors

- **panel_mesh stays.** It cannot be cell-identical on `NtLayerRaster`;
  every rule differs. (a) Grid: one sample per cell at its center
  (`panel_mesh.c` barycentric at `x + .5`) against 2 by 4 samples. (b)
  Payload: a perspective-correct texel, the whole source cell with its
  glyph bytes (`NtMeshFragment.source`), against color, alpha and tag; the
  raster derives its glyph from sample masks and cannot carry text. (c)
  Composite: at write time by `nt_rgba_composite` (linear light, byte
  alpha), the shade seeing the destination so far, against back-to-front
  encoded-sRGB nearest at resolve. (d) Depth: one double per cell, hidden
  when beyond the stored depth by more than a tolerance, in draw order,
  against depth truncated to 1/1024 units, sorted per sample and merged
  within two units. (e) Coverage: barycentric weights down to -1e-4
  against centers inside or on an edge; (f) a cell center on the edge two
  triangles share is written by both, so it composites twice. Measured,
  one half-opaque white quad carrying a red `A` over one black cell, the
  same quad as raster fragments at alpha one half: off the shared
  diagonal panel_mesh writes `A` in `e18989` on `bcbcbc`, on it `A` in
  `f1a5a5` on `e1e1e1`; the layer raster resolves a space on `808080`.
- **Leftovers:** `backdrop.c` and `graph_spatial_view.c` already draw their
  fragments into an `NtLayerRaster`. `spatial_raster.c` keeps a per-sample
  `Layer` list for the translucent layers of `nt_spatial_rasterize`, the
  exact nearest-surface raster the brief keeps: it holds double depth, uv
  and primitive identity for picking and shading, and resolves through
  `nt_rgba_composite` with any blend mode, so it is not the layer raster's
  rule either.

## Not done

- **4b, deposit stores; 5, example-private copies and `examples/common/`:**
  owned by other streams in this pass. The stage sheet's blend callback
  still carries its own permille mix and half-block flatten (item 5).
- The parity documents of other streams (`docs/parity/*.md` but this one)
  still name the removed identifiers as they were when written.

## Public identifiers removed or renamed

For the bindings and the scene vocabulary. JSON op and field names are
unchanged except the removed `cell-field` op.

| Old | New |
|---|---|
| `NtSurfaceShade` | `NtSurfaceResponseShade` |
| `NtLayerView` | `NtLayerCamera` |
| `nt_layer_view_project` | `nt_layer_camera_project` |
| `NtLayerCellView` | `NtLayerResolveCell` |
| `NT_GLYPH_TEXT`, `NT_GLYPH_EMOJI`, `NT_GLYPH_ISOLATED_MARK`, `NT_GLYPH_REPLACEMENT` | `NT_GLYPH_PRESENTATION_TEXT`, `_EMOJI`, `_ISOLATED_MARK`, `_REPLACEMENT` |
| `nt_cell_field_mount`, `nt_cell_field_set`, `NtCellFieldOptions`, `NtCellFieldCell`; scene op `cell-field` | removed: `nt_shade_view_mount`, `nt_shade_view_set`, `NtShadeViewOptions`, `NtCellShade`; scene op `shade` |
| `NtTrig`, `NtCameraMath`, `NtGraphSpatialMath`, `NtWaveTrig` | `NtMath` |
| `NtTrigSource`; `NT_TRIG_STOCK`, `NT_TRIG_TABLE`, `NT_TRIG_BUNDLED` | `NtMathSource`; `NT_MATH_STOCK`, `NT_MATH_TABLE`, `NT_MATH_BUNDLED` |
| `NT_TRIG_CALLBACK` | removed: a non-NULL member is the callback |
| `nt_trig_sin`, `nt_trig_cos`, `nt_trig_valid` | `nt_math_sin`, `nt_math_cos`, `nt_math_valid` |
| (new) | `NtAngleUnit`, `NT_ANGLE_DEGREES`, `NT_ANGLE_RADIANS` |
| `NtRgbaConversion.trig`, `NtPaintTrack.trig` | `.math` |
| `NtGraphSpatialMath.sin`, `.cos`, `.sqrt`, `.hypot` | `NtMath.sine`, `.cosine`, `.square_root`, `.length` |
| `NtWaveTrig.sincos` | `NtMath.sine` and `.cosine` (`unit = NT_ANGLE_RADIANS`) |
| `NtSurfaceSweepOptions.trig`, `.square_root` | `NtSurfaceSweepOptions.math` |
| `NtRibbonOptions.square_root` | `NtRibbonOptions.math` |
| `nt_angular_wave_sample(..., const NtWaveTrig *trig, ...)` | `(..., const NtMath *math, ...)` |
| `nt_water_facets_sample_with(..., double (*square_root)(double), ...)` | `(..., const NtMath *math, ...)` |
| camera rig, flight and `NtBackdropView.math`: `const NtCameraMath *` | `const NtMath *` |

Second pass (items 2 and 3):

| Old | New |
|---|---|
| `nt_rgba_mix(from, to, alpha)` | `nt_rgba_mix(from, to, coverage, const NtMixRules *rules)`; NULL rules is the former call |
| `nt_rgba_mix_rounded(from, to, alpha, rounding)` | `nt_rgba_mix(from, to, alpha, &(NtMixRules){.rounding = rounding})` |
| `NtMixRounding`, `NtGlyphInk`, `NtGlyphInkFn`, `nt_glyph_ink` (paint_mix.h) | the same names in `mix.h` |
| `NT_MIX_ROUND_NEAREST` = 0, `NT_MIX_TRUNCATE_PERMILLE` = 1 | `NT_MIX_ROUND_NEAREST` = 1, `NT_MIX_TRUNCATE_PERMILLE` = 3; 0 is `NT_MIX_ROUND_STOCK` |
| (new) | `NT_MIX_ROUND_STOCK`, `NT_MIX_ROUND_WEIGHTED`, `NT_MIX_LINEAR_LIGHT`, `NT_MIX_RATIO_NEAREST`, `NT_MIX_RATIO_FLOOR`; `NtFlatten`, `NT_FLATTEN_STOCK`, `_COVERAGE`, `_HALF_BLOCKS`, `_BACKGROUND`; `NtMixRules`, `NtMixFn`, `nt_mix_rules_valid` |
| `nt_glyph_flatten(glyph, style, const NtMixOptions *)` | `nt_glyph_flatten(glyph, style, const NtMixRules *)` |
| `NtMixOptions.classify`, `.user`, `.rounding` | `NtMixOptions.rules.classify`, `.rules.user`, `.rules.rounding` |
| `NtCellMix`; `NT_CELL_MIX_WEIGHTED`, `NT_CELL_MIX_DELTA` | `NtMixRounding`; `NT_MIX_ROUND_WEIGHTED`, `NT_MIX_ROUND_NEAREST` |
| `NtCellFlatten`; `NT_CELL_FLATTEN_HALF_BLOCKS`, `_COVERAGE`, `_BACKGROUND` | `NtFlatten`; `NT_FLATTEN_HALF_BLOCKS`, `_COVERAGE`, `_BACKGROUND` |
| `NtCellPaintRules` (`.mix`, `.flatten`) | `NtMixRules` (`.rounding`, `.flatten`); also the type of `NtStarfield.paint`, `NtBackdropCells.paint`, `NtParticleLayerPaint.rules`, `NtCellCompositeOptions.rules` and the cell layer painters' `rules` |
| `nt_cell_mix(a, b, t, mix)` | `nt_rgba_mix(a, b, t, &rules)` (mixes alpha too; `nt_cell_mix` wrote 255) |
| `nt_cell_flatten(cell, rules)` | `nt_glyph_flatten(glyph, style, &rules)` with the layer's stock written out |
| `NtArtBase`, `NT_ART_BASE_FLATTEN`, `NT_ART_BASE_BACKGROUND`; `NtCellArtOptions.base` | `NtCellArtOptions.mix.flatten`: `NT_FLATTEN_COVERAGE` (or stock), `NT_FLATTEN_BACKGROUND` |
| `NtArtMix`, `NT_ART_MIX_ENCODED`, `NT_ART_MIX_LINEAR`; `NtCellArtOptions.mix` | `NtCellArtOptions.mix.rounding`: `NT_MIX_ROUND_NEAREST` (or stock), `NT_MIX_LINEAR_LIGHT` |
| `NtFragmentMix`, `NT_FRAGMENT_COMPOSITE`, `NT_FRAGMENT_SRGB`, `NT_FRAGMENT_SRGB_FLOOR` | `NtDepthRule.mix` is an `NtMixRounding`: `NT_MIX_ROUND_STOCK`, `NT_MIX_RATIO_NEAREST`, `NT_MIX_RATIO_FLOOR` |
| `NtMixRule` (material.h) | `NtMaterialMix` |
| (new) | `NtTextEffect.mix` |
| `NtCellField`, `NtCellFieldSample`, `NtCellFieldPaint`, `nt_cell_field_paint` | removed: `nt_cell_layer_shade` with `NtCellShade`; `nt_shade_tint`, `nt_shade_glyph` |
| `NtCellField.center_x`, `.center_y`, `.offset_x`, `.offset_y`, `.aspect_x`, `.aspect_y`, `.root`; `NtCellFieldSample.dx`, `.dy`, `.distance` | `NtFieldCenter.x`, `.y`, `.offset_x`, `.offset_y`, `.aspect_x`, `.aspect_y`, `.root`; `nt_field_offset` returning `NtFieldOffset.dx`, `.dy`, `.distance` |
| (new) | `NtShadeSample.cell`, `NtShadeSample.rules` |

Semantic changes in the second pass: `nt_paint_mix_fill` now rejects an
unknown rounding (it read one as nearest); the cell layer, cell art and
canvas fragments accept every rounding and flatten of `mix.h`; a not-a-number
coverage in `nt_shade_tint` and `nt_shade_glyph` is no coverage, where the
cell field's tint and glyph operations failed. JSON op and field names are
unchanged.

Bindings: `bindings/` was not edited and, searched, declares none of the
identifiers above; a binding that adds them must use the new values of
`NT_MIX_ROUND_NEAREST` and `NT_MIX_TRUNCATE_PERMILLE`.

Semantic change: under `NtTrig` a `CALLBACK` record missing a member was
invalid; under `NtMath` a missing member comes from the source. A record is
invalid only for an unknown source or unit.

Bindings: only `NT_GLYPH_TEXT`, `_EMOJI`, `_ISOLATED_MARK` and
`_REPLACEMENT` appear there (`bindings/go/text_layout.go`,
`bindings/go/raw_api.inc`, `bindings/typescript/native/raw_api.inc`); they
were not edited.

Likely conflicts with work in flight: the designated-initializer rewrite
touches 247 files across `src/`, `tests/` and `examples/`, and the `NtMath`
field and signature changes reach colour, camera, graph, simulation and
ribbon callers.
