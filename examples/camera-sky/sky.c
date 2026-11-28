/* The original Nocturne skies as data and formulas for <nocturne/backdrop.h>.
 * Every formula here is art carried over from nocturne-tui-sdk native/src
 * (render.c background and stars, sky_source.c, window_application.c;
 * MIT, same copyright holder). The SDK supplies the layer machinery:
 * sampling, star lattices, projection, trails, layer-raster fragments and
 * cell-layer painting. */
#include "camera_sky.h"
#include "source/old_math.h"
#include "source/old_stars.h"
#include "source/window_palette_source.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PI 3.14159265358979323846

static NtRgba rgba(uint32_t rgb) { return (NtRgba){(uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb, 255}; }

/* ---- Environment styles (render.c background) ------------------------- */

static const char *const env_styles[] = {"solid", "linear", "plasma", "wave", "caustic", "contours"};

typedef struct Environment {
    int style;
    uint32_t background;
    NtTimeUs palette_time;
    bool palette_ready;
    uint32_t palette[256];
} Environment;

static NtResult env_scalar(void *user, const NtBackdropView *view, NtBackdropSample at, double *out)
{
    const Environment *e = user;
    const double x = at.x * 2, y = at.y * 4, t = view->time / 1e6;
    double p = 0;
    switch (e->style) {
    case 1: p = x * .004 + t * .055; break;
    case 2: p = .25 * (old_sin(x * .9 + t * 24) + old_sin(y * 1.7 - t * 18) + old_sin((x + y) * .55 + t * 11) +
                       old_sin(old_sqrt((x - 180.0) * (x - 180) + (y - 80.0) * (y - 80)) * 1.4 - t * 14)); break;
    case 3: p = old_sin(x * .8 + t * 19) + old_sin(y * 1.5 + x * .5 - t * 11); break;
    case 4: p = old_sin(x * 2 + t * 12) * old_sin(y * 2.6 - t * 14) + old_sin((x + y) * 1.7); break;
    case 5: p = old_sqrt(x * x + y * y) * .02 + t * .06; break;
    default: break;
    }
    *out = p;
    return NT_RESULT_OK;
}

static NtResult env_color(void *user, const NtBackdropView *view, double p, NtRgba *out)
{
    Environment *e = user;
    if (!e->style) { *out = rgba(e->background); return NT_RESULT_OK; }
    if (!e->palette_ready || e->palette_time != view->time) {
        const double t = view->time / 1e6;
        for (int i = 0; i < 256; i++) {
            const uint32_t c = old_oklch((int32_t)((.32 + .13 * old_sin(i * 360.0 / 256)) * 1e6), 50000,
                                         (int32_t)((220 + i * 1.1 + t * 4) * 1000));
            e->palette[i] = old_mix(e->background, c, .42);
        }
        e->palette_time = view->time;
        e->palette_ready = true;
    }
    int ix = (int)(p * 63 + 128);
    ix = ((ix % 256) + 256) % 256;
    *out = rgba(e->palette[ix]);
    return NT_RESULT_OK;
}

/* sampling.c's contrast rule: floating luminance, a dot above mean + 1
 * when the absolute deviation exceeds 12. */
static NtResult engine_contrast(void *user, const NtRgba pixels[8], unsigned *dots)
{
    (void)user;
    double lum[8], mean = 0, variance = 0;
    unsigned mask = 0;
    for (int i = 0; i < 8; i++) {
        lum[i] = pixels[i].red * .3 + pixels[i].green * .59 + pixels[i].blue * .11;
        mean += lum[i] / 8;
    }
    for (int i = 0; i < 8; i++) {
        variance += fabs(lum[i] - mean);
        if (lum[i] > mean + 1) mask |= 1u << i;
    }
    *dots = variance > 12 && mask && mask != 255 ? mask : 0;
    return NT_RESULT_OK;
}

/* ---- Default starfield (render.c stars): source/old_stars.c ------------------ */

/* render.c nrProjection: table-sine basis, vertical focal across the scene
 * viewport's sample grid, truncated to integer samples by nrPixel. */
static NtResult star_project(void *user, const NtBackdropView *view, const NtCameraPose *camera, NtVec3 world,
                             bool *visible, double *x, double *y, double *depth)
{
    const OldStars *s = user;
    NtVec3 r, u, f;
    nt_camera_pose_basis(camera, &old_table_math, &r, &u, &f);
    const NtVec3 d = {world.x - camera->position.x, world.y - camera->position.y, world.z - camera->position.z};
    const double z = d.x * f.x + d.y * f.y + d.z * f.z;
    *visible = false;
    if (z < view->near_depth || z > view->far_depth) return NT_RESULT_OK;
    const double focal = s->viewport_rows * 2 * old_cos(s->fov * .5) / old_sin(s->fov * .5), g = focal / z;
    const double px = s->viewport_columns + (d.x * r.x + d.y * r.y + d.z * r.z) * g;
    const double py = s->viewport_rows * 2 - (d.x * u.x + d.y * u.y + d.z * u.z) * g;
    if (!(fabs(px) < 1e9 && fabs(py) < 1e9)) return NT_RESULT_OK;
    *x = (double)(int)px;
    *y = (double)(int)py;
    *depth = z;
    *visible = true;
    return NT_RESULT_OK;
}

/* ---- The original WorldStarfield (sky_source.c) ----------------------------- */

typedef struct SourceSky {
    uint32_t seed;
    double radius, exposure, trail_ms;
    uint32_t wheel[360];
} SourceSky;

static double source_unit(uint32_t seed, uint32_t index) { return old_hash(seed ^ ((index + 1) * 0x9e3779b1u)) / 4294967296.0; }

static NtResult sky_star(void *user, const NtBackdropView *view, int32_t x, int32_t y, int32_t z, uint32_t i, NtStar *out)
{
    (void)view;
    const SourceSky *a = user;
    const uint32_t seed = old_hash(a->seed ^ (uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u ^ (uint32_t)z * 83492791u);
    const double random = source_unit(seed, i * 5 + 3);
    *out = (NtStar){.position = {(x + source_unit(seed, i * 5)) * 80, (y + source_unit(seed, i * 5 + 1)) * 80,
                                 -(z + source_unit(seed, i * 5 + 2)) * 80},
                    .luminance = .35 + ((random * random) * (random * random)) * 24,
                    .hue = source_unit(seed, i * 5 + 4) * 360, .seed = seed};
    return NT_RESULT_OK;
}

static NtResult sky_look(void *user, const NtBackdropView *view, const NtStar *star, double distance_ignored,
                         double depth, NtStarLook *out)
{
    (void)distance_ignored; (void)depth;
    const SourceSky *a = user;
    const NtVec3 c = view->camera.position;
    const double d = hypot(hypot(star->position.x - c.x, star->position.y - c.y), star->position.z - c.z);
    *out = (NtStarLook){0};
    if (d >= a->radius) return NT_RESULT_OK;
    const double u = old_clamp((a->radius - d) / (a->radius * .28), 0, 1);
    const double alpha = (1 - exp(-star->luminance * a->exposure / (16 + d * d))) * (u * u * (3 - 2 * u));
    if (alpha < .008) return NT_RESULT_OK;
    out->color = rgba(a->wheel[(int)old_floor(star->hue + .5) % 360]);
    out->marks[out->mark_count++] = (NtStarMark){.alpha = alpha, .scalar = d < 18 ? 0x22c6 : d < 55 ? 0x2219 : 0xb7};
    out->trail_alpha = a->trail_ms > 0 ? alpha * .5 : 0;
    return NT_RESULT_OK;
}


/* ---- Kinetic window-application backgrounds (window_application.c) -------- */

static const char *const app_styles[] = {"linear", "double-axis", "wave", "plasma", "caustics", "vortex", "contours",
                                         "aurora", "woven", "moire", "tunnel", "diamond", "bilinear", "checker", "warp"};

static double source_sine(double radians)
{
    const double tau = 2 * PI;
    radians -= tau * old_floor(radians / tau + .5);
    if (radians > PI / 2) radians = PI - radians;
    else if (radians < -PI / 2) radians = -PI - radians;
    double square = radians * radians, term = radians, sum = radians;
    for (int i = 1; i <= 12; i++) { term *= -square / ((2 * i) * (2 * i + 1)); sum += term; }
    return sum;
}
static double source_cosine(double radians)
{
    const double tau = 2 * PI;
    radians -= tau * old_floor(radians / tau + .5);
    double sign = 1;
    if (radians > PI / 2) { radians = PI - radians; sign = -1; }
    else if (radians < -PI / 2) { radians = -PI - radians; sign = -1; }
    double square = radians * radians, term = 1, sum = 1;
    for (int i = 1; i <= 12; i++) { term *= -square / ((2 * i - 1) * (2 * i)); sum += term; }
    return sign * sum;
}
static double atan_small(double x)
{
    double y = x / (1 + old_sqrt(1 + x * x)), q = y * y, t = y, sum = y;
    for (int k = 3; k <= 81; k += 2) { t *= -q; sum += t / k; }
    return 2 * sum;
}
static double app_angle(double y, double x)
{
    if (!x && !y) return 0;
    double ax = fabs(x), ay = fabs(y), a = ax >= ay ? atan_small(ay / ax) : PI / 2 - atan_small(ax / ay);
    if (x < 0) a = PI - a;
    return y < 0 ? -a : a;
}
static double logarithm(double x)
{
    int e = 0;
    while (x < .75) { x *= 2; e--; }
    while (x > 1.5) { x *= .5; e++; }
    double y = (x - 1) / (x + 1), q = y * y, t = y, sum = y;
    for (int k = 3; k < 65; k += 2) { t *= q; sum += t / k; }
    return 2 * sum + e * .693147180559945309417;
}
static double fract(double x) { return x - old_floor(x); }
static uint32_t source_hash(uint32_t x)
{
    x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b; x ^= x >> 16;
    return x;
}
static double random_at(uint32_t seed, uint32_t index) { return source_hash(seed ^ ((index + 1) * 0x9e3779b9u)) / 4294967296.0; }

typedef struct Application {
    int style;
    bool observatory;           /* Observatory scene: library sine, 0.65 twinkle, its own warp. */
    NtCellSize size;
    NrWindowPaletteSourceConfig config;
    NrWindowPaletteSourcePrepared palette;
    double gradient_screens, gradient_angle, gradient_speed, pivot_x, pivot_y, axis_pitch, rotation_speed,
           second_axis_speed, star_density, star_speed, trail_ms;
    uint32_t glyphs[12];
    unsigned glyph_count, star_count;
    NtCameraPose camera;
    double near_depth, far_depth, fov;
} Application;

/* The application clock: whole milliseconds since it started. */
static double app_seconds(NtTimeUs now) { return (double)(now / 1000) / 1000.0; }

static double library_sin(double radians) { return sin(radians); }
static double library_cos(double radians) { return cos(radians); }

static NtResult app_scalar(void *user, const NtBackdropView *view, NtBackdropSample at, double *out)
{
    const Application *o = user;
    double (*const source_sin)(double) = o->observatory ? library_sin : source_sine;
    double (*const source_cos)(double) = o->observatory ? library_cos : source_cosine;
    const double nx = (at.x + at.width / 2) / view->size.columns, ny = (at.y + at.height / 2) / view->size.rows;
    const double dt = app_seconds(view->time), t = dt * 1000 / 1000;
    const double a = (o->gradient_angle + dt * o->rotation_speed) * PI / 180, b = (o->axis_pitch + dt * o->second_axis_speed) * PI / 180;
    const double x = nx - o->pivot_x, y = ny - o->pivot_y, xr = x * source_cos(a) - y * source_sin(a),
                 yr = x * source_sin(a) + y * source_cos(a), z = yr * source_sin(b), v = yr * source_cos(b),
                 r = old_sqrt(xr * xr + v * v), ang = app_angle(v, xr);
    double p = xr;
    switch (o->style) {
    case 0: p = nx * source_cos(o->gradient_angle * PI / 180) + ny * source_sin(o->gradient_angle * PI / 180); break;
    case 1: p = xr + z * .6; break;
    case 2: p = xr + source_sin(v * 8 + t * .5) * .16; break;
    case 3: p = (source_sin(xr * 6 + t * .4) + source_sin(v * 8 - t * .6) + source_sin((xr + v) * 5 + t * .3) + source_sin(r * 9 - t * .4)) * .18; break;
    case 4: p = fabs(source_sin(xr * 8 + t * .23) + source_sin(v * 10 - t * .36)) * .22 + source_sin((xr + v) * 12 + t * .5) * .1; break;
    case 5: p = r * .6 + source_sin(ang * 3 + r * 14 - t * .9) * .22; break;
    case 6: p = source_sin(xr * 3 + t * .17) * .3 + source_sin(v * 4 - t * .21) * .3; break;
    case 7: p = v + .2 * source_sin(xr * 6 + t * .3) + .08 * source_sin(xr * 17 - t * .6); break;
    case 8: p = source_sin(xr * 18 + t * .4) * source_cos(v * 15 - t * .3) * .3; break;
    case 9: p = (source_sin(xr * 25 + t * .2) + source_sin((xr * source_cos(b) - v * source_sin(b)) * 26 - t * .15)) * .17; break;
    case 10: p = -logarithm(r > .025 ? r : .025) * .3 + ang * .06; break;
    case 11: p = fabs(xr) + fabs(v); break;
    case 12: p = xr * v * 2 + xr * .4 + v * .6; break;
    case 13: p = source_sin(xr * 12) * source_sin(v * 12); break;
    case 14: p = r * .5 + source_sin(ang * 3 + t * .12) * .07; break;
    }
    *out = (p + dt * o->gradient_speed) / o->gradient_screens;
    return NT_RESULT_OK;
}

static NtResult app_color(void *user, const NtBackdropView *view, double scalar, NtRgba *out)
{
    (void)view;
    uint32_t rgb;
    if (nrWindowPaletteSourceColorAt(&((const Application *)user)->palette, scalar, &rgb)) return NT_RESULT_INVALID_ARGUMENT;
    *out = rgba(rgb);
    return NT_RESULT_OK;
}

static NtResult app_threshold(void *user, int32_t x, int32_t y, unsigned dot, double *out)
{
    (void)user;
    *out = (source_hash((uint32_t)x * 33 + (uint32_t)y * 977 + dot * 71) % 997) / 997.0;
    return NT_RESULT_OK;
}

static NtResult app_twinkle(void *user, const NtBackdropView *view, int32_t x, int32_t y, bool *visible,
                            uint32_t *scalar, NtRgba *color, double *alpha)
{
    const Application *a = user;
    const uint32_t n = source_hash(41041u ^ (uint32_t)x * 1973u ^ (uint32_t)y * 9277u);
    *visible = n / 4294967296.0 <= a->star_density;
    if (!*visible) return NT_RESULT_OK;
    const double ms = app_seconds(view->time) * 1000;
    const uint32_t period = 2600 + n % 5800;
    const double phase = fract((ms + n % period) / period);
    double s = a->observatory ? sin(phase * PI) : source_sine(phase * PI);
    if (s < 0) s = 0;
    double v = s * s;
    v *= v;
    v *= v;
    *alpha = v * (a->observatory ? .65 : .7);
    uint32_t ink;
    nrWindowPaletteSourceInk(&a->palette, n % 360, &ink);
    *color = rgba(ink);
    *scalar = a->glyphs[n % a->glyph_count];
    return NT_RESULT_OK;
}

static double wrap_box(double value) { return fract(value / 100 + .5) * 100 - 50; }

static NtResult warp_star(void *user, const NtBackdropView *view, int32_t cx, int32_t cy, int32_t cz, uint32_t i, NtStar *out)
{
    (void)cx; (void)cy; (void)cz;
    const Application *a = user;
    const double ms = app_seconds(view->time) * 1000, before = ms > a->trail_ms ? ms - a->trail_ms : 0;
    const double travel[3] = {0, 0, ms * a->star_speed / 1000}, previous[3] = {0, 0, before * a->star_speed / 1000};
    const NtVec3 c = view->camera.position;
    const double camera[3] = {c.x, c.y, -c.z};
    double world[3];
    for (int k = 0; k < 3; k++) world[k] = camera[k] + wrap_box((random_at(7331, i * 3 + k) - .5) * 100 - travel[k] - camera[k]);
    *out = (NtStar){.position = {world[0], world[1], -world[2]},
                    .previous = {world[0] + travel[0] - previous[0], world[1] + travel[1] - previous[1],
                                 -(world[2] + travel[2] - previous[2])},
                    .has_previous = a->trail_ms > 0, .hue = 170 + random_at(2941, i) * 160, .seed = i};
    return NT_RESULT_OK;
}

static NtResult warp_look(void *user, const NtBackdropView *view, const NtStar *star, double distance, double z, NtStarLook *out)
{
    (void)view; (void)distance;
    const Application *a = user;
    uint32_t ink;
    nrWindowPaletteSourceInk(&a->palette, star->hue, &ink);
    const double alpha = old_clamp(1 - z / 70, .18, 1);
    *out = (NtStarLook){.color = rgba(ink), .mark_count = 1, .trail_alpha = alpha};
    out->marks[0] = (NtStarMark){.alpha = alpha, .scalar = z < 8 ? '*' : z < 20 ? 0x2219 : 0xb7};
    return NT_RESULT_OK;
}

/* nrWindowSourceProject with the original camera: horizontal focal, y halved. */
static NtResult warp_project(void *user, const NtBackdropView *view, const NtCameraPose *camera, NtVec3 world,
                             bool *visible, double *x, double *y, double *depth)
{
    (void)user;
    NtVec3 r, u, f;
    nt_camera_pose_basis(camera, NULL, &r, &u, &f);
    const NtVec3 d = {world.x - camera->position.x, world.y - camera->position.y, world.z - camera->position.z};
    const double z = d.x * f.x + d.y * f.y + d.z * f.z;
    *visible = false;
    if (z < view->near_depth || z > view->far_depth) return NT_RESULT_OK;
    const double focal = view->size.columns / (2 * tan(view->fov_degrees * PI / 180 / 2));
    *x = view->size.columns / 2.0 + (d.x * r.x + d.y * r.y + d.z * r.z) * focal / z;
    *y = view->size.rows / 2.0 - (d.x * u.x + d.y * u.y + d.z * u.z) * focal / (z * 2);
    *depth = z;
    *visible = true;
    return NT_RESULT_OK;
}

/* ---- The Observatory warp (observatory_source_background.c) ----------------- */

static NtResult observatory_star(void *user, const NtBackdropView *view, int32_t cx, int32_t cy, int32_t cz, uint32_t i,
                                 NtStar *out)
{
    (void)cx; (void)cy; (void)cz;
    const Application *a = user;
    const double ms = app_seconds(view->time) * 1000, travel = a->star_speed * ms / 1000;
    const double velocity[3] = {0, 0, 1}, exposure = a->star_speed * a->trail_ms / 1000;
    const NtVec3 c = view->camera.position;
    const double position[3] = {c.x, c.y, -c.z};
    double point[3];
    for (int k = 0; k < 3; k++)
        point[k] = fract(((random_at(7331, i * 3 + k) - .5) * 80 - velocity[k] * travel - position[k]) / 80 + .5) * 80 - 40;
    *out = (NtStar){.position = {point[0], point[1], point[2]},
                    .previous = {point[0] + velocity[0] * exposure, point[1] + velocity[1] * exposure,
                                 point[2] + velocity[2] * exposure},
                    .has_previous = a->trail_ms > 0, .hue = 190 + random_at(2941, i) * 130, .seed = i};
    return NT_RESULT_OK;
}

/* A trail when its far end projects; otherwise one braille dot. */
static NtResult observatory_look(void *user, const NtBackdropView *view, const NtStar *star, double distance, double z,
                                 NtStarLook *out)
{
    (void)view; (void)distance;
    uint32_t ink;
    nrWindowPaletteSourceInk(&((const Application *)user)->palette, star->hue, &ink);
    const double alpha = old_clamp(1 - z / 55, .15, 1);
    *out = (NtStarLook){.color = rgba(ink), .mark_count = 1, .trail_alpha = alpha};
    out->marks[0] = (NtStarMark){.alpha = alpha, .dot = true, .when = NT_STAR_MARK_WITHOUT_TRAIL};
    return NT_RESULT_OK;
}

/* Observatory projectPoint: source +Z, the camera at the origin, sequential
 * rotations by -yaw, -pitch and -roll, depth 0.2 to 150. */
static NtResult observatory_project(void *user, const NtBackdropView *view, const NtCameraPose *camera, NtVec3 point,
                                    bool *visible, double *outX, double *outY, double *depth)
{
    (void)user;
    double x = point.x, y = point.y, z = point.z;
    const double yaw = -camera->yaw * PI / 180, pitch = -camera->pitch * PI / 180, roll = -camera->roll * PI / 180;
    double nx = x * cos(yaw) + z * sin(yaw), nz = -x * sin(yaw) + z * cos(yaw);
    x = nx; z = nz;
    double ny = y * cos(pitch) - z * sin(pitch);
    nz = y * sin(pitch) + z * cos(pitch);
    y = ny; z = nz;
    nx = x * cos(roll) - y * sin(roll);
    ny = x * sin(roll) + y * cos(roll);
    x = nx; y = ny;
    *visible = false;
    if (!isfinite(x + y + z) || z < .2 || z > 150) return NT_RESULT_OK;
    const double f = view->size.columns / (2 * tan(view->fov_degrees * PI / 360));
    *outX = view->size.columns / 2.0 + x * f / z;
    *outY = view->size.rows / 2.0 - y * f / z / 2;
    *depth = z;
    *visible = true;
    return NT_RESULT_OK;
}

/* ---- Scenes ------------------------------------------------------------------ */

struct Sky {
    Environment environment;
    OldStars stars;
    SourceSky source;
    Application application;
    NtBackdropLayer layers[4];
    size_t count;
};

static NtBackdropLayer field_layer(Environment *e, NtSamplingMode sampling)
{
    NtBackdropLayer l = {0};
    l.kind = NT_BACKDROP_LAYER_FIELD;
    l.field = (NtBackdropField){.scalar = env_scalar, .color = env_color, .contrast = engine_contrast, .user = e,
                                .grid = NT_BACKDROP_SAMPLES, .sampling = sampling, .average = NT_AVERAGE_SRGB};
    return l;
}

int camera_sky_scene(const SkyOptions *o, NtBackdropView *view, Sky **out)
{
    Sky *sky = calloc(1, sizeof(*sky));
    if (!sky) return 0;
    *view = (NtBackdropView){0};
    view->size = o->size;
    view->time = o->time_us;
    view->background = rgba(o->background);
    view->camera = o->camera;
    view->fov_degrees = o->fov;
    view->near_depth = o->near_depth;
    view->far_depth = o->far_depth;
    if (o->kind == SKY_APPLICATION) {
        Application *a = &sky->application;
        nrWindowPaletteSourceDefaults(&a->config);
        a->config.backgroundRgb = o->background;
        if (nrWindowPaletteSourcePrepare(&a->config, &a->palette)) { free(sky); return 0; }
        static const uint32_t glyphs[] = {46, 0xb7, 0x2219, 0x22c5, 0x2801, 0x2802, 0x2804, 0x2840, 0x2808, 0x2810, 0x2820, 0x2880};
        a->style = o->app_style;
        a->observatory = o->observatory;
        a->gradient_screens = .75; a->gradient_angle = -18; a->gradient_speed = .06; a->pivot_x = a->pivot_y = .5;
        a->axis_pitch = 20; a->rotation_speed = 4; a->second_axis_speed = 2; a->star_density = .035;
        a->star_count = 420; a->star_speed = 5; a->trail_ms = 65;
        memcpy(a->glyphs, glyphs, sizeof(glyphs));
        a->glyph_count = 12;
        static const NtBackdropGrid grids[] = {NT_BACKDROP_HALF, NT_BACKDROP_VERTICAL, NT_BACKDROP_DITHER, NT_BACKDROP_CELL};
        NtBackdropLayer l = {0};
        l.kind = NT_BACKDROP_LAYER_FIELD;
        l.field = (NtBackdropField){.scalar = app_scalar, .color = app_color, .threshold = app_threshold, .user = a,
                                    .grid = grids[o->app_sampling], .background = rgba(o->background)};
        sky->layers[sky->count++] = l;
        if (a->style != 14) {
            l = (NtBackdropLayer){0};
            l.kind = NT_BACKDROP_LAYER_CELLS;
            l.cells = (NtBackdropCells){.cell = app_twinkle, .user = a, .paint = {.rounding = NT_MIX_ROUND_WEIGHTED, .flatten = NT_FLATTEN_HALF_BLOCKS}};
        } else {
            l = (NtBackdropLayer){0};
            l.kind = NT_BACKDROP_LAYER_STARS;
            l.stars = a->observatory ?
                (NtStarfield){.source = NT_STARS_LIST, .count = a->star_count, .star = observatory_star,
                              .look = observatory_look, .project = observatory_project, .user = a,
                              .paint = {.rounding = NT_MIX_ROUND_WEIGHTED, .flatten = NT_FLATTEN_HALF_BLOCKS}} :
                (NtStarfield){.source = NT_STARS_LIST, .count = a->star_count, .star = warp_star, .look = warp_look,
                              .project = warp_project, .user = a, .paint = {.rounding = NT_MIX_ROUND_WEIGHTED, .flatten = NT_FLATTEN_HALF_BLOCKS}};
        }
        sky->layers[sky->count++] = l;
        *out = sky;
        return 1;
    }
    sky->environment = (Environment){o->style, o->background, 0, false, {0}};
    sky->layers[sky->count++] = field_layer(&sky->environment, o->sampling);
    if (o->kind == SKY_ENVIRONMENT && o->stars) {
        sky->stars = (OldStars){o->seed, o->star_far, o->fov, (int)o->viewport.columns, (int)o->viewport.rows};
        NtBackdropLayer l = {0};
        l.kind = NT_BACKDROP_LAYER_STARS;
        l.stars = (NtStarfield){.source = NT_STARS_LATTICE, .cell_size = 50, .radius = o->star_far,
                                .per_cell = 1 + o->stars / 125, .max_extent = 8, .cull = NT_STARS_CUBE,
                                .output = NT_STARS_DOTS, .star = old_star_cell, .look = old_star_look,
                                .project = star_project, .user = &sky->stars,
                                /* render.c's star owner: braille detail at priority 2. */
                                .tag = {.owner = 0x10000000u, .role = NT_LAYER_DETAIL, .priority = 2, .sampling = NT_SAMPLE_BRAILLE}};
        /* The original fragment store: six layers, three kept, depth in
         * 1/1024 units, duplicates within two units merged. */
        view->raster = (NtLayerRasterOptions){.layers = 6, .kept_layers = 3, .depth_scale = 1024, .merge_depth = 2};
        sky->layers[sky->count++] = l;
    }
    if (o->kind == SKY_SOURCE) {
        SourceSky *a = &sky->source;
        *a = (SourceSky){o->seed, o->sky_radius, o->sky_exposure, o->trail_ms, {0}};
        for (int h = 0; h < 360; h++) nrWindowPaletteSourceTextInk(o->text_lightness, o->text_chroma, h, &a->wheel[h]);
        view->previous = o->previous;
        view->has_previous = o->trail_ms > 0;
        NtBackdropLayer l = {0};
        l.kind = NT_BACKDROP_LAYER_STARS;
        l.stars = (NtStarfield){.source = NT_STARS_LATTICE, .cell_size = 80, .radius = o->sky_radius,
                                .per_cell = o->sky_density, .cull = NT_STARS_SPHERE, .mirror_z = true,
                                .output = NT_STARS_GLYPHS, .trail_limit = 30, .star = sky_star, .look = sky_look,
                                .user = a, .paint = {.rounding = NT_MIX_ROUND_WEIGHTED, .flatten = NT_FLATTEN_HALF_BLOCKS}};
        sky->layers[sky->count++] = l;
    }
    *out = sky;
    return 1;
}

const NtBackdropLayer *camera_sky_layers(const Sky *sky, size_t *count)
{
    *count = sky->count;
    return sky->layers;
}

int camera_sky_render(Sky *sky, const NtBackdropView *view, NtFrame *frame)
{
    return nt_backdrop_render(sky->layers, sky->count, view, frame) == NT_RESULT_OK;
}

void camera_sky_free(Sky *sky) { free(sky); }

int camera_sky_app_style(const char *name)
{
    for (int i = 0; i < 15; ++i) if (!strcmp(name, app_styles[i])) return i;
    return -1;
}

int camera_sky_style(const char *name)
{
    for (int i = 0; i < 6; ++i) if (!strcmp(name, env_styles[i])) return i;
    return -1;
}
