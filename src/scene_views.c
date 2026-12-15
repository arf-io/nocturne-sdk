/* Element and resource ops for the core library's paint views, cell art,
 * mixed layers, prompts, status areas, modal layers, window chrome and
 * particle views. As in scene_stock.c, each table mirrors its options
 * record; absent fields read as the record's zero value. Formulas are
 * named callbacks: a "formula" field names a provider that fills a
 * record's callbacks and their context, and data fields fill the rest. */
#include "scene_fields.h"

#include <nocturne/widget_look.h>
#include <nocturne/cell_art.h>
#include <nocturne/modal.h>
#include <nocturne/modal_edit.h>
#include <nocturne/notification.h>
#include <nocturne/outline_font.h>
#include <nocturne/paint_mix.h>
#include <nocturne/paint_view.h>
#include <nocturne/particle_effect.h>
#include <nocturne/prompt.h>
#include <nocturne/prompt_material.h>
#include <nocturne/tdf.h>
#include <nocturne/text_transition.h>
#include <nocturne/window_chrome.h>
#include <nocturne/window_transition.h>
#include <nocturne/window_background.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "text_transition_internal.h"
#include "window_transition_internal.h"
#include "window_background_internal.h"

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
/* The stock transitions, in nt_text_transition_info order
 * (tests/consumer/text_transition.c checks the two agree). */
#define TEXT_TRANSITIONS \
    "direct-ink ink-dissolve glyph-rain cipher-resolve station-board ribbon-left ribbon-right travelling-line " \
    "satellite-type star-map-type prism-stitch gravity-loom scanline-type elastic-type keystep curtain-type " \
    "glyph-fall ash-type instant-ink velvet-dissolve skyfall-type static-resolve departure-board weft-left " \
    "weft-right rising-ink falling-ink ticker-type iris-type constellation-type prism-weave ink-tide " \
    "comet-stitch orbital-type folded-type zipper-type"
/* NtTextTransitionOptions; an absent member is the transition's stock. */
static const NtSceneField transition_fields[] = {
    FLD("seed", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, "2030", NULL),
    FLD("phase", NT_SCENE_CHOICE, 0, 0, 0, "show hide", NULL, "hide plays the transition out."),
    FLD("model", NT_SCENE_CHOICE, 0, 0, 0, "canonical source reverse-show source-paint", NULL,
        "How poses are placed and inked (NtTextTransitionModel)."),
    FLD("durationUs", NT_SCENE_INTEGER, B, 0, 60000000, NULL, NULL, "Each cluster's duration, which variation makes longer or shorter; absent: 1.2 s. The whole run is over at the element's endsUs in the scene's info."),
    FLD("staggerUs", NT_SCENE_INTEGER, B, 0, 10000000, NULL, NULL, "Start step from one rank to the next."),
    FLD("jitterUs", NT_SCENE_INTEGER, B, 0, 10000000, NULL, NULL, "Seeded start jitter of a scattered transition."),
    FLD("delayUs", NT_SCENE_INTEGER, B, 0, 60000000, NULL, NULL, NULL),
    FLD("batchSize", NT_SCENE_INTEGER, B, 0, 128, NULL, NULL, "Clusters that share a start; zero is one."),
    FLD("distance", NT_SCENE_NUMBER, B, 0, 100, NULL, NULL, "Travel across rows, in cells. A glyph on its way may be drawn anywhere in the element's bounds, also beside the settled words."),
    FLD("scatter", NT_SCENE_NUMBER, B, 0, 120, NULL, NULL, "Travel across columns, in cells."),
    FLD("variation", NT_SCENE_NUMBER, B, 0, 2, NULL, NULL, "Seeded share by which durations vary; zero: every cluster takes durationUs."),
    FLD("wind", NT_SCENE_NUMBER, B, -100, 100, NULL, NULL, NULL),
    FLD("overshoot", NT_SCENE_NUMBER, B, 0, 3, NULL, NULL, NULL),
    FLD("cycles", NT_SCENE_NUMBER, B, 0, 50, NULL, NULL, "Turns of an orbit or flipboard."),
    FLD("scrambleHz", NT_SCENE_NUMBER, B, 0, 120, NULL, NULL, NULL),
    FLD("hueSpread", NT_SCENE_NUMBER, B, -360, 360, NULL, NULL, "Degrees of hue across the run."),
    FLD("trailLength", NT_SCENE_INTEGER, B, 0, 8, NULL, NULL, "Echo trails of the transitions that draw them."),
    FLD("easing", NT_SCENE_CHOICE, 0, 0, 0, "smooth linear ease-in ease-out smoother sine step cubic back bounce", NULL, NULL),
    FLD("alphabet", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, "Glyphs scrambles and flipboards cycle through; absent: space, A-Z, 0-9."),
    FLD("reverseOrder", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    FLD("randomOrder", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, "Clusters start in a seeded shuffle."),
    FLD("local", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, "Hold every cluster settled and visible."),
    OBJ("screen", size_fields, "The frame source-paint wraps and clips by; absent does neither."),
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
    {.name = "transition", .type = NT_SCENE_CHOICE, .flags = NT_SCENE_NULLABLE, .minimum = 0, .maximum = 0, .choices = TEXT_TRANSITIONS,
     .fallback = NULL, .help = "A stock transition (<nocturne/text_transition.h>) in place of effect: its schedule, poses, trails and ink. "
                               "The text's width is the layout's column bound, its origin position and its ink foreground.",
     .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
    OBJ("transitionOptions", transition_fields, "The transition's seed and parameters."),
    FLD("startUs", NT_SCENE_INTEGER, B, 0, (double)SCENE_LAST_US, NULL, NULL, "Tree time the effect clock starts."),
    FLD("doneUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, "Stop repainting this long after start; zero: when its last cluster has settled, which for text without an effect is at once."),
    FLD("frameUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, "Repaint cadence; zero selects 16 ms."),
    OBJ("preferred", size_fields, NULL),
};

static NtExtentRange axis_of(NtSceneArg o)
{
    return (NtExtentRange){.min = (uint32_t)nt_scene_integer(nt_scene_member(o, "min")), .max = (uint32_t)nt_scene_integer(nt_scene_member(o, "max")),
                          .bounded = nt_scene_bool(nt_scene_member(o, "bounded"))};
}

/* Element ops have no separate check pass: op_text_effect runs this first. */
static NtResult check_text_effect(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    const bool transition = nt_scene_present(nt_scene_get(a, "transition"));
    if (transition && nt_scene_present(nt_scene_get(a, "effect")))
        return nt_scene_context_fail(c, "transition", "A transition is the whole effect: give transition or effect, not both");
    if (!transition && nt_scene_present(nt_scene_get(a, "transitionOptions")))
        return nt_scene_context_fail(c, "transitionOptions", "transitionOptions requires transition");
    return NT_RESULT_OK;
}

/* The transition the element names, built in memory kept for this
 * realization, as the effect record. */
static NtResult transition_effect(NtSceneContext *c, const NtSceneArgs *a, NtByteView text, NtTextEffect *effect)
{
    const NtSceneArg t = nt_scene_get(a, "transitionOptions"), screen = nt_scene_member(t, "screen");
    const NtSceneArg layout = nt_scene_get(a, "layout");
    NtTextTransitionOptions o;
    memset(&o, 0, sizeof o);
#define SET_US(field, bit, member) \
    if (nt_scene_present(nt_scene_member(t, field))) { o.member = (NtTimeUs)nt_scene_integer(nt_scene_member(t, field)); o.set |= bit; }
#define SET_NUMBER(field, bit, member) \
    if (nt_scene_present(nt_scene_member(t, field))) { o.member = nt_scene_number(nt_scene_member(t, field)); o.set |= bit; }
    SET_US("durationUs", NT_TEXT_TRANSITION_SET_DURATION, duration_us)
    SET_US("staggerUs", NT_TEXT_TRANSITION_SET_STAGGER, stagger_us)
    SET_US("jitterUs", NT_TEXT_TRANSITION_SET_JITTER, jitter_us)
    SET_NUMBER("distance", NT_TEXT_TRANSITION_SET_DISTANCE, distance)
    SET_NUMBER("scatter", NT_TEXT_TRANSITION_SET_SCATTER, scatter)
    SET_NUMBER("variation", NT_TEXT_TRANSITION_SET_VARIATION, variation)
    SET_NUMBER("wind", NT_TEXT_TRANSITION_SET_WIND, wind)
    SET_NUMBER("overshoot", NT_TEXT_TRANSITION_SET_OVERSHOOT, overshoot)
    SET_NUMBER("cycles", NT_TEXT_TRANSITION_SET_CYCLES, cycles)
    SET_NUMBER("scrambleHz", NT_TEXT_TRANSITION_SET_SCRAMBLE, scramble_hz)
    SET_NUMBER("hueSpread", NT_TEXT_TRANSITION_SET_HUE_SPREAD, hue_spread)
    if (nt_scene_present(nt_scene_member(t, "trailLength"))) {
        o.trail_length = (uint32_t)nt_scene_integer(nt_scene_member(t, "trailLength"));
        o.set |= NT_TEXT_TRANSITION_SET_TRAILS;
    }
#undef SET_US
#undef SET_NUMBER
    o.delay_us = (NtTimeUs)nt_scene_integer(nt_scene_member(t, "delayUs"));
    o.batch = (uint32_t)nt_scene_integer(nt_scene_member(t, "batchSize"));
    o.easing = (NtTextTransitionEasing)nt_scene_choice(nt_scene_member(t, "easing"));
    o.alphabet = nt_scene_text(nt_scene_member(t, "alphabet"));
    o.hide = nt_scene_choice(nt_scene_member(t, "phase")) == 1;
    o.reverse_order = nt_scene_bool(nt_scene_member(t, "reverseOrder"));
    o.random_order = nt_scene_bool(nt_scene_member(t, "randomOrder"));
    o.local = nt_scene_bool(nt_scene_member(t, "local"));
    o.model = (NtTextTransitionModel)nt_scene_choice(nt_scene_member(t, "model"));
    o.position = point_of(nt_scene_get(a, "position"));
    o.width = (uint32_t)nt_scene_integer(nt_scene_member(nt_scene_member(layout, "columns"), "max"));
    o.screen = cells_of(screen);
    o.start_us = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "startUs"));
    o.ink = nt_scene_color(nt_scene_get(a, "foreground"));
    NtTextTransitionInfo info;
    if (nt_text_transition_info(nt_scene_choice(nt_scene_get(a, "transition")), &info))
        return nt_scene_context_fail(c, "transition", "Unknown transition");
    const char *name = info.name;
    const uint32_t seed = (uint32_t)nt_scene_integer(nt_scene_member(t, "seed"));
    size_t bytes;
    void *memory;
    NtResult r = nt_text_transition_measure_(name, text, &o, &bytes);
    if (r) return nt_scene_context_fail(c, "transition", r == NT_RESULT_OUT_OF_RANGE ? "Text or option out of range" : "Invalid transition");
    if ((r = nt_scene_context_keep(c, bytes, &memory))) return r;
    if ((r = nt_text_transition_build_(memory, bytes, name, seed, text, &o))) return nt_scene_context_fail(c, "transition", "Invalid transition");
    return nt_text_transition_effect(memory, effect);
}

static NtResult op_text_effect(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    NtResult checked = check_text_effect(c, a, user);
    if (checked) return checked;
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
    const bool transition = nt_scene_present(nt_scene_get(a, "transition"));
    NtResult r = transition ? transition_effect(c, a, o.text, e) : provide(c, nt_scene_member(effect, "formula"), e);
    if (!transition) {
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
    }
    o.start_us = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "startUs"));
    o.done_us = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "doneUs"));
    o.frame_us = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "frameUs"));
    o.preferred = cells_of(nt_scene_get(a, "preferred"));
    const NtNodeId node = nt_scene_context_node(c);
    NtNodeId out = node;
    if (!r) r = node.tree ? nt_text_effect_view_set(nt_scene_context_tree(c), node, &o) :
                place(c, nt_text_effect_view_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), &o, &out), &out);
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
    return place(c, nt_mix_text_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), &o, &out), &out);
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
    return place(c, nt_mix_frame_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), &o, &out), &out);
}

/* ---- shade ---- */

static const NtSceneField subcell_fields[] = {
    FLD("layout", NT_SCENE_CHOICE, 0, 0, 0, "cell upper-lower left-right braille", NULL, NULL),
    CBK("sample", "subcell-sample", 0, "The field: NtSubcellSample."),
    CBK("threshold", "subcell-threshold", 0, "Braille dot thresholds; absent raises a dot above 0.5."),
    FLD("ink", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, NULL), FLD("paper", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, NULL),
};
#define LIST_OF(n, type_, lo, hi, most, help_) {.name = n, .type = type_, .flags = NT_SCENE_LIST | B, .minimum = lo, .maximum = hi, .choices = NULL, \
    .fallback = NULL, .help = help_, .fields = NULL, .field_count = 0, .min_items = 0, .max_items = most, .property = 0}
/* NtWindowPaletteOptions: an absent member is the stock. */
static const NtSceneField window_palette_fields[] = {
    LIST_OF("colors", NT_SCENE_COLOR, 0, 0, 32, "Up to 32 stops; none is the stock five."),
    LIST_OF("stopWidths", NT_SCENE_NUMBER, 0.001, 1000, 32, "A width a stop; missing ones are 1."),
    FLD("background", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, "The paper; absent: #101319."),
    FLD("ink", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, "Absent: #dfd8cc."),
    FLD("lockLightness", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, "Absent: true."),
    FLD("lightness", NT_SCENE_NUMBER, B, 0, 1, NULL, NULL, "Absent: 0.62."), FLD("chroma", NT_SCENE_NUMBER, B, 0, .4, NULL, NULL, "Absent: 0.14."),
    FLD("brightness", NT_SCENE_NUMBER, B, 0, 1, NULL, NULL, "Absent: 0.28."), FLD("hueOffset", NT_SCENE_NUMBER, B, -3600, 3600, NULL, NULL, "Degrees."),
    FLD("feather", NT_SCENE_NUMBER, B, 0, 1, NULL, NULL, "Absent: 1."), FLD("textLightness", NT_SCENE_NUMBER, B, 0, 1, NULL, NULL, "Absent: 0.83."),
    FLD("textChroma", NT_SCENE_NUMBER, B, 0, .4, NULL, NULL, "Absent: 0.1."),
};
/* NtWindowBackgroundOptions: an absent member is the stock. */
const NtSceneField scene_window_background_fields[15] = {
    FLD("sampling", NT_SCENE_CHOICE, 0, 0, 0, "half vertical braille cell", NULL, "Half blocks, side-by-side halves, braille dots or whole cells."),
    FLD("stars", NT_SCENE_CHOICE, 0, 0, 0, "twinkle none", NULL, NULL),
    FLD("gradientScreens", NT_SCENE_NUMBER, B, .01, 100, NULL, NULL, "Screens one turn of the ramp spans; absent: 0.75."),
    FLD("gradientAngle", NT_SCENE_NUMBER, B, -1e6, 1e6, NULL, NULL, "Degrees; absent: -18."),
    FLD("gradientSpeed", NT_SCENE_NUMBER, B, -100, 100, NULL, NULL, "Absent: 0.06."),
    FLD("gradientPhase", NT_SCENE_NUMBER, B, -1e6, 1e6, NULL, NULL, NULL),
    FLD("pivotX", NT_SCENE_NUMBER, B, -10, 10, NULL, NULL, "Absent: 0.5."), FLD("pivotY", NT_SCENE_NUMBER, B, -10, 10, NULL, NULL, "Absent: 0.5."),
    FLD("axisPitch", NT_SCENE_NUMBER, B, -1e6, 1e6, NULL, NULL, "Degrees; absent: 20."),
    FLD("rotationSpeed", NT_SCENE_NUMBER, B, -1e6, 1e6, NULL, NULL, "Degrees a second; absent: 4."),
    FLD("secondAxisSpeed", NT_SCENE_NUMBER, B, -1e6, 1e6, NULL, NULL, "Degrees a second; absent: 2."),
    FLD("starDensity", NT_SCENE_NUMBER, B, 0, 1, NULL, NULL, "The share of cells that twinkle; absent: 0.035."),
    OBJ("palette", window_palette_fields, "Absent is the stock palette."),
    FLD("variant", NT_SCENE_CHOICE, 0, 0, 0, "workspace observatory", NULL,
        "workspace: series sines, stars peaking at 0.7 and the workspace flight; observatory: bundled sines, stars peaking at 0.65 and the observatory flight."),
    FLD("cellInk", NT_SCENE_CHOICE, 0, 0, 0, "ink match", NULL, "Cell sampling: a blank cell's foreground is the palette ink, or its own background."),
};
static const NtSceneField glass_fields[] = {
    FLD("color", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, NULL), FLD("alpha", NT_SCENE_NUMBER, B, 0, 1, NULL, NULL, NULL),
    {.name = "lines", .type = NT_SCENE_STRING, .flags = NT_SCENE_LIST, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL,
     .help = "ASCII text of the first four rows.", .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 4, .property = 0},
    LIST_OF("ink", NT_SCENE_COLOR, 0, 0, 4, "The ink of each line."),
    FLD("indent", NT_SCENE_INTEGER, B, 0, 4096, NULL, NULL, "Columns kept clear on each side."),
};
static const NtSceneField shade_fields[] = {
    CBK("shade", "cell-shade", 0, "The shade: NtCellShade. Absent uses subcells."),
    OBJ("subcells", subcell_fields, "A field sampled per cell or subcell."),
    {.name = "background", .type = NT_SCENE_CHOICE, .flags = NT_SCENE_NULLABLE, .minimum = 0, .maximum = 0, .choices = WINDOW_BACKGROUNDS,
     .fallback = NULL, .help = "A stock window background (<nocturne/window_background.h>) as the shade, on the paint clock.",
     .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
    OBJ("backgroundOptions", scene_window_background_fields, "The background's sampling, motion, stars and palette."),
    OBJ("glass", glass_fields, "Stock glass (nt_window_glass_shade) as the shade: a translucent pane with a line of text a row."),
    OBJ("region", cell_rect_fields, "Node-local region; zero size is the whole node."),
    FLD("repaintUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
    OBJ("preferred", size_fields, NULL),
};
#undef LIST_OF

NtResult scene_window_background(NtSceneContext *c, const char *field, NtSceneArg name, NtSceneArg options, NtWindowBackground **out)
{
    const NtSceneArg p = nt_scene_member(options, "palette");
    NtWindowBackgroundOptions o;
    NtWindowPaletteOptions po;
    NtRgba colors[NT_WINDOW_PALETTE_STOPS];
    double weights[NT_WINDOW_PALETTE_STOPS];
    memset(&o, 0, sizeof o);
    memset(&po, 0, sizeof po);
    po.color_count = nt_scene_items(nt_scene_member(p, "colors"));
    po.weight_count = nt_scene_items(nt_scene_member(p, "stopWidths"));
    if (po.color_count > NT_WINDOW_PALETTE_STOPS || po.weight_count > NT_WINDOW_PALETTE_STOPS) return nt_scene_context_fail(c, field, "Too many palette stops");
    for (size_t i = 0; i < po.color_count; i++) colors[i] = nt_scene_color(nt_scene_item(nt_scene_member(p, "colors"), i));
    for (size_t i = 0; i < po.weight_count; i++) weights[i] = nt_scene_number(nt_scene_item(nt_scene_member(p, "stopWidths"), i));
    po.colors = colors;
    po.weights = weights;
#define SET(arg, record, name, bit, member, read) \
    if (nt_scene_present(nt_scene_member(arg, name))) { record.member = read(nt_scene_member(arg, name)); record.set |= bit; }
    SET(p, po, "background", NT_WINDOW_PALETTE_SET_BACKGROUND, background, nt_scene_color)
    SET(p, po, "ink", NT_WINDOW_PALETTE_SET_INK, ink, nt_scene_color)
    SET(p, po, "lockLightness", NT_WINDOW_PALETTE_SET_LOCK_LIGHTNESS, lock_lightness, nt_scene_bool)
    SET(p, po, "lightness", NT_WINDOW_PALETTE_SET_LIGHTNESS, lightness, nt_scene_number)
    SET(p, po, "chroma", NT_WINDOW_PALETTE_SET_CHROMA, chroma, nt_scene_number)
    SET(p, po, "brightness", NT_WINDOW_PALETTE_SET_BRIGHTNESS, brightness, nt_scene_number)
    SET(p, po, "feather", NT_WINDOW_PALETTE_SET_FEATHER, feather, nt_scene_number)
    SET(p, po, "textLightness", NT_WINDOW_PALETTE_SET_TEXT_LIGHTNESS, text_lightness, nt_scene_number)
    SET(p, po, "textChroma", NT_WINDOW_PALETTE_SET_TEXT_CHROMA, text_chroma, nt_scene_number)
    SET(options, o, "gradientScreens", NT_WINDOW_BACKGROUND_SET_SCREENS, gradient_screens, nt_scene_number)
    SET(options, o, "gradientAngle", NT_WINDOW_BACKGROUND_SET_ANGLE, gradient_angle, nt_scene_number)
    SET(options, o, "gradientSpeed", NT_WINDOW_BACKGROUND_SET_SPEED, gradient_speed, nt_scene_number)
    SET(options, o, "pivotX", NT_WINDOW_BACKGROUND_SET_PIVOT_X, pivot_x, nt_scene_number)
    SET(options, o, "pivotY", NT_WINDOW_BACKGROUND_SET_PIVOT_Y, pivot_y, nt_scene_number)
    SET(options, o, "axisPitch", NT_WINDOW_BACKGROUND_SET_AXIS_PITCH, axis_pitch, nt_scene_number)
    SET(options, o, "rotationSpeed", NT_WINDOW_BACKGROUND_SET_ROTATION, rotation_speed, nt_scene_number)
    SET(options, o, "secondAxisSpeed", NT_WINDOW_BACKGROUND_SET_SECOND_AXIS, second_axis_speed, nt_scene_number)
    SET(options, o, "starDensity", NT_WINDOW_BACKGROUND_SET_STAR_DENSITY, star_density, nt_scene_number)
#undef SET
    po.hue_offset = nt_scene_number(nt_scene_member(p, "hueOffset"));
    o.gradient_phase = nt_scene_number(nt_scene_member(options, "gradientPhase"));
    o.sampling = (NtWindowBackgroundSampling)nt_scene_choice(nt_scene_member(options, "sampling"));
    o.stars = (NtWindowBackgroundStars)nt_scene_choice(nt_scene_member(options, "stars"));
    o.variant = (NtWindowBackgroundVariant)nt_scene_choice(nt_scene_member(options, "variant"));
    o.cell_ink = (NtWindowBackgroundCellInk)nt_scene_choice(nt_scene_member(options, "cellInk"));
    NtWindowBackgroundInfo info;
    if (nt_window_background_info(nt_scene_choice(name), &info)) return nt_scene_context_fail(c, field, "Unknown window background");
    NtWindowPalette *palette = malloc(sizeof *palette);
    if (!palette) return NT_RESULT_ALLOCATION_FAILED;
    NtResult r = nt_window_palette_prepare(&po, palette);
    if (r) { free(palette); return nt_scene_context_fail(c, field, r == NT_RESULT_OUT_OF_RANGE ? "Palette option out of range" : "Invalid palette"); }
    o.palette = palette;
    void *memory;
    if (!(r = nt_scene_context_keep(c, nt_window_background_size_(), &memory))) {
        r = nt_window_background_init_(memory, info.name, &o);
        if (r) r = nt_scene_context_fail(c, field, r == NT_RESULT_OUT_OF_RANGE ? "Window background option out of range" : "Invalid window background");
    }
    free(palette);
    if (!r) *out = memory;
    return r;
}

static NtResult op_shade(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    const NtSceneArg sub = nt_scene_get(a, "subcells"), background = nt_scene_get(a, "background"), glass = nt_scene_get(a, "glass");
    const int routes = nt_scene_present(nt_scene_get(a, "shade")) + nt_scene_present(sub) + nt_scene_present(background) + nt_scene_present(glass);
    if (routes > 1) return nt_scene_context_fail(c, "shade", "Give one of shade, subcells, background and glass");
    if (!nt_scene_present(background) && nt_scene_present(nt_scene_get(a, "backgroundOptions")))
        return nt_scene_context_fail(c, "backgroundOptions", "backgroundOptions requires background");
    NtResult r = NT_RESULT_OK;
    NtShadeViewOptions o;
    memset(&o, 0, sizeof o);
    if (nt_scene_present(background)) {
        NtWindowBackground *b;
        if ((r = scene_window_background(c, "background", background, nt_scene_get(a, "backgroundOptions"), &b))) return r;
        o.shade = nt_window_background_shade;
        o.context = b;
    } else if (nt_scene_present(glass)) {
        /* The glass and copies of its lines, kept for this realization. */
        struct GlassKept { NtWindowGlass glass; char lines[4][256]; } *g;
        if ((r = nt_scene_context_keep(c, sizeof *g, (void **)&g))) return r;
        memset(g, 0, sizeof *g);
        const NtSceneArg lines = nt_scene_member(glass, "lines"), ink = nt_scene_member(glass, "ink");
        for (size_t i = 0; i < nt_scene_items(lines) && i < 4; i++) {
            const NtByteView t = nt_scene_text(nt_scene_item(lines, i));
            for (size_t k = 0; k < t.count; k++)
                if ((unsigned char)t.data[k] < 32 || (unsigned char)t.data[k] > 126) return nt_scene_context_fail(c, "glass", "Glass lines are printable ASCII");
            if (t.count >= sizeof g->lines[i]) return nt_scene_context_fail(c, "glass", "A glass line is longer than 255 characters");
            memcpy(g->lines[i], t.data, t.count);
            g->glass.lines[i] = (NtByteView){g->lines[i], t.count};
        }
        for (size_t i = 0; i < nt_scene_items(ink) && i < 4; i++) g->glass.ink[i] = nt_scene_color(nt_scene_item(ink, i));
        g->glass.color = nt_scene_color(nt_scene_member(glass, "color"));
        g->glass.alpha = nt_scene_number(nt_scene_member(glass, "alpha"));
        g->glass.indent = (int32_t)nt_scene_integer(nt_scene_member(glass, "indent"));
        o.shade = nt_window_glass_shade;
        o.context = &g->glass;
    } else {
        o.shade = (NtCellShade)function_of(c, nt_scene_get(a, "shade"), &o.context, &r);
    }
    o.subcells.layout = (NtSubcellLayout)nt_scene_choice(nt_scene_member(sub, "layout"));
    o.subcells.sample = (NtSubcellSample)function_of(c, nt_scene_member(sub, "sample"), &o.subcells.sample_context, &r);
    o.subcells.threshold = (NtSubcellThreshold)function_of(c, nt_scene_member(sub, "threshold"), &o.subcells.threshold_context, &r);
    o.subcells.ink = nt_scene_color(nt_scene_member(sub, "ink"));
    o.subcells.paper = nt_scene_color(nt_scene_member(sub, "paper"));
    o.region = cell_rect_of(nt_scene_get(a, "region"));
    o.repaint_us = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "repaintUs"));
    o.preferred = cells_of(nt_scene_get(a, "preferred"));
    if (r) return r;
    if (!o.shade && !o.subcells.sample) return nt_scene_context_fail(c, "shade", "A shade, a subcell sample, a background or glass is required");
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_shade_view_set(nt_scene_context_tree(c), node, &o);
    NtNodeId out;
    return place(c, nt_shade_view_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), &o, &out), &out);
}

/* ---- keys ---- */

static const char *const key_names[] = {"escape", "enter", "tab", "backspace", "insert", "delete", "home", "end", "page-up",
                                        "page-down", "up", "down", "left", "right", "f1", "f2", "f3", "f4", "f5", "f6", "f7",
                                        "f8", "f9", "f10", "f11", "f12"};
#define MODIFIERS "shift alt control super hyper meta caps-lock num-lock"

/* A key: one of the names above, or a single character's scalar. */
uint32_t scene_key_of(NtByteView k)
{
    for (size_t i = 0; i < sizeof key_names / sizeof *key_names; i++)
        if (k.count == strlen(key_names[i]) && !memcmp(k.data, key_names[i], k.count)) return NT_KEY_ESCAPE + (uint32_t)i;
    const unsigned char *b = (const unsigned char *)k.data;
    if (k.count == 1) return b[0];
    if (k.count == 2) return ((b[0] & 31u) << 6) | (b[1] & 63u);
    if (k.count == 3) return ((b[0] & 15u) << 12) | ((b[1] & 63u) << 6) | (b[2] & 63u);
    if (k.count == 4) return ((b[0] & 7u) << 18) | ((b[1] & 63u) << 12) | ((b[2] & 63u) << 6) | (b[3] & 63u);
    return 0;
}
static uint32_t key_of(NtSceneArg arg) { return scene_key_of(nt_scene_text(arg)); }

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
    FLD("readyUs", NT_SCENE_INTEGER, B, 0, (double)SCENE_LAST_US, NULL, NULL, NULL),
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
                 place(c, nt_status_area_mount(tree, nt_scene_context_parent(c), mount_of(c, a, true), &o, &node), &node);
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
#define UNIT(n, help) FLD(n, NT_SCENE_NUMBER, B, 0, 1, NULL, NULL, help)
static const NtSceneField prompt_twinkle_fields[] = {
    FLD("shape", NT_SCENE_CHOICE, 0, 0, 0, "none sine pulse envelope", NULL, "How brightness varies with time; none is a steady light."),
    FLD("periodUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, "The shortest period."),
    FLD("periodRangeUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, "Each light adds its own share of this to its period."),
    UNIT("floor", "Brightness at rest."), UNIT("peak", "Brightness at the top; zero is 1."),
    FLD("exponent", NT_SCENE_NUMBER, B, 0, 1024, NULL, NULL, "Pulse: how brief the flare is; zero is 8."),
    UNIT("duty", "Envelope: the share of the period spent lit; zero is 0.5."), UNIT("attack", "Envelope: the share of the lit time spent rising; zero is 0.35."),
};
static const NtSceneField prompt_stars_fields[] = {
    FLD("seed", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, NULL), UNIT("density", "The share of cells holding a star; zero is 0.03."),
    FLD("glyphs", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, "One character per kind of star."),
    {.name = "palette", .type = NT_SCENE_COLOR, .flags = NT_SCENE_LIST, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = "A star takes one of these.", .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 256, .property = 0},
    FLD("color", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, NULL), UNIT("alpha", "Scales every star; zero is 1."), OBJ("twinkle", prompt_twinkle_fields, NULL),
};
static const NtSceneField prompt_origin_items[] = {
    FLD("x", NT_SCENE_INTEGER, B, -2147483647.0, 2147483647.0, NULL, NULL, NULL), FLD("y", NT_SCENE_INTEGER, B, -2147483647.0, 2147483647.0, NULL, NULL, NULL),
};

/* The stock prompt materials, in nt_prompt_material_info order
 * (tests/consumer/prompt_material.c checks the two agree). */
#define PROMPT_LOOKS \
    "black-creme lavender-hush sage-embers liquid-linen diagonal-silk tidepool iris dusk-plasma nebula " \
    "chromatic-type quiet-machinery small-pocket pearl-signal split-light braille-field plasma-360"
/* NtPromptMaterial.captions, in NtPromptMaterialCaption order (menu is the six MENU captions). */
static const char *const LOOK_CAPTIONS[] = {"mark", "title", "above", "below", "footer", "heading", "collection", "menu", "signal",
                                           "unit", "rail", "graph", "closing", "modalTitle", "modalLine", "modalButtons",
                                           "ribbonTitle", "ribbonFooter", "scopeTitle", "scopeLine", "scopeValue"};
#define CAPTION_FIELD(n, help) FLD(n, NT_SCENE_STRING, 0, 0, 0, NULL, NULL, help)
static const NtSceneField look_caption_fields[] = {
    CAPTION_FIELD("mark", "Before the input row."), CAPTION_FIELD("title", "Prompt layout: the top line."),
    CAPTION_FIELD("above", "Prompt layout: two rows above the input row."), CAPTION_FIELD("below", "Prompt layout: two rows below it."),
    CAPTION_FIELD("footer", "Prompt layout: the bottom line."), CAPTION_FIELD("heading", "Controls: on the frame."),
    CAPTION_FIELD("collection", "Controls: over the menu."),
    {.name = "menu", .type = NT_SCENE_STRING, .flags = NT_SCENE_LIST, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL,
     .help = "Controls: the six menu rows.", .fields = NULL, .field_count = 0, .min_items = 6, .max_items = 6, .property = 0},
    CAPTION_FIELD("signal", "Controls: over the value's bar."), CAPTION_FIELD("unit", "Controls: after the value."),
    CAPTION_FIELD("rail", "Controls: over the rail."), CAPTION_FIELD("graph", "Controls: over the graph."),
    CAPTION_FIELD("closing", "Controls: on the bottom frame."), CAPTION_FIELD("modalTitle", NULL), CAPTION_FIELD("modalLine", NULL),
    CAPTION_FIELD("modalButtons", NULL), CAPTION_FIELD("ribbonTitle", NULL), CAPTION_FIELD("ribbonFooter", NULL),
    CAPTION_FIELD("scopeTitle", NULL), CAPTION_FIELD("scopeLine", NULL), CAPTION_FIELD("scopeValue", "Scope: before the value."),
};
#undef CAPTION_FIELD
#define PERMILLE(n, help) FLD(n, NT_SCENE_INTEGER, B, 0, 1000, NULL, NULL, help)
#define DEGREES(n, help) FLD(n, NT_SCENE_INTEGER, B, -360000, 360000, NULL, NULL, help)
/* NtPromptMaterial; an absent member keeps the look's own. */
static const NtSceneField look_fields[] = {
    FLD("effect", NT_SCENE_CHOICE, 0, 0, 0, "solid linear diagonal wave rotation plasma", NULL, "The field's formula."),
    FLD("color", NT_SCENE_CHOICE, 0, 0, 0, "palette hue-wheel rgb-sine", NULL, "How the field's value becomes a color."),
    FLD("pixels", NT_SCENE_CHOICE, 0, 0, 0, "cell upper-half left-half shade braille", NULL, "How a cell shows the field."),
    FLD("layout", NT_SCENE_CHOICE, 0, 0, 0, "field prompt controls ribbon scope", NULL,
        "What surrounds the field; field and scope have no input row."),
    FLD("seed", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, NULL),
    TUP("origin", prompt_origin_items, 0, 0, 0, "[x, y] cells the field and stars are shifted by."),
    FLD("periodMs", NT_SCENE_INTEGER, B, 1, 86400000, NULL, NULL, "One turn of the field's phase."),
    DEGREES("phase", NULL), DEGREES("angle", "The diagonal's angle."),
    FLD("scale", NT_SCENE_INTEGER, B, 1, 65536, NULL, NULL, "Cells one turn of the field spans."),
    FLD("aspect", NT_SCENE_INTEGER, B, 1, 100000, NULL, NULL, "Thousandths of a column a row counts as."),
    FLD("waveAmplitude", NT_SCENE_INTEGER, B, 0, 100000, NULL, NULL, NULL), DEGREES("baseHue", NULL),
    PERMILLE("saturation", NULL), PERMILLE("brightness", "How far the field mixes over base."), PERMILLE("grain", NULL),
    {.name = "palette", .type = NT_SCENE_COLOR, .flags = NT_SCENE_LIST, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL,
     .help = "The palette's stops.", .fields = NULL, .field_count = 0, .min_items = 1, .max_items = NT_PROMPT_MATERIAL_COLORS, .property = 0},
    FLD("bands", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, "Rows fall off from the focus row, as in the stock looks drawn around a prompt."),
    FLD("focusRow", NT_SCENE_INTEGER, B, -1, 1000000, NULL, NULL, "-1 is the middle row."),
    FLD("rowSpeed", NT_SCENE_INTEGER, B, 1, 1000000, NULL, NULL, "Thousandths of the speed each row away keeps."),
    PERMILLE("rowSaturation", NULL), PERMILLE("rowBrightness", NULL),
    FLD("stars", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL), PERMILLE("starDensity", "Thousandths of cells holding a star."),
    FLD("starGlyphs", NT_SCENE_CHOICE, 0, 0, 0, "mixed braille punctuation math custom", NULL, NULL),
    FLD("glyphs", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, "The custom star glyphs, one character each (at most 32)."),
    FLD("starPeriodMs", NT_SCENE_INTEGER, B, 1, 1000000, NULL, NULL, NULL),
    FLD("starPeriodRangeMs", NT_SCENE_INTEGER, B, 0, 1000000, NULL, NULL, NULL),
    PERMILLE("starDuty", NULL), PERMILLE("starAttack", NULL), PERMILLE("starFloor", NULL), PERMILLE("starPeak", NULL),
    {.name = "starPalette", .type = NT_SCENE_COLOR, .flags = NT_SCENE_LIST, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL,
     .help = "A star takes one of these.", .fields = NULL, .field_count = 0, .min_items = 1, .max_items = NT_PROMPT_MATERIAL_COLORS, .property = 0},
    FLD("foreground", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, "Text and labels."), FLD("base", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, "The paper."),
    DEGREES("hueStep", "Degrees of hue from one index to the next."), DEGREES("hueSpeed", "Degrees of hue a second."),
    PERMILLE("hueSaturation", NULL), PERMILLE("hueBrightness", NULL), PERMILLE("textScrim", NULL),
    FLD("cursor", NT_SCENE_CHOICE, 0, 0, 0, "block underline bar orbit", NULL, NULL),
    FLD("motion", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, "False holds every clock at zero."),
    FLD("border", NT_SCENE_CHOICE, 0, 0, 0, "rounded square double heavy", NULL, NULL),
    FLD("selection", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, "The lit menu row of the controls layout."),
    FLD("value", NT_SCENE_INTEGER, B, 0, 1000000, NULL, NULL, "The live value, thousandths of a bar."),
    FLD("modal", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, "Dim the controls layout under a modal panel."),
    OBJ("captions", look_caption_fields, "The layout's text; an empty caption draws nothing."),
    {.name = "fieldPaint", .type = NT_SCENE_RESOURCE, .flags = 0, .minimum = 0, .maximum = 0, .choices = "paint", .fallback = NULL,
     .help = "Any paint as the field, in place of the effect.", .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
};
#undef PERMILLE
#undef DEGREES

/* The look the element names, with its options applied. */
static NtResult look_of(NtSceneContext *c, const NtSceneArgs *a, NtPromptMaterial *m)
{
    NtPromptMaterialInfo info;
    if (nt_prompt_material_info(nt_scene_choice(nt_scene_get(a, "look")), &info) || nt_prompt_material_stock(info.name, m))
        return nt_scene_context_fail(c, "look", "Unknown look");
    const NtSceneArg o = nt_scene_get(a, "lookOptions");
#define HAS(n) nt_scene_present(nt_scene_member(o, n))
#define INT(n) nt_scene_integer(nt_scene_member(o, n))
#define SET_INT(n, member, type) if (HAS(n)) m->member = (type)INT(n);
#define SET_CHOICE(n, member, type) if (HAS(n)) m->member = (type)nt_scene_choice(nt_scene_member(o, n));
#define SET_BOOL(n, member) if (HAS(n)) m->member = nt_scene_bool(nt_scene_member(o, n));
#define SET_COLOR(n, member) if (HAS(n)) m->member = nt_scene_color(nt_scene_member(o, n));
    SET_CHOICE("effect", effect, NtPromptMaterialEffect) SET_CHOICE("color", color, NtPromptMaterialColor)
    SET_CHOICE("pixels", pixels, NtPromptMaterialPixels) SET_CHOICE("layout", layout, NtPromptMaterialLayout)
    SET_INT("seed", seed, uint32_t)
    if (HAS("origin")) {
        m->origin_x = (int32_t)nt_scene_integer(nt_scene_item(nt_scene_member(o, "origin"), 0));
        m->origin_y = (int32_t)nt_scene_integer(nt_scene_item(nt_scene_member(o, "origin"), 1));
    }
    SET_INT("periodMs", period_ms, uint32_t) SET_INT("phase", phase, int32_t) SET_INT("angle", angle, int32_t)
    SET_INT("scale", scale, int32_t) SET_INT("aspect", aspect, int32_t) SET_INT("waveAmplitude", wave_amplitude, int32_t)
    SET_INT("baseHue", base_hue, int32_t) SET_INT("saturation", saturation, int32_t) SET_INT("brightness", brightness, int32_t)
    SET_INT("grain", grain, int32_t) SET_BOOL("bands", bands) SET_INT("focusRow", focus_row, int32_t)
    SET_INT("rowSpeed", row_speed, int32_t) SET_INT("rowSaturation", row_saturation, int32_t)
    SET_INT("rowBrightness", row_brightness, int32_t) SET_BOOL("stars", stars) SET_INT("starDensity", star_density, int32_t)
    SET_CHOICE("starGlyphs", star_glyphs, NtPromptMaterialStarGlyphs) SET_INT("starPeriodMs", star_period_ms, uint32_t)
    SET_INT("starPeriodRangeMs", star_period_range_ms, uint32_t) SET_INT("starDuty", star_duty, int32_t)
    SET_INT("starAttack", star_attack, int32_t) SET_INT("starFloor", star_floor, int32_t) SET_INT("starPeak", star_peak, int32_t)
    SET_COLOR("foreground", foreground) SET_COLOR("base", base) SET_INT("hueStep", hue_step, int32_t)
    SET_INT("hueSpeed", hue_speed, int32_t) SET_INT("hueSaturation", hue_saturation, int32_t)
    SET_INT("hueBrightness", hue_brightness, int32_t) SET_INT("textScrim", text_scrim, int32_t)
    SET_CHOICE("cursor", cursor, NtPromptMaterialCursor) SET_BOOL("motion", motion)
    SET_INT("selection", selection, uint32_t) SET_INT("value", value, int32_t) SET_BOOL("modal", modal)
    if (HAS("border")) {
        static const NtBorderStyle borders[] = {NT_BORDER_ROUNDED, NT_BORDER_SQUARE, NT_BORDER_DOUBLE, NT_BORDER_HEAVY};
        m->border = borders[nt_scene_choice(nt_scene_member(o, "border")) % 4];
    }
    const NtSceneArg palette = nt_scene_member(o, "palette"), stars = nt_scene_member(o, "starPalette");
    if (nt_scene_items(palette)) {
        m->palette_count = (uint32_t)nt_scene_items(palette);
        for (uint32_t i = 0; i < m->palette_count && i < NT_PROMPT_MATERIAL_COLORS; i++) m->palette[i] = nt_scene_color(nt_scene_item(palette, i));
    }
    if (nt_scene_items(stars)) {
        m->star_palette_count = (uint32_t)nt_scene_items(stars);
        for (uint32_t i = 0; i < m->star_palette_count && i < NT_PROMPT_MATERIAL_COLORS; i++)
            m->star_palette[i] = nt_scene_color(nt_scene_item(stars, i));
    }
    if (HAS("glyphs")) {
        const NtByteView kinds = nt_scene_text(nt_scene_member(o, "glyphs"));
        uint32_t n = 0;
        for (size_t at = 0; at < kinds.count; n++) {
            uint32_t scalar;
            if (n == NT_PROMPT_MATERIAL_GLYPHS || nt_utf8_decode(kinds, &at, &scalar) || scalar < 32)
                return nt_scene_context_fail(c, "lookOptions", "glyphs holds more than 32 characters or one that cannot be drawn");
            m->glyphs[n] = scalar;
        }
        m->glyph_count = n;
    }
    const NtSceneArg captions = nt_scene_member(o, "captions");
    for (size_t i = 0, k = 0; i < COUNT(LOOK_CAPTIONS); i++) {
        const NtSceneArg caption = nt_scene_member(captions, LOOK_CAPTIONS[i]);
        const size_t span = i == NT_PROMPT_CAPTION_MENU ? 6 : 1;
        if (nt_scene_present(caption))
            for (size_t j = 0; j < span; j++)
                m->captions[k + j] = nt_scene_text(span > 1 ? nt_scene_item(caption, j) : caption);
        k += span;
    }
    NtResult r = NT_RESULT_OK;
    if (HAS("fieldPaint") && (r = scene_paint_of(c, nt_scene_member(o, "fieldPaint"), &m->paint))) return r;
#undef HAS
#undef INT
#undef SET_INT
#undef SET_CHOICE
#undef SET_BOOL
#undef SET_COLOR
    return nt_prompt_material_valid(m) ? NT_RESULT_OK : nt_scene_context_fail(c, "lookOptions", "Look option out of range");
}

static NtResult prompt_stars_of(NtSceneContext *c, NtSceneArg o, const NtCellStars **out)
{
    NtCellStars *stars;
    NtResult r = nt_scene_context_keep(c, sizeof *stars, (void **)&stars);
    if (r) return r;
    const NtSceneArg t = nt_scene_member(o, "twinkle"), palette = nt_scene_member(o, "palette");
    *stars = (NtCellStars){.seed = (uint32_t)nt_scene_integer(nt_scene_member(o, "seed")), .density = nt_scene_number(nt_scene_member(o, "density")),
                           .color = nt_scene_color(nt_scene_member(o, "color")), .alpha = nt_scene_number(nt_scene_member(o, "alpha")),
                           .twinkle = {.shape = (NtTwinkleShape)nt_scene_choice(nt_scene_member(t, "shape")), .period_us = (NtTimeUs)nt_scene_integer(nt_scene_member(t, "periodUs")),
                                       .period_range_us = (NtTimeUs)nt_scene_integer(nt_scene_member(t, "periodRangeUs")), .floor = nt_scene_number(nt_scene_member(t, "floor")),
                                       .peak = nt_scene_number(nt_scene_member(t, "peak")), .exponent = nt_scene_number(nt_scene_member(t, "exponent")),
                                       .duty = nt_scene_number(nt_scene_member(t, "duty")), .attack = nt_scene_number(nt_scene_member(t, "attack"))}};
    const size_t colors = nt_scene_items(palette);
    if (colors) {
        NtRgba *list;
        if ((r = nt_scene_context_keep(c, colors * sizeof *list, (void **)&list))) return r;
        for (size_t i = 0; i < colors; i++) list[i] = nt_scene_color(nt_scene_item(palette, i));
        stars->palette = list;
        stars->palette_count = colors;
    }
    const NtByteView kinds = nt_scene_text(nt_scene_member(o, "glyphs"));
    if (kinds.count) {
        uint32_t *scalars;
        if ((r = nt_scene_context_keep(c, kinds.count * sizeof *scalars, (void **)&scalars))) return r;
        size_t n = 0;
        for (size_t offset = 0; offset < kinds.count; n++)
            if (nt_utf8_decode(kinds, &offset, &scalars[n]) || scalars[n] < 32) return nt_scene_context_fail(c, "stars", "glyphs holds a character that cannot be drawn");
        stars->glyphs = scalars;
        stars->glyph_count = n;
    }
    *out = stars;
    return NT_RESULT_OK;
}

static const NtSceneField prompt_fields[] = {
    FLD("text", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, "Initial document, used when the element is created."),
    FLD("lines", NT_SCENE_CHOICE, 0, 0, 0, "multiline single-line", NULL, NULL), FLD("readOnly", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    LST("keys", scene_binding_fields, 0, 4096, "Editor key bindings. Absent selects the conventional map (nt_editor_stock_keys); an empty list enables none."),
    FLD("flow", NT_SCENE_CHOICE, 0, 0, 0, "marquee grow grow-words", NULL, NULL), FLD("unit", NT_SCENE_CHOICE, 0, 0, 0, "cluster scalar", NULL, NULL),
    FLD("bareMarks", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, "Under the scalar unit, store a lone combining mark without its dotted circle."),
    {.name = "fillPaint", .type = NT_SCENE_RESOURCE, .flags = 0, .minimum = 0, .maximum = 0, .choices = "paint", .fallback = NULL, .help = "The field behind the prompt, cell by cell, in place of the fill color.", .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
    {.name = "selectionPaint", .type = NT_SCENE_RESOURCE, .flags = 0, .minimum = 0, .maximum = 0, .choices = "paint", .fallback = NULL, .help = "The selection, in place of its color.", .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
    {.name = "inkPaint", .type = NT_SCENE_RESOURCE, .flags = 0, .minimum = 0, .maximum = 0, .choices = "paint", .fallback = NULL, .help = "The text ink, character by character.", .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
    FLD("fillIndexRows", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, "Sample the fill paint at an index equal to each row's distance from the caret's row."),
    FLD("inkIndex", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, NULL),
    FLD("inkIndexStep", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, "Character n samples the ink paint at inkIndex + inkIndexStep * n."),
    OBJ("stars", prompt_stars_fields, "Stock twinkling cells over the fill and beneath the text."),
    TUP("paintOrigin", prompt_origin_items, 0, 0, 0, "[x, y] of the prompt's (0, 0) in the paints' space."),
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
    {.name = "look", .type = NT_SCENE_CHOICE, .flags = NT_SCENE_NULLABLE, .minimum = 0, .maximum = 0, .choices = PROMPT_LOOKS, .fallback = NULL,
     .help = "A stock prompt material (<nocturne/prompt_material.h>) drawn over the whole element: its field, stars, layout, "
             "input row and cursor (nt_prompt_surface_mount). With a look only text, lines, readOnly, keys, caret, modal, "
             "effects, submitOnEnter and draft apply; text defaults to the look's own.",
     .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
    {.name = "lookOptions", .type = NT_SCENE_OBJECT, .flags = NT_SCENE_NULLABLE, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL,
     .help = "Members of the look to change.", .fields = look_fields, .field_count = COUNT(look_fields), .min_items = 0, .max_items = 0, .property = 0},
};

typedef struct PromptMemory {
    NtScene *scene;
    Instances modal_instances;
    NtEditor *editor;
    NtModalEditor *modal;
    NtModalMode *modes;
    NtModalBinding *bindings;
    char *modal_json, *draft_json;
    bool look;                  /* The node is a prompt surface. */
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

/* The prompt fields a look draws itself. */
static const char *const LOOK_DRAWS[] = {
    "flow", "unit", "bareMarks", "fillPaint", "selectionPaint", "inkPaint", "fillIndexRows", "inkIndex", "inkIndexStep", "stars",
    "paintOrigin", "minRows", "maxRows", "extraRows", "sizeByTextRows", "overhangRows", "insets", "fill", "fillMix", "framed",
    "border", "borderInk", "labels", "gutter", "prefix", "prefixInk", "textInk", "textScrim", "textMix", "show", "center",
    "newline", "ink", "selection", "selectionAbove", "repaintUs"};

/* Element ops have no separate check pass: op_prompt runs this first. */
static NtResult check_prompt(NtSceneContext *c, const NtSceneArgs *a)
{
    const bool look = nt_scene_present(nt_scene_get(a, "look"));
    if (!look && nt_scene_present(nt_scene_get(a, "lookOptions")))
        return nt_scene_context_fail(c, "lookOptions", "lookOptions requires look");
    for (size_t i = 0; look && i < COUNT(LOOK_DRAWS); i++)
        if (nt_scene_present(nt_scene_get(a, LOOK_DRAWS[i])))
            return nt_scene_context_fail(c, LOOK_DRAWS[i], "A look draws this itself: change the look in lookOptions, or drop look");
    return NT_RESULT_OK;
}

/* What the document gives a look's input row. */
typedef struct LookRow { const NtPromptOptions *given; bool caret, effects; } LookRow;
static NtResult look_row(void *user, NtPromptOptions *o)
{
    const LookRow *row = user;
    if (row->caret) o->caret = row->given->caret;
    if (row->effects) o->effects = row->given->effects;
    o->modal = row->given->modal;
    o->submit_on_enter = row->given->submit_on_enter;
    return NT_RESULT_OK;
}

/* The node drafts, effects and saved state go through: the prompt, or a
 * look's input row (zero when its layout has none). */
static NtNodeId prompt_node(NtSceneContext *c, const PromptMemory *p)
{
    NtNodeId node = nt_scene_context_node(c), row = {0};
    if (!p->look || !node.tree) return node;
    return nt_prompt_surface_row(nt_scene_context_tree(c), node, &row) ? (NtNodeId){0} : row;
}

static NtResult op_prompt(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    PromptMemory *p;
    NtResult r = check_prompt(c, a);
    if (r || (r = nt_scene_context_memory(c, sizeof *p, prompt_release, (void **)&p))) return r;
    const bool look = nt_scene_present(nt_scene_get(a, "look"));
    NtPromptMaterial material;
    if (look && (r = look_of(c, a, &material))) return r;
    if (!p->editor) {
        const NtEditorOptions eo = {.lines = (NtEditorLineMode)nt_scene_choice(nt_scene_get(a, "lines")), .read_only = nt_scene_bool(nt_scene_get(a, "readOnly"))};
        const NtByteView text = look && !nt_scene_present(nt_scene_get(a, "text")) ? material.text : nt_scene_text(nt_scene_get(a, "text"));
        if (nt_editor_create(NULL, text, &eo, &p->editor))
            return nt_scene_context_fail(c, "text", "Editor rejected its document");
        if (nt_editor_set_undo_limit(p->editor, NT_SCENE_UNDO_RECORDS))
            return nt_scene_context_fail(c, "text", "Editor could not keep an undo history");
        /* A look shows the text before the caret: open with it all shown. */
        if (look) {
            const NtCaret end = {.offset = text.count, .affinity = NT_CARET_LEADING};
            (void)nt_editor_set_selection(p->editor, (NtEditorSelection){.anchor = end, .active = end});
        }
    }
    NtPromptOptions o = nt_prompt_options_default();
    if ((r = scene_keys_of(c, nt_scene_get(a, "keys"), &o.keys))) return r;
    o.editor = p->editor;
    o.flow = (NtPromptFlow)nt_scene_choice(nt_scene_get(a, "flow"));
    o.unit = (NtPromptUnit)nt_scene_choice(nt_scene_get(a, "unit"));
    o.bare_marks = nt_scene_bool(nt_scene_get(a, "bareMarks"));
    if ((r = scene_paint_of(c, nt_scene_get(a, "fillPaint"), &o.fill_paint)) || (r = scene_paint_of(c, nt_scene_get(a, "selectionPaint"), &o.selection_paint)) ||
        (r = scene_paint_of(c, nt_scene_get(a, "inkPaint"), &o.ink_paint))) return r;
    o.fill_index_rows = nt_scene_bool(nt_scene_get(a, "fillIndexRows"));
    o.ink_index = nt_scene_number(nt_scene_get(a, "inkIndex"));
    o.ink_index_step = nt_scene_number(nt_scene_get(a, "inkIndexStep"));
    o.paint_origin = (NtCellPoint){(int32_t)nt_scene_integer(nt_scene_item(nt_scene_get(a, "paintOrigin"), 0)), (int32_t)nt_scene_integer(nt_scene_item(nt_scene_get(a, "paintOrigin"), 1))};
    if (nt_scene_present(nt_scene_get(a, "stars")) && (r = prompt_stars_of(c, nt_scene_get(a, "stars"), &o.stars))) return r;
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
    /* A prompt that gains or loses its look mounts again as the other component. */
    if (node.tree && p->look != look) {
        if ((r = nt_tree_remove(tree, node))) return r;
        node = (NtNodeId){0};
    }
    if (look) {
        const LookRow row = {&o, nt_scene_present(nt_scene_get(a, "caret")), nt_scene_present(nt_scene_get(a, "effects"))};
        const NtPromptSurfaceOptions so = {.material = material, .editor = p->editor, .keys = o.keys, .row = look_row, .row_user = (void *)&row};
        r = node.tree ? nt_prompt_surface_set(tree, node, &so) : place(c, nt_prompt_surface_mount(tree, nt_scene_context_parent(c), mount_of(c, a, false), &so, &node), &node);
    } else
        r = node.tree ? nt_prompt_set(tree, node, &o) : place(c, nt_prompt_mount(tree, nt_scene_context_parent(c), mount_of(c, a, true), &o, &node), &node);
    if (!r) p->look = look;
    char *draft_json = r ? NULL : json_text(nt_scene_get(a, "draft"));
    if (!r && draft_json && !same_text(draft_json, p->draft_json)) {
        const NtSceneArg d = nt_scene_get(a, "draft");
        const NtByteView text = nt_scene_text(nt_scene_member(d, "text"));
        const size_t caret = (size_t)nt_scene_integer(nt_scene_member(d, "caret"));
        const NtNodeId target = prompt_node(c, p);
        if (target.tree) r = nt_prompt_draft(tree, target, text, caret);
        else {
            /* A look without an input row still holds the document. */
            const NtByteView now = nt_text_bytes(nt_editor_text(p->editor));
            const NtCaret at = {.offset = caret, .affinity = NT_CARET_LEADING};
            r = caret > text.count ? NT_RESULT_OUT_OF_RANGE :
                nt_editor_replace(p->editor, (NtByteSpan){0, now.count}, text, (NtEditorSelection){.anchor = at, .active = at});
            if (!r) r = nt_tree_invalidate(tree, node, NT_INVALIDATE_PAINT);
        }
        /* A draft is the host replacing the document: undo does not reach back across it. */
        if (!r) r = nt_scene_forget_undo(p->editor);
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
    PromptMemory *p;
    NtResult r = nt_scene_context_memory(c, sizeof *p, prompt_release, (void **)&p);
    if (r) return r;
    const NtNodeId node = prompt_node(c, p);
    if (!node.tree) return NT_RESULT_OK;
    r = nt_prompt_input_effects(nt_scene_context_tree(c), node, records, 64, &count);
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
    if (!r) r = nt_scene_forget_undo(p->editor);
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
    return place(c, nt_modal_stack_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), &node), &node);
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
    return place(c, nt_window_chrome_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, true), &o, &out), &out);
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
    FLD("startUs", NT_SCENE_INTEGER, B, 0, (double)SCENE_LAST_US, NULL, NULL, NULL), FLD("periodUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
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
    return place(c, nt_particle_view_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), &o, &out), &out);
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
    return place(c, nt_particle_effect_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), &o, &out), &out);
}

/* ---- panel meshes ---- */

/* The stock window transitions, in nt_window_transition_info order
 * (tests/consumer/window_transition.c checks the two agree). */
#define WINDOW_TRANSITIONS \
    "glass-dissolve elastic-pop lamp-genie scroll-up scroll-down rail-left rail-right rail-top rail-bottom " \
    "center-aperture northwest-aperture northeast-aperture southwest-aperture southeast-aperture circular-iris " \
    "shard-burst concertina portal-fold orbital-bloom venetian ribbon-unfurl silk-dissolve center-bloom " \
    "northwest-bloom northeast-bloom southwest-bloom southeast-bloom circle-bloom reel-up reel-down pocket-left " \
    "pocket-right pocket-top pocket-bottom spring-pop ribbon-genie fragment-scatter accordion-fold origami " \
    "vortex-fold ribbon-unspool petal-bloom gravity-well"
static const NtSceneField world_xyz[] = {
    FLD("x", NT_SCENE_NUMBER, B, -1e9, 1e9, NULL, NULL, NULL), FLD("y", NT_SCENE_NUMBER, B, -1e9, 1e9, NULL, NULL, NULL),
    FLD("z", NT_SCENE_NUMBER, B, -1e9, 1e9, NULL, NULL, NULL),
};
static const NtSceneField window_camera_fields[] = {
    TUP("position", world_xyz, 0, 0, 0, "World units; absent is (0, 0, 40)."),
    FLD("yaw", NT_SCENE_NUMBER, B, -1e9, 1e9, NULL, NULL, "Degrees."), FLD("pitch", NT_SCENE_NUMBER, B, -1e9, 1e9, NULL, NULL, NULL),
    FLD("roll", NT_SCENE_NUMBER, B, -1e9, 1e9, NULL, NULL, NULL),
    FLD("fov", NT_SCENE_NUMBER, B, 0, 179, NULL, "60", "Degrees; zero is the stock camera."),
    FLD("near", NT_SCENE_NUMBER, B, 0, 1e9, NULL, NULL, "Absent or zero: 0.1."), FLD("far", NT_SCENE_NUMBER, B, 0, 1e12, NULL, NULL, "Absent or zero: 1000."),
    FLD("projection", NT_SCENE_CHOICE, 0, 0, 0, "vertical horizontal", NULL, "NtWindowProjection: the field of view across the height or the width."),
    FLD("exact", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, "horizontal: nt_sin, nt_cos and nt_tan instead of the series."),
    OBJ("screen", size_fields, "The screen it projects onto, view-local; absent is the viewport's size."),
};
/* NtWindowTransitionOptions of a NATIVE or SOURCE transition, and its clock. */
static const NtSceneField window_transition_fields[] = {
    FLD("seed", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, "2030", NULL),
    FLD("geometry", NT_SCENE_CHOICE, 0, 0, 0, "native source", NULL, "NtWindowGeometry: the family of formulas and the mesh."),
    FLD("phase", NT_SCENE_CHOICE, 0, 0, 0, "enter exit", NULL, NULL),
    FLD("durationUs", NT_SCENE_INTEGER, B, 1, 60000000, NULL, "1000000", "The element's clock (microseconds) runs the transition over this long, smoothstep eased."),
    FLD("repeatUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, "The clock starts over this often; absent or zero never."),
    FLD("visibility", NT_SCENE_NUMBER, B, 0, 1, NULL, NULL, "Holds the window at this visibility instead of the clock."),
    FLD("shape", NT_SCENE_CHOICE, 0, 0, 0, "rectangle rounded ellipse hexagon diamond capsule ticket squircle petal wave", NULL, NULL),
    FLD("width", NT_SCENE_NUMBER, B, 0, 2147483647.0, NULL, NULL, "World units; absent or zero: 30."),
    FLD("height", NT_SCENE_NUMBER, B, 0, 2147483647.0, NULL, NULL, "World units; absent or zero: 14."),
    FLD("overshoot", NT_SCENE_NUMBER, B, 0, 3, NULL, NULL, "Absent: 0.18."), FLD("bend", NT_SCENE_NUMBER, B, -100, 100, NULL, NULL, "Absent: 9."),
    FLD("scatter", NT_SCENE_NUMBER, B, 0, 500, NULL, NULL, "Absent: 32."),
    FLD("anchorX", NT_SCENE_NUMBER, B, -10, 10, NULL, NULL, "Absent: 0.5."), FLD("anchorY", NT_SCENE_NUMBER, B, -10, 10, NULL, NULL, "Absent: 1.15."),
    FLD("folds", NT_SCENE_INTEGER, B, 0, 64, NULL, NULL, "Absent or zero: 6."), FLD("alpha", NT_SCENE_NUMBER, B, 0, 1, NULL, NULL, "Absent: 0.8."),
    TUP("position", world_xyz, 0, 0, 0, "The window's centre in world units."),
    FLD("yaw", NT_SCENE_NUMBER, B, -1e9, 1e9, NULL, NULL, "Degrees."), FLD("pitch", NT_SCENE_NUMBER, B, -1e9, 1e9, NULL, NULL, NULL),
    FLD("roll", NT_SCENE_NUMBER, B, -1e9, 1e9, NULL, NULL, NULL),
    OBJ("camera", window_camera_fields, "Absent is the stock camera."),
};
static const NtSceneField panel_mesh_item_fields[] = {
    {.name = "source", .type = NT_SCENE_RESOURCE, .flags = NT_SCENE_REQUIRED, .minimum = 0, .maximum = 0, .choices = "frame", .fallback = NULL, .help = "The texture frame.", .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
    OBJ("region", cell_rect_fields, "Source crop."), OBJ("viewport", cell_rect_fields, "View-local clip."),
    FLD("columns", NT_SCENE_INTEGER, B, 1, 4096, NULL, "1", NULL), FLD("rows", NT_SCENE_INTEGER, B, 1, 4096, NULL, "1", NULL),
    FLD("seam", NT_SCENE_NUMBER, B, 0, 0.5, NULL, NULL, NULL),
    CBK("formula", "panel-mesh", 0, "Provider of place, shade and their contexts; give a formula or a transition."),
    {.name = "transition", .type = NT_SCENE_CHOICE, .flags = NT_SCENE_NULLABLE, .minimum = 0, .maximum = 0, .choices = WINDOW_TRANSITIONS,
     .fallback = NULL, .help = "A stock window transition (<nocturne/window_transition.h>) in place of formula: its place and blend, and its own grid "
                                     "(columns, rows and seam are the formula's).",
     .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
    OBJ("transitionOptions", window_transition_fields, "The transition's parameters, pose, camera and clock."),
    FLD("owner", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, NULL),
};
static const NtSceneField panel_mesh_fields[] = {
    LST("meshes", panel_mesh_item_fields, 0, 256, "Drawn in order."), FLD("depth", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, "Share one depth buffer."),
    FLD("depthTolerance", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, NULL),
    FLD("repaintUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL), OBJ("preferred", size_fields, NULL),
    FLD("clock", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, "Any value; an expression of time realizes the element at every settle."),
};

static NtVec3 world_of(NtSceneArg t)
{
    return (NtVec3){nt_scene_number(nt_scene_item(t, 0)), nt_scene_number(nt_scene_item(t, 1)), nt_scene_number(nt_scene_item(t, 2))};
}

/* The mesh of the stock window transition an item names, built in memory
 * kept for this realization, at the visibility of the element's clock. */
static NtResult transition_mesh(NtSceneContext *c, const NtSceneArgs *a, NtSceneArg m, NtPanelMesh *mesh)
{
    const NtSceneArg t = nt_scene_member(m, "transitionOptions"), cam = nt_scene_member(t, "camera");
    if (nt_scene_present(nt_scene_member(m, "formula")))
        return nt_scene_context_fail(c, "meshes", "A transition is the whole formula: give formula or transition, not both");
    NtWindowTransitionOptions o;
    memset(&o, 0, sizeof o);
#define SET_NUMBER(field, bit, member) \
    if (nt_scene_present(nt_scene_member(t, field))) { o.member = nt_scene_number(nt_scene_member(t, field)); o.set |= bit; }
    SET_NUMBER("overshoot", NT_WINDOW_TRANSITION_SET_OVERSHOOT, overshoot)
    SET_NUMBER("bend", NT_WINDOW_TRANSITION_SET_BEND, bend)
    SET_NUMBER("scatter", NT_WINDOW_TRANSITION_SET_SCATTER, scatter)
    SET_NUMBER("anchorX", NT_WINDOW_TRANSITION_SET_ANCHOR_X, anchor_x)
    SET_NUMBER("anchorY", NT_WINDOW_TRANSITION_SET_ANCHOR_Y, anchor_y)
    SET_NUMBER("alpha", NT_WINDOW_TRANSITION_SET_ALPHA, alpha)
#undef SET_NUMBER
    o.geometry = (NtWindowGeometry)nt_scene_choice(nt_scene_member(t, "geometry"));
    o.shape = (NtWindowShape)nt_scene_choice(nt_scene_member(t, "shape"));
    o.width = nt_scene_number(nt_scene_member(t, "width"));
    o.height = nt_scene_number(nt_scene_member(t, "height"));
    o.folds = (uint32_t)nt_scene_integer(nt_scene_member(t, "folds"));
    o.position = world_of(nt_scene_member(t, "position"));
    o.yaw = nt_scene_number(nt_scene_member(t, "yaw"));
    o.pitch = nt_scene_number(nt_scene_member(t, "pitch"));
    o.roll = nt_scene_number(nt_scene_member(t, "roll"));
    if (nt_scene_present(cam)) {
        const NtSceneArg at = nt_scene_member(cam, "position");
        o.camera = (NtWindowCamera){.position = nt_scene_present(at) ? world_of(at) : (NtVec3){0, 0, 40},
                                    .yaw = nt_scene_number(nt_scene_member(cam, "yaw")), .pitch = nt_scene_number(nt_scene_member(cam, "pitch")),
                                    .roll = nt_scene_number(nt_scene_member(cam, "roll")), .fov_degrees = nt_scene_number(nt_scene_member(cam, "fov")),
                                    /* fov's fallback is 60, so only an explicit zero selects the stock camera. */
                                    .near_plane = nt_scene_number(nt_scene_member(cam, "near")), .far_plane = nt_scene_number(nt_scene_member(cam, "far")),
                                    .projection = (NtWindowProjection)nt_scene_choice(nt_scene_member(cam, "projection")),
                                    .exact = nt_scene_bool(nt_scene_member(cam, "exact")), .screen = cells_of(nt_scene_member(cam, "screen"))};
    }
    double visibility;
    if (nt_scene_present(nt_scene_member(t, "visibility"))) visibility = nt_scene_number(nt_scene_member(t, "visibility"));
    else {
        /* An absent transitionOptions has no fallbacks to read: the stock second. */
        const double duration = nt_scene_present(t) ? (double)nt_scene_integer(nt_scene_member(t, "durationUs")) : 1000000;
        const double repeat = (double)nt_scene_integer(nt_scene_member(t, "repeatUs"));
        double clock = nt_scene_number(nt_scene_get(a, "clock"));
        if (repeat > 0 && clock == clock) clock -= floor(clock / repeat) * repeat;
        const double ratio = clock / duration;
        const double p = !(ratio > 0) ? 0 : ratio > 1 ? 1 : ratio, eased = p * p * (3 - 2 * p);
        visibility = nt_scene_choice(nt_scene_member(t, "phase")) == 1 ? 1 - eased : eased;
    }
    NtWindowTransitionInfo info;
    if (nt_window_transition_info(nt_scene_choice(nt_scene_member(m, "transition")), &info))
        return nt_scene_context_fail(c, "meshes", "Unknown window transition");
    void *memory;
    NtResult r = nt_scene_context_keep(c, nt_window_transition_size_(), &memory);
    if (r) return r;
    const uint32_t seed = nt_scene_present(t) ? (uint32_t)nt_scene_integer(nt_scene_member(t, "seed")) : 2030;
    r = nt_window_transition_init_(memory, info.name, seed, &o);
    if (r) return nt_scene_context_fail(c, "meshes", r == NT_RESULT_OUT_OF_RANGE ? "Window transition option out of range" : "Invalid window transition");
    return nt_window_transition_mesh(memory, visibility, mesh->source, mesh->region, mesh->viewport, mesh);
}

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
        const NtOwnerToken owner = meshes[i].owner;
        if (nt_scene_present(nt_scene_member(m, "transition"))) {
            if ((r = transition_mesh(c, a, m, &meshes[i]))) break;
            meshes[i].owner = owner;
        } else if (!nt_scene_present(nt_scene_member(m, "formula"))) {
            r = nt_scene_context_fail(c, "meshes", "A mesh needs a formula or a transition");
        } else {
            if (nt_scene_present(nt_scene_member(m, "transitionOptions")))
                r = nt_scene_context_fail(c, "meshes", "transitionOptions requires transition");
            else r = provide(c, nt_scene_member(m, "formula"), &meshes[i]);
        }
    }
    if (r) return r;
    const NtMeshViewOptions o = {.meshes = meshes, .count = n, .depth = nt_scene_bool(nt_scene_get(a, "depth")), .depth_tolerance = nt_scene_number(nt_scene_get(a, "depthTolerance")),
                                 .repaint_us = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "repaintUs")), .preferred = cells_of(nt_scene_get(a, "preferred"))};
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_mesh_view_set(nt_scene_context_tree(c), node, &o);
    NtNodeId out;
    return place(c, nt_mesh_view_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), &o, &out), &out);
}

#define EL(name_, help_, fields_, apply_, realizes_) \
    {.name = name_, .help = help_, .kind = NT_SCENE_OP_ELEMENT, .fields = fields_, .field_count = COUNT(fields_), .check = NULL, .apply = apply_, .user = NULL, .flags = 0, .realizes = realizes_, .save = NULL, .load = NULL, .collect = NULL}

/* ---- the widget looks (<nocturne/widget_look.h>) as stock callbacks ----
 * Each takes its record's members as params; absent ones are the stock's. */

static bool look_number(const NtJson *params, uint32_t at, const char *name, double *out)
{
    const uint32_t t = params ? nt_json_field(params, at, name) : NT_JSON_NONE;
    if (t == NT_JSON_NONE) return false;
    if (nt_json_token(params, t)->type != NT_JSON_NUMBER) { *out = NAN; return true; }
    *out = nt_json_token(params, t)->number;
    return true;
}

/* A colour param: 0xRRGGBB as a number, or "#rrggbb" as every other scene colour is written. */
static bool look_color(const NtJson *params, uint32_t at, const char *name, NtRgba *out)
{
    const uint32_t t = params ? nt_json_field(params, at, name) : NT_JSON_NONE;
    if (t != NT_JSON_NONE && nt_json_token(params, t)->type == NT_JSON_STRING) {
        char text[16];
        size_t length = 0;
        if (nt_json_string(params, t, text, sizeof text, &length) || length != 7 || text[0] != '#') return false;
        uint32_t c = 0;
        for (int k = 1; k < 7; ++k) {
            const char d = text[k];
            const int v = d >= '0' && d <= '9' ? d - '0' : d >= 'a' && d <= 'f' ? d - 'a' + 10 : d >= 'A' && d <= 'F' ? d - 'A' + 10 : -1;
            if (v < 0) return false;
            c = c << 4 | (uint32_t)v;
        }
        *out = (NtRgba){(uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c, 255};
        return true;
    }
    double v;
    if (!look_number(params, at, name, &v)) return true;
    if (!(v >= 0 && v <= 16777215) || v != (double)(uint32_t)v) return false;
    const uint32_t c = (uint32_t)v;
    *out = (NtRgba){(uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c, 255};
    return true;
}

/* An integer param within lo..hi, or false. */
static bool look_integer(const NtJson *params, uint32_t at, const char *name, double lo, double hi, double *out)
{
    double v;
    if (!look_number(params, at, name, &v)) return true;
    if (!(v >= lo && v <= hi) || v != (double)(int64_t)v) return false;
    *out = v;
    return true;
}

static void *look_copy(const void *record, size_t bytes)
{
    void *copy = malloc(bytes);
    if (copy) memcpy(copy, record, bytes);
    return copy;
}

static void look_release(void *user, void *instance)
{
    (void)user;
    free(instance);
}

static NtResult make_rule_hue(void *user, const NtSceneArgs *element, const NtJson *params, uint32_t at, void **instance)
{
    (void)user; (void)element;
    NtRuleHue h = nt_rule_hue_stock();
    double step = h.column_step, period = (double)h.step_us;
    bool ok = look_integer(params, at, "columnStep", -3600, 3600, &step) && look_integer(params, at, "stepUs", 1, 3600000000.0, &period);
    if (ok && look_number(params, at, "lightness", &h.lightness)) ok = h.lightness >= 0 && h.lightness <= 1;
    if (ok && look_number(params, at, "chroma", &h.chroma)) ok = h.chroma >= 0 && h.chroma <= .4;
    if (!ok) return NT_RESULT_INVALID_ARGUMENT;
    h.column_step = (int32_t)step;
    h.step_us = (NtTimeUs)period;
    return (*instance = look_copy(&h, sizeof h)) ? NT_RESULT_OK : NT_RESULT_ALLOCATION_FAILED;
}

static NtResult make_segment_hue(void *user, const NtSceneArgs *element, const NtJson *params, uint32_t at, void **instance)
{
    (void)user; (void)element;
    NtSegmentHue h = nt_segment_hue_stock();
    double segment = h.segment_step, slot = h.slot_step, period = (double)h.step_us;
    bool ok = look_integer(params, at, "segmentStep", -3600, 3600, &segment) && look_integer(params, at, "slotStep", -3600, 3600, &slot) &&
              look_integer(params, at, "stepUs", 1, 3600000000.0, &period);
    if (ok && look_number(params, at, "lightness", &h.lightness)) ok = h.lightness >= 0 && h.lightness <= 1;
    if (ok && look_number(params, at, "chroma", &h.chroma)) ok = h.chroma >= 0 && h.chroma <= .4;
    if (!ok) return NT_RESULT_INVALID_ARGUMENT;
    h.segment_step = (int32_t)segment;
    h.slot_step = (int32_t)slot;
    h.step_us = (NtTimeUs)period;
    return (*instance = look_copy(&h, sizeof h)) ? NT_RESULT_OK : NT_RESULT_ALLOCATION_FAILED;
}

static NtResult make_bar_ink(void *user, const NtSceneArgs *element, const NtJson *params, uint32_t at, void **instance)
{
    (void)user; (void)element;
    NtBarInk k = nt_bar_ink_stock();
    bool ok = look_color(params, at, "ink", &k.ink) && look_color(params, at, "toward", &k.toward);
    if (ok && look_number(params, at, "share", &k.share)) ok = k.share >= 0 && k.share <= 1;
    if (!ok) return NT_RESULT_INVALID_ARGUMENT;
    return (*instance = look_copy(&k, sizeof k)) ? NT_RESULT_OK : NT_RESULT_ALLOCATION_FAILED;
}

static NtResult make_pulse_fill(void *user, const NtSceneArgs *element, const NtJson *params, uint32_t at, void **instance)
{
    (void)user; (void)element;
    NtPulseFill f = nt_pulse_fill_stock();
    double period = (double)f.period_us;
    bool ok = look_color(params, at, "color", &f.color) && look_integer(params, at, "periodUs", 1, 3600000000.0, &period);
    if (ok && look_number(params, at, "base", &f.base)) ok = f.base >= 0 && f.base <= 1;
    if (ok && look_number(params, at, "amplitude", &f.amplitude)) ok = f.amplitude >= 0 && f.amplitude <= 1;
    if (ok && look_number(params, at, "scale", &f.scale)) ok = f.scale >= 0 && f.scale <= 1;
    if (!ok || f.base + f.amplitude > 1) return NT_RESULT_INVALID_ARGUMENT;
    f.period_us = (NtTimeUs)period;
    return (*instance = look_copy(&f, sizeof f)) ? NT_RESULT_OK : NT_RESULT_ALLOCATION_FAILED;
}

static NtResult register_widget_looks(NtScene *scene)
{
    /* make builds every realization's record, stock members included, so
     * the registered callbacks carry no record of their own. */
    const NtSceneCallback looks[] = {
        {.name = "rule-hue", .kind = NT_SCENE_CALLBACK_PAINT_HOOK, .paint = nt_rule_hue_hook(NULL), .make = make_rule_hue,
         .release = look_release,
         .help = "nt_rule_hue_glyph: an OKLCH hue travelling along the node and with time; params lightness (0.70), chroma (0.065), "
                 "columnStep (7 degrees a column), stepUs (a degree every 20000)."},
        {.name = "segment-hue", .kind = NT_SCENE_CALLBACK_DIGITS_INK, .ink = nt_segment_hue_ink(NULL), .make = make_segment_hue,
         .release = look_release,
         .help = "nt_segment_hue_color: an OKLCH hue per digit segment and slot, turning with time; params lightness (0.78), "
                 "chroma (0.11), segmentStep (47), slotStep (90), stepUs (20000)."},
        {.name = "bar-ink", .kind = NT_SCENE_CALLBACK_FUNCTION, .function = (void (*)(void))nt_bar_ink_color, .user = NULL,
         .signature = "plot-ink", .make = make_bar_ink, .release = look_release,
         .help = "nt_bar_ink_color: a bar brightens with its level as drawn; params ink (0x71c2bc or \"#71c2bc\"), toward (0xe3e1cb), share (0.3)."},
        {.name = "pulse-fill", .kind = NT_SCENE_CALLBACK_PAINT_HOOK, .paint = nt_pulse_fill_hook(NULL), .make = make_pulse_fill,
         .release = look_release,
         .help = "nt_pulse_fill_paint: a fill breathing over the node; params color (0x71c2bc), base (0.2), amplitude (0.15), "
                 "scale (1), periodUs (1000000)."},
    };
    for (size_t i = 0; i < COUNT(looks); i++) {
        const NtResult r = scene_register_stock_callback(scene, &looks[i]);
        if (r) return r;
    }
    return NT_RESULT_OK;
}

NtResult scene_register_views(NtScene *scene)
{
    const NtSceneOp ops[] = {
        {.name = "text-effect", .help = "Text through a text effect: every NtTextEffect option as data, the transform and schedule as a formula, "
                                        "or one of the stock transitions by name.",
         .kind = NT_SCENE_OP_ELEMENT, .fields = text_effect_fields, .field_count = COUNT(text_effect_fields), .check = NULL,
         .apply = op_text_effect, .user = NULL, .flags = 0,
         .realizes = "nt_text_effect_view_mount nt_text_effect_view_set nt_text_transition_effect", .save = NULL, .load = NULL, .collect = NULL},
        EL("mix-text", "Text mixed over what lies beneath, in encoded sRGB.", mix_text_fields, op_mix_text,
           "nt_mix_text_mount nt_mix_text_set"),
        EL("mix-frame", "A frame mixed over what lies beneath.", mix_frame_fields, op_mix_frame, "nt_mix_frame_mount nt_mix_frame_set"),
        EL("shade", "A shade rewriting a region from what lies beneath: glass, dims, sampled fields, stock window backgrounds.", shade_fields,
           op_shade, "nt_shade_view_mount nt_shade_view_set nt_window_background_shade nt_window_glass_shade"),
        EL("status-area", "Posted messages with their own motion and lifetime, mixed over the scene.", status_area_fields,
           op_status_area, "nt_status_area_mount nt_status_area_set nt_status_post nt_status_dismiss"),
        {.name = "prompt", .help = "A prompt over an editor the element owns, with modal editing as data and input-effect events.",
         .kind = NT_SCENE_OP_ELEMENT, .fields = prompt_fields, .field_count = COUNT(prompt_fields), .check = NULL, .apply = op_prompt, .user = NULL, .flags = 0,
         .realizes = "nt_prompt_mount nt_prompt_set nt_prompt_draft nt_prompt_input_effects nt_modal_editor_create nt_prompt_surface_mount nt_prompt_surface_set nt_prompt_surface_row nt_prompt_material_stock", .save = save_prompt, .load = load_prompt,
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
        EL("panel-mesh", "Panel meshes projected over the node: textured grids placed and shaded by formulas or stock window transitions.",
           panel_mesh_fields, op_panel_mesh, "nt_mesh_view_mount nt_mesh_view_set nt_paint_project_meshes nt_window_transition_mesh"),
    };
    for (size_t i = 0; i < COUNT(ops); i++) {
        const NtResult r = nt_scene_register(scene, &ops[i]);
        if (r) return r;
    }
    /* The stock breathing cursor, for a caret's style, and the widget looks. */
    const NtSceneCallback breathe = {.name = "caret-breathe", .kind = NT_SCENE_CALLBACK_FUNCTION,
                                     .function = (void (*)(void))nt_caret_breathe, .signature = "caret-style",
                                     .help = "nt_caret_breathe: the tint breathes 0.25 +- 0.15 over 4.32 s, 0.4 held still."};
    NtResult r = scene_register_stock_callback(scene, &breathe);
    return r ? r : register_widget_looks(scene);
}
