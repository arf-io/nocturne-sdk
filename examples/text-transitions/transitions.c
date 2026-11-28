/* The named transitions: parameters, schedule hook and transform. */
#include "transitions.h"

#include "../camera-sky/source/window_palette_source.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RGB(v) ((NtRgba){(uint8_t)((v) >> 16), (uint8_t)((v) >> 8), (uint8_t)(v), 255})
#define PI 3.14159265358979323846

static const Identity identities[] = {
    {"direct-ink", 0, 0}, {"ink-dissolve", 0, 1}, {"glyph-rain", 0, 2}, {"cipher-resolve", 0, 3},
    {"station-board", 0, 4}, {"ribbon-left", 0, 5}, {"ribbon-right", 0, 6},
    {"travelling-line", 0, 7}, {"satellite-type", 0, 8}, {"star-map-type", 0, 9},
    {"prism-stitch", 0, 10}, {"gravity-loom", 0, 11}, {"scanline-type", 0, 12},
    {"elastic-type", 0, 13}, {"keystep", 0, 14}, {"curtain-type", 0, 15}, {"glyph-fall", 0, 16},
    {"ash-type", 0, 17}, {"instant-ink", 1, 0}, {"velvet-dissolve", 1, 1}, {"skyfall-type", 1, 2},
    {"static-resolve", 1, 3}, {"departure-board", 1, 4}, {"weft-left", 1, 5}, {"weft-right", 1, 6},
    {"rising-ink", 1, 18}, {"falling-ink", 1, 16}, {"ticker-type", 1, 7}, {"iris-type", 1, 19},
    {"constellation-type", 1, 9}, {"prism-weave", 1, 20}, {"ink-tide", 1, 21},
    {"comet-stitch", 1, 22}, {"orbital-type", 1, 8}, {"folded-type", 1, 23}, {"zipper-type", 1, 24},
};
#define IDENTITY_COUNT (sizeof(identities) / sizeof(*identities))

/* The old default materials: OKLCH (.76, .08, hue 290 / 55 / 190 / 290). */
const uint32_t tt_palette[4] = {0xb0a9e1, 0xd9a480, 0x71c2bc, 0xb0a9e1};



Glyph tt_encode(uint32_t c)
{
    Glyph g = {{0}, 0};
    if (c < 0x80) { g.bytes[0] = (char)c; g.count = 1; }
    else if (c < 0x800) { g.bytes[0] = (char)(0xc0 | c >> 6); g.bytes[1] = (char)(0x80 | (c & 63)); g.count = 2; }
    else if (c < 0x10000) {
        g.bytes[0] = (char)(0xe0 | c >> 12); g.bytes[1] = (char)(0x80 | ((c >> 6) & 63));
        g.bytes[2] = (char)(0x80 | (c & 63)); g.count = 3;
    } else {
        g.bytes[0] = (char)(0xf0 | c >> 18); g.bytes[1] = (char)(0x80 | ((c >> 12) & 63));
        g.bytes[2] = (char)(0x80 | ((c >> 6) & 63)); g.bytes[3] = (char)(0x80 | (c & 63)); g.count = 4;
    }
    return g;
}

int tt_decode(const char *s, size_t n, uint32_t *out, int capacity)
{
    const unsigned char *b = (const unsigned char *)s;
    int count = 0;
    for (size_t i = 0; i < n && count < capacity;) {
        uint32_t c = b[i];
        int extra = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : c >= 0xc0 ? 1 : 0;
        c &= extra == 3 ? 7 : extra == 2 ? 15 : extra == 1 ? 31 : 127;
        for (int k = 1; k <= extra && i + k < n; ++k) c = (c << 6) | (b[i + k] & 63);
        out[count++] = c;
        i += 1 + extra;
    }
    return count;
}

/* The old seeded unit: lowbias32 of the seed mixed with a golden index. */
static double rnd(uint32_t seed, uint32_t index)
{
    return nt_hash32(seed ^ ((index + 1) * 0x9e3779b9u)) / 4294967296.0;
}

static double clamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
static double dmin(double a, double b) { return a < b ? a : b; }
static double dmax(double a, double b) { return a > b ? a : b; }
/* The old trigonometry: a 4096-step quarter-billion sine table, linearly
 * interpolated. Every angle in the formulas and the hue shift uses it. */
static int32_t sine_table[4097];

void tt_build_sine_table(void)
{
    for (int i = 0; i <= 4096; ++i) sine_table[i] = (int32_t)lround(sin(2 * PI * i / 4096) * 1073741824.0);
}

static double sind(double degrees)
{
    double p = degrees / 360.0;
    const int64_t whole = (int64_t)p;
    p -= (double)(whole - (p < whole));
    p *= 4096;
    const int i = (int)p;
    return (sine_table[i] + (sine_table[i + 1] - (double)sine_table[i]) * (p - i)) / 1073741824.0;
}

static double cosd(double degrees) { return sind(degrees + 90); }

/* The old hue shift: rotate OKLab a/b by the table angle, then return to
 * sRGB by chroma reduction and linear-light quantization (SDK conversions). */
static NtRgba hue_shift(NtRgba color, double degrees)
{
    if (degrees == 0) return color;
    NtColor lab;
    NtRgba out = color;
    if (nt_color_convert(nt_color_from_rgba(color), NT_COLOR_OKLAB, NT_GAMUT_CLIP, &lab) != NT_RESULT_OK) return out;
    const double a = lab.channel[1], b = lab.channel[2], c = cosd(degrees), s = sind(degrees);
    lab.channel[1] = a * c - b * s;
    lab.channel[2] = a * s + b * c;
    nt_color_to_rgba_quantized(lab, NT_GAMUT_REDUCE_CHROMA, NT_QUANTIZE_LINEAR, &out);
    return out;
}

NtRgba tt_hue_shift(NtRgba color, double degrees) { return hue_shift(color, degrees); }

static double eased(NtEasing easing, double p)
{
    double out = p;
    nt_ease(easing, clamp(p, 0, 1), &out);
    return out;
}

/* Old easing choices: linear ease-in ease-out smooth smoother sine step cubic back bounce.
 * Back uses the run's overshoot. */
static double ease(const Run *q, double p)
{
    static const NtEasing stock[] = {NT_LINEAR, NT_EASE_IN, NT_EASE_OUT, NT_SMOOTH, NT_SMOOTHER,
                                     NT_SINE, NT_STEP_END, NT_CUBIC_IN_OUT, NT_LINEAR, NT_BOUNCE_OUT};
    double out = p;
    if (q->easing == 8) nt_ease_back_out(q->overshoot, clamp(p, 0, 1), &out);
    else out = eased(stock[q->easing], p);
    return out;
}

static int ordered(const Run *q)
{
    const int a = q->identity->algorithm;
    return a == 5 || a == 6 || a == 14;
}

/* Delay and duration in milliseconds, in the old evaluation order. Source
 * paint does not bound a profile run's duration variation. */
static void timing(const Run *q, int i, double *delay, double *duration)
{
    const int paint = q->phase_model == TT_SOURCE_PAINT;
    const int profile = q->identity->profile;
    *delay = q->delay_us / 1000.0 + (uint64_t)(q->rank[i] / q->batch) * q->stagger_us / 1000.0;
    if (!profile && !ordered(q)) *delay += rnd(q->seed, (uint32_t)i + 171) * q->jitter_us / 1000.0;
    if (profile) {
        const double variation = 1 + q->variation * (rnd(q->seed, (uint32_t)i * 7 + 3) * 2 - 1);
        *duration = q->duration_us / 1000.0 * (paint ? variation : dmax(.1, variation));
    } else {
        *duration = q->duration_us / 1000.0 /
            (ordered(q) ? 1 : dmax(.1, 1 + (rnd(q->seed, (uint32_t)i + 227) - .5) * 2 * q->variation));
    }
}

static int point_index(const Run *q, const NtTextEffectSample *sample)
{
    return q->point_at_byte[sample->cluster.source.begin];
}

NtResult tt_schedule(void *context, const NtTextEffectSample *sample, NtTextSlot *slot)
{
    double delay, duration;
    timing(context, point_index(context, sample), &delay, &duration);
    *slot = (NtTextSlot){.start_us = delay * 1000.0, .duration_us = duration > 0 ? duration * 1000.0 : 0};
    return NT_RESULT_OK;
}

static const Glyph *alphabet_at(const Run *q, int index) { return &q->alphabet[index]; }

static void set_glyph(NtTextPose *pose, const Glyph *glyph)
{
    pose->glyph = (NtByteView){glyph->bytes, glyph->count};
}

typedef struct Pose { double x, y, alpha, hue; } Pose;

/* The old canonical pose, relative to the cluster's settled cell. */
static NtResult pose_main(const Run *q, const NtTextEffectSample *sample, NtTextPose *pose)
{
    static Glyph space, rule, ash[4];
    if (!space.count) {
        space = tt_encode(' '); rule = tt_encode(0x2500);
        ash[0] = tt_encode(0xb7); ash[1] = tt_encode(0x2219); ash[2] = tt_encode(0x2801); ash[3] = tt_encode(0x2808);
    }
    const int i = point_index(q, sample), alg = q->identity->algorithm, profile = q->identity->profile;
    const int hide = q->hide, column = sample->cluster.position.x;
    Pose out = {0, 0, 1, profile ? 0 : i * q->hue_spread};
    pose->offset = (NtPoint){0, 0};
    pose->recolor = true;
    pose->color = (NtCellStyle){.foreground = hue_shift(q->ink, out.hue), .background = {0}};
    if (q->points[i] == '\n') {
        pose->opacity = 0;
        return NT_RESULT_OK;
    }
    if (q->ink_fn && (q->local || alg == 0 || sample->phase == NT_FINISHED)) {
        double alpha = 1;
        const NtResult r = q->ink_fn(q->ink_user, q, i, q->start_us + sample->elapsed_us, 0, out.hue, &pose->color.foreground, &alpha);
        if (r != NT_RESULT_OK) return r;
        pose->opacity = clamp((q->local ? 1 : hide ? 0 : 1) * alpha, 0, 1);
        if (q->local || alg == 0 || sample->phase == NT_FINISHED) return NT_RESULT_OK;
    }
    if (q->local || alg == 0 || sample->phase == NT_FINISHED) {
        pose->opacity = q->local ? 1 : hide ? 0 : 1;
        return NT_RESULT_OK;
    }
    const int source = q->phase_model == TT_SOURCE;
    /* age is the old (age - delay): milliseconds since this cluster's start. */
    const double age = sample->age_us / 1000.0, since = dmax(0, age);
    const double raw = sample->progress, p = ease(q, raw), away = hide ? p : 1 - p;
    const double r = rnd(q->seed, profile ? (uint32_t)i * 7 : (uint32_t)i + 811);
    const double b = rnd(q->seed, profile ? (uint32_t)i * 7 + 1 : (uint32_t)i + 1901);
    out.alpha = hide ? 1 - p : p;
    if (profile) {
        const double visibility = hide ? 1 - raw : raw, sign = hide ? 1 : -1;
        out.alpha = visibility;
        switch (alg) {
        case 1: out.alpha = eased(NT_SMOOTH, visibility); break;
        case 2:
            out.x += (r - .5) * q->scatter * away + sind(raw * 180) * (b - .5) * q->wind;
            out.y += sign * q->distance * (.4 + b * .6) * away;
            out.alpha = hide ? dmin(1, (1 - raw) * 2) : dmin(1, raw * 3);
            break;
        case 3:
            if (age >= 0)
                set_glyph(pose, alphabet_at(q, (int)(rnd(q->seed ^ (uint32_t)i,
                    (uint32_t)(since * q->scramble_hz / 1000)) * q->alphabet_count)));
            out.alpha = hide ? 1 - raw : dmin(1, raw * 5);
            break;
        case 4: {
            const uint32_t target_glyph = hide ? ' ' : q->points[i];
            int target = -1, n = q->alphabet_count;
            for (int k = 0; k < n; k++) if (q->alphabet_points[k] == target_glyph) { target = k; break; }
            if (target < 0) { target = n; n++; }
            int total = (int)(sample->span_us / 1000.0 * q->scramble_hz / 1000 + .999999);
            if (total < 1) total = 1;
            const int steps = (int)(since * q->scramble_hz / 1000);
            const int start = ((target - total) % n + n) % n;
            const int index = (start + (steps < total ? steps : total)) % n;
            if (index != q->alphabet_count) set_glyph(pose, alphabet_at(q, index));
            else if (hide) set_glyph(pose, &space);
            out.y += sind(since * q->scramble_hz * .18) * away * .35;
            out.alpha = hide ? 1 - raw : dmin(1, raw * 7);
            break;
        }
        case 5: case 6: out.x += (alg == 5 ? -1 : 1) * q->scatter * away; out.alpha = eased(NT_SMOOTH, visibility); break;
        case 18: case 16:
            out.y += (alg == 18 ? 1 : -1) * q->distance * away * (hide ? -1 : 1);
            out.alpha = eased(NT_SMOOTH, visibility);
            break;
        case 7: out.x += (hide ? -1 : 1) * (q->count + q->scatter) * away; break;
        case 19: out.x = (q->count - 1) * .5 + (column - (q->count - 1) * .5) * (1 - away) - column; break;
        case 9: {
            const double a = r * 360 + away * q->cycles * 360;
            out.x += cosd(a) * q->scatter * away;
            out.y += sind(a) * q->distance * away;
            out.hue = q->hue_spread * away;
            break;
        }
        case 20:
            out.x += sind((i % 3) * 120 + away * 360) * q->scatter * away;
            out.y += (i % 2 ? 1 : -1) * q->distance * away;
            out.hue = (i % 3 - 1) * q->hue_spread * away;
            break;
        case 21:
            out.y += sind(i * .55 * 180 / PI - away * 360) * q->distance * away;
            out.x += q->wind * away;
            break;
        case 22:
            out.x -= q->scatter * away;
            out.y -= sind(raw * 180) * q->distance * (.4 + r * .6);
            out.hue = away * q->hue_spread;
            break;
        case 8:
            out.x += sind(away * q->cycles * 360) * q->scatter * away;
            out.y += cosd(away * q->cycles * 360) * q->distance * away;
            break;
        case 23: out.x += (i % 2 ? 1 : -1) * q->scatter * away; out.y -= q->distance * sind(away * 90); break;
        case 24:
            out.x += (i % 2 ? 1 : -1) * q->scatter * away * .4;
            out.y += (i % 2 ? 1 : -1) * q->distance * away;
            break;
        default: break;
        }
    } else {
        switch (alg) {
        case 2:
            out.x += (r - .5) * q->scatter * 2 * away + sind(raw * 180) * q->wind * (b - .5);
            out.y -= q->distance * (.4 + .6 * b) * away;
            out.alpha = hide ? 1 - p : dmin(1, p * 2);
            break;
        case 16: {
            const double travel = source ? p : hide ? p : 1 - p;
            out.x += (r - .5) * q->scatter * travel + q->wind * travel * travel;
            out.y += q->distance * (.45 + .55 * b) * travel * travel;
            out.alpha = source ? 1 - p : hide ? 1 - p : p;
            break;
        }
        case 3: {
            const uint32_t tick = (uint32_t)(since * q->scramble_hz / 1000);
            set_glyph(pose, alphabet_at(q, (int)(rnd(q->seed ^ ((uint32_t)(i + 1) * 919u), tick) * q->alphabet_count)));
            out.alpha = hide ? 1 - p : dmin(1, p * 4);
            break;
        }
        case 4: {
            const int n = q->alphabet_count, start = (int)(r * n);
            const uint32_t glyph = hide ? ' ' : q->points[i];
            int target = 0;
            for (int k = 0; k < n; k++) if (q->alphabet_points[k] == glyph) { target = k; break; }
            const double steps = n * q->cycles + (target - start + n) % n, pos = start + raw * steps;
            set_glyph(pose, alphabet_at(q, (int)pos % n));
            const double flip = .18 + .82 * fabs(cosd((pos - floor(pos)) * 180));
            out.alpha = (hide ? 1 - p : dmin(1, p * 4)) * (.65 + .35 * flip);
            break;
        }
        case 5: case 6: case 14: out.alpha = age < 0 ? (hide ? 1 : 0) : (hide ? 0 : 1); break;
        case 7: out.x += (hide ? -1 : 1) * (q->width + q->scatter) * away; out.alpha = hide ? 1 - p : dmin(1, p * 3); break;
        case 8: {
            const double a = r * 360 + raw * 360 * q->cycles;
            out.x += cosd(a) * q->scatter * away;
            out.y += sind(a) * q->distance * away * .5;
            out.alpha = hide ? 1 - p : dmin(1, p * 2);
            break;
        }
        case 9:
            out.x += (cosd(r * 360) * q->width * .7 + q->width * .5 - column) * away;
            out.y += sind(r * 360) * q->distance * away;
            out.alpha = hide ? 1 - p : dmin(1, p * 3);
            break;
        case 17: {
            const double travel = source ? p : hide ? p : 1 - p;
            out.x += (r - .5) * q->scatter * travel + sind((travel * 7 + b * 5) * 180 / PI) * travel;
            out.y += -q->distance * travel * (.3 + .7 * b) + q->distance * travel * travel * .8;
            if (travel > .3) set_glyph(pose, &ash[i % 4]);
            out.alpha = source ? 1 - p : hide ? 1 - p : p;
            break;
        }
        case 10:
            out.x += (i % 2 ? -1 : 1) * q->scatter * away;
            out.y += (i % 2 ? 1 : -1) * q->distance * away * .3;
            out.hue += sind(raw * 180) * 80;
            break;
        case 11:
            out.x += sind(raw * 180 * (2 + q->cycles) + r * 360) * q->scatter * away + q->wind * away;
            out.y += (hide ? 1 : -1) * q->distance * (.5 + .5 * b) * (hide ? p * p : 1 - p);
            out.alpha = hide ? 1 - p : dmin(1, p * 2.5);
            break;
        case 12:
            out.x += (i % 2 ? 1 : -1) * 2 * away;
            if (raw < .18) set_glyph(pose, &rule);
            out.alpha = hide ? 1 - p : dmin(1, p * 5);
            break;
        case 13:
            out.y += (hide ? 1 : -1) * q->distance * away + sind(raw * 540) * q->overshoot * q->distance * (1 - raw);
            break;
        case 15:
            out.x += (column < q->width * .5 ? -1 : 1) * q->scatter * away;
            out.alpha = hide ? 1 - p : dmin(1, p * 2);
            break;
        default: break;
        }
    }
    if (sample->phase == NT_DELAYED) {
        if (profile) {
            out.alpha = hide ? 1 : 0;
            if (hide) { out.x = 0; out.y = 0; pose->glyph = sample->cluster.glyph; }
            else if (alg == 4) set_glyph(pose, &space);
        } else if (!hide) out.alpha = 0;
    }
    pose->offset = (NtPoint){out.x, out.y};
    pose->opacity = clamp(out.alpha, 0, 1);
    pose->color.foreground = hue_shift(q->ink, out.hue);
    if (q->ink_fn) {
        double alpha = 1;
        const NtResult r = q->ink_fn(q->ink_user, q, i, q->start_us + sample->elapsed_us, 0, out.hue, &pose->color.foreground, &alpha);
        if (r != NT_RESULT_OK) return r;
        pose->opacity = clamp(pose->opacity * alpha, 0, 1);
    }
    return NT_RESULT_OK;
}

/* A same-time echo of a visible pose, behind its glyph. */
static NtResult pose_echo(const Run *q, const NtTextEffectSample *sample, NtTextPose *pose)
{
    const int alg = q->identity->algorithm, profile = q->identity->profile;
    if ((alg != 2 && alg != 22 && alg != 9 && alg != 8 && alg != 20) || (int)sample->trail > q->trail_length ||
        (profile && sample->phase == NT_FINISHED)) {
        pose->opacity = 0;
        return NT_RESULT_OK;
    }
    const double raw = sample->progress, progress = profile ? ease(q, raw) : raw;
    const double away = q->hide ? progress : 1 - progress, ordinal = sample->trail;
    pose->offset.x -= q->wind * ordinal * .15;
    pose->offset.y -= (q->hide ? 1 : -1) * ordinal * .45;
    pose->opacity = clamp(pose->opacity * away / (ordinal + 2), 0, 1);
    return NT_RESULT_OK;
}

/* ---- Source paint (text_transition.c, phase model source-paint) ----
 * The pose is the old one in screen cells, placed absolutely and floored;
 * the trig is the source series; a profile run is laid out by code point,
 * wrapping at the screen width less ten, three rows a wrap, and drawn only
 * between row 5 and the eighth row from the bottom. Its trails are middle
 * dots drawn in rising order before the glyph, even when invisible. */

double tt_source_sin(double radians)
{
    const double tau = 2 * PI;
    radians -= tau * floor(radians / tau + .5);
    if (radians > PI / 2) radians = PI - radians;
    else if (radians < -PI / 2) radians = -PI - radians;
    double square = radians * radians, term = radians, sum = radians;
    for (int i = 1; i <= 12; i++) { term *= -square / ((2 * i) * (2 * i + 1)); sum += term; }
    return sum;
}

double tt_source_cos(double radians)
{
    const double tau = 2 * PI;
    radians -= tau * floor(radians / tau + .5);
    double sign = 1;
    if (radians > PI / 2) { radians = PI - radians; sign = -1; }
    else if (radians < -PI / 2) { radians = -PI - radians; sign = -1; }
    double square = radians * radians, term = 1, sum = 1;
    for (int i = 1; i <= 12; i++) { term *= -square / ((2 * i - 1) * (2 * i)); sum += term; }
    return sign * sum;
}

static double ssin(double degrees) { return tt_source_sin(degrees * PI / 180); }
static double scos(double degrees) { return tt_source_cos(degrees * PI / 180); }

static double ease_paint(const Run *q, double p)
{
    return q->easing == 5 ? (1 - tt_source_cos(PI * clamp(p, 0, 1))) / 2 : ease(q, p);
}

typedef struct PaintPose { double x, y, alpha, hue; uint32_t glyph; } PaintPose;

static uint32_t paint_glyph(const Run *q, uint32_t g)
{
    return g < 32 || (g >= 127 && g <= 159) ? (q->identity->profile || g == 10 ? 32 : '?') : g;
}

/* canonicalModel with sourcePaint set. */
static PaintPose paint_pose(const Run *q, int i, double age, int reduced)
{
    const int alg = q->identity->algorithm, profile = q->identity->profile, hide = q->hide;
    PaintPose out = {q->x + q->column[i], q->y + q->row[i], 1, 0, q->points[i]};
    if (profile) { out.x = q->x + i; out.y = q->y; }
    double delay, duration;
    timing(q, i, &delay, &duration);
    const double raw = age < delay ? 0 : duration == 0 ? 1 : clamp((age - delay) / duration, 0, 1);
    const double p = ease_paint(q, raw), away = hide ? p : 1 - p;
    if (!profile) out.hue = i * q->hue_spread;
    out.glyph = paint_glyph(q, out.glyph);
    if (q->local || reduced || alg == 0) { out.alpha = q->local ? 1 : hide ? 0 : 1; return out; }
    if (raw >= 1) { out.alpha = hide ? 0 : 1; return out; }
    const double r = rnd(q->seed, profile ? (uint32_t)i * 7 : (uint32_t)i + 811);
    const double b = rnd(q->seed, profile ? (uint32_t)i * 7 + 1 : (uint32_t)i + 1901);
    const double tx = out.x, ty = out.y;
    out.alpha = hide ? 1 - p : p;
    if (profile) {
        const double visibility = hide ? 1 - raw : raw, sign = hide ? 1 : -1;
        out.alpha = visibility;
        switch (alg) {
        case 1: out.alpha = eased(NT_SMOOTH, visibility); break;
        case 2:
            out.x += (r - .5) * q->scatter * away + ssin(raw * 180) * (b - .5) * q->wind;
            out.y += sign * q->distance * (.4 + b * .6) * away;
            out.alpha = hide ? dmin(1, (1 - raw) * 2) : dmin(1, raw * 3);
            break;
        case 3:
            if (age >= delay)
                out.glyph = q->alphabet_points[(int)(rnd(q->seed ^ (uint32_t)i, (uint32_t)((age - delay) * q->scramble_hz / 1000)) * q->alphabet_count)];
            out.alpha = hide ? 1 - raw : dmin(1, raw * 5);
            break;
        case 4: {
            const uint32_t target_glyph = hide ? ' ' : out.glyph;
            int target = -1, n = q->alphabet_count;
            for (int k = 0; k < n; k++) if (q->alphabet_points[k] == target_glyph) { target = k; break; }
            if (target < 0) { target = n; n++; }
            int total = (int)(duration * q->scramble_hz / 1000 + .999999);
            if (total < 1) total = 1;
            const int steps = (int)(dmax(0, age - delay) * q->scramble_hz / 1000), start = ((target - total) % n + n) % n;
            const int index = (start + (steps < total ? steps : total)) % n;
            out.glyph = index == q->alphabet_count ? target_glyph : q->alphabet_points[index];
            out.y += ssin(dmax(0, age - delay) * q->scramble_hz * .18) * away * .35;
            out.alpha = hide ? 1 - raw : dmin(1, raw * 7);
            break;
        }
        case 5: case 6: out.x += (alg == 5 ? -1 : 1) * q->scatter * away; out.alpha = eased(NT_SMOOTH, visibility); break;
        case 18: case 16: out.y += (alg == 18 ? 1 : -1) * q->distance * away * (hide ? -1 : 1); out.alpha = eased(NT_SMOOTH, visibility); break;
        case 7: out.x += (hide ? -1 : 1) * (q->count + q->scatter) * away; break;
        case 19: out.x = q->x + (q->count - 1) * .5 + (i - (q->count - 1) * .5) * (1 - away); break;
        case 9: {
            const double a = r * 360 + away * q->cycles * 360;
            out.x += scos(a) * q->scatter * away;
            out.y += ssin(a) * q->distance * away;
            out.hue = q->hue_spread * away;
            break;
        }
        case 20:
            out.x += ssin((i % 3) * 120 + away * 360) * q->scatter * away;
            out.y += (i % 2 ? 1 : -1) * q->distance * away;
            out.hue = (i % 3 - 1) * q->hue_spread * away;
            break;
        case 21: out.y += ssin(i * .55 * 180 / PI - away * 360) * q->distance * away; out.x += q->wind * away; break;
        case 22:
            out.x -= q->scatter * away;
            out.y -= ssin(raw * 180) * q->distance * (.4 + r * .6);
            out.hue = away * q->hue_spread;
            break;
        case 8:
            out.x += ssin(away * q->cycles * 360) * q->scatter * away;
            out.y += scos(away * q->cycles * 360) * q->distance * away;
            break;
        case 23: out.x += (i % 2 ? 1 : -1) * q->scatter * away; out.y -= q->distance * ssin(away * 90); break;
        case 24: out.x += (i % 2 ? 1 : -1) * q->scatter * away * .4; out.y += (i % 2 ? 1 : -1) * q->distance * away; break;
        default: break;
        }
    } else {
        switch (alg) {
        case 2:
            out.x += (r - .5) * q->scatter * 2 * away + ssin(raw * 180) * q->wind * (b - .5);
            out.y -= q->distance * (.4 + .6 * b) * away;
            out.alpha = hide ? 1 - p : dmin(1, p * 2);
            break;
        case 16:
            out.x += (r - .5) * q->scatter * p + q->wind * p * p;
            out.y += q->distance * (.45 + .55 * b) * p * p;
            out.alpha = 1 - p;
            break;
        case 3: {
            const uint32_t tick = (uint32_t)(dmax(0, age - delay) * q->scramble_hz / 1000);
            out.glyph = q->alphabet_points[(int)(rnd(q->seed ^ ((uint32_t)(i + 1) * 919u), tick) * q->alphabet_count)];
            out.alpha = hide ? 1 - p : dmin(1, p * 4);
            break;
        }
        case 4: {
            const int n = q->alphabet_count, start = (int)(r * n);
            const uint32_t glyph = hide ? ' ' : out.glyph;
            int target = 0;
            for (int k = 0; k < n; k++) if (q->alphabet_points[k] == glyph) { target = k; break; }
            const double steps = n * q->cycles + (target - start + n) % n, pos = start + raw * steps;
            out.glyph = q->alphabet_points[(int)pos % n];
            const double flip = .18 + .82 * fabs(scos((pos - floor(pos)) * 180));
            out.alpha = (hide ? 1 - p : dmin(1, p * 4)) * (.65 + .35 * flip);
            break;
        }
        case 5: case 6: case 14: out.alpha = age < delay ? (hide ? 1 : 0) : (hide ? 0 : 1); break;
        case 7: out.x += (hide ? -1 : 1) * (q->width + q->scatter) * away; out.alpha = hide ? 1 - p : dmin(1, p * 3); break;
        case 8: {
            const double a = r * 360 + raw * 360 * q->cycles;
            out.x += scos(a) * q->scatter * away;
            out.y += ssin(a) * q->distance * away * .5;
            out.alpha = hide ? 1 - p : dmin(1, p * 2);
            break;
        }
        case 9:
            out.x += (scos(r * 360) * q->width * .7 + q->width * .5 - q->column[i]) * away;
            out.y += ssin(r * 360) * q->distance * away;
            out.alpha = hide ? 1 - p : dmin(1, p * 3);
            break;
        case 17: {
            static const uint32_t ash[] = {0xb7, 0x2219, 0x2801, 0x2808};
            out.x += (r - .5) * q->scatter * p + ssin((p * 7 + b * 5) * 180 / PI) * p;
            out.y += -q->distance * p * (.3 + .7 * b) + q->distance * p * p * .8;
            if (p > .3) out.glyph = ash[i % 4];
            out.alpha = 1 - p;
            break;
        }
        case 10:
            out.x += (i % 2 ? -1 : 1) * q->scatter * away;
            out.y += (i % 2 ? 1 : -1) * q->distance * away * .3;
            out.hue += ssin(raw * 180) * 80;
            break;
        case 11:
            out.x += ssin(raw * 180 * (2 + q->cycles) + r * 360) * q->scatter * away + q->wind * away;
            out.y += (hide ? 1 : -1) * q->distance * (.5 + .5 * b) * (hide ? p * p : 1 - p);
            out.alpha = hide ? 1 - p : dmin(1, p * 2.5);
            break;
        case 12: out.x += (i % 2 ? 1 : -1) * 2 * away; if (raw < .18) out.glyph = 0x2500; out.alpha = hide ? 1 - p : dmin(1, p * 5); break;
        case 13: out.y += (hide ? 1 : -1) * q->distance * away + ssin(raw * 540) * q->overshoot * q->distance * (1 - raw); break;
        case 15: out.x += (i % q->width < q->width * .5 ? -1 : 1) * q->scatter * away; out.alpha = hide ? 1 - p : dmin(1, p * 2); break;
        default: break;
        }
    }
    if (age < delay) {
        if (profile) {
            out.alpha = hide ? 1 : 0;
            if (hide) { out.x = tx; out.y = ty; out.glyph = paint_glyph(q, q->points[i]); out.hue = 0; }
            else if (alg == 4) out.glyph = ' ';
        } else if (!hide) out.alpha = 0;
    }
    out.alpha = clamp(out.alpha, 0, 1);
    return out;
}

/* nrTextTrailPose: false when the layer does not exist. */
static int paint_trail(const Run *q, int i, int trail, double age, PaintPose *out)
{
    const int alg = q->identity->algorithm, profile = q->identity->profile;
    if (trail >= q->trail_length || q->local || (alg != 2 && alg != 22 && alg != 9 && alg != 8 && alg != 20)) return 0;
    double delay, duration;
    timing(q, i, &delay, &duration);
    const double raw = age < delay ? 0 : duration == 0 ? 1 : clamp((age - delay) / duration, 0, 1);
    if (profile && raw >= 1) return 0;
    const double progress = profile ? ease(q, raw) : raw, away = q->hide ? progress : 1 - progress;
    *out = paint_pose(q, i, age, 0);
    const int ordinal = trail + 1;
    out->x -= q->wind * ordinal * .15;
    out->y -= (q->hide ? 1 : -1) * ordinal * .45;
    out->alpha = clamp(out->alpha * away / (ordinal + 2), 0, 1);
    return 1;
}

static NtResult source_ink(const Run *q, int index, int64_t now_us, int trail, double hue, NtRgba *color, double *alpha)
{
    if (q->ink_fn) return q->ink_fn(q->ink_user, q, index, now_us, trail, hue, color, alpha);
    uint32_t rgb;
    if (nrWindowPaletteSourceTextInk(.83, .1, index * 13 + (trail ? 0 : (double)(now_us * 12) / 1000000.0) + hue, &rgb))
        return NT_RESULT_INVALID_ARGUMENT;
    *color = RGB(rgb);
    *alpha = 1;
    return NT_RESULT_OK;
}

static NtResult paint_transform(Run *q, const NtTextEffectSample *sample, NtTextPose *pose)
{
    static Glyph dot;
    if (!dot.count) dot = tt_encode(0xb7);
    const int i = point_index(q, sample), reduced = sample->motion == NT_MOTION_REDUCED;
    const double age = (double)sample->elapsed_us / 1000.0;
    PaintPose p;
    pose->opacity = 0;
    pose->stamp = false;
    pose->placed = true;
    if (sample->trail) {
        if (reduced || !q->identity->profile || !paint_trail(q, i, (int)sample->trail - 1, age, &p)) return NT_RESULT_OK;
        p.glyph = 0xb7;
    } else {
        p = paint_pose(q, i, age, reduced);
        if (!(p.alpha > 0)) return NT_RESULT_OK;
    }
    if (q->identity->profile) {
        int wrap = q->screen_columns - 10;
        if (wrap < 10) wrap = 10;
        p.x = p.x - i + i % wrap;
        p.y += (i / wrap) * 3;
        if (p.y < 5 || p.y >= q->screen_rows - 8) return NT_RESULT_OK;
    }
    double alpha = 1;
    NtRgba color;
    const NtResult r = source_ink(q, i, q->start_us + sample->elapsed_us, sample->trail != 0, p.hue, &color, &alpha);
    if (r != NT_RESULT_OK) return r;
    Glyph *shown = sample->trail ? &dot : &q->shown[i];
    if (!sample->trail) *shown = tt_encode(p.glyph);
    pose->glyph = (NtByteView){shown->bytes, shown->count};
    pose->offset = (NtPoint){p.x, p.y};
    pose->opacity = clamp(p.alpha * alpha, 0, 1);
    pose->stamp = true;
    pose->recolor = true;
    pose->color = (NtCellStyle){.foreground = color, .background = {0}};
    return NT_RESULT_OK;
}

NtResult tt_transform(void *context, const NtTextEffectSample *sample, NtTextPose *pose)
{
    Run *q = context;
    if (q->phase_model == TT_SOURCE_PAINT) return paint_transform(q, sample, pose);
    return sample->trail ? pose_echo(context, sample, pose) : pose_main(context, sample, pose);
}

NtTextEffect tt_effect(Run *q)
{
    const int paint = q->phase_model == TT_SOURCE_PAINT;
    return (NtTextEffect){
        .visibility = q->hide ? NT_TEXT_HIDE : NT_TEXT_REVEAL,
        .seed = q->seed,
        .trails = {.count = paint && !q->identity->profile ? 0 : (uint32_t)q->trail_length, .decay = 1,
                   .mode = paint ? NT_TEXT_TRAIL_ECHO_RISING : NT_TEXT_TRAIL_ECHO},
        .transform = tt_transform, .context = q, .schedule_hook = tt_schedule, .transform_all = true,
        .ink = NT_TEXT_INK_FLATTEN, .rounding = paint ? NT_TEXT_ROUND_FLOOR : NT_TEXT_ROUND_HALF_UP,
        .mix = paint ? (NtMixRules){.rounding = NT_MIX_ROUND_WEIGHTED, .flatten = NT_FLATTEN_HALF_BLOCKS} : (NtMixRules){0},
    };
}

void tt_defaults(Run *q, const Identity *identity, uint32_t seed)
{
    memset(q, 0, sizeof(*q));
    const int p = identity->profile;
    q->identity = identity;
    q->x = 8; q->y = 12; q->width = 100; q->duration_us = 1200000; q->batch = 1; q->material = 2;
    q->easing = 3; q->seed = seed;
    q->stagger_us = p ? 28000 : 24000; q->jitter_us = p ? 0 : 360000;
    q->distance = p ? 13 : 18; q->scatter = p ? 8 : 5; q->variation = p ? .55 : .4;
    q->wind = p ? 2 : 1.3; q->cycles = p ? 1.5 : 3; q->overshoot = p ? 1.2 : .2;
    q->scramble_hz = p ? 18 : 24; q->hue_spread = p ? 110 : 10; q->trail_length = p ? 2 : 0;
    const char *a = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    for (; *a; ++a) { q->alphabet_points[q->alphabet_count] = (uint8_t)*a; q->alphabet[q->alphabet_count++] = tt_encode((uint8_t)*a); }
}

const Identity *tt_find_identity(const char *name)
{
    if (!strncmp(name, "text/", 5)) name += 5;
    for (size_t i = 0; i < IDENTITY_COUNT; ++i) if (!strcmp(name, identities[i].name)) return &identities[i];
    return NULL;
}

int tt_set_param(Run *q, const char *key, const char *value)
{
    const double v = atof(value);
    if (!strcmp(key, "text")) {
        snprintf(q->text, sizeof(q->text), "%s", value);
        for (char *s = q->text; (s = strstr(s, "\\n"));) { s[0] = '\n'; memmove(s + 1, s + 2, strlen(s + 2) + 1); }
    } else if (!strcmp(key, "x")) q->x = (int)v;
    else if (!strcmp(key, "y")) q->y = (int)v;
    else if (!strcmp(key, "width")) q->width = (int)v;
    else if (!strcmp(key, "durationMs")) q->duration_us = (uint64_t)(v * 1000);
    else if (!strcmp(key, "staggerMs")) q->stagger_us = (uint64_t)(v * 1000);
    else if (!strcmp(key, "jitterMs")) q->jitter_us = (uint64_t)(v * 1000);
    else if (!strcmp(key, "delayMs")) q->delay_us = (uint64_t)(v * 1000);
    else if (!strcmp(key, "batchSize")) q->batch = (int)v;
    else if (!strcmp(key, "distance")) q->distance = v;
    else if (!strcmp(key, "scatter")) q->scatter = v;
    else if (!strcmp(key, "variation")) q->variation = v;
    else if (!strcmp(key, "wind")) q->wind = v;
    else if (!strcmp(key, "overshoot")) q->overshoot = v;
    else if (!strcmp(key, "cycles")) q->cycles = v;
    else if (!strcmp(key, "scrambleHz")) q->scramble_hz = v;
    else if (!strcmp(key, "hueSpread")) q->hue_spread = v;
    else if (!strcmp(key, "material")) q->material = (int)v;
    else if (!strcmp(key, "seed")) q->seed = (uint32_t)strtoul(value, NULL, 10);
    else if (!strcmp(key, "trailLength")) q->trail_length = (int)v;
    else if (!strcmp(key, "reverseOrder")) q->reverse = !strcmp(value, "true") || v != 0;
    else if (!strcmp(key, "randomOrder")) q->random_order = !strcmp(value, "true") || v != 0;
    else if (!strcmp(key, "phase")) q->hide = !strcmp(value, "hide");
    else if (!strcmp(key, "local")) q->local = !strcmp(value, "true") || v != 0;
    else if (!strcmp(key, "phaseModel")) {
        static const char *models[] = {"canonical", "source", "reverse-show", "source-paint"};
        q->phase_model = -1;
        for (int k = 0; k < 4; ++k) if (!strcmp(value, models[k])) q->phase_model = k;
        if (q->phase_model < 0) return 0;
    } else if (!strcmp(key, "screenWidth")) q->screen_columns = (int)v;
    else if (!strcmp(key, "screenHeight")) q->screen_rows = (int)v;
    else if (!strcmp(key, "startUs")) q->start_us = (int64_t)v;
    else if (!strcmp(key, "alphabet")) {
        q->alphabet_count = tt_decode(value, strlen(value), q->alphabet_points, 256);
        for (int k = 0; k < q->alphabet_count; ++k) q->alphabet[k] = tt_encode(q->alphabet_points[k]);
    } else if (!strcmp(key, "easing")) {
        static const char *names[] = {"linear", "ease-in", "ease-out", "smooth", "smoother", "sine",
                                      "step", "cubic", "back", "bounce"};
        q->easing = -1;
        for (int k = 0; k < 10; ++k) if (!strcmp(value, names[k])) q->easing = k;
        if (q->easing < 0) return 0;
    } else return 0;
    return 1;
}

/* Code-point indices and ranks: a newline takes an index, a stagger slot and a
 * hash input. Positions come from the SDK layout. */
void tt_prepare(Run *q)
{
    q->bytes = strlen(q->text);
    q->count = tt_decode(q->text, q->bytes, q->points, MAX_TEXT);
    for (size_t at = 0, i = 0; at < q->bytes; ++i) {
        const unsigned char c = (unsigned char)q->text[at];
        const size_t n = c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : c >= 0xc0 ? 2 : 1;
        for (size_t k = 0; k < n && at + k <= q->bytes; ++k) q->point_at_byte[at + k] = (int)i;
        at += n;
    }
    for (int i = 0, row = 0, col = 0; i < q->count; ++i) {
        if (col >= q->width) { row++; col = 0; }
        q->column[i] = col;
        q->row[i] = row;
        if (q->points[i] == '\n') { row++; col = 0; } else col++;
    }
    for (int i = 0; i < q->count; ++i) {
        int rank = i;
        if (q->random_order) {
            rank = 0;
            const double key = rnd(q->seed, (uint32_t)i);
            for (int k = 0; k < q->count; ++k) {
                const double other = rnd(q->seed, (uint32_t)k);
                if (other < key || (other == key && k < i)) rank++;
            }
        } else if (q->identity->algorithm == 6) rank = q->count - 1 - rank;
        if (q->reverse) rank = q->count - 1 - rank;
        q->rank[i] = rank;
    }
}
