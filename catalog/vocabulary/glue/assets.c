/* Materials, cell art and character rules: the old asset ops.
 *
 * material: every command folds into the slot as the old engine folds it
 * (native/src/commands.c "material", math.c nrInitMaterial), so partial
 * channels, partial tracks and a change of space mean what they meant. The
 * folded slot is the element "old.material-<id>" (op catalog.material-state);
 * its paint is nrPaint through the SDK's channel paint with the old table
 * trigonometry and linear-light rounding (docs/parity/ASSETS.md measures
 * them bit-identical). Text and the simulation view follow supported slot
 * changes. */
#include "screen.h"

#include <nocturne/layout.h>
#include <nocturne/numeric.h>
#include <nocturne/paint_sample.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- validation helpers shared by the screen glue ---- */

NtResult screen_integer_in(NtSceneContext *c, const NtSceneArgs *a, const char *name, double low, double high)
{
    const NtSceneArg v = nt_scene_get(a, name);
    if (!nt_scene_present(v)) return NT_RESULT_OK;
    const double x = nt_scene_number(v);
    return x >= low && x <= high && x == floor(x) ? NT_RESULT_OK : nt_scene_context_fail(c, name, "Invalid integer parameter");
}

NtResult screen_number_in(NtSceneContext *c, const NtSceneArgs *a, const char *name, double low, double high)
{
    const NtSceneArg v = nt_scene_get(a, name);
    if (!nt_scene_present(v)) return NT_RESULT_OK;
    const double x = nt_scene_number(v);
    return x >= low && x <= high ? NT_RESULT_OK : nt_scene_context_fail(c, name, "Invalid numeric parameter");
}

static int choice_of(const char *choices, const char *s, size_t n)
{
    int k = 0;
    for (const char *p = choices; *p; k++) {
        const char *end = strchr(p, ' ');
        const size_t len = end ? (size_t)(end - p) : strlen(p);
        if (len == n && !memcmp(p, s, n)) return k;
        if (!end) break;
        p = end + 1;
    }
    return -1;
}

NtResult screen_choice_in(NtSceneContext *c, const NtSceneArgs *a, const char *name, const char *choices, int *index)
{
    const NtSceneArg v = nt_scene_get(a, name);
    if (!nt_scene_present(v)) return NT_RESULT_OK;
    const NtByteView t = nt_scene_text(v);
    const int k = choice_of(choices, t.data, t.count);
    if (k < 0) return nt_scene_context_fail(c, name, "Invalid choice");
    if (index) *index = k;
    return NT_RESULT_OK;
}

NtResult screen_duration_in(NtSceneContext *c, const NtSceneArgs *a, const char *name, double max_us)
{
    const NtSceneArg v = nt_scene_get(a, name);
    if (!nt_scene_present(v)) return NT_RESULT_OK;
    const double x = nt_scene_number(v), us = x * 1000;
    return x >= 0 && x <= max_us / 1000 && us == (double)(uint64_t)us ? NT_RESULT_OK : nt_scene_context_fail(c, name, "Invalid duration");
}

/* ---- the old material slot ---- */

static OldTrack track_of(double initial, double min, double max, int boundary)
{
    return (OldTrack){.initial = initial, .rate = 0, .min = min, .max = max, .step = 0, .period_us = 1000000, .boundary = boundary, .easing = 0, .seed = 1};
}

static void material_init(OldMaterial *m, int id)
{
    memset(m, 0, sizeof *m);
    m->used = 1;
    m->spacing = 1;
    m->alpha = track_of(1, 0, 1, 0);
    for (int k = 0; k < 4; k++) m->channel[k] = track_of(0, 0, 1, 0);
    m->channel[0].initial = .76;
    m->channel[1].initial = .08;
    m->channel[1].max = .5;
    m->channel[2].initial = id == 1 ? 55 : id == 2 ? 190 : 290;
    m->channel[2].max = 360;
    m->channel[2].boundary = 1;
    m->index = track_of(0, 0, 1, 1);
}

void screen_material_of(NtSceneContext *c, int id, OldMaterial *out)
{
    char rid[64];
    snprintf(rid, sizeof rid, "old.material-%d", id);
    const NtJson *r = catalog_record(c, rid);
    const uint32_t state = r ? nt_json_field(r, 0, "state") : NT_JSON_NONE;
    if (state != NT_JSON_NONE && screen_material_read(r, state, out)) return;
    if (id >= 0 && id < 4) material_init(out, id);
    else memset(out, 0, sizeof *out);
}

static double number_at(const NtJson *j, uint32_t at)
{
    return at != NT_JSON_NONE && nt_json_token(j, at)->type == NT_JSON_NUMBER ? nt_json_token(j, at)->number : NAN;
}

static void put_track(CatalogText *t, const OldTrack *k)
{
    catalog_put(t, "[%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%d,%d,%u]", k->initial, k->rate, k->min, k->max, k->step, k->period_us,
                k->boundary, k->easing, k->seed);
}

static int read_track(const NtJson *j, uint32_t at, OldTrack *k)
{
    if (at == NT_JSON_NONE || nt_json_token(j, at)->type != NT_JSON_ARRAY || nt_json_token(j, at)->count != 9) return 0;
    double v[9];
    uint32_t item = nt_json_first(j, at);
    for (int i = 0; i < 9; i++, item = nt_json_after(j, at, item)) v[i] = number_at(j, item);
    *k = (OldTrack){v[0], v[1], v[2], v[3], v[4], v[5], (int)v[6], (int)v[7], (uint32_t)v[8]};
    return 1;
}

void screen_material_put(CatalogText *t, const OldMaterial *m)
{
    catalog_put(t, "{\"used\":%d,\"space\":%d,\"scope\":%d,\"blend\":%d,\"hueStep\":%.17g,\"spacing\":%.17g,\"channels\":[",
                m->used, m->space, m->scope, m->blend, m->hue_step, m->spacing);
    for (int k = 0; k < 4; k++) {
        if (k) catalog_put(t, ",");
        put_track(t, &m->channel[k]);
    }
    catalog_put(t, "],\"alpha\":");
    put_track(t, &m->alpha);
    catalog_put(t, ",\"index\":");
    put_track(t, &m->index);
    catalog_put(t, ",\"stops\":[");
    for (int i = 0; i < 16; i++) catalog_put(t, "%s[%.17g,%.17g,%.17g]", i ? "," : "", m->stops[i][0], m->stops[i][1], m->stops[i][2]);
    catalog_put(t, "],\"gradientCount\":%d,\"colors\":[", m->gradient_count);
    for (int i = 0; i < m->color_count; i++) catalog_put(t, "%s%u", i ? "," : "", m->colors[i]);
    catalog_put(t, "]}");
}

int screen_material_read(const NtJson *j, uint32_t at, OldMaterial *m)
{
    memset(m, 0, sizeof *m);
    if (at == NT_JSON_NONE || nt_json_token(j, at)->type != NT_JSON_OBJECT) return 0;
    m->used = (int)number_at(j, nt_json_field(j, at, "used"));
    m->space = (int)number_at(j, nt_json_field(j, at, "space"));
    m->scope = (int)number_at(j, nt_json_field(j, at, "scope"));
    m->blend = (int)number_at(j, nt_json_field(j, at, "blend"));
    m->hue_step = number_at(j, nt_json_field(j, at, "hueStep"));
    m->spacing = number_at(j, nt_json_field(j, at, "spacing"));
    m->gradient_count = (int)number_at(j, nt_json_field(j, at, "gradientCount"));
    const uint32_t channels = nt_json_field(j, at, "channels");
    if (channels == NT_JSON_NONE || nt_json_token(j, channels)->count != 4) return 0;
    uint32_t item = nt_json_first(j, channels);
    for (int k = 0; k < 4; k++, item = nt_json_after(j, channels, item))
        if (!read_track(j, item, &m->channel[k])) return 0;
    if (!read_track(j, nt_json_field(j, at, "alpha"), &m->alpha) || !read_track(j, nt_json_field(j, at, "index"), &m->index)) return 0;
    const uint32_t stops = nt_json_field(j, at, "stops");
    item = stops == NT_JSON_NONE ? NT_JSON_NONE : nt_json_first(j, stops);
    for (int i = 0; i < 16 && item != NT_JSON_NONE; i++, item = nt_json_after(j, stops, item)) {
        uint32_t v = nt_json_first(j, item);
        for (int k = 0; k < 3 && v != NT_JSON_NONE; k++, v = nt_json_after(j, item, v)) m->stops[i][k] = number_at(j, v);
    }
    const uint32_t colors = nt_json_field(j, at, "colors");
    item = colors == NT_JSON_NONE ? NT_JSON_NONE : nt_json_first(j, colors);
    for (; item != NT_JSON_NONE && m->color_count < 64; item = nt_json_after(j, colors, item))
        m->colors[m->color_count++] = (uint32_t)number_at(j, item);
    return 1;
}

/* ---- nrTrack and nrPaint through the SDK's channel paint ---- */

static const NtMath old_math = {.source = NT_MATH_TABLE};
static const NtEasing track_easings[] = {NT_LINEAR, NT_EASE_IN, NT_EASE_OUT, NT_SMOOTH, NT_SMOOTHER, NT_SINE, NT_STEP_END};

static NtPaintTrack sdk_track(const OldTrack *t)
{
    return (NtPaintTrack){.initial = t->initial, .step = t->step, .rate = t->rate, .minimum = t->min, .maximum = t->max,
                          .period_us = (NtTimeUs)t->period_us, .boundary = (NtPaintBoundary)t->boundary,
                          .easing = track_easings[t->easing >= 0 && t->easing < 7 ? t->easing : 0], .seed = t->seed, .math = &old_math};
}

double screen_track(const OldTrack *t, int64_t now_us, double index)
{
    const NtPaintTrack k = sdk_track(t);
    double out = t->min;
    nt_paint_track_sample(&k, (NtTimeUs)now_us, index, &out);
    return out;
}

static const NtColorSpace sdk_spaces[] = {NT_COLOR_OKLCH, NT_COLOR_OKLAB, NT_COLOR_HSL, NT_COLOR_HSV, NT_COLOR_SRGB,
                                          NT_COLOR_LINEAR_SRGB, NT_COLOR_CMYK, NT_COLOR_SRGB};

NtResult screen_material_paint_slot(const OldMaterial *m, int64_t now_us, double index, uint32_t *rgb, double *alpha)
{
    NtPaint paint = {.kind = NT_PAINT_CHANNELS, .opacity = 1};
    NtPaintChannels *ch = &paint.content.channels;
    NtColor stops[16];
    NtRgba colors[64];
    const int space = m->space >= 0 && m->space < 8 ? m->space : 0;
    ch->space = sdk_spaces[space];
    for (int k = 0; k < 4; k++) ch->channel[k] = sdk_track(&m->channel[k]);
    const NtPaintTrack alpha_track = sdk_track(&m->alpha);
    ch->alpha = &alpha_track;
    ch->per_index = m->scope != 0;
    ch->hue_step = m->hue_step;
    if (m->gradient_count > 0) {
        for (int i = 0; i < m->gradient_count; i++)
            stops[i] = (NtColor){.space = ch->space, .channel = {m->stops[i][0], m->stops[i][1], m->stops[i][2], 0}, .alpha = 1};
        ch->stops = stops;
        ch->stop_count = (size_t)m->gradient_count;
        ch->stop_position = sdk_track(&m->index);
        ch->stop_spacing = m->spacing;
    }
    if (space == 7) {
        for (int i = 0; i < m->color_count; i++)
            colors[i] = (NtRgba){(uint8_t)(m->colors[i] >> 16), (uint8_t)(m->colors[i] >> 8), (uint8_t)m->colors[i], 255};
        ch->palette = (NtPaletteView){.colors = colors, .count = (size_t)m->color_count};
    }
    NtRgbaConversion conversion = {.gamut = NT_GAMUT_REDUCE_CHROMA, .rounding = NT_QUANTIZE_ENCODED, .chroma_steps = 16, .math = &old_math};
    if (space == 0 || space == 1 || space == 5) conversion.rounding = NT_QUANTIZE_LINEAR;
    NtRgba out;
    const NtPaintSample sample = {.x = 0, .y = 0, .elapsed_us = (NtTimeUs)now_us, .motion = NT_MOTION_FULL};
    const NtResult r = nt_paint_sample_index_rgba(&paint, sample, index, conversion, &out);
    if (r) return r;
    *rgb = (uint32_t)out.red << 16 | (uint32_t)out.green << 8 | out.blue;
    double a = screen_track(&m->alpha, now_us, m->scope ? index : 0);
    *alpha = a < 0 ? 0 : a > 1 ? 1 : a;
    return NT_RESULT_OK;
}

NtResult screen_material_paint(NtSceneContext *c, int id, int64_t now_us, double index, uint32_t *rgb, double *alpha)
{
    OldMaterial m;
    screen_material_of(c, id, &m);
    if (!m.used) screen_material_of(c, 0, &m);
    return screen_material_paint_slot(&m, now_us, index, rgb, alpha);
}

/* A slot's color: static over time and index, as the stock status area
 * and wait draw one ink. */
NtResult screen_material_static(NtSceneContext *c, int id, const char *at, uint32_t *rgb, double *alpha)
{
    OldMaterial m;
    screen_material_of(c, id, &m);
    if (!m.used) screen_material_of(c, 0, &m);
    int moving = m.scope != 0 || m.gradient_count > 0 || m.alpha.rate != 0 || m.alpha.boundary >= 3;
    for (int k = 0; k < 4; k++) moving |= m.channel[k].rate != 0 || m.channel[k].boundary >= 3;
    if (moving || m.blend)
        return nt_scene_context_fail(c, at, "an animated, per-character or blended material is not drawn by the catalog vocabulary here");
    return screen_material_paint_slot(&m, 0, 0, rgb, alpha);
}

/* ---- the material op ---- */

static NtResult fail_at(NtSceneContext *c, const char *at, const char *message) { return nt_scene_context_fail(c, at, message); }

/* commands.c track(): a number sets the initial value and stops the rate;
 * an object sets the members it has. */
static NtResult fold_track(NtSceneContext *c, const NtJson *j, uint32_t at, OldTrack *t, double lo, double hi, const char *path)
{
    if (at == NT_JSON_NONE) return NT_RESULT_OK;
    const NtJsonToken *tok = nt_json_token(j, at);
    if (tok->type == NT_JSON_NUMBER) {
        if (!(tok->number >= lo && tok->number <= hi)) return fail_at(c, path, "Invalid track value");
        t->initial = tok->number;
        t->rate = 0;
        return NT_RESULT_OK;
    }
    if (tok->type != NT_JSON_OBJECT) return fail_at(c, path, "Invalid track");
    static const char *const keys = "initial rate min max step periodMs boundary easing seed";
    for (uint32_t key = nt_json_first(j, at); key != NT_JSON_NONE; key = nt_json_after(j, at, key)) {
        char name[32];
        nt_json_string(j, key, name, sizeof name, NULL);
        if (choice_of(keys, name, strlen(name)) < 0) return fail_at(c, path, "Invalid track member");
    }
    struct { const char *name; double *v, lo, hi; } numbers[] = {
        {"initial", &t->initial, lo, hi}, {"rate", &t->rate, -10000, 10000}, {"min", &t->min, lo, hi}, {"max", &t->max, lo, hi},
        {"step", &t->step, -10000, 10000}};
    for (size_t k = 0; k < sizeof numbers / sizeof *numbers; k++) {
        const uint32_t f = nt_json_field(j, at, numbers[k].name);
        if (f == NT_JSON_NONE) continue;
        const double v = number_at(j, f);
        if (!(v >= numbers[k].lo && v <= numbers[k].hi)) return fail_at(c, path, "Invalid track value");
        *numbers[k].v = v;
    }
    uint32_t f = nt_json_field(j, at, "periodMs");
    if (f != NT_JSON_NONE) {
        const double v = number_at(j, f), us = v * 1000;
        if (!(v >= 0 && v <= 3600000) || us != (double)(uint64_t)us) return fail_at(c, path, "Invalid track period");
        t->period_us = us;
    }
    static const char *const choices[2][2] = {{"boundary", "clamp loop reverse random smooth-random"},
                                              {"easing", "linear ease-in ease-out smooth smoother sine step"}};
    for (int k = 0; k < 2; k++) {
        f = nt_json_field(j, at, choices[k][0]);
        if (f == NT_JSON_NONE) continue;
        char v[32];
        const int index = nt_json_string(j, f, v, sizeof v, NULL) ? -1 : choice_of(choices[k][1], v, strlen(v));
        if (index < 0) return fail_at(c, path, "Invalid track choice");
        if (k) t->easing = index;
        else t->boundary = index;
    }
    f = nt_json_field(j, at, "seed");
    if (f != NT_JSON_NONE) {
        const double v = number_at(j, f);
        if (!(v >= 0 && v <= 4294967295.0) || v != floor(v)) return fail_at(c, path, "Invalid track seed");
        t->seed = (uint32_t)v;
    }
    return t->min <= t->max && t->period_us > 0 ? NT_RESULT_OK : fail_at(c, path, "Invalid track range");
}

static NtResult fold_material(NtSceneContext *c, const NtSceneArgs *a, int id, OldMaterial *m)
{
    if (!m->used) material_init(m, id);
    NtResult r = NT_RESULT_OK;
    int sp = m->space;
    if ((r = screen_choice_in(c, a, "space", "oklch oklab hsl hsb rgb linear-rgb cmyk indexed", &sp))) return r;
    if (sp != m->space) {
        material_init(m, id);
        m->space = sp;
        for (int k = 0; k < 4; k++) m->channel[k] = track_of(.5, 0, 1, 0);
        if (sp == 1) {
            m->channel[1].min = m->channel[2].min = -.5;
            m->channel[1].max = m->channel[2].max = .5;
            m->channel[1].initial = m->channel[2].initial = 0;
        }
        if (sp == 2 || sp == 3) { m->channel[0].max = 360; m->channel[0].initial = 190; m->channel[0].boundary = 1; }
        if (sp == 7) { m->channel[0].initial = 0; m->channel[0].max = 64; m->channel[0].boundary = 1; }
    }
    static const char *const keys[8][4] = {{"l", "c", "h", ""}, {"l", "a", "b", ""}, {"h", "s", "l", ""}, {"h", "s", "v", ""},
                                           {"r", "g", "b", ""}, {"r", "g", "b", ""}, {"c", "m", "y", "k"}, {"i", "", "", ""}};
    uint32_t token;
    const NtJson *j = nt_scene_json(nt_scene_get(a, "channels"), &token);
    if (j) {
        if (nt_json_token(j, token)->type != NT_JSON_OBJECT) return fail_at(c, "channels", "Expected an object");
        for (uint32_t key = nt_json_first(j, token); key != NT_JSON_NONE; key = nt_json_after(j, token, key)) {
            char name[16];
            nt_json_string(j, key, name, sizeof name, NULL);
            int ok = 0;
            for (int k = 0; k < 4; k++) ok |= keys[sp][k][0] && !strcmp(keys[sp][k], name);
            if (!ok) return fail_at(c, "channels", "Color channel does not belong to selected color space");
        }
        for (int k = 0; k < 4 && !r; k++) {
            if (!keys[sp][k][0]) continue;
            const double lo = sp == 1 && (k == 1 || k == 2) ? -.5 : 0;
            const double hi = (sp == 0 && k == 2) || ((sp == 2 || sp == 3) && k == 0) ? 360 : sp == 7 && k == 0 ? 64 :
                              sp == 0 && k == 1 ? .5 : sp == 1 && k > 0 ? .5 : 1;
            char path[32];
            snprintf(path, sizeof path, "channels.%s", keys[sp][k]);
            r = fold_track(c, j, nt_json_field(j, token, keys[sp][k]), &m->channel[k], lo, hi, path);
        }
        if (r) return r;
    }
    j = nt_scene_json(nt_scene_get(a, "alpha"), &token);
    if (j && (r = fold_track(c, j, token, &m->alpha, 0, 1, "alpha"))) return r;
    if ((r = screen_number_in(c, a, "hueStep", -360, 360)) || (r = screen_number_in(c, a, "spacing", -100, 100))) return r;
    if (nt_scene_present(nt_scene_get(a, "hueStep"))) m->hue_step = nt_scene_number(nt_scene_get(a, "hueStep"));
    if (nt_scene_present(nt_scene_get(a, "spacing"))) m->spacing = nt_scene_number(nt_scene_get(a, "spacing"));
    if ((r = screen_choice_in(c, a, "scope", "uniform characters", &m->scope))) return r;
    if ((r = screen_choice_in(c, a, "blend", "normal multiply screen overlay darken lighten color-dodge color-burn hard-light soft-light "
                              "difference exclusion hue saturation color luminosity additive subtractive divide linear-burn linear-light "
                              "vivid-light pin-light hard-mix darker-color lighter-color dissolve none", &m->blend))) return r;
    j = nt_scene_json(nt_scene_get(a, "index"), &token);
    if (j && (r = fold_track(c, j, token, &m->index, -10000, 10000, "index"))) return r;
    j = nt_scene_json(nt_scene_get(a, "gradient"), &token);
    if (j) {
        const NtJsonToken *g = nt_json_token(j, token);
        if (g->type != NT_JSON_ARRAY || g->count > 16) return fail_at(c, "gradient", "Gradient stop capacity");
        m->gradient_count = (int)g->count;
        int i = 0;
        for (uint32_t stop = nt_json_first(j, token); stop != NT_JSON_NONE; stop = nt_json_after(j, token, stop), i++) {
            if (nt_json_token(j, stop)->type != NT_JSON_ARRAY || nt_json_token(j, stop)->count != 3)
                return fail_at(c, "gradient", "Gradient uses three channels");
            int k = 0;
            for (uint32_t v = nt_json_first(j, stop); v != NT_JSON_NONE; v = nt_json_after(j, stop, v), k++) {
                const double x = number_at(j, v);
                if (!(x >= 0 && x <= (k == 2 && sp == 0 ? 360 : 1))) return fail_at(c, "gradient", "Gradient channel bounds");
                m->stops[i][k] = x;
            }
        }
    }
    const NtSceneArg colors = nt_scene_get(a, "colors");
    if (nt_scene_present(colors)) {
        const size_t n = nt_scene_items(colors);
        if (!n || n > 64) return fail_at(c, "colors", "Indexed table capacity");
        m->color_count = (int)n;
        for (size_t i = 0; i < n; i++) {
            const double v = nt_scene_number(nt_scene_item(colors, i));
            if (!(v >= 0 && v <= 0xffffff) || v != floor(v)) return fail_at(c, "colors", "Indexed RGB bounds");
            m->colors[i] = (uint32_t)v;
        }
    }
    return sp != 7 || m->color_count > 0 ? NT_RESULT_OK : fail_at(c, "colors", "Indexed paint requires colors");
}

static int material_id(const NtSceneArgs *a)
{
    const NtSceneArg v = nt_scene_get(a, "id");
    return nt_scene_present(v) ? (int)nt_scene_number(v) : 0;
}

static NtResult material_check(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtResult r = screen_integer_in(c, a, "id", 0, 15);
    if (r) return r;
    /* Widgets, areas and indicators take their slot's color when drawn; a
     * live one does not follow a later change of it. */
    for (size_t i = 0; i < nt_scene_context_element_count(c); i++) {
        const char *op = NULL, *id = nt_scene_context_element_at(c, i, &op);
        if (strcmp(op, "catalog.widget") && strcmp(op, "catalog.area") && strcmp(op, "catalog.indicator")) continue;
        const int used = (int)catalog_number(catalog_record(c, id), "old.material", 2);
        if (used == material_id(a) || (used > 3 && material_id(a) == 0))
            return nt_scene_context_fail(c, "id", "changing a material a live widget, area or indicator paints with is not drawn by the catalog vocabulary so far");
    }
    OldMaterial m;
    screen_material_of(c, material_id(a), &m);
    return fold_material(c, a, material_id(a), &m);
}

static NtResult material_apply(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    const int id = material_id(a);
    OldMaterial m;
    screen_material_of(c, id, &m);
    NtResult r = fold_material(c, a, id, &m);
    if (r) return r;
    CatalogText t = {0};
    catalog_put(&t, "{\"op\":\"catalog.material-state\",\"id\":\"old.material-%d\",\"parent\":\"shell.records\",\"state\":", id);
    screen_material_put(&t, &m);
    catalog_put(&t, "}");
    r = catalog_run(c, &t);
    catalog_text_free(&t);
    if (!r) r = screen_text_material_changed(c, id);
    return r ? r : catalog_refresh_shell_hooks(c);
}

static NtResult state_realize(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)a; (void)user;
    if (nt_scene_context_node(c).tree) return NT_RESULT_OK;
    const NtBoxLayout box = {.kind = NT_BOX_LAYOUT_STACK};
    NtNodeId out;
    const NtResult r = nt_box_layout_mount(nt_scene_context_tree(c), nt_scene_context_parent(c),
                                           (NtMountOptions){.enabled = false, .focusable = false, .hit_testable = false}, &box, &out);
    return r ? r : nt_scene_context_bind(c, out);
}

/* ---- cell art (commands.c cell-art, render.c drawCellArt) ----
 * At most four slots; each art draws in slot order in its layer: the
 * background layer under every screen content, the overlay over the whole
 * screen, through the SDK's cell art built from the original words, mixed
 * by the original rule over the flattened cell beneath. */

static void art_slots(NtSceneContext *c, double slots[4])
{
    const NtJson *rec = catalog_record(c, "old.cell-art-slots");
    const uint32_t list = rec ? nt_json_field(rec, 0, "slots") : NT_JSON_NONE;
    int k = 0;
    for (uint32_t it = list == NT_JSON_NONE ? NT_JSON_NONE : nt_json_first(rec, list); it != NT_JSON_NONE && k < 4; it = nt_json_after(rec, list, it))
        slots[k++] = number_at(rec, it);
    for (; k < 4; k++) slots[k] = 0;
}

static NtResult art_check(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    const int remove = !strcmp(((const CatalogOp *)user)->name, "remove-cell-art");
    NtResult r = screen_integer_in(c, a, "id", 1, 65535);
    if (r) return r;
    if (!nt_scene_present(nt_scene_get(a, "id"))) return nt_scene_context_fail(c, "id", "Cell art id required");
    if (remove) return NT_RESULT_OK;
    double slots[4];
    art_slots(c, slots);
    const double id = nt_scene_number(nt_scene_get(a, "id"));
    int slot = -1, free_slot = -1;
    for (int k = 0; k < 4; k++) {
        if (slots[k] == id) slot = k;
        if (!slots[k] && free_slot < 0) free_slot = k;
    }
    if (slot < 0 && free_slot < 0) return nt_scene_context_fail(c, "id", "Cell art resource capacity");
    char rid[64];
    catalog_record_id("cell-art", id, rid);
    const NtJson *old = slot >= 0 ? catalog_record(c, rid) : NULL;
    if ((r = screen_integer_in(c, a, "width", 1, 2048)) || (r = screen_integer_in(c, a, "height", 1, 2048))) return r;
    const NtSceneArg wv = nt_scene_get(a, "width"), hv = nt_scene_get(a, "height");
    const double w = nt_scene_present(wv) ? nt_scene_number(wv) : catalog_number(old, "width", 0);
    const double h = nt_scene_present(hv) ? nt_scene_number(hv) : catalog_number(old, "height", 0);
    if (!(w > 0 && h > 0 && w * h <= 2048)) return nt_scene_context_fail(c, NULL, "Cell art dimensions/capacity");
    if ((r = screen_integer_in(c, a, "x", -2147483648.0, 2147483647.0)) || (r = screen_integer_in(c, a, "y", -2147483648.0, 2147483647.0)) ||
        (r = screen_number_in(c, a, "alpha", 0, 1)) || (r = screen_choice_in(c, a, "layer", "background overlay", NULL)))
        return r;
    uint32_t token;
    const NtJson *j = nt_scene_json(nt_scene_get(a, "cells"), &token);
    if (j) {
        if (nt_json_token(j, token)->type != NT_JSON_ARRAY || nt_json_token(j, token)->count != (uint32_t)(w * h))
            return nt_scene_context_fail(c, "cells", "Cell art cell count");
        for (uint32_t row = nt_json_first(j, token); row != NT_JSON_NONE; row = nt_json_after(j, token, row)) {
            if (nt_json_token(j, row)->type != NT_JSON_ARRAY || nt_json_token(j, row)->count != 3)
                return nt_scene_context_fail(c, "cells", "Cell art row [scalar,foreground,background]");
            int word = 0;
            double g = 0;
            for (uint32_t v = nt_json_first(j, row); v != NT_JSON_NONE; v = nt_json_after(j, row, v), word++) {
                const double x = number_at(j, v);
                if (!(x >= 0 && x <= (word ? 0xffffff : 0x10ffff)) || x != floor(x)) return nt_scene_context_fail(c, "cells", "Cell art integer word");
                if (!word) g = x;
            }
            if (!((g == 0 || g >= 32) && !(g >= 0xd800 && g <= 0xdfff))) return nt_scene_context_fail(c, "cells", "Cell art Unicode scalar");
        }
    } else if (!old || catalog_number(old, "width", 0) != w || catalog_number(old, "height", 0) != h)
        return nt_scene_context_fail(c, "cells", "Cell art cells required for new dimensions");
    return NT_RESULT_OK;
}

/* Every art again, in slot order, so a reused slot draws where the old engine draws it. */
static NtResult art_emit(NtSceneContext *c)
{
    double slots[4];
    art_slots(c, slots);
    CatalogText t = {0};
    catalog_put(&t, "[");
    int any = 0;
    for (size_t i = 0; i < nt_scene_context_element_count(c); i++) {
        const char *op = NULL, *id = nt_scene_context_element_at(c, i, &op);
        if (!strncmp(id, "old.cell-art-at-", 16)) catalog_put(&t, "%s{\"op\":\"remove\",\"id\":\"%s\"}", any++ ? "," : "", id);
    }
    for (int k = 0; k < 4; k++) {
        if (!slots[k]) continue;
        char rid[64], layer[16];
        catalog_record_id("cell-art", slots[k], rid);
        const NtJson *rec = catalog_record(c, rid);
        const int w = (int)catalog_number(rec, "width", 1), h = (int)catalog_number(rec, "height", 1);
        catalog_text(rec, "layer", layer, sizeof layer, "background");
        catalog_put(&t, "%s{\"op\":\"art\",\"id\":\"%s.art\",\"size\":{\"columns\":%d,\"rows\":%d},\"words\":[", any++ ? "," : "", rid, w, h);
        const uint32_t cells = nt_json_field(rec, 0, "cells");
        int first = 1;
        for (uint32_t row = cells == NT_JSON_NONE ? NT_JSON_NONE : nt_json_first(rec, cells); row != NT_JSON_NONE; row = nt_json_after(rec, cells, row))
            for (uint32_t v = nt_json_first(rec, row); v != NT_JSON_NONE; v = nt_json_after(rec, row, v), first = 0)
                catalog_put(&t, "%s%.0f", first ? "" : ",", number_at(rec, v));
        catalog_put(&t, "]},{\"op\":\"box\",\"id\":\"old.cell-art-at-%.0f\",\"parent\":\"shell.art-%s\",\"kind\":\"stack\",\"offset\":[%.0f,%.0f],"
                        "\"item\":{\"columns\":{\"min\":%d,\"max\":%d,\"bounded\":true},\"rows\":{\"min\":%d,\"max\":%d,\"bounded\":true}}},",
                    slots[k], layer, catalog_number(rec, "x", 0), catalog_number(rec, "y", 0), w, w, h, h);
        catalog_put(&t, "{\"op\":\"sdk.cell-art\",\"id\":\"old.cell-art-view-%.0f\",\"parent\":\"old.cell-art-at-%.0f\",\"art\":\"%s.art\",\"opacity\":%.17g}",
                    slots[k], slots[k], rid, catalog_number(rec, "alpha", 1));
    }
    catalog_put(&t, "]");
    const NtResult result = any ? catalog_run(c, &t) : NT_RESULT_OK;
    catalog_text_free(&t);
    return result;
}

static NtResult put_slots(NtSceneContext *c, const double slots[4])
{
    CatalogText t = {0};
    catalog_put(&t, "{\"op\":\"catalog.cell-art-slots\",\"id\":\"old.cell-art-slots\",\"parent\":\"shell.records\",\"slots\":[%.0f,%.0f,%.0f,%.0f]}",
                slots[0], slots[1], slots[2], slots[3]);
    const NtResult r = catalog_run(c, &t);
    catalog_text_free(&t);
    return r;
}

static NtResult art_apply(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    double slots[4];
    art_slots(c, slots);
    const double id = nt_scene_number(nt_scene_get(a, "id"));
    int slot = -1;
    for (int k = 0; k < 4; k++) if (slots[k] == id) slot = k;
    for (int k = 0; slot < 0 && k < 4; k++) if (!slots[k]) { slots[k] = id; slot = k; }
    const NtResult r = put_slots(c, slots);
    return r ? r : art_emit(c);
}

static NtResult art_remove(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    double slots[4];
    art_slots(c, slots);
    const double id = nt_scene_number(nt_scene_get(a, "id"));
    char rid[64];
    catalog_record_id("cell-art", id, rid);
    CatalogText t = {0};
    NtResult r = NT_RESULT_OK;
    for (int k = 0; !r && k < 4; k++) {
        if (slots[k] != id) continue;
        slots[k] = 0;
        catalog_put(&t, "[{\"op\":\"remove\",\"id\":\"old.cell-art-at-%.0f\"},{\"op\":\"remove\",\"id\":\"%s\"},{\"op\":\"remove-resource\",\"id\":\"%s.art\"}]",
                    id, rid, rid);
        r = catalog_run(c, &t);
    }
    catalog_text_free(&t);
    return r ? r : put_slots(c, slots);
}

static const NtSceneField state_fields[] = {
    {.name = "state", .type = NT_SCENE_JSON, .flags = 0, .help = "The folded old material slot."},
};
static const NtSceneField slot_fields[] = {
    {.name = "slots", .type = NT_SCENE_JSON, .flags = 0, .help = "The old cell art ids by slot; zero is free."},
};

NtResult catalog_register_assets(NtScene *scene, CatalogMaterialStatic *material_static)
{
    *material_static = screen_material_static;
    const NtSceneOp state = {.name = "catalog.material-state", .help = "An old material slot, folded over its commands.",
                             .kind = NT_SCENE_OP_ELEMENT, .fields = state_fields, .field_count = 1, .apply = state_realize};
    const NtSceneOp slots = {.name = "catalog.cell-art-slots", .help = "The old cell art slots.", .kind = NT_SCENE_OP_ELEMENT,
                             .fields = slot_fields, .field_count = 1, .apply = state_realize};
    NtResult r = nt_scene_register(scene, &state);
    if (!r) r = nt_scene_register(scene, &slots);
    const CatalogOp art[] = {
        {.name = "cell-art", .supported = "id width height cells x y alpha layer",
         .drives = "art (nt_cell_art_from_words), sdk.cell-art (nt_cell_art_mount: nearest mix over the flattened cell), box offsets",
         .check = art_check, .apply = art_apply},
        {.name = "remove-cell-art", .supported = "id", .drives = "remove, remove-resource", .check = art_check, .apply = art_remove,
         .flags = CATALOG_NO_RECORD},
    };
    for (size_t i = 0; !r && i < 2; i++) r = catalog_implement(scene, &art[i]);
    const CatalogOp material = {
        .name = "material", .supported = "id space channels channels.* alpha alpha.* hueStep scope blend gradient spacing index index.* colors",
        .drives = "catalog.material-state; nt_paint_sample_index_rgba (channel paint, NT_MATH_TABLE) for text and widgets; opaque static simulation inks",
        .check = material_check, .apply = material_apply, .flags = CATALOG_NO_RECORD};
    return r ? r : catalog_implement(scene, &material);
}
