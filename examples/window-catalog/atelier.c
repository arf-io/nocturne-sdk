/* Atelier windows: a window
 * painted into its own texture of cells (tool strip, title, rule, a live
 * scope or a table, footer) by stock components laid together with the
 * Atelier painter, then moved texel by texel through the Atelier warp and
 * the source camera as an SDK splat panel. Visibility, maximize, fade and
 * the rolled body run on their own tweens. Formulas are example art. */
#include "atelier.h"
#include "look_math.h"
#include "palette.h"
#include "transitions.h"
#include "ui.h"

#include <nocturne/canvas.h>
#include <nocturne/numeric.h>
#include <nocturne/panel_mesh.h>
#include <nocturne/paint.h>
#include <nocturne/shade.h>
#include <nocturne/widgets.h>
#include <nocturne/window_chrome.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

#define RGB(v) ((NtRgba){(uint8_t)((v) >> 16), (uint8_t)((v) >> 8), (uint8_t)(v), 255})
static uint32_t packed(NtRgba c) { return ((uint32_t)c.red << 16) | ((uint32_t)c.green << 8) | c.blue; }

enum { W = 120, H = 40 };
static const char *const shape_names[12] = {"rectangle", "rounded", "ellipse", "hexagon", "diamond", "capsule",
                                            "ticket", "squircle", "petal", "wave", "cloud", "polygon"};
static const double polygon[6][2] = {{.05, .2}, {.35, 0}, {.9, .12}, {1, .8}, {.65, 1}, {0, .85}};

int atelier_shape(const char *name)
{
    for (int i = 0; i < 12; ++i) if (!strcmp(name, shape_names[i])) return i;
    return -1;
}

/* ---- Tweens and actions ---- */

typedef struct Tween { double from, to; NtTimeUs at, duration; } Tween;

static double tween(const Tween *t, NtTimeUs now)
{
    const double p = t->duration ? look_clamp((double)(now >= t->at ? now - t->at : 0) / t->duration, 0, 1) : 1;
    return t->from + (t->to - t->from) * p * p * (3 - 2 * p);
}

static void set(Tween *t, double to, NtTimeUs now)
{
    *t = (Tween){tween(t, now), to, now, 850000};
}

typedef struct Atelier {
    int id, source_index;
    const char *title;
    Vec3 position;
    double width, height, yaw;
    Tween visibility, maximize, fade, body;
    bool maximized;
} Atelier;

static void act(Atelier *a, AtelierAction action, NtTimeUs now, double fade_floor)
{
    switch (action) {
    case ATELIER_RESTORE: set(&a->visibility, 1, now); set(&a->fade, 1, now); set(&a->body, 1, now); break;
    case ATELIER_MINIMIZE: case ATELIER_CLOSE: set(&a->visibility, 0, now); break;
    case ATELIER_MAXIMIZE: set(&a->maximize, a->maximized ? 0 : 1, now); a->maximized = !a->maximized; set(&a->visibility, 1, now); break;
    case ATELIER_ROLL_UP: set(&a->body, 0, now); break;
    case ATELIER_ROLL_DOWN: set(&a->body, 1, now); break;
    case ATELIER_FADE: set(&a->fade, a->fade.to > .5 ? fade_floor : 1, now); break;
    }
}

/* ---- Shapes and the warp ---- */

static double polar(double x, double y)
{
    double a = look_abs(x), b = look_abs(y), lo = 0, hi = 90;
    for (int i = 0; i < 24; i++) {
        const double m = (lo + hi) * .5;
        if (a * look_sin(m) < b * look_cos(m)) lo = m; else hi = m;
    }
    double angle = (lo + hi) * .5;
    if (x < 0) angle = 180 - angle;
    if (y < 0) angle = -angle;
    return angle;
}

static bool window_mask(int shape, const double (*points)[2], size_t count, double u, double v)
{
    if (u < 0 || u > 1 || v < 0 || v > 1) return false;
    const double x = look_abs(u - .5) * 2, y = look_abs(v - .5) * 2;
    switch (shape) {
    case 7: return x * x * x * x + y * y * y * y <= 1;
    case 8: return x * x + y * y <= .78 + .22 * look_cos(polar(u - .5, v - .5) * 6);
    case 9: return v > .04 + .04 * look_sin(u * 13 * 180 / LOOK_PI) && v < .94 + .035 * look_cos(u * 15 * 180 / LOOK_PI);
    case 11: {
        bool inside = false;
        for (size_t i = 0, j = count - 1; i < count; j = i++) {
            const double ax = points[i][0], ay = points[i][1], bx = points[j][0], by = points[j][1];
            if ((ay > v) != (by > v) && u < (bx - ax) * (v - ay) / (by - ay) + ax) inside = !inside;
        }
        return inside;
    }
    default: return true;
    }
}

static double maximum(double a, double b) { return a > b ? a : b; }
static double minimum(double a, double b) { return a < b ? a : b; }

static bool mask(int shape, const double (*points)[2], size_t count, double u, double v)
{
    const double x = (u - .5) * 2, y = (v - .5) * 2;
    if (u < 0 || u > 1 || v < 0 || v > 1) return false;
    switch (shape) {
    case 0: return true;
    case 1: { const double a = maximum(look_abs(x) - .82, 0), b = maximum(look_abs(y) - .72, 0); return a * a + b * b <= .0784; }
    case 2: return x * x + y * y <= 1;
    case 3: return look_abs(x) <= 1 - maximum(0, look_abs(y) - .45) * .45;
    case 4: return look_abs(x) + look_abs(y) <= 1;
    case 5: { const double a = maximum(look_abs(x) - .62, 0) / .38; return a * a + y * y <= 1; }
    case 10: return x * x / (.9 * .9) + y * y / (.7 * .7) <= 1 || (x + .48) * (x + .48) + (y + .28) * (y + .28) < .3 ||
                    (x - .34) * (x - .34) + (y + .3) * (y + .3) < .38;
    case 6: return look_sqrt(u * u + (v - .5) * (v - .5)) > .105 && look_sqrt((1 - u) * (1 - u) + (v - .5) * (v - .5)) > .105;
    default: return window_mask(shape, points, count, u, v);
    }
}

typedef struct Warp { int algorithm; double overshoot, bend, scatter; uint32_t seed; } Warp;

static bool warp(const Warp *w, double u, double v, double Wd, double Hd, double p, double *x, double *y, double *alpha)
{
    p = look_clamp(p, 0, 1);
    if (p <= 0) return false;
    const double q = 1 - p, cx = (Wd - 1) / 2, cy = (Hd - 1) / 2, nx = (u - cx) / maximum(1, cx), ny = (v - cy) / maximum(1, cy);
    *x = u; *y = v; *alpha = 1;
    const int a = w->algorithm;
    switch (a) {
    case 0: *alpha = p; break;
    case 9: case 10: case 11: case 12: case 13: {
        const double ax = a == 10 || a == 12 ? 0 : a == 9 || a == 11 || a == 13 ? Wd - 1 : cx;
        const double ay = a == 9 || a == 10 || a == 11 ? 0 : a == 12 || a == 13 ? Hd - 1 : cy;
        *x = ax + (u - ax) * p; *y = ay + (v - ay) * p; *alpha = minimum(1, p * 2); break; }
    case 14: if (look_sqrt(nx * nx + ny * ny) > 1.4142135623730951 * p) return false; break;
    case 3: case 4: { const double e = a == 3 ? 0 : Hd - 1; *y = e + (v - e) * p; if (v > 1 && p < .08) return false;
        *alpha = minimum(1, p * 4); break; }
    case 5: case 6: case 7: case 8:
        if (a == 5) *x = u - Wd * q;
        if (a == 6) *x = u + Wd * q;
        if (a == 7) *y = v - Hd * q;
        if (a == 8) *y = v + Hd * q;
        if (*x < 0 || *x >= Wd || *y < 0 || *y >= Hd) return false;
        break;
    case 1: { const double s = p + nt_sin(p * LOOK_PI) * w->overshoot; *x = cx + (u - cx) * s; *y = Hd - 1 + (v - Hd + 1) * s;
        *alpha = minimum(1, p * 3); break; }
    case 2: { const double row = v / Hd, s = look_pow_positive(p, .5 + row * 1.4);
        *x = cx + (u - cx) * s + nt_sin(row * LOOK_PI) * q * w->bend; *y = Hd - 1 + (v - Hd + 1) * p; *alpha = minimum(1, p * 3); break; }
    case 15: { const uint32_t index = (uint32_t)(look_floor(u / 3) + look_floor(v / 2) * 101);
        const double r = look_hash(w->seed ^ ((index + 1u) * 2654435769u)) / 4294967296.0;
        *x = u + nx * q * q * w->scatter + (r - .5) * q * 6; *y = v + ny * q * q * w->scatter * .5 + q * q * 8; *alpha = p; break; }
    case 16: *x = cx + (u - cx) * p; *y = v + nt_sin(u * .5) * q * 3; *alpha = p; break;
    case 21: *x = cx + (u - cx) * nt_cos(q * LOOK_PI / 2); *y = v + look_abs(nx) * nt_sin(q * LOOK_PI) * Hd * .35 * (nx < 0 ? -1 : 1);
        *alpha = p; break;
    case 22: case 25: { const double angle = q * LOOK_PI * (a == 22 ? 3 : 1), s = p * p, dx = u - cx, dy = (v - cy) * 2;
        *x = cx + (dx * nt_cos(angle) - dy * nt_sin(angle)) * s; *y = cy + (dx * nt_sin(angle) + dy * nt_cos(angle)) * s * .5;
        *alpha = p; break; }
    case 23: { const double t = look_clamp(p * 1.6 - v / Hd * .6, 0, 1);
        *x = cx + (u - cx) * t; *y = cy + (v - cy) * t + nt_sin(v * .55 + q * 4) * q * 3; *alpha = t; break; }
    case 24: { const double angle = nt_atan2(ny, nx), petal = .78 + .22 * nt_cos(angle * 6), z = look_clamp(p / petal, 0, 1);
        *x = cx + (u - cx) * z; *y = cy + (v - cy) * z; *alpha = z; break; }
    default: break;
    }
    return true;
}

/* ---- The source camera ---- */

static double series_tan(double r)
{
    const double square = r * r;
    double sine = r, cosine = 1, st = r, ct = 1;
    for (int i = 1; i <= 10; i++) {
        st *= -square / ((2 * i) * (2 * i + 1)); sine += st;
        ct *= -square / ((2 * i - 1) * (2 * i)); cosine += ct;
    }
    return sine / cosine;
}

typedef struct Camera { Vec3 position, right, up, forward; double near_plane, far_plane, focal; NtCellSize screen; } Camera;

/* The source basis, reflected across world Z, and the horizontal focal. */
static Camera source_camera(const AtelierView *view)
{
    const ContentCamera *from = &view->camera;
    Camera c = {.position = from->position, .near_plane = from->near_plane, .far_plane = from->far_plane, .screen = view->screen};
    const double rad = LOOK_PI / 180;
    double cy, sy, cp, sp, cr, sr;
    if (view->exact) {
        cy = nt_cos(from->yaw * LOOK_PI / 180); sy = nt_sin(from->yaw * LOOK_PI / 180);
        cp = nt_cos(from->pitch * LOOK_PI / 180); sp = nt_sin(from->pitch * LOOK_PI / 180);
        cr = nt_cos(from->roll * LOOK_PI / 180); sr = nt_sin(from->roll * LOOK_PI / 180);
    } else {
        cy = look_source_cos(from->yaw * rad); sy = look_source_sin(from->yaw * rad);
        cp = look_source_cos(from->pitch * rad); sp = look_source_sin(from->pitch * rad);
        cr = look_source_cos(from->roll * rad); sr = look_source_sin(from->roll * rad);
    }
    c.forward = v3(sy * cp, sp, -cy * cp);
    const Vec3 a = v3(cy, 0, sy), b = v3(-sy * sp, cp, cy * sp);
    c.right = v3_add(v3_scale(a, cr), v3_scale(b, sr));
    c.up = v3_add(v3_scale(b, cr), v3_scale(a, -sr));
    const double radians = from->fov * LOOK_PI / 180 / 2;
    c.focal = view->screen.columns / (2 * (view->exact ? nt_tan(radians) : series_tan(radians)));
    return c;
}

static bool project(const Camera *c, Vec3 point, double *x, double *y, double *z)
{
    const Vec3 d = v3_sub(point, c->position);
    *z = v3_dot(d, c->forward);
    if (*z < c->near_plane || *z > c->far_plane) return false;
    *x = c->screen.columns / 2.0 + v3_dot(d, c->right) * c->focal / *z;
    *y = c->screen.rows / 2.0 - v3_dot(d, c->up) * c->focal / (*z * 2);
    return true;
}

/* ---- The texture: stock components and the Atelier painter ---- */

static uint32_t atelier_mix(uint32_t a, uint32_t b, double t)
{
    t = look_clamp(t, 0, 1);
    uint32_t out = 0;
    for (int k = 0; k < 24; k += 8) {
        const double av = (a >> k) & 255, bv = (b >> k) & 255;
        out |= (uint32_t)look_floor(av * (1 - t) + bv * t + .5) << k;
    }
    return out;
}

static uint32_t atelier_flat(uint32_t glyph, uint32_t fg, uint32_t bg)
{
    return glyph == 0x2580 || glyph == 0x2584 || glyph == 0x258c || glyph == 0x2590 ? atelier_mix(fg, bg, .5) : bg;
}

typedef enum InkOp { INK_PUT, INK_DOT, INK_TOOLS } InkOp;
typedef struct Layer { NtFrame *frame; NtCellPoint at; InkOp op; double alpha; } Layer;
typedef struct Paint {
    const Palette *palette;
    int id;
    uint32_t height, background, ink;
    Layer layers[8];
    size_t count;
    char glyph[4];
} Paint;

static NtResult texture_shade(void *context, const NtShadeSample *s, NtShadeCell *out, bool *keep)
{
    Paint *p = context;
    (void)keep;
    UiCell c = {32, p->ink, atelier_mix(p->background, palette_ink(p->palette, 235 + p->id * 35),
                                          .07 + s->position.y / (double)p->height * .035)};
    for (size_t i = 0; i < p->count; ++i) {
        const Layer *l = &p->layers[i];
        const NtCellSize size = nt_frame_size(l->frame);
        const int32_t x = s->position.x - l->at.x, y = s->position.y - l->at.y;
        if (x < 0 || y < 0 || x >= (int32_t)size.columns || y >= (int32_t)size.rows) continue;
        NtCellView v;
        const NtResult r = nt_frame_cell(l->frame, (NtCellPoint){x, y}, &v);
        if (r != NT_RESULT_OK) return r;
        const uint32_t g = v.glyph.count ? ui_decode(v.glyph) : 0, color = packed(v.style.foreground);
        if (l->op == INK_TOOLS && v.style.background.alpha) {
            c.glyph = 32;
            c.fg = packed(v.style.background);
            c.bg = atelier_mix(c.bg, packed(v.style.background), .22);
        }
        if (!g || (g == 32 && l->op != INK_PUT)) continue;
        if (l->op == INK_DOT && g >= 0x2800 && g <= 0x28ff) {
            if (c.glyph < 0x2800 || c.glyph > 0x28ff) { c.bg = atelier_flat(c.glyph, c.fg, c.bg); c.glyph = 0x2800; }
            c.glyph |= g - 0x2800;
            c.fg = atelier_mix(c.bg, color, l->alpha);
            continue;
        }
        const uint32_t b = atelier_flat(c.glyph, c.fg, c.bg);
        c = (UiCell){g, atelier_mix(b, color, l->alpha), b};
    }
    *out = (NtShadeCell){.glyph = {p->glyph, ui_encode(c.glyph, p->glyph)}, .columns = 1, .style = {.foreground = RGB(c.fg), .background = RGB(c.bg)}};
    return NT_RESULT_OK;
}

static NtResult publish(NtTree *tree, NtCellSize size)
{
    const NtResult r = nt_tree_tick(tree, 0, NT_MOTION_FULL);
    return r != NT_RESULT_OK ? r : nt_tree_publish(tree, size);
}

static NtLabelStyle plain_label(uint32_t color)
{
    return (NtLabelStyle){.width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO}, .wrap = NT_WRAP_CLUSTER, .tab_stop = 4, .color = {.foreground = RGB(color), .background = {0}}};
}

static NtResult label_frame(NtTree **tree, const char *text, size_t n, uint32_t color, NtCellSize size)
{
    NtNodeId node;
    const NtLabelOptions label = {.text = {text, n}, .style = plain_label(color)};
    NtResult r = nt_tree_create(NULL, tree);
    if (r == NT_RESULT_OK) r = nt_label_mount(*tree, (NtNodeId){0}, (NtMountOptions){.enabled = true, .focusable = false, .hit_testable = false}, &label, &node);
    return r == NT_RESULT_OK ? publish(*tree, size) : r;
}

/* The rule's ink walks the text hue wheel along its length. */
typedef struct RuleInk { const Palette *palette; } RuleInk;
static NtResult rule_ink(void *user, NtPaintCell *cell, bool *keep)
{
    const RuleInk *ink = user;
    (void)keep;
    cell->style.foreground = RGB(palette_ink(ink->palette, 230 + (cell->lead.x + 2) * 2));
    return NT_RESULT_OK;
}

typedef struct Look { const AtelierChrome *chrome; } Look;

static NtResult build_texture(NtFrame *out, const AtelierWindow *a, NtTimeUs now)
{
    const Palette *palette = a->palette;
    const AtelierChrome *chrome = a->chrome;
    const bool selected = a->selected;
    const NtCellSize size = nt_frame_size(out);
    const uint32_t width = size.columns, height = size.rows, th = chrome->tool_height;
    NtTree *trees[8] = {0};
    NtCanvas *canvas = NULL;
    NtFrame *dots = NULL;
    Paint p = {palette, a->id, height, a->background, a->ink, {{0}}, 0, {0}};
    NtResult r = NT_RESULT_OK;
    /* Four tools: the profile's order, glyphs and side. */
    const uint32_t *colors = a->tool_colors;
    static const NtWindowAction actions[4] = {NT_WINDOW_ACTION_MINIMIZE, NT_WINDOW_ACTION_MAXIMIZE,
                                              NT_WINDOW_ACTION_CUSTOM, NT_WINDOW_ACTION_CLOSE};
    uint32_t glyphs[4] = {0x2013, 0x2197, 0x25cc, 0xd7};
    if (chrome->profile == 1) { glyphs[0] = '_'; glyphs[1] = 0x25a1; }
    if (chrome->profile == 2) { glyphs[0] = 0x2014; glyphs[1] = 0x25a1; glyphs[2] = 0x25d0; }
    if (chrome->profile == 3) memcpy(glyphs, chrome->glyphs, sizeof(glyphs));
    const bool left = chrome->profile == 0 || (chrome->profile == 3 && chrome->left);
    NtWindowChrome tools = {.count = 4, .side = left ? NT_WINDOW_CHROME_LEFT : NT_WINDOW_CHROME_RIGHT,
                            .control = {chrome->tool_width, th}, .inset = 1, .placement = NT_WINDOW_CHROME_TEXT_MIDDLE};
    for (int i = 0; i < 4; ++i) {
        const int act = chrome->profile == 3 ? chrome->order[i] : chrome->profile == 0 ? (i + 3) % 4 : i;
        tools.controls[i] = (NtWindowControl){.action = actions[act], .glyph = nt_glyph_scalar(glyphs[act]),
                                              .ink = {.foreground = RGB(colors[act]), .background = RGB(colors[act])}};
    }
    NtNodeId node;
    r = nt_tree_create(NULL, &trees[0]);
    if (r == NT_RESULT_OK) r = nt_window_chrome_mount(trees[0], (NtNodeId){0}, (NtMountOptions){.enabled = true, .focusable = false, .hit_testable = false}, &tools, &node);
    if (r == NT_RESULT_OK) r = publish(trees[0], (NtCellSize){width, th});
    if (r == NT_RESULT_OK) p.layers[p.count++] = (Layer){(NtFrame *)nt_tree_frame(trees[0]), {0, 0}, INK_TOOLS, 1};
    /* Title, cut to two thirds of the width. */
    char title[192];
    snprintf(title, sizeof title, "%s%s", a->title, selected ? " / FOCUSED" : "");
    size_t n = strlen(title);
    if (n > (size_t)floor(width * .68)) n = (size_t)floor(width * .68);
    const int32_t tx = (int32_t)maximum(2, look_floor(width * .16));
    if (r == NT_RESULT_OK) r = label_frame(&trees[1], title, n, palette_ink(palette, 190), (NtCellSize){width - (uint32_t)tx, 1});
    if (r == NT_RESULT_OK) p.layers[p.count++] = (Layer){(NtFrame *)nt_tree_frame(trees[1]), {tx, (int32_t)th + 1}, INK_PUT, 1};
    /* A rule under the title. */
    RuleInk rule_colors = {palette};
    const NtRuleOptions rule = {.color = {.foreground = RGB(0xffffff), .background = {0}}};
    const NtPaintHook hook = {.glyph = rule_ink, .user = &rule_colors};
    if (r == NT_RESULT_OK) r = nt_tree_create(NULL, &trees[2]);
    if (r == NT_RESULT_OK) r = nt_rule_mount(trees[2], (NtNodeId){0}, (NtMountOptions){.enabled = true, .focusable = false, .hit_testable = false}, rule, &node);
    if (r == NT_RESULT_OK) r = nt_tree_set_paint_hook(trees[2], node, &hook);
    if (r == NT_RESULT_OK) r = publish(trees[2], (NtCellSize){width - 4, 1});
    if (r == NT_RESULT_OK) p.layers[p.count++] = (Layer){(NtFrame *)nt_tree_frame(trees[2]), {2, (int32_t)th + 3}, INK_PUT, .5};
    if (a->id == 1) {
        /* A live scope: one dot per column on a braille canvas. */
        r = r == NT_RESULT_OK ? nt_canvas_create(NULL, (NtCellSize){width * 2, height * 4}, &canvas) : r;
        if (r == NT_RESULT_OK) r = nt_canvas_clear(canvas, (NtRgba){0});
        for (uint32_t k = 0; r == NT_RESULT_OK && k + 8 < width; ++k) {
            const double phase = k * .22 + (double)now / 1000.0 * .0013;
            const double row = th + 8 + nt_sin(phase) * 2 + nt_sin(k * .67 - phase * .6);
            const int32_t x = (int32_t)look_floor((4.0 + k) * 2 + .5), y = (int32_t)look_floor(row * 4 + .5);
            r = nt_canvas_point(canvas, (NtCellPoint){x, y}, (NtCanvasInk){.color = RGB(palette_ink(palette, 170 + k * 2)), .owner = 0, .composite = NULL});
        }
        if (r == NT_RESULT_OK)
            r = nt_canvas_render_with(canvas, (NtCanvasRender){.sample = {.mode = NT_SAMPLE_BRAILLE, .average = NT_AVERAGE_LAST}, .coverage = NT_COVERAGE_GEOMETRIC},
                                      NULL, &dots);
        if (r == NT_RESULT_OK) p.layers[p.count++] = (Layer){dots, {0, 0}, INK_DOT, .88};
        const char *footer = "PEARL / 60 Hz PRESENTATION";
        if (r == NT_RESULT_OK) r = label_frame(&trees[3], footer, strlen(footer), palette_ink(palette, 180), (NtCellSize){width > 4 ? width - 4 : 1, 1});
        if (r == NT_RESULT_OK) p.layers[p.count++] = (Layer){(NtFrame *)nt_tree_frame(trees[3]), {4, (int32_t)height - 4}, INK_PUT, .9};
    } else {
        static const char *const lines[5] = {"SOURCE     STATE        RATE", "atlas      running      67/s",
                                             "iris       evidence     12/s", "pearl      synthesis    49/s",
                                             " Shared parents / one identity"};
        for (int k = 0; k < 5 && k < (int)height - 9 && r == NT_RESULT_OK; ++k) {
            const size_t len = strlen(lines[k]) < width - 6 ? strlen(lines[k]) : width - 6;
            r = label_frame(&trees[3 + k], lines[k], len, palette_ink(palette, 190 + k * 17), (NtCellSize){width - 3, 1});
            if (r == NT_RESULT_OK) p.layers[p.count++] = (Layer){(NtFrame *)nt_tree_frame(trees[3 + k]), {3, (int32_t)th + 6 + k}, INK_PUT, .85};
        }
    }
    NtSurfaceView root;
    if (r == NT_RESULT_OK) r = nt_surface_root(out, &root);
    if (r == NT_RESULT_OK) r = nt_surface_shade(&root, (NtCellRect){{0, 0}, size}, 0, NT_MOTION_FULL, texture_shade, &p, 0);
    for (int i = 0; i < 8; ++i) if (trees[i]) nt_tree_destroy(trees[i]);
    if (dots) nt_frame_destroy(dots);
    if (canvas) nt_canvas_destroy(canvas);
    return r;
}

/* ---- The splat ---- */

typedef struct Mapping {
    Warp warp;
    const Camera *camera;
    const double (*polygon)[2];
    size_t polygon_count;
    double alpha;
    int shape;
    double width, height, visibility, body, tool_height;
    Vec3 center;
    double cy, sy, cp, sp, cr, sr, anchor_x, anchor_y;
    bool anchor;
    double fade;
    char glyph[4];
} Mapping;

static bool map(const Mapping *m, double u, double v, double *x, double *y, double *z, double *alpha)
{
    double xx, yy;
    v = v < m->tool_height ? v : m->tool_height + (v - m->tool_height) * m->body;
    if (!warp(&m->warp, u, v, m->width, m->height, m->visibility, &xx, &yy, alpha)) return false;
    double dx = xx - m->width / 2, dy = -(yy - m->height / 2) * 2, dz = 0, a = dx * m->cy + dz * m->sy;
    dz = -dx * m->sy + dz * m->cy; dx = a;
    a = dy * m->cp - dz * m->sp; dz = dy * m->sp + dz * m->cp; dy = a;
    a = dx * m->cr - dy * m->sr; dy = dx * m->sr + dy * m->cr; dx = a;
    if (!project(m->camera, v3_add(m->center, v3(dx, dy, -dz)), x, y, z)) return false;
    if (m->anchor) { *x += m->anchor_x * (1 - m->visibility); *y += m->anchor_y * (1 - m->visibility); }
    return true;
}

static NtResult place(void *context, NtPoint texel, bool neighbour, NtSplatPoint *out, bool *visible)
{
    const Mapping *m = context;
    double x, y, z, alpha;
    *visible = map(m, texel.x, texel.y, &x, &y, &z, &alpha);
    if (*visible && !neighbour) {
        const double row = look_floor(texel.y), column = look_floor(texel.x);
        if ((m->body < .015 && row >= m->tool_height) ||
            (row >= m->tool_height && !mask(m->shape, m->polygon, m->polygon_count, (column + .5) / m->width, (row + .5) / m->height)) ||
            y < 4 || y >= (double)m->camera->screen.rows - 7 || x < -3 || x >= m->camera->screen.columns + 3) *visible = false;
    }
    if (*visible) *out = (NtSplatPoint){.position = {x, y}, .depth = z, .opacity = alpha};
    return NT_RESULT_OK;
}

/* The Atelier painter on the screen: background splats replace the glyph
 * and mix their color in, glyphs read the color beneath a half block. */
static NtResult splat_shade(void *context, const NtSplatFragment *f, NtShadeCell *out, bool *keep)
{
    Mapping *m = context;
    const uint32_t below = ui_decode(f->destination.glyph);
    UiCell c = {below, packed(f->destination.style.foreground), packed(f->destination.style.background)};
    if (f->pass == NT_SPLAT_BACKGROUND) {
        const uint32_t color = packed(f->source.style.background);
        c = (UiCell){32, color, atelier_mix(c.bg, color, m->fade * m->alpha * f->opacity)};
    } else {
        const uint32_t g = ui_decode(f->source.glyph);
        if (g == 32) { *keep = false; return NT_RESULT_OK; }
        const uint32_t b = atelier_flat(c.glyph, c.fg, c.bg);
        c = (UiCell){g, atelier_mix(b, packed(f->source.style.foreground), m->fade * f->opacity), b};
    }
    *out = (NtShadeCell){.glyph = {m->glyph, ui_encode(c.glyph, m->glyph)}, .columns = 1, .style = {.foreground = RGB(c.fg), .background = RGB(c.bg)}};
    return NT_RESULT_OK;
}

NtResult atelier_draw_window(const UiTarget *target, const AtelierView *view, const AtelierWindow *a)
{
    const double visibility = a->visibility;
    if (visibility <= 0) return NT_RESULT_OK;
    const double W = view->screen.columns, H = view->screen.rows;
    const Camera camera = source_camera(view);
    const double p = a->maximize, fade = a->fade, body = a->body;
    const double base_h = a->height / 2, base_x = a->position.x - a->width / 2 + W / 2.0;
    const double base_y = H / 2.0 - a->position.y / 2 - base_h / 2;
    const double x = base_x + (3 - base_x) * p, y = base_y + (6 - base_y) * p;
    const int width = (int)maximum(30, look_floor(a->width + (W - 6 - a->width) * p + .5));
    const int height = (int)maximum(8, look_floor(base_h + (H - 15 - base_h) * p + .5));
    if ((size_t)width * height > 7200 && (size_t)width * height > (size_t)W * H * 2) return NT_RESULT_OK;
    if (H <= 11) return NT_RESULT_OK;
    NtFrame *texture;
    NtResult r = nt_frame_create(NULL, (NtCellSize){(uint32_t)width, (uint32_t)height}, &texture);
    if (r != NT_RESULT_OK) return r;
    r = build_texture(texture, a, view->now);
    const double rad = LOOK_PI / 180, yaw = a->yaw * (1 - p) * rad, pitch = a->pitch * (1 - p) * rad, roll = a->roll * (1 - p) * rad;
    Mapping m = {.warp = {a->algorithm, a->overshoot, a->bend, a->scatter, a->seed}, .camera = &camera, .polygon = a->polygon,
                 .polygon_count = a->polygon_count, .alpha = a->alpha, .shape = a->shape, .width = width, .height = height,
                 .visibility = visibility, .body = body, .tool_height = a->chrome->tool_height,
                 .center = {x + width / 2.0 - W / 2.0, (H / 2.0 - y - height / 2.0) * 2, a->position.z * (1 - p)},
                 .cy = nt_cos(yaw), .sy = nt_sin(yaw), .cp = nt_cos(pitch), .sp = nt_sin(pitch), .cr = nt_cos(roll), .sr = nt_sin(roll),
                 .fade = fade};
    if (a->algorithm == 2 && a->windows > 0) {
        double ax, ay, az;
        if (project(&camera, v3(x + width / 2.0 - W / 2.0, (H / 2.0 - y - height) * 2, a->position.z * (1 - p)), &ax, &ay, &az)) {
            m.anchor = true;
            m.anchor_x = 3 + (a->index + .5) * (W - 6) / a->windows - ax;
            m.anchor_y = H - 6 - ay;
        }
    }
    const NtPanelSplat splat = {.source = texture, .region = {{0, 0}, {(uint32_t)width, (uint32_t)height}},
                                .viewport = {{0, 4}, {(uint32_t)W, (uint32_t)H - 7 - 4}}, .place = place, .place_context = &m,
                                .shade = splat_shade, .shade_context = &m, .max_extent = {5, 4}, .owner = 1};
    if (r == NT_RESULT_OK) r = ui_splats(target, &splat, 1);
    nt_frame_destroy(texture);
    return r;
}

int atelier_render(NtFrame *screen, const char *effect_name, const AtelierChrome *chrome, int shape,
                   const AtelierStep *steps, size_t count, NtTimeUs now)
{
    const TransitionInfo *effect = transition_find(effect_name);
    if (!effect || shape < 0 || shape > 11) return 2;
    static Palette palette;
    const PaletteConfig config = palette_defaults();
    palette_prepare(&config, &palette);
    Atelier windows[2] = {
        {1, 0, "PEARL / signal", {-22, 4, 0}, 44, 22, 12, {1, 1, 0, 0}, {0, 0, 0, 0}, {1, 1, 0, 0}, {1, 1, 0, 0}, false},
        {2, 1, "ATLAS / flight", {24, -6, -10}, 44, 22, -15, {1, 1, 0, 0}, {0, 0, 0, 0}, {1, 1, 0, 0}, {1, 1, 0, 0}, false},
    };
    int selected = 2;
    for (size_t i = 0; i < count && steps[i].at <= now; ++i) {
        act(&windows[0], steps[i].action, steps[i].at, .16);
        if (steps[i].action == ATELIER_RESTORE || steps[i].action == ATELIER_MAXIMIZE) selected = 1;
    }
    NtResult r = NT_RESULT_OK;
    for (int32_t y = 0; y < H && r == NT_RESULT_OK; ++y)
        for (int32_t x = 0; x < W && r == NT_RESULT_OK; ++x)
            r = nt_frame_set_glyph(screen, (NtCellPoint){x, y}, (NtByteView){"\xe2\x96\x80", 3}, 1,
                                   (NtCellStyle){.foreground = RGB(0x101319u), .background = RGB(0x101319u)}, 0);
    /* Farther windows first. */
    static const uint32_t colors[4] = {0xe9bf65, 0x7fd3ab, 0xbb9ae5, 0xef8b99};
    NtSurfaceView root;
    if (r == NT_RESULT_OK) r = nt_surface_root(screen, &root);
    const UiTarget target = {.view = &root, .now = now};
    const AtelierView view = {.screen = {W, H}, .camera = {{0, 0, 62}, 0, 0, 0, 67, .1, 100000}, .exact = false, .now = now};
    for (int k = 1; k >= 0 && r == NT_RESULT_OK; --k) {
        const Atelier *a = &windows[k];
        AtelierWindow w = {.id = a->id, .algorithm = effect->algorithm, .shape = shape, .title = a->title, .selected = selected == a->id,
                           .position = a->position, .width = a->width, .height = a->height, .yaw = a->yaw, .alpha = .8,
                           .overshoot = .18, .bend = 9, .scatter = 32, .seed = 2030, .visibility = tween(&a->visibility, now),
                           .maximize = tween(&a->maximize, now), .fade = tween(&a->fade, now), .body = tween(&a->body, now),
                           .chrome = chrome, .palette = &palette, .background = 0x101319, .ink = 0xdfd8cc,
                           .polygon = polygon, .polygon_count = 6, .windows = 2, .index = a->source_index};
        memcpy(w.tool_colors, colors, sizeof colors);
        r = atelier_draw_window(&target, &view, &w);
    }
    const char *titles[2] = {windows[0].title, windows[1].title};
    if (r == NT_RESULT_OK) r = ui_dock(screen, titles, 2, H);
    return r != NT_RESULT_OK;
}
