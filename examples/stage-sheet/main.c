/* Stage Sheet: the 14 nocturne-tui-sdk stage component kinds, mounted from
 * stock SDK components with the old node fields.
 *
 *   stage_sheet [options] key=value ...      one stage node
 *   stage_sheet [options] --nodes FILE       one node per line, drawn in order
 *
 * Options: --size WxH (80x24), --time MS (0), --times MS,MS,... (one tree
 * ticked through each time in order, each frame dumped to PATH.MS),
 * --background RRGGBB (101319),
 * --base RRGGBB (the state-3 dimming base, the background by default),
 * --palette RRGGBB,... (the material palette for colorAnimation 2 and the
 * pie and donut slices), --dump PATH (x y scalar fg bg per cell).
 *
 * Node keys are the old source-stage-component fields: kind, x, y, width,
 * height, state, value, fromValue, changedMs, durationMs, fg, bg,
 * fgOpacity, bgOpacity, style, text (or texthex, UTF-8 in hex), data
 * (comma separated), hueStep, hueSpeed, hueBase, revealMs, hueSaturation,
 * hueBrightness, colorAnimation, glyph and zoom.
 *
 * kind=area and kind=status mirror the old area and status commands and
 * mount stock status areas (<nocturne/notification.h>). An area takes id,
 * parent, x, y (negative counts from the bottom), width, height, padding,
 * margin, border (0 none, 1 rounded, 2 square, 3 double, 4 heavy), alpha,
 * speedX, speedY, fadeMs, gapMs, layout (0 ordered, 1 queue, 2 direct),
 * hideEmpty and material (the old default materials 0 to 3). A status
 * takes id, area, text, mode (0 static to 6 vertical-fade, in the old
 * order), durationMs, priority, startMs, x, y, key, coalesce, important,
 * dwellPerCharacterMs, minDurationMs, maxDurationMs and postMs, the time
 * the message is posted.
 *
 * kind=material id=K with p.<field> lines defines an old pattern material
 * in slot K (the old field names: p.kind=plasma, p.periodMs, p.palette as
 * a comma list, ...); a node with materialId=K+1 takes its colors from it.
 * kind=scene with s.<field> lines is the old source-stage scene (its config
 * values, palette, starPalette, glyphs, novaGlyphs and events), drawn as a
 * backdrop beneath every node. kind=environment (styleName, stars, bg,
 * sampling, starFar, fov, camera), kind=header, kind=prompt and
 * kind=indicator (x, y, text as the frame sequence, durationMs as the
 * step, material) draw the rest of the old screen.
 *
 * Each kind is a stock component: label, panel, rule, item, cursor, wait,
 * progress, digits and plot. The old look comes from their options and
 * skins, and from paint hooks that carry the old formulas: the per-cell
 * hue animations, the reveal, and the old cell compositing rule (an
 * opacity mix over the flattened background, a translucent fill that
 * fades the glyph beneath, braille dots that join the dots already in a
 * cell). Values that tween are sampled from <nocturne/animation.h> on the
 * tree clock and set on the components before each tick.
 */
#include <nocturne/animation.h>
#include <nocturne/backdrop.h>
#include <nocturne/component.h>
#include <nocturne/controls.h>
#include <nocturne/layout.h>
#include <nocturne/material.h>
#include <nocturne/notification.h>
#include <nocturne/paint_mix.h>
#include <nocturne/paint_sample.h>
#include <nocturne/prompt.h>
#include <nocturne/plot.h>
#include <nocturne/present.h>
#include <nocturne/widgets.h>

#include "asset_lab.h"
#include "camera_sky.h"
#include "stage_scene.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { TEXT, BOX, RULE, BUTTON, ITEM, CURSOR, PROGRESS, BARS, PIE, DONUT, SCATTER, LINE, DIGITS, EDGE, AREA, STATUS,
       MATERIAL, SCENE, ENVIRONMENT, HEADER, PROMPT, INDICATOR, KIND_COUNT };
static const char *const kind_names[KIND_COUNT] = {
    "text", "box", "rule", "button", "item", "cursor", "progress", "bars", "pie", "donut", "scatter", "line", "digits",
    "edge", "area", "status", "material", "scene", "environment", "header", "prompt", "indicator"};
enum { TEXT_LIMIT = 1024, DATA_LIMIT = 1024, NODE_LIMIT = 2048, INK_LIMIT = 8 * NODE_LIMIT };

typedef struct Node {
    int kind;
    int32_t x, y, w, h, state, value, from, duration, fga, bga, style;
    int32_t hue_step, hue_speed, hue_base, reveal, saturation, brightness, animation, glyph, zoom;
    uint64_t changed;
    uint32_t fg, bg;
    uint32_t text[TEXT_LIMIT];
    size_t text_count;
    int32_t data[DATA_LIMIT];
    size_t data_count;
    /* Areas and status messages, as the old commands. */
    int32_t id, parent, padding, margin, border, layout, hide_empty, material, fade, gap;
    double alpha, speed_x, speed_y;
    int32_t area, mode, priority, coalesce, important, dwell, min_ms, max_ms, post;
    bool has_duration;
    uint64_t start;
    char key[64];
    /* Materials: the old material command's pattern, and a stage node's materialId. */
    int32_t material_id;
    SourcePattern pattern;
    bool has_pattern, scope;
    NtPaintTrack alpha_track;
    /* The old environment: a style name, star count, sampling and camera. */
    char style_name[24], sampling[16];
    int32_t stars;
    double star_far, fov, camera[6];
    bool has_camera;
} Node;

typedef struct Scene {
    NtTree *tree;
    uint32_t columns;
    NtNodeId screen;
    uint32_t background, base;
    uint32_t palette[32];
    size_t palette_count;
} Scene;

/* ---- The old integer formulas: the look this example reproduces. ---- */

static int32_t sin_q30[4097];

static void tables(void)
{
    for (int i = 0; i <= 4096; ++i) sin_q30[i] = (int32_t)llround(sin(6.283185307179586 * i / 4096) * 1073741824.0);
}

static int32_t clampi(int32_t n, int32_t lo, int32_t hi) { return n < lo ? lo : n > hi ? hi : n; }
static int32_t modp(int64_t n, int32_t d) { const int64_t r = n % d; return (int32_t)(r < 0 ? r + d : r); }

static int32_t sin1024(int32_t phase)
{
    const int64_t v = (int64_t)sin_q30[modp(phase, 1024) * 4] * 1000;
    return (int32_t)(v >= 0 ? (v + (1LL << 29)) / (1LL << 30) : (v - (1LL << 29)) / (1LL << 30));
}

static uint32_t mix(uint32_t a, uint32_t b, int32_t p)
{
    p = clampi(p, 0, 1000);
    uint32_t out = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        const int32_t av = (int32_t)(a >> shift & 255), bv = (int32_t)(b >> shift & 255);
        out |= (uint32_t)(av + (bv - av) * p / 1000) << shift;
    }
    return out;
}

static uint32_t hsv(int64_t hue, int32_t saturation, int32_t value)
{
    const int32_t h = modp(hue, 360), c = value * saturation / 1000, within = h % 120;
    const int32_t x = c * (60 - (within > 60 ? within - 60 : 60 - within)) / 60, m = value - c;
    int32_t r = 0, g = 0, b = 0;
    switch (h / 60) {
    case 0: r = c; g = x; break;
    case 1: r = x; g = c; break;
    case 2: g = c; b = x; break;
    case 3: g = x; b = c; break;
    case 4: r = x; b = c; break;
    default: r = c; b = x; break;
    }
    return (uint32_t)((r + m) * 255 / 1000) << 16 | (uint32_t)((g + m) * 255 / 1000) << 8 |
           (uint32_t)((b + m) * 255 / 1000);
}

/* OKLCH in Q20 fixed point, gamut-reduced by chroma bisection. */
static int64_t cube(int64_t x) { return (x * x / 1048576LL) * x / 1048576LL; }

static void ok_linear(int32_t l, int32_t c, int32_t h, int64_t out[3])
{
    const int64_t L = (int64_t)l * 1048576 / 1000, C = (int64_t)c * 1048576 / 10000;
    const int32_t phase = (int32_t)((int64_t)modp(h, 360000) * 1024 / 360000);
    const int64_t a = C * sin1024(phase + 256) / 1000, b = C * sin1024(phase) / 1000;
    const int64_t ll = cube(L + (396338 * a + 215804 * b) / 1000000), m = cube(L - (105561 * a + 63854 * b) / 1000000);
    const int64_t s = cube(L - (89484 * a + 1291486 * b) / 1000000);
    out[0] = (4076742 * ll - 3307712 * m + 230970 * s) / 1000000;
    out[1] = (-1268438 * ll + 2609757 * m - 341319 * s) / 1000000;
    out[2] = (-4196 * ll - 703419 * m + 1707615 * s) / 1000000;
}

static int in_gamut(const int64_t v[3])
{
    return v[0] >= 0 && v[0] <= 1048576 && v[1] >= 0 && v[1] <= 1048576 && v[2] >= 0 && v[2] <= 1048576;
}

static double srgb_decode(double c) { return c <= .04045 ? c / 12.92 : pow((c + .055) / 1.055, 2.4); }

static uint32_t oklch(int32_t l, int32_t c, int32_t h)
{
    if (!l) return 0;
    if (l == 1000) return 0xffffff;
    int64_t v[3];
    ok_linear(l, c, h, v);
    if (!in_gamut(v)) {
        int lo = 0, hi = c;
        for (int i = 0; i < 14 && lo < hi; ++i) {
            const int middle = (lo + hi + 1) / 2;
            ok_linear(l, middle, h, v);
            if (in_gamut(v)) lo = middle; else hi = middle - 1;
        }
        ok_linear(l, lo, h, v);
    }
    uint32_t out = 0;
    for (int k = 0; k < 3; ++k) {
        int lo = 0, hi = 255;
        while (lo < hi) {
            const int middle = (lo + hi) / 2;
            if (v[k] > llround(srgb_decode((middle + .5) / 255) * 1048576)) lo = middle + 1; else hi = middle;
        }
        out = out << 8 | (uint32_t)lo;
    }
    return out;
}

static int32_t smooth(int32_t p) { return (int32_t)((int64_t)p * p * (3000 - 2 * p) / 1000000); }

/* ---- Materials: the old pattern materials, as paint data. ----
 * Each material is two NtPaint samplers over one old pattern record
 * (examples/asset-lab/source_pattern.c): the palette at a phase, which
 * colors colorAnimation 2 and pie slices, and the pattern at a screen
 * cell, which replaces the ink and fill of a node that names the material.
 * Slot 16 is the scene's own palette. */
enum { MATERIAL_SLOTS = 16 };
typedef struct Material {
    SourcePattern pattern;
    NtPaint palette, field;
    bool used;                 /* A pattern is set. */
    NtPaintTrack alpha;        /* The old material's alpha track; constant one unless set. */
    bool scope;                /* The alpha track steps with the node id. */
} Material;
static Material materials[MATERIAL_SLOTS + 1];

/* The old palette at a 1024-step phase: a loop, mirror or hard stops
 * through the colors, or an HSV or RGB-sine ramp. */
uint32_t palette_phase(const SourcePattern *c, int64_t phase)
{
    if (c->color_mode == 1) return hsv(phase * 360 / 1024 + c->hue_offset_degrees, 1000, 1000);
    if (c->color_mode == 2)
        return (uint32_t)((sin1024((int32_t)modp(phase, 1024)) + 1000) * 255 / 2000) << 16 |
               (uint32_t)((sin1024((int32_t)modp(phase + 341, 1024)) + 1000) * 255 / 2000) << 8 |
               (uint32_t)((sin1024((int32_t)modp(phase + 683, 1024)) + 1000) * 255 / 2000);
    const int32_t count = (int32_t)c->palette_count;
    if (count == 1) return c->palette[0];
    int32_t p, index;
    if (c->gradient_wrap == 1) {
        p = modp(phase, 2048);
        if (p > 1024) p = 2048 - p;
        p *= count - 1;
        index = p / 1024;
        if (index >= count - 1) return c->palette[count - 1];
    } else {
        p = modp(phase, 1024) * count;
        index = p / 1024;
    }
    int32_t blend = (p % 1024) * 1000 / 1024;
    if (c->interpolation) blend = smooth(blend);
    if (c->gradient_wrap == 2) blend = 0;
    return mix(c->palette[index], c->palette[(index + 1) % count], blend);
}

static NtResult palette_paint(void *user, NtPaintSample sample, double index, NtColor *out)
{
    (void)sample;
    const uint32_t c = palette_phase(user, (int64_t)llround(index));
    *out = nt_color_from_rgba((NtRgba){(uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c, 255});
    return NT_RESULT_OK;
}

static void material_define(size_t slot, const SourcePattern *pattern)
{
    Material *m = &materials[slot];
    if (!pattern) { m->used = false; return; }
    m->pattern = *pattern;
    m->palette = (NtPaint){.kind = NT_PAINT_SAMPLER, .opacity = 1};
    m->palette.content.sampler = (NtPaintSampler){.sample = palette_paint, .user = &m->pattern};
    m->field = (NtPaint){.kind = NT_PAINT_SAMPLER, .opacity = 1};
    m->field.content.sampler = (NtPaintSampler){.sample = source_pattern_paint, .user = &m->pattern};
    m->used = true;
}

/* An old materialId names slot id - 1; only a slot with a pattern changes the look. */
static const Material *node_material(const Node *n)
{
    return n->material_id >= 1 && n->material_id <= MATERIAL_SLOTS && materials[n->material_id - 1].used ?
           &materials[n->material_id - 1] : NULL;
}

/* The old material's alpha at the node, in permille: every opacity the
 * node writes is scaled by it, pattern or not. */
static int32_t material_alpha(const Node *n, NtTimeUs now)
{
    if (n->material_id < 1 || n->material_id > MATERIAL_SLOTS) return 1000;
    const Material *m = &materials[n->material_id - 1];
    double value = 1;
    if (nt_paint_track_sample(&m->alpha, now, m->scope ? n->id : 0, &value) != NT_RESULT_OK) return 1000;
    value = value < 0 ? 0 : value > 1 ? 1 : value;
    return (int32_t)(uint32_t)(value * 1000.0);
}

static uint32_t palette_color(const Node *n, int64_t phase)
{
    const Material *m = node_material(n);
    NtRgba out = {0};
    nt_paint_sample_index_rgba(&(m ? m : &materials[MATERIAL_SLOTS])->palette, (NtPaintSample){0}, (double)phase,
                               (NtRgbaConversion){0}, &out);
    return (uint32_t)out.red << 16 | (uint32_t)out.green << 8 | out.blue;
}

static uint64_t milliseconds(NtTimeUs now) { return now / 1000; }
static uint32_t packed(NtRgba c) { return (uint32_t)c.red << 16 | (uint32_t)c.green << 8 | c.blue; }

/* The ink of glyph or dot number index at time t. */
/* A node's color is a paint sampled at the glyph or dot index on the
 * clock: solid for colorAnimation 0, and for 1 to 3 the old formulas as
 * samplers (integer HSV, the material palette, fixed-point OKLCH). */
static NtResult hue_paint(void *user, NtPaintSample sample, double at, NtColor *out)
{
    const Node *n = user;
    const int64_t index = (int64_t)llround(at), phase = (int64_t)((sample.elapsed_us / 1000) % 360000);
    uint32_t color;
    if (n->animation == 1) color = hsv((int64_t)n->hue_base + index * n->hue_step + phase * n->hue_speed / 1000,
                                       n->saturation, n->brightness);
    else if (n->animation == 2) color = palette_color(n, index * 37 + phase * n->hue_speed / 350);
    else color = oklch(n->brightness, n->saturation * 4,
                       modp((int64_t)n->hue_base * 1000 + index * n->hue_step * 1000 + phase * n->hue_speed, 360000));
    *out = nt_color_from_rgba((NtRgba){(uint8_t)(color >> 16), (uint8_t)(color >> 8), (uint8_t)color, 255});
    return NT_RESULT_OK;
}

static NtPaint node_paint(const Node *n)
{
    NtPaint paint = {.kind = n->animation ? NT_PAINT_SAMPLER : NT_PAINT_SOLID, .opacity = 1};
    if (n->animation) paint.content.sampler = (NtPaintSampler){.sample = hue_paint, .user = (void *)n};
    else paint.content.solid = nt_color_from_rgba((NtRgba){(uint8_t)(n->fg >> 16), (uint8_t)(n->fg >> 8),
                                                            (uint8_t)n->fg, 255});
    return paint;
}

/* The ink of glyph or dot number index at time t (milliseconds), dimmed
 * toward the base in state 3. */
static uint32_t node_color(const Scene *scene, const Node *n, int64_t index, uint64_t t)
{
    const NtPaint paint = node_paint(n);
    NtRgba ink = {0};
    nt_paint_sample_index_rgba(&paint, (NtPaintSample){.x = 0, .y = 0, .elapsed_us = t * 1000, .motion = NT_MOTION_FULL}, (double)index,
                               (NtRgbaConversion){0}, &ink);
    const uint32_t color = packed(ink);
    return n->state == 3 ? mix(scene->base, color, 330) : color;
}

static uint64_t age_ms(const Node *n, uint64_t t) { return t >= n->changed ? t - n->changed : 0; }

static int32_t cursor_pulse(uint64_t t) { return (sin1024((int32_t)((int64_t)(t % 1600) * 1024 / 1600)) + 1000) / 2; }

/* The old smoothstep tween in permille: from the SDK's linear progress
 * through the change, truncated the way the old integers were. */
static int32_t tween(int32_t from, int32_t to, const Node *n, NtTimeUs now)
{
    const NtTween line = {.from = 0, .to = 1000, .duration_us = (uint64_t)n->duration * 1000, .delay_us = n->changed * 1000, .easing = NT_LINEAR, .repeat = NT_ONCE};
    NtAnimationSample sample;
    if (!n->duration || nt_tween_sample(&line, now, &sample) != NT_OK) return to;
    if (sample.phase == NT_FINISHED) return to;
    const int32_t p = smooth((int32_t)floor(sample.value + 1e-9));
    return (int32_t)((int64_t)from + ((int64_t)to - from) * p / 1000);
}

/* ---- Cell composition: the old rule, as a paint hook compositor. ---- */

static NtRgba rgba(uint32_t v) { return (NtRgba){(uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v, 255}; }

static uint32_t decode(NtByteView g)
{
    const unsigned char *b = (const unsigned char *)g.data;
    if (!g.count) return 0;
    if (g.count == 1) return b[0];
    if (g.count == 2) return ((b[0] & 31u) << 6) | (b[1] & 63u);
    if (g.count == 3) return ((b[0] & 15u) << 12) | ((b[1] & 63u) << 6) | (b[2] & 63u);
    return ((b[0] & 7u) << 18) | ((b[1] & 63u) << 12) | ((b[2] & 63u) << 6) | (b[3] & 63u);
}

static size_t encode(uint32_t scalar, char *out)
{
    if (scalar < 0x80) { out[0] = (char)scalar; return 1; }
    if (scalar < 0x800) { out[0] = (char)(0xc0 | scalar >> 6); out[1] = (char)(0x80 | (scalar & 63)); return 2; }
    if (scalar < 0x10000) {
        out[0] = (char)(0xe0 | scalar >> 12); out[1] = (char)(0x80 | (scalar >> 6 & 63));
        out[2] = (char)(0x80 | (scalar & 63)); return 3;
    }
    out[0] = (char)(0xf0 | scalar >> 18); out[1] = (char)(0x80 | (scalar >> 12 & 63));
    out[2] = (char)(0x80 | (scalar >> 6 & 63)); out[3] = (char)(0x80 | (scalar & 63)); return 4;
}

static int permitted(uint32_t g)
{
    return (g >= 0x2190 && g <= 0x22ff) || (g >= 0x2500 && g <= 0x25ff) || g == 0x2726 || g == 0x2727 ||
           g == 0x203a || g == 0x2039 || g == 0xd7 || g == 0xb0 || (g >= 32 && g <= 126) ||
           (g >= 0x2800 && g <= 0x28ff) || g == 0xb7 || g == 0x2022 || g == 0x2219 || g == 0x22c5 ||
           g == 0x22c6 || g == 0x207a || g == 0x2217;
}

/* What a glyph hook maps a written glyph to: the old glyph or dot index. */
typedef enum Role { ROLE_FILL, ROLE_TEXT, ROLE_BORDER, ROLE_RULE, ROLE_ALONG, ROLE_BAR, ROLE_ITEM, ROLE_CURSOR,
                    ROLE_DOTS, ROLE_DIGITS } Role;

typedef struct Ink {
    const Scene *scene;
    const Node *node;
    Role role;
    int32_t base;            /* Bars: the bar's first index. Text: the first glyph index. */
    bool vertical;
    char glyph[5];           /* Storage for a composed glyph. */
    NtCellPoint origin;      /* The component's (0, 0) on the screen, where materials sample. */
} Ink;

static Ink inks[INK_LIMIT];
static size_t ink_count;

static Ink *ink_for(const Scene *scene, const Node *node, Role role, int32_t dx, int32_t dy)
{
    if (ink_count == INK_LIMIT) return NULL;
    inks[ink_count] = (Ink){scene, node, role, 0, false, {0}, {node->x + dx, node->y + dy}};
    return &inks[ink_count++];
}

/* Text index k of the glyph written sequence-th: newlines take an index but no cell. */
static int64_t text_index(const Node *n, uint32_t sequence)
{
    uint32_t seen = 0;
    for (size_t k = 0; k < n->text_count; ++k) {
        if (n->text[k] == '\n') continue;
        if (seen++ == sequence) return (int64_t)k;
    }
    return -1;
}

static int64_t revealed(const Node *n, uint64_t t)
{
    const uint64_t age = age_ms(n, t);
    if (n->reveal > 0 && age / (uint32_t)n->reveal < n->text_count) return (int64_t)(age / (uint32_t)n->reveal);
    return (int64_t)n->text_count;
}

/* A node with a pattern material takes the pattern's color at each of its
 * screen cells, on the frame clock, in place of its own. */
static bool pattern_at(const Ink *ink, NtCellPoint lead, NtTimeUs now, NtMotionPolicy motion, uint32_t *color)
{
    const Material *m = node_material(ink->node);
    if (!m) return false;
    const NtMaterialHook sampler = {.origin = ink->origin};
    NtRgba out;
    if (nt_material_sample(&sampler, &m->field, lead, now, motion, &out) != NT_RESULT_OK) return false;
    *color = packed(out);
    return true;
}

static NtResult stage_glyph(void *user, NtPaintCell *cell, bool *keep)
{
    const Ink *ink = user;
    const Node *n = ink->node;
    const uint64_t t = milliseconds(cell->now);
    const int32_t x = cell->lead.x, y = cell->lead.y, w = n->w, h = n->h;
    int64_t index = 0;
    switch (ink->role) {
    case ROLE_TEXT:
        index = text_index(n, cell->sequence);
        if (index < 0 || index >= revealed(n, t)) *keep = false;
        break;
    case ROLE_ITEM:
        /* The mark is the state glyph and a gap the old item never drew;
         * the label follows as text. */
        if (cell->sequence == 1) *keep = false;
        else if (cell->sequence >= 2) {
            index = text_index(n, cell->sequence - 2);
            if (index < 0 || index >= revealed(n, t)) *keep = false;
        }
        break;
    case ROLE_BORDER:
        if (y == 0) index = x == w - 1 ? w : x;
        else if (y == h - 1) index = x == 0 ? h : x == w - 1 ? w + h : w + h + x;
        else index = x == 0 ? y : w + y;
        break;
    case ROLE_RULE: index = ink->vertical ? y : x; break;
    case ROLE_ALONG: index = x; break;
    case ROLE_BAR: index = ink->base + y; break;
    default: break;
    }
    uint32_t color = ink->role == ROLE_DIGITS ? packed(cell->style.foreground) : node_color(ink->scene, n, index, t);
    if (ink->role == ROLE_CURSOR) color = mix(ink->scene->base, color, 400 + cursor_pulse(t) * 600 / 1000);
    pattern_at(ink, cell->lead, cell->now, cell->motion, &color);
    cell->style.foreground = rgba(color);
    return NT_RESULT_OK;
}

static NtResult stage_segment(void *user, NtDigitsSegment segment, NtRgba *color)
{
    const Ink *ink = user;
    *color = rgba(node_color(ink->scene, ink->node, (int64_t)segment.slot * 6 + segment.segment,
                             milliseconds(segment.now)));
    return NT_RESULT_OK;
}

/* The old digit face: four by five cells, segments numbered as the old
 * ones are (top, upper left, upper right, middle, lower left, lower right,
 * bottom), each a column, row, length and glyph. */
static NtResult old_digit_cell(void *user, char character, uint32_t x, uint32_t y, NtDigitsCell *out)
{
    (void)user;
    static const unsigned masks[10] = {119, 36, 93, 109, 46, 107, 123, 37, 127, 111};
    static const uint8_t strokes[7][4] = {{1, 0, 2, 0}, {0, 1, 1, 2}, {3, 1, 1, 2}, {1, 2, 2, 0}, {0, 3, 1, 2},
                                          {3, 3, 1, 2}, {1, 4, 2, 1}};
    static const char *const glyphs[3] = {"▄", "▀", "█"};
    const unsigned mask = character >= '0' && character <= '9' ? masks[character - '0'] : character == '-' ? 8 : 0;
    *out = (NtDigitsCell){.glyph = {.utf8 = {0}, .length = 0}, .segment = 0};
    for (uint32_t j = 0; j < 7; ++j) {
        const uint8_t *s = strokes[j];
        if ((mask >> j & 1) && y == s[1] && x >= s[0] && x < (uint32_t)s[0] + s[2])
            *out = (NtDigitsCell){.glyph = nt_glyph_text(glyphs[s[3]]), .segment = j};
    }
    return NT_RESULT_OK;
}

static int half_block(uint32_t g) { return g == 0x2580 || g == 0x258c; }

/* The old frame keeps an empty cell as an upper half block in its own
 * background color. Glyphs mix over the flattened background by the node
 * opacity, fills fade the glyph beneath toward the new background, and
 * braille dots join the dots already in the cell. */
static NtResult stage_blend(void *user, NtPaintBlend *cell)
{
    Ink *ink = user;
    const Node *n = ink->node;
    const uint32_t under = cell->beneath_glyph.count ? decode(cell->beneath_glyph) : 0x2580;
    const uint32_t under_bg = packed(cell->beneath.background);
    const uint32_t under_fg = cell->beneath_glyph.count ? packed(cell->beneath.foreground) : under_bg;
    const uint32_t flat = half_block(under) || under == 0x2584 ? mix(under_bg, under_fg, 500) : under_bg;
    uint32_t glyph = under, fg = under_fg, bg = under_bg;
    const int32_t scale = material_alpha(n, cell->now), fga = n->fga * scale / 1000, bga = n->bga * scale / 1000;
    if (cell->fill) {
        uint32_t fill = packed(cell->style.background);
        pattern_at(ink, cell->lead, cell->now, cell->motion, &fill);
        bg = mix(flat, fill, bga);
        fg = mix(under_fg, bg, bga);
        if (n->bga == 1000) glyph = ' ';
    } else if (!n->fga) {
        /* A transparent node writes nothing. */
    } else if (ink->role == ROLE_DOTS) {
        const uint32_t dots = decode(cell->glyph) - 0x2800;
        if (under < 0x2800 || under > 0x28ff) {
            glyph = 0x2800;
            bg = half_block(under) ? mix(under_bg, under_fg, 500) : under_bg;
        }
        glyph |= dots;
        uint32_t color = packed(cell->style.foreground);
        pattern_at(ink, cell->lead, cell->now, cell->motion, &color);
        fg = mix(bg, color, fga);
    } else {
        const uint32_t source = decode(cell->glyph), color = packed(cell->style.foreground);
        const int tint = ink->role == ROLE_CURSOR && n->style % 5 == 0 && under != ' ' && !half_block(under);
        if (tint) {
            const uint32_t base = half_block(under) ? mix(under_bg, under_fg, 500) : under_bg;
            bg = mix(base, node_color(ink->scene, n, 0, milliseconds(cell->now)),
                     400 + cursor_pulse(milliseconds(cell->now)) / 3);
            pattern_at(ink, cell->lead, cell->now, cell->motion, &bg);
            bg = mix(under_bg, bg, scale);
        } else {
            glyph = permitted(source) ? source : '?';
            fg = mix(flat, color, fga);
            bg = flat;
        }
    }
    /* A half block in its background color is the old empty cell. */
    const bool empty = glyph == 0x2580 && fg == bg;
    cell->glyph = empty ? (NtByteView){0} : (NtByteView){ink->glyph, encode(glyph, ink->glyph)};
    cell->style = (NtCellStyle){.foreground = empty ? (NtRgba){0} : rgba(fg), .background = rgba(bg)};
    return NT_RESULT_OK;
}

static NtResult hook(Scene *scene, NtNodeId node, Ink *ink, bool recolor)
{
    if (!ink) return NT_RESULT_ALLOCATION_FAILED;
    const Node *n = ink->node;
    /* Repaint on a cadence whenever a formula here reads the clock. */
    const bool timed = n->animation || ink->role == ROLE_CURSOR || node_material(n) ||
        (n->material_id >= 1 && n->material_id <= MATERIAL_SLOTS) ||
        (n->reveal > 0 && (ink->role == ROLE_TEXT || ink->role == ROLE_ITEM));
    const NtPaintHook paint = {.glyph = recolor ? stage_glyph : NULL, .blend = stage_blend,
                               .user = ink, .repaint_us = timed ? 20000 : 0};
    return nt_tree_set_paint_hook(scene->tree, node, &paint);
}

/* ---- Mounting. ---- */

static const NtMountOptions plain = {.enabled = true, .focusable = false, .hit_testable = false};

/* A transparent placement: its one child sits at x, y with size w by h. */
static NtResult at(Scene *scene, NtNodeId parent, int32_t x, int32_t y, int32_t w, int32_t h, NtNodeId *out)
{
    const NtBoxItem item = {.columns = {.min = (uint32_t)w, .max = (uint32_t)w, .bounded = true}, .rows = {.min = (uint32_t)h, .max = (uint32_t)h, .bounded = true}, .grow_columns = false, .grow_rows = false};
    /* Padding for a position on the screen, an offset for one before it. */
    const NtBoxLayout layout = {.kind = NT_BOX_LAYOUT_STACK, .padding = {.left = (uint32_t)(x > 0 ? x : 0), .top = (uint32_t)(y > 0 ? y : 0), .right = 0, .bottom = 0}, .gap = 0,
                                .horizontal = NT_BOX_START, .vertical = NT_BOX_START, .fallback = item, .items = NULL, .item_count = 0, .offset = {x < 0 ? x : 0, y < 0 ? y : 0}};
    return nt_box_layout_mount(scene->tree, parent, plain, &layout, out);
}

static NtResult label(Scene *scene, NtNodeId parent, const Node *n, int32_t x, int32_t y, int32_t w, int32_t h)
{
    if (w < 1 || h < 1 || !n->text_count) return NT_RESULT_OK;
    static char utf8[NODE_LIMIT][4 * TEXT_LIMIT];
    static size_t used;
    if (used == NODE_LIMIT) return NT_RESULT_ALLOCATION_FAILED;
    char *bytes = utf8[used++];
    size_t count = 0;
    for (size_t k = 0; k < n->text_count; ++k) count += encode(n->text[k], bytes + count);
    NtNodeId place, node;
    const NtLabelOptions options = {.text = {bytes, count}, .style = {.width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_ONE}, .wrap = NT_WRAP_CLUSTER,
        .align = NT_TEXT_ALIGN_START, .direction = NT_DIRECTION_LTR, .tab_stop = 4, .ellipsis = false, .color = {.foreground = rgba(n->fg), .background = {0}}}};
    NtResult result = at(scene, parent, x, y, w, h, &place);
    if (result == NT_RESULT_OK) result = nt_label_mount(scene->tree, place, plain, &options, &node);
    return result == NT_RESULT_OK ? hook(scene, node, ink_for(scene, n, ROLE_TEXT, x, y), true) : result;
}

static NtResult box(Scene *scene, NtNodeId parent, const Node *n)
{
    if (n->w < 2 || n->h < 2) return NT_RESULT_OK;
    static const NtBorderStyle styles[4] = {NT_BORDER_ROUNDED, NT_BORDER_SQUARE, NT_BORDER_DOUBLE, NT_BORDER_HEAVY};
    const NtPanelOptions options = {.framed = true, .border = {.foreground = rgba(n->fg), .background = {0}},
                                    .glyphs = nt_border_glyphs(styles[n->style % 4])};
    NtNodeId place, node;
    NtResult result = at(scene, parent, 0, 0, n->w, n->h, &place);
    if (result == NT_RESULT_OK) result = nt_panel_mount(scene->tree, place, plain, &options, &node);
    return result == NT_RESULT_OK ? hook(scene, node, ink_for(scene, n, ROLE_BORDER, 0, 0), true) : result;
}

static NtResult rule(Scene *scene, NtNodeId parent, const Node *n)
{
    static const char *const sets[12] = {"────", "━━━━", "════", "·⋅∙·", "⠁⠈⠐⠂", "▁▂▃▂", "››› ", "▀▄▀▄",
                                         "╴ ╶ ", "╱╲╱╲", " ∙•∙", "○·○·"};
    const int style = n->style % 12;
    const bool vertical = n->h > n->w;
    NtGlyphPattern pattern = nt_glyph_pattern(vertical && style < 3 ? (style == 0 ? "│" : style == 1 ? "┃" : "║") :
                                              sets[style], 150000);
    pattern.backward = true;
    const NtRuleOptions options = {.vertical = vertical, .color = {.foreground = rgba(n->fg), .background = {0}}, .pattern = pattern};
    NtNodeId place, node;
    NtResult result = at(scene, parent, 0, 0, vertical ? 1 : n->w, vertical ? n->h : 1, &place);
    if (result == NT_RESULT_OK) result = nt_rule_mount(scene->tree, place, plain, options, &node);
    if (result != NT_RESULT_OK) return result;
    Ink *ink = ink_for(scene, n, ROLE_RULE, 0, 0);
    if (ink) ink->vertical = vertical;
    return hook(scene, node, ink, true);
}

static NtGlyphRamp progress_ramp(int style)
{
    if (style == 0) return nt_glyph_ramp(NT_RAMP_EIGHTHS_RIGHT);
    NtGlyphRamp ramp = {.count = 9};
    ramp.steps[0] = nt_glyph_text(style == 1 ? "─" : "□");
    for (int i = 1; i < 9; ++i) ramp.steps[i] = nt_glyph_text(style == 1 ? "▄" : "■");
    return ramp;
}

/* Components whose options follow the clock, set again at each frame. */
typedef struct Animated { const Node *node; NtNodeId component; int bar; } Animated;
static Animated animated[NODE_LIMIT * 4];
static size_t animated_count;

static NtResult animate(Scene *scene, NtTimeUs now)
{
    for (size_t i = 0; i < animated_count; ++i) {
        const Animated *a = &animated[i];
        const Node *n = a->node;
        NtResult result = NT_RESULT_OK;
        if (n->kind == PROGRESS || n->kind == BARS) {
            NtProgressOptions options;
            result = nt_progress_get(scene->tree, a->component, &options);
            if (result != NT_RESULT_OK) return result;
            options.value = (uint32_t)clampi(n->kind == PROGRESS ? tween(n->from, n->value, n, now) :
                                             tween(0, clampi(n->data[a->bar], 0, 1000), n, now), 0, 1000);
            result = nt_progress_set(scene->tree, a->component, options);
        }
        if (result != NT_RESULT_OK) return result;
    }
    return NT_RESULT_OK;
}

static NtResult progress(Scene *scene, NtNodeId parent, const Node *n, NtNodeId *out)
{
    const NtProgressOptions options = {.value = 0, .maximum = 1000, .filled = {.foreground = rgba(n->fg), .background = {0}},
                                       .remaining = {.foreground = rgba(n->fg), .background = {0}}, .ramp = progress_ramp(n->style % 3)};
    NtNodeId place;
    NtResult result = at(scene, parent, 0, n->h / 2, n->w, 1, &place);
    if (result == NT_RESULT_OK) result = nt_progress_mount(scene->tree, place, plain, options, out);
    if (result == NT_RESULT_OK) animated[animated_count++] = (Animated){n, *out, 0};
    return result == NT_RESULT_OK ? hook(scene, *out, ink_for(scene, n, ROLE_ALONG, 0, n->h / 2), true) : result;
}

static NtResult bars(Scene *scene, NtNodeId parent, const Node *n)
{
    const int32_t count = (int32_t)n->data_count;
    if (count < 1) return NT_RESULT_OK;
    const int32_t bar = n->w / count > 1 ? n->w / count : 1;
    for (int32_t k = 0; k < count && (int64_t)k * bar < n->w; ++k) {
        const int32_t left = k * bar, right = left + bar - (bar > 2 ? 1 : 0) < n->w ? left + bar - (bar > 2) : n->w;
        const NtProgressOptions options = {.maximum = 1000, .filled = {.foreground = rgba(n->fg), .background = {0}},
                                           .remaining = {.foreground = rgba(n->fg), .background = {0}}, .vertical = true, .reversed = true,
                                           .ramp = nt_glyph_ramp(NT_RAMP_EIGHTHS_UP)};
        NtNodeId place, node;
        NtResult result = at(scene, parent, left, 0, right - left, n->h, &place);
        if (result == NT_RESULT_OK) result = nt_progress_mount(scene->tree, place, plain, options, &node);
        if (result != NT_RESULT_OK) return result;
        animated[animated_count++] = (Animated){n, node, k};
        Ink *ink = ink_for(scene, n, ROLE_BAR, left, 0);
        if (ink) ink->base = k * 5;
        result = hook(scene, node, ink, true);
        if (result != NT_RESULT_OK) return result;
    }
    return NT_RESULT_OK;
}

static NtResult item(Scene *scene, NtNodeId parent, const Node *n)
{
    static const char *const glyphs[4] = {"○ ", "› ", "▶ ", "× "};
    static char utf8[NODE_LIMIT][4 * TEXT_LIMIT];
    static size_t used;
    if (used == NODE_LIMIT) return NT_RESULT_ALLOCATION_FAILED;
    char *bytes = utf8[used++];
    size_t count = 0;
    for (size_t k = 0; k < n->text_count; ++k) count += encode(n->text[k], bytes + count);
    NtControlStyle style = nt_control_style_default();
    style.normal = style.focused = style.engaged = (NtCellStyle){.foreground = rgba(n->fg), .background = {0}};
    style.width = (NtWidthPolicy){.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_ONE};
    style.wrap = NT_WRAP_CLUSTER;
    style.custom_marks = true;
    style.marks.item_off = style.marks.item_on = nt_mark_text(glyphs[n->state]);
    NtNodeId place, node;
    NtResult result = at(scene, parent, 0, 0, n->w, n->h, &place);
    if (result == NT_RESULT_OK)
        result = nt_item_mount(scene->tree, place, plain, (NtByteView){bytes, count}, &style, n->state == 2, &node);
    return result == NT_RESULT_OK ? hook(scene, node, ink_for(scene, n, ROLE_ITEM, 0, 0), true) : result;
}

static NtResult cursor(Scene *scene, NtNodeId parent, const Node *n)
{
    NtNodeId place, node;
    NtResult result = at(scene, parent, 0, 0, 1, 1, &place);
    if (result != NT_RESULT_OK) return result;
    const int style = n->style % 5;
    if (!n->glyph && style == 4) {
        /* A dot that steps around the braille cell every 120 ms. */
        const NtWaitOptions options = {.style = {.foreground = rgba(n->fg), .background = {0}}, .phase_us = 120000,
                                       .frames = nt_glyph_pattern("⠁⠂⠄⠈⠐⠠⡀⢀", 0)};
        result = nt_wait_mount(scene->tree, place, plain, options, &node);
    } else {
        static const char *const glyphs[4] = {"█", "▁", "▏", "▸"};
        const NtCursorOptions options = {.style = {.foreground = rgba(n->fg), .background = {0}}, .visible = true,
                                         .glyph = n->glyph ? nt_glyph_scalar((uint32_t)n->glyph) :
                                                             nt_glyph_text(glyphs[style])};
        result = nt_cursor_mount(scene->tree, place, plain, options, &node);
    }
    return result == NT_RESULT_OK ? hook(scene, node, ink_for(scene, n, ROLE_CURSOR, 0, 0), true) : result;
}

static NtResult digits(Scene *scene, NtNodeId parent, const Node *n)
{
    static char text[NODE_LIMIT][40];
    static size_t used;
    if (used == NODE_LIMIT || n->text_count > 40) return NT_RESULT_OUT_OF_RANGE;
    char *bytes = text[used++];
    for (size_t k = 0; k < n->text_count; ++k) bytes[k] = n->text[k] < 128 ? (char)n->text[k] : ' ';
    Ink *ink = ink_for(scene, n, ROLE_DIGITS, 0, 0);
    if (!ink) return NT_RESULT_ALLOCATION_FAILED;
    const NtDigitsOptions options = {.foreground = rgba(n->fg), .face = NT_DIGITS_CELLS,
        .ink = {.color = stage_segment, .user = ink, .repaint_us = n->animation ? 20000 : 0}, .text = {bytes, n->text_count},
        .scale = (uint32_t)n->zoom, .cells = {.columns = 4, .rows = 5, .gap = 1, .cell = old_digit_cell, .user = NULL}};
    NtNodeId place, node;
    NtResult result = at(scene, parent, 0, 0, n->w, n->h, &place);
    if (result == NT_RESULT_OK) result = nt_digits_mount(scene->tree, place, plain, &options, &node);
    return result == NT_RESULT_OK ? hook(scene, node, ink, true) : result;
}

/* The braille charts place each dot at its old integer sample, on a domain
 * of one unit per sample with both ends on a sample center. */
static NtPlotDatum dot(const Node *n, int64_t px, int64_t py, uint32_t color)
{
    return (NtPlotDatum){.point = {(double)px, (double)(4 * (int64_t)n->h - 1 - py)}, .color = rgba(color)};
}

/* Old pie angle: the first step of the 1024-step sine table at or past the sample's direction. */
static NtResult pie_turn(void *user, NtPoint offset, double *out)
{
    (void)user;
    const int64_t dx = (int64_t)llround(offset.x), dy = (int64_t)llround(offset.y);
    const int32_t ax = (int32_t)(dx < 0 ? -dx : dx), ay = (int32_t)(dy < 0 ? -dy : dy);
    int32_t lo = 0, hi = 256;
    while (lo < hi) {
        const int32_t m = (lo + hi) / 2;
        if ((int64_t)sin1024(m) * ax < (int64_t)sin1024(m + 256) * ay) lo = m + 1; else hi = m;
    }
    const int32_t angle = !dx && !dy ? 0 : dx >= 0 ? (dy >= 0 ? lo : modp(1024 - lo, 1024)) :
                                                      (dy >= 0 ? 512 - lo : 512 + lo);
    *out = modp(angle + 256, 1024) / 1024.0;
    return NT_RESULT_OK;
}

typedef struct Pie { const Node *node; NtNodeId component; NtPlotDatum data[DATA_LIMIT]; } Pie;
static Pie pies[64];
static size_t pie_count;

static NtResult pie_options(const Pie *pie, NtTimeUs now, NtPlotOptions *options)
{
    const Node *n = pie->node;
    const int64_t r = (n->w < 2 * (int64_t)n->h ? n->w : 2 * (int64_t)n->h) - 1, r2 = r * r;
    const int64_t inner = r2 / 100 * 38 + (r2 % 100) * 38 / 100;
    const int32_t reveal = tween(0, 1024, n, now);
    *options = (NtPlotOptions){0};
    options->kind = n->kind == PIE ? NT_PLOT_PIE : NT_PLOT_DONUT;
    options->data = pie->data;
    options->count = n->data_count;
    options->sample_colors = true;
    options->sampling = NT_SAMPLE_BRAILLE;
    options->average = NT_AVERAGE_LAST;
    /* Integer dot positions, inclusive of the rim, exclusive of the hole. */
    options->radius = sqrt((double)r2 + .5);
    options->center = (NtPoint){(n->w + .5) / 2, (2.0 * n->h + .5) / 4};
    options->hole_ratio = inner > 0 ? sqrt(inner - .5) / options->radius : 0;
    if (n->kind == PIE) options->hole_ratio = 0;
    options->visible_degrees = reveal >= 1023 ? 0 : (reveal + .5) * 360 / 1024;
    options->turn = pie_turn;
    return r < 1 || reveal < 0 ? NT_RESULT_OUT_OF_RANGE : NT_RESULT_OK;
}

static NtResult pie(Scene *scene, NtNodeId parent, const Node *n)
{
    if (pie_count == 64) return NT_RESULT_OUT_OF_RANGE;
    Pie *p = &pies[pie_count];
    p->node = n;
    int64_t total = 0;
    for (size_t k = 0; k < n->data_count; ++k) {
        const int32_t weight = n->data[k] > 0 ? n->data[k] : 0;
        total += weight;
        p->data[k] = (NtPlotDatum){.point = {(double)k, (double)weight},
                                   .color = rgba(palette_color(n, (int64_t)k * 1024 / (int64_t)n->data_count))};
    }
    const int64_t r = (n->w < 2 * (int64_t)n->h ? n->w : 2 * (int64_t)n->h) - 1;
    if (!total || r < 1) return NT_RESULT_OK;
    NtPlotOptions options;
    NtResult result = pie_options(p, 0, &options);
    NtNodeId place;
    if (result == NT_RESULT_OK) result = at(scene, parent, 0, 0, n->w, n->h, &place);
    if (result == NT_RESULT_OK) result = nt_plot_mount(scene->tree, place, plain, &options, &p->component);
    if (result != NT_RESULT_OK) return result;
    ++pie_count;
    return hook(scene, p->component, ink_for(scene, n, ROLE_DOTS, 0, 0), false);
}

static NtResult animate_pies(Scene *scene, NtTimeUs now)
{
    for (size_t i = 0; i < pie_count; ++i) {
        NtPlotOptions options;
        NtResult result = pie_options(&pies[i], now, &options);
        if (result == NT_RESULT_OK) result = nt_plot_set(scene->tree, pies[i].component, &options);
        if (result != NT_RESULT_OK) return result;
    }
    return NT_RESULT_OK;
}

typedef struct Series { const Node *node; NtNodeId line, mark; NtPlotDatum data[DATA_LIMIT]; } Series;
static Series series[256];
static size_t series_count;

static uint32_t series_color(const Scene *scene, const Node *n, int64_t index, NtTimeUs now)
{
    return node_color(scene, n, index, milliseconds(now));
}

/* Data colors follow the hue clock, and the edge marker its path. */
static NtResult series_options(const Scene *scene, Series *s, NtTimeUs now, bool marker, NtPlotOptions *options,
                               size_t *count)
{
    const Node *n = s->node;
    const int64_t wide = 2 * (int64_t)n->w - 1, tall = 4 * (int64_t)n->h - 1;
    const int32_t *d = n->data;
    size_t m = 0;
    if (marker) {
        const int points = (int)n->data_count / 2;
        const uint64_t t = milliseconds(now);
        const int phase = (int)(t % 2400) * 1000 / 2400;
        int part = phase * (points - 1) / 1000;
        const int local = phase * (points - 1) % 1000;
        if (part >= points - 1) part = points - 2;
        const int a = d[part * 2], b = d[(part + 1) * 2], c = d[part * 2 + 1], e = d[(part + 1) * 2 + 1];
        const int64_t px = (int64_t)(a + (b - a) * local / 1000) * wide / 1000;
        const int64_t py = (int64_t)(c + (e - c) * local / 1000) * tall / 1000;
        s->data[m++] = dot(n, px, py, 0xf2e6d4);
        s->data[m++] = dot(n, px + 1, py, 0xf2e6d4);
    } else if (n->kind == SCATTER) {
        for (size_t k = 0; k + 1 < n->data_count; k += 2)
            s->data[m++] = dot(n, clampi(d[k], 0, 1000) * wide / 1000, (1000 - clampi(d[k + 1], 0, 1000)) * tall / 1000,
                               series_color(scene, n, (int64_t)k * 7, now));
    } else if (n->kind == LINE) {
        const size_t points = n->data_count;
        for (size_t k = 0; k < points; ++k)
            s->data[m++] = dot(n, points == 1 ? 0 : (int64_t)k * wide / (int64_t)(points - 1),
                               (1000 - clampi(d[k], 0, 1000)) * tall / 1000, series_color(scene, n, (int64_t)k * 2, now));
    } else {
        for (size_t k = 0; k < n->data_count / 2; ++k)
            s->data[m++] = dot(n, clampi(d[2 * k], 0, 1000) * wide / 1000, clampi(d[2 * k + 1], 0, 1000) * tall / 1000,
                               series_color(scene, n, (int64_t)k * 2, now));
    }
    *count = m;
    *options = (NtPlotOptions){0};
    options->kind = marker || n->kind == SCATTER ? NT_PLOT_SCATTER : NT_PLOT_LINE;
    options->data = s->data;
    options->count = m;
    options->domain = (NtPlotBounds){.x = {.min = 0, .max = (double)wide}, .y = {.min = 0, .max = (double)tall}};
    options->sample_colors = true;
    options->sampling = NT_SAMPLE_BRAILLE;
    options->average = NT_AVERAGE_NEWEST;
    options->sample_centers = true;
    options->marker = !marker && n->kind == SCATTER && n->style % 2 ? NT_PLOT_MARK_PLUS : NT_PLOT_MARK_POINT;
    options->line_rule = NT_LINE_CUT_BRESENHAM;
    return NT_RESULT_OK;
}

static NtResult plotted(Scene *scene, NtNodeId parent, const Node *n)
{
    if (series_count == 256) return NT_RESULT_OUT_OF_RANGE;
    Series *s = &series[series_count];
    *s = (Series){.node = n};
    const bool marker = n->kind == EDGE && n->data_count / 2 >= 2;
    NtPlotOptions options;
    size_t count;
    NtResult result = series_options(scene, s, 0, false, &options, &count);
    NtNodeId place;
    if (result == NT_RESULT_OK && count) result = at(scene, parent, 0, 0, n->w, n->h, &place);
    if (result == NT_RESULT_OK && count) result = nt_plot_mount(scene->tree, place, plain, &options, &s->line);
    if (result == NT_RESULT_OK && count) result = hook(scene, s->line, ink_for(scene, n, ROLE_DOTS, 0, 0), false);
    if (result != NT_RESULT_OK || !count) return result;
    ++series_count;
    if (!marker) return NT_RESULT_OK;
    Series *mark = &series[series_count];
    *mark = (Series){.node = n};
    result = series_options(scene, mark, 0, true, &options, &count);
    if (result == NT_RESULT_OK) result = at(scene, parent, 0, 0, n->w, n->h, &place);
    if (result == NT_RESULT_OK) result = nt_plot_mount(scene->tree, place, plain, &options, &mark->mark);
    if (result == NT_RESULT_OK) result = hook(scene, mark->mark, ink_for(scene, n, ROLE_DOTS, 0, 0), false);
    if (result == NT_RESULT_OK) ++series_count;
    return result;
}

static NtResult animate_series(Scene *scene, NtTimeUs now)
{
    for (size_t i = 0; i < series_count; ++i) {
        Series *s = &series[i];
        const bool marker = s->mark.tree != NULL;
        NtPlotOptions options;
        size_t count;
        NtResult result = series_options(scene, s, now, marker, &options, &count);
        if (result == NT_RESULT_OK) result = nt_plot_set(scene->tree, marker ? s->mark : s->line, &options);
        if (result != NT_RESULT_OK) return result;
    }
    return NT_RESULT_OK;
}

/* ---- Layout areas and their messages: stock status areas. ---- */

/* The old default materials 0 to 3, as material paint: a fixed OKLCH
 * color, converted the way the old engine rounded it. Higher ids fall back
 * to material 0. */
static NtRgba material_ink(int32_t material)
{
    const double hue = material == 1 ? 55 : material == 2 ? 190 : 290;
    NtPaint paint = {.kind = NT_PAINT_CHANNELS, .opacity = 1};
    paint.content.channels = (NtPaintChannels){.space = NT_COLOR_OKLCH,
        .channel = {nt_paint_track_constant(.76), nt_paint_track_constant(.08), nt_paint_track_constant(hue),
                    nt_paint_track_constant(0)}};
    NtRgba out = {0};
    nt_paint_sample_index_rgba(&paint, (NtPaintSample){0}, 0, (NtRgbaConversion){.gamut = NT_GAMUT_REDUCE_CHROMA,
                               .rounding = NT_QUANTIZE_LINEAR, .chroma_steps = 16}, &out);
    return out;
}

typedef struct Area { const Node *node; NtNodeId status, inside; bool has_inside; } Area;
static Area areas[64];
static size_t area_count;

static Area *area_by_id(int32_t id)
{
    for (size_t i = 0; i < area_count; ++i) if (areas[i].node->id == id) return &areas[i];
    return NULL;
}

/* The old area: a 0x122028 fill at its alpha that also tints half-block
 * and braille ink, a frame at 0.7 and text at full coverage in its
 * material color. A child area sits at its offset inside its parent. */
static NtResult area(Scene *scene, const Node *n, int32_t screen_rows)
{
    static const NtBorderStyle styles[5] = {NT_BORDER_ROUNDED, NT_BORDER_ROUNDED, NT_BORDER_SQUARE, NT_BORDER_DOUBLE,
                                            NT_BORDER_HEAVY};
    if (area_count == 64) return NT_RESULT_OUT_OF_RANGE;
    NtNodeId parent = scene->screen;
    if (n->parent) {
        Area *outer = area_by_id(n->parent);
        if (!outer) return NT_RESULT_INVALID_ARGUMENT;
        if (!outer->has_inside) {
            const NtBoxLayout stack = {.kind = NT_BOX_LAYOUT_STACK, .padding = {0}, .gap = 0, .horizontal = NT_BOX_START, .vertical = NT_BOX_START,
                .fallback = {.columns = {.min = 0, .max = UINT32_MAX, .bounded = false}, .rows = {.min = 0, .max = UINT32_MAX, .bounded = false}, .grow_columns = true, .grow_rows = true}, .items = NULL, .item_count = 0, .offset = {0, 0}};
            const NtResult result = nt_box_layout_mount(scene->tree, outer->status, plain, &stack, &outer->inside);
            if (result != NT_RESULT_OK) return result;
            outer->has_inside = true;
        }
        parent = outer->inside;
    }
    const NtRgba ink = material_ink(n->material);
    NtStatusAreaOptions o = {0};
    o.fill = (NtTint){.color = rgba(0x122028), .alpha = n->alpha};
    o.fill_mix.ink = NT_MIX_INK_TINTED;
    o.framed = n->border != 0;
    o.border = nt_border_glyphs(styles[n->border]);
    o.border_ink = (NtTint){.color = ink, .alpha = .7};
    o.padding = (uint32_t)n->padding;
    o.margin = (uint32_t)n->margin;
    o.layout = (NtStatusLayout)n->layout;
    o.speed_x = n->speed_x;
    o.speed_y = n->speed_y;
    o.fade_us = (NtTimeUs)n->fade * 1000;
    o.gap_us = (NtTimeUs)n->gap * 1000;
    o.hide_empty = n->hide_empty;
    o.text = (NtTint){.color = ink, .alpha = 1};
    Area *a = &areas[area_count];
    *a = (Area){.node = n};
    NtNodeId place;
    const int32_t y = !n->parent && n->y < 0 ? screen_rows + n->y : n->y;
    NtResult result = at(scene, parent, n->x, y, n->w, n->h, &place);
    if (result == NT_RESULT_OK) result = nt_status_area_mount(scene->tree, place, plain, &o, &a->status);
    if (result == NT_RESULT_OK) ++area_count;
    return result;
}

/* Messages post on the clock, as the old status command did. */
typedef struct Post { const Node *node; char text[4 * TEXT_LIMIT]; size_t bytes; bool done; } Post;
static Post posts[256];
static size_t post_count;

static NtResult post(Scene *scene, Post *p)
{
    const Node *n = p->node;
    Area *a = area_by_id(n->area);
    if (!a) return NT_RESULT_INVALID_ARGUMENT;
    NtStatusMessage m = {.text = {p->text, p->bytes}, .key = {n->key, strlen(n->key)}, .mode = (NtStatusMode)n->mode,
                         .priority = (uint32_t)n->priority, .ready_us = n->start * 1000,
                         .duration_us = n->has_duration ? (NtTimeUs)n->duration * 1000 : (n->dwell ? 0 : 6000000),
                         .position = {n->x, n->y}, .coalesce = (NtStatusCoalesce)n->coalesce,
                         .important = n->important != 0};
    if (n->dwell) {
        m.dwell_per_cluster_us = (NtTimeUs)n->dwell * 1000;
        m.min_duration_us = (NtTimeUs)(n->min_ms ? n->min_ms : 1000) * 1000;
        m.max_duration_us = (NtTimeUs)(n->max_ms ? n->max_ms : 60000) * 1000;
    }
    p->done = true;
    return nt_status_post(scene->tree, a->status, &m, NULL);
}

/* Post every message due by now, ticking the tree to each post time. */
static NtResult post_due(Scene *scene, NtTimeUs now, NtCellSize screen)
{
    for (size_t i = 0; i < post_count; ++i) {
        Post *p = &posts[i];
        const NtTimeUs at = (NtTimeUs)p->node->post * 1000;
        if (p->done || at > now) continue;
        NtResult result = nt_tree_tick(scene->tree, at, NT_MOTION_FULL);
        if (result == NT_RESULT_OK) result = nt_tree_publish(scene->tree, screen);
        if (result == NT_RESULT_OK) result = post(scene, p);
        if (result != NT_RESULT_OK) return result;
    }
    return NT_RESULT_OK;
}

static NtResult status(const Node *n)
{
    if (post_count == 256) return NT_RESULT_OUT_OF_RANGE;
    Post *p = &posts[post_count++];
    p->node = n;
    p->bytes = 0;
    for (size_t k = 0; k < n->text_count; ++k) p->bytes += encode(n->text[k], p->text + p->bytes);
    return NT_RESULT_OK;
}

static NtRgba material_ink(int32_t material);

/* ---- The old screen around the nodes: sky, header, prompt, indicators. ---- */

/* The old environment, as the camera-sky example builds it, mounted as a backdrop. */
static NtResult environment(Scene *scene, const Node *n, NtCellSize screen)
{
    SkyOptions o = {.kind = SKY_ENVIRONMENT, .size = screen, .seed = 2030, .background = n->bg,
                    .sampling = NT_SAMPLE_HYBRID, .stars = (unsigned)n->stars, .star_far = n->star_far ? n->star_far : 150,
                    .camera = {.position = {0, 10, 48}, .yaw = 0, .pitch = -8, .roll = 0}, .fov = n->fov ? n->fov : 65, .near_depth = .15,
                    .far_depth = 500, .sky_density = 9, .sky_radius = 280, .sky_exposure = 6500, .trail_ms = 100,
                    .text_lightness = .83, .text_chroma = .1};
    if ((o.style = camera_sky_style(n->style_name)) < 0) return NT_RESULT_INVALID_ARGUMENT;
    if (n->sampling[0] && nt_sampling_mode_parse(n->sampling, &o.sampling) != NT_RESULT_OK) return NT_RESULT_INVALID_ARGUMENT;
    if (n->has_camera) o.camera = (NtCameraPose){.position = {n->camera[0], n->camera[1], n->camera[2]}, .yaw = n->camera[3], .pitch = n->camera[4],
                                                 .roll = n->camera[5]};
    o.viewport = (NtCellSize){screen.columns, screen.rows > 4 ? screen.rows - 4 : 1};
    o.previous = o.camera;
    static NtBackdropView view;
    Sky *sky;
    if (!camera_sky_scene(&o, &view, &sky)) return NT_RESULT_INVALID_ARGUMENT;
    size_t count;
    const NtBackdropLayer *layers = camera_sky_layers(sky, &count);
    const NtBackdropOptions options = {.layers = layers, .count = count, .view = view, .repaint_us = 1000};
    NtNodeId node;
    return nt_backdrop_mount(scene->tree, scene->screen, plain, &options, &node);
}

/* The old header bar: a label over a 0.9 mix of 0x0b1118 on row 0, which
 * also shades half-block and braille ink beneath. */
static NtResult header_fill(void *user, NtPaintContext *paint, NtCellSize size)
{
    (void)user;
    return nt_paint_mix_fill(paint, (NtCellRect){{0, 0}, size}, rgba(0x0b1118), .9,
                             &(NtMixOptions){.ink = NT_MIX_INK_TINTED});
}

/* Header text replaces the glyph beneath and folds that glyph's coverage
 * into the background first, as nt_paint_mix_glyph does. */
static NtResult header_glyph(void *user, NtPaintBlend *cell)
{
    (void)user;
    if (cell->fill) return NT_RESULT_OK;
    const NtGlyphInk beneath = nt_glyph_ink(cell->beneath_glyph);
    const NtRgba background = cell->beneath_glyph.count ?
        nt_rgba_mix(cell->beneath.background, cell->beneath.foreground, beneath.coverage, NULL) : cell->beneath.background;
    cell->style = (NtCellStyle){.foreground = cell->style.foreground, .background = background};
    return NT_RESULT_OK;
}

static NtResult header(Scene *scene, NtCellSize screen)
{
    static const NtPaintHook fill = {.before = header_fill};
    static const NtPaintHook fold = {.blend = header_glyph};
    static const char wide[] = "NOCTURNE | F1 Help | F6 Reader", narrow[] = "NOCTURNE | F1 help";
    const bool small = screen.columns < 60;
    const NtLabelOptions text = {.text = {small ? narrow : wide, small ? sizeof(narrow) - 1 : sizeof(wide) - 1},
                                 .style = {.width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO}, .wrap = NT_WRAP_NONE, .align = NT_TEXT_ALIGN_START, .direction = NT_DIRECTION_AUTO, .tab_stop = 4,
                                  .ellipsis = false, .color = {.foreground = rgba(0xbcc3bb), .background = {0}}}};
    const NtBoxLayout inset = {.kind = NT_BOX_LAYOUT_STACK, .padding = {.left = 1, .top = 0, .right = 1, .bottom = 0}, .gap = 0, .horizontal = NT_BOX_START, .vertical = NT_BOX_START,
                               .fallback = {.columns = {.min = 0, .max = screen.columns - 2, .bounded = true}, .rows = {.min = 1, .max = 1, .bounded = true}, .grow_columns = true, .grow_rows = false}, .items = NULL, .item_count = 0, .offset = {0, 0}};
    NtNodeId band, inner, label;
    NtResult result = at(scene, scene->screen, 0, 0, (int32_t)screen.columns, 1, &band);
    if (result == NT_RESULT_OK) result = nt_box_layout_mount(scene->tree, band, plain, &inset, &inner);
    if (result == NT_RESULT_OK) result = nt_tree_set_paint_hook(scene->tree, inner, &fill);
    if (result == NT_RESULT_OK) result = nt_label_mount(scene->tree, inner, plain, &text, &label);
    return result == NT_RESULT_OK ? nt_tree_set_paint_hook(scene->tree, label, &fold) : result;
}

/* The old compact prompt caret breathes: 0xaaa0a2 into the background at
 * 0.25 + 0.15 sin(t / 12000 degrees). */
static NtResult breathe(void *user, NtCaretState *caret)
{
    (void)user;
    caret->tint_alpha = caret->motion == NT_MOTION_FULL ?
        .25 + .15 * sin(fmod((double)caret->now / 12000.0, 360.0) * 3.14159265358979323846 / 180.0) : .4;
    return NT_RESULT_OK;
}

static NtNodeId focus;

/* The old empty compact prompt, two rows above the bottom. */
static NtResult prompt(Scene *scene, NtCellSize screen)
{
    static NtEditor *editor;
    NtResult result = editor ? NT_RESULT_OK : nt_editor_create(NULL, (NtByteView){0}, NULL, &editor);
    if (result != NT_RESULT_OK) return result;
    static NtPromptOptions o;
    o = nt_prompt_options_default();
    o.editor = editor;
    o.flow = NT_PROMPT_MARQUEE;
    o.insets = (NtBoxInsets){.left = 2, .top = 0, .right = 1, .bottom = 0};
    o.fill = (NtTint){.color = rgba(0x0b121b), .alpha = .22};
    o.fill_mix.ink = NT_MIX_INK_TINTED;
    o.text = (NtTint){.color = rgba(0xe4dacc), .alpha = 1};
    o.selection = (NtTint){.color = rgba(0x43637f), .alpha = .8};
    o.caret = (NtCaretOptions){.shape = NT_CARET_TINT, .color = rgba(0xaaa0a2), .style = breathe};
    o.min_rows = 1;
    o.max_rows = 8 < screen.rows - 5 ? 8 : screen.rows - 5;
    o.labels[o.label_count++] = (NtPromptLabel){.text = {">", 1}, .anchor = NT_PROMPT_TOP_LEFT, .max_columns = 1,
                                                .ink = {.color = rgba(0xbbd7c5), .alpha = 1}, .above = true};
    o.repaint_us = 20000;
    const NtBoxLayout bottom = {.kind = NT_BOX_LAYOUT_STACK, .padding = {.left = 0, .top = 0, .right = 0, .bottom = 2}, .gap = 0, .horizontal = NT_BOX_START, .vertical = NT_BOX_END,
                                .fallback = {.columns = {.min = screen.columns, .max = screen.columns, .bounded = true}, .rows = {.min = 0, .max = 0, .bounded = false}, .grow_columns = false, .grow_rows = false}, .items = NULL, .item_count = 0, .offset = {0, 0}};
    NtNodeId slot, node;
    result = nt_box_layout_mount(scene->tree, scene->screen, plain, &bottom, &slot);
    if (result == NT_RESULT_OK) result = nt_prompt_mount(scene->tree, slot, (NtMountOptions){.enabled = true, .focusable = true, .hit_testable = true}, &o, &node);
    if (result == NT_RESULT_OK) focus = node;   /* Focused once published: the old prompt always has the caret. */
    return result;
}

/* An old wait indicator: its frame sequence, mixed over the cell. */
static NtResult indicator(Scene *scene, const Node *n)
{
    static char text[64][4 * 64];
    static size_t used;
    if (used == 64) return NT_RESULT_OUT_OF_RANGE;
    char *bytes = text[used++];
    size_t count = 0;
    for (size_t k = 0; k < n->text_count && k < 64; ++k) count += encode(n->text[k], bytes + count);
    const NtWaitOptions o = {.phase_us = (NtTimeUs)n->duration * 1000, .sequence = {bytes, count},
                             .ink = material_ink(n->material), .ink_alpha = 1};
    NtNodeId place, node;
    NtResult result = at(scene, scene->screen, n->x, n->y, 1, 1, &place);
    return result == NT_RESULT_OK ? nt_wait_mount(scene->tree, place, plain, o, &node) : result;
}

static NtResult mount(Scene *scene, const Node *n, int32_t screen_rows)
{
    const NtCellSize screen = {scene->columns, (uint32_t)screen_rows};
    if (n->kind == ENVIRONMENT) return environment(scene, n, screen);
    if (n->kind == HEADER) return header(scene, screen);
    if (n->kind == PROMPT) return prompt(scene, screen);
    if (n->kind == INDICATOR) return indicator(scene, n);
    if (n->kind == AREA) return area(scene, n, screen_rows);
    if (n->kind == STATUS) return status(n);
    if (n->kind == SCENE) return NT_RESULT_OK;
    if (n->kind == MATERIAL) {
        if (n->id < 0 || n->id >= MATERIAL_SLOTS) return NT_RESULT_INVALID_ARGUMENT;
        material_define((size_t)n->id, n->has_pattern ? &n->pattern : NULL);
        materials[n->id].alpha = n->alpha_track;
        materials[n->id].scope = n->scope;
        return NT_RESULT_OK;
    }
    NtNodeId place, slot;
    NtResult result = at(scene, scene->screen, n->x, n->y, n->w, n->h, &place);
    if (result != NT_RESULT_OK) return result;
    /* The slot fills the node with its background; the old fill opacity is
     * the compositor's, so a zero opacity paints nothing. */
    const NtPanelOptions fill = {.fill = n->bga ? rgba(n->bg) : (NtRgba){0}};
    result = nt_panel_mount(scene->tree, place, plain, &fill, &slot);
    if (result == NT_RESULT_OK) result = hook(scene, slot, ink_for(scene, n, ROLE_FILL, 0, 0), false);
    NtNodeId body;
    const NtBoxLayout stack = {.kind = NT_BOX_LAYOUT_STACK, .padding = {0}, .gap = 0, .horizontal = NT_BOX_START, .vertical = NT_BOX_START,
        .fallback = {.columns = {.min = (uint32_t)n->w, .max = (uint32_t)n->w, .bounded = true}, .rows = {.min = (uint32_t)n->h, .max = (uint32_t)n->h, .bounded = true}, .grow_columns = false, .grow_rows = false}, .items = NULL, .item_count = 0, .offset = {0, 0}};
    if (result == NT_RESULT_OK) result = nt_box_layout_mount(scene->tree, slot, plain, &stack, &body);
    if (result != NT_RESULT_OK) return result;
    switch (n->kind) {
    case TEXT: return label(scene, body, n, 0, 0, n->w, n->h);
    case BOX:
        result = box(scene, body, n);
        return result == NT_RESULT_OK ? label(scene, body, n, 2, 0, n->w - 2, n->h) : result;
    case BUTTON: {
        result = box(scene, body, n);
        const int32_t tx = (int64_t)n->text_count < n->w - 2 ? (n->w - (int32_t)n->text_count) / 2 : 2;
        return result == NT_RESULT_OK ? label(scene, body, n, tx, n->h / 2, n->w - tx, n->h - n->h / 2) : result;
    }
    case RULE: return rule(scene, body, n);
    case ITEM: return item(scene, body, n);
    case CURSOR: return cursor(scene, body, n);
    case PROGRESS: { NtNodeId node; return progress(scene, body, n, &node); }
    case BARS: return bars(scene, body, n);
    case PIE: case DONUT: return pie(scene, body, n);
    case DIGITS: return digits(scene, body, n);
    default: return plotted(scene, body, n);
    }
}

/* ---- Input. ---- */

static int hex(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 :
                               c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

static size_t utf8_scalars(const unsigned char *s, size_t count, uint32_t *out, size_t limit)
{
    size_t n = 0;
    for (size_t i = 0; i < count && n < limit;) {
        const unsigned char b = s[i];
        const size_t len = b < 0x80 ? 1 : b < 0xe0 ? 2 : b < 0xf0 ? 3 : 4;
        if (i + len > count) break;
        out[n++] = decode((NtByteView){(const char *)s + i, len});
        i += len;
    }
    return n;
}

/* One field of an old material pattern, under its old name. */
static int pattern_field(SourcePattern *c, const char *name, size_t key, const char *value)
{
    static const char *const kinds[] = {"solid", "linear", "diagonal", "wave", "rotating-linear", "plasma",
                                        "concentric", "moire", "aurora", "interference", "chevrons", "diamond"};
#define PIS(field) (key == sizeof(field) - 1 && !strncmp(name, field, key))
    if (PIS("kind")) {
        for (uint32_t i = 0; i < 12; ++i) if (!strcmp(value, kinds[i])) { c->kind = i; return 1; }
        return 0;
    }
    if (PIS("palette")) {
        c->palette_count = 0;
        for (const char *p = value; *p && c->palette_count < 32;) {
            char *end;
            c->palette[c->palette_count++] = (uint32_t)strtoul(p, &end, 10);
            p = *end == ',' ? end + 1 : end;
        }
        return c->palette_count > 0;
    }
    const long long v = strtoll(value, NULL, 10);
    struct { const char *name; int32_t *s; uint32_t *u; } fields[] = {
        {"focusMode", NULL, &c->focus_mode}, {"focusXQ8", &c->focus_x_q8, NULL}, {"focusYQ8", &c->focus_y_q8, NULL},
        {"periodMs", NULL, &c->period_ms}, {"saturationMilli", &c->saturation_milli, NULL},
        {"brightnessMilli", &c->brightness_milli, NULL}, {"speedFalloffMilli", NULL, &c->speed_falloff_milli},
        {"saturationFalloffMilli", NULL, &c->saturation_falloff_milli},
        {"brightnessFalloffMilli", NULL, &c->brightness_falloff_milli}, {"cellAspectMilli", NULL, &c->cell_aspect_milli},
        {"scaleQ8", NULL, &c->scale_q8}, {"angleMilliDegrees", &c->angle_milli_degrees, NULL},
        {"pivotXQ8", &c->pivot_x_q8, NULL}, {"pivotYQ8", &c->pivot_y_q8, NULL},
        {"rotationPeriodMs", NULL, &c->rotation_period_ms}, {"rotationMode", NULL, &c->rotation_mode},
        {"swingMilliDegrees", &c->swing_milli_degrees, NULL}, {"phase1024", &c->phase_1024, NULL},
        {"baseRgb", NULL, &c->base_rgb}, {"gradientWrap", NULL, &c->gradient_wrap},
        {"interpolation", NULL, &c->interpolation}, {"colorMode", NULL, &c->color_mode},
        {"hueOffsetDegrees", &c->hue_offset_degrees, NULL}, {"motion", NULL, &c->motion},
        {"originXCells", &c->origin_x_cells, NULL}, {"originYCells", &c->origin_y_cells, NULL},
        {"waveAmplitudeMilli", NULL, &c->wave_amplitude_milli}, {"reverse", NULL, &c->reverse}};
    for (size_t i = 0; i < sizeof(fields) / sizeof(*fields); ++i)
        if (key == strlen(fields[i].name) && !strncmp(name, fields[i].name, key)) {
            if (fields[i].s) *fields[i].s = (int32_t)v; else *fields[i].u = (uint32_t)v;
            return 1;
        }
#undef PIS
    return 0;
}

/* The old source-stage scene, when a scene line names one. */
static StageScene stage_scene;
static bool scene_used;

/* One field of an old track, under its old name; boundary and easing by name. */
static int track_field(NtPaintTrack *t, const char *name, size_t key, const char *value)
{
    static const char *const boundaries[] = {"clamp", "loop", "reverse", "random", "smooth-random"};
    static const char *const easings[] = {"linear", "ease-in", "ease-out", "smooth", "smoother", "sine", "step"};
    static const NtEasing sdk_easing[] = {NT_LINEAR, NT_EASE_IN, NT_EASE_OUT, NT_SMOOTH, NT_SMOOTHER, NT_SINE, NT_STEP_END};
#define TIS(field) (key == sizeof(field) - 1 && !strncmp(name, field, key))
    if (TIS("boundary")) {
        for (int i = 0; i < 5; ++i) if (!strcmp(value, boundaries[i])) { t->boundary = (NtPaintBoundary)i; return 1; }
        return 0;
    }
    if (TIS("easing")) {
        for (int i = 0; i < 7; ++i) if (!strcmp(value, easings[i])) { t->easing = sdk_easing[i]; return 1; }
        return 0;
    }
    if (TIS("periodMs")) { t->period_us = (NtTimeUs)(strtod(value, NULL) * 1000); return 1; }
    if (TIS("seed")) { t->seed = (uint32_t)strtoul(value, NULL, 10); return 1; }
    double *fields[] = {&t->initial, &t->rate, &t->minimum, &t->maximum, &t->step};
    static const char *const names[] = {"initial", "rate", "min", "max", "step"};
    for (int i = 0; i < 5; ++i)
        if (key == strlen(names[i]) && !strncmp(name, names[i], key)) { *fields[i] = strtod(value, NULL); return 1; }
#undef TIS
    return 0;
}

static int node_field(Node *n, const char *token)
{
    const char *eq = strchr(token, '=');
    if (!eq) return 0;
    const size_t key = (size_t)(eq - token);
    const char *value = eq + 1;
#define IS(name) (key == sizeof(name) - 1 && !strncmp(token, name, key))
    if (IS("kind")) {
        for (int i = 0; i < KIND_COUNT; ++i) if (!strcmp(value, kind_names[i])) { n->kind = i; return 1; }
        return 0;
    }
    if (key > 2 && !strncmp(token, "p.", 2)) {
        n->has_pattern = true;
        return pattern_field(&n->pattern, token + 2, key - 2, value);
    }
    if (key > 2 && !strncmp(token, "a.", 2)) return track_field(&n->alpha_track, token + 2, key - 2, value);
    if (IS("scope")) { n->scope = strtol(value, NULL, 10) != 0; return 1; }
    if (key > 2 && !strncmp(token, "s.", 2)) {
        scene_used = true;
        return stage_scene_field(&stage_scene, token + 2, key - 2, value);
    }
    if (IS("text")) {
        n->text_count = utf8_scalars((const unsigned char *)value, strlen(value), n->text, TEXT_LIMIT);
        return 1;
    }
    if (IS("texthex")) {
        static unsigned char bytes[4 * TEXT_LIMIT];
        size_t count = 0;
        for (const char *p = value; p[0] && p[1] && count < sizeof(bytes); p += 2)
            bytes[count++] = (unsigned char)(hex(p[0]) << 4 | hex(p[1]));
        n->text_count = utf8_scalars(bytes, count, n->text, TEXT_LIMIT);
        return 1;
    }
    if (IS("data")) {
        n->data_count = 0;
        for (const char *p = value; *p && n->data_count < DATA_LIMIT;) {
            char *end;
            n->data[n->data_count++] = (int32_t)strtol(p, &end, 10);
            p = *end == ',' ? end + 1 : end;
            if (end == p && *p) return 0;
        }
        return 1;
    }
    const long long number = strtoll(value, NULL, 10);
    if (IS("durationMs")) { n->duration = (int32_t)number; n->has_duration = true; return 1; }
    struct { const char *name; int32_t *field; } fields[] = {
        {"x", &n->x}, {"y", &n->y}, {"width", &n->w}, {"height", &n->h}, {"state", &n->state},
        {"value", &n->value}, {"fromValue", &n->from}, {"durationMs", &n->duration}, {"fgOpacity", &n->fga},
        {"bgOpacity", &n->bga}, {"style", &n->style}, {"hueStep", &n->hue_step}, {"hueSpeed", &n->hue_speed},
        {"hueBase", &n->hue_base}, {"revealMs", &n->reveal}, {"hueSaturation", &n->saturation},
        {"hueBrightness", &n->brightness}, {"colorAnimation", &n->animation}, {"glyph", &n->glyph},
        {"zoom", &n->zoom}, {"id", &n->id}, {"parent", &n->parent}, {"padding", &n->padding},
        {"margin", &n->margin}, {"border", &n->border}, {"layout", &n->layout}, {"hideEmpty", &n->hide_empty},
        {"material", &n->material}, {"fadeMs", &n->fade}, {"gapMs", &n->gap}, {"area", &n->area},
        {"mode", &n->mode}, {"priority", &n->priority}, {"coalesce", &n->coalesce}, {"important", &n->important},
        {"dwellPerCharacterMs", &n->dwell}, {"minDurationMs", &n->min_ms}, {"maxDurationMs", &n->max_ms},
        {"postMs", &n->post}};
    for (size_t i = 0; i < sizeof(fields) / sizeof(*fields); ++i)
        if (key == strlen(fields[i].name) && !strncmp(token, fields[i].name, key)) {
            *fields[i].field = (int32_t)number;
            return 1;
        }
    if (IS("fg")) { n->fg = (uint32_t)number; return 1; }
    if (IS("bg")) { n->bg = (uint32_t)number; return 1; }
    if (IS("changedMs")) { n->changed = (uint64_t)number; return 1; }
    if (IS("startMs")) { n->start = (uint64_t)number; return 1; }
    if (IS("styleName")) { snprintf(n->style_name, sizeof(n->style_name), "%s", value); return 1; }
    if (IS("sampling")) { snprintf(n->sampling, sizeof(n->sampling), "%s", value); return 1; }
    if (IS("stars")) { n->stars = (int32_t)number; return 1; }
    if (IS("starFar")) { n->star_far = strtod(value, NULL); return 1; }
    if (IS("fov")) { n->fov = strtod(value, NULL); return 1; }
    if (IS("camera")) {
        n->has_camera = sscanf(value, "%lf,%lf,%lf,%lf,%lf,%lf", &n->camera[0], &n->camera[1], &n->camera[2],
                               &n->camera[3], &n->camera[4], &n->camera[5]) == 6;
        return n->has_camera;
    }
    if (IS("key")) { snprintf(n->key, sizeof(n->key), "%s", value); return 1; }
    struct { const char *name; double *field; } reals[] = {{"alpha", &n->alpha}, {"speedX", &n->speed_x},
                                                           {"speedY", &n->speed_y}};
    for (size_t i = 0; i < sizeof(reals) / sizeof(*reals); ++i)
        if (key == strlen(reals[i].name) && !strncmp(token, reals[i].name, key)) {
            *reals[i].field = strtod(value, NULL);
            return 1;
        }
    if (IS("materialId")) { n->material_id = (int32_t)number; return 1; }
    if (IS("legacyFlags")) return 1;
#undef IS
    return 0;
}

static void node_defaults(Node *n)
{
    memset(n, 0, sizeof(*n));
    n->w = n->h = 1;
    n->fg = 0xe2d9c9;
    n->bg = 0x11100e;
    n->fga = 1000;
    n->hue_step = 17;
    n->hue_speed = 24;
    n->saturation = 620;
    n->brightness = 830;
    n->zoom = 1;
    /* The old area defaults. */
    n->padding = 1;
    n->border = 1;
    n->alpha = .4;
    n->material = 2;
    n->speed_x = 8;
    n->speed_y = 1;
    n->fade = 500;
    n->gap = 300;
    source_pattern_defaults(&n->pattern);
    n->alpha_track = (NtPaintTrack){.initial = 1, .maximum = 1, .period_us = 1000000, .boundary = NT_PAINT_CLAMP,
                                .easing = NT_LINEAR, .seed = 1};
}

static Node nodes[NODE_LIMIT];
static size_t node_count;

static int read_nodes(const char *path)
{
    FILE *file = fopen(path, "r");
    if (!file) return 0;
    static char line[1 << 16];
    while (fgets(line, sizeof(line), file) && node_count < NODE_LIMIT) {
        Node *n = &nodes[node_count];
        node_defaults(n);
        int fields = 0;
        for (char *token = strtok(line, " \t\r\n"); token; token = strtok(NULL, " \t\r\n")) {
            if (!node_field(n, token)) { fprintf(stderr, "stage_sheet: bad field %s\n", token); fclose(file); return 0; }
            ++fields;
        }
        if (fields) ++node_count;
    }
    fclose(file);
    return 1;
}

static NtResult file_write(void *stream, NtByteView bytes)
{
    return fwrite(bytes.data, 1, bytes.count, stream) == bytes.count ? NT_RESULT_OK : NT_RESULT_TRANSPORT_FAILED;
}

static int dump(const NtFrame *frame, NtCellSize screen, const char *path)
{
    FILE *out = fopen(path, "w");
    int ok = out != NULL;
    for (int32_t y = 0; ok && y < (int32_t)screen.rows; ++y)
        for (int32_t x = 0; ok && x < (int32_t)screen.columns; ++x) {
            NtCellView cell;
            ok = nt_frame_cell(frame, (NtCellPoint){x, y}, &cell) == NT_RESULT_OK;
            if (ok) fprintf(out, "%d\t%d\t%u\t%u\t%u\n", x, y, cell.glyph.count ? decode(cell.glyph) : 32,
                            packed(cell.style.foreground), packed(cell.style.background));
        }
    if (out && fclose(out)) ok = 0;
    return ok;
}

int main(int argc, char **argv)
{
    tables();
    NtCellSize screen = {80, 24};
    uint64_t time_ms = 0, times[64];
    size_t time_count = 0;
    Scene scene = {.background = 0x101319, .palette = {0x28304f, 0x785c89, 0x367876, 0xae7357, 0x504565},
                   .palette_count = 5};
    bool base_set = false;
    const char *dump_path = NULL;
    stage_scene_defaults(&stage_scene);
    Node *single = &nodes[0];
    node_defaults(single);
    bool any_field = false;
    for (int i = 1; i < argc; ++i) {
        const char *a = argv[i];
        const bool more = i + 1 < argc;
        if (!strcmp(a, "--size") && more) {
            unsigned w, h;
            if (sscanf(argv[++i], "%ux%u", &w, &h) != 2) return 2;
            screen = (NtCellSize){w, h};
        } else if (!strcmp(a, "--time") && more) time_ms = strtoull(argv[++i], NULL, 10);
        else if (!strcmp(a, "--times") && more) {
            for (char *p = argv[++i]; *p && time_count < 64;) {
                char *end;
                times[time_count++] = strtoull(p, &end, 10);
                p = *end == ',' ? end + 1 : end;
                if (end == p && *p) return 2;
            }
        }
        else if (!strcmp(a, "--background") && more) scene.background = (uint32_t)strtoul(argv[++i], NULL, 16);
        else if (!strcmp(a, "--base") && more) { scene.base = (uint32_t)strtoul(argv[++i], NULL, 16); base_set = true; }
        else if (!strcmp(a, "--palette") && more) {
            scene.palette_count = 0;
            for (char *p = argv[++i]; *p && scene.palette_count < 32;) {
                char *end;
                scene.palette[scene.palette_count++] = (uint32_t)strtoul(p, &end, 16);
                p = *end == ',' ? end + 1 : end;
                if (end == p && *p) return 2;
            }
        } else if (!strcmp(a, "--dump") && more) dump_path = argv[++i];
        else if (!strcmp(a, "--nodes") && more) { if (!read_nodes(argv[++i])) return 2; }
        else if (node_field(single, a)) any_field = true;
        else {
            fprintf(stderr, "usage: stage_sheet [--size WxH] [--time MS] [--background RRGGBB] [--base RRGGBB]\n"
                            "                   [--palette RRGGBB,...] [--dump PATH] (key=value ... | --nodes FILE)\n");
            return 2;
        }
    }
    if (any_field && !node_count) node_count = 1;
    if (!base_set) scene.base = scene.background;
    if (!scene.palette_count) return 2;
    source_pattern_init();
    for (size_t i = 0; i <= MATERIAL_SLOTS; ++i)
        materials[i].alpha = (NtPaintTrack){.initial = 1, .maximum = 1, .period_us = 1000000, .boundary = NT_PAINT_CLAMP,
                                .easing = NT_LINEAR, .seed = 1};
    SourcePattern scene_palette;
    source_pattern_defaults(&scene_palette);
    scene_palette.palette_count = (uint32_t)scene.palette_count;
    memcpy(scene_palette.palette, scene.palette, sizeof(scene.palette));
    material_define(MATERIAL_SLOTS, &scene_palette);

    NtNodeId root;
    const NtPanelOptions background = {.fill = rgba(scene.background)};
    const NtBoxLayout stack = {.kind = NT_BOX_LAYOUT_STACK, .padding = {0}, .gap = 0, .horizontal = NT_BOX_START, .vertical = NT_BOX_START,
        .fallback = {.columns = {.min = screen.columns, .max = screen.columns, .bounded = true}, .rows = {.min = screen.rows, .max = screen.rows, .bounded = true}, .grow_columns = false, .grow_rows = false}, .items = NULL, .item_count = 0, .offset = {0, 0}};
    scene.columns = screen.columns;
    NtResult result = nt_tree_create(NULL, &scene.tree);
    if (result == NT_RESULT_OK) result = nt_panel_mount(scene.tree, (NtNodeId){0}, plain, &background, &root);
    if (result == NT_RESULT_OK) result = nt_box_layout_mount(scene.tree, root, plain, &stack, &scene.screen);
    if (result == NT_RESULT_OK && scene_used) {
        /* The scene background, beneath every node; its formulas read the clock. */
        stage_scene_layers(&stage_scene, screen.columns, screen.rows);
        /* The scene's palette, with its color mode, wrap and easing, colors
         * colorAnimation 2 and pie slices of nodes without a pattern. */
        material_define(MATERIAL_SLOTS, &stage_scene.pattern);
        const NtBackdropOptions sky = {.layers = stage_scene.layers, .count = 2, .view = {.background = rgba(scene.background)}, .repaint_us = 1000};
        NtNodeId field;
        result = nt_backdrop_mount(scene.tree, scene.screen, plain, &sky, &field);
        if (result == NT_RESULT_OK) result = stage_scene_quantize(scene.tree, &stage_scene);
    }
    for (size_t i = 0; result == NT_RESULT_OK && i < node_count; ++i) result = mount(&scene, &nodes[i], (int32_t)screen.rows);
    if (!time_count) times[time_count++] = time_ms;
    /* One tree through every requested time: set what follows the clock, tick, publish. */
    int ok = 1;
    for (size_t f = 0; result == NT_RESULT_OK && ok && f < time_count; ++f) {
        const NtTimeUs now = times[f] * 1000;
        if (f && times[f] < times[f - 1]) { result = NT_RESULT_INVALID_ARGUMENT; break; }
        if (result == NT_RESULT_OK) result = animate(&scene, now);
        if (result == NT_RESULT_OK) result = animate_pies(&scene, now);
        if (result == NT_RESULT_OK) result = animate_series(&scene, now);
        if (result == NT_RESULT_OK) result = post_due(&scene, now, screen);
        if (result == NT_RESULT_OK) result = nt_tree_tick(scene.tree, now, NT_MOTION_FULL);
        /* As a host does: publish only what the tree reports as changed. */
        if (result == NT_RESULT_OK && (!f || nt_tree_pending(scene.tree) != NT_INVALIDATE_NONE))
            result = nt_tree_publish(scene.tree, screen);
        if (result == NT_RESULT_OK && !f && focus.tree) {
            result = nt_tree_set_focus(scene.tree, focus);
            if (result == NT_RESULT_OK) result = nt_tree_publish(scene.tree, screen);
        }
        if (result == NT_RESULT_OK && dump_path) {
            char path[4096];
            if (time_count > 1) snprintf(path, sizeof(path), "%s.%llu", dump_path, (unsigned long long)times[f]);
            else snprintf(path, sizeof(path), "%s", dump_path);
            ok = dump(nt_tree_frame(scene.tree), screen, path);
        }
    }
    if (result != NT_RESULT_OK) {
        fprintf(stderr, "stage_sheet: failed (%d)\n", (int)result);
        return 1;
    }
    const NtFrame *frame = nt_tree_frame(scene.tree);
    if (!dump_path) {
        NtAnsiPresenter presenter = {.capabilities = {.color = NT_COLOR_TRUECOLOR, .interactive = false,
                                                      .utf8 = true, .half_blocks = true, .braille = true,
                                                      .width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO}},
                                     .matte = rgba(scene.background), .write = file_write, .write_context = stdout};
        const NtFrameSink sink = {.context = &presenter, .present = nt_ansi_present};
        ok = nt_frame_present(&sink, frame, 0) == NT_RESULT_OK;
    }
    nt_tree_destroy(scene.tree);
    return ok ? 0 : 1;
}
