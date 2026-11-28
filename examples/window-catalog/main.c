/* Window Catalog: the original Nocturne window look, drawn with the stock
 * SDK. Every named look here is example data: transition formulas, the
 * original blend, palettes and chrome glyphs.
 *
 *   window_catalog transition <name> <native|source> <enter|exit> <time_us> [axis|posed|pair] [--dump PATH]
 *   window_catalog background <style> <time_us> [half|vertical|braille|cell] [--dump PATH]
 *   window_catalog chrome <mac|windows|gnome|custom> <width> <height> [left|right ORDER GLYPHS] [--dump PATH]
 *   window_catalog modal <time_us> [--dump PATH]
 *   window_catalog atelier <transition> <script> <time_us> [mac|windows|gnome|custom] [shape]
 *                          [tool_width tool_height left|right ORDER GLYPHS] [--dump PATH]
 *   window_catalog atlas <time_us> [--dump PATH]
 *   window_catalog content <transition> <minimize-restore|maximize|roll|read> <time_us> [shape [flat|sine]] [--dump PATH]
 *
 * A transition draws one 30 x 14 window carrying a 24 x 10 texture, seen
 * from 40 units by a 60 degree camera on an 80 x 30 screen, entering or
 * leaving over one second. The SDK's panel mesh places the window grid
 * through the named formula and rasterizes it; the shade callback carries
 * the original blend.
 */
#include "old_math.h"
#include "transitions.h"
#include "backdrop.h"
#include "atlas.h"
#include "content.h"
#include "atelier.h"
#include "ui.h"

#include <nocturne/panel_mesh.h>
#include <nocturne/modal.h>
#include <nocturne/present.h>
#include <nocturne/widgets.h>
#include <nocturne/window.h>
#include <nocturne/window_chrome.h>
#include <nocturne/shade.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The original engine rounds every operation separately. */
#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

#define RGB(v) ((NtRgba){(uint8_t)((v) >> 16), (uint8_t)((v) >> 8), (uint8_t)(v), 255})

static uint32_t packed(NtRgba c) { return ((uint32_t)c.red << 16) | ((uint32_t)c.green << 8) | c.blue; }

static uint32_t decode(NtByteView g)
{
    const unsigned char *b = (const unsigned char *)g.data;
    if (!g.count) return 32;
    if (g.count == 1) return b[0];
    if (g.count == 2) return ((b[0] & 31u) << 6) | (b[1] & 63u);
    if (g.count == 3) return ((b[0] & 15u) << 12) | ((b[1] & 63u) << 6) | (b[2] & 63u);
    return ((b[0] & 7u) << 18) | ((b[1] & 63u) << 12) | ((b[2] & 63u) << 6) | (b[3] & 63u);
}

static size_t encode(uint32_t c, char out[4])
{
    if (c < 0x80) { out[0] = (char)c; return 1; }
    if (c < 0x800) { out[0] = (char)(0xc0 | (c >> 6)); out[1] = (char)(0x80 | (c & 63)); return 2; }
    if (c < 0x10000) {
        out[0] = (char)(0xe0 | (c >> 12)); out[1] = (char)(0x80 | ((c >> 6) & 63)); out[2] = (char)(0x80 | (c & 63));
        return 3;
    }
    out[0] = (char)(0xf0 | (c >> 18)); out[1] = (char)(0x80 | ((c >> 12) & 63));
    out[2] = (char)(0x80 | ((c >> 6) & 63)); out[3] = (char)(0x80 | (c & 63));
    return 4;
}

static NtResult put(NtFrame *frame, int32_t x, int32_t y, uint32_t scalar, uint32_t fg, uint32_t bg)
{
    char bytes[4];
    const size_t n = encode(scalar, bytes);
    return nt_frame_set_glyph(frame, (NtCellPoint){x, y}, (NtByteView){bytes, n}, 1,
                              (NtCellStyle){.foreground = RGB(fg), .background = RGB(bg)}, 0);
}

static int failed(NtResult result, const char *what)
{
    if (result != NT_RESULT_OK) fprintf(stderr, "window_catalog: %s failed (%d)\n", what, (int)result);
    return result != NT_RESULT_OK;
}

/* ---- The original screen: half-block backdrop, window dock. ---- */

enum { SCREEN_W = 80, SCREEN_H = 30 };
static const uint32_t backdrop = 0x101319u;

static NtResult paint_backdrop(NtFrame *frame)
{
    const NtCellSize size = nt_frame_size(frame);
    for (int32_t y = 0; y < (int32_t)size.rows; ++y)
        for (int32_t x = 0; x < (int32_t)size.columns; ++x) {
            const NtResult result = put(frame, x, y, 0x2580, backdrop, backdrop);
            if (result != NT_RESULT_OK) return result;
        }
    return NT_RESULT_OK;
}

/* An interface panel: a translucent fill over whatever is beneath, then a
 * blank ink plane, with a line of text on each row. */
typedef struct Glass {
    uint32_t color;
    double alpha;
    const char *lines[4];
    uint32_t ink[4];
    int32_t indent;
    char glyph[4];
} Glass;

static NtResult glass(void *context, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    Glass *g = context;
    (void)keep;
    const uint32_t below = decode(sample->below.glyph);
    uint32_t fg = packed(sample->below.style.foreground);
    const uint32_t bg = old_lerp(packed(sample->below.style.background), g->color, g->alpha);
    if (below == 0x2580 || below == 0x2584 || (below >= 0x2800 && below <= 0x28ff)) fg = old_lerp(fg, g->color, g->alpha);
    const uint32_t flat = old_flattened(below, fg, bg);
    const int32_t row = sample->position.y, column = sample->position.x - g->indent;
    const char *line = row < 4 ? g->lines[row] : NULL;
    if (line && column >= 0 && column < (int32_t)strlen(line) && column < (int32_t)sample->size.columns - 2 * g->indent) {
        g->glyph[0] = line[column];
        *out = (NtShadeCell){.glyph = {g->glyph, 1}, .columns = 1, .style = {.foreground = RGB(g->ink[row]), .background = RGB(flat)}};
    } else {
        *out = (NtShadeCell){.glyph = {" ", 1}, .columns = 1, .style = {.foreground = RGB(flat), .background = RGB(flat)}};
    }
    return NT_RESULT_OK;
}

/* One dock slot per untitled window: 18 x 2 tabs two rows above the bottom. */
static NtResult paint_dock(const NtSurfaceView *root, int slot)
{
    Glass tab = {.color = 0x1b2830u, .alpha = .95, .lines = {"", "F6: full reader"},
                 .ink = {0xbad9cdu, 0x8ba5b0u}, .indent = 1};
    return nt_surface_shade(root, (NtCellRect){{2 + slot * 19, SCREEN_H - 2}, {18, 2}}, 0, NT_MOTION_FULL,
                            glass, &tab, 0);
}

/* ---- Transitions ---- */

enum { TEXTURE_W = 24, TEXTURE_H = 10 };

/* Must match texture_cells() in tools/parity/old_windows.py. */
static NtResult paint_texture(NtFrame *frame)
{
    for (int32_t y = 0; y < TEXTURE_H; ++y)
        for (int32_t x = 0; x < TEXTURE_W; ++x) {
            uint32_t g;
            const bool top = y == 0, low = y == TEXTURE_H - 1, left = x == 0, right = x == TEXTURE_W - 1;
            if ((top || low) && (left || right)) g = top ? (left ? 0x250c : 0x2510) : (left ? 0x2514 : 0x2518);
            else if (top || low) g = 0x2500;
            else if (left || right) g = 0x2502;
            else if ((x + 2 * y) % 7 == 0) g = 32;
            else g = 65 + (uint32_t)(x * 7 + y * 3) % 26;
            const uint32_t fg = ((200u + (uint32_t)(x * 5 % 56)) << 16) | ((180u + (uint32_t)(y * 9 % 76)) << 8) |
                                (150u + (uint32_t)(x * y % 100));
            const uint32_t bg = ((32u + (uint32_t)x * 4) << 16) | ((48u + (uint32_t)y * 6) << 8) |
                                (64u + (uint32_t)(x + y) * 3);
            const NtResult result = put(frame, x, y, g, fg, bg);
            if (result != NT_RESULT_OK) return result;
        }
    return NT_RESULT_OK;
}

typedef struct Camera {
    Vec3 position, right, up, forward;
    double near_plane, far_plane, cx, cy, focal;
} Camera;

/* The original perspective works in a 2 x 4 subcell grid of the screen. */
static Camera camera(Vec3 position, double yaw, double pitch, double roll, double fov, int width, int height)
{
    Camera c = {.position = position, .near_plane = .1, .far_plane = 1000};
    old_basis(yaw, pitch, roll, &c.right, &c.up, &c.forward);
    c.cx = width;
    c.cy = height * 2;
    c.focal = height * 2 * old_cos(fov * .5) / old_sin(fov * .5);
    return c;
}

typedef struct Placed {
    TransitionWindow window;
    bool source, iris;
    double visibility, alpha;
    Vec3 position, right, up, forward;
    const Camera *camera;
    char glyph[4];
} Placed;

static NtResult place(void *context, NtPoint uv, NtMeshVertex *out, bool *visible)
{
    const Placed *p = context;
    double opacity;
    const Vec3 local = p->source ? transition_source_point(&p->window, uv.x, uv.y, p->visibility, &opacity)
                                 : transition_native_point(&p->window, uv.x, uv.y, p->visibility, &opacity);
    const Vec3 world = v3_add(p->position, v3_add(v3_scale(p->right, local.x),
                                                  v3_add(v3_scale(p->up, local.y), v3_scale(p->forward, -local.z))));
    const Camera *c = p->camera;
    const Vec3 d = v3_sub(world, c->position);
    const double z = v3_dot(d, c->forward);
    if (z < c->near_plane || z > c->far_plane) {
        *visible = false;
        return NT_RESULT_OK;
    }
    const double f = c->focal / z;
    out->position = (NtPoint){(c->cx + v3_dot(d, c->right) * f) / 2, (c->cy - v3_dot(d, c->up) * f) / 4};
    out->depth = z;
    out->opacity = opacity * p->alpha;
    return NT_RESULT_OK;
}

static uint32_t flattened(const NtShadeCell *cell)
{
    const uint32_t g = decode(cell->glyph);
    if (g == 0x2580 || g == 0x2584 || g == 0x258c || g == 0x2590)
        return old_mix(packed(cell->style.foreground), packed(cell->style.background), .5);
    return packed(cell->style.background);
}

/* The original window blend: background mixed in encoded sRGB bytes, ink
 * at 1.2x opacity, a blank texel letting the glyph beneath show through,
 * and a dot on the rim of shaped windows. */
static NtResult shade(void *context, const NtMeshFragment *f, NtShadeCell *out, bool *keep)
{
    Placed *p = context;
    const double u = f->uv.x, v = f->uv.y;
    const int shape = p->window.shape;
    if (!transition_shape_contains(shape, u, v)) { *keep = false; return NT_RESULT_OK; }
    if (p->iris) {
        const double dx = (u - .5) * 2, dy = (v - .5) * 2;
        if (old_texture_sqrt(dx * dx + dy * dy) > p->visibility * 1.4142135623730950488) {
            *keep = false;
            return NT_RESULT_OK;
        }
    }
    const double opacity = f->opacity < 0 ? 0 : f->opacity > 1 ? 1 : f->opacity;
    if (opacity < .005) { *keep = false; return NT_RESULT_OK; }
    const uint32_t below = decode(f->destination.glyph), below_ink = packed(f->destination.style.foreground);
    const uint32_t source = decode(f->source.glyph);
    const uint32_t source_ink = packed(f->source.style.foreground);
    const uint32_t background = old_mix(flattened(&f->destination), packed(f->source.style.background), opacity);
    uint32_t glyph = source, ink = old_mix(background, source_ink, opacity * 1.2 > 1 ? 1 : opacity * 1.2);
    if (source == 32 && opacity < .995 && below > 32) {
        glyph = below;
        ink = old_mix(background, below_ink, 1 - opacity);
    }
    const double tw = f->region_size.columns, th = f->region_size.rows;
    if (shape != 0 && shape != 1 &&
        (!transition_shape_contains(shape, u - 1.0 / tw, v) || !transition_shape_contains(shape, u + 1.0 / tw, v) ||
         !transition_shape_contains(shape, u, v - 1.0 / th) || !transition_shape_contains(shape, u, v + 1.0 / th))) {
        glyph = 0x2219;
        ink = old_mix(background, source_ink, opacity * 1.6 > 1 ? 1 : opacity * 1.6);
    }
    *out = (NtShadeCell){.glyph = {p->glyph, encode(glyph, p->glyph)}, .columns = 1, .style = {.foreground = RGB(ink), .background = RGB(background)}};
    return NT_RESULT_OK;
}

/* Where the windows sit: on the camera axis, or posed in 3D under a
 * pitched camera, optionally with a second still window farther back. */
typedef struct Scene {
    const char *name;
    Vec3 camera;
    double camera_pitch;
    Vec3 window;
    double yaw, pitch, roll;
    bool second;
    Vec3 second_window;
    double second_yaw, second_pitch, second_roll;
} Scene;

static const Scene scenes[] = {
    {"axis", {0, 0, 40}, 0, {0, 0, 0}, 0, 0, 0, false, {0, 0, 0}, 0, 0, 0},
    {"posed", {0, 12, 48}, -9, {6, 2, -4}, 25, -10, 5, false, {0, 0, 0}, 0, 0, 0},
    {"pair", {0, 12, 48}, -9, {6, 2, -4}, 25, -10, 5, true, {-6, 6, -14}, -30, 8, -4},
};

static NtPanelMesh window_mesh(const NtFrame *texture, Placed *placed, bool source, const TransitionInfo *info)
{
    const bool explosion = source && info->profile == 0 && info->algorithm == 15;
    const uint32_t rows = explosion ? 4 : (placed->window.folds * 2 > 12 ? (uint32_t)placed->window.folds * 2 : 12);
    return (NtPanelMesh){
        .source = texture, .region = {{0, 0}, {TEXTURE_W, TEXTURE_H}},
        .viewport = {{0, 0}, {SCREEN_W, SCREEN_H}},
        .columns = source ? (explosion ? 6 : 8) : 12, .rows = source ? rows : 8,
        .seam = explosion ? 1e-6 : 0,
        .place = place, .place_context = placed, .shade = shade, .shade_context = placed, .owner = 1
    };
}

static Placed placed_window(const TransitionInfo *info, bool source, double visibility, Vec3 position,
                            double yaw, double pitch, double roll, const Camera *view)
{
    Placed p = {
        .window = {.width = 30, .height = 14, .overshoot = .18, .bend = 9, .scatter = 32, .anchor_x = .5,
                   .anchor_y = 1.15, .folds = 6, .shape = 0, .seed = 2030,
                   .profile = info->profile, .algorithm = info->algorithm},
        .source = source, .iris = info->profile == 0 && info->algorithm == 14,
        .visibility = visibility, .alpha = .8, .position = position, .camera = view
    };
    old_basis(yaw, pitch, roll, &p.right, &p.up, &p.forward);
    return p;
}

static int run_transition(NtFrame *screen, int argc, char **argv)
{
    if (argc < 6) return 2;
    const TransitionInfo *info = transition_find(argv[2]);
    const bool source = !strcmp(argv[3], "source"), enter = !strcmp(argv[4], "enter");
    const Scene *scene = &scenes[0];
    if (argc >= 7) {
        scene = NULL;
        for (size_t i = 0; i < sizeof(scenes) / sizeof(*scenes); ++i)
            if (!strcmp(argv[6], scenes[i].name)) scene = &scenes[i];
    }
    if (!info || !scene || (!source && strcmp(argv[3], "native")) || (!enter && strcmp(argv[4], "exit"))) return 2;
    const double t = old_clamp(strtod(argv[5], NULL) / 1e6, 0, 1), eased = t * t * (3 - 2 * t);
    const double visibility = enter ? eased : 1 - eased;

    const Camera view = camera(scene->camera, 0, scene->camera_pitch, 0, 60, SCREEN_W, SCREEN_H);
    Placed moving = placed_window(info, source, visibility, scene->window, scene->yaw, scene->pitch, scene->roll, &view);
    Placed still = placed_window(transition_find("glass-dissolve"), source, 1, scene->second_window,
                                 scene->second_yaw, scene->second_pitch, scene->second_roll, &view);
    NtFrame *texture;
    NtSurfaceView root;
    if (failed(paint_backdrop(screen), "backdrop") ||
        failed(nt_frame_create(NULL, (NtCellSize){TEXTURE_W, TEXTURE_H}, &texture), "texture")) return 1;
    int status = failed(paint_texture(texture), "texture") || failed(nt_surface_root(screen, &root), "root");
    /* Windows draw far to near along the camera's view, sharing one depth buffer. */
    NtPanelMesh meshes[2];
    size_t count = 0;
    const double near_depth = v3_dot(v3_sub(scene->window, view.position), view.forward);
    const double far_depth = v3_dot(v3_sub(scene->second_window, view.position), view.forward);
    if (scene->second && far_depth > near_depth) meshes[count++] = window_mesh(texture, &still, source, transition_find("glass-dissolve"));
    if (visibility >= .001) meshes[count++] = window_mesh(texture, &moving, source, info);
    if (scene->second && far_depth <= near_depth) meshes[count++] = window_mesh(texture, &still, source, transition_find("glass-dissolve"));
    if (!status && count) {
        static double depth_values[SCREEN_W * SCREEN_H];
        for (size_t i = 0; i < SCREEN_W * SCREEN_H; ++i) depth_values[i] = INFINITY;
        NtMeshDepth depth = {.values = depth_values, .count = SCREEN_W * SCREEN_H, .tolerance = .001};
        status = failed(nt_surface_project_meshes(&root, meshes, count, &depth), "mesh");
    }
    for (int tab = 0; !status && tab < (scene->second ? 2 : 1); ++tab) status = failed(paint_dock(&root, tab), "dock");
    nt_frame_destroy(texture);
    return status;
}

/* ---- Backdrops ---- */

static int copy_frame(const NtFrame *frame, NtFrame **screen)
{
    NtSurfaceView root;
    const NtSurfaceLayer copy = {.source = frame, .region = {{0, 0}, nt_frame_size(frame)}, .opacity = 1};
    return failed(nt_frame_create(NULL, nt_frame_size(frame), screen), "screen") ||
           failed(nt_surface_root(*screen, &root), "root") || failed(nt_surface_compose(&root, &copy, 1), "copy");
}

static int run_background(NtFrame **screen, int argc, char **argv)
{
    if (argc < 4) return 2;
    const int style = backdrop_style(argv[2]);
    static const char *const layouts[] = {"half", "vertical", "braille", "cell"};
    int layout = 0;
    if (argc >= 5) for (layout = 0; layout < 4 && strcmp(layouts[layout], argv[4]); ++layout) {}
    if (style < 0 || layout > 3) return 2;
    static Palette palette;
    const PaletteConfig config = palette_defaults();
    palette_prepare(&config, &palette);
    Backdrop backdrop = backdrop_defaults(style, &palette, &config);
    static const NtSubcellLayout map[] = {NT_SUBCELL_UPPER_LOWER, NT_SUBCELL_LEFT_RIGHT, NT_SUBCELL_BRAILLE, NT_SUBCELL_CELL};
    backdrop.layout = map[layout];
    const NtTimeUs now = strtoull(argv[3], NULL, 10);
    if (style == 14) {
        /* Warp flies a starfield over the field: the SDK backdrop renderer, the
         * scene's stock camera at (0, 10, 48) pitched -8, 65 degrees. */
        backdrop.now_us = now;
        const NtCameraPose camera = {.position = {0, 10, 48}, .yaw = 0, .pitch = -8, .roll = 0};
        return failed(nt_frame_create(NULL, (NtCellSize){100, 40}, screen), "screen") ||
               failed(backdrop_render_warp(&backdrop, camera, 65, .15, 500, *screen), "warp");
    }
    /* A stock panel whose background is the animated backdrop, on tree time. */
    const NtPanelOptions panel = {.background = {.shade = backdrop_shade, .context = &backdrop}};
    NtTree *tree;
    NtNodeId node;
    if (failed(nt_tree_create(NULL, &tree), "tree")) return 1;
    int status = failed(nt_panel_mount(tree, (NtNodeId){0}, (NtMountOptions){.enabled = true, .focusable = false, .hit_testable = false}, &panel, &node), "panel") ||
                 failed(nt_tree_tick(tree, now, NT_MOTION_FULL), "tick") ||
                 failed(nt_tree_publish(tree, (NtCellSize){100, 40}), "publish") ||
                 copy_frame(nt_tree_frame(tree), screen);
    nt_tree_destroy(tree);
    return status;
}

/* ---- Modal ---- */

/* The original stage painter: integer per-mille mixing, a translucent fill
 * that keeps half-block backdrops (their two halves converge at different
 * rates, which reads as faint scanlines), and ink that flattens what it
 * covers. */
static uint32_t stage_mix(uint32_t a, uint32_t b, int32_t p)
{
    uint32_t out = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        const int32_t av = (int32_t)(a >> shift & 255), bv = (int32_t)(b >> shift & 255);
        out |= (uint32_t)(av + (bv - av) * p / 1000) << shift;
    }
    return out;
}

typedef struct StageCell { uint32_t glyph, fg, bg; } StageCell;

static uint32_t stage_flat(const StageCell *c)
{
    return c->glyph == 0x2580 || c->glyph == 0x2584 || c->glyph == 0x258c ? stage_mix(c->bg, c->fg, 500) : c->bg;
}

static void stage_fill(StageCell *c, uint32_t color, int32_t opacity)
{
    const uint32_t next = stage_mix(stage_flat(c), color, opacity);
    c->fg = stage_mix(c->fg, next, opacity);
    c->bg = next;
    if (opacity == 1000) c->glyph = 32;
}

/* The stage draws only the glyphs its fonts were known to carry. */
static uint32_t stage_glyph(uint32_t g)
{
    const bool permitted = (g >= 0x2190 && g <= 0x22ff) || (g >= 0x2500 && g <= 0x25ff) || g == 0x2726 ||
        g == 0x2727 || g == 0x203a || g == 0x2039 || g == 0xd7 || g == 0xb0 || (g >= 32 && g <= 126) ||
        (g >= 0x2800 && g <= 0x28ff) || g == 0xb7 || g == 0x2022 || g == 0x2219 || g == 0x22c5 || g == 0x22c6 ||
        g == 0x207a || g == 0x2217;
    return permitted ? g : '?';
}

static void stage_put(StageCell *c, uint32_t glyph, uint32_t color)
{
    glyph = stage_glyph(glyph);
    c->bg = stage_flat(c);
    c->glyph = glyph;
    c->fg = color;
}

/* A stage layer: a frame of stock components plus the opacity of its fill.
 * Cells the frame left without a glyph keep the fill only. */
typedef struct StageLayer { const NtFrame *frame; NtCellPoint at; int32_t fill_opacity; } StageLayer;
typedef struct Stage { StageLayer layers[2]; size_t count; char glyph[4]; } Stage;

static NtResult stage_shade(void *context, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    Stage *stage = context;
    (void)keep;
    StageCell c = {decode(sample->below.glyph), packed(sample->below.style.foreground),
                   packed(sample->below.style.background)};
    for (size_t i = 0; i < stage->count; ++i) {
        const StageLayer *layer = &stage->layers[i];
        const NtCellSize size = nt_frame_size(layer->frame);
        const int32_t x = sample->position.x - layer->at.x, y = sample->position.y - layer->at.y;
        if (x < 0 || y < 0 || x >= (int32_t)size.columns || y >= (int32_t)size.rows) continue;
        NtCellView view;
        const NtResult result = nt_frame_cell(layer->frame, (NtCellPoint){x, y}, &view);
        if (result != NT_RESULT_OK) return result;
        if (layer->fill_opacity && view.style.background.alpha)
            stage_fill(&c, packed(view.style.background), layer->fill_opacity);
        if (view.glyph.count) stage_put(&c, decode(view.glyph), packed(view.style.foreground));
    }
    *out = (NtShadeCell){.glyph = {stage->glyph, encode(c.glyph, stage->glyph)}, .columns = 1, .style = {.foreground = RGB(c.fg), .background = RGB(c.bg)}};
    return NT_RESULT_OK;
}

static NtResult paint_stage(const void *context, NtPaintContext *paint, NtCellSize assigned)
{
    return nt_paint_shade(paint, (NtCellRect){{0, 0}, assigned}, stage_shade, (void *)context);
}

static NtResult backdrop_cell(void *context, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    (void)sample; (void)keep;
    const NtRgba color = RGB(*(const uint32_t *)context);
    *out = (NtShadeCell){.glyph = {"\xe2\x96\x80", 3}, .columns = 1, .style = {.foreground = color, .background = color}};
    return NT_RESULT_OK;
}

static const NtMountOptions plain = {.enabled = true, .focusable = false, .hit_testable = false};

static NtLabelStyle label_style(uint32_t color)
{
    return (NtLabelStyle){.width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO}, .wrap = NT_WRAP_WORD, .tab_stop = 4,
                          .color = {.foreground = RGB(color), .background = {0}}};
}

/* The modal's box: a rounded frame with its title two columns in and the
 * body below, drawn by stock components into a frame of their own. */
static NtResult modal_box(NtTree **out, const char *title, const char *body)
{
    NtTree *tree;
    NtNodeId panel, label;
    const NtPanelOptions box = {.fill = RGB(0x101721u), .framed = true, .border = {.foreground = RGB(0x9cccffu), .background = {0}},
                                .padding = {.left = 2, .top = 2, .right = 2, .bottom = 2}, .glyphs = nt_border_glyphs(NT_BORDER_ROUNDED),
                                .title = {.text = {title, strlen(title)}, .style = label_style(0x9cccffu)}, .title_inset = 2};
    const NtLabelOptions text = {.text = {body, strlen(body)}, .style = label_style(0xdfd8ccu)};
    NtResult result = nt_tree_create(NULL, &tree);
    if (result != NT_RESULT_OK) return result;
    result = nt_panel_mount(tree, (NtNodeId){0}, plain, &box, &panel);
    if (result == NT_RESULT_OK) result = nt_label_mount(tree, panel, plain, &text, &label);
    if (result == NT_RESULT_OK) result = nt_tree_tick(tree, 0, NT_MOTION_FULL);
    if (result == NT_RESULT_OK) result = nt_tree_publish(tree, (NtCellSize){76, 28});
    if (result != NT_RESULT_OK) nt_tree_destroy(tree);
    else *out = tree;
    return result;
}

static int run_modal(NtFrame **screen, int argc, char **argv)
{
    if (argc < 3) return 2;
    const NtTimeUs now = strtoull(argv[2], NULL, 10);
    NtTree *box = NULL, *tree = NULL;
    NtFrame *item = NULL;
    NtNodeId stack, base, layer, content;
    static uint32_t environment = 0x214365u;
    const NtPanelOptions backdrop = {.background = {.shade = backdrop_cell, .context = &environment}};
    int status = failed(modal_box(&box, " INTERFACE / CENTER ",
                                  "Every action also has a visible control. Escape dismisses one layer."), "box") ||
                 failed(nt_frame_create(NULL, (NtCellSize){72, 1}, &item), "item");
    /* The selected action row: a fill, a marker, a gap, then the label. */
    NtSurfaceView row;
    if (!status) status = failed(nt_surface_root(item, &row), "item") ||
                          failed(nt_surface_fill(&row, (NtCellRect){{0, 0}, {72, 1}}, RGB(0x223845u), 0), "item");
    const char *label = "\xe2\x96\xb6 \xc3\x97 Close / Escape";
    for (int32_t x = 0, at = 0; !status && label[at]; ++x) {
        const size_t n = (unsigned char)label[at] >= 0xe0 ? 3 : (unsigned char)label[at] >= 0xc0 ? 2 : 1;
        if (x != 1) status = failed(nt_surface_glyph(&row, (NtCellPoint){x, 0}, (NtByteView){label + at, n}, 1,
                                                     (NtCellStyle){.foreground = RGB(0x77ddcau), .background = {0}}, 0), "item");
        at += (int)n;
    }
    Stage stage = {{{box ? nt_tree_frame(box) : NULL, {0, 0}, 900}, {item, {2, 26}, 900}}, 2, {0}};
    const NtPanelContentProvider provider = {.context = &stage, .preferred = {76, 28}, .paint = paint_stage};
    const NtModalLayerOptions options = {.bounds = {{12, 6}, {76, 28}}, .dismissible = true};
    if (!status) status = failed(nt_tree_create(NULL, &tree), "tree") ||
        failed(nt_modal_stack_mount(tree, (NtNodeId){0}, plain, &stack), "stack") ||
        failed(nt_panel_mount(tree, stack, plain, &backdrop, &base), "backdrop") ||
        failed(nt_modal_push(tree, stack, &options, &layer), "push") ||
        failed(nt_panel_content_mount(tree, layer, plain, &provider, &content), "content") ||
        failed(nt_tree_tick(tree, now, NT_MOTION_FULL), "tick") ||
        failed(nt_tree_publish(tree, (NtCellSize){100, 40}), "publish") ||
        failed(nt_modal_settle(tree, stack), "settle");
    if (!status) status = copy_frame(nt_tree_frame(tree), screen);
    if (tree) nt_tree_destroy(tree);
    if (box) nt_tree_destroy(box);
    if (item) nt_frame_destroy(item);
    return status;
}

/* ---- Chrome ---- */

enum { CLOSE, MINIMIZE, MAXIMIZE, BACKGROUND };
static const char *const action_names[4] = {"close", "minimize", "maximize", "background"};
static const char *const action_labels[4] = {"Close", "Min", "Max", "Back"};
static const uint32_t action_colors[4] = {0xf18c8cu, 0xd7be7au, 0x8bcdb5u, 0xb7a8e0u};
static const NtWindowAction actions[4] = {NT_WINDOW_ACTION_CLOSE, NT_WINDOW_ACTION_MINIMIZE,
                                          NT_WINDOW_ACTION_MAXIMIZE, NT_WINDOW_ACTION_BACKGROUND};

/* The original chrome profiles: order, side and glyphs of the four controls. */
typedef struct Profile { const char *name; int order[4]; uint32_t glyphs[4]; bool left; } Profile;
static const Profile profiles[3] = {
    {"mac", {CLOSE, MINIMIZE, MAXIMIZE, BACKGROUND}, {0x25cf, 0x2212, '+', 0x25c7}, true},
    {"windows", {MINIMIZE, MAXIMIZE, BACKGROUND, CLOSE}, {0xd7, '_', 0x25a1, 0x25c7}, false},
    {"gnome", {BACKGROUND, MINIMIZE, MAXIMIZE, CLOSE}, {0xd7, 0x2304, 0x25a1, 0x25b1}, false},
};

static bool parse_order(const char *text, int order[4])
{
    int count = 0;
    while (*text && count < 4) {
        int found = -1;
        for (int a = 0; a < 4; ++a) {
            const size_t n = strlen(action_names[a]);
            if (!strncmp(text, action_names[a], n) && (text[n] == ',' || !text[n])) { found = a; text += n; }
        }
        if (found < 0) return false;
        order[count++] = found;
        if (*text == ',') ++text;
    }
    return count == 4 && !*text;
}

static bool parse_glyphs(const char *text, uint32_t glyphs[4])
{
    int count = 0;
    const unsigned char *b = (const unsigned char *)text;
    while (*b && count < 4) {
        const size_t n = *b >= 0xf0 ? 4 : *b >= 0xe0 ? 3 : *b >= 0xc0 ? 2 : 1;
        glyphs[count++] = decode((NtByteView){(const char *)b, n});
        b += n;
        if (*b == ',') ++b;
    }
    return count == 4 && !*b;
}

/* The theatre toolbar of a source presentation: stock chrome controls in
 * a frame of their own (columns wide, six rows above them), custom glyphs
 * by position, profile glyphs by action. */
static NtResult toolbar_tree(const Profile *p, bool custom, uint32_t width, uint32_t height, uint32_t columns, NtTree **out)
{
    NtWindowChrome chrome = {.count = 4, .side = p->left ? NT_WINDOW_CHROME_LEFT : NT_WINDOW_CHROME_RIGHT,
                             .control = {width, height}, .inset = p->left ? 3 : 4, .gap = 1, .top = 6};
    for (int i = 0; i < 4; ++i) {
        const int a = p->order[i];
        const uint32_t glyph = custom ? p->glyphs[i] : p->glyphs[a];
        chrome.controls[i] = (NtWindowControl){.action = actions[a], .glyph = nt_glyph_scalar(glyph),
                                               .label = {action_labels[a], strlen(action_labels[a])},
                                               .ink = {.foreground = RGB(action_colors[a]), .background = RGB(0x1e2938u)}, .framed = true,
                                               .border = nt_border_glyphs(NT_BORDER_ROUNDED)};
    }
    NtTree *bar = NULL;
    NtNodeId node;
    NtResult r = nt_tree_create(NULL, &bar);
    if (!r) r = nt_window_chrome_mount(bar, (NtNodeId){0}, (NtMountOptions){.enabled = true, .focusable = false, .hit_testable = true}, &chrome, &node);
    if (!r) r = nt_tree_tick(bar, 0, NT_MOTION_FULL);
    if (!r) r = nt_tree_publish(bar, (NtCellSize){columns, 6 + height});
    if (r && bar) nt_tree_destroy(bar);
    else *out = bar;
    return r;
}

/* The toolbar laid over the screen with the stage blend. */
static NtResult toolbar_draw(const UiTarget *target, NtTree *bar)
{
    Stage stage = {{{nt_tree_frame(bar), {0, 0}, 880}}, 1, {0}};
    return ui_shade(target, (NtCellRect){{0, 0}, nt_frame_size(nt_tree_frame(bar))}, stage_shade, &stage);
}

static int run_chrome(NtFrame **screen, int argc, char **argv)
{
    if (argc < 5) return 2;
    const uint32_t width = (uint32_t)strtoul(argv[3], NULL, 10), height = (uint32_t)strtoul(argv[4], NULL, 10);
    Profile p = {"custom", {MINIMIZE, MAXIMIZE, BACKGROUND, CLOSE}, {0x2212, 0x25a1, 0x25c7, 0xd7}, false};
    bool custom = true;
    for (int i = 0; i < 3; ++i) if (!strcmp(argv[2], profiles[i].name)) { p = profiles[i]; custom = false; }
    if (custom && strcmp(argv[2], "custom")) return 2;
    if (custom && argc >= 6) p.left = !strcmp(argv[5], "left");
    if (custom && argc >= 7 && !parse_order(argv[6], p.order)) return 2;
    if (custom && argc >= 8 && !parse_glyphs(argv[7], p.glyphs)) return 2;
    if (!width || !height) return 2;

    /* The backdrop the toolbar sits on. */
    static Palette palette;
    const PaletteConfig config = palette_defaults();
    palette_prepare(&config, &palette);
    Backdrop backdrop = backdrop_defaults(1, &palette, &config);
    NtSurfaceView root;
    int status = failed(nt_frame_create(NULL, (NtCellSize){100, 40}, screen), "screen") ||
                 failed(nt_surface_root(*screen, &root), "root") ||
                 failed(nt_surface_shade(&root, (NtCellRect){{0, 0}, {100, 40}}, 0, NT_MOTION_FULL,
                                         backdrop_shade, &backdrop, 0), "backdrop");
    NtTree *bar = NULL;
    if (!status) status = failed(toolbar_tree(&p, custom, width, height, 100, &bar), "chrome");
    const UiTarget target = {.view = &root};
    if (!status) status = failed(toolbar_draw(&target, bar), "stage");
    if (bar) nt_tree_destroy(bar);
    return status;
}

static int dump(const NtFrame *frame, const char *path)
{
    FILE *out = fopen(path, "w");
    if (!out) return 1;
    const NtCellSize size = nt_frame_size(frame);
    int ok = 1;
    for (int32_t y = 0; ok && y < (int32_t)size.rows; ++y)
        for (int32_t x = 0; ok && x < (int32_t)size.columns; ++x) {
            NtCellView cell;
            ok = nt_frame_cell(frame, (NtCellPoint){x, y}, &cell) == NT_RESULT_OK;
            if (ok) fprintf(out, "%d\t%d\t%u\t%u\t%u\n", x, y, decode(cell.glyph),
                            packed(cell.style.foreground), packed(cell.style.background));
        }
    return fclose(out) || !ok;
}

static NtResult file_write(void *stream, NtByteView bytes)
{
    return fwrite(bytes.data, 1, bytes.count, stream) == bytes.count ? NT_RESULT_OK : NT_RESULT_TRANSPORT_FAILED;
}

int main(int argc, char **argv)
{
    old_math_init();
    const char *dump_path = NULL;
    if (argc >= 3 && !strcmp(argv[argc - 2], "--dump")) {
        dump_path = argv[argc - 1];
        argc -= 2;
    }
    if (argc < 2) {
        fputs("usage: window_catalog transition <name> <native|source> <enter|exit> <time_us> [--dump PATH]\n"
              "       window_catalog background <style> <time_us> [half|vertical|braille|cell] [--dump PATH]\n", stderr);
        return 2;
    }
    NtFrame *screen = NULL;
    int status = 2;
    if (!strcmp(argv[1], "transition")) {
        if (failed(nt_frame_create(NULL, (NtCellSize){SCREEN_W, SCREEN_H}, &screen), "screen")) return 1;
        status = run_transition(screen, argc, argv);
    } else if (!strcmp(argv[1], "background")) {
        status = run_background(&screen, argc, argv);
    } else if (!strcmp(argv[1], "chrome")) {
        status = run_chrome(&screen, argc, argv);
    } else if (!strcmp(argv[1], "atlas") && argc >= 3) {
        status = failed(nt_frame_create(NULL, (NtCellSize){160, 52}, &screen), "screen") ||
                 atlas_render(screen, strtoull(argv[2], NULL, 10));
    } else if (!strcmp(argv[1], "content") && argc >= 5) {
        /* Window action scripts, the same as tools/parity/old_windows.py CONTENT_SCRIPTS. */
        static const struct { const char *name; ContentStep steps[2]; size_t count; } scripts[] = {
            {"minimize-restore", {{1000000, CONTENT_MINIMIZE}, {3000000, CONTENT_RESTORE}}, 2},
            {"maximize", {{1000000, CONTENT_MAXIMIZE}, {3000000, CONTENT_MAXIMIZE}}, 2},
            {"roll", {{1000000, CONTENT_ROLL_UP}, {3000000, CONTENT_ROLL_DOWN}}, 2},
            {"read", {{1000000, CONTENT_READ}, {0, CONTENT_READ}}, 1},
        };
        const int shape = argc >= 6 ? content_shape(argv[5]) : 0;
        /* Scope data, as tools/parity/old_windows.py content_waveform. */
        double waveform[128] = {0};
        if (argc >= 7 && !strcmp(argv[6], "sine"))
            for (int i = 0; i < 128; ++i) waveform[i] = sin(i * 0.2) * 0.9;
        for (size_t i = 0; i < sizeof(scripts) / sizeof(*scripts); ++i)
            if (!strcmp(argv[3], scripts[i].name)) {
                status = failed(nt_frame_create(NULL, (NtCellSize){120, 40}, &screen), "screen") ||
                         content_render(screen, argv[2], scripts[i].steps, scripts[i].count, shape, waveform,
                                        strtoull(argv[4], NULL, 10));
            }
    } else if (!strcmp(argv[1], "atelier") && argc >= 5) {
        /* Scripts as tools/parity/old_windows.py ATELIER_SCRIPTS. */
        static const struct { const char *name; AtelierStep steps[2]; } scripts[] = {
            {"minimize-restore", {{1000000, ATELIER_MINIMIZE}, {3000000, ATELIER_RESTORE}}},
            {"maximize", {{1000000, ATELIER_MAXIMIZE}, {3000000, ATELIER_MAXIMIZE}}},
            {"roll", {{1000000, ATELIER_ROLL_UP}, {3000000, ATELIER_ROLL_DOWN}}},
            {"fade", {{1000000, ATELIER_FADE}, {3000000, ATELIER_FADE}}},
            {"close-restore", {{1000000, ATELIER_CLOSE}, {3000000, ATELIER_RESTORE}}},
        };
        static const char *const profiles[4] = {"mac", "windows", "gnome", "custom"};
        AtelierChrome chrome = {.order = {0, 1, 2, 3}, .glyphs = {0x2013, 0x25a1, 0x25cc, 0xd7}, .tool_width = 6, .tool_height = 2};
        if (argc >= 6) for (chrome.profile = 0; chrome.profile < 4 && strcmp(argv[5], profiles[chrome.profile]); ++chrome.profile) {}
        const int shape = argc >= 7 ? atelier_shape(argv[6]) : 0;
        if (argc >= 12) {
            /* tool width, tool height, side, order "minimize,maximize,fade,close", glyphs "a,b,c,d" */
            static const char *const actions[4] = {"minimize", "maximize", "fade", "close"};
            chrome.tool_width = (uint32_t)strtoul(argv[7], NULL, 10);
            chrome.tool_height = (uint32_t)strtoul(argv[8], NULL, 10);
            chrome.left = !strcmp(argv[9], "left");
            const char *at = argv[10];
            for (int i = 0; i < 4; ++i) {
                for (int k = 0; k < 4; ++k)
                    if (!strncmp(at, actions[k], strlen(actions[k]))) { chrome.order[i] = k; at += strlen(actions[k]); break; }
                if (*at == ',') ++at;
            }
            uint32_t glyphs[4];
            if (parse_glyphs(argv[11], glyphs)) memcpy(chrome.glyphs, glyphs, sizeof(glyphs));
        }
        for (size_t i = 0; chrome.profile < 4 && shape >= 0 && i < sizeof(scripts) / sizeof(*scripts); ++i)
            if (!strcmp(argv[3], scripts[i].name)) {
                status = failed(nt_frame_create(NULL, (NtCellSize){120, 40}, &screen), "screen") ||
                         atelier_render(screen, argv[2], &chrome, shape, scripts[i].steps, 2, strtoull(argv[4], NULL, 10));
            }
    } else if (!strcmp(argv[1], "modal")) {
        status = run_modal(&screen, argc, argv);
    }
    if (status == 2) fputs("window_catalog: unknown item or arguments\n", stderr);
    if (!status) {
        if (dump_path) status = dump(screen, dump_path);
        else {
            NtAnsiPresenter presenter = {.capabilities = {.color = NT_COLOR_TRUECOLOR, .interactive = false,
                                                          .utf8 = true, .half_blocks = true, .braille = true,
                                                          .width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO}},
                                         .matte = RGB(backdrop), .write = file_write, .write_context = stdout};
            const NtFrameSink sink = {.context = &presenter, .present = nt_ansi_present};
            status = nt_frame_present(&sink, screen, 0) != NT_RESULT_OK;
        }
    }
    if (screen) nt_frame_destroy(screen);
    return status;
}
