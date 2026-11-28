/* The shared mix and flatten rules reproduce, bit for bit, every private
 * rule they replaced: the paint mix's nearest and truncated permille, the
 * cell layer's weighted and delta mixes and its three flattens, the text
 * effect's flattened ink, cell art's encoded and linear mixes and its
 * flatten, and the canvas fragment's integer ratio mixes. The former rules
 * are kept here verbatim as the reference. Built without contraction, as
 * the library is. */
#include <nocturne/mix.h>
#include <nocturne/numeric.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"mix line %d: %s\n",__LINE__,#condition); exit(EXIT_FAILURE); } } while (0)

static double decode(double c) { return c <= 0.04045 ? c / 12.92 : nt_pow((c + 0.055) / 1.055, 2.4); }
static double encode(double c) { if (c >= 1.0) return 1.0; return c <= 0.0031308 ? 12.92 * c : 1.055 * nt_pow(c, 1.0 / 2.4) - 0.055; }

/* ---- the former rules ---- */
static uint8_t paint_nearest(uint8_t from, uint8_t to, double alpha)
{ alpha = !(alpha > 0) ? 0 : alpha > 1 ? 1 : alpha; return (uint8_t)floor(from + ((double)to - from) * alpha + .5); }
static uint8_t paint_permille(uint8_t from, uint8_t to, double alpha)
{
    alpha = !(alpha > 0) ? 0 : alpha > 1 ? 1 : alpha;
    const int32_t p = (int32_t)floor(alpha * 1000 + .5), value = from + ((int32_t)to - from) * p / 1000;
    return (uint8_t)(value < 0 ? 0 : value > 255 ? 255 : value);
}
static uint8_t cell_mix(uint8_t a, uint8_t b, double t, int delta)
{
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    if (t != t) t = 0;
    if (delta) return (uint8_t)(a + (b - (double)a) * t + .5);
    return (uint8_t)floor(a * (1 - t) + b * t + .5);
}
static uint8_t text_mix(uint8_t from, uint8_t to, double amount)
{ amount = amount < 0 ? 0 : amount > 1 ? 1 : amount; return (uint8_t)floor(from + ((double)to - from) * amount + 0.5); }
static uint8_t art_encoded(uint8_t a, uint8_t b, double t)
{ t = t < 0 ? 0 : t > 1 ? 1 : t; const double x = a, y = b; return (uint8_t)(uint32_t)(x + (y - x) * t + .5); }
static uint8_t art_linear(uint8_t a, uint8_t b, double t)
{
    const double x = decode(a / 255.0), y = decode(b / 255.0), v = encode(x + (y - x) * t) * 255.0 + .5;
    return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
}
static uint8_t canvas_ratio(uint8_t backdrop, uint8_t source, uint32_t opacity, uint32_t scale, int floor_)
{
    const uint64_t sum = (uint64_t)backdrop * (scale - opacity) + (uint64_t)source * opacity;
    return (uint8_t)((sum + (floor_ ? 0 : scale / 2)) / scale);
}

static NtRgba gray(uint8_t a, uint8_t b) { return (NtRgba){a, b, (uint8_t)(a ^ b), 255}; }

static NtRgba rule(NtMixRounding rounding, NtRgba a, NtRgba b, double t)
{
    const NtMixRules rules = {.rounding = rounding};
    return nt_rgba_mix(a, b, t, &rules);
}

static void mixes(void)
{
    double ts[320];
    size_t n = 0;
    for (int k = 0; k <= 100; ++k) ts[n++] = k / 100.0;
    for (int k = 0; k <= 8; ++k) ts[n++] = k / 8.0;
    for (int k = 1; k < 100; ++k) ts[n++] = k * .0103 + 1e-12 * k;
    ts[n++] = .3335; ts[n++] = .65 * .6; ts[n++] = .1 + .2; ts[n++] = 1.0 / 3; ts[n++] = 2.0 / 3;
    ts[n++] = -1; ts[n++] = 2; ts[n++] = -0.0; ts[n++] = 1e-300;
    srand(7);
    while (n < sizeof ts / sizeof *ts) ts[n++] = rand() / (double)RAND_MAX;
    long checked = 0;
    for (size_t i = 0; i < n; ++i) {
        const double t = ts[i];
        /* Every pair for the first coverages, a lattice of pairs for the rest. */
        for (unsigned a = 0; a < 256; ++a)
            for (unsigned b = i < 40 ? 0 : a % 9; b < 256; b += i < 40 ? 1 : 9) {
                const NtRgba x = {(uint8_t)a, 0, 0, 255}, y = {(uint8_t)b, 0, 0, 255};
                const uint8_t n0 = nt_rgba_mix(x, y, t, NULL).red, n1 = rule(NT_MIX_ROUND_NEAREST, x, y, t).red;
                CHECK(n0 == paint_nearest(a, b, t) && n1 == n0);
                CHECK(n0 == cell_mix(a, b, t, 1) && n0 == text_mix(a, b, t) && n0 == art_encoded(a, b, t));
                CHECK(rule(NT_MIX_TRUNCATE_PERMILLE, x, y, t).red == paint_permille(a, b, t));
                CHECK(rule(NT_MIX_ROUND_WEIGHTED, x, y, t).red == cell_mix(a, b, t, 0));
                if (t >= 0 && t <= 1) CHECK(rule(NT_MIX_LINEAR_LIGHT, x, y, t).red == art_linear(a, b, t));
                checked += 6;
            }
    }
    /* Not a number is no coverage. */
    CHECK(rule(NT_MIX_ROUND_WEIGHTED, gray(9, 9), gray(200, 200), NAN).red == 9);
    CHECK(nt_rgba_mix(gray(9, 9), gray(200, 200), NAN, NULL).red == 9);
    /* All four channels mix. */
    CHECK(nt_rgba_mix((NtRgba){0, 0, 0, 0}, (NtRgba){0, 0, 0, 255}, .5, NULL).alpha == 128);
    /* Linear light keeps every channel at either end. */
    for (unsigned c = 0; c < 256; ++c) {
        const NtRgba v = {(uint8_t)c, (uint8_t)c, (uint8_t)c, 255};
        CHECK(rule(NT_MIX_LINEAR_LIGHT, v, gray(0, 0), 0).red == c && rule(NT_MIX_LINEAR_LIGHT, gray(0, 0), v, 1).red == c);
    }
    static const uint32_t scales[] = {1, 2, 3, 7, 10, 100, 255, 256, 1000, 1024, 65535};
    for (size_t s = 0; s < sizeof scales / sizeof *scales; ++s) {
        const uint32_t w = scales[s];
        for (uint32_t p = 0; p <= w; p += w > 1024 ? 1021 : w > 256 ? 7 : 1)
            for (unsigned a = 0; a < 256; ++a)
                for (unsigned b = 0; b < 256; b += 3) {
                    const NtRgba x = {(uint8_t)a, (uint8_t)b, 0, (uint8_t)a}, y = {(uint8_t)b, (uint8_t)a, 255, 255};
                    const NtMixRules nearest = {.rounding = NT_MIX_RATIO_NEAREST, .scale = w};
                    const NtMixRules floor_ = {.rounding = NT_MIX_RATIO_FLOOR, .scale = w};
                    const NtRgba m = nt_rgba_mix(x, y, p, &nearest), f = nt_rgba_mix(x, y, p, &floor_);
                    CHECK(m.red == canvas_ratio(a, b, p, w, 0) && m.green == canvas_ratio(b, a, p, w, 0) &&
                          m.alpha == canvas_ratio(a, 255, p, w, 0));
                    CHECK(f.red == canvas_ratio(a, b, p, w, 1) && f.green == canvas_ratio(b, a, p, w, 1));
                    checked += 2;
                }
    }
    /* A scale divides the coverage of every rule. */
    const NtMixRules thousand = {.rounding = NT_MIX_ROUND_NEAREST, .scale = 1000};
    CHECK(nt_rgba_mix(gray(0, 0), gray(200, 200), 500, &thousand).red == 100);
    printf("mix: %ld channel mixes equal\n", checked);
}

/* ---- flatten ---- */
static size_t utf8(uint32_t s, char *out)
{
    if (s < 0x80) { out[0] = (char)s; return 1; }
    if (s < 0x800) { out[0] = (char)(0xc0 | (s >> 6)); out[1] = (char)(0x80 | (s & 63)); return 2; }
    out[0] = (char)(0xe0 | (s >> 12)); out[1] = (char)(0x80 | ((s >> 6) & 63)); out[2] = (char)(0x80 | (s & 63));
    return 3;
}
static unsigned dots(uint32_t s) { unsigned n = 0; for (uint32_t b = s - 0x2800; b; b >>= 1) n += b & 1; return n; }
static int braille(uint32_t s) { return s >= 0x2800 && s <= 0x28ff; }
static int half(uint32_t s) { return s == 0x2580 || s == 0x2584; }

static NtRgba each(NtRgba a, NtRgba b, double t, uint8_t (*f)(uint8_t, uint8_t, double))
{ return (NtRgba){f(a.red, b.red, t), f(a.green, b.green, t), f(a.blue, b.blue, t), 255}; }
static uint8_t weighted_(uint8_t a, uint8_t b, double t) { return cell_mix(a, b, t, 0); }
static uint8_t delta_(uint8_t a, uint8_t b, double t) { return cell_mix(a, b, t, 1); }
static NtRgba opaque(NtRgba c) { c.alpha = 255; return c; }

/* The cell layer's former nt_cell_flatten. */
static NtRgba cell_flatten(uint32_t g, NtCellStyle s, int flatten, int delta)
{
    uint8_t (*m)(uint8_t, uint8_t, double) = delta ? delta_ : weighted_;
    if (flatten == 0) {
        if (half(g) || g == 0x258c || g == 0x2590) return each(s.foreground, s.background, .5, m);
    } else if (flatten == 1) {
        if (g == 0x2588) return opaque(s.foreground);
        if (half(g)) return each(s.background, s.foreground, .5, m);
        if (braille(g)) return each(s.background, s.foreground, dots(g) / 8.0, m);
    }
    return opaque(s.background);
}
/* The text effect's apparent color and cell art's flatten (colors only). */
static NtRgba text_flatten(uint32_t g, NtCellStyle s)
{
    if (g == 0x2588) return opaque(s.foreground);
    if (half(g)) return each(s.background, s.foreground, .5, text_mix);
    if (braille(g)) return each(s.background, s.foreground, dots(g) / 8.0, text_mix);
    return opaque(s.background);
}
static NtRgba art_flatten(uint32_t g, NtCellStyle s, int background, int linear_)
{
    uint8_t (*m)(uint8_t, uint8_t, double) = linear_ ? art_linear : art_encoded;
    if (background || !g) return opaque(s.background);
    if (g == 0x2588) return opaque(s.foreground);
    if (half(g)) return each(s.background, s.foreground, .5, m);
    if (braille(g)) return each(s.background, s.foreground, dots(g) / 8.0, m);
    return opaque(s.background);
}
static int same(NtRgba a, NtRgba b) { return a.red == b.red && a.green == b.green && a.blue == b.blue && a.alpha == b.alpha; }

static void flattens(void)
{
    uint32_t glyphs[400];
    size_t n = 0;
    for (uint32_t s = 0x2800; s <= 0x28ff; ++s) glyphs[n++] = s;
    for (uint32_t s = 0x2580; s <= 0x259f; ++s) glyphs[n++] = s;
    for (uint32_t s = 32; s < 127; s += 3) glyphs[n++] = s;
    glyphs[n++] = 0xe9;
    long checked = 0;
    srand(11);
    for (int pair = 0; pair < 300; ++pair) {
        const NtCellStyle s = {.foreground = {(uint8_t)rand(), (uint8_t)rand(), (uint8_t)rand(), (uint8_t)rand()},
                               .background = {(uint8_t)rand(), (uint8_t)rand(), (uint8_t)rand(), (uint8_t)rand()}};
        for (size_t i = 0; i < n; ++i) {
            char bytes[4];
            const NtByteView g = {bytes, utf8(glyphs[i], bytes)};
            const NtMixRules weighted_half = {.rounding = NT_MIX_ROUND_WEIGHTED, .flatten = NT_FLATTEN_HALF_BLOCKS};
            static const NtFlatten order[3] = {NT_FLATTEN_HALF_BLOCKS, NT_FLATTEN_COVERAGE, NT_FLATTEN_BACKGROUND};
            for (int f = 0; f < 3; ++f)
                for (int d = 0; d < 2; ++d) {
                    const NtMixRules r = {.rounding = d ? NT_MIX_ROUND_NEAREST : NT_MIX_ROUND_WEIGHTED, .flatten = order[f]};
                    CHECK(same(nt_glyph_flatten(g, s, &r), cell_flatten(glyphs[i], s, f, d)));
                    checked++;
                }
            CHECK(same(nt_glyph_flatten(g, s, &weighted_half), cell_flatten(glyphs[i], s, 0, 0)));
            CHECK(same(nt_glyph_flatten(g, s, NULL), text_flatten(glyphs[i], s)));
            CHECK(same(nt_glyph_flatten(g, s, NULL), art_flatten(glyphs[i], s, 0, 0)));
            const NtMixRules background = {.flatten = NT_FLATTEN_BACKGROUND};
            const NtMixRules linear_ = {.rounding = NT_MIX_LINEAR_LIGHT};
            const NtMixRules linear_background = {.rounding = NT_MIX_LINEAR_LIGHT, .flatten = NT_FLATTEN_BACKGROUND};
            CHECK(same(nt_glyph_flatten(g, s, &background), art_flatten(glyphs[i], s, 1, 0)));
            CHECK(same(nt_glyph_flatten(g, s, &linear_), art_flatten(glyphs[i], s, 0, 1)));
            CHECK(same(nt_glyph_flatten(g, s, &linear_background), art_flatten(glyphs[i], s, 1, 1)));
            checked += 6;
        }
        CHECK(same(nt_glyph_flatten((NtByteView){0}, s, NULL), opaque(s.background)));
        CHECK(same(nt_glyph_flatten((NtByteView){"\xe2\x96\x88\xcc\x81", 5}, s, NULL), opaque(s.background)));
    }
    printf("mix: %ld flattens equal\n", checked);
}

static NtGlyphInk everything(void *user, NtByteView glyph) { (void)user; (void)glyph; return (NtGlyphInk){.coverage = .5, .tint = false, .decorative = false}; }
static NtRgba darker(void *user, NtRgba from, NtRgba to, double coverage)
{
    *(int *)user += 1;
    (void)to;
    return (NtRgba){(uint8_t)(from.red * (1 - coverage)), 0, 0, 255};
}

static void custom(void)
{
    int calls = 0;
    const NtCellStyle s = {.foreground = {200, 0, 0, 255}, .background = {100, 0, 0, 255}};
    const NtMixRules classify = {.classify = everything};
    CHECK(nt_glyph_flatten((NtByteView){"A", 1}, s, &classify).red == 150);
    const NtMixRules own = {.classify = everything, .mix = darker, .user = &calls};
    CHECK(nt_glyph_flatten((NtByteView){"A", 1}, s, &own).red == 50 && calls == 1);
    const NtMixRules scaled = {.mix = darker, .user = &calls, .scale = 4};
    CHECK(nt_rgba_mix(s.background, s.foreground, 1, &scaled).red == 75 && calls == 2);
    CHECK(nt_mix_rules_valid(NULL) && nt_mix_rules_valid(&own));
    CHECK(!nt_mix_rules_valid(&(NtMixRules){.rounding = (NtMixRounding)7}));
    CHECK(!nt_mix_rules_valid(&(NtMixRules){.flatten = (NtFlatten)4}));
}

int main(void)
{
    mixes();
    flattens();
    custom();
    return 0;
}
