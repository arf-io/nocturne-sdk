# Identifiers renamed or removed in ABI 2

ABI 2 renamed or removed the public identifiers below. An adapter built
for ABI 1 must be rebuilt against the ABI 2 headers; see the [C ABI](ABI.md).
JSON op and field names of the scene layer are unchanged, except that the
`cell-field` op was removed in favour of `shade`.

## Names, math sources and shade views

| ABI 1 | ABI 2 |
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

## Mixing, flattening and per-cell shading

| ABI 1 | ABI 2 |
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

Semantic changes: `nt_paint_mix_fill` now rejects an
unknown rounding (it read one as nearest); the cell layer, cell art and
canvas fragments accept every rounding and flatten of `mix.h`; a not-a-number
coverage in `nt_shade_tint` and `nt_shade_glyph` is no coverage, where the
cell field's tint and glyph operations failed. JSON op and field names are
unchanged.

A binding that declares these identifiers must use the ABI 2 values of
`NT_MIX_ROUND_NEAREST` and `NT_MIX_TRUNCATE_PERMILLE`.

Semantic change: under `NtTrig` a `CALLBACK` record missing a member was
invalid; under `NtMath` a missing member comes from the source. A record is
invalid only for an unknown source or unit.

