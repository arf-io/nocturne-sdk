/* The old first-prompt surfaces ("prompt-source"): an integer material
 * field with twinkling stars beneath a prompt, a material playground, a
 * chromatic ribbon or a field scope. The formulas are the old kernel's and
 * live here as callbacks; the SDK supplies the layers they paint through:
 * a cell field for the material, stars, graph, wave and dimming; mixed text
 * runs for labels, marks and bars; mixed frames for boxes; and the prompt
 * for the input row and cursor. Included by main.c. */
#include "first_prompt_data.inc"

enum {
    FP_WIDTH = 0, FP_HEIGHT, FP_EFFECT, FP_LAYOUT, FP_SEED, FP_STARS, FP_DENSITY, FP_GLYPH_SET, FP_STAR_PERIOD_MIN,
    FP_STAR_PERIOD_RANGE, FP_STAR_DUTY, FP_STAR_FLOOR, FP_STAR_PEAK, FP_GRADIENT_PERIOD, FP_SATURATION,
    FP_BRIGHTNESS, FP_FOCUS_ROW, FP_NEIGHBOR_SPEED, FP_NEIGHBOR_SATURATION, FP_NEIGHBOR_BRIGHTNESS, FP_ANGLE,
    FP_SCALE, FP_HUE_STEP, FP_HUE_SPEED, FP_BASE_HUE, FP_PIXEL_MODE, FP_ORIGIN_X, FP_ORIGIN_Y, FP_VALUE, FP_MOTION,
    FP_PHASE, FP_GRAIN, FP_CURSOR_MODE, FP_BORDER_STYLE, FP_SELECTION, FP_FOREGROUND, FP_BASE, FP_WAVE_AMPLITUDE,
    FP_STAR_ATTACK, FP_PALETTE_COUNT, FP_STAR_PALETTE_COUNT, FP_GLYPH_COUNT, FP_MODAL, FP_HUE_SATURATION,
    FP_HUE_BRIGHTNESS, FP_ASPECT, FP_TEXT_SCRIM, FP_PROMPT_BANDS, FP_COLOR_MODE
};

typedef struct Fp { int32_t v[64]; uint32_t palette[8], stars[8], glyphs[32]; } Fp;
static Fp fp;
static int32_t fp_ox, fp_oy;      /* The kernel's rectangle on screen. */
#define V(k) (fp.v[(k)])

static int32_t fp_clamp(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
static int32_t fp_mod(int64_t v, int32_t d) { int32_t r = (int32_t)(v % d); return r < 0 ? r + d : r; }
static int32_t fp_sin(int64_t phase) { return FP_SINE[fp_mod(phase, 1024)]; }
static uint32_t fp_hash(uint32_t v)
{
    v ^= v >> 16; v *= 0x7feb352du; v ^= v >> 15; v *= 0x846ca68bu;
    return v ^ (v >> 16);
}
static uint32_t fp_xy(int32_t x, int32_t y)
{
    return fp_hash(((uint32_t)V(FP_SEED) ^ ((uint32_t)(x + V(FP_ORIGIN_X)) * 0x9e3779b9u)) ^
                   ((uint32_t)(y + V(FP_ORIGIN_Y)) * 0x85ebca6bu));
}
static uint32_t fp_rgb(int32_t r, int32_t g, int32_t b)
{
    return ((uint32_t)fp_clamp(r, 0, 255) << 16) | ((uint32_t)fp_clamp(g, 0, 255) << 8) | (uint32_t)fp_clamp(b, 0, 255);
}
static int32_t fp_r(uint32_t c) { return (int32_t)((c >> 16) & 255); }
static int32_t fp_g(uint32_t c) { return (int32_t)((c >> 8) & 255); }
static int32_t fp_b(uint32_t c) { return (int32_t)(c & 255); }
static uint32_t fp_mix(uint32_t a, uint32_t b, int32_t p)
{
    p = fp_clamp(p, 0, 1000);
    return fp_rgb(fp_r(a) + (fp_r(b) - fp_r(a)) * p / 1000, fp_g(a) + (fp_g(b) - fp_g(a)) * p / 1000,
                  fp_b(a) + (fp_b(b) - fp_b(a)) * p / 1000);
}
static uint32_t fp_saturate(uint32_t c, int32_t p)
{
    const int32_t l = (2126 * fp_r(c) + 7152 * fp_g(c) + 722 * fp_b(c)) / 10000;
    return fp_rgb(l + (fp_r(c) - l) * p / 1000, l + (fp_g(c) - l) * p / 1000, l + (fp_b(c) - l) * p / 1000);
}
static uint32_t fp_hsv(int64_t hue, int32_t saturation, int32_t value)
{
    const int32_t h = fp_mod(hue, 360), c = value * saturation / 1000;
    const int32_t x = c * (60 - ((h % 120) > 60 ? (h % 120) - 60 : 60 - (h % 120))) / 60, m = value - c;
    int32_t r = 0, g = 0, b = 0;
    switch (h / 60) {
        case 0: r = c; g = x; break;
        case 1: r = x; g = c; break;
        case 2: g = c; b = x; break;
        case 3: g = x; b = c; break;
        case 4: r = x; b = c; break;
        default: r = c; b = x; break;
    }
    return fp_rgb((r + m) * 255 / 1000, (g + m) * 255 / 1000, (b + m) * 255 / 1000);
}
static int32_t fp_decay(int32_t value, int32_t factor, uint32_t distance)
{
    distance = distance > 256 ? 256 : distance;
    for (uint32_t d = 0; d < distance; d++) value = value * factor / 1000;
    return value;
}
static uint64_t fp_sqrt(uint64_t n)
{
    uint64_t result = 0, bit = (uint64_t)1 << 62;
    while (bit > n) bit >>= 2;
    while (bit) {
        if (n >= result + bit) { n -= result + bit; result = (result >> 1) + bit; }
        else result >>= 1;
        bit >>= 2;
    }
    return result;
}
static uint32_t fp_palette(int64_t phase)
{
    const int32_t count = V(FP_PALETTE_COUNT), p = fp_mod(phase, 1024) * count, index = p / 1024;
    return fp_mix(fp.palette[index], fp.palette[(index + 1) % count], (p % 1024) * 1000 / 1024);
}
static uint64_t fp_row_period(uint32_t distance)
{
    if (V(FP_NEIGHBOR_SPEED) < 1) return 0;
    uint64_t p = (uint64_t)V(FP_GRADIENT_PERIOD);
    distance = distance > 256 ? 256 : distance;
    for (uint32_t d = 0; d < distance; d++) {
        if (p > ((uint64_t)1 << 52) / 1000) return (uint64_t)1 << 52;
        p = p * 1000 / (uint32_t)V(FP_NEIGHBOR_SPEED);
    }
    return p;
}
static int32_t fp_focus(void)
{
    const int32_t h = V(FP_HEIGHT);
    return V(FP_FOCUS_ROW) < 0 ? h / 2 : fp_clamp(V(FP_FOCUS_ROW), 0, h > 0 ? h - 1 : 0);
}
static uint32_t fp_material(uint64_t ms, int32_t xq, int32_t yq)
{
    const uint32_t base = (uint32_t)V(FP_BASE);
    if (V(FP_EFFECT) == 0) return base;
    const int32_t row = yq / 1024, focus = fp_focus(), distance = row > focus ? row - focus : focus - row;
    const int32_t band = V(FP_LAYOUT) == 1 || V(FP_PROMPT_BANDS);
    const int32_t sat = band ? fp_decay(V(FP_SATURATION), V(FP_NEIGHBOR_SATURATION), (uint32_t)distance) : V(FP_SATURATION);
    const int32_t bright = band ? fp_decay(V(FP_BRIGHTNESS), V(FP_NEIGHBOR_BRIGHTNESS), (uint32_t)distance) :
        V(FP_BRIGHTNESS);
    const uint64_t period = band ? fp_row_period((uint32_t)distance) : (uint64_t)V(FP_GRADIENT_PERIOD);
    const int32_t phase = (int32_t)((ms % period) * 1024 / period) + V(FP_PHASE) * 1024 / 360;
    const int64_t x = ((int64_t)xq + (int64_t)V(FP_ORIGIN_X) * 1024) / V(FP_SCALE);
    const int64_t y = (((int64_t)yq + (int64_t)V(FP_ORIGIN_Y) * 1024) * V(FP_ASPECT) / 1000) / V(FP_SCALE);
    int64_t field = 0;
    switch (V(FP_EFFECT)) {
        case 1: field = x + phase; break;
        case 2: {
            const int32_t angle = V(FP_ANGLE) * 1024 / 360;
            field = (x * fp_sin(angle + 256) + y * fp_sin(angle)) / 1000 + phase;
            break;
        }
        case 3: field = x + fp_sin(y + phase) * V(FP_WAVE_AMPLITUDE) / 1300 + phase; break;
        case 4: field = (x * fp_sin(phase + 256) + y * fp_sin(phase)) / 1000; break;
        default: {
            const int64_t xx = x % 8192, yy = y % 8192, radius = (int64_t)fp_sqrt((uint64_t)(xx * xx + yy * yy));
            const int32_t sum = fp_sin(x + phase) + fp_sin(y - phase) + fp_sin((x + y) / 2 + phase * 2) +
                                fp_sin(radius - phase * 3);
            field = (sum + 4000) * 1024 / 8000 + phase;
            break;
        }
    }
    const uint32_t hue = V(FP_COLOR_MODE) == 1 ? fp_hsv(field * 360 / 1024 + V(FP_BASE_HUE), 1000, 800) :
        V(FP_COLOR_MODE) == 2 ? fp_rgb((fp_sin(field) + 1000) * 95 / 1000 + 30, (fp_sin(field + 341) + 1000) * 95 / 1000 + 30,
                                       (fp_sin(field + 682) + 1000) * 95 / 1000 + 30) :
        fp_palette(field);
    const uint32_t color = fp_mix(base, fp_saturate(hue, sat), bright);
    const int32_t grain = ((int32_t)(fp_xy(xq / 1024, yq / 1024) % 17) - 8) * V(FP_GRAIN) / 1000;
    return fp_rgb(fp_r(color) + grain, fp_g(color) + grain, fp_b(color) + grain);
}
static uint32_t fp_safe(uint32_t g)
{
    return (g >= 32 && g <= 126) || (g >= 0x2500 && g <= 0x259f) || (g >= 0x2800 && g <= 0x28ff) || g == 0xb7 ||
           g == 0x2022 || g == 0x2219 || g == 0x22c5 || g == 0x22c6 || g == 0x207a || g == 0x2217 ? g : '?';
}
static int32_t fp_smooth(int32_t p)
{
    p = fp_clamp(p, 0, 1000);
    return (int32_t)((int64_t)p * p * (3000 - 2 * p) / 1000000);
}
static uint32_t fp_star_glyph(uint32_t hash)
{
    static const uint32_t mixed[] = {0x2801, 0x2808, 0x2802, 0x2810, 0x2804, 0x2820, 0x2840, 0x2880, 0xb7, 0x2219,
                                     0x22c5, '.', 0x2801, 0xb7, 0x22c6, '+', 0x2809, 0x2812, 0x2801};
    static const uint32_t braille[] = {0x2801, 0x2808, 0x2802, 0x2810, 0x2804, 0x2820, 0x2840, 0x2880, 0x2809, 0x2812,
                                       0x2824};
    static const uint32_t punctuation[] = {'.', 0xb7, 0x2219, 0x2022, ':', '+', '*'};
    static const uint32_t math[] = {0x22c5, 0x22c6, 0x2217, '+', 0x207a, 0x2219};
    switch (V(FP_GLYPH_SET)) {
        case 1: return braille[hash % (sizeof(braille) / sizeof(*braille))];
        case 2: return punctuation[hash % (sizeof(punctuation) / sizeof(*punctuation))];
        case 3: return math[hash % (sizeof(math) / sizeof(*math))];
        case 4: if (V(FP_GLYPH_COUNT) > 0) return fp_safe(fp.glyphs[hash % (uint32_t)V(FP_GLYPH_COUNT)]);
                return mixed[hash % (sizeof(mixed) / sizeof(*mixed))];
        default: return mixed[hash % (sizeof(mixed) / sizeof(*mixed))];
    }
}
/* Text and stars replace a half block, folding its two samples. */
static uint32_t fp_flat(uint32_t glyph, uint32_t fg, uint32_t bg)
{
    return glyph == 0x2580 || glyph == 0x258c ? fp_mix(bg, fg, 500) : bg;
}
static uint32_t fp_hue(uint64_t ms, int32_t index)
{
    const int64_t hue = V(FP_BASE_HUE) + (int64_t)index * V(FP_HUE_STEP) + (int64_t)(ms % 360000) * V(FP_HUE_SPEED) / 1000;
    return fp_hsv(hue, V(FP_HUE_SATURATION), V(FP_HUE_BRIGHTNESS));
}
static uint64_t fp_ms(NtTimeUs now, NtMotionPolicy motion)
{
    return V(FP_MOTION) && motion == NT_MOTION_FULL ? now / 1000 : 0;
}

static uint32_t rgb_of(NtRgba c) { return ((uint32_t)c.red << 16) | ((uint32_t)c.green << 8) | c.blue; }
static uint32_t scalar_of(NtByteView g)
{
    if (!g.count) return ' ';
    const unsigned char *b = (const unsigned char *)g.data;
    if (b[0] < 0x80) return b[0];
    if ((b[0] & 0xe0) == 0xc0) return ((b[0] & 31u) << 6) | (b[1] & 63u);
    if ((b[0] & 0xf0) == 0xe0) return ((b[0] & 15u) << 12) | ((b[1] & 63u) << 6) | (b[2] & 63u);
    return ((b[0] & 7u) << 18) | ((b[1] & 63u) << 12) | ((b[2] & 63u) << 6) | (b[3] & 63u);
}
static NtGlyph glyph_of(uint32_t scalar)
{
    char utf8[4];
    return nt_glyph_utf8((NtByteView){utf8, encode(scalar, utf8)});
}
/* Every formula writes one opaque single-column cell, a space for no glyph. */
static NtResult fp_put(NtShadeCell *out, NtGlyph glyph, NtRgba foreground, NtRgba background)
{
    static NtGlyph written;
    written = glyph.length ? glyph : glyph_of(' ');
    foreground.alpha = background.alpha = 255;
    *out = (NtShadeCell){.glyph = {written.utf8, written.length}, .columns = 1,
                         .style = {.foreground = foreground, .background = background}};
    return NT_RESULT_OK;
}
/* The glyph beneath when it is a single-column one. */
static NtGlyph fp_below(const NtShadeSample *sample)
{
    return sample->below.glyph.count ? nt_glyph_utf8(sample->below.glyph) : (NtGlyph){.utf8 = {0}, .length = 0};
}

/* The material and its stars: every cell, from position and time alone. */
static NtResult fp_background(void *user, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    (void)user;
    (void)keep;
    const uint64_t ms = fp_ms(sample->now, sample->motion);
    const int32_t x = sample->position.x, y = sample->position.y;
    const uint32_t bg = fp_material(ms, x * 1024, y * 1024);
    uint32_t glyph = ' ', fore = (uint32_t)V(FP_FOREGROUND), back = bg;
    switch (V(FP_PIXEL_MODE)) {
        case 1: glyph = 0x2580; fore = fp_material(ms, x * 1024, y * 1024 + 256); back = fp_material(ms, x * 1024, y * 1024 + 768); break;
        case 2: glyph = 0x258c; fore = fp_material(ms, x * 1024 + 256, y * 1024); back = fp_material(ms, x * 1024 + 768, y * 1024); break;
        case 3: glyph = (x + y) % 3 == 0 ? 0x2591 : 0x2592; fore = fp_mix(bg, (uint32_t)V(FP_FOREGROUND), 130); break;
        case 4: {
            static const int32_t levels[4][2] = {{5, 41}, {57, 21}, {29, 61}, {45, 13}};
            static const uint32_t dots[4][2] = {{1, 8}, {2, 16}, {4, 32}, {64, 128}};
            uint32_t mask = 0;
            const uint32_t b = (uint32_t)V(FP_BASE);
            const int32_t base = (fp_r(b) + fp_g(b) + fp_b(b)) / 3;
            for (int32_t dy = 0; dy < 4; dy++)
                for (int32_t dx = 0; dx < 2; dx++) {
                    const uint32_t s = fp_material(ms, x * 1024 + dx * 512 + 256, y * 1024 + dy * 256 + 128);
                    if ((fp_r(s) + fp_g(s) + fp_b(s)) / 3 - base > levels[dy][dx]) mask |= dots[dy][dx];
                }
            glyph = 0x2800 + mask;
            fore = fp_mix(bg, (uint32_t)V(FP_FOREGROUND), 250);
            break;
        }
        default: break;
    }
    if (V(FP_STARS)) {
        const uint32_t h = fp_xy(x, y);
        if ((int32_t)(h % 1000) < V(FP_DENSITY)) {
            const uint32_t rh = fp_hash(h ^ 0xa2c79b3du);
            const uint32_t period = (uint32_t)V(FP_STAR_PERIOD_MIN) + rh % ((uint32_t)V(FP_STAR_PERIOD_RANGE) + 1);
            const uint32_t p = (uint32_t)(((ms % period) + fp_hash(h ^ 0x13579bdfu) % period) % period);
            uint32_t duration = period * (uint32_t)V(FP_STAR_DUTY) / 1000;
            if (duration < 2) duration = 2;
            uint32_t attack = duration * (uint32_t)V(FP_STAR_ATTACK) / 1000;
            if (attack < 1) attack = 1;
            if (attack >= duration) attack = duration - 1;
            int32_t envelope = 0;
            if (p < duration)
                envelope = p < attack ? fp_smooth((int32_t)(p * 1000 / attack)) :
                    fp_smooth((int32_t)((duration - p) * 1000 / (duration - attack)));
            int32_t amount = V(FP_STAR_FLOOR) + (1000 - V(FP_STAR_FLOOR)) * envelope / 1000;
            amount = amount * V(FP_STAR_PEAK) / 1000;
            if (amount >= 8) {
                const uint32_t flat = fp_flat(glyph, fore, back);
                glyph = fp_star_glyph(fp_hash(h ^ 0xdeadbeefu));
                back = flat;
                fore = fp_mix(flat, fp.stars[fp_hash(h) % (uint32_t)V(FP_STAR_PALETTE_COUNT)], amount);
            }
        }
    }
    return fp_put(out, glyph_of(glyph), RGB(fore), RGB(back));
}

/* The kernel's half blocks fold half their ink, by integer permille. */
static NtGlyphInk fp_classify(void *user, NtByteView glyph)
{
    (void)user;
    const uint32_t s = scalar_of(glyph);
    return (NtGlyphInk){.coverage = s == 0x2580 || s == 0x258c ? .5 : 0, .tint = false, .decorative = true};
}
static NtMixOptions fp_mix_rules(void) { return (NtMixOptions){.rules = {.classify = fp_classify, .rounding = NT_MIX_TRUNCATE_PERMILLE}}; }

/* Ink of a run: a fixed color, the hue of a fixed index, or the hue of
 * each cluster's index from a start. */
typedef struct FpInk { int kind; int32_t index; uint32_t color; int32_t fixed_dim; } FpInk;
enum { FP_INK_HUE = 1, FP_INK_HUE_EACH, FP_INK_BAR, FP_INK_BOX };
static NtResult fp_ink(void *user, NtCellPoint cell, size_t index, NtTimeUs now, NtTint *ink)
{
    (void)cell;
    const FpInk *k = user;
    const uint64_t ms = fp_ms(now, motion);
    uint32_t color = k->color;
    if (k->kind == FP_INK_HUE) color = fp_hue(ms, k->index);
    else if (k->kind == FP_INK_HUE_EACH) color = fp_hue(ms, k->index + (int32_t)index);
    else if (k->kind == FP_INK_BOX) color = fp_mix((uint32_t)V(FP_BASE), fp_hue(ms, (int32_t)index), 550);
    else if (k->kind == FP_INK_BAR) {
        /* Bars: a filled cell in its hue; an empty one dimmed toward base. */
        const uint32_t hue = fp_hue(ms, (int32_t)index);
        color = k->index > (int32_t)index * 8 ? hue : fp_mix((uint32_t)V(FP_BASE), hue, k->fixed_dim);
    }
    ink->color = RGB(color);
    return NT_RESULT_OK;
}

enum { FP_MAX_INKS = 48 };
static FpInk fp_inks[FP_MAX_INKS];
static size_t fp_ink_count;

static NtResult fp_text(Catalog *c, int32_t x, int32_t y, uint32_t columns, uint32_t rows, const char *text,
                        FpInk ink, int32_t scrim)
{
    NtNodeId slot, node;
    if (x < 0 || y < 0 || fp_ink_count == FP_MAX_INKS) return NT_RESULT_OUT_OF_RANGE;
    fp_inks[fp_ink_count] = ink;
    NtMixTextOptions o = {.text = {text, strlen(text)}, .ink = {.color = RGB(ink.color), .alpha = 1},
                          .scrim = {.color = RGB((uint32_t)V(FP_BASE)), .alpha = scrim / 1000.0}, .mix = fp_mix_rules(),
                          .repaint_us = 16000};
    if (ink.kind) { o.ink_at = fp_ink; o.user = &fp_inks[fp_ink_count]; }
    ++fp_ink_count;
    NtResult r = place(c, x + fp_ox, y + fp_oy, columns, rows, &slot);
    return r == NT_RESULT_OK ? nt_mix_text_mount(c->tree, slot, plain, &o, &node) : r;
}
static NtResult fp_label(Catalog *c, int32_t x, int32_t y, const char *text, uint32_t color)
{
    return fp_text(c, x, y, (uint32_t)strlen(text), 1, text, (FpInk){0, 0, color, 0}, V(FP_TEXT_SCRIM));
}
static NtResult fp_mark(Catalog *c, int32_t x, int32_t y, const char *text, FpInk ink)
{
    return fp_text(c, x, y, (uint32_t)strlen(text), 1, text, ink, 0);
}

static NtResult fp_box(Catalog *c, int32_t x, int32_t y, uint32_t w, uint32_t h)
{
    static const NtBorderStyle styles[] = {NT_BORDER_ROUNDED, NT_BORDER_SQUARE, NT_BORDER_DOUBLE, NT_BORDER_HEAVY};
    NtNodeId slot, node;
    static FpInk box = {FP_INK_BOX, 0, 0, 0};
    const NtMixFrameOptions o = {.glyphs = nt_border_glyphs(styles[V(FP_BORDER_STYLE)]), .ink = {.color = {0}, .alpha = 1},
                                 .ink_at = fp_ink, .user = &box, .mix = fp_mix_rules(), .repaint_us = 16000};
    NtResult r = place(c, x + fp_ox, y + fp_oy, w, h, &slot);
    return r == NT_RESULT_OK ? nt_mix_frame_mount(c->tree, slot, plain, &o, &node) : r;
}

/* A bar: eighth blocks (style 0), a half-cell rail (1) or dots over empty
 * cells (2), each cell in the hue of its index. */
static char fp_bar_text[4][512];
static size_t fp_bars;
static NtResult fp_bar(Catalog *c, int32_t x, int32_t y, int32_t w, int32_t value, int style)
{
    static const char *const fraction[9] = {" ", "\xe2\x96\x8f", "\xe2\x96\x8e", "\xe2\x96\x8d", "\xe2\x96\x8c",
                                            "\xe2\x96\x8b", "\xe2\x96\x8a", "\xe2\x96\x89", "\xe2\x96\x88"};
    if (w < 1 || fp_bars == 4) return NT_RESULT_OK;
    char *text = fp_bar_text[fp_bars++];
    const int32_t filled = w * 8 * fp_clamp(value, 0, 1000) / 1000;
    size_t at = 0;
    for (int32_t i = 0; i < w; ++i) {
        const int32_t amount = fp_clamp(filled - i * 8, 0, 8);
        const char *g = style == 1 ? (amount > 0 ? "\xe2\x96\x84" : "\xe2\x94\x80") :
            style == 2 && !amount ? "\xc2\xb7" : fraction[amount];
        at += (size_t)snprintf(text + at, 512 - at, "%s", g);
    }
    return fp_text(c, x, y, (uint32_t)w, 1, text, (FpInk){FP_INK_BAR, filled, 0, style == 2 ? 200 : 180}, 0);
}

/* The braille interference graph and the ribbon's wave, as cell formulas. */
typedef struct FpGraph { int32_t x, y, w, h; } FpGraph;
static FpGraph fp_graph_at;
static NtResult fp_graph(void *user, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    const FpGraph *g = user;
    static const uint8_t dots[4][2] = {{1, 8}, {2, 16}, {4, 32}, {64, 128}};
    const uint64_t ms = fp_ms(sample->now, sample->motion);
    const int32_t cx = sample->position.x, cy = sample->position.y, h = g->h;
    const int32_t phase = (int32_t)((ms % 6000) * 1024 / 6000), amp = fp_clamp(V(FP_VALUE), 100, 1000);
    uint32_t mask = 0;
    for (int dx = 0; dx < 2; dx++) {
        const int32_t px = cx * 2 + dx;
        const int32_t wave = (fp_sin(px * 17 + phase) + fp_sin(px * 31 - phase) * 3 / 10) * amp / 1000;
        const int32_t py = fp_clamp((h * 4 - 1) / 2 + wave * (h * 4 - 3) / 2600, 0, h * 4 - 1);
        if (py / 4 == cy) mask |= dots[py % 4][dx];
        const int32_t second = fp_clamp((h * 4 - 1) / 2 + fp_sin(px * 11 - phase) * (h * 4 - 3) / 4500, 0, h * 4 - 1);
        if (second / 4 == cy) mask |= dots[second % 4][dx];
    }
    if (!mask) { *keep = false; return NT_RESULT_OK; }
    const uint32_t flat = fp_flat(scalar_of(sample->below.glyph), rgb_of(sample->below.style.foreground),
                                  rgb_of(sample->below.style.background));
    return fp_put(out, glyph_of(0x2800 + mask), RGB(fp_hue(ms, cx / 2)), RGB(flat));
}
static NtResult fp_wave(void *user, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    (void)user;
    const uint64_t ms = fp_ms(sample->now, sample->motion);
    const int32_t i = sample->position.x;
    const int32_t yy = fp_sin(i * 30 + (int64_t)(ms % 5000) * 1024 / 5000) / 600;
    if (sample->position.y != yy + 6) { *keep = false; return NT_RESULT_OK; }
    return fp_put(out, glyph_of(0x2584), RGB(fp_hue(ms, i)),
                  RGB(fp_flat(scalar_of(sample->below.glyph), rgb_of(sample->below.style.foreground),
                              rgb_of(sample->below.style.background))));
}
static NtResult fp_field(Catalog *c, int32_t x, int32_t y, uint32_t w, uint32_t h, NtCellShade formula, void *user)
{
    NtNodeId slot, node;
    const NtShadeViewOptions o = {.shade = formula, .context = user, .repaint_us = 16000};
    NtResult r = place(c, x + fp_ox, y + fp_oy, w, h, &slot);
    return r == NT_RESULT_OK ? nt_shade_view_mount(c->tree, slot, plain, &o, &node) : r;
}

/* The menu's selected row: its own hue mixed into the background, glyphs cleared. */
static NtResult fp_selected(void *user, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    (void)keep;
    const int32_t *x0 = user;
    const uint64_t ms = fp_ms(sample->now, sample->motion);
    return fp_put(out, (NtGlyph){.utf8 = {0}, .length = 0}, sample->below.style.foreground,
                  RGB(fp_mix(rgb_of(sample->below.style.background), fp_hue(ms, *x0 + sample->position.x), 180)));
}
/* The modal dims everything to 0.35 of itself over base, then lays its panel. */
static NtResult fp_dim(void *user, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    (void)user;
    (void)keep;
    return fp_put(out, fp_below(sample), RGB(fp_mix(rgb_of(sample->below.style.foreground), (uint32_t)V(FP_BASE), 650)),
                  RGB(fp_mix(rgb_of(sample->below.style.background), (uint32_t)V(FP_BASE), 650)));
}
typedef struct FpOrigin { int32_t x, y; } FpOrigin;
static NtResult fp_panel(void *user, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    (void)keep;
    const FpOrigin *o = user;
    const uint64_t ms = fp_ms(sample->now, sample->motion);
    return fp_put(out, (NtGlyph){.utf8 = {0}, .length = 0}, sample->below.style.foreground,
                  RGB(fp_mix((uint32_t)V(FP_BASE),
                             fp_material(ms, (o->x + sample->position.x) * 1024, (o->y + sample->position.y) * 1024), 450)));
}

/* The cursor: one of four shapes (the braille orbit steps every 100 ms) in
 * hue 0 glowing toward base by 650 + 175 (sin + 1) / 1000 over 2.4 s. */
static NtResult fp_cursor(void *user, NtCaretState *caret)
{
    (void)user;
    const uint64_t ms = fp_ms(caret->now, caret->motion);
    const int32_t glow = 650 + (fp_sin((int64_t)(ms % 2400) * 1024 / 2400) + 1000) * 175 / 1000;
    caret->color = RGB(fp_mix((uint32_t)V(FP_BASE), fp_hue(ms, 0), glow));
    if (V(FP_CURSOR_MODE) == 3 && !V(FP_MOTION)) caret->glyph = glyph_of(0x2801);
    return NT_RESULT_OK;
}

static bool fp_appearance;
static NtResult fp_input_hue(void *user, size_t cluster, NtTimeUs now, NtRgba *color)
{
    (void)user;
    *color = RGB(fp_hue(fp_ms(now, motion), (int32_t)cluster));
    return NT_RESULT_OK;
}

/* The input row: text before the caret (its tail, or the ribbon's centred
 * head) in the foreground over the text scrim, then the cursor. */
static NtResult fp_prompt(Catalog *c, int32_t row, uint32_t left, uint32_t right, bool ribbon)
{
    NtPromptOptions o = nt_prompt_options_default();
    o.editor = c->editor;
    o.insets = (NtBoxInsets){.left = left, .top = 0, .right = right, .bottom = 0};
    o.unit = NT_PROMPT_SCALAR;
    o.show = ribbon ? NT_PROMPT_SHOW_BEFORE_CARET_HEAD : NT_PROMPT_SHOW_BEFORE_CARET_TAIL;
    o.center = ribbon;
    o.text = (NtTint){.color = RGB((uint32_t)V(FP_FOREGROUND)), .alpha = 1};
    o.text_scrim = ribbon ? (NtTint){.color = {0}, .alpha = 0} : (NtTint){.color = RGB((uint32_t)V(FP_BASE)), .alpha = V(FP_TEXT_SCRIM) / 1000.0};
    o.text_mix = fp_mix_rules();
    if (ribbon) o.ink = fp_input_hue;
    static const char *const shapes[] = {"\xe2\x96\x8c", "\xe2\x96\x81", "\xe2\x94\x82", "\xe2\xa0\x81"};
    o.caret = (NtCaretOptions){.shape = NT_CARET_GLYPH, .glyph = nt_glyph_text(shapes[V(FP_CURSOR_MODE)]),
                               .alpha = 1, .style = fp_cursor};
    if (V(FP_CURSOR_MODE) == 3)
        o.caret.frames = nt_glyph_pattern("\xe2\xa0\x81\xe2\xa0\x88\xe2\xa0\x90\xe2\xa0\xa0\xe2\xa2\x80\xe2\xa1\x80"
                                          "\xe2\xa0\x84\xe2\xa0\x82", 100000);
    if (fp_appearance)
        /* A prompt-appearance bar replaces the kernel cursor; blinked off, its
         * cell is cleared. */
        o.caret = (NtCaretOptions){.shape = NT_CARET_GLYPH, .glyph = nt_glyph_text("\xe2\x94\x82"),
                                   .color = RGB(0xa3cabeu), .alpha = 1, .blink_us = 600000, .duty = .5,
                                   .erase_hidden = true};
    /* A selection before the caret is tinted after the kernel's text. */
    o.selection = (NtTint){.color = RGB(0x43637fu), .alpha = .8};
    o.selection_above = true;
    o.keys = &keymap;
    o.repaint_us = 16000;
    o.effects = (NtInputEffectOptions){.enabled = true, .paste = NT_PASTE_EACH, .intensity = .65};
    c->options = o;
    NtNodeId slot;
    NtResult r = place(c, fp_ox, row + fp_oy, (uint32_t)V(FP_WIDTH), 1, &slot);
    if (r == NT_RESULT_OK) r = nt_prompt_mount(c->tree, slot, focusable, &c->options, &c->prompt);
    if (r == NT_RESULT_OK) r = publish(c);
    return r == NT_RESULT_OK ? nt_tree_set_focus(c->tree, c->prompt) : r;
}

static NtResult fp_layout_prompt(Catalog *c)
{
    const int32_t w = V(FP_WIDTH), h = V(FP_HEIGHT), f = fp_focus(), x = w > 12 ? 5 : 0;
    const uint32_t fg = (uint32_t)V(FP_FOREGROUND), muted = fp_mix((uint32_t)V(FP_BASE), fg, 420);
    NtResult r = NT_RESULT_OK;
    if (h > 8) {
        r = fp_label(c, x, 2, "NOCTURNE / PROMPT SURFACE", muted);
        if (r == NT_RESULT_OK) r = fp_label(c, x, h - 3, "motion 30 Hz   /   data is event-driven", muted);
    }
    if (r == NT_RESULT_OK && f > 3) r = fp_label(c, x, f - 2, "  leave room for the unexpected.", muted);
    if (r == NT_RESULT_OK && f + 2 < h - 2) r = fp_label(c, x, f + 2, "  a little light. a little mischief.", muted);
    if (r == NT_RESULT_OK) r = fp_mark(c, x, f, ">", (FpInk){FP_INK_HUE, 0, 0, 0});
    return r == NT_RESULT_OK ? fp_prompt(c, f, (uint32_t)(x + 2), (uint32_t)(w - (x + 2) - (w - x - 4)), false) : r;
}

static int32_t fp_selection_x0 = 3;
static FpOrigin fp_modal_origin;
static char fp_number[16], fp_value[16];
static char fp_rule[64 * 4];

static NtResult fp_layout_controls(Catalog *c)
{
    const int32_t w = V(FP_WIDTH), h = V(FP_HEIGHT);
    if (w < 64 || h < 26) return fp_layout_prompt(c);
    const uint32_t fg = (uint32_t)V(FP_FOREGROUND), muted = fp_mix((uint32_t)V(FP_BASE), fg, 520);
    NtResult r = fp_box(c, 1, 1, (uint32_t)w - 2, (uint32_t)h - 2);
    if (r == NT_RESULT_OK) r = fp_label(c, 4, 1, " NOCTURNE / MATERIAL PLAYGROUND ", fg);
    const int32_t split = w / 3;
    static const char *const menu[] = {"Star nursery", "Prompt surfaces", "Liquid chrome", "Field instruments",
                                       "Quiet machinery", "Demoscene"};
    if (r == NT_RESULT_OK) r = fp_label(c, 4, 4, "COLLECTION", muted);
    for (int i = 0; i < 6 && r == NT_RESULT_OK; i++) {
        const int32_t yy = 6 + i * 2;
        if (i == V(FP_SELECTION)) {
            r = fp_field(c, 3, yy, (uint32_t)(split - 1 - 3), 1, fp_selected, &fp_selection_x0);
            if (r == NT_RESULT_OK) r = fp_mark(c, 3, yy, ">", (FpInk){FP_INK_HUE, 0, 0, 0});
        }
        if (r == NT_RESULT_OK) r = fp_label(c, 5, yy, menu[i], i == V(FP_SELECTION) ? fg : muted);
    }
    size_t at = 0;
    for (int32_t yy = 3; yy < h - 7; yy++) at += (size_t)snprintf(fp_rule + at, sizeof(fp_rule) - at, "%s\xe2\x94\x82",
                                                                  yy > 3 ? "\n" : "");
    if (r == NT_RESULT_OK && h - 7 > 3)
        r = fp_text(c, split, 3, 1, (uint32_t)(h - 10), fp_rule, (FpInk){0, 0, fp_mix((uint32_t)V(FP_BASE), fg, 160), 0}, 0);
    const int32_t rx = split + 3, rw = w - rx - 5;
    if (r == NT_RESULT_OK) r = fp_label(c, rx, 4, "SIGNAL / LIVE VALUE", muted);
    snprintf(fp_number, sizeof(fp_number), "%d", fp_clamp(V(FP_VALUE) / 10, 0, 1000000));
    if (r == NT_RESULT_OK) r = fp_label(c, rx + rw - 4, 4, fp_number, fg);
    if (r == NT_RESULT_OK) r = fp_label(c, rx + rw - 1, 4, "%", muted);
    if (r == NT_RESULT_OK) r = fp_bar(c, rx, 6, rw, V(FP_VALUE), 0);
    if (r == NT_RESULT_OK) r = fp_label(c, rx, 9, "HALF-CELL LIGHT RAIL", muted);
    if (r == NT_RESULT_OK) r = fp_bar(c, rx, 11, rw, 780, 1);
    if (h >= 27) {
        if (r == NT_RESULT_OK) r = fp_label(c, rx, 14, "BRAILLE INTERFERENCE / SYNTHETIC", muted);
        fp_graph_at = (FpGraph){rx, 16, rw, h - 24};
        if (r == NT_RESULT_OK && rw >= 1 && h - 24 >= 1)
            r = fp_field(c, rx, 16, (uint32_t)rw, (uint32_t)(h - 24), fp_graph, &fp_graph_at);
    } else if (r == NT_RESULT_OK) r = fp_bar(c, rx, 14, rw, 450, 2);
    if (r == NT_RESULT_OK) r = fp_box(c, 3, h - 6, (uint32_t)w - 6, 3);
    if (r == NT_RESULT_OK) r = fp_mark(c, 5, h - 5, ">", (FpInk){FP_INK_HUE, 0, 0, 0});
    if (r == NT_RESULT_OK) r = fp_prompt(c, h - 5, 7, (uint32_t)(w - 7 - (w - 12)), false);
    if (r == NT_RESULT_OK) r = fp_label(c, 4, h - 2, " immediate data / unhurried light ", muted);
    if (r == NT_RESULT_OK && V(FP_MODAL)) {
        r = fp_field(c, 0, 0, (uint32_t)w, (uint32_t)h, fp_dim, NULL);
        const int32_t mw = w > 64 ? 50 : w - 10, mh = 11, mx = (w - mw) / 2, my = (h - mh) / 2;
        fp_modal_origin = (FpOrigin){mx, my};
        if (r == NT_RESULT_OK) r = fp_field(c, mx, my, (uint32_t)mw, (uint32_t)mh, fp_panel, &fp_modal_origin);
        if (r == NT_RESULT_OK) r = fp_box(c, mx, my, (uint32_t)mw, (uint32_t)mh);
        if (r == NT_RESULT_OK) r = fp_label(c, mx + 3, my + 2, "A SMALL POCKET OF POSSIBILITY", fg);
        if (r == NT_RESULT_OK) r = fp_label(c, mx + 3, my + 4, "Keep the stars. Change everything else.", muted);
        if (r == NT_RESULT_OK) r = fp_bar(c, mx + 3, my + 6, mw - 6, V(FP_VALUE), 2);
        if (r == NT_RESULT_OK)
            r = fp_text(c, mx + 3, my + 8, 35, 1, "[ keep exploring ]        [ close ]", (FpInk){FP_INK_HUE, 0, 0, 0},
                        V(FP_TEXT_SCRIM));
    }
    return r;
}

static NtResult fp_layout_ribbon(Catalog *c)
{
    const int32_t w = V(FP_WIDTH), h = V(FP_HEIGHT);
    const uint32_t muted = fp_mix((uint32_t)V(FP_BASE), (uint32_t)V(FP_FOREGROUND), 480);
    NtResult r = fp_label(c, 4, 2, "CHROMATIC TYPE / PHASE-LOCKED HUES", muted);
    if (r == NT_RESULT_OK) r = fp_prompt(c, h / 2, 2, 2, true);
    if (r == NT_RESULT_OK && h > 12) {
        r = fp_field(c, 4, h - 12, (uint32_t)(w - 8), 12, fp_wave, NULL);
        if (r == NT_RESULT_OK) r = fp_label(c, 4, h - 3, "hue(i,t) = base + i * step + t * speed", muted);
    }
    return r;
}

static NtResult fp_layout_scope(Catalog *c)
{
    const int32_t w = V(FP_WIDTH), h = V(FP_HEIGHT);
    if (w < 8 || h < 8) return NT_RESULT_OK;
    const uint32_t muted = fp_mix((uint32_t)V(FP_BASE), (uint32_t)V(FP_FOREGROUND), 550);
    NtResult r = fp_box(c, 1, 1, (uint32_t)w - 2, (uint32_t)h - 2);
    if (r == NT_RESULT_OK) r = fp_label(c, 4, 1, " FIELD INSTRUMENTS ", muted);
    if (r == NT_RESULT_OK) r = fp_label(c, 4, 3, "synthetic interference / 2 x 4 subcells", muted);
    fp_graph_at = (FpGraph){4, 6, w - 8, h - 13 > 0 ? h - 13 : 1};
    if (r == NT_RESULT_OK) r = fp_field(c, 4, 6, (uint32_t)(w - 8), (uint32_t)fp_graph_at.h, fp_graph, &fp_graph_at);
    if (r == NT_RESULT_OK) r = fp_bar(c, 4, h - 5, w - 8, V(FP_VALUE), 0);
    if (r == NT_RESULT_OK) r = fp_label(c, 4, h - 3, "data /", muted);
    snprintf(fp_value, sizeof(fp_value), "%d", fp_clamp(V(FP_VALUE), 0, 1000000));
    if (r == NT_RESULT_OK)
        r = fp_text(c, 11, h - 3, (uint32_t)strlen(fp_value), 1, fp_value, (FpInk){FP_INK_HUE, 0, 0, 0}, V(FP_TEXT_SCRIM));
    return r;
}

/* A layer: the kernel's rectangle composited over the scene beneath it. */
typedef struct FpLayer { bool on; int32_t x, y, w, h; double fg, bg; bool frame; } FpLayer;
static FpLayer fp_layer;
static bool fp_layer_stars;       /* The layer scene turns stars on over the preset. */
static NtCellStyle fp_scene_cells[MAX_W * MAX_H];
static NtGlyph fp_scene_glyphs[MAX_W * MAX_H];

/* Record the scene beneath the rectangle before the kernel paints. */
static NtResult fp_record(void *user, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    (void)user;
    (void)out;
    const size_t i = (size_t)sample->position.y * MAX_W + (size_t)sample->position.x;
    fp_scene_cells[i] = sample->below.style;
    fp_scene_glyphs[i] = fp_below(sample);
    *keep = false;
    return NT_RESULT_OK;
}
/* The old layer rule: the kernel's paper mixes over the scene's background
 * (and its ink) at the background alpha; a kernel glyph is drawn over that
 * at the foreground alpha, folding the scene glyph's coverage first. */
static NtResult fp_composite(void *user, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    (void)user;
    (void)keep;
    const size_t i = (size_t)sample->position.y * MAX_W + (size_t)sample->position.x;
    const NtCellStyle *scene = &fp_scene_cells[i];
    const NtGlyph *scene_glyph = &fp_scene_glyphs[i];
    const NtRgba paper = sample->below.style.background, ink = sample->below.style.foreground;
    const uint32_t k = scalar_of(sample->below.glyph);
    NtRgba bg = nt_rgba_mix(scene->background, paper, fp_layer.bg, NULL);
    NtRgba fg = scene_glyph->length ? nt_rgba_mix(scene->foreground, paper, fp_layer.bg, NULL) : scene->foreground;
    if (k == ' ' || !sample->below.glyph.count || !(fp_layer.fg > 0)) return fp_put(out, *scene_glyph, fg, bg);
    const double cover = scene_glyph->length ? nt_glyph_ink((NtByteView){scene_glyph->utf8, scene_glyph->length}).coverage : 0;
    bg = nt_rgba_mix(bg, fg, cover, NULL);
    return fp_put(out, fp_below(sample), nt_rgba_mix(bg, ink, fp_layer.fg, NULL), bg);
}

/* Build a preset over the whole screen. Its text is drafted; typed keys
 * follow on the scene clock. */
static NtResult first_prompt(Catalog *c, const char *id, const Step *typed, size_t typed_count, NtTimeUs until)
{
    const FpPreset *preset = NULL;
    for (size_t i = 0; i < sizeof(FP_PRESETS) / sizeof(*FP_PRESETS); ++i)
        if (!strcmp(FP_PRESETS[i].id, id)) preset = &FP_PRESETS[i];
    if (!preset) return NT_RESULT_INVALID_ARGUMENT;
    static const uint32_t palette[8] = {0x654f72, 0x356a6a, 0x735569, 0x817451, 0x654f72, 0x356a6a, 0x735569, 0x817451};
    static const uint32_t stars[8] = {0xb6a4c4, 0x9fb9b0, 0xc7bca7, 0x9cacca, 0xc6a0aa, 0xadbdbb, 0xb6a4c4, 0x9fb9b0};
    memcpy(fp.v, FP_DEFAULTS, sizeof(fp.v));
    memcpy(fp.palette, palette, sizeof(palette));
    memcpy(fp.stars, stars, sizeof(stars));
    V(FP_LAYOUT) = 1;
    for (int i = 0; i < preset->value_count; ++i) V(preset->values[i].index) = preset->values[i].value;
    if (preset->palette_count) {
        memset(fp.palette, 0, sizeof(fp.palette));
        memcpy(fp.palette, preset->palette, (size_t)preset->palette_count * 4);
        V(FP_PALETTE_COUNT) = preset->palette_count;
    }
    if (preset->star_count) {
        memset(fp.stars, 0, sizeof(fp.stars));
        memcpy(fp.stars, preset->stars, (size_t)preset->star_count * 4);
        V(FP_STAR_PALETTE_COUNT) = preset->star_count;
    }
    if (fp_layer_stars) { V(FP_STARS) = 1; V(FP_DENSITY) = 200; }
    V(FP_WIDTH) = fp_layer.on ? fp_layer.w : (int32_t)W;
    V(FP_HEIGHT) = fp_layer.on ? fp_layer.h : (int32_t)H;
    fp_ox = fp_layer.on ? fp_layer.x : 0;
    fp_oy = fp_layer.on ? fp_layer.y : 0;
    NtResult r = NT_RESULT_OK;
    if (fp_layer.on) {
        NtNodeId slot, node;
        const NtShadeViewOptions record = {.shade = fp_record, .context = NULL, .repaint_us = 16000};
        r = place(c, fp_layer.x, fp_layer.y, (uint32_t)fp_layer.w, (uint32_t)fp_layer.h, &slot);
        if (r == NT_RESULT_OK) r = nt_shade_view_mount(c->tree, slot, plain, &record, &node);
    }
    if (r == NT_RESULT_OK) r = fp_field(c, 0, 0, (uint32_t)V(FP_WIDTH), (uint32_t)V(FP_HEIGHT), fp_background, NULL);
    switch (V(FP_LAYOUT)) {
        case 1: if (r == NT_RESULT_OK) r = fp_layout_prompt(c); break;
        case 2: if (r == NT_RESULT_OK) r = fp_layout_controls(c); break;
        case 3: if (r == NT_RESULT_OK) r = fp_layout_ribbon(c); break;
        case 4: if (r == NT_RESULT_OK) r = fp_layout_scope(c); break;
        default: break;
    }
    if (r == NT_RESULT_OK && fp_layer.on) {
        NtNodeId slot, node;
        const NtShadeViewOptions composite = {.shade = fp_composite, .context = NULL, .repaint_us = 16000};
        r = place(c, fp_layer.x, fp_layer.y, (uint32_t)fp_layer.w, (uint32_t)fp_layer.h, &slot);
        if (r == NT_RESULT_OK) r = nt_shade_view_mount(c->tree, slot, plain, &composite, &node);
        if (r == NT_RESULT_OK && fp_layer.frame && fp_layer.w >= 3 && fp_layer.h >= 3) {
            /* The layer's frame: a rounded box in the foreground at 0.9. */
            const NtMixFrameOptions box = {.glyphs = nt_border_glyphs(NT_BORDER_ROUNDED),
                                           .ink = {.color = RGB((uint32_t)V(FP_FOREGROUND) & 0xffffffu), .alpha = .9}};
            r = place(c, fp_layer.x, fp_layer.y, (uint32_t)fp_layer.w, (uint32_t)fp_layer.h, &slot);
            if (r == NT_RESULT_OK) r = nt_mix_frame_mount(c->tree, slot, plain, &box, &node);
        }
    }
    if (r == NT_RESULT_OK && c->prompt.tree) {
        r = nt_prompt_draft(c->tree, c->prompt, (NtByteView){preset->text, strlen(preset->text)}, strlen(preset->text));
        /* The draft emits no weather: drop its records. */
        NtInputEffect ignored[64];
        size_t count = 0;
        while (r == NT_RESULT_OK && (r = nt_prompt_input_effects(c->tree, c->prompt, ignored, 64, &count)) == NT_RESULT_OK &&
               count) {}
    }
    else if (r == NT_RESULT_OK) {
        /* Layouts without an input row still hold the document. */
        r = nt_editor_replace_selection(c->editor, (NtByteView){preset->text, strlen(preset->text)});
    }
    return r == NT_RESULT_OK && c->prompt.tree && typed ? type(c, typed, typed_count, until) : r;
}
#undef V
