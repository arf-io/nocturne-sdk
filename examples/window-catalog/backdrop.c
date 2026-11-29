#include "backdrop.h"
#include "look_math.h"

#include <string.h>

/* Every operation rounds separately. */
#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

#define RGB(v) ((NtRgba){(uint8_t)((v) >> 16), (uint8_t)((v) >> 8), (uint8_t)(v), 255})

const char *const backdrop_styles[15] = {
    "linear", "double-axis", "wave", "plasma", "caustics", "vortex", "contours", "aurora",
    "woven", "moire", "tunnel", "diamond", "bilinear", "checker", "warp"
};

int backdrop_style(const char *name)
{
    for (int i = 0; i < 15; ++i)
        if (!strcmp(backdrop_styles[i], name)) return i;
    return -1;
}

static double fract(double x) { return x - look_floor(x); }

static double atan_small(double x)
{
    const double y = x / (1 + look_sqrt(1 + x * x)), q = y * y;
    double t = y, sum = y;
    for (int k = 3; k <= 81; k += 2) { t *= -q; sum += t / k; }
    return 2 * sum;
}

static double angle(double y, double x)
{
    if (!x && !y) return 0;
    const double ax = look_abs(x), ay = look_abs(y);
    double a = ax >= ay ? atan_small(ay / ax) : LOOK_PI / 2 - atan_small(ax / ay);
    if (x < 0) a = LOOK_PI - a;
    return y < 0 ? -a : a;
}

static double logarithm(double x)
{
    int e = 0;
    while (x < .75) { x *= 2; e--; }
    while (x > 1.5) { x *= .5; e++; }
    const double y = (x - 1) / (x + 1), q = y * y;
    double t = y, sum = y;
    for (int k = 3; k < 65; k += 2) { t *= q; sum += t / k; }
    return 2 * sum + e * .693147180559945309417;
}

static double seconds(const Backdrop *b) { return (double)(b->now_us / 1000) / 1000.0; }

double backdrop_field(const Backdrop *o, double nx, double ny)
{
    const double dt = seconds(o), t = (0 + dt * 1000) / 1000;
    const double a = (o->gradient_angle + 0 + dt * o->rotation_speed) * LOOK_PI / 180;
    const double b = (o->axis_pitch + 0 + dt * o->second_axis_speed) * LOOK_PI / 180;
    const double x = nx - o->pivot_x, y = ny - o->pivot_y;
    const double xr = x * look_source_cos(a) - y * look_source_sin(a), yr = x * look_source_sin(a) + y * look_source_cos(a);
    const double z = yr * look_source_sin(b), v = yr * look_source_cos(b), r = look_sqrt(xr * xr + v * v), ang = angle(v, xr);
    double p = xr;
    switch (o->style) {
    case 0: p = nx * look_source_cos(o->gradient_angle * LOOK_PI / 180) + ny * look_source_sin(o->gradient_angle * LOOK_PI / 180); break;
    case 1: p = xr + z * .6; break;
    case 2: p = xr + look_source_sin(v * 8 + t * .5) * .16; break;
    case 3: p = (look_source_sin(xr * 6 + t * .4) + look_source_sin(v * 8 - t * .6) + look_source_sin((xr + v) * 5 + t * .3) +
                 look_source_sin(r * 9 - t * .4)) * .18; break;
    case 4: p = look_abs(look_source_sin(xr * 8 + t * .23) + look_source_sin(v * 10 - t * .36)) * .22 +
                look_source_sin((xr + v) * 12 + t * .5) * .1; break;
    case 5: p = r * .6 + look_source_sin(ang * 3 + r * 14 - t * .9) * .22; break;
    case 6: p = look_source_sin(xr * 3 + t * .17) * .3 + look_source_sin(v * 4 - t * .21) * .3; break;
    case 7: p = v + .2 * look_source_sin(xr * 6 + t * .3) + .08 * look_source_sin(xr * 17 - t * .6); break;
    case 8: p = look_source_sin(xr * 18 + t * .4) * look_source_cos(v * 15 - t * .3) * .3; break;
    case 9: p = (look_source_sin(xr * 25 + t * .2) +
                 look_source_sin((xr * look_source_cos(b) - v * look_source_sin(b)) * 26 - t * .15)) * .17; break;
    case 10: p = -logarithm(r > .025 ? r : .025) * .3 + ang * .06; break;
    case 11: p = look_abs(xr) + look_abs(v); break;
    case 12: p = xr * v * 2 + xr * .4 + v * .6; break;
    case 13: p = look_source_sin(xr * 12) * look_source_sin(v * 12); break;
    case 14: p = r * .5 + look_source_sin(ang * 3 + t * .12) * .07; break;
    }
    return (p + 0 + dt * o->gradient_speed + o->gradient_phase) / o->gradient_screens;
}

static NtResult sample(void *context, const NtSubcellQuery *q, NtRgba *color, double *level)
{
    const Backdrop *b = context;
    const double f = backdrop_field(b, q->position.x / q->size.columns, q->position.y / q->size.rows);
    *color = RGB(palette_color_at(b->palette, f));
    *level = fract(f);
    return NT_RESULT_OK;
}

static NtResult threshold(void *context, NtCellPoint cell, unsigned dot, double *out)
{
    (void)context;
    *out = (look_hash((uint32_t)cell.x * 33 + (uint32_t)cell.y * 977 + dot * 71) % 997) / 997.0;
    return NT_RESULT_OK;
}

Backdrop backdrop_defaults(int style, const Palette *palette, const PaletteConfig *config)
{
    Backdrop b = {.style = style, .layout = NT_SUBCELL_UPPER_LOWER, .gradient_screens = .75, .gradient_angle = -18,
                  .gradient_speed = .06, .pivot_x = .5, .pivot_y = .5, .axis_pitch = 20, .rotation_speed = 4,
                  .second_axis_speed = 2, .star_density = .035, .palette = palette,
                  .paper = config->background, .ink = config->ink};
    return b;
}

static const uint32_t star_glyphs[12] = {46, 0xb7, 0x2219, 0x22c5, 0x2801, 0x2802, 0x2804, 0x2840, 0x2808, 0x2810, 0x2820, 0x2880};

static uint32_t packed(NtRgba c) { return ((uint32_t)c.red << 16) | ((uint32_t)c.green << 8) | c.blue; }

static size_t encode(uint32_t c, char out[4])
{
    if (c < 0x80) { out[0] = (char)c; return 1; }
    if (c < 0x800) { out[0] = (char)(0xc0 | (c >> 6)); out[1] = (char)(0x80 | (c & 63)); return 2; }
    out[0] = (char)(0xe0 | (c >> 12)); out[1] = (char)(0x80 | ((c >> 6) & 63)); out[2] = (char)(0x80 | (c & 63));
    return 3;
}

NtResult backdrop_shade(void *context, const NtShadeSample *s, NtShadeCell *out, bool *keep)
{
    Backdrop *b = context;
    b->now_us = s->now;
    b->paint = (NtSubcellPaint){.layout = b->layout, .sample = sample, .sample_context = b, .threshold = threshold,
                                .ink = RGB(b->ink), .paper = RGB(b->paper)};
    NtResult result = nt_shade_subcells(&b->paint, s, out, keep);
    if (result != NT_RESULT_OK || b->style == 14) return result;
    /* Twinkling stars: a hashed few cells fade in and out on their own period. */
    const uint32_t x = (uint32_t)s->position.x, y = (uint32_t)s->position.y;
    const uint32_t n = look_hash(41041u ^ x * 1973u ^ y * 9277u);
    if (n / 4294967296.0 > b->star_density) return NT_RESULT_OK;
    const double ms = seconds(b) * 1000;
    const uint32_t period = 2600 + n % 5800;
    const double phase = fract((ms + n % period) / period);
    double sine = look_source_sin(phase * LOOK_PI);
    if (sine < 0) sine = 0;
    double alpha = sine * sine;
    alpha *= alpha;
    alpha *= alpha;
    alpha *= .7;
    const uint32_t g = out->glyph.count == 3 && (unsigned char)out->glyph.data[2] == 0x80 &&
                       (unsigned char)out->glyph.data[1] == 0x96;    /* Upper half block. */
    const bool left = out->glyph.count == 3 && (unsigned char)out->glyph.data[1] == 0x96 &&
                      (unsigned char)out->glyph.data[2] == 0x8c;
    const uint32_t bg = g || left ? look_mix(packed(out->style.foreground), packed(out->style.background), .5)
                                  : packed(out->style.background);
    const uint32_t fg = look_mix(bg, palette_ink(b->palette, n % 360), alpha);
    *out = (NtShadeCell){.glyph = {b->star, encode(star_glyphs[n % 12], b->star)}, .columns = 1, .style = {.foreground = RGB(fg), .background = RGB(bg)}};
    return NT_RESULT_OK;
}

/* ---- Warp starfield ---- */

static double random_at(uint32_t seed, uint32_t index) { return look_hash(seed ^ ((index + 1) * 0x9e3779b9u)) / 4294967296.0; }
static double wrap_box(double value) { return fract(value / 100 + .5) * 100 - 50; }

static NtResult warp_star(void *user, const NtBackdropView *view, int32_t cx, int32_t cy, int32_t cz, uint32_t i,
                          NtStar *out)
{
    (void)user; (void)cx; (void)cy; (void)cz;
    const double ms = (double)(view->time / 1000), before = ms > 65 ? ms - 65 : 0;
    const double travel[3] = {0, 0, ms * 5 / 1000}, previous[3] = {0, 0, before * 5 / 1000};
    const NtVec3 c = view->camera.position;
    const double camera[3] = {c.x, c.y, -c.z};
    double world[3];
    for (int k = 0; k < 3; k++) world[k] = camera[k] + wrap_box((random_at(7331, i * 3 + k) - .5) * 100 - travel[k] - camera[k]);
    *out = (NtStar){.position = {world[0], world[1], -world[2]},
                    .previous = {world[0] + travel[0] - previous[0], world[1] + travel[1] - previous[1],
                                 -(world[2] + travel[2] - previous[2])},
                    .has_previous = true, .hue = 170 + random_at(2941, i) * 160, .seed = i};
    return NT_RESULT_OK;
}

static NtResult warp_look(void *user, const NtBackdropView *view, const NtStar *star, double distance, double z,
                          NtStarLook *out)
{
    (void)view; (void)distance;
    const Backdrop *b = user;
    const double alpha = look_clamp(1 - z / 70, .18, 1);
    *out = (NtStarLook){.color = RGB(palette_ink(b->palette, star->hue)), .mark_count = 1, .trail_alpha = alpha};
    out->marks[0] = (NtStarMark){.alpha = alpha, .scalar = z < 8 ? '*' : z < 20 ? 0x2219 : 0xb7};
    return NT_RESULT_OK;
}

/* The window projection: radian series basis, horizontal focal,
 * rows counted twice. */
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

static NtResult warp_project(void *user, const NtBackdropView *view, const NtCameraPose *camera, NtVec3 world,
                             bool *visible, double *x, double *y, double *depth)
{
    (void)user;
    const double rad = LOOK_PI / 180;
    const double cy = look_source_cos(camera->yaw * rad), sy = look_source_sin(camera->yaw * rad);
    const double cp = look_source_cos(camera->pitch * rad), sp = look_source_sin(camera->pitch * rad);
    const double cr = look_source_cos(camera->roll * rad), sr = look_source_sin(camera->roll * rad);
    const Vec3 f = v3(sy * cp, sp, -cy * cp), a = v3(cy, 0, sy), bb = v3(-sy * sp, cp, cy * sp);
    const Vec3 r = v3_add(v3_scale(a, cr), v3_scale(bb, sr)), u = v3_add(v3_scale(bb, cr), v3_scale(a, -sr));
    const Vec3 d = v3_sub(v3(world.x, world.y, world.z), v3(camera->position.x, camera->position.y, camera->position.z));
    const double z = v3_dot(d, f);
    *visible = false;
    if (z < view->near_depth || z > view->far_depth) return NT_RESULT_OK;
    const double focal = view->size.columns / (2 * series_tan(view->fov_degrees * LOOK_PI / 180 / 2));
    *x = view->size.columns / 2.0 + v3_dot(d, r) * focal / z;
    *y = view->size.rows / 2.0 - v3_dot(d, u) * focal / (z * 2);
    *depth = z;
    *visible = true;
    return NT_RESULT_OK;
}

/* The field through the subcell shade, handed to the backdrop's cells. */
static NtResult field_paint(void *user, const NtBackdropView *view, NtCellLayer *cells)
{
    NtFrame *frame;
    NtResult result = nt_frame_create(NULL, view->size, &frame);
    if (result != NT_RESULT_OK) return result;
    NtSurfaceView root;
    result = nt_surface_root(frame, &root);
    if (result == NT_RESULT_OK)
        result = nt_surface_shade(&root, (NtCellRect){{0, 0}, view->size}, view->time, NT_MOTION_FULL,
                                  backdrop_shade, user, 0);
    if (result == NT_RESULT_OK) result = nt_cell_layer_read_frame(cells, frame);
    nt_frame_destroy(frame);
    return result;
}

NtResult backdrop_render_warp(Backdrop *b, NtCameraPose camera, double fov, double near_depth, double far_depth,
                              NtFrame *frame)
{
    NtBackdropLayer layers[2] = {{0}, {0}};
    layers[0].kind = NT_BACKDROP_LAYER_PAINT;
    layers[0].paint = (NtBackdropPaint){.paint = field_paint, .user = b};
    layers[1].kind = NT_BACKDROP_LAYER_STARS;
    layers[1].stars = (NtStarfield){.source = NT_STARS_LIST, .count = 420, .star = warp_star, .look = warp_look,
                                    .project = warp_project, .user = b,
                                    .paint = {.rounding = NT_MIX_ROUND_WEIGHTED, .flatten = NT_FLATTEN_HALF_BLOCKS}};
    const NtBackdropView view = {.size = nt_frame_size(frame), .time = (NtTimeUs)b->now_us, .background = RGB(b->paper),
                                 .camera = camera, .fov_degrees = fov, .near_depth = near_depth, .far_depth = far_depth};
    return nt_backdrop_render(layers, 2, &view, frame);
}
