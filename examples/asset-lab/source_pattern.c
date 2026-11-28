/* The original engine's pattern material (native/src/source_material_sampler.c),
 * all-integer: Q8 cell coordinates, a 1024-step phase and a Q30 sine
 * table. This is art: the example hands it to the SDK as an NtPaint
 * sampler callback, so the SDK supplies the paint plumbing and the
 * formula stays here. The sine table is rebuilt with the SDK's bundled
 * nt_sin, which reproduces the original table exactly. */
#include "asset_lab.h"

#include <nocturne/numeric.h>

#include <math.h>
#include <string.h>

static int32_t sine_q30[1024];

void source_pattern_init(void)
{
    for (int i = 0; i < 1024; ++i)
        sine_q30[i] = (int32_t)floor(nt_sin(6.283185307179586 * (4 * i) / 4096) * 1073741824.0 + .5);
}

static int32_t mod_phase(int64_t value, int32_t divisor)
{
    const int64_t r = value % divisor;
    return (int32_t)(r < 0 ? r + divisor : r);
}

static uint64_t abs64(int64_t value) { return value < 0 ? (uint64_t)(-(value + 1)) + 1 : (uint64_t)value; }
static int32_t clamp32(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }

static int32_t sin_phase(int64_t phase)
{
    const int64_t scaled = (int64_t)sine_q30[mod_phase(phase, 1024)] * 1000;
    const int64_t half = (int64_t)1 << 29, denominator = (int64_t)1 << 30;
    return (int32_t)(scaled >= 0 ? (scaled + half) / denominator : (scaled - half) / denominator);
}

static uint64_t isqrt(uint64_t n)
{
    uint64_t result = 0, bit = UINT64_C(1) << 62;
    while (bit > n) bit >>= 2;
    while (bit) {
        if (n >= result + bit) { n -= result + bit; result = (result >> 1) + bit; }
        else result >>= 1;
        bit >>= 2;
    }
    return result;
}

static uint64_t square_sat(int64_t v) { const uint64_t m = abs64(v); return m > UINT32_MAX ? UINT64_MAX : m * m; }

static uint64_t distance_q8(int64_t x, int64_t y)
{
    const uint64_t xx = square_sat(x), yy = square_sat(y);
    return xx > UINT64_MAX - yy ? UINT32_MAX : isqrt(xx + yy);
}

static uint32_t rgb(int32_t r, int32_t g, int32_t b)
{
    return (uint32_t)clamp32(r, 0, 255) << 16 | (uint32_t)clamp32(g, 0, 255) << 8 | (uint32_t)clamp32(b, 0, 255);
}
static int32_t red(uint32_t c) { return (int32_t)((c >> 16) & 255); }
static int32_t green(uint32_t c) { return (int32_t)((c >> 8) & 255); }
static int32_t blue(uint32_t c) { return (int32_t)(c & 255); }

static uint32_t mix_rgb(uint32_t a, uint32_t b, int32_t p)
{
    p = clamp32(p, 0, 1000);
    return rgb(red(a) + (red(b) - red(a)) * p / 1000, green(a) + (green(b) - green(a)) * p / 1000,
               blue(a) + (blue(b) - blue(a)) * p / 1000);
}

static int32_t smooth(int32_t p)
{
    p = clamp32(p, 0, 1000);
    return (int32_t)(((int64_t)p * p * (3000 - 2 * p)) / 1000000);
}

static uint32_t saturate(uint32_t c, int32_t amount)
{
    const int32_t l = (2126 * red(c) + 7152 * green(c) + 722 * blue(c)) / 10000;
    return rgb(l + (red(c) - l) * amount / 1000, l + (green(c) - l) * amount / 1000, l + (blue(c) - l) * amount / 1000);
}

static uint32_t hsv(int64_t hue, int32_t saturation, int32_t value)
{
    const int32_t h = mod_phase(hue, 360), c = value * saturation / 1000, within = h % 120;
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
    return rgb((r + m) * 255 / 1000, (g + m) * 255 / 1000, (b + m) * 255 / 1000);
}

static int32_t decay(int32_t value, uint32_t factor, uint32_t distance)
{
    if (distance > 256) distance = 256;
    for (uint32_t i = 0; i < distance; ++i) value = value * (int32_t)factor / 1000;
    return value;
}

static uint32_t palette_color(const SourcePattern *c, int64_t phase)
{
    if (c->color_mode == 1) return hsv(phase * 360 / 1024 + c->hue_offset_degrees, 1000, 1000);
    if (c->color_mode == 2)
        return rgb((sin_phase(phase) + 1000) * 255 / 2000, (sin_phase(phase + 341) + 1000) * 255 / 2000,
                   (sin_phase(phase + 683) + 1000) * 255 / 2000);
    if (c->palette_count == 1) return c->palette[0];
    int32_t p, index;
    if (c->gradient_wrap == 1) {
        p = mod_phase(phase, 2048);
        if (p > 1024) p = 2048 - p;
        p *= (int32_t)c->palette_count - 1;
        index = p / 1024;
        if (index >= (int32_t)c->palette_count - 1) return c->palette[c->palette_count - 1];
    } else {
        p = mod_phase(phase, 1024) * (int32_t)c->palette_count;
        index = p / 1024;
    }
    int32_t blend = (p % 1024) * 1000 / 1024;
    if (c->interpolation) blend = smooth(blend);
    if (c->gradient_wrap == 2) blend = 0;
    return mix_rgb(c->palette[index], c->palette[(index + 1) % c->palette_count], blend);
}

void source_pattern_defaults(SourcePattern *c)
{
    static const uint32_t palette[] = {0x28304f, 0x785c89, 0x367876, 0xae7357, 0x504565};
    memset(c, 0, sizeof *c);
    c->kind = PATTERN_PLASMA;
    c->focus_x_q8 = 12800; c->focus_y_q8 = 4096;
    c->period_ms = 5000;
    c->saturation_milli = 700; c->brightness_milli = 260;
    c->speed_falloff_milli = 500; c->saturation_falloff_milli = 760; c->brightness_falloff_milli = 940;
    c->cell_aspect_milli = 2000; c->scale_q8 = 6144;
    c->pivot_x_q8 = 12800; c->pivot_y_q8 = 4096;
    c->rotation_period_ms = 18000; c->rotation_mode = 1; c->swing_milli_degrees = 65000;
    c->base_rgb = 0x11100e;
    c->palette_count = 5;
    c->interpolation = 1;
    c->motion = 1;
    c->wave_amplitude_milli = 640;
    for (int i = 0; i < 32; ++i) c->palette[i] = palette[i % 5];
}

uint32_t source_pattern_sample(const SourcePattern *c, uint64_t time_us, int32_t x_q8, int32_t y_q8)
{
    const uint64_t time_ms = c->motion ? time_us / 1000 : 0;
    uint64_t period = c->period_ms;
    const int64_t fx = (int64_t)x_q8 - c->focus_x_q8, fy = (int64_t)y_q8 - c->focus_y_q8;
    uint32_t distance = 0;
    if (c->focus_mode == 1) distance = (uint32_t)(abs64(fy) / 256);
    if (c->focus_mode == 2) distance = (uint32_t)(abs64(fx) / 256);
    if (c->focus_mode == 3) distance = (uint32_t)(distance_q8(fx, fy * c->cell_aspect_milli / 1000) / 256);
    if (c->focus_mode == 4) distance = (uint32_t)(abs64(fx - fy) / 362);
    for (uint32_t d = 0; d < distance && d < 64; ++d) {
        period = period * 1000 / c->speed_falloff_milli;
        if (period > 3600000000u) { period = 3600000000u; break; }
    }
    int32_t phase = (int32_t)((time_ms % period) * 1024 / period);
    if (c->reverse) phase = -phase;
    const int32_t saturation = decay(c->saturation_milli, c->saturation_falloff_milli, distance);
    const int32_t brightness = decay(c->brightness_milli, c->brightness_falloff_milli, distance);
    const int64_t dx = (int64_t)x_q8 - c->pivot_x_q8;
    const int64_t dy = ((int64_t)y_q8 - c->pivot_y_q8) * c->cell_aspect_milli / 1000;
    int32_t angle = (int32_t)((int64_t)c->angle_milli_degrees * 1024 / 360000);
    int32_t rotation = (int32_t)((time_ms % c->rotation_period_ms) * 1024 / c->rotation_period_ms);
    if (c->reverse) rotation = -rotation;
    if (c->rotation_mode == 1) angle += rotation;
    if (c->rotation_mode == 2) angle += (int32_t)((int64_t)sin_phase(rotation) * c->swing_milli_degrees * 1024 / 360000000);
    const int64_t px = ((int64_t)x_q8 + (int64_t)c->origin_x_cells * 256) * 1024 / c->scale_q8;
    const int64_t py = ((int64_t)y_q8 + (int64_t)c->origin_y_cells * 256) * c->cell_aspect_milli * 1024 /
                       (1000 * (int64_t)c->scale_q8);
    int64_t p = 0;
    switch (c->kind) {
    case PATTERN_SOLID: return c->base_rgb;
    case PATTERN_LINEAR: p = px; break;
    case PATTERN_DIAGONAL: p = (px + py) / 2; break;
    case PATTERN_WAVE: p = px + (int64_t)sin_phase(py + phase) * c->wave_amplitude_milli / 1000; break;
    case PATTERN_ROTATING_LINEAR:
        p = (dx * sin_phase(angle + 256) + dy * sin_phase(angle)) * 1024 / (1000 * (int64_t)c->scale_q8); break;
    case PATTERN_PLASMA:
        p = (sin_phase(px + phase) + sin_phase(py - phase) + sin_phase((px + py) / 2 + phase) +
             sin_phase((int64_t)distance_q8(dx, dy) * 1024 / c->scale_q8 - phase)) / 4; break;
    case PATTERN_CONCENTRIC: p = (int64_t)distance_q8(fx, fy * c->cell_aspect_milli / 1000) * 1024 / c->scale_q8; break;
    case PATTERN_MOIRE: p = sin_phase(px + phase) + sin_phase(px * 103 / 100 + py / 2 - phase); break;
    case PATTERN_AURORA:
        p = py / 2 + (int64_t)sin_phase(px / 2 + phase) * c->wave_amplitude_milli / 1000 + sin_phase(px * 3 - phase) / 5; break;
    case PATTERN_INTERFERENCE: p = (sin_phase(px + phase) + sin_phase(py - phase) + sin_phase(px - py + phase)) / 3; break;
    case PATTERN_CHEVRONS:
        p = (mod_phase(px, 2048) >= 1024 ? mod_phase(px, 2048) - 1024 : 1024 - mod_phase(px, 2048)) + py; break;
    case PATTERN_DIAMOND:
        p = ((int64_t)abs64(fx) + (int64_t)abs64(fy * c->cell_aspect_milli / 1000)) * 1024 / c->scale_q8; break;
    }
    p += phase + c->phase_1024;
    return mix_rgb(c->base_rgb, saturate(palette_color(c, p), saturation), brightness);
}

/* NtPaint sampler: the cell's upper-left corner in Q8, as the original
 * sampled whole cells. */
NtResult source_pattern_paint(void *user, NtPaintSample sample, double index, NtColor *out)
{
    (void)index;
    const SourcePattern *pattern = user;
    const uint32_t c = source_pattern_sample(pattern, sample.elapsed_us, (int32_t)floor(sample.x) * 256,
                                             (int32_t)floor(sample.y) * 256);
    *out = nt_color_from_rgba((NtRgba){(uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c, 255});
    return NT_RESULT_OK;
}
