/* The six sky fields and the study and source starfields as backdrop
 * layers. Every operation rounds separately; sines are nt_table_sin, roots
 * nt_newton_sqrt, the source star's length and exposure nt_hypot and nt_exp,
 * colors the fixed OKLCH conversions of <nocturne/color.h> and
 * nt_text_transition_wheel, so frames are the same on every platform. */
#include <nocturne/sky.h>

#include <nocturne/color.h>
#include <nocturne/numeric.h>
#include <nocturne/text_transition.h>
#include <nocturne/weather.h>

#include <math.h>
#include <string.h>

#include "allocator.h"
#include "sky_internal.h"

#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

static const NtSkyInfo fields[] = {
    {"solid", "The background, flat."},
    {"linear", "A slow sweep of the palette across the screen."},
    {"plasma", "Four drifting sines and rings interfering as plasma."},
    {"wave", "Two crossing waves rolling in opposite directions."},
    {"caustic", "Folded bright bands like light through water."},
    {"contours", "Rings around the top-left corner drifting outward."},
};
enum { FIELD_COUNT = sizeof fields / sizeof *fields };

struct NtSky {
    NtAllocator allocator;
    size_t bytes;
    int style;
    NtSkyOptions o;                 /* Stock values resolved. */
    uint32_t background;
    NtRgba wheel[360];              /* Source stars: the ink wheel. */
    NtTimeUs palette_time;
    bool palette_ready;
    uint32_t palette[256];
};

static NtRgba rgb(uint32_t v) { return (NtRgba){(uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v, 255}; }
static double clamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
static bool within(double v, double lo, double hi) { return isfinite(v) && v >= lo && v <= hi; }

static double floor_of(double x)
{
    const int64_t i = (int64_t)x;
    return (double)i - (x < (double)i);
}

/* Per channel a + (b - a) * t, t clamped to [0, 1], rounded half up. */
static uint32_t mix(uint32_t a, uint32_t b, double t)
{
    t = clamp(t, 0, 1);
    uint32_t o = 0;
    for (int k = 0; k < 3; k++) {
        const int shift = k * 8;
        const double x = (a >> shift) & 255, y = (b >> shift) & 255;
        o |= (uint32_t)(x + (y - x) * t + .5) << shift;
    }
    return o;
}

/* OKLCH in millionths of lightness and chroma and thousandths of a degree
 * (table sine), chroma reduced into sRGB by 16 bisection steps and quantized
 * in linear light. */
static uint32_t oklch(int32_t l, int32_t c, int32_t h)
{
    if (l < 0 || l > 1000000 || c < 0 || c > 500000 || h < -36000000 || h > 36000000) return 0xffffffffu;
    if (!l) return 0;
    if (l == 1000000) return 0xffffffu;
    NtRgba out = {0, 0, 0, 255};
    const NtColor in = {.space = NT_COLOR_OKLAB, .channel = {l / 1e6, c / 1e6 * nt_table_cos(h / 1000.0), c / 1e6 * nt_table_sin(h / 1000.0), 0},
                        .alpha = 1};
    if (nt_color_to_rgba_with(in, (NtRgbaConversion){.gamut = NT_GAMUT_REDUCE_CHROMA, .rounding = NT_QUANTIZE_LINEAR, .chroma_steps = 16}, &out))
        return 0;
    return (uint32_t)out.red << 16 | (uint32_t)out.green << 8 | out.blue;
}

static double ease(double p) { p = clamp(p, 0, 1); return p * p * (3 - 2 * p); }

static double lattice_random(uint32_t s, uint32_t i, uint32_t p)
{
    return (nt_hash32(s ^ (i * 0x9e3779b9u) ^ (p * 0x85ebca6bu)) >> 8) / 16777216.0;
}

static double source_unit(uint32_t seed, uint32_t index) { return nt_hash32(seed ^ ((index + 1) * 0x9e3779b1u)) / 4294967296.0; }

/* ---- enumeration and creation ---- */

size_t nt_sky_count(void) { return FIELD_COUNT; }

NtResult nt_sky_info(size_t index, NtSkyInfo *out)
{
    if (!out || index >= FIELD_COUNT) return NT_RESULT_INVALID_ARGUMENT;
    *out = fields[index];
    return NT_RESULT_OK;
}

NtResult nt_sky_find(const char *name, size_t *index)
{
    if (!name || !index) return NT_RESULT_INVALID_ARGUMENT;
    for (size_t i = 0; i < FIELD_COUNT; i++)
        if (!strcmp(fields[i].name, name)) { *index = i; return NT_RESULT_OK; }
    return NT_RESULT_INVALID_ARGUMENT;
}

size_t nt_sky_size_(void) { return sizeof(NtSky); }

NtResult nt_sky_init_(void *memory, const char *name, const NtSkyOptions *given)
{
    size_t index;
    if (!memory) return NT_RESULT_INVALID_ARGUMENT;
    NtResult r = nt_sky_find(name, &index);
    if (r) return r;
    static const NtSkyOptions zero = {0};
    NtSkyOptions o = given ? *given : zero;
    const uint32_t set = o.set;
    if ((set & ~0x7ffu) || (unsigned)o.stars > NT_SKY_SOURCE_STARS || (unsigned)o.sampling > NT_SAMPLE_HYBRID)
        return NT_RESULT_INVALID_ARGUMENT;
    if (!(set & NT_SKY_SET_BACKGROUND)) o.background = rgb(0x111018);
    if (!(set & NT_SKY_SET_SAMPLING)) o.sampling = NT_SAMPLE_HYBRID;
    if (!(set & NT_SKY_SET_SEED)) o.seed = 2030;
    if (!(set & NT_SKY_SET_STAR_COUNT)) o.star_count = 150;
    if (!(set & NT_SKY_SET_STAR_FAR)) o.star_far = 150;
    if (!(set & NT_SKY_SET_DENSITY)) o.density = 9;
    if (!(set & NT_SKY_SET_RADIUS)) o.radius = 280;
    if (!(set & NT_SKY_SET_EXPOSURE)) o.exposure = 6500;
    if (!(set & NT_SKY_SET_TRAIL)) o.trail_ms = 100;
    if (!(set & NT_SKY_SET_TEXT_LIGHTNESS)) o.text_lightness = .83;
    if (!(set & NT_SKY_SET_TEXT_CHROMA)) o.text_chroma = .1;
    if (o.star_count > 1000000 || !within(o.star_far, 1, 100000) || o.density < 1 || o.density > 1024 ||
        !within(o.radius, 1, 100000) || !within(o.exposure, 0, 1e9) || !within(o.trail_ms, 0, 10000) ||
        !within(o.text_lightness, 0, 1) || !within(o.text_chroma, 0, .4) || o.viewport.columns > (1u << 20) ||
        o.viewport.rows > (1u << 20))
        return NT_RESULT_OUT_OF_RANGE;
    NtSky *sky = memory;
    memset(sky, 0, sizeof *sky);
    sky->style = (int)index;
    sky->o = o;
    sky->background = (uint32_t)o.background.red << 16 | (uint32_t)o.background.green << 8 | o.background.blue;
    if (o.stars == NT_SKY_SOURCE_STARS)
        for (int h = 0; h < 360 && !r; h++) r = nt_text_transition_wheel(o.text_lightness, o.text_chroma, h, &sky->wheel[h]);
    return r;
}

NtResult nt_sky_create(const NtAllocator *allocator, const char *name, const NtSkyOptions *options, NtSky **out)
{
    NtAllocator a;
    if (!out || !nt_allocator_get(allocator, &a)) return NT_RESULT_INVALID_ARGUMENT;
    *out = NULL;
    NtSky *sky = nt_allocate(&a, sizeof *sky, 8);
    if (!sky) return NT_RESULT_ALLOCATION_FAILED;
    const NtResult r = nt_sky_init_(sky, name, options);
    if (r) { nt_release(&a, sky, sizeof *sky, 8); return r; }
    sky->allocator = a;
    sky->bytes = sizeof *sky;
    *out = sky;
    return NT_RESULT_OK;
}

void nt_sky_destroy(NtSky *sky)
{
    if (!sky || !sky->bytes) return;
    const NtAllocator a = sky->allocator;
    nt_release(&a, sky, sky->bytes, 8);
}

NtResult nt_sky_layers(NtSky *sky, NtBackdropLayer layers[NT_SKY_LAYERS], size_t *count)
{
    if (!sky || !layers || !count) return NT_RESULT_INVALID_ARGUMENT;
    memset(layers, 0, NT_SKY_LAYERS * sizeof *layers);
    layers[0].kind = NT_BACKDROP_LAYER_FIELD;
    layers[0].field = (NtBackdropField){.scalar = nt_sky_field_scalar, .color = nt_sky_field_color, .contrast = nt_sky_field_contrast,
                                        .user = sky, .grid = NT_BACKDROP_SAMPLES, .sampling = sky->o.sampling,
                                        .average = NT_AVERAGE_SRGB};
    *count = 1;
    if (sky->o.stars == NT_SKY_STUDY_STARS) {
        layers[1].kind = NT_BACKDROP_LAYER_STARS;
        layers[1].stars = (NtStarfield){.source = NT_STARS_LATTICE, .cell_size = 50, .radius = sky->o.star_far,
                                        .per_cell = 1 + sky->o.star_count / 125, .max_extent = 8, .cull = NT_STARS_CUBE,
                                        .output = NT_STARS_DOTS, .star = nt_sky_study_star, .look = nt_sky_study_look,
                                        .project = nt_sky_study_project, .user = sky,
                                        .tag = {.owner = 0x10000000u, .role = NT_LAYER_DETAIL, .priority = 2, .sampling = NT_SAMPLE_BRAILLE}};
        *count = 2;
    } else if (sky->o.stars == NT_SKY_SOURCE_STARS) {
        layers[1].kind = NT_BACKDROP_LAYER_STARS;
        layers[1].stars = (NtStarfield){.source = NT_STARS_LATTICE, .cell_size = 80, .radius = sky->o.radius,
                                        .per_cell = sky->o.density, .cull = NT_STARS_SPHERE, .mirror_z = true,
                                        .output = NT_STARS_GLYPHS, .trail_limit = 30, .star = nt_sky_source_star,
                                        .look = nt_sky_source_look, .user = sky,
                                        .paint = {.rounding = NT_MIX_ROUND_WEIGHTED, .flatten = NT_FLATTEN_HALF_BLOCKS}};
        *count = 2;
    }
    return NT_RESULT_OK;
}

/* ---- the field ---- */

NtResult nt_sky_field_scalar(void *user, const NtBackdropView *view, NtBackdropSample at, double *out)
{
    const NtSky *e = user;
    if (!e || !view || !out) return NT_RESULT_INVALID_ARGUMENT;
    const double x = at.x * 2, y = at.y * 4, t = view->time / 1e6;
    double p = 0;
    switch (e->style) {
    case 1: p = x * .004 + t * .055; break;
    case 2: p = .25 * (nt_table_sin(x * .9 + t * 24) + nt_table_sin(y * 1.7 - t * 18) + nt_table_sin((x + y) * .55 + t * 11) +
                       nt_table_sin(nt_newton_sqrt((x - 180.0) * (x - 180) + (y - 80.0) * (y - 80)) * 1.4 - t * 14)); break;
    case 3: p = nt_table_sin(x * .8 + t * 19) + nt_table_sin(y * 1.5 + x * .5 - t * 11); break;
    case 4: p = nt_table_sin(x * 2 + t * 12) * nt_table_sin(y * 2.6 - t * 14) + nt_table_sin((x + y) * 1.7); break;
    case 5: p = nt_newton_sqrt(x * x + y * y) * .02 + t * .06; break;
    default: break;
    }
    *out = p;
    return NT_RESULT_OK;
}

NtResult nt_sky_field_color(void *user, const NtBackdropView *view, double p, NtRgba *out)
{
    NtSky *e = user;
    if (!e || !view || !out) return NT_RESULT_INVALID_ARGUMENT;
    if (!e->style) { *out = rgb(e->background); return NT_RESULT_OK; }
    if (!e->palette_ready || e->palette_time != view->time) {
        const double t = view->time / 1e6;
        for (int i = 0; i < 256; i++) {
            const uint32_t c = oklch((int32_t)((.32 + .13 * nt_table_sin(i * 360.0 / 256)) * 1e6), 50000,
                                     (int32_t)((220 + i * 1.1 + t * 4) * 1000));
            e->palette[i] = mix(e->background, c, .42);
        }
        e->palette_time = view->time;
        e->palette_ready = true;
    }
    int ix = (int)(p * 63 + 128);
    ix = ((ix % 256) + 256) % 256;
    *out = rgb(e->palette[ix]);
    return NT_RESULT_OK;
}

NtResult nt_sky_field_contrast(void *user, const NtRgba pixels[8], unsigned *dots)
{
    (void)user;
    if (!pixels || !dots) return NT_RESULT_INVALID_ARGUMENT;
    double lum[8], mean = 0, deviation = 0;
    unsigned mask = 0;
    for (int i = 0; i < 8; i++) {
        lum[i] = pixels[i].red * .3 + pixels[i].green * .59 + pixels[i].blue * .11;
        mean += lum[i] / 8;
    }
    for (int i = 0; i < 8; i++) {
        deviation += fabs(lum[i] - mean);
        if (lum[i] > mean + 1) mask |= 1u << i;
    }
    *dots = deviation > 12 && mask && mask != 255 ? mask : 0;
    return NT_RESULT_OK;
}

/* ---- the study starfield ---- */

NtResult nt_sky_study_star(void *user, const NtBackdropView *view, int32_t x, int32_t y, int32_t z, uint32_t k, NtStar *out)
{
    (void)view;
    const NtSky *s = user;
    if (!s || !out) return NT_RESULT_INVALID_ARGUMENT;
    const double side = 50;
    const uint32_t seed = nt_hash32(s->o.seed ^ (uint32_t)x * 0x9e3779b9u ^ (uint32_t)y * 0x85ebca6bu ^ (uint32_t)z * 0xc2b2ae35u);
    *out = (NtStar){.position = {(x + lattice_random(seed, k, 1)) * side, (y + lattice_random(seed, k, 2)) * side,
                                 (z + lattice_random(seed, k, 3)) * side},
                    .luminance = lattice_random(seed, k, 5), .hue = lattice_random(seed, k, 6),
                    .phase = lattice_random(seed, k, 4), .seed = seed};
    return NT_RESULT_OK;
}

NtResult nt_sky_study_look(void *user, const NtBackdropView *view, const NtStar *star, double distance_ignored, double depth,
                           NtStarLook *out)
{
    (void)distance_ignored; (void)depth;
    const NtSky *s = user;
    if (!s || !view || !star || !out) return NT_RESULT_INVALID_ARGUMENT;
    const double far = s->o.star_far;
    const NtVec3 d = {star->position.x - view->camera.position.x, star->position.y - view->camera.position.y,
                      star->position.z - view->camera.position.z};
    const double distance = nt_newton_sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    *out = (NtStarLook){0};
    if (distance > far || distance < .4) return NT_RESULT_OK;
    double exposure = clamp(1 / (.65 + distance * distance / 1800), .12, 1);
    exposure *= ease((far - distance) / (far * .2)) * ease((distance - .4) / 1.5);
    const double twinkle = .83 + .17 * nt_table_sin(view->time / 1e6 * 40 + star->phase * 360);
    out->color = rgb(oklch((int32_t)((.73 + star->luminance * .16) * 1e6), 20000, (int32_t)((40 + star->hue * 270) * 1000)));
    out->marks[out->mark_count++] = (NtStarMark){.alpha = exposure * twinkle};
    if (exposure > .7) out->marks[out->mark_count++] = (NtStarMark){.dx = 1, .alpha = exposure * .2};
    return NT_RESULT_OK;
}

NtResult nt_sky_study_project(void *user, const NtBackdropView *view, const NtCameraPose *camera, NtVec3 world, bool *visible,
                              double *x, double *y, double *depth)
{
    const NtSky *s = user;
    if (!s || !view || !camera || !visible || !x || !y || !depth) return NT_RESULT_INVALID_ARGUMENT;
    const uint32_t columns = s->o.viewport.columns ? s->o.viewport.columns : view->size.columns;
    const uint32_t rows = s->o.viewport.rows ? s->o.viewport.rows : view->size.rows > 4 ? view->size.rows - 4 : 1;
    const NtWeatherView wv = {.size = {columns, view->size.rows}, .viewport_rows = (int32_t)rows,
                              .camera = {.pose = *camera, .fov_degrees = view->fov_degrees, .near_depth = view->near_depth,
                                         .far_depth = view->far_depth}};
    NtVec3 p;
    *visible = false;
    bool seen = false;
    const NtResult r = nt_weather_view_project(&wv, NT_WEATHER_TRIG_TABLE, world, &seen, &p);
    if (r || !seen || !(fabs(p.x) < 1e9 && fabs(p.y) < 1e9)) return r;
    *x = (double)(int)p.x;
    *y = (double)(int)p.y;
    *depth = p.z;
    *visible = true;
    return NT_RESULT_OK;
}

/* ---- the source starfield ---- */

NtResult nt_sky_source_star(void *user, const NtBackdropView *view, int32_t x, int32_t y, int32_t z, uint32_t i, NtStar *out)
{
    (void)view;
    const NtSky *a = user;
    if (!a || !out) return NT_RESULT_INVALID_ARGUMENT;
    const uint32_t seed = nt_hash32(a->o.seed ^ (uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u ^ (uint32_t)z * 83492791u);
    const double random = source_unit(seed, i * 5 + 3);
    *out = (NtStar){.position = {(x + source_unit(seed, i * 5)) * 80, (y + source_unit(seed, i * 5 + 1)) * 80,
                                 -(z + source_unit(seed, i * 5 + 2)) * 80},
                    .luminance = .35 + ((random * random) * (random * random)) * 24,
                    .hue = source_unit(seed, i * 5 + 4) * 360, .seed = seed};
    return NT_RESULT_OK;
}

NtResult nt_sky_source_look(void *user, const NtBackdropView *view, const NtStar *star, double distance_ignored, double depth,
                            NtStarLook *out)
{
    (void)distance_ignored; (void)depth;
    const NtSky *a = user;
    if (!a || !view || !star || !out) return NT_RESULT_INVALID_ARGUMENT;
    const NtVec3 c = view->camera.position;
    const double radius = a->o.radius;
    const double d = nt_hypot(nt_hypot(star->position.x - c.x, star->position.y - c.y), star->position.z - c.z);
    *out = (NtStarLook){0};
    if (d >= radius) return NT_RESULT_OK;
    const double u = clamp((radius - d) / (radius * .28), 0, 1);
    const double alpha = (1 - nt_exp(-star->luminance * a->o.exposure / (16 + d * d))) * (u * u * (3 - 2 * u));
    if (alpha < .008) return NT_RESULT_OK;
    out->color = a->wheel[(int)floor_of(star->hue + .5) % 360];
    out->marks[out->mark_count++] = (NtStarMark){.alpha = alpha, .scalar = d < 18 ? 0x22c6 : d < 55 ? 0x2219 : 0xb7};
    out->trail_alpha = a->o.trail_ms > 0 ? alpha * .5 : 0;
    return NT_RESULT_OK;
}
