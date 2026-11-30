/* The source-stage scene background,
 * kept in integer form: the pattern field with ripple impulses, the star
 * and nova lattice, and their stamps. This is art. The SDK backdrop takes
 * the field as a FIELD layer in the scene's pixel grid and the stars as a
 * PAINT layer over the resolved cells. */
#include "stage_scene.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WIDTH, HEIGHT, PATTERN, FOCUS_MODE, FOCUS_X, FOCUS_Y, PERIOD_MS, SATURATION, BRIGHTNESS, SPEED_FALLOFF,
       SATURATION_FALLOFF, BRIGHTNESS_FALLOFF, CELL_ASPECT, SCALE, ANGLE, PIVOT_X, PIVOT_Y, ROTATION_PERIOD_MS,
       ROTATION_MODE, SWING, PHASE, PIXEL_MODE, SEED, BASE_COLOR, INK_COLOR, PALETTE_COUNT, GRADIENT_WRAP,
       INTERPOLATION, COLOR_MODE, HUE_OFFSET, STARS, STAR_DENSITY, STAR_MIN_MS, STAR_RANGE_MS, STAR_DUTY, STAR_PEAK,
       STAR_GLYPH_COUNT, STAR_COLOR_COUNT, NOVA_CHANCE, NOVA_CYCLE_MS, NOVA_DURATION_MS, NOVA_GLYPH_COUNT,
       RIPPLE_SPEED, RIPPLE_WIDTH, RIPPLE_LIFE_MS, RIPPLE_OPACITY, RIPPLE_RINGS, MOTION, QUANTIZE, ORIGIN_X,
       ORIGIN_Y, WAVE_AMPLITUDE, STAR_ATTACK, REVERSE };

static const char *const names[STAGE_SCENE_VALUES] = {
    "width", "height", "pattern", "focusMode", "focusX", "focusY", "periodMs", "saturation", "brightness",
    "speedFalloff", "saturationFalloff", "brightnessFalloff", "cellAspect", "scale", "angle", "pivotX", "pivotY",
    "rotationPeriodMs", "rotationMode", "swing", "phase", "pixelMode", "seed", "baseColor", "inkColor",
    "paletteCount", "gradientWrap", "interpolation", "colorMode", "hueOffset", "stars", "starDensity", "starMinMs",
    "starRangeMs", "starDuty", "starPeak", "starGlyphCount", "starColorCount", "novaChance", "novaCycleMs",
    "novaDurationMs", "novaGlyphCount", "rippleSpeed", "rippleWidth", "rippleLifeMs", "rippleOpacity", "rippleRings",
    "motion", "quantize", "originX", "originY", "waveAmplitude", "starAttack", "reverse"};

static const int32_t defaults[STAGE_SCENE_VALUES] = {
    0, 0, 5, 0, 12800, 4096, 5000, 700, 260, 500, 760, 940, 2000, 6144, 0, 12800, 4096, 18000, 1, 65000, 0, 1, 7319,
    1118222, 14866889, 5, 0, 1, 0, 0, 1, 38, 4400, 8200, 540, 730, 12, 6, 30, 45000, 3600, 5, 2560, 384, 3200, 280, 2,
    1, 0, 0, 0, 640, 340, 0};

#define S(k) (scene->values[k])

static int32_t clamp_i(int32_t x, int32_t lo, int32_t hi) { return x < lo ? lo : x > hi ? hi : x; }
static int32_t smooth_i(int32_t p) { return (int32_t)((int64_t)p * p * (3000 - 2 * p) / 1000000); }
static uint32_t hash_i(uint32_t v) { v ^= v >> 16; v *= 0x7feb352du; v ^= v >> 15; v *= 0x846ca68bu; return v ^ (v >> 16); }
static int32_t red_i(uint32_t c) { return c >> 16 & 255; }
static int32_t green_i(uint32_t c) { return c >> 8 & 255; }
static int32_t blue_i(uint32_t c) { return c & 255; }
static uint32_t rgb_i(int r, int g, int b)
{
    return (uint32_t)clamp_i(r, 0, 255) << 16 | (uint32_t)clamp_i(g, 0, 255) << 8 | (uint32_t)clamp_i(b, 0, 255);
}
static uint32_t mix_i(uint32_t a, uint32_t b, int32_t p)
{
    p = clamp_i(p, 0, 1000);
    return rgb_i(red_i(a) + (red_i(b) - red_i(a)) * p / 1000, green_i(a) + (green_i(b) - green_i(a)) * p / 1000,
                 blue_i(a) + (blue_i(b) - blue_i(a)) * p / 1000);
}
static uint64_t sqrt_i(uint64_t n)
{
    uint64_t r = 0, b = UINT64_C(1) << 62;
    while (b > n) b >>= 2;
    while (b) { if (n >= r + b) { n -= r + b; r = (r >> 1) + b; } else r >>= 1; b >>= 2; }
    return r;
}
static int32_t abs_i(int32_t x) { return x < 0 ? -x : x; }
static uint64_t event_time(const int32_t *v) { return ((uint64_t)(uint32_t)v[1] << 32) | (uint32_t)v[0]; }
static uint32_t safe_glyph(uint32_t g)
{
    return (g >= 32 && g <= 126) || (g >= 0x2800 && g <= 0x28ff) || g == 0xb7 || g == 0x2022 || g == 0x2219 ||
           g == 0x22c5 || g == 0x22c6 || g == 0x207a || g == 0x2217 ? g : '?';
}
static uint32_t stage_glyph(uint32_t g)
{
    if ((g >= 0x2190 && g <= 0x22ff) || (g >= 0x2500 && g <= 0x25ff) || g == 0x2726 || g == 0x2727 || g == 0x203a ||
        g == 0x2039 || g == 0xd7 || g == 0xb0) return g;
    return safe_glyph(g);
}
static uint32_t cell_hash(int32_t seed, int32_t x, int32_t y)
{
    return hash_i((uint32_t)seed ^ (uint32_t)x * 0x9e3779b9u ^ (uint32_t)y * 0x85ebca6bu);
}
static int32_t floor_div(int32_t n, int32_t d) { const int32_t q = n / d; return n < 0 && n % d ? q - 1 : q; }
static uint64_t distance_i(int32_t x, int32_t y) { return sqrt_i((uint64_t)((int64_t)x * x) + (uint64_t)((int64_t)y * y)); }

static uint32_t palette_at(const StageScene *scene, int64_t phase)
{
    NtRgba c = {0};
    nt_pattern_material_palette(&scene->pattern, phase, &c);
    return (uint32_t)c.red << 16 | (uint32_t)c.green << 8 | c.blue;
}

static void active_impulses(StageScene *scene, uint64_t time_ms)
{
    if (scene->active_valid && scene->active_time == time_ms) return;
    uint32_t count = 0;
    for (uint32_t i = 0; i < scene->event_count; ++i) {
        const uint64_t at = event_time(&scene->events[i][4]);
        const uint64_t life = scene->events[i][3] ? (uint64_t)S(NOVA_DURATION_MS) : (uint64_t)S(RIPPLE_LIFE_MS);
        if (time_ms >= at && time_ms - at < life) memcpy(scene->active[count++], scene->events[i], sizeof(scene->events[i]));
    }
    if (S(STARS) && S(NOVA_CHANCE)) {
        const int32_t x0 = floor_div(S(ORIGIN_X), 32), x1 = floor_div(S(ORIGIN_X) + S(WIDTH) - 1, 32);
        const int32_t y0 = floor_div(S(ORIGIN_Y), 16), y1 = floor_div(S(ORIGIN_Y) + S(HEIGHT) - 1, 16);
        for (int32_t ty = y0; ty <= y1; ++ty)
            for (int32_t tx = x0; tx <= x1; ++tx) {
                const uint32_t h = cell_hash(S(SEED) ^ 14593, tx, ty), period = (uint32_t)S(NOVA_CYCLE_MS);
                const uint32_t offset = hash_i(h) % period;
                uint64_t cycle = time_ms / period;
                uint32_t within = (uint32_t)(time_ms % period) + offset;
                if (within >= period) { within -= period; ++cycle; }
                for (int back = 0; back <= S(NOVA_DURATION_MS) / S(NOVA_CYCLE_MS) + 1; ++back) {
                    if (cycle < (uint64_t)back) break;
                    const uint64_t age = (uint64_t)within + (uint64_t)back * period;
                    if (age > time_ms || age >= (uint32_t)S(NOVA_DURATION_MS) ||
                        hash_i(h ^ (uint32_t)(cycle - (uint64_t)back)) % 1000 >= (uint32_t)S(NOVA_CHANCE)) continue;
                    const int32_t wx = tx * 32 + 1 + (int32_t)(hash_i(h ^ 7u) % 30), wy = ty * 16 + 1 + (int32_t)(hash_i(h ^ 19u) % 14);
                    if (count >= 512) goto done;
                    const uint64_t at = time_ms - age;
                    const int32_t e[8] = {(wx - S(ORIGIN_X)) * 256, (wy - S(ORIGIN_Y)) * 256, 850, 1,
                                          (int32_t)(uint32_t)at, (int32_t)(uint32_t)(at >> 32), (int32_t)h, 0};
                    memcpy(scene->active[count++], e, sizeof(e));
                    break;
                }
            }
    }
done:
    scene->active_count = count;
    scene->active_time = time_ms;
    scene->active_valid = true;
}

static NtResult field_sample(const StageScene *scene, uint64_t t, int x, int y, uint32_t *out)
{
    NtRgba sampled;
    const NtResult result = nt_pattern_material_color(&scene->pattern, t * 1000, x, y, &sampled);
    if (result != NT_RESULT_OK) return result;
    uint32_t color = (uint32_t)sampled.red << 16 | (uint32_t)sampled.green << 8 | sampled.blue;
    for (uint32_t i = 0; i < scene->active_count; ++i) {
        const int32_t *e = scene->active[i];
        const uint64_t age = t - event_time(&e[4]);
        const int life = e[3] ? S(NOVA_DURATION_MS) : S(RIPPLE_LIFE_MS);
        const int dx = x - e[0], dy = (int)((int64_t)(y - e[1]) * S(CELL_ASPECT) / 1000);
        const int64_t radius = (int64_t)age * S(RIPPLE_SPEED) / 1000;
        if ((int64_t)abs_i(dx) > radius + S(RIPPLE_WIDTH) || (int64_t)abs_i(dy) > radius + S(RIPPLE_WIDTH)) continue;
        const int distance = (int)distance_i(dx, dy);
        const int fade = smooth_i(1000 - (int)(age * 1000 / (uint32_t)life));
        int peak = 0;
        for (int k = 0; k < S(RIPPLE_RINGS); ++k) {
            const int64_t r = radius - (int64_t)k * S(RIPPLE_WIDTH) * 4;
            if (r < 0) continue;
            int64_t delta = (int64_t)distance - r;
            if (delta < 0) delta = -delta;
            if (delta < S(RIPPLE_WIDTH)) {
                int a = smooth_i(1000 - (int)(delta * 1000 / S(RIPPLE_WIDTH)));
                a = a * fade / 1000;
                a = a * e[2] / 1000;
                a = a * S(RIPPLE_OPACITY) / 1000;
                a = a * 1000 / (1000 + k * 420);
                if (a > peak) peak = a;
            }
        }
        if (peak) color = mix_i(color, palette_at(scene, (int64_t)(uint32_t)e[6] % 1024 + (int64_t)distance * 1024 / S(SCALE)), peak);
    }
    *out = color;
    return NT_RESULT_OK;
}

/* The field's scalar is the sampled color itself, at the Q8 sample
 * point of the sample: whole cells at their corner, halves a quarter cell
 * either side of it. */
static NtResult field_scalar(void *user, const NtBackdropView *view, NtBackdropSample sample, double *out)
{
    StageScene *scene = user;
    const uint64_t t = S(MOTION) ? view->time / 1000 : 0;
    active_impulses(scene, t);
    const int32_t cx = (int32_t)floor(sample.x), cy = (int32_t)floor(sample.y);
    int32_t x = cx * 256, y = cy * 256;
    if (S(PIXEL_MODE) == 1) y += sample.y > cy ? 64 : -64;
    if (S(PIXEL_MODE) == 2) x += sample.x > cx ? 64 : -64;
    uint32_t color;
    const NtResult result = field_sample(scene, t, x, y, &color);
    if (result == NT_RESULT_OK) *out = (double)color;
    return result;
}

static NtResult field_color(void *user, const NtBackdropView *view, double scalar, NtRgba *out)
{
    (void)user;
    (void)view;
    const uint32_t c = (uint32_t)scalar;
    *out = (NtRgba){(uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c, 255};
    return NT_RESULT_OK;
}

static NtRgba rgba_of(uint32_t c) { return (NtRgba){(uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c, 255}; }
static uint32_t packed_of(NtRgba c) { return (uint32_t)c.red << 16 | (uint32_t)c.green << 8 | c.blue; }

static uint32_t flattened(const NtLayerCell *cell)
{
    const uint32_t g = cell->scalar;
    return g == 0x2580 || g == 0x2584 || g == 0x258c || g == 0x2590 ?
           mix_i(packed_of(cell->background), packed_of(cell->foreground), 500) : packed_of(cell->background);
}

/* Braille dither for pixel mode 3, the ink and the stars, over the field. */
static NtResult stars_paint(void *user, const NtBackdropView *view, NtCellLayer *cells)
{
    StageScene *scene = user;
    const uint64_t t = S(MOTION) ? view->time / 1000 : 0;
    active_impulses(scene, t);
    static const uint32_t bits[8] = {1, 8, 2, 16, 4, 32, 64, 128};
    for (int y = 0; y < S(HEIGHT); ++y)
        for (int x = 0; x < S(WIDTH); ++x) {
            NtLayerCell cell;
            NtResult result = nt_cell_layer_get(cells, (NtCellPoint){x, y}, &cell);
            if (result != NT_RESULT_OK) return result;
            if (S(PIXEL_MODE) == 0) cell.foreground = rgba_of((uint32_t)S(INK_COLOR));
            if (S(PIXEL_MODE) == 3) {
                uint32_t mask = 0;
                for (int k = 0; k < 8; ++k) {
                    uint32_t v;
                    result = field_sample(scene, t, x * 256 + (k % 2 ? 64 : -64), y * 256 + (k / 2) * 64 - 96, &v);
                    if (result != NT_RESULT_OK) return result;
                    const int l = (red_i(v) + green_i(v) + blue_i(v)) / 3;
                    if (l > 12 + (int)(hash_i((uint32_t)(x * 8 + k) ^ (uint32_t)y * 307u) % 105)) mask |= bits[k];
                }
                cell.scalar = 0x2800 + mask;
                cell.foreground = rgba_of(mix_i(packed_of(cell.background), palette_at(scene, (int64_t)x * 1024 / S(SCALE) * 256), 480));
                cell.background = rgba_of((uint32_t)S(BASE_COLOR));
            }
            const uint32_t h = cell_hash(S(SEED), x + S(ORIGIN_X), y + S(ORIGIN_Y));
            const int wx = x + S(ORIGIN_X), wy = y + S(ORIGIN_Y), tx = floor_div(wx, 32), ty = floor_div(wy, 16);
            const uint32_t nh = cell_hash(S(SEED) ^ 14593, tx, ty);
            const int candidate = S(NOVA_CHANCE) && wx == tx * 32 + 1 + (int32_t)(hash_i(nh ^ 7u) % 30) &&
                                  wy == ty * 16 + 1 + (int32_t)(hash_i(nh ^ 19u) % 14);
            if (S(STARS) && (candidate || h % 1000 < (uint32_t)S(STAR_DENSITY))) {
                const uint32_t period = (uint32_t)S(STAR_MIN_MS) + hash_i(h ^ 13u) % ((uint32_t)S(STAR_RANGE_MS) + 1);
                const uint32_t p = (uint32_t)((t % period + hash_i(h ^ 97u) % period) % period);
                uint32_t duration = (uint32_t)((uint64_t)period * (uint32_t)S(STAR_DUTY) / 1000);
                if (duration < 2) duration = 2;
                uint32_t attack = (uint32_t)((uint64_t)duration * (uint32_t)S(STAR_ATTACK) / 1000);
                if (attack < 1) attack = 1;
                if (attack >= duration) attack = duration - 1;
                int a = 0;
                if (p < duration) a = p < attack ? smooth_i((int)((uint64_t)p * 1000 / attack)) :
                                                   smooth_i((int)((uint64_t)(duration - p) * 1000 / (duration - attack)));
                a = a * S(STAR_PEAK) / 1000;
                if (a > 6) {
                    const uint32_t bg = flattened(&cell);
                    cell.background = rgba_of(bg);
                    cell.scalar = stage_glyph(scene->glyphs[hash_i(h ^ 31u) % (uint32_t)S(STAR_GLYPH_COUNT)]);
                    cell.foreground = rgba_of(mix_i(bg, scene->star_palette[hash_i(h ^ 79u) % (uint32_t)S(STAR_COLOR_COUNT)], a));
                }
            }
            for (uint32_t i = 0; i < scene->active_count; ++i) {
                const int32_t *e = scene->active[i];
                if (!e[3] || e[0] / 256 != x || e[1] / 256 != y) continue;
                const int pp = (int)((t - event_time(&e[4])) * 1000 / (uint32_t)S(NOVA_DURATION_MS));
                const int envelope = pp < 240 ? smooth_i(pp * 1000 / 240) : smooth_i((1000 - pp) * 1000 / 760);
                const int index = envelope * (S(NOVA_GLYPH_COUNT) - 1) / 1000;
                const uint32_t bg = flattened(&cell);
                cell.background = rgba_of(bg);
                cell.scalar = stage_glyph(scene->nova_glyphs[index]);
                cell.foreground = rgba_of(mix_i(bg, scene->star_palette[(uint32_t)e[6] % (uint32_t)S(STAR_COLOR_COUNT)], envelope));
            }
            result = nt_cell_layer_set(cells, (NtCellPoint){x, y}, cell);
            if (result != NT_RESULT_OK) return result;
        }
    return NT_RESULT_OK;
}

void stage_scene_defaults(StageScene *scene)
{
    memset(scene, 0, sizeof(*scene));
    memcpy(scene->values, defaults, sizeof(defaults));
    static const uint32_t palette[] = {0x28304f, 0x785c89, 0x367876, 0xae7357, 0x504565};
    static const uint32_t stars[] = {0xb6a4c4, 0x9fb9b0, 0xc7bca7, 0x9cacca, 0xc6a0aa, 0xadbdbb};
    static const uint32_t glyphs[] = {'.', 0xb7, 0x2219, 0x22c5, 0x2801, 0x2802, 0x2804, 0x2840, 0x2808, 0x2810, 0x2820, 0x2880};
    static const uint32_t novas[] = {0xb7, 0x2219, '*', 0x2726, 0x2727};
    memcpy(scene->palette, palette, sizeof(palette));
    memcpy(scene->star_palette, stars, sizeof(stars));
    memcpy(scene->glyphs, glyphs, sizeof(glyphs));
    memcpy(scene->nova_glyphs, novas, sizeof(novas));
}

static size_t list(const char *value, uint32_t *out, size_t limit)
{
    size_t n = 0;
    for (const char *p = value; *p && n < limit;) {
        char *end;
        out[n++] = (uint32_t)strtoul(p, &end, 10);
        p = *end == ',' ? end + 1 : end;
        if (end == p && *p) break;
    }
    return n;
}

int stage_scene_field(StageScene *scene, const char *name, size_t length, const char *value)
{
#define NAMED(word) (length == sizeof(word) - 1 && !strncmp(name, word, length))
    if (NAMED("palette")) return list(value, scene->palette, 32) > 0;
    if (NAMED("starPalette")) return list(value, scene->star_palette, 32) > 0;
    if (NAMED("glyphs")) return list(value, scene->glyphs, 32) > 0;
    if (NAMED("novaGlyphs")) return list(value, scene->nova_glyphs, 16) > 0;
    if (NAMED("events")) {
        scene->event_count = 0;
        for (const char *p = value; *p && scene->event_count < STAGE_SCENE_EVENTS;) {
            double x, y;
            long long at, strength, kind, id;
            int used = 0;
            if (sscanf(p, "%lf:%lf:%lld:%lld:%lld:%lld%n", &x, &y, &at, &strength, &kind, &id, &used) != 6) return 0;
            int32_t *e = scene->events[scene->event_count++];
            e[0] = (int32_t)floor(x * 256 + .5);
            e[1] = (int32_t)floor(y * 256 + .5);
            e[2] = (int32_t)strength;
            e[3] = (int32_t)kind;
            e[4] = (int32_t)(uint32_t)at;
            e[5] = (int32_t)(uint32_t)((uint64_t)at >> 32);
            e[6] = (int32_t)id;
            e[7] = 0;
            p += used;
            if (*p == ';') ++p;
        }
        return 1;
    }
#undef NAMED
    for (int i = 0; i < STAGE_SCENE_VALUES; ++i)
        if (length == strlen(names[i]) && !strncmp(name, names[i], length)) {
            scene->values[i] = (int32_t)strtol(value, NULL, 10);
            return 1;
        }
    return 0;
}

void stage_scene_layers(StageScene *scene, uint32_t width, uint32_t height)
{
    S(WIDTH) = (int32_t)width;
    S(HEIGHT) = (int32_t)height;
    NtPatternMaterial *p = &scene->pattern;
    *p = nt_pattern_material_defaults();
    p->kind = (NtPatternKind)S(PATTERN);
    p->focus = (NtPatternFocus)S(FOCUS_MODE);
    p->focus_x = S(FOCUS_X);
    p->focus_y = S(FOCUS_Y);
    p->period_ms = (uint32_t)S(PERIOD_MS);
    p->saturation = S(SATURATION);
    p->brightness = S(BRIGHTNESS);
    p->speed_falloff = S(SPEED_FALLOFF);
    p->saturation_falloff = S(SATURATION_FALLOFF);
    p->brightness_falloff = S(BRIGHTNESS_FALLOFF);
    p->aspect = S(CELL_ASPECT);
    p->scale = S(SCALE);
    p->angle = S(ANGLE);
    p->pivot_x = S(PIVOT_X);
    p->pivot_y = S(PIVOT_Y);
    p->rotation_period_ms = (uint32_t)S(ROTATION_PERIOD_MS);
    p->rotation = (NtPatternRotation)S(ROTATION_MODE);
    p->swing = S(SWING);
    p->phase = S(PHASE);
    p->base = rgba_of((uint32_t)S(BASE_COLOR));
    p->palette_count = (uint32_t)S(PALETTE_COUNT);
    p->wrap = (NtPatternWrap)S(GRADIENT_WRAP);
    p->smooth = S(INTERPOLATION) != 0;
    p->color = (NtPatternColor)S(COLOR_MODE);
    p->hue_offset = S(HUE_OFFSET);
    p->motion = S(MOTION) != 0;
    p->origin_x = S(ORIGIN_X);
    p->origin_y = S(ORIGIN_Y);
    p->wave_amplitude = S(WAVE_AMPLITUDE);
    p->reverse = S(REVERSE) != 0;
    for (int i = 0; i < NT_PATTERN_COLORS; ++i) p->palette[i] = rgba_of(scene->palette[i]);
    static const NtBackdropGrid grids[4] = {NT_BACKDROP_CELL, NT_BACKDROP_HALF, NT_BACKDROP_VERTICAL, NT_BACKDROP_CELL};
    memset(scene->layers, 0, sizeof(scene->layers));
    scene->layers[0].kind = NT_BACKDROP_LAYER_FIELD;
    scene->layers[0].field = (NtBackdropField){.scalar = field_scalar, .color = field_color, .user = scene,
                                               .grid = grids[S(PIXEL_MODE) & 3]};
    scene->layers[1].kind = NT_BACKDROP_LAYER_PAINT;
    scene->layers[1].paint = (NtBackdropPaint){.paint = stars_paint, .user = scene};
    scene->active_valid = false;
}

/* The frame-wide colour reduction (stQuantize): quantize 1 takes the
 * nearest of the 16 ANSI colours, 2 the nearest of the xterm cube, the 24
 * greys and the 16 ANSI colours. The search keeps the first best, and
 * so does the SDK's palette search at the lowest index: the cube colours in
 * index order (per channel nearest level, the lower on a tie, is the
 * lowest-index nearest cube colour), then the greys, then the ANSI colours. */
enum { ANSI_COUNT = 16, CUBE_COUNT = 216, GREY_COUNT = 24 };

typedef struct Reduction {
    NtRgba colors[CUBE_COUNT + GREY_COUNT + ANSI_COUNT];
    NtPaletteView palette;
} Reduction;

static NtResult reduce_color(void *user, const NtFrameColor *color, NtRgba *out)
{
    size_t index;
    const Reduction *reduction = user;
    const NtResult result = nt_palette_nearest_encoded(reduction->palette, color->color, &index);
    if (result == NT_RESULT_OK) *out = reduction->palette.colors[index];
    return result;
}

static NtResult reduce_frame(void *user, NtFrame *frame, NtTimeUs now, NtMotionPolicy motion)
{
    (void)now;
    (void)motion;
    return nt_frame_map_colors(frame, reduce_color, user);
}

NtResult stage_scene_quantize(NtTree *tree, const StageScene *scene)
{
    static const uint32_t ansi[ANSI_COUNT] = {0x000000, 0xaa0000, 0x00aa00, 0xaa5500, 0x0000aa, 0xaa00aa, 0x00aaaa,
        0xaaaaaa, 0x555555, 0xff5555, 0x55ff55, 0xffff55, 0x5555ff, 0xff55ff, 0x55ffff, 0xffffff};
    static const uint8_t levels[6] = {0, 95, 135, 175, 215, 255};
    static Reduction reduction;
    const int mode = S(QUANTIZE);
    if (!mode) return nt_tree_set_post_process(tree, NULL, NULL);
    if (mode != 1 && mode != 2) return NT_RESULT_INVALID_ARGUMENT;
    size_t count = 0;
    if (mode == 2) {
        for (size_t i = 0; i < CUBE_COUNT; ++i)
            reduction.colors[count++] = (NtRgba){levels[i / 36], levels[i / 6 % 6], levels[i % 6], 255};
        for (size_t i = 0; i < GREY_COUNT; ++i)
            reduction.colors[count++] = (NtRgba){(uint8_t)(8 + i * 10), (uint8_t)(8 + i * 10), (uint8_t)(8 + i * 10), 255};
    }
    for (size_t i = 0; i < ANSI_COUNT; ++i)
        reduction.colors[count++] = (NtRgba){(uint8_t)(ansi[i] >> 16), (uint8_t)(ansi[i] >> 8), (uint8_t)ansi[i], 255};
    reduction.palette = (NtPaletteView){.colors = reduction.colors, .count = count};
    return nt_tree_set_post_process(tree, reduce_frame, &reduction);
}
