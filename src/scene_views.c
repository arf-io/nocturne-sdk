/* Element and resource ops for the core library's paint views, cell art,
 * mixed layers, prompts, status areas, modal layers, window chrome and
 * particle views. As in scene_stock.c, each table mirrors its options
 * record; absent fields read as the record's zero value. Formulas are
 * named callbacks: a "formula" field names a provider that fills a
 * record's callbacks and their context, and data fields fill the rest. */
#include "scene_fields.h"

#include <nocturne/cell_art.h>
#include <nocturne/modal.h>
#include <nocturne/modal_edit.h>
#include <nocturne/notification.h>
#include <nocturne/outline_font.h>
#include <nocturne/paint_mix.h>
#include <nocturne/paint_view.h>
#include <nocturne/particle_effect.h>
#include <nocturne/prompt.h>
#include <nocturne/tdf.h>
#include <nocturne/window_chrome.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define EASINGS "linear ease-in ease-out ease-in-out smooth smoother sine step-start step-end cubic-in-out bounce-out"
#define AVERAGES "linear srgb srgb-floor oklab oklch hsl last"
#define SAMPLINGS "cell half-block braille hybrid"

typedef NtResult (*Provider)(void *instance, void *record);

/* Run the formula provider a CALLBACK argument names over a record. */
static NtResult provide(NtSceneContext *c, NtSceneArg arg, void *record)
{
    if (!nt_scene_present(arg)) return NT_RESULT_OK;
    const NtSceneCallback *cb;
    void *instance;
    NtResult r = nt_scene_context_instance(c, arg, &cb, &instance);
    if (r) return r;
    if (cb->kind != NT_SCENE_CALLBACK_FUNCTION) return nt_scene_context_fail(c, arg.field->name, "Not a formula provider");
    return ((Provider)cb->function)(instance, record) ? nt_scene_context_fail(c, arg.field->name, "Formula provider failed") :
                                                         NT_RESULT_OK;
}

/* A function callback and its instance, for records with one callback. */
static void (*function_of(NtSceneContext *c, NtSceneArg arg, void **user, NtResult *status))(void)
{
    const NtSceneCallback *cb;
    *user = NULL;
    if (*status || !nt_scene_present(arg)) return NULL;
    *status = nt_scene_context_instance(c, arg, &cb, user);
    if (*status) return NULL;
    if (cb->kind == NT_SCENE_CALLBACK_FUNCTION) return cb->function;
    *status = nt_scene_context_fail(c, arg.field->name, "Not a function callback");
    return NULL;
}

static NtCellPoint point_of(NtSceneArg o)
{
    return (NtCellPoint){(int32_t)nt_scene_integer(nt_scene_member(o, "x")), (int32_t)nt_scene_integer(nt_scene_member(o, "y"))};
}

static NtCellSize cells_of(NtSceneArg o)
{
    return (NtCellSize){(uint32_t)nt_scene_integer(nt_scene_member(o, "columns")), (uint32_t)nt_scene_integer(nt_scene_member(o, "rows"))};
}

static NtTint tint_of(NtSceneArg o)
{
    return (NtTint){.color = nt_scene_color(nt_scene_member(o, "color")), .alpha = nt_scene_number(nt_scene_member(o, "alpha"))};
}

static const NtSceneField point_fields[] = {
    FLD("x", NT_SCENE_INTEGER, B, -2147483647.0, 2147483647.0, NULL, NULL, NULL),
    FLD("y", NT_SCENE_INTEGER, B, -2147483647.0, 2147483647.0, NULL, NULL, NULL),
};
static const NtSceneField cell_rect_fields[] = {
    FLD("x", NT_SCENE_INTEGER, B, -2147483647.0, 2147483647.0, NULL, NULL, NULL),
    FLD("y", NT_SCENE_INTEGER, B, -2147483647.0, 2147483647.0, NULL, NULL, NULL),
    FLD("columns", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, NULL),
    FLD("rows", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, NULL),
};
static NtCellRect cell_rect_of(NtSceneArg o) { return (NtCellRect){point_of(o), cells_of(o)}; }

static const NtSceneField tint_fields[] = {
    FLD("color", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, NULL),
    FLD("alpha", NT_SCENE_NUMBER, B, -1e9, 1e9, NULL, NULL, "Coverage, clamped to 0..1 where it mixes."),
};
static const NtSceneField mix_fields[] = {
    FLD("ink", NT_SCENE_CHOICE, 0, 0, 0, "keep tinted all", NULL, "Which glyph ink beneath a fill takes the tint."),
    FLD("erase", NT_SCENE_CHOICE, 0, 0, 0, "none text all", NULL, NULL),
    CBK("classify", "glyph-ink", 0, "A registered glyph classifier; absent is the stock one."),
    FLD("rounding", NT_SCENE_CHOICE, 0, 0, 0, "nearest truncate-permille", NULL, NULL),
    OBJ("width", width_fields, "Measure glyphs under this policy; absent writes every glyph one column."),
};

static NtMixOptions mix_of(NtSceneContext *c, NtSceneArg o, NtResult *status)
{
    static const NtMixRounding roundings[] = {NT_MIX_ROUND_NEAREST, NT_MIX_TRUNCATE_PERMILLE};
    NtMixOptions m = {.ink = (NtMixInk)nt_scene_choice(nt_scene_member(o, "ink")), .erase = (NtMixErase)nt_scene_choice(nt_scene_member(o, "erase")),
                      .rules = {.rounding = roundings[nt_scene_choice(nt_scene_member(o, "rounding"))]}};
    if (nt_scene_present(nt_scene_member(o, "width"))) m.width = width_of(nt_scene_member(o, "width"));
    m.rules.classify = (NtGlyphInkFn)function_of(c, nt_scene_member(o, "classify"), &m.rules.user, status);
    return m;
}

/* ---- text effect ---- */

static const NtSceneField axis_fields[] = {
    FLD("min", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, NULL),
    FLD("max", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, NULL),
    FLD("bounded", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
};
static const NtSceneField text_layout_fields[] = {
    OBJ("width", width_fields, NULL),
    OBJ("columns", axis_fields, "Layout bounds across."), OBJ("rows", axis_fields, "Layout bounds down."),
    FLD("wrap", NT_SCENE_CHOICE, 0, 0, 0, "none word cluster", NULL, NULL),
    FLD("align", NT_SCENE_CHOICE, 0, 0, 0, "start center end", NULL, NULL),
    FLD("direction", NT_SCENE_CHOICE, 0, 0, 0, "auto ltr rtl", NULL, NULL),
    FLD("tabStop", NT_SCENE_INTEGER, B, 0, 256, NULL, NULL, "Zero selects 4."),
    FLD("ellipsis", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
};
static const NtSceneField span_fields[] = {
    FLD("begin", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, "Source byte range start."),
    FLD("end", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, NULL),
    FLD("foreground", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, NULL), FLD("background", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, NULL),
};
static const NtSceneField schedule_fields[] = {
    FLD("staggerUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
    FLD("jitterUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
    FLD("durationVariationUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
    FLD("batchSize", NT_SCENE_INTEGER, B, 0, 9007199254740991.0, NULL, NULL, NULL),
    FLD("seed", NT_SCENE_INTEGER, B, 0, 9007199254740991.0, NULL, NULL, NULL),
};
static const NtSceneField glyph_effect_fields[] = {
    FLD("kind", NT_SCENE_CHOICE, 0, 0, 0, "original scramble flipboard", NULL, NULL),
    {.name = "alphabet", .type = NT_SCENE_STRING, .flags = NT_SCENE_LIST, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = "Glyphs to cycle through.", .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 4096, .property = 0},
    FLD("intervalUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
    FLD("rotations", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, NULL),
};
static const NtSceneField trails_fields[] = {
    FLD("count", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, NULL),
    FLD("spacingUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
    FLD("decay", NT_SCENE_NUMBER, B, 0, 1, NULL, NULL, NULL),
    FLD("mode", NT_SCENE_CHOICE, 0, 0, 0, "history echo echo-rising", NULL, NULL),
};
/* The rules of FLATTEN ink; absent members are the effect's stock. */
static const NtSceneField text_mix_fields[] = {
    FLD("rounding", NT_SCENE_CHOICE, 0, 0, 0, "nearest weighted truncate-permille linear-light", NULL, NULL),
    FLD("flatten", NT_SCENE_CHOICE, 0, 0, 0, "coverage half-blocks background", NULL, NULL),
};
static const NtSceneField effect_fields[] = {
    FLD("delayUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
    FLD("durationUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
    OBJ("schedule", schedule_fields, NULL),
    FLD("order", NT_SCENE_CHOICE, 0, 0, 0, "logical reverse-logical visual reverse-visual", NULL, NULL),
    FLD("visibility", NT_SCENE_CHOICE, 0, 0, 0, "reveal hide visible", NULL, NULL),
    FLD("opacityEasing", NT_SCENE_CHOICE, 0, 0, 0, EASINGS, NULL, NULL),
    OBJ("glyphs", glyph_effect_fields, NULL),
    FLD("seed", NT_SCENE_INTEGER, B, 0, 9007199254740991.0, NULL, NULL, NULL),
    OBJ("trails", trails_fields, NULL),
    CBK("formula", "text-effect", 0, "Provider of transform, schedule hook and their context."),
    FLD("transformAll", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    FLD("hue", NT_SCENE_CHOICE, 0, 0, 0, "hsl oklab", NULL, NULL),
    FLD("quantize", NT_SCENE_CHOICE, 0, 0, 0, "encoded linear", NULL, NULL),
    FLD("ink", NT_SCENE_CHOICE, 0, 0, 0, "over flatten", NULL, NULL),
    FLD("rounding", NT_SCENE_CHOICE, 0, 0, 0, "nearest half-up floor", NULL, NULL),
    OBJ("mix", text_mix_fields, "How FLATTEN ink reads the cell beneath and mixes toward the pose."),
};
static const NtSceneField text_effect_fields[] = {
    FLD("text", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, NULL),
    OBJ("layout", text_layout_fields, NULL),
    OBJ("position", point_fields, "Node-local origin of the layout."),
    FLD("foreground", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, "Base paint color."),
    FLD("background", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, NULL),
    LST("spans", span_fields, 0, 4096, "Per-range colors; the last matching span wins."),
    FLD("gamut", NT_SCENE_CHOICE, 0, 0, 0, "clip reduce-chroma reject", NULL, NULL),
    OBJ("effect", effect_fields, NULL),
    FLD("startUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, "Tree time the effect clock starts."),
    FLD("doneUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, "Stop repainting this long after start; zero never stops."),
    FLD("frameUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, "Repaint cadence; zero selects 16 ms."),
    OBJ("preferred", size_fields, NULL),
};

static NtExtentRange axis_of(NtSceneArg o)
{
    return (NtExtentRange){.min = (uint32_t)nt_scene_integer(nt_scene_member(o, "min")), .max = (uint32_t)nt_scene_integer(nt_scene_member(o, "max")),
                          .bounded = nt_scene_bool(nt_scene_member(o, "bounded"))};
}

static NtResult op_text_effect(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    const NtSceneArg layout = nt_scene_get(a, "layout"), effect = nt_scene_get(a, "effect");
    const NtSceneArg spans = nt_scene_get(a, "spans"), glyphs = nt_scene_member(effect, "glyphs");
    const NtSceneArg alphabet = nt_scene_member(glyphs, "alphabet");
    const size_t span_count = nt_scene_items(spans), glyph_count = nt_scene_items(alphabet);
    NtTextPaintSpan *span = calloc(span_count ? span_count : 1, sizeof *span);
    NtByteView *letters = calloc(glyph_count ? glyph_count : 1, sizeof *letters);
    if (!span || !letters) { free(span); free(letters); return NT_RESULT_ALLOCATION_FAILED; }
    for (size_t i = 0; i < span_count; i++) {
        const NtSceneArg s = nt_scene_item(spans, i);
        span[i] = (NtTextPaintSpan){.source = {(size_t)nt_scene_integer(nt_scene_member(s, "begin")), (size_t)nt_scene_integer(nt_scene_member(s, "end"))},
                                    .style = {.color = {.foreground = nt_scene_color(nt_scene_member(s, "foreground")), .background = nt_scene_color(nt_scene_member(s, "background"))}, .owner = 0, .foreground = NULL, .background = NULL}};
    }
    for (size_t i = 0; i < glyph_count; i++) letters[i] = nt_scene_text(nt_scene_item(alphabet, i));
    NtTextEffectViewOptions o;
    memset(&o, 0, sizeof o);
    o.text = nt_scene_text(nt_scene_get(a, "text"));
    o.layout = (NtTextLayoutOptions){.width = width_of(nt_scene_member(layout, "width")),
                                     .bounds = {.columns = axis_of(nt_scene_member(layout, "columns")), .rows = axis_of(nt_scene_member(layout, "rows"))},
                                     .wrap = (NtWrapMode)nt_scene_choice(nt_scene_member(layout, "wrap")),
                                     .align = (NtTextAlign)nt_scene_choice(nt_scene_member(layout, "align")),
                                     .base_direction = (NtDirection)nt_scene_choice(nt_scene_member(layout, "direction")),
                                     .tab_stop = (uint32_t)nt_scene_integer(nt_scene_member(layout, "tabStop")),
                                     .ellipsis = nt_scene_bool(nt_scene_member(layout, "ellipsis"))};
    if (!nt_scene_present(nt_scene_member(layout, "width"))) o.layout.width = (NtWidthPolicy){.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO};
    o.position = point_of(nt_scene_get(a, "position"));
    o.paint.base.color = (NtCellStyle){.foreground = nt_scene_color(nt_scene_get(a, "foreground")), .background = nt_scene_color(nt_scene_get(a, "background"))};
    o.paint.spans = span_count ? span : NULL;
    o.paint.count = span_count;
    o.paint.gamut = (NtGamutPolicy)nt_scene_choice(nt_scene_get(a, "gamut"));
    NtTextEffect *e = &o.effect;
    NtResult r = provide(c, nt_scene_member(effect, "formula"), e);
    const NtSceneArg sched = nt_scene_member(effect, "schedule"), trails = nt_scene_member(effect, "trails");
    e->delay_us = (NtTimeUs)nt_scene_integer(nt_scene_member(effect, "delayUs"));
    e->duration_us = (NtTimeUs)nt_scene_integer(nt_scene_member(effect, "durationUs"));
    e->schedule = (NtTrackSchedule){.stagger_us = (NtTimeUs)nt_scene_integer(nt_scene_member(sched, "staggerUs")),
                                    .jitter_us = (NtTimeUs)nt_scene_integer(nt_scene_member(sched, "jitterUs")),
                                    .duration_variation_us = (NtTimeUs)nt_scene_integer(nt_scene_member(sched, "durationVariationUs")),
                                    .batch_size = (uint64_t)nt_scene_integer(nt_scene_member(sched, "batchSize")),
                                    .seed = (uint64_t)nt_scene_integer(nt_scene_member(sched, "seed"))};
    e->order = (NtTextEffectOrder)nt_scene_choice(nt_scene_member(effect, "order"));
    e->visibility = (NtTextVisibility)nt_scene_choice(nt_scene_member(effect, "visibility"));
    e->opacity_easing = (NtEasing)nt_scene_choice(nt_scene_member(effect, "opacityEasing"));
    e->glyphs = (NtTextGlyphEffect){.kind = (NtTextGlyphEffectKind)nt_scene_choice(nt_scene_member(glyphs, "kind")),
                                    .alphabet = glyph_count ? letters : NULL, .count = glyph_count,
                                    .interval_us = (NtTimeUs)nt_scene_integer(nt_scene_member(glyphs, "intervalUs")),
                                    .rotations = (uint32_t)nt_scene_integer(nt_scene_member(glyphs, "rotations"))};
    e->seed = (uint64_t)nt_scene_integer(nt_scene_member(effect, "seed"));
    e->trails = (NtTextTrails){.count = (uint32_t)nt_scene_integer(nt_scene_member(trails, "count")),
                               .spacing_us = (NtTimeUs)nt_scene_integer(nt_scene_member(trails, "spacingUs")),
                               .decay = nt_scene_number(nt_scene_member(trails, "decay")),
                               .mode = (NtTextTrailMode)nt_scene_choice(nt_scene_member(trails, "mode"))};
    e->transform_all = nt_scene_bool(nt_scene_member(effect, "transformAll"));
    e->hue = (NtTextHue)nt_scene_choice(nt_scene_member(effect, "hue"));
    e->quantize = (NtQuantize)nt_scene_choice(nt_scene_member(effect, "quantize"));
    e->ink = (NtTextInk)nt_scene_choice(nt_scene_member(effect, "ink"));
    e->rounding = (NtTextRounding)nt_scene_choice(nt_scene_member(effect, "rounding"));
    static const NtMixRounding text_roundings[] = {NT_MIX_ROUND_NEAREST, NT_MIX_ROUND_WEIGHTED, NT_MIX_TRUNCATE_PERMILLE, NT_MIX_LINEAR_LIGHT};
    static const NtFlatten text_flattens[] = {NT_FLATTEN_COVERAGE, NT_FLATTEN_HALF_BLOCKS, NT_FLATTEN_BACKGROUND};
    const NtSceneArg text_mix = nt_scene_member(effect, "mix");
    e->mix = (NtMixRules){.rounding = text_roundings[nt_scene_choice(nt_scene_member(text_mix, "rounding"))],
                          .flatten = text_flattens[nt_scene_choice(nt_scene_member(text_mix, "flatten"))]};
    o.start_us = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "startUs"));
    o.done_us = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "doneUs"));
    o.frame_us = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "frameUs"));
    o.preferred = cells_of(nt_scene_get(a, "preferred"));
    const NtNodeId node = nt_scene_context_node(c);
    NtNodeId out = node;
    if (!r) r = node.tree ? nt_text_effect_view_set(nt_scene_context_tree(c), node, &o) :
                place(c, nt_text_effect_view_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), &o, &out), out);
    free(span);
    free(letters);
    return r;
}

/* ---- mixed layers ---- */

static const NtSceneField mix_text_fields[] = {
    FLD("text", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, "One cluster per cell from the origin; a hard break starts a row."),
    OBJ("ink", tint_fields, NULL), OBJ("scrim", tint_fields, NULL),
    CBK("inkAt", "mix-ink", 0, "Per-cell ink: NtMixInkAt."),
    OBJ("mix", mix_fields, NULL),
    FLD("repaintUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
};

static NtResult op_mix_text(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtResult r = NT_RESULT_OK;
    NtMixTextOptions o = {.text = nt_scene_text(nt_scene_get(a, "text")), .ink = tint_of(nt_scene_get(a, "ink")), .scrim = tint_of(nt_scene_get(a, "scrim")),
                          .ink_at = NULL, .user = NULL, .mix = mix_of(c, nt_scene_get(a, "mix"), &r), .repaint_us = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "repaintUs"))};
    o.ink_at = (NtMixInkAt)function_of(c, nt_scene_get(a, "inkAt"), &o.user, &r);
    if (r) return r;
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_mix_text_set(nt_scene_context_tree(c), node, &o);
    NtNodeId out;
    return place(c, nt_mix_text_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), &o, &out), out);
}

static const NtSceneField mix_frame_fields[] = {
    OBJ("glyphs", border_fields, "Strokes; empty ones are square."),
    OBJ("ink", tint_fields, NULL), OBJ("scrim", tint_fields, NULL),
    CBK("inkAt", "mix-ink", 0, "Per-cell ink by offset along the side."),
    OBJ("mix", mix_fields, NULL),
    FLD("repaintUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
};

static NtResult op_mix_frame(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtResult r = NT_RESULT_OK;
    NtMixFrameOptions o = {.glyphs = border_of(nt_scene_get(a, "glyphs")), .ink = tint_of(nt_scene_get(a, "ink")), .scrim = tint_of(nt_scene_get(a, "scrim")),
                           .ink_at = NULL, .user = NULL, .mix = mix_of(c, nt_scene_get(a, "mix"), &r), .repaint_us = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "repaintUs"))};
    o.ink_at = (NtMixInkAt)function_of(c, nt_scene_get(a, "inkAt"), &o.user, &r);
    if (r) return r;
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_mix_frame_set(nt_scene_context_tree(c), node, &o);
    NtNodeId out;
    return place(c, nt_mix_frame_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), &o, &out), out);
}

/* ---- shade ---- */

static const NtSceneField subcell_fields[] = {
    FLD("layout", NT_SCENE_CHOICE, 0, 0, 0, "cell upper-lower left-right braille", NULL, NULL),
    CBK("sample", "subcell-sample", 0, "The field: NtSubcellSample."),
    CBK("threshold", "subcell-threshold", 0, "Braille dot thresholds; absent raises a dot above 0.5."),
    FLD("ink", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, NULL), FLD("paper", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, NULL),
};
static const NtSceneField shade_fields[] = {
    CBK("shade", "cell-shade", 0, "The shade: NtCellShade. Absent uses subcells."),
    OBJ("subcells", subcell_fields, "A field sampled per cell or subcell."),
    OBJ("region", cell_rect_fields, "Node-local region; zero size is the whole node."),
    FLD("repaintUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
    OBJ("preferred", size_fields, NULL),
};

static NtResult op_shade(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    const NtSceneArg sub = nt_scene_get(a, "subcells");
    NtResult r = NT_RESULT_OK;
    NtShadeViewOptions o;
    memset(&o, 0, sizeof o);
    o.shade = (NtCellShade)function_of(c, nt_scene_get(a, "shade"), &o.context, &r);
    o.subcells.layout = (NtSubcellLayout)nt_scene_choice(nt_scene_member(sub, "layout"));
    o.subcells.sample = (NtSubcellSample)function_of(c, nt_scene_member(sub, "sample"), &o.subcells.sample_context, &r);
    o.subcells.threshold = (NtSubcellThreshold)function_of(c, nt_scene_member(sub, "threshold"), &o.subcells.threshold_context, &r);
    o.subcells.ink = nt_scene_color(nt_scene_member(sub, "ink"));
    o.subcells.paper = nt_scene_color(nt_scene_member(sub, "paper"));
    o.region = cell_rect_of(nt_scene_get(a, "region"));
    o.repaint_us = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "repaintUs"));
    o.preferred = cells_of(nt_scene_get(a, "preferred"));
    if (r) return r;
    if (!o.shade && !o.subcells.sample) return nt_scene_context_fail(c, "shade", "A shade or a subcell sample is required");
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_shade_view_set(nt_scene_context_tree(c), node, &o);
    NtNodeId out;
    return place(c, nt_shade_view_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), &o, &out), out);
}

/* ---- keys ---- */

static const char *const key_names[] = {"escape", "enter", "tab", "backspace", "insert", "delete", "home", "end", "page-up",
                                        "page-down", "up", "down", "left", "right", "f1", "f2", "f3", "f4", "f5", "f6", "f7",
                                        "f8", "f9", "f10", "f11", "f12"};
#define MODIFIERS "shift alt control super hyper meta caps-lock num-lock"

/* A key: one of the names above, or a single character's scalar. */
static uint32_t key_of(NtSceneArg arg)
{
    const NtByteView k = nt_scene_text(arg);
    for (size_t i = 0; i < sizeof key_names / sizeof *key_names; i++)
        if (k.count == strlen(key_names[i]) && !memcmp(k.data, key_names[i], k.count)) return NT_KEY_ESCAPE + (uint32_t)i;
    const unsigned char *b = (const unsigned char *)k.data;
    if (k.count == 1) return b[0];
    if (k.count == 2) return ((b[0] & 31u) << 6) | (b[1] & 63u);
    if (k.count == 3) return ((b[0] & 15u) << 12) | ((b[1] & 63u) << 6) | (b[2] & 63u);
    if (k.count == 4) return ((b[0] & 7u) << 18) | ((b[1] & 63u) << 12) | ((b[2] & 63u) << 6) | (b[3] & 63u);
    return 0;
}

static uint32_t modifiers_of(NtSceneArg list)
{
    uint32_t m = 0;
    for (size_t i = 0; i < nt_scene_items(list); i++) m |= 1u << nt_scene_choice(nt_scene_item(list, i));
    return m;
}

#define KEY_FIELDS \
    FLD("key", NT_SCENE_STRING, NT_SCENE_REQUIRED | B, 1, 16, NULL, NULL, "escape enter tab backspace insert delete home end page-up page-down up down left right f1..f12, or one character."), \
    {.name = "modifiers", .type = NT_SCENE_CHOICE, .flags = NT_SCENE_LIST, .minimum = 0, .maximum = 0, .choices = MODIFIERS, .fallback = NULL, .help = NULL, .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 8, .property = 0}

static NtResult keymap_of(NtSceneContext *c, NtSceneArg list, NtEditorKeyMap *out);

const NtSceneField scene_binding_fields[7] = {
    KEY_FIELDS,
    FLD("action", NT_SCENE_CHOICE, 0, 0, 0, "move delete-previous delete-next newline undo redo history-older history-newer "
        "register-copy register-paste", NULL, NULL),
    FLD("move", NT_SCENE_CHOICE, 0, 0, 0, "previous-cluster next-cluster line-start line-end document-start document-end", NULL, NULL),
    FLD("slot", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, NULL),
    FLD("extend", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL), FLD("repeat", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
};

NtResult scene_keys_of(NtSceneContext *c, NtSceneArg list, const NtEditorKeyMap **out)
{
    *out = NULL;
    if (!nt_scene_present(list)) { *out = nt_editor_stock_keys(); return NT_RESULT_OK; }
    const size_t n = nt_scene_items(list);
    if (!n) return NT_RESULT_OK;
    NtEditorKeyMap *map;
    NtResult r = nt_scene_context_keep(c, sizeof *map, (void **)&map);
    if (r || (r = keymap_of(c, list, map))) return r;
    *out = map;
    return NT_RESULT_OK;
}

static NtResult keymap_of(NtSceneContext *c, NtSceneArg list, NtEditorKeyMap *out)
{
    const size_t n = nt_scene_items(list);
    NtEditorBinding *b = NULL;
    NtResult r = n ? nt_scene_context_keep(c, n * sizeof *b, (void **)&b) : NT_RESULT_OK;
    for (size_t i = 0; !r && i < n; i++) {
        const NtSceneArg o = nt_scene_item(list, i);
        b[i] = (NtEditorBinding){.chord = {.key = key_of(nt_scene_member(o, "key")), .modifiers = modifiers_of(nt_scene_member(o, "modifiers"))},
                                 .action = (NtEditorAction)nt_scene_choice(nt_scene_member(o, "action")),
                                 .move = (NtEditorMove)nt_scene_choice(nt_scene_member(o, "move")),
                                 .slot = (size_t)nt_scene_integer(nt_scene_member(o, "slot")), .extend = nt_scene_bool(nt_scene_member(o, "extend")),
                                 .repeat = nt_scene_bool(nt_scene_member(o, "repeat"))};
    }
    *out = (NtEditorKeyMap){.bindings = b, .count = n, .registers = NULL};
    return r;
}

/* ---- caret ---- */

static const NtSceneField caret_fields[] = {
    FLD("shape", NT_SCENE_CHOICE, 0, 0, 0, "tint glyph glyph-on-space hidden", NULL, NULL),
    FLD("glyph", NT_SCENE_GLYPH, 0, 0, 0, NULL, NULL, "Empty selects a left one-eighth block."),
    OBJ("frames", pattern_fields, "Animated glyph frames."),
    FLD("color", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, NULL), FLD("secondary", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, NULL),
    FLD("alpha", NT_SCENE_NUMBER, B, 0, 1, NULL, NULL, "Glyph coverage; zero selects 1."),
    FLD("tintAlpha", NT_SCENE_NUMBER, B, 0, 1, NULL, NULL, "Tint coverage; zero selects 0.25."),
    FLD("ink", NT_SCENE_CHOICE, 0, 0, 0, "fixed pulse cycle", NULL, NULL),
    FLD("inkPeriodUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
    FLD("blinkUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
    FLD("duty", NT_SCENE_NUMBER, B, 0, 1, NULL, NULL, NULL), FLD("eraseHidden", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    CBK("style", "caret-style", 0, "A formula restyling the caret each frame: NtResult (*)(void *, NtCaretState *)."),
};

static NtCaretOptions caret_of(NtSceneContext *c, NtSceneArg o, NtResult *status)
{
    NtCaretOptions k;
    memset(&k, 0, sizeof k);
    k.shape = (NtCaretShape)nt_scene_choice(nt_scene_member(o, "shape"));
    k.glyph = nt_scene_glyph(nt_scene_member(o, "glyph"));
    k.frames = pattern_of(nt_scene_member(o, "frames"));
    k.color = nt_scene_color(nt_scene_member(o, "color"));
    k.secondary = nt_scene_color(nt_scene_member(o, "secondary"));
    k.alpha = nt_scene_number(nt_scene_member(o, "alpha"));
    k.tint_alpha = nt_scene_number(nt_scene_member(o, "tintAlpha"));
    k.ink = (NtCaretInk)nt_scene_choice(nt_scene_member(o, "ink"));
    k.ink_period_us = (NtTimeUs)nt_scene_integer(nt_scene_member(o, "inkPeriodUs"));
    k.blink_us = (NtTimeUs)nt_scene_integer(nt_scene_member(o, "blinkUs"));
    k.duty = nt_scene_number(nt_scene_member(o, "duty"));
    k.erase_hidden = nt_scene_bool(nt_scene_member(o, "eraseHidden"));
    k.style = (NtResult (*)(void *, NtCaretState *))function_of(c, nt_scene_member(o, "style"), &k.user, status);
    return k;
}

/* ---- status area ---- */

static const NtSceneField status_action_style_fields[] = { OBJ("fill", tint_fields, NULL), OBJ("border", tint_fields, NULL), OBJ("label", tint_fields, NULL) };
static const NtSceneField status_action_fields[] = {
    FLD("id", NT_SCENE_INTEGER, R | B, 1, 9007199254740991.0, NULL, NULL, NULL), FLD("label", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, NULL),
    FLD("value", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, NULL), FLD("dismiss", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
};
static const NtSceneField status_message_fields[] = {
    FLD("id", NT_SCENE_INTEGER, R | B, 1, 9007199254740991.0, NULL, NULL, "Posted once; a message gone from the list is dismissed."),
    FLD("text", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, NULL), FLD("key", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, NULL),
    FLD("mode", NT_SCENE_CHOICE, 0, 0, 0, "static horizontal vertical fade pop horizontal-fade vertical-fade", NULL, NULL),
    FLD("priority", NT_SCENE_INTEGER, B, 0, 100, NULL, NULL, NULL),
    FLD("readyUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
    FLD("durationUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
    FLD("dwellPerClusterUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
    FLD("minDurationUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
    FLD("maxDurationUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
    OBJ("position", point_fields, "Direct layout."),
    FLD("coalesce", NT_SCENE_CHOICE, 0, 0, 0, "none count replace-queued", NULL, NULL),
    FLD("important", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    LST("actions", status_action_fields, 0, NT_STATUS_MAX_ACTIONS, NULL),
};
static const NtSceneField status_area_fields[] = {
    OBJ("fill", tint_fields, NULL), OBJ("fillMix", mix_fields, NULL), FLD("framed", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    OBJ("border", border_fields, NULL), OBJ("borderInk", tint_fields, NULL),
    FLD("padding", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, NULL), FLD("margin", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, NULL),
    FLD("layout", NT_SCENE_CHOICE, 0, 0, 0, "ordered queue direct", NULL, NULL),
    FLD("speedX", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, "Cells per second."), FLD("speedY", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, NULL),
    FLD("fadeUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL), FLD("gapUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
    FLD("hideEmpty", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL), OBJ("text", tint_fields, NULL),
    CBK("ink", "status-ink", 0, "Per-glyph ink: NtStatusInk."), OBJ("actionBorder", border_fields, NULL),
    OBJ("action", status_action_style_fields, NULL), OBJ("actionUsed", status_action_style_fields, NULL),
    LST("messages", status_message_fields, 0, 4096, NULL),
};

typedef struct Posted { uint64_t ids[512]; uint64_t assigned[512]; size_t count; } Posted;
static void posted_release(void *memory) { (void)memory; }

static NtStatusActionStyle action_style_of(NtSceneArg o)
{
    return (NtStatusActionStyle){.fill = tint_of(nt_scene_member(o, "fill")), .border = tint_of(nt_scene_member(o, "border")), .label = tint_of(nt_scene_member(o, "label"))};
}

static NtResult op_status_area(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtResult r = NT_RESULT_OK;
    NtStatusAreaOptions o;
    memset(&o, 0, sizeof o);
    o.fill = tint_of(nt_scene_get(a, "fill"));
    o.fill_mix = mix_of(c, nt_scene_get(a, "fillMix"), &r);
    o.framed = nt_scene_bool(nt_scene_get(a, "framed"));
    o.border = border_of(nt_scene_get(a, "border"));
    o.border_ink = tint_of(nt_scene_get(a, "borderInk"));
    o.padding = (uint32_t)nt_scene_integer(nt_scene_get(a, "padding"));
    o.margin = (uint32_t)nt_scene_integer(nt_scene_get(a, "margin"));
    o.layout = (NtStatusLayout)nt_scene_choice(nt_scene_get(a, "layout"));
    o.speed_x = nt_scene_number(nt_scene_get(a, "speedX"));
    o.speed_y = nt_scene_number(nt_scene_get(a, "speedY"));
    o.fade_us = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "fadeUs"));
    o.gap_us = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "gapUs"));
    o.hide_empty = nt_scene_bool(nt_scene_get(a, "hideEmpty"));
    o.text = tint_of(nt_scene_get(a, "text"));
    o.ink = (NtStatusInk)function_of(c, nt_scene_get(a, "ink"), &o.ink_user, &r);
    o.action_border = border_of(nt_scene_get(a, "actionBorder"));
    o.action = action_style_of(nt_scene_get(a, "action"));
    o.action_used = action_style_of(nt_scene_get(a, "actionUsed"));
    if (r) return r;
    NtTree *tree = nt_scene_context_tree(c);
    NtNodeId node = nt_scene_context_node(c);
    r = node.tree ? nt_status_area_set(tree, node, &o) :
                 place(c, nt_status_area_mount(tree, nt_scene_context_parent(c), mount_of(c, a, true), &o, &node), node);
    Posted *posted;
    if (!r) r = nt_scene_context_memory(c, sizeof *posted, posted_release, (void **)&posted);
    if (r) return r;
    const NtSceneArg messages = nt_scene_get(a, "messages");
    /* Dismiss what left the list, then post what is new, in list order. */
    for (size_t k = 0; !r && k < posted->count;) {
        bool kept = false;
        for (size_t i = 0; i < nt_scene_items(messages) && !kept; i++)
            kept = (uint64_t)nt_scene_integer(nt_scene_member(nt_scene_item(messages, i), "id")) == posted->ids[k];
        if (kept) { k++; continue; }
        nt_status_dismiss(tree, node, posted->assigned[k]);
        posted->ids[k] = posted->ids[posted->count - 1];
        posted->assigned[k] = posted->assigned[--posted->count];
    }
    for (size_t i = 0; !r && i < nt_scene_items(messages); i++) {
        const NtSceneArg m = nt_scene_item(messages, i);
        const uint64_t id = (uint64_t)nt_scene_integer(nt_scene_member(m, "id"));
        bool seen = false;
        for (size_t k = 0; k < posted->count && !seen; k++) seen = posted->ids[k] == id;
        if (seen) continue;
        if (posted->count == 512) return nt_scene_context_fail(c, "messages", "At most 512 posted messages");
        const NtSceneArg acts = nt_scene_member(m, "actions"), at = nt_scene_member(m, "position");
        NtStatusAction actions[NT_STATUS_MAX_ACTIONS];
        const size_t na = nt_scene_items(acts);
        for (size_t k = 0; k < na && k < NT_STATUS_MAX_ACTIONS; k++) {
            const NtSceneArg x = nt_scene_item(acts, k);
            actions[k] = (NtStatusAction){.id = (uint64_t)nt_scene_integer(nt_scene_member(x, "id")), .label = nt_scene_text(nt_scene_member(x, "label")),
                                          .value = nt_scene_number(nt_scene_member(x, "value")), .dismiss = nt_scene_bool(nt_scene_member(x, "dismiss"))};
        }
        const NtStatusMessage msg = {
            .id = 0, .text = nt_scene_text(nt_scene_member(m, "text")), .key = nt_scene_text(nt_scene_member(m, "key")),
            .mode = (NtStatusMode)nt_scene_choice(nt_scene_member(m, "mode")), .priority = (uint32_t)nt_scene_integer(nt_scene_member(m, "priority")),
            .ready_us = (NtTimeUs)nt_scene_integer(nt_scene_member(m, "readyUs")), .duration_us = (NtTimeUs)nt_scene_integer(nt_scene_member(m, "durationUs")),
            .dwell_per_cluster_us = (NtTimeUs)nt_scene_integer(nt_scene_member(m, "dwellPerClusterUs")), .min_duration_us = (NtTimeUs)nt_scene_integer(nt_scene_member(m, "minDurationUs")),
            .max_duration_us = (NtTimeUs)nt_scene_integer(nt_scene_member(m, "maxDurationUs")), .position = point_of(at),
            .coalesce = (NtStatusCoalesce)nt_scene_choice(nt_scene_member(m, "coalesce")), .important = nt_scene_bool(nt_scene_member(m, "important")),
            .actions = na ? actions : NULL, .action_count = na};
        uint64_t assigned = 0;
        if ((r = nt_status_post(tree, node, &msg, &assigned))) return nt_scene_context_fail(c, "messages", "Message rejected");
        posted->ids[posted->count] = id;
        posted->assigned[posted->count++] = assigned;
    }
    return r;
}

/* ---- prompt ---- */

static const NtSceneField label_tint_fields[] = {
    FLD("text", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, NULL),
    FLD("anchor", NT_SCENE_CHOICE, 0, 0, 0, "top-left top-right bottom-left bottom-right", NULL, NULL),
    OBJ("offset", point_fields, NULL), FLD("maxColumns", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, NULL),
    OBJ("ink", tint_fields, NULL), FLD("above", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, "Drawn after the caret."),
    FLD("source", NT_SCENE_CHOICE, 0, 0, 0, "text mode status", NULL, NULL),
};
static const NtSceneField gutter_fields[] = {
    FLD("enabled", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL), FLD("minColumns", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, NULL),
    OBJ("ink", tint_fields, NULL),
};
static const NtSceneField effects_fields[] = {
    FLD("enabled", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL), FLD("paste", NT_SCENE_CHOICE, 0, 0, 0, "each burst off", NULL, NULL),
    FLD("intensity", NT_SCENE_NUMBER, B, 0, 1, NULL, NULL, NULL), FLD("limit", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, NULL),
    FLD("capacity", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, NULL),
    FLD("deletions", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL), FLD("submissions", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
};
static const NtSceneField modal_binding_fields[] = {
    KEY_FIELDS,
    FLD("action", NT_SCENE_CHOICE, 0, 0, 0, "unbound move operator command register command-line enter", NULL, NULL),
    FLD("value", NT_SCENE_STRING, 0, 0, 0, NULL, NULL,
        "The motion, operator or command name (char-previous ... word-end, delete change yank, insert-newline ... select-all)."),
    FLD("big", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL), FLD("extend", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    FLD("collapse", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL), FLD("notAfterOperator", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    FLD("nextMode", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, "One-based mode to enter after; zero stays."),
};
static const NtSceneField modal_mode_fields[] = {
    FLD("label", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, NULL), LST("bindings", modal_binding_fields, 0, 4096, NULL),
    FLD("inserts", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL), FLD("counts", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    FLD("registers", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL), FLD("commandLine", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    FLD("returnMode", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, NULL), FLD("ownCaret", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    OBJ("caret", caret_fields, NULL),
};
static const NtSceneField modal_fields[] = {
    LST("modes", modal_mode_fields, 1, 64, NULL), FLD("initialMode", NT_SCENE_INTEGER, B, 0, 63, NULL, NULL, NULL),
    FLD("countLimit", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, NULL),
    FLD("unnamedRegister", NT_SCENE_STRING, B, 0, 4, NULL, NULL, "A register name: one character."),
    FLD("discardRegister", NT_SCENE_STRING, B, 0, 4, NULL, NULL, NULL), FLD("searchPrefix", NT_SCENE_STRING, B, 0, 4, NULL, NULL, NULL),
    CBK("wordClass", "modal-word-class", 0, NULL), CBK("execute", "modal-execute", 0, "Runs a finished command line."),
    FLD("notFound", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, NULL),
};
static const NtSceneField draft_fields[] = {
    FLD("text", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, NULL), FLD("caret", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, "Byte offset."),
};
static const NtSceneField prompt_fields[] = {
    FLD("text", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, "Initial document, used when the element is created."),
    FLD("lines", NT_SCENE_CHOICE, 0, 0, 0, "multiline single-line", NULL, NULL), FLD("readOnly", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    LST("keys", scene_binding_fields, 0, 4096, "Editor key bindings. Absent selects the conventional map (nt_editor_stock_keys); an empty list enables none."),
    FLD("flow", NT_SCENE_CHOICE, 0, 0, 0, "marquee grow", NULL, NULL), FLD("unit", NT_SCENE_CHOICE, 0, 0, 0, "cluster scalar", NULL, NULL),
    FLD("bareMarks", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, "Under the scalar unit, store a lone combining mark without its dotted circle."),
    FLD("minRows", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, NULL), FLD("maxRows", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, NULL),
    FLD("extraRows", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, NULL), FLD("sizeByTextRows", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    FLD("overhangRows", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, NULL), OBJ("insets", insets_fields, NULL),
    OBJ("fill", tint_fields, NULL), OBJ("fillMix", mix_fields, NULL), FLD("framed", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    OBJ("border", border_fields, NULL), OBJ("borderInk", tint_fields, NULL),
    LST("labels", label_tint_fields, 0, NT_PROMPT_MAX_LABELS, NULL), OBJ("gutter", gutter_fields, NULL),
    FLD("prefix", NT_SCENE_STRING, B, 0, NT_MARK_BYTES - 1, NULL, NULL, NULL), OBJ("prefixInk", tint_fields, NULL),
    OBJ("textInk", tint_fields, "Document ink."), OBJ("textScrim", tint_fields, NULL), OBJ("textMix", mix_fields, NULL),
    FLD("show", NT_SCENE_CHOICE, 0, 0, 0, "all before-caret-tail before-caret-head", NULL, NULL),
    FLD("center", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL), FLD("newline", NT_SCENE_GLYPH, 0, 0, 0, NULL, NULL, NULL),
    CBK("ink", "prompt-ink", 0, "Per-cluster ink: NtResult (*)(void *, size_t, NtTimeUs, NtRgba *)."),
    OBJ("selection", tint_fields, NULL), FLD("selectionAbove", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    OBJ("caret", caret_fields, NULL), FLD("submitOnEnter", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    OBJ("modal", modal_fields, "Modal editing: modes and bindings as data."), OBJ("effects", effects_fields, "Input-effect records."),
    FLD("repaintUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
    OBJ("draft", draft_fields, "Replace the document as an accepted draft when this changes."),
};

typedef struct PromptMemory {
    NtScene *scene;
    Instances modal_instances;
    NtEditor *editor;
    NtModalEditor *modal;
    NtModalMode *modes;
    NtModalBinding *bindings;
    char *modal_json, *draft_json;
} PromptMemory;

static void prompt_release(void *memory)
{
    PromptMemory *p = memory;
    nt_modal_editor_destroy(p->modal);
    if (p->scene) scene_instances_drop(p->scene, &p->modal_instances);
    nt_editor_destroy(p->editor);
    free(p->modes); free(p->bindings); free(p->modal_json); free(p->draft_json);
}

static uint32_t register_of(NtSceneArg arg)
{
    const NtByteView t = nt_scene_text(arg);
    return t.count ? (uint32_t)(unsigned char)t.data[0] : 0;
}

static uint32_t modal_value(NtSceneArg action, NtSceneArg value)
{
    static const char *const motions = "char-previous char-next row-up row-down document-start document-end line-start "
                                       "line-first line-last line-end word-next word-previous word-end";
    static const char *const operators = "delete change yank";
    static const char *const commands = "insert-newline delete-backward delete-forward delete-under delete-before "
                                        "delete-to-line-end put-after put-before open-below open-above step-right undo redo "
                                        "repeat escape search-next select-all";
    const size_t kind = nt_scene_choice(action);
    const char *list = kind == NT_MODAL_MOVE ? motions : kind == NT_MODAL_OPERATOR ? operators : kind == NT_MODAL_COMMAND ? commands : NULL;
    const NtByteView v = nt_scene_text(value);
    uint32_t index = 0;
    for (const char *p = list; p && *p; index++) {
        const char *q = p;
        while (*q && *q != ' ') q++;
        if ((size_t)(q - p) == v.count && !memcmp(p, v.data, v.count)) return index;
        p = *q ? q + 1 : q;
    }
    return 0;
}

static NtResult modal_create(NtSceneContext *c, NtSceneArg o, PromptMemory *p)
{
    Instances made = {0};
    NtSceneContext modal_context = *c;
    modal_context.instances = &made;
    NtResult r = NT_RESULT_OK;
    const NtSceneArg modes = nt_scene_member(o, "modes");
    const size_t n = nt_scene_items(modes);
    size_t total = 0;
    for (size_t i = 0; i < n; i++) total += nt_scene_items(nt_scene_member(nt_scene_item(modes, i), "bindings"));
    NtModalMode *m = calloc(n ? n : 1, sizeof *m);
    NtModalBinding *b = calloc(total ? total : 1, sizeof *b);
    if (!m || !b) { free(m); free(b); return NT_RESULT_ALLOCATION_FAILED; }
    size_t at = 0;
    for (size_t i = 0; i < n; i++) {
        const NtSceneArg mode = nt_scene_item(modes, i), list = nt_scene_member(mode, "bindings");
        const size_t first = at;
        for (size_t k = 0; k < nt_scene_items(list); k++, at++) {
            const NtSceneArg x = nt_scene_item(list, k);
            b[at] = (NtModalBinding){.chord = {.key = key_of(nt_scene_member(x, "key")), .modifiers = modifiers_of(nt_scene_member(x, "modifiers"))},
                                     .action = (NtModalAction)nt_scene_choice(nt_scene_member(x, "action")),
                                     .value = modal_value(nt_scene_member(x, "action"), nt_scene_member(x, "value")),
                                     .big = nt_scene_bool(nt_scene_member(x, "big")), .extend = nt_scene_bool(nt_scene_member(x, "extend")),
                                     .collapse = nt_scene_bool(nt_scene_member(x, "collapse")), .not_after_operator = nt_scene_bool(nt_scene_member(x, "notAfterOperator")),
                                     .next_mode = (uint32_t)nt_scene_integer(nt_scene_member(x, "nextMode"))};
        }
        m[i] = (NtModalMode){.label = nt_scene_text(nt_scene_member(mode, "label")), .bindings = b + first, .count = at - first,
                             .inserts = nt_scene_bool(nt_scene_member(mode, "inserts")), .counts = nt_scene_bool(nt_scene_member(mode, "counts")),
                             .registers = nt_scene_bool(nt_scene_member(mode, "registers")), .command_line = nt_scene_bool(nt_scene_member(mode, "commandLine")),
                             .return_mode = (uint32_t)nt_scene_integer(nt_scene_member(mode, "returnMode")), .own_caret = nt_scene_bool(nt_scene_member(mode, "ownCaret")),
                             .caret = caret_of(&modal_context, nt_scene_member(mode, "caret"), &r)};
    }
    NtModalOptions mo = {.modes = m, .mode_count = n, .initial_mode = (uint32_t)nt_scene_integer(nt_scene_member(o, "initialMode")),
                         .count_limit = (uint32_t)nt_scene_integer(nt_scene_member(o, "countLimit")), .unnamed_register = register_of(nt_scene_member(o, "unnamedRegister")),
                         .discard_register = register_of(nt_scene_member(o, "discardRegister")), .search_prefix = register_of(nt_scene_member(o, "searchPrefix")),
                         .word_class = NULL, .word_user = NULL, .execute = NULL, .execute_user = NULL, .not_found = nt_scene_text(nt_scene_member(o, "notFound"))};
    mo.word_class = (int (*)(void *, uint32_t))function_of(&modal_context, nt_scene_member(o, "wordClass"), &mo.word_user, &r);
    mo.execute = (NtResult (*)(void *, NtModalEditor *, NtByteView))function_of(&modal_context, nt_scene_member(o, "execute"), &mo.execute_user, &r);
    NtModalEditor *modal;
    if (!r && nt_modal_editor_create(NULL, p->editor, &mo, &modal))
        r = nt_scene_context_fail(c, "modal", "Modal editor rejected its modes");
    if (r) { scene_instances_drop(c->scene, &made); free(m); free(b); return r; }
    nt_modal_editor_destroy(p->modal);
    scene_instances_drop(c->scene, &p->modal_instances);
    p->scene = c->scene;
    p->modal_instances = made;
    free(p->modes);
    free(p->bindings);
    p->modal = modal;
    p->modes = m;
    p->bindings = b;
    return NT_RESULT_OK;
}

static char *json_text(NtSceneArg arg)
{
    uint32_t at;
    const NtJson *j = nt_scene_json(arg, &at);
    if (!j) return NULL;
    const NtByteView v = nt_json_span(j, at);
    char *out = malloc(v.count + 1);
    if (out) { memcpy(out, v.data, v.count); out[v.count] = 0; }
    return out;
}

static bool same_text(const char *a, const char *b) { return (!a && !b) || (a && b && !strcmp(a, b)); }

static NtResult op_prompt(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    PromptMemory *p;
    NtResult r = nt_scene_context_memory(c, sizeof *p, prompt_release, (void **)&p);
    if (r) return r;
    if (!p->editor) {
        const NtEditorOptions eo = {.lines = (NtEditorLineMode)nt_scene_choice(nt_scene_get(a, "lines")), .read_only = nt_scene_bool(nt_scene_get(a, "readOnly"))};
        if (nt_editor_create(NULL, nt_scene_text(nt_scene_get(a, "text")), &eo, &p->editor))
            return nt_scene_context_fail(c, "text", "Editor rejected its document");
    }
    NtPromptOptions o = nt_prompt_options_default();
    if ((r = scene_keys_of(c, nt_scene_get(a, "keys"), &o.keys))) return r;
    o.editor = p->editor;
    o.flow = (NtPromptFlow)nt_scene_choice(nt_scene_get(a, "flow"));
    o.unit = (NtPromptUnit)nt_scene_choice(nt_scene_get(a, "unit"));
    o.bare_marks = nt_scene_bool(nt_scene_get(a, "bareMarks"));
    o.min_rows = (uint32_t)nt_scene_integer(nt_scene_get(a, "minRows"));
    o.max_rows = (uint32_t)nt_scene_integer(nt_scene_get(a, "maxRows"));
    o.extra_rows = (uint32_t)nt_scene_integer(nt_scene_get(a, "extraRows"));
    o.size_by_text_rows = nt_scene_bool(nt_scene_get(a, "sizeByTextRows"));
    o.overhang_rows = (uint32_t)nt_scene_integer(nt_scene_get(a, "overhangRows"));
    o.insets = insets_of(nt_scene_get(a, "insets"));
    o.fill = tint_of(nt_scene_get(a, "fill"));
    o.fill_mix = mix_of(c, nt_scene_get(a, "fillMix"), &r);
    o.framed = nt_scene_bool(nt_scene_get(a, "framed"));
    o.border = border_of(nt_scene_get(a, "border"));
    o.border_ink = tint_of(nt_scene_get(a, "borderInk"));
    const NtSceneArg labels = nt_scene_get(a, "labels");
    o.label_count = nt_scene_items(labels);
    for (size_t i = 0; i < o.label_count && i < NT_PROMPT_MAX_LABELS; i++) {
        const NtSceneArg l = nt_scene_item(labels, i);
        o.labels[i] = (NtPromptLabel){.text = nt_scene_text(nt_scene_member(l, "text")), .anchor = (NtPromptAnchor)nt_scene_choice(nt_scene_member(l, "anchor")),
                                      .offset = point_of(nt_scene_member(l, "offset")), .max_columns = (uint32_t)nt_scene_integer(nt_scene_member(l, "maxColumns")),
                                      .ink = tint_of(nt_scene_member(l, "ink")), .above = nt_scene_bool(nt_scene_member(l, "above")),
                                      .source = (NtPromptLabelSource)nt_scene_choice(nt_scene_member(l, "source"))};
    }
    const NtSceneArg gutter = nt_scene_get(a, "gutter"), effects = nt_scene_get(a, "effects");
    o.gutter = (NtPromptGutter){.enabled = nt_scene_bool(nt_scene_member(gutter, "enabled")), .min_columns = (uint32_t)nt_scene_integer(nt_scene_member(gutter, "minColumns")),
                                .ink = tint_of(nt_scene_member(gutter, "ink"))};
    o.prefix = mark_of(nt_scene_get(a, "prefix"));
    o.prefix_ink = tint_of(nt_scene_get(a, "prefixInk"));
    if (nt_scene_present(nt_scene_get(a, "textInk"))) o.text = tint_of(nt_scene_get(a, "textInk"));
    o.text_scrim = tint_of(nt_scene_get(a, "textScrim"));
    o.text_mix = mix_of(c, nt_scene_get(a, "textMix"), &r);
    o.show = (NtPromptShow)nt_scene_choice(nt_scene_get(a, "show"));
    o.center = nt_scene_bool(nt_scene_get(a, "center"));
    o.newline = nt_scene_glyph(nt_scene_get(a, "newline"));
    o.ink = (NtResult (*)(void *, size_t, NtTimeUs, NtRgba *))function_of(c, nt_scene_get(a, "ink"), &o.ink_user, &r);
    o.selection = tint_of(nt_scene_get(a, "selection"));
    o.selection_above = nt_scene_bool(nt_scene_get(a, "selectionAbove"));
    if (nt_scene_present(nt_scene_get(a, "caret"))) o.caret = caret_of(c, nt_scene_get(a, "caret"), &r);
    if (r) return r;
    o.submit_on_enter = nt_scene_bool(nt_scene_get(a, "submitOnEnter"));
    char *modal_json = json_text(nt_scene_get(a, "modal"));
    if (!same_text(modal_json, p->modal_json)) {
        if (modal_json && (r = modal_create(c, nt_scene_get(a, "modal"), p))) { free(modal_json); return r; }
        if (!modal_json) {
            nt_modal_editor_destroy(p->modal);
            scene_instances_drop(p->scene, &p->modal_instances);
            p->modal = NULL;
        }
        free(p->modal_json);
        p->modal_json = modal_json;
    } else free(modal_json);
    o.modal = p->modal;
    o.effects = (NtInputEffectOptions){.enabled = nt_scene_bool(nt_scene_member(effects, "enabled")), .paste = (NtPastePolicy)nt_scene_choice(nt_scene_member(effects, "paste")),
                                       .intensity = nt_scene_number(nt_scene_member(effects, "intensity")), .limit = (uint32_t)nt_scene_integer(nt_scene_member(effects, "limit")),
                                       .capacity = (uint32_t)nt_scene_integer(nt_scene_member(effects, "capacity")),
                                       .deletions = nt_scene_bool(nt_scene_member(effects, "deletions")), .submissions = nt_scene_bool(nt_scene_member(effects, "submissions"))};
    o.repaint_us = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "repaintUs"));
    NtTree *tree = nt_scene_context_tree(c);
    NtNodeId node = nt_scene_context_node(c);
    r = node.tree ? nt_prompt_set(tree, node, &o) : place(c, nt_prompt_mount(tree, nt_scene_context_parent(c), mount_of(c, a, true), &o, &node), node);
    char *draft_json = r ? NULL : json_text(nt_scene_get(a, "draft"));
    if (!r && draft_json && !same_text(draft_json, p->draft_json)) {
        const NtSceneArg d = nt_scene_get(a, "draft");
        r = nt_prompt_draft(tree, node, nt_scene_text(nt_scene_member(d, "text")), (size_t)nt_scene_integer(nt_scene_member(d, "caret")));
        if (r) r = nt_scene_context_fail(c, "draft", "Draft rejected");
    }
    if (!r) { free(p->draft_json); p->draft_json = draft_json; } else free(draft_json);
    return r;
}

/* Accepted input reported as events "/element/<id>/input-effect". */
static NtResult collect_prompt(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)a; (void)user;
    NtInputEffect records[64];
    size_t count = 0;
    NtResult r = nt_prompt_input_effects(nt_scene_context_tree(c), nt_scene_context_node(c), records, 64, &count);
    static const char *const kinds[] = {"typed", "pasted", "drafted", "deleted", "submitted"};
    for (size_t i = 0; !r && i < count; i++) {
        char payload[256];
        const NtInputEffect *e = &records[i];
        const int n = snprintf(payload, sizeof payload,
                               "{\"serial\":%llu,\"kind\":\"%s\",\"atUs\":%llu,\"cell\":[%d,%d],\"offset\":%llu,\"intensity\":%.17g}",
                               (unsigned long long)e->serial, kinds[e->kind], (unsigned long long)e->at, (int)e->cell.x, (int)e->cell.y,
                               (unsigned long long)e->offset, e->intensity);
        r = nt_scene_context_emit(c, "input-effect", (double)e->serial, (NtByteView){payload, (size_t)n});
    }
    return r;
}

static NtResult save_prompt(NtSceneContext *c, NtJsonWriter *w, void *user)
{
    (void)user;
    PromptMemory *p;
    NtResult r = nt_scene_context_memory(c, sizeof *p, prompt_release, (void **)&p);
    if (r || !p->editor) return r ? r : NT_RESULT_WRONG_PHASE;
    const NtEditorSelection sel = nt_editor_selection(p->editor);
    nt_json_write_begin(w, '{');
    nt_json_write_key(w, "text");
    nt_json_write_string(w, nt_text_bytes(nt_editor_text(p->editor)));
    nt_json_write_key(w, "selection");
    nt_json_write_begin(w, '[');
    nt_json_write_integer(w, (int64_t)sel.anchor.offset);
    nt_json_write_integer(w, sel.anchor.affinity);
    nt_json_write_integer(w, (int64_t)sel.active.offset);
    nt_json_write_integer(w, sel.active.affinity);
    nt_json_write_end(w);
    nt_json_write_key(w, "mode");
    nt_json_write_integer(w, p->modal ? nt_modal_editor_mode(p->modal) : 0);
    return nt_json_write_end(w);
}

static NtResult load_prompt(NtSceneContext *c, const NtJson *j, uint32_t at, void *user)
{
    (void)user;
    PromptMemory *p;
    NtResult r = nt_scene_context_memory(c, sizeof *p, prompt_release, (void **)&p);
    if (r || !p->editor) return r ? r : NT_RESULT_WRONG_PHASE;
    const uint32_t text = nt_json_field(j, at, "text"), sel = nt_json_field(j, at, "selection"), mode = nt_json_field(j, at, "mode");
    const NtJsonToken *t = nt_json_token(j, text), *s = nt_json_token(j, sel);
    if (!t || t->type != NT_JSON_STRING || !s || s->type != NT_JSON_ARRAY || s->count != 4)
        return nt_scene_context_fail(c, NULL, "Invalid prompt state");
    double v[4];
    uint32_t item = sel + 1;
    for (int k = 0; k < 4; k++, item = nt_json_token(j, item)->next) v[k] = nt_json_token(j, item)->number;
    char *bytes = malloc(t->end - t->start + 1);
    size_t n = 0;
    if (!bytes || nt_json_string(j, text, bytes, t->end - t->start + 1, &n)) { free(bytes); return NT_RESULT_ALLOCATION_FAILED; }
    const NtEditorSelection selection = {.anchor = {.offset = (size_t)v[0], .affinity = v[1] ? NT_CARET_TRAILING : NT_CARET_LEADING},
                                         .active = {.offset = (size_t)v[2], .affinity = v[3] ? NT_CARET_TRAILING : NT_CARET_LEADING}};
    const NtByteView now = nt_text_bytes(nt_editor_text(p->editor));
    r = nt_editor_replace(p->editor, (NtByteSpan){0, now.count}, (NtByteView){bytes, n}, selection);
    free(bytes);
    if (!r && p->modal && mode != NT_JSON_NONE) r = nt_modal_editor_set_mode(p->modal, (uint32_t)nt_json_token(j, mode)->number);
    if (!r) r = nt_tree_invalidate(nt_scene_context_tree(c), nt_scene_context_node(c), NT_INVALIDATE_LAYOUT);
    return r ? nt_scene_context_fail(c, NULL, "Prompt rejected its saved state") : r;
}

/* ---- modal stack and layers ---- */

static const NtSceneField modal_stack_fields[] = { FLD("settle", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, "true", "Keep focus inside the top layer.") };

static NtResult op_modal_stack(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_scene_bool(nt_scene_get(a, "settle")) ? nt_modal_settle(nt_scene_context_tree(c), node) : NT_RESULT_OK;
    return place(c, nt_modal_stack_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), &node), node);
}

static const NtSceneField modal_layer_fields[] = {
    OBJ("bounds", cell_rect_fields, "Stack-local content rectangle; zero size fills the stack."),
    FLD("dismissible", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    CBK("backdrop", "cell-shade", 0, "Drawn over everything beneath the layer, e.g. a dim."),
};

/* A layer is pushed on its parent stack element, in creation order. */
static NtResult op_modal_layer(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtResult r = NT_RESULT_OK;
    NtModalLayerOptions o = {.bounds = cell_rect_of(nt_scene_get(a, "bounds")), .dismissible = nt_scene_bool(nt_scene_get(a, "dismissible")), .backdrop = NULL, .backdrop_context = NULL};
    o.backdrop = (NtCellShade)function_of(c, nt_scene_get(a, "backdrop"), &o.backdrop_context, &r);
    if (r) return r;
    NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_modal_layer_set(nt_scene_context_tree(c), node, &o);
    r = nt_modal_push(nt_scene_context_tree(c), nt_scene_context_parent(c), &o, &node);
    return r ? nt_scene_context_fail(c, "parent", "A modal layer goes on a modal stack element") : nt_scene_context_bind(c, node);
}

/* ---- window chrome ---- */

static const NtSceneField window_control_fields[] = {
    FLD("action", NT_SCENE_CHOICE, 0, 0, 0, "close minimize maximize background custom", NULL, NULL),
    FLD("glyph", NT_SCENE_GLYPH, 0, 0, 0, NULL, NULL, NULL), FLD("label", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, NULL),
    OBJ("ink", style_fields, "Text and frame ink; the background fills the face."),
    FLD("framed", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL), OBJ("border", border_fields, "Empty strokes are light square ones."),
};
static const NtSceneField window_chrome_fields[] = {
    LST("controls", window_control_fields, 0, NT_WINDOW_CHROME_MAX_CONTROLS, NULL),
    FLD("side", NT_SCENE_CHOICE, 0, 0, 0, "right left", NULL, NULL), OBJ("control", size_fields, "Every control's size."),
    FLD("inset", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, NULL), FLD("gap", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, NULL),
    FLD("top", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, NULL),
};

static NtResult op_window_chrome(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtWindowChrome o;
    memset(&o, 0, sizeof o);
    const NtSceneArg list = nt_scene_get(a, "controls");
    o.count = nt_scene_items(list);
    for (size_t i = 0; i < o.count && i < NT_WINDOW_CHROME_MAX_CONTROLS; i++) {
        const NtSceneArg k = nt_scene_item(list, i);
        o.controls[i] = (NtWindowControl){.action = (NtWindowAction)nt_scene_choice(nt_scene_member(k, "action")), .glyph = nt_scene_glyph(nt_scene_member(k, "glyph")),
                                          .label = nt_scene_text(nt_scene_member(k, "label")), .ink = style_of(nt_scene_member(k, "ink")),
                                          .framed = nt_scene_bool(nt_scene_member(k, "framed")), .border = border_of(nt_scene_member(k, "border"))};
    }
    o.side = (NtWindowChromeSide)nt_scene_choice(nt_scene_get(a, "side"));
    o.control = cells_of(nt_scene_get(a, "control"));
    o.inset = (uint32_t)nt_scene_integer(nt_scene_get(a, "inset"));
    o.gap = (uint32_t)nt_scene_integer(nt_scene_get(a, "gap"));
    o.top = (uint32_t)nt_scene_integer(nt_scene_get(a, "top"));
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_window_chrome_set(nt_scene_context_tree(c), node, &o);
    NtNodeId out;
    return place(c, nt_window_chrome_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, true), &o, &out), out);
}

/* ---- particles ---- */

static const NtSceneField xy_items[] = { FLD("x", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, NULL), FLD("y", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, NULL) };
static const NtSceneField range_fields[] = { TUP("min", xy_items, 0, 0, 0, NULL), TUP("max", xy_items, 0, 0, 0, NULL) };
static const NtSceneField stepping_fields[] = {
    FLD("rate", NT_SCENE_INTEGER, B, 0, 1000000, NULL, NULL, "Steps per second; nonzero makes a stepped emitter."),
    FLD("quantum", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, NULL), FLD("limit", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, NULL),
};
static const NtSceneField emitter_fields[] = {
    FLD("seed", NT_SCENE_INTEGER, B, 0, 9007199254740991.0, NULL, NULL, NULL), FLD("stream", NT_SCENE_INTEGER, B, 0, 9007199254740991.0, NULL, NULL, NULL),
    FLD("startUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL), FLD("periodUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
    FLD("emissionLimit", NT_SCENE_INTEGER, B, 0, 9007199254740991.0, NULL, NULL, NULL),
    FLD("birthsPerTick", NT_SCENE_INTEGER, B, 0, NT_PARTICLE_MAX_BATCH, NULL, NULL, NULL),
    FLD("capacity", NT_SCENE_INTEGER, B, 0, NT_PARTICLE_MAX_CAPACITY, NULL, NULL, NULL),
    FLD("lifetimeMinUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL), FLD("lifetimeMaxUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
    OBJ("origin", range_fields, NULL), OBJ("velocity", range_fields, NULL), TUP("acceleration", xy_items, 0, 0, 0, NULL),
    FLD("birthColor", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, NULL), FLD("endColor", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, NULL),
    FLD("colorEasing", NT_SCENE_CHOICE, 0, 0, 0, EASINGS, NULL, NULL),
    CBK("random", "particle-random", 0, "The unit draw: double (*)(void *, uint64_t seed, uint64_t id, uint64_t salt)."),
    CBK("program", "particle-program", 0, "Provider of the program's formulas and context."),
    OBJ("stepping", stepping_fields, NULL),
};
static const NtSceneField trail_fields[] = {
    FLD("spacingUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
    FLD("samples", NT_SCENE_INTEGER, B, 0, NT_PARTICLE_MAX_TRAIL_SAMPLES, NULL, NULL, NULL),
};
static const NtSceneField particle_paint_fields[] = {
    FLD("glyph", NT_SCENE_STRING, B, 0, NT_PARTICLE_MAX_GLYPH_BYTES, NULL, NULL, "One display cell."),
    OBJ("width", width_fields, NULL), OBJ("trail", trail_fields, NULL), FLD("trailOpacity", NT_SCENE_NUMBER, B, 0, 1, NULL, NULL, NULL),
};
static const NtSceneField motion_fields[] = {
    FLD("radial", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL), FLD("directionTurns", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, NULL),
    FLD("sweepTurns", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, NULL), FLD("speedMin", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, NULL),
    FLD("speedMax", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, NULL), TUP("swayAmplitude", xy_items, 0, 0, 0, NULL),
    FLD("swayPeriodUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
    FLD("glitterPeriodUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
    FLD("glitterMinAlpha", NT_SCENE_INTEGER, B, 0, 255, NULL, NULL, NULL),
};
static const NtSceneField particle_view_fields[] = {
    OBJ("emitter", emitter_fields, NULL), OBJ("paint", particle_paint_fields, NULL), OBJ("preferred", size_fields, NULL),
    FLD("frameIntervalUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
};
static const NtSceneField particle_effect_fields[] = {
    OBJ("emitter", emitter_fields, NULL), OBJ("paint", particle_paint_fields, NULL), OBJ("preferred", size_fields, NULL),
    FLD("frameIntervalUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL), OBJ("motion", motion_fields, NULL),
};

static NtPoint xy_of(NtSceneArg t) { return (NtPoint){nt_scene_number(nt_scene_item(t, 0)), nt_scene_number(nt_scene_item(t, 1))}; }
static NtParticleRange range_of(NtSceneArg o) { return (NtParticleRange){.min = xy_of(nt_scene_member(o, "min")), .max = xy_of(nt_scene_member(o, "max"))}; }

static NtResult view_options_of(NtSceneContext *c, const NtSceneArgs *a, NtParticleViewOptions *v)
{
    *v = nt_particle_view_options_default();
    const NtSceneArg e = nt_scene_get(a, "emitter"), p = nt_scene_get(a, "paint"), st = nt_scene_member(e, "stepping");
    NtParticleEmitterOptions *o = &v->emitter;
    memset(o, 0, sizeof *o);
    o->seed = (uint64_t)nt_scene_integer(nt_scene_member(e, "seed"));
    o->stream = (uint64_t)nt_scene_integer(nt_scene_member(e, "stream"));
    o->start_us = (NtTimeUs)nt_scene_integer(nt_scene_member(e, "startUs"));
    o->period_us = (NtTimeUs)nt_scene_integer(nt_scene_member(e, "periodUs"));
    o->emission_limit = (uint64_t)nt_scene_integer(nt_scene_member(e, "emissionLimit"));
    o->births_per_tick = (uint32_t)nt_scene_integer(nt_scene_member(e, "birthsPerTick"));
    o->capacity = (uint32_t)nt_scene_integer(nt_scene_member(e, "capacity"));
    o->lifetime_min_us = (NtTimeUs)nt_scene_integer(nt_scene_member(e, "lifetimeMinUs"));
    o->lifetime_max_us = (NtTimeUs)nt_scene_integer(nt_scene_member(e, "lifetimeMaxUs"));
    o->origin = range_of(nt_scene_member(e, "origin"));
    o->velocity = range_of(nt_scene_member(e, "velocity"));
    o->acceleration = xy_of(nt_scene_member(e, "acceleration"));
    o->birth_color = nt_scene_color(nt_scene_member(e, "birthColor"));
    o->end_color = nt_scene_color(nt_scene_member(e, "endColor"));
    o->color_easing = (NtEasing)nt_scene_choice(nt_scene_member(e, "colorEasing"));
    NtResult r = NT_RESULT_OK;
    o->random.unit = (double (*)(void *, uint64_t, uint64_t, uint64_t))function_of(c, nt_scene_member(e, "random"), &o->random.context, &r);
    if (r) return r;
    if (nt_scene_present(nt_scene_member(e, "program"))) {
        NtParticleProgram *program;
        r = nt_scene_context_keep(c, sizeof *program, (void **)&program);
        if (!r) r = provide(c, nt_scene_member(e, "program"), program);
        if (r) return r;
        o->program = program;
    }
    o->stepping = (NtParticleStepping){.rate = (uint32_t)nt_scene_integer(nt_scene_member(st, "rate")), .quantum = nt_scene_number(nt_scene_member(st, "quantum")),
                                       .limit = nt_scene_number(nt_scene_member(st, "limit")), .deposits = NULL};
    if (nt_scene_present(nt_scene_member(p, "glyph"))) v->paint.glyph = nt_scene_text(nt_scene_member(p, "glyph"));
    if (nt_scene_present(nt_scene_member(p, "width"))) v->paint.width = width_of(nt_scene_member(p, "width"));
    const NtSceneArg trail = nt_scene_member(p, "trail");
    v->paint.trail = (NtParticleTrailOptions){.spacing_us = (NtTimeUs)nt_scene_integer(nt_scene_member(trail, "spacingUs")),
                                              .samples = (uint32_t)nt_scene_integer(nt_scene_member(trail, "samples"))};
    v->paint.trail_opacity = nt_scene_number(nt_scene_member(p, "trailOpacity"));
    v->preferred = cells_of(nt_scene_get(a, "preferred"));
    v->frame_interval_us = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "frameIntervalUs"));
    return NT_RESULT_OK;
}

static NtResult op_particle_view(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtParticleViewOptions o;
    NtResult r = view_options_of(c, a, &o);
    if (r) return r;
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_particle_view_set(nt_scene_context_tree(c), node, &o);
    NtNodeId out;
    return place(c, nt_particle_view_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), &o, &out), out);
}

static NtResult op_particle_effect(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtParticleEffectOptions o;
    memset(&o, 0, sizeof o);
    NtResult r = view_options_of(c, a, &o.view);
    if (r) return r;
    const NtSceneArg m = nt_scene_get(a, "motion");
    o.motion = (NtParticleEffectMotion){.radial = nt_scene_bool(nt_scene_member(m, "radial")), .direction_turns = nt_scene_number(nt_scene_member(m, "directionTurns")),
                                        .sweep_turns = nt_scene_number(nt_scene_member(m, "sweepTurns")), .speed_min = nt_scene_number(nt_scene_member(m, "speedMin")),
                                        .speed_max = nt_scene_number(nt_scene_member(m, "speedMax")), .sway_amplitude = xy_of(nt_scene_member(m, "swayAmplitude")),
                                        .sway_period_us = (NtTimeUs)nt_scene_integer(nt_scene_member(m, "swayPeriodUs")),
                                        .glitter_period_us = (NtTimeUs)nt_scene_integer(nt_scene_member(m, "glitterPeriodUs")),
                                        .glitter_min_alpha = (uint8_t)nt_scene_integer(nt_scene_member(m, "glitterMinAlpha"))};
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_particle_effect_set(nt_scene_context_tree(c), node, &o);
    NtNodeId out;
    return place(c, nt_particle_effect_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), &o, &out), out);
}

/* ---- panel meshes ---- */

static const NtSceneField panel_mesh_item_fields[] = {
    {.name = "source", .type = NT_SCENE_RESOURCE, .flags = NT_SCENE_REQUIRED, .minimum = 0, .maximum = 0, .choices = "frame", .fallback = NULL, .help = "The texture frame.", .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
    OBJ("region", cell_rect_fields, "Source crop."), OBJ("viewport", cell_rect_fields, "View-local clip."),
    FLD("columns", NT_SCENE_INTEGER, B, 1, 4096, NULL, "1", NULL), FLD("rows", NT_SCENE_INTEGER, B, 1, 4096, NULL, "1", NULL),
    FLD("seam", NT_SCENE_NUMBER, B, 0, 0.5, NULL, NULL, NULL),
    CBK("formula", "panel-mesh", R, "Provider of place, shade and their contexts."),
    FLD("owner", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, NULL),
};
static const NtSceneField panel_mesh_fields[] = {
    LST("meshes", panel_mesh_item_fields, 0, 256, "Drawn in order."), FLD("depth", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, "Share one depth buffer."),
    FLD("depthTolerance", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, NULL),
    FLD("repaintUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL), OBJ("preferred", size_fields, NULL),
    FLD("clock", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, "Any value; an expression of time realizes the element at every settle."),
};

static NtResult op_panel_mesh(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    const NtSceneArg list = nt_scene_get(a, "meshes");
    const size_t n = nt_scene_items(list);
    NtPanelMesh *meshes = NULL;
    NtResult r = n ? nt_scene_context_keep(c, n * sizeof *meshes, (void **)&meshes) : NT_RESULT_OK;
    for (size_t i = 0; !r && i < n; i++) {
        const NtSceneArg m = nt_scene_item(list, i);
        void *frame;
        if ((r = nt_scene_context_resource(c, nt_scene_member(m, "source"), &frame, NULL))) break;
        meshes[i] = (NtPanelMesh){.source = frame, .region = cell_rect_of(nt_scene_member(m, "region")), .viewport = cell_rect_of(nt_scene_member(m, "viewport")),
                                  .columns = (uint32_t)nt_scene_integer(nt_scene_member(m, "columns")), .rows = (uint32_t)nt_scene_integer(nt_scene_member(m, "rows")),
                                  .seam = nt_scene_number(nt_scene_member(m, "seam")), .place = NULL, .place_context = NULL, .shade = NULL, .shade_context = NULL,
                                  .owner = (NtOwnerToken)nt_scene_integer(nt_scene_member(m, "owner"))};
        r = provide(c, nt_scene_member(m, "formula"), &meshes[i]);
    }
    if (r) return r;
    const NtMeshViewOptions o = {.meshes = meshes, .count = n, .depth = nt_scene_bool(nt_scene_get(a, "depth")), .depth_tolerance = nt_scene_number(nt_scene_get(a, "depthTolerance")),
                                 .repaint_us = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "repaintUs")), .preferred = cells_of(nt_scene_get(a, "preferred"))};
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_mesh_view_set(nt_scene_context_tree(c), node, &o);
    NtNodeId out;
    return place(c, nt_mesh_view_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), &o, &out), out);
}

#define EL(name_, help_, fields_, apply_, realizes_) \
    {.name = name_, .help = help_, .kind = NT_SCENE_OP_ELEMENT, .fields = fields_, .field_count = COUNT(fields_), .check = NULL, .apply = apply_, .user = NULL, .flags = 0, .realizes = realizes_, .save = NULL, .load = NULL, .collect = NULL}

NtResult scene_register_views(NtScene *scene)
{
    const NtSceneOp ops[] = {
        EL("text-effect", "Text through a text effect: every NtTextEffect option as data, the transform and schedule as a formula.",
           text_effect_fields, op_text_effect, "nt_text_effect_view_mount nt_text_effect_view_set"),
        EL("mix-text", "Text mixed over what lies beneath, in encoded sRGB.", mix_text_fields, op_mix_text,
           "nt_mix_text_mount nt_mix_text_set"),
        EL("mix-frame", "A frame mixed over what lies beneath.", mix_frame_fields, op_mix_frame, "nt_mix_frame_mount nt_mix_frame_set"),
        EL("shade", "A shade rewriting a region from what lies beneath: glass, dims, sampled fields.", shade_fields, op_shade,
           "nt_shade_view_mount nt_shade_view_set"),
        EL("status-area", "Posted messages with their own motion and lifetime, mixed over the scene.", status_area_fields,
           op_status_area, "nt_status_area_mount nt_status_area_set nt_status_post nt_status_dismiss"),
        {.name = "prompt", .help = "A prompt over an editor the element owns, with modal editing as data and input-effect events.",
         .kind = NT_SCENE_OP_ELEMENT, .fields = prompt_fields, .field_count = COUNT(prompt_fields), .check = NULL, .apply = op_prompt, .user = NULL, .flags = 0,
         .realizes = "nt_prompt_mount nt_prompt_set nt_prompt_draft nt_prompt_input_effects nt_modal_editor_create", .save = save_prompt, .load = load_prompt,
         .collect = collect_prompt},
        EL("modal-stack", "A modal stack: children are the base content; modal-layer children are pushed layers.",
           modal_stack_fields, op_modal_stack, "nt_modal_stack_mount nt_modal_settle"),
        EL("modal-layer", "A layer pushed on its parent modal stack, holding its content.", modal_layer_fields, op_modal_layer,
           "nt_modal_push nt_modal_layer_set"),
        EL("window-chrome", "Title-bar controls.", window_chrome_fields, op_window_chrome, "nt_window_chrome_mount nt_window_chrome_set"),
        EL("particle-view", "An analytic particle emitter drawn with a glyph.", particle_view_fields, op_particle_view,
           "nt_particle_view_mount nt_particle_view_set"),
        EL("particle-effect", "A particle view with radial motion, sway and glitter.", particle_effect_fields, op_particle_effect,
           "nt_particle_effect_mount nt_particle_effect_set"),
        EL("panel-mesh", "Panel meshes projected over the node: textured grids placed and shaded by formulas.", panel_mesh_fields,
           op_panel_mesh, "nt_mesh_view_mount nt_mesh_view_set nt_paint_project_meshes"),
    };
    for (size_t i = 0; i < COUNT(ops); i++) {
        const NtResult r = nt_scene_register(scene, &ops[i]);
        if (r) return r;
    }
    return NT_RESULT_OK;
}
