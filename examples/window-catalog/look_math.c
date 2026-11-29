#include "look_math.h"

#include <nocturne/cell_layer.h>
#include <nocturne/color.h>
#include <nocturne/numeric.h>

#include <math.h>
#include <string.h>

/* Every operation rounds separately. */
#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif


static NtRgba rgba(uint32_t v) { return (NtRgba){(uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v, 255}; }
static uint32_t packed(NtRgba c) { return ((uint32_t)c.red << 16) | ((uint32_t)c.green << 8) | c.blue; }

void look_math_init(void) {}

double look_ease(double p, int e)
{
    p = look_clamp(p, 0, 1);
    switch (e) {
    case 1: return p * p;
    case 2: return 1 - (1 - p) * (1 - p);
    case 3: return p * p * (3 - 2 * p);
    case 4: return p * p * p * (p * (p * 6 - 15) + 10);
    case 5: return .5 - .5 * look_cos(p * 180);
    case 6: return p >= 1 ? 1 : 0;
    default: return p;
    }
}

uint32_t look_lab_color(double L, double a, double b)
{
    const NtRgbaConversion conversion = {.gamut = NT_GAMUT_REDUCE_CHROMA, .rounding = NT_QUANTIZE_LINEAR, .chroma_steps = 16, .math = NULL};
    NtRgba out;
    if (nt_color_to_rgba_with((NtColor){.space = NT_COLOR_OKLAB, .channel = {L, a, b}, .alpha = 1}, conversion, &out) != NT_RESULT_OK) return 0xffffffffu;
    return packed(out);
}

uint32_t look_oklch(int32_t l, int32_t c, int32_t h)
{
    if (l < 0 || l > 1000000 || c < 0 || c > 500000 || h < -36000000 || h > 36000000) return 0xffffffffu;
    if (!l) return 0;
    if (l == 1000000) return 0xffffffu;
    static const NtMath table = {.source = NT_MATH_TABLE};
    const NtRgbaConversion conversion = {.gamut = NT_GAMUT_REDUCE_CHROMA, .rounding = NT_QUANTIZE_LINEAR, .chroma_steps = 16, .math = &table};
    NtRgba out;
    if (nt_color_to_rgba_with((NtColor){.space = NT_COLOR_OKLCH, .channel = {l / 1e6, c / 1e6, h / 1000.0}, .alpha = 1}, conversion, &out) != NT_RESULT_OK)
        return 0xffffffffu;
    return packed(out);
}

double look_floor(double x)
{
    const int64_t i = (int64_t)x;
    return (double)(i - (x < (double)i));
}

double look_clamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
double look_abs(double x) { return x < 0 ? -x : x; }

double look_sin(double d) { return nt_table_sin(d); }

double look_cos(double d) { return nt_table_cos(d); }

double look_sqrt(double v) { return nt_newton_sqrt(v); }

double look_pow_positive(double x, double power) { return nt_series_pow(x, power); }

uint32_t look_hash(uint32_t x) { return nt_hash32(x); }

double look_random(uint32_t s, uint32_t i, uint32_t p)
{
    return (look_hash(s ^ (i * 0x9e3779b9u) ^ (p * 0x85ebca6bu)) >> 8) / 16777216.0;
}

double look_source_sin_precise(double radians)
{
    const double pi_low = 1.2246467991473532072e-16;
    const double turns = look_floor(radians / (2 * LOOK_PI) + .5);
    radians = (radians - turns * (2 * LOOK_PI)) - turns * (2 * pi_low);
    if (radians > LOOK_PI / 2) radians = (LOOK_PI - radians) + pi_low;
    else if (radians < -LOOK_PI / 2) radians = (-LOOK_PI - radians) - pi_low;
    double square = radians * radians, term = radians, sum = radians, error = 0;
    for (int i = 1; i <= 12; i++) {
        term *= -square / ((2 * i) * (2 * i + 1));
        const double add = term - error, next = sum + add;
        error = (next - sum) - add;
        sum = next;
    }
    return sum;
}

double look_source_sin(double radians) { return nt_series_sin(radians); }

double look_source_cos(double radians) { return nt_series_cos(radians); }

double look_texture_sqrt(double value)
{
    if (value <= 0.0) return 0.0;
    double estimate = value >= 1.0 ? value : 1.0;
    for (int i = 0; i < 24; ++i) estimate = (estimate + value / estimate) * 0.5;
    return estimate;
}

static double texture_floor(double value)
{
    const int64_t integer = (int64_t)value;
    return (double)(integer - (value < (double)integer));
}

double look_texture_sin(double value)
{
    const double tau = 6.28318530717958647692528676655900576;
    const double turns = texture_floor(value / tau + 0.5);
    const double x = value - turns * tau, x2 = x * x;
    double term = x, sum = term;
    for (int k = 1; k <= 9; ++k) { term *= -x2 / ((2.0 * k) * (2.0 * k + 1.0)); sum += term; }
    return sum;
}

double look_texture_cos(double value)
{
    const double tau = 6.28318530717958647692528676655900576;
    const double turns = texture_floor(value / tau + 0.5);
    const double x = value - turns * tau, x2 = x * x;
    double term = 1.0, sum = term;
    for (int k = 1; k <= 10; ++k) { term *= -x2 / ((2.0 * k - 1.0) * (2.0 * k)); sum += term; }
    return sum;
}

Vec3 v3(double x, double y, double z) { return (Vec3){x, y, z}; }
Vec3 v3_add(Vec3 a, Vec3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
Vec3 v3_sub(Vec3 a, Vec3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
Vec3 v3_scale(Vec3 a, double b) { return v3(a.x * b, a.y * b, a.z * b); }
double v3_dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

void look_basis(double yaw, double pitch, double roll, Vec3 *r, Vec3 *u, Vec3 *f)
{
    const double cy = look_cos(yaw), sy = look_sin(yaw), cp = look_cos(pitch), sp = look_sin(pitch);
    const double cr = look_cos(roll), sr = look_sin(roll);
    *f = v3(sy * cp, sp, -cy * cp);
    const Vec3 a = v3(cy, 0, sy), b = v3(-sy * sp, cp, cy * sp);
    *r = v3_add(v3_scale(a, cr), v3_scale(b, sr));
    *u = v3_add(v3_scale(b, cr), v3_scale(a, -sr));
}


uint32_t look_mix(uint32_t a, uint32_t b, double amount)
{
    return packed(nt_rgba_mix(rgba(a), rgba(b), amount,&(NtMixRules){.rounding = NT_MIX_ROUND_WEIGHTED}));
}

uint32_t look_lerp(uint32_t a, uint32_t b, double t)
{
    return packed(nt_rgba_mix(rgba(a), rgba(b), t,&(NtMixRules){.rounding = NT_MIX_ROUND_NEAREST}));
}

uint32_t look_flattened(uint32_t glyph, uint32_t fg, uint32_t bg)
{
    if (glyph == 0x2588) return fg;
    if (glyph == 0x2580 || glyph == 0x2584) return look_lerp(bg, fg, .5);
    if (glyph >= 0x2800 && glyph <= 0x28ff) {
        unsigned bits = glyph - 0x2800, n = 0;
        for (; bits; bits >>= 1) n += bits & 1;
        return look_lerp(bg, fg, n / 8.0);
    }
    return bg;
}
