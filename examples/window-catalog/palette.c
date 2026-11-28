#include "palette.h"
#include "old_math.h"

#include <math.h>
#include <string.h>

/* The original engine rounds every operation separately. */
#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

enum { Q = 1048576 };

static int32_t boundary[255];   /* Q20 linear value halfway between sRGB codes. */
static int16_t sine[1024];      /* Q1000, 1024 phases per turn. */
static bool tables;

static double srgb_decode(double v) { return v <= .04045 ? v / 12.92 : pow((v + .055) / 1.055, 2.4); }

static void init_tables(void)
{
    if (tables) return;
    for (int k = 0; k < 255; ++k) boundary[k] = (int32_t)floor(srgb_decode((k + .5) / 255) * Q + .5);
    for (int i = 0; i < 1024; ++i) sine[i] = (int16_t)floor(sin(i * 2 * OLD_PI / 1024) * 1000 + .5);
    tables = true;
}

static int64_t cube(int64_t v) { return (v * v / Q) * v / Q; }
static int32_t modulo(int64_t v, int32_t d) { const int32_t r = (int32_t)(v % d); return r < 0 ? r + d : r; }

static void linear(int32_t lightness, int32_t chroma, int32_t hue, int64_t rgb[3])
{
    const int64_t L = (int64_t)lightness * Q / 1000, C = (int64_t)chroma * Q / 10000;
    const int32_t phase = (int32_t)((int64_t)modulo(hue, 360000) * 1024 / 360000);
    const int64_t a = C * sine[modulo(phase + 256, 1024)] / 1000, b = C * sine[modulo(phase, 1024)] / 1000;
    const int64_t l = cube(L + (396338 * a + 215804 * b) / 1000000);
    const int64_t m = cube(L - (105561 * a + 63854 * b) / 1000000);
    const int64_t s = cube(L - (89484 * a + 1291486 * b) / 1000000);
    rgb[0] = (4076742 * l - 3307712 * m + 230970 * s) / 1000000;
    rgb[1] = (-1268438 * l + 2609757 * m - 341319 * s) / 1000000;
    rgb[2] = (-4196 * l - 703419 * m + 1707615 * s) / 1000000;
}

static bool in_gamut(const int64_t rgb[3])
{
    return rgb[0] >= 0 && rgb[0] <= Q && rgb[1] >= 0 && rgb[1] <= Q && rgb[2] >= 0 && rgb[2] <= Q;
}

static int32_t gamma(int64_t value)
{
    int low = 0, high = 255;
    while (low < high) {
        const int middle = (low + high) / 2;
        if (value > boundary[middle]) low = middle + 1; else high = middle;
    }
    return low;
}

uint32_t palette_oklch(int32_t lightness, int32_t chroma, int32_t hue)
{
    init_tables();
    if (lightness < 0 || lightness > 1000 || chroma < 0 || chroma > 4000) return 0xffffffffu;
    if (!lightness) return 0;
    if (lightness == 1000) return 0xffffffu;
    int64_t rgb[3];
    linear(lightness, chroma, hue, rgb);
    if (!in_gamut(rgb)) {
        int low = 0, high = chroma;
        for (int i = 0; i < 14 && low < high; ++i) {
            const int middle = (low + high + 1) / 2;
            linear(lightness, middle, hue, rgb);
            if (in_gamut(rgb)) low = middle; else high = middle - 1;
        }
        linear(lightness, low, hue, rgb);
    }
    uint32_t out = 0;
    for (int k = 0; k < 3; ++k) {
        int32_t c = gamma(rgb[k]);
        c = c < 0 ? 0 : c > 255 ? 255 : c;
        out = out << 8 | (uint32_t)c;
    }
    return out;
}

static double floor_number(double v)
{
    if (v >= 9007199254740992.0 || v <= -9007199254740992.0) return v;
    const int64_t i = (int64_t)v;
    return (double)(i - (v < (double)i));
}

static double positive_modulo(double v, double m)
{
    double r = v - m * floor_number(v / m);
    if (r < 0.0) r += m;
    if (r >= m) r = 0.0;
    return r;
}

static double channel_linear(uint32_t c)
{
    const double v = c / 255.0;
    return v <= .04045 ? v / 12.92 : old_pow_positive((v + .055) / 1.055, 2.4);
}

static double atan_small(double v)
{
    const double reduced = v / (1.0 + old_sqrt(1.0 + v * v)), squared = reduced * reduced;
    double term = reduced, sum = reduced;
    for (int d = 3; d <= 81; d += 2) { term *= -squared; sum += term / d; }
    return 2.0 * sum;
}

static double atan2_degrees(double y, double x)
{
    if (x == 0.0 && y == 0.0) return 0.0;
    const double ax = old_abs(x), ay = old_abs(y);
    double angle = ax >= ay ? atan_small(ay / ax) * (180.0 / 3.14159265358979323846)
                            : 90.0 - atan_small(ax / ay) * (180.0 / 3.14159265358979323846);
    if (x < 0.0) angle = 180.0 - angle;
    return y < 0.0 ? -angle : angle;
}

typedef struct Lch { double lightness, chroma, hue; } Lch;

static Lch to_oklch(uint32_t rgb)
{
    const double r = channel_linear((rgb >> 16) & 255u), g = channel_linear((rgb >> 8) & 255u), b = channel_linear(rgb & 255u);
    const double l = old_pow_positive(.4122214708 * r + .5363325363 * g + .0514459929 * b, 1.0 / 3.0);
    const double m = old_pow_positive(.2119034982 * r + .6806995451 * g + .1073969566 * b, 1.0 / 3.0);
    const double s = old_pow_positive(.0883024619 * r + .2817188376 * g + .6299787005 * b, 1.0 / 3.0);
    const double a = 1.9779984951 * l - 2.428592205 * m + .4505937099 * s;
    const double bb = .0259040371 * l + .7827717662 * m - .808675766 * s;
    return (Lch){.2104542553 * l + .793617785 * m - .0040720468 * s, old_sqrt(a * a + bb * bb),
                 positive_modulo(atan2_degrees(bb, a), 360.0)};
}

PaletteConfig palette_defaults(void)
{
    PaletteConfig c = {.colors = {0x647795u, 0xaf88bbu, 0x69a9a5u, 0xb89477u, 0x73709fu}, .count = 5,
                       .background = 0x101319u, .ink = 0xdfd8ccu, .lock_lightness = true, .lightness = .62,
                       .chroma = .14, .brightness = .28, .hue_offset = 0, .feather = 1, .text_lightness = .83,
                       .text_chroma = .10};
    for (int i = 0; i < 32; ++i) c.weights[i] = 1.0;
    return c;
}

void palette_prepare(const PaletteConfig *config, Palette *out)
{
    Lch stops[32];
    double weights[32], cumulative[33], total = 0.0;
    for (uint32_t i = 0; i < config->count; ++i) {
        stops[i] = to_oklch(config->colors[i]);
        weights[i] = i < config->weight_count ? config->weights[i] : 1.0;
        cumulative[i] = total;
        total += weights[i];
    }
    cumulative[config->count] = total;
    const double background = to_oklch(config->background).lightness;
    for (uint32_t i = 0; i < 2048; ++i) {
        const double position = ((double)i / 2048) * total;
        uint32_t index = 0;
        while (index + 1u < config->count && cumulative[index + 1u] <= position) ++index;
        const Lch a = stops[index], b = stops[(index + 1u) % config->count];
        double fraction = (position - cumulative[index]) / weights[index];
        if (config->feather == 0.0) fraction = 0.0;
        else {
            const double t = old_clamp((fraction - (1.0 - config->feather) / 2.0) / config->feather, 0.0, 1.0);
            fraction = t * t * (3.0 - 2.0 * t);
        }
        double h1 = a.hue, h2 = b.hue;
        if (a.chroma < .005) h1 = h2;
        if (b.chroma < .005) h2 = h1;
        const double delta = positive_modulo(h2 - h1 + 540.0, 360.0) - 180.0;
        const double hue = h1 + delta * fraction + config->hue_offset;
        const double lightness = config->lock_lightness ? config->lightness
                                                        : a.lightness * (1.0 - fraction) + b.lightness * fraction;
        double chroma = a.chroma * (1.0 - fraction) + b.chroma * fraction + .025;
        chroma = chroma < config->chroma ? chroma : config->chroma;
        const double mixed_l = old_clamp(background + (lightness - background) * config->brightness, 0.0, 1.0);
        const double mixed_c = old_clamp(chroma * config->brightness, 0.0, .4);
        out->ramp[i] = palette_oklch((int32_t)floor_number(mixed_l * 1000.0 + .5),
                                     (int32_t)floor_number(mixed_c * 10000.0 + .5),
                                     (int32_t)floor_number(hue * 1000.0 + .5));
    }
    const int32_t tl = (int32_t)floor_number(config->text_lightness * 1000.0 + .5);
    const int32_t tc = (int32_t)floor_number(config->text_chroma * 10000.0 + .5);
    for (uint32_t hue = 0; hue < 360; ++hue) out->wheel[hue] = palette_oklch(tl, tc, (int32_t)(hue * 1000u));
    out->stop_total = total;
}

uint32_t palette_color_at(const Palette *p, double phase)
{
    double fraction = phase / p->stop_total;
    fraction -= floor_number(fraction);
    uint32_t index = (uint32_t)floor_number(fraction * 2048);
    if (index >= 2048) index = 2047;
    return p->ramp[index];
}

uint32_t palette_ink(const Palette *p, double hue)
{
    const double rounded = hue >= 9007199254740992.0 || hue <= -9007199254740992.0 ? hue : floor_number(hue + .5);
    int64_t index = (int64_t)rounded % 360;
    if (index < 0) index += 360;
    return p->wheel[index];
}
