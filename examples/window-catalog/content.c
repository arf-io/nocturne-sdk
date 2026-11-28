/* Windows with generated content (window_content.c, window_content_source.c
 * of the original engine): a texture of a palette-gradient face, a framed
 * title, the document, a waveform scope and a footer label, drawn by stock
 * components into frames of their own and laid together with the original
 * stage blend; then the window is drawn as a panel mesh through the
 * original RC2 geometry and camera, on its own visibility clock, with the
 * maximize tween toward the camera, rolling, and the reader. */
#include "content.h"
#include "old_math.h"
#include "palette.h"
#include "transitions.h"
#include "ui.h"

#include <nocturne/canvas.h>
#include <nocturne/panel_mesh.h>
#include <nocturne/shade.h>
#include <nocturne/widgets.h>

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

#define RGB(v) ((NtRgba){(uint8_t)((v) >> 16), (uint8_t)((v) >> 8), (uint8_t)(v), 255})
static uint32_t packed(NtRgba c) { return ((uint32_t)c.red << 16) | ((uint32_t)c.green << 8) | c.blue; }

enum { W = 120, H = 40 };
static const char *const title = "PEARL / signal laboratory";
static const char *const text =
    "SIGNAL IS A MATERIAL\n\n128 samples / live source\nLayers retain their data\nwhile their surfaces move.";
static const char *const shape_names[10] = {"rectangle", "rounded", "ellipse", "hexagon", "diamond",
                                            "capsule", "ticket", "squircle", "petal", "wave"};

int content_shape(const char *name)
{
    for (int i = 0; i < 10; ++i) if (!strcmp(name, shape_names[i])) return i;
    return -1;
}

/* ---- The window's content clock ---- */

typedef struct Clock { double from, to, duration; NtTimeUs at; } Clock;

static double sample(const Clock *c, NtTimeUs now)
{
    const double t = c->duration ? old_clamp((double)(now >= c->at ? now - c->at : 0) / c->duration, 0, 1) : 1;
    double eased;
    (void)nt_ease(NT_SMOOTH, t, &eased);
    return c->from + (c->to - c->from) * eased;
}

typedef struct Content {
    Clock visibility, maximize;
    const TransitionInfo *effect, *window_effect;
    bool maximized, reader;
} Content;

static const double duration_us = 850000;

/* Window actions as the original applied them to generated content. */
static void act(Content *c, ContentAction action, NtTimeUs now)
{
    const double vis = sample(&c->visibility, now), max = sample(&c->maximize, now);
    if (action == CONTENT_READ) {
        c->visibility = (Clock){1, 1, 0, now};
        c->reader = true;
        return;
    }
    if (action == CONTENT_MAXIMIZE) {
        if (vis < 1) { c->visibility = (Clock){vis, 1, duration_us * (1 - vis), now}; c->effect = c->window_effect; }
        c->maximize = (Clock){max, c->maximized ? 0 : 1, duration_us, now};
        c->maximized = !c->maximized;
        return;
    }
    if (action == CONTENT_RESTORE) {
        c->maximize = (Clock){max, 0, duration_us, now};
        c->maximized = false;
    }
    const double to = action == CONTENT_RESTORE || action == CONTENT_ROLL_DOWN ? 1 : action == CONTENT_ROLL_UP ? .16 : 0;
    const double span = fabs(to - vis) > .1 ? fabs(to - vis) : .1;
    c->visibility = (Clock){vis, to, duration_us * span, now};
    c->effect = action == CONTENT_ROLL_UP || action == CONTENT_ROLL_DOWN ? transition_find("scroll-up") : c->window_effect;
}

/* ---- The original RC2 camera: radian series basis, horizontal focal ---- */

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

typedef struct Camera { Vec3 position, right, up, forward; double fov, near_plane, far_plane; NtCellSize screen; } Camera;

/* The source basis: radian series of the angles, reflected across world Z. */
static Camera rc2_camera(const ContentCamera *from, NtCellSize screen)
{
    Camera c = {.position = from->position, .fov = from->fov, .near_plane = from->near_plane, .far_plane = from->far_plane,
                .screen = screen};
    const double rad = OLD_PI / 180;
    const double cy = old_source_cos(from->yaw * rad), sy = old_source_sin(from->yaw * rad);
    const double cp = old_source_cos(from->pitch * rad), sp = old_source_sin(from->pitch * rad);
    const double cr = old_source_cos(from->roll * rad), sr = old_source_sin(from->roll * rad);
    c.forward = v3(sy * cp, sp, -cy * cp);
    const Vec3 a = v3(cy, 0, sy), b = v3(-sy * sp, cp, cy * sp);
    c.right = v3_add(v3_scale(a, cr), v3_scale(b, sr));
    c.up = v3_add(v3_scale(b, cr), v3_scale(a, -sr));
    return c;
}

static bool project(const Camera *c, Vec3 point, double *x, double *y, double *z)
{
    const Vec3 d = v3_sub(point, c->position);
    *z = v3_dot(d, c->forward);
    if (*z < c->near_plane || *z > c->far_plane) return false;
    const double focal = c->screen.columns / (2 * series_tan(c->fov * OLD_PI / 180 / 2));
    *x = c->screen.columns / 2.0 + v3_dot(d, c->right) * focal / *z;
    *y = c->screen.rows / 2.0 - v3_dot(d, c->up) * focal / (*z * 2);
    return true;
}

double content_depth(const ContentCamera *camera, Vec3 position)
{
    Vec3 right, up, forward;
    old_basis(camera->yaw, camera->pitch, camera->roll, &right, &up, &forward);
    return v3_dot(v3_sub(position, camera->position), forward);
}

/* ---- The generated texture ---- */

static uint32_t stage_mix(uint32_t a, uint32_t b, int32_t p)
{
    uint32_t out = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        const int32_t av = (int32_t)(a >> shift & 255), bv = (int32_t)(b >> shift & 255);
        out |= (uint32_t)(av + (bv - av) * p / 1000) << shift;
    }
    return out;
}

/* A frame of stock ink laid at an offset with its own ink opacity. */
typedef struct Ink { NtFrame *frame; NtCellPoint at; int32_t opacity; } Ink;

typedef struct Texture {
    const Palette *palette;
    uint32_t background, ink;
    double clock_ms;
    Ink layers[5];
    size_t count;
    char glyph[4];
} Texture;

static uint32_t gradient(const Texture *t, uint32_t x, uint32_t y, NtCellSize size)
{
    const double phase = ((double)x / size.columns + (double)y / size.rows + t->clock_ms / 18000.0) / t->palette->stop_total;
    double fract = phase > 9.0e18 || phase < -9.0e18 ? 0.0 : phase - (double)(int64_t)phase;
    if (fract < 0.0) fract += 1.0;
    if (fract >= 1.0) fract = 0.0;
    const uint32_t color = t->palette->ramp[(uint32_t)(fract * 2048)];
    uint32_t out = 0;
    for (int shift = 16; shift >= 0; shift -= 8) {
        const double a = (t->background >> shift) & 255u, b = (color >> shift) & 255u;
        out |= (uint32_t)(a * (1.0 - .72) + b * .72 + 0.5) << shift;
    }
    return out;
}

static NtResult texture_shade(void *context, const NtShadeSample *s, NtShadeCell *out, bool *keep)
{
    Texture *t = context;
    (void)keep;
    uint32_t glyph = 32, fg = t->ink;
    const uint32_t bg = gradient(t, (uint32_t)s->position.x, (uint32_t)s->position.y, s->size);
    for (size_t i = 0; i < t->count; ++i) {
        const Ink *l = &t->layers[i];
        const NtCellSize size = nt_frame_size(l->frame);
        const int32_t x = s->position.x - l->at.x, y = s->position.y - l->at.y;
        if (x < 0 || y < 0 || x >= (int32_t)size.columns || y >= (int32_t)size.rows) continue;
        NtCellView v;
        const NtResult r = nt_frame_cell(l->frame, (NtCellPoint){x, y}, &v);
        if (r != NT_RESULT_OK) return r;
        if (!v.glyph.count) continue;
        const uint32_t g = ui_decode(v.glyph);
        if (g >= 0x2800 && g <= 0x28ff) glyph = (glyph >= 0x2800 && glyph <= 0x28ff ? glyph : 0x2800) | g;
        else glyph = g;
        fg = stage_mix(bg, packed(v.style.foreground), l->opacity);
    }
    *out = (NtShadeCell){.glyph = {t->glyph, ui_encode(glyph, t->glyph)}, .columns = 1, .style = {.foreground = RGB(fg), .background = RGB(bg)}};
    return NT_RESULT_OK;
}

static NtLabelStyle cluster_label(uint32_t color)
{
    return (NtLabelStyle){.width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO}, .wrap = NT_WRAP_CLUSTER, .tab_stop = 4,
                          .color = {.foreground = RGB(color), .background = {0}}};
}

/* A stock component published alone into a frame of the given size. */
static NtResult stock_frame(NtTree **tree, NtCellSize size, const NtLabelOptions *label, const NtPanelOptions *panel)
{
    NtNodeId node;
    NtResult r = nt_tree_create(NULL, tree);
    if (r != NT_RESULT_OK) return r;
    const NtMountOptions plain = {.enabled = true, .focusable = false, .hit_testable = false};
    r = label ? nt_label_mount(*tree, (NtNodeId){0}, plain, label, &node) : nt_panel_mount(*tree, (NtNodeId){0}, plain, panel, &node);
    if (r == NT_RESULT_OK) r = nt_tree_tick(*tree, 0, NT_MOTION_FULL);
    if (r == NT_RESULT_OK) r = nt_tree_publish(*tree, size);
    return r;
}

static NtResult build_texture(NtFrame *out, const ContentWindow *window, double clock_ms)
{
    const NtCellSize size = nt_frame_size(out);
    const int shape = window->window.shape;
    const double *waveform = window->waveform;
    const char *title = window->title, *text = window->text;
    const uint32_t w = size.columns, h = size.rows, accent = window->accent;
    const bool shaped = !(shape == 0 || shape == 1 || shape == 6 || shape == 9), tight = shape == 4 || shape == 8;
    const uint32_t px = shaped ? (uint32_t)ceil(w * (tight ? .25 : shape == 3 ? .15 : .2)) : 4;
    const uint32_t py = shaped ? (uint32_t)ceil(h * (tight ? .25 : .18)) : 3;
    uint32_t inner = w > px * 2 ? w - px * 2 : 4;
    if (inner < 4) inner = 4;
    int64_t scope_row = (int64_t)py + 3;
    if (scope_row < (int64_t)h - py - 3) scope_row = (int64_t)h - py - 3;
    const int64_t start = shaped ? (int64_t)py + 2 : 3;
    const uint32_t rows = scope_row > start + 1 ? (uint32_t)(scope_row - start - 1) : 1;
    const int64_t remaining = (int64_t)h - py - scope_row;
    const uint32_t line_rows = remaining < 1 ? 1 : remaining > 3 ? 3 : (uint32_t)remaining;
    char padded[192];
    snprintf(padded, sizeof padded, " %s ", title);
    const char *label = window->label;

    NtTree *trees[5] = {0};
    Texture t = {window->palette, window->background, window->ink, clock_ms, {{0}}, 0, {0}};
    NtResult r = NT_RESULT_OK;
    /* The scope: the waveform's 128 points joined dot to dot on a braille canvas. */
    NtCanvas *canvas = NULL;
    NtFrame *scope = NULL;
    r = nt_canvas_create(NULL, (NtCellSize){inner * 2, line_rows * 4}, &canvas);
    if (r == NT_RESULT_OK) r = nt_canvas_clear(canvas, (NtRgba){0});
    /* Samples as per-mille levels, then point to point. */
    NtCellPoint prior = {0, 0};
    for (int k = 0; k < 128 && r == NT_RESULT_OK; ++k) {
        double value = .5 + waveform[k] * .4;
        value = value < 0 ? 0 : value > 1 ? 1 : value;
        int64_t level = (int64_t)(value * 1000.0 + .5);
        level = level < 0 ? 0 : level > 1000 ? 1000 : level;
        const NtCellPoint at = {(int32_t)((int64_t)k * ((int64_t)inner * 2 - 1) / 127),
                                (int32_t)((1000 - level) * ((int64_t)line_rows * 4 - 1) / 1000)};
        const NtCanvasInk ink = {.color = RGB(accent), .owner = 0, .composite = NULL};
        r = k ? nt_canvas_line(canvas, prior, at, ink) : nt_canvas_point(canvas, at, ink);
        prior = at;
    }
    if (r == NT_RESULT_OK) r = nt_canvas_render(canvas, NT_SAMPLE_BRAILLE, NULL, &scope);
    if (!shaped) {
        const NtPanelOptions box = {.framed = true, .border = {.foreground = RGB(accent), .background = {0}}, .glyphs = nt_border_glyphs(NT_BORDER_ROUNDED)};
        const NtLabelOptions heading = {.text = {padded, strlen(padded)}, .style = cluster_label(accent)};
        if (r == NT_RESULT_OK) r = stock_frame(&trees[0], (NtCellSize){w - 2, h - 2}, NULL, &box);
        if (r == NT_RESULT_OK) r = stock_frame(&trees[1], (NtCellSize){w - 4, h - 2}, &heading, NULL);
        if (r == NT_RESULT_OK) {
            t.layers[t.count++] = (Ink){(NtFrame *)nt_tree_frame(trees[0]), {1, 1}, 900};
            t.layers[t.count++] = (Ink){(NtFrame *)nt_tree_frame(trees[1]), {3, 1}, 900};
        }
    } else {
        const NtLabelOptions heading = {.text = {title, strlen(title)}, .style = cluster_label(accent)};
        if (r == NT_RESULT_OK) r = stock_frame(&trees[1], (NtCellSize){inner, 1}, &heading, NULL);
        if (r == NT_RESULT_OK) t.layers[t.count++] = (Ink){(NtFrame *)nt_tree_frame(trees[1]), {(int32_t)px, (int32_t)py}, 1000};
    }
    const NtLabelOptions body = {.text = {text, strlen(text)}, .style = cluster_label(window->ink)};
    if (r == NT_RESULT_OK) r = stock_frame(&trees[2], (NtCellSize){inner, rows}, &body, NULL);
    if (r == NT_RESULT_OK) {
        t.layers[t.count++] = (Ink){(NtFrame *)nt_tree_frame(trees[2]), {(int32_t)px, (int32_t)start}, 1000};
        t.layers[t.count++] = (Ink){scope, {(int32_t)px, (int32_t)scope_row}, 900};
    }
    if (!shaped && label[0] && r == NT_RESULT_OK) {
        const NtLabelOptions footer = {.text = {label, strlen(label)}, .style = cluster_label(accent)};
        r = stock_frame(&trees[3], (NtCellSize){w > 8 ? w - 8 : 1, 1}, &footer, NULL);
        if (r == NT_RESULT_OK) t.layers[t.count++] = (Ink){(NtFrame *)nt_tree_frame(trees[3]), {4, (int32_t)h - 2}, 1000};
    }
    NtSurfaceView root;
    if (r == NT_RESULT_OK) r = nt_surface_root(out, &root);
    if (r == NT_RESULT_OK) r = nt_surface_shade(&root, (NtCellRect){{0, 0}, size}, 0, NT_MOTION_FULL, texture_shade, &t, 0);
    for (int i = 0; i < 5; ++i) if (trees[i]) nt_tree_destroy(trees[i]);
    if (scope) nt_frame_destroy(scope);
    if (canvas) nt_canvas_destroy(canvas);
    return r;
}

/* ---- The window as a panel mesh ---- */

typedef struct Posed { Vec3 position; double width, height, yaw, pitch, roll; } Posed;

typedef struct Mesh {
    TransitionWindow window;
    Posed pose;
    const Camera *camera;
    double visibility, opacity;
    bool iris;
    int shape;
    char glyph[4];
} Mesh;

static NtResult place(void *context, NtPoint uv, NtMeshVertex *out, bool *visible)
{
    const Mesh *m = context;
    double alpha;
    const Vec3 local = transition_source_point(&m->window, uv.x, uv.y, m->visibility, &alpha);
    const double rad = OLD_PI / 180;
    const double cy = old_source_cos(m->pose.yaw * rad), sy = old_source_sin(m->pose.yaw * rad);
    const double cp = old_source_cos(m->pose.pitch * rad), sp = old_source_sin(m->pose.pitch * rad);
    const double cr = old_source_cos(m->pose.roll * rad), sr = old_source_sin(m->pose.roll * rad);
    const double a = local.x * cy + local.z * sy, b = -local.x * sy + local.z * cy, c = local.y * cp - b * sp;
    const Vec3 world = v3_add(m->pose.position, v3(a * cr - c * sr, a * sr + c * cr, -(local.y * sp + b * cp)));
    double x, y, z;
    if (!project(m->camera, world, &x, &y, &z)) { *visible = false; return NT_RESULT_OK; }
    *out = (NtMeshVertex){.position = {x, y}, .depth = z, .opacity = alpha * m->opacity};
    return NT_RESULT_OK;
}

static uint32_t flattened(const NtShadeCell *cell)
{
    const uint32_t g = ui_decode(cell->glyph);
    if (g == 0x2580 || g == 0x2584 || g == 0x258c || g == 0x2590)
        return old_mix(packed(cell->style.foreground), packed(cell->style.background), .5);
    return packed(cell->style.background);
}

/* The original window blend, as in the transitions. */
static NtResult shade(void *context, const NtMeshFragment *f, NtShadeCell *out, bool *keep)
{
    Mesh *m = context;
    const double u = f->uv.x, v = f->uv.y;
    if (!transition_shape_contains(m->shape, u, v)) { *keep = false; return NT_RESULT_OK; }
    if (m->iris) {
        const double dx = (u - .5) * 2, dy = (v - .5) * 2;
        if (old_texture_sqrt(dx * dx + dy * dy) > m->visibility * 1.4142135623730950488) { *keep = false; return NT_RESULT_OK; }
    }
    const double opacity = f->opacity < 0 ? 0 : f->opacity > 1 ? 1 : f->opacity;
    if (opacity < .005) { *keep = false; return NT_RESULT_OK; }
    const uint32_t below = ui_decode(f->destination.glyph), below_ink = packed(f->destination.style.foreground);
    const uint32_t source = ui_decode(f->source.glyph), source_ink = packed(f->source.style.foreground);
    const uint32_t background = old_mix(flattened(&f->destination), packed(f->source.style.background), opacity);
    uint32_t glyph = source, ink = old_mix(background, source_ink, opacity * 1.2 > 1 ? 1 : opacity * 1.2);
    if (source == 32 && opacity < .995 && below > 32) { glyph = below; ink = old_mix(background, below_ink, 1 - opacity); }
    const double tw = f->region_size.columns, th = f->region_size.rows;
    if (m->shape != 0 && m->shape != 1 &&
        (!transition_shape_contains(m->shape, u - 1.0 / tw, v) || !transition_shape_contains(m->shape, u + 1.0 / tw, v) ||
         !transition_shape_contains(m->shape, u, v - 1.0 / th) || !transition_shape_contains(m->shape, u, v + 1.0 / th))) {
        glyph = 0x2219;
        ink = old_mix(background, source_ink, opacity * 1.6 > 1 ? 1 : opacity * 1.6);
    }
    *out = (NtShadeCell){.glyph = {m->glyph, ui_encode(glyph, m->glyph)}, .columns = 1, .style = {.foreground = RGB(ink), .background = RGB(background)}};
    return NT_RESULT_OK;
}

NtResult content_draw_window(const UiTarget *target, const ContentView *view, const ContentWindow *window)
{
    const double vis = window->visibility;
    if (vis < .001) return NT_RESULT_OK;
    const NtCellSize screen = view->screen;
    const Camera camera_value = rc2_camera(&view->camera, screen), *camera = &camera_value;
    const TransitionWindow *geometry = &window->window;
    Posed pose = {window->position, geometry->width, geometry->height, window->yaw, window->pitch, window->roll};
    const double t = window->maximized;
    if (t > 0) {
        /* Maximized: toward a camera-facing rectangle 34 ahead, 90% of the view wide. */
        const double width = 2 * 34 * series_tan(camera->fov * OLD_PI / 360) * .9;
        const double height = width * ((double)screen.rows - 17) * 2 / screen.columns;
        const Vec3 target_point = v3_add(camera->position, v3_scale(camera->forward, 34));
        pose.position = v3_add(v3_scale(pose.position, 1 - t), v3_scale(target_point, t));
        pose.width = geometry->width * (1 - t) + width * t;
        pose.height = geometry->height * (1 - t) + height * t;
        pose.yaw = window->yaw * (1 - t);
        pose.pitch = window->pitch * (1 - t);
        pose.roll = window->roll * (1 - t);
    }
    /* The texture is as many cells as the window spans on screen. */
    double x0 = 0, y0 = 0, x1 = 60, y1 = 23, x, y, z;
    if (project(camera, v3_add(pose.position, v3(-pose.width / 2, -pose.height / 2, 0)), &x, &y, &z)) { x0 = x; y0 = y; }
    if (project(camera, v3_add(pose.position, v3(pose.width / 2, pose.height / 2, 0)), &x, &y, &z)) { x1 = x; y1 = y; }
    const uint32_t tw = (uint32_t)old_clamp(old_floor(old_abs(x1 - x0) + .5), 24, 100);
    const uint32_t th = (uint32_t)old_clamp(old_floor(old_abs(y1 - y0) + .5), 12, 40);
    if (tw * th > 4000) return NT_RESULT_OK;
    /* Generated windows are clipped to rows 9 to rows - 11. */
    const uint32_t limit = screen.rows > 11 ? screen.rows - 11 : 0;
    if (limit <= 9) return NT_RESULT_OK;
    NtFrame *texture;
    NtResult r = nt_frame_create(NULL, (NtCellSize){tw, th}, &texture);
    if (r != NT_RESULT_OK) return r;
    r = build_texture(texture, window, view->clock_ms);
    Mesh mesh = {.window = *geometry, .pose = pose, .camera = camera, .visibility = vis, .opacity = window->opacity,
                 .iris = geometry->profile == 0 && geometry->algorithm == 14, .shape = geometry->shape};
    mesh.window.width = pose.width;
    mesh.window.height = pose.height;
    const bool explosion = geometry->profile == 0 && geometry->algorithm == 15;
    const NtPanelMesh panel = {.source = texture, .region = {{0, 0}, {tw, th}}, .viewport = {{0, 9}, {screen.columns, limit - 9}},
                               .columns = explosion ? 6 : 8,
                               .rows = explosion ? 4 : (geometry->folds * 2 > 12 ? (uint32_t)geometry->folds * 2 : 12),
                               .seam = explosion ? 1e-6 : 0,
                               .place = place, .place_context = &mesh, .shade = shade, .shade_context = &mesh, .owner = 1};
    NtMeshDepth depth = {.values = view->depth, .count = (size_t)screen.columns * screen.rows, .tolerance = .001};
    if (r == NT_RESULT_OK) r = ui_meshes(target, &panel, 1, &depth);
    nt_frame_destroy(texture);
    return r;
}

/* ---- The reader: the whole document on a full-screen panel ---- */

static NtResult draw_reader(NtFrame *screen)
{
    const int width = W - 2, height = H - 2, inner = width - 2;
    const int title_rows = ui_text_lines(title, inner), page_rows = H - 4;
    const NtLabelOptions heading = {.text = {"Reader", 6}, .style = cluster_label(0xc6dace)};
    const NtPanelOptions frame = {.fill = RGB(0x101923u), .framed = true, .border = {.foreground = RGB(0xa3cabeu), .background = {0}},
                                  .glyphs = nt_border_glyphs(NT_BORDER_ROUNDED), .title = heading, .title_inset = 2};
    const NtLabelOptions top = {.text = {title, strlen(title)}, .style = cluster_label(0xd7dcca)};
    const NtLabelOptions body = {.text = {text, strlen(text)}, .style = cluster_label(0xe0dcd0)};
    const char *help = "PgUp/PgDn: scroll | Esc: exit | F6: next window";
    const NtLabelOptions footer = {.text = {help, strlen(help)}, .style = cluster_label(0xa3cabe)};
    NtTree *trees[4] = {0};
    NtResult r = stock_frame(&trees[0], (NtCellSize){(uint32_t)width, (uint32_t)height}, NULL, &frame);
    if (r == NT_RESULT_OK) r = stock_frame(&trees[1], (NtCellSize){(uint32_t)inner, (uint32_t)title_rows}, &top, NULL);
    if (r == NT_RESULT_OK)
        r = stock_frame(&trees[2], (NtCellSize){(uint32_t)inner, (uint32_t)(page_rows - title_rows - 1)}, &body, NULL);
    if (r == NT_RESULT_OK) r = stock_frame(&trees[3], (NtCellSize){(uint32_t)inner, 1}, &footer, NULL);
    if (r == NT_RESULT_OK)
        r = ui_overlay(screen, (NtCellRect){{1, 1}, {(uint32_t)width, (uint32_t)height}}, nt_tree_frame(trees[0]), NULL, 1, 1);
    if (r == NT_RESULT_OK) r = ui_glyphs(screen, (NtCellPoint){2, 2}, nt_tree_frame(trees[1]), 1);
    if (r == NT_RESULT_OK) r = ui_glyphs(screen, (NtCellPoint){2, (int32_t)(2 + title_rows + 1)}, nt_tree_frame(trees[2]), 1);
    if (r == NT_RESULT_OK) r = ui_glyphs(screen, (NtCellPoint){2, height}, nt_tree_frame(trees[3]), 1);
    for (int i = 0; i < 4; ++i) if (trees[i]) nt_tree_destroy(trees[i]);
    return r;
}

int content_render(NtFrame *screen, const char *effect, const ContentStep *steps, size_t count, int shape,
                   const double waveform[128], NtTimeUs now)
{
    const TransitionInfo *chosen = transition_find(effect);
    if (!chosen || shape < 0 || shape > 9) return 2;
    static Palette palette;
    const PaletteConfig config = palette_defaults();
    palette_prepare(&config, &palette);
    Content c = {.visibility = {0, 1, 0, 0}, .maximize = {0, 0, 0, 0}, .effect = transition_find("glass-dissolve"),
                 .window_effect = chosen};
    for (size_t i = 0; i < count && steps[i].at <= now; ++i) act(&c, steps[i].action, steps[i].at);
    NtSurfaceView root;
    NtResult r = nt_surface_root(screen, &root);
    for (int32_t y = 0; y < H && r == NT_RESULT_OK; ++y)
        for (int32_t x = 0; x < W && r == NT_RESULT_OK; ++x)
            r = nt_frame_set_glyph(screen, (NtCellPoint){x, y}, (NtByteView){"\xe2\x96\x80", 3}, 1,
                                   (NtCellStyle){.foreground = RGB(0x101319u), .background = RGB(0x101319u)}, 0);
    if (r == NT_RESULT_OK && !c.reader) {
        static double depth[W * H];
        for (size_t i = 0; i < W * H; ++i) depth[i] = DBL_MAX;
        char label[96];
        snprintf(label, sizeof label, "PEARL / %s", shape_names[shape]);
        const ContentView view = {.screen = {W, H}, .camera = {{0, 0, 62}, 0, 0, 0, 67, .1, 100000}, .clock_ms = (double)now / 1000.0,
                                  .depth = depth};
        const ContentWindow window = {
            .window = {.width = 34, .height = 18, .overshoot = .18, .bend = 9, .scatter = 32, .anchor_x = .5, .anchor_y = 1.15,
                       .folds = 6, .shape = shape, .seed = 2030, .profile = c.effect->profile, .algorithm = c.effect->algorithm},
            .position = {-4, 0, 0}, .visibility = sample(&c.visibility, now), .maximized = sample(&c.maximize, now), .opacity = .8,
            .title = title, .text = text, .label = label, .palette = &palette, .background = 0x101319u, .ink = 0xdfd8ccu,
            .accent = palette_ink(&palette, 180), .waveform = waveform};
        const UiTarget target = {.view = &root, .now = now};
        r = content_draw_window(&target, &view, &window);
    }
    const char *titles[1] = {title};
    if (r == NT_RESULT_OK) r = ui_dock(screen, titles, 1, H);
    if (r == NT_RESULT_OK && c.reader) r = draw_reader(screen);
    return r != NT_RESULT_OK;
}
