/* Channel tracks and material hooks. The track and channel arithmetic is
 * written operation for operation, so equal inputs give equal values on
 * every platform. */
#include <nocturne/material.h>

#include "color_internal.h"
#include "paint_internal.h"
#include "paint_material_internal.h"
#include "component_internal.h"
#include "surface_internal.h"

static NtResult animation_status(NtStatus status)
{
    return status == NT_OK ? NT_RESULT_OK : status == NT_OUT_OF_RANGE ?
           NT_RESULT_OUT_OF_RANGE : NT_RESULT_INVALID_ARGUMENT;
}

NtPaintTrack nt_paint_track_constant(double value)
{
    return (NtPaintTrack){.initial = value, .minimum = value, .maximum = value};
}

static bool track_valid(const NtPaintTrack *t)
{
    return t && isfinite(t->initial) && isfinite(t->step) && isfinite(t->rate) &&
           isfinite(t->minimum) && isfinite(t->maximum) &&
           t->boundary >= NT_PAINT_CLAMP && t->boundary <= NT_PAINT_SMOOTH_RANDOM &&
           t->easing >= NT_LINEAR && t->easing <= NT_STEP_END && nt_math_valid(t->math);
}

static uint32_t mix32(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    return x ^ (x >> 16);
}

/* A seeded level in [0, 1) for one integer step of travel. */
static double random_level(uint32_t seed, uint32_t step)
{
    return (mix32(seed ^ (step * 0x9e3779b9u) ^ 0x85ebca6bu) >> 8) / 16777216.0;
}

NtResult nt_paint_track_sample(const NtPaintTrack *t, NtTimeUs elapsed_us, double index, double *out)
{
    if (!out || !track_valid(t) || !isfinite(index)) return NT_RESULT_INVALID_ARGUMENT;
    const double base = t->initial + t->step * index, range = t->maximum - t->minimum;
    if (!isfinite(base) || !isfinite(range)) return NT_RESULT_OUT_OF_RANGE;
    if (range <= 0) {
        *out = t->minimum;
        return NT_RESULT_OK;
    }
    const double travel = t->rate * (double)elapsed_us / (double)(t->period_us ? t->period_us : 1000000);
    double v = (base + travel - t->minimum) / range;
    if (!isfinite(v) || fabs(v) >= 0x1p62) return NT_RESULT_OUT_OF_RANGE;
    if (t->boundary == NT_PAINT_LOOP) {
        v -= floor(v);
    } else if (t->boundary == NT_PAINT_BOUNCE) {
        v -= 2 * floor(v / 2);
        if (v > 1) v = 2 - v;
    } else if (t->boundary == NT_PAINT_RANDOM || t->boundary == NT_PAINT_SMOOTH_RANDOM) {
        const double whole = floor(v), part = v - whole;
        const uint32_t step = (uint32_t)(int64_t)whole;
        v = random_level(t->seed, step);
        if (t->boundary == NT_PAINT_SMOOTH_RANDOM) {
            const double p = part < 0 ? 0 : part > 1 ? 1 : part;
            v += (random_level(t->seed, step + 1) - v) * (p * p * (3 - 2 * p));
        }
    } else {
        v = v < 0 ? 0 : v > 1 ? 1 : v;
    }
    double eased;
    const double p = v < 0 ? 0 : v > 1 ? 1 : v;
    if (t->easing == NT_SINE && t->math) {
        eased = .5 - .5 * nt_math_cos(t->math, p * 180);
        if (!isfinite(eased)) return NT_RESULT_CALLBACK_FAILED;
    } else {
        const NtStatus status = nt_ease(t->easing, p, &eased);
        if (status != NT_OK) return animation_status(status);
    }
    *out = t->minimum + range * eased;
    return NT_RESULT_OK;
}

static double clamp_unit(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

/* Bring channel values into the space's domain, clamped as a byte
 * conversion clamps them. */
static NtColor in_domain(NtColorSpace space, const double v[4], double alpha)
{
    NtColor c = {.space = space, .channel = {v[0], v[1], v[2], v[3]}, .alpha = clamp_unit(alpha)};
    switch (space) {
    case NT_COLOR_SRGB:
    case NT_COLOR_LINEAR_SRGB:
        for (int k = 0; k < 3; ++k) c.channel[k] = clamp_unit(v[k]);
        c.channel[3] = 0;
        break;
    case NT_COLOR_HSL:
    case NT_COLOR_HSV:
        c.channel[1] = clamp_unit(v[1]);
        c.channel[2] = clamp_unit(v[2]);
        c.channel[3] = 0;
        break;
    case NT_COLOR_OKLAB:
        c.channel[0] = clamp_unit(v[0]);
        c.channel[3] = 0;
        break;
    case NT_COLOR_OKLCH:
        c.channel[0] = clamp_unit(v[0]);
        c.channel[1] = v[1] < 0 ? 0 : v[1];
        c.channel[3] = 0;
        break;
    case NT_COLOR_CMYK:
        for (int k = 0; k < 4; ++k) c.channel[k] = clamp_unit(v[k]);
        break;
    }
    return c;
}

NtResult nt_paint_channels_sample(const NtPaintChannels *p, NtPaintSample sample, double index,
                                  NtColor *out)
{
    if (!p || !out || !nt_color_space_valid(p->space) || !isfinite(index) || !isfinite(p->hue_step) ||
        !isfinite(p->stop_spacing) || (p->stop_count && !p->stops) || (p->palette.count && !p->palette.colors) ||
        (sample.motion != NT_MOTION_FULL && sample.motion != NT_MOTION_REDUCED))
        return NT_RESULT_INVALID_ARGUMENT;
    const NtTimeUs time = sample.motion == NT_MOTION_REDUCED ? 0 : sample.elapsed_us;
    const double n = p->per_index ? index : 0;
    double v[4], alpha = 1;
    for (int k = 0; k < 4; ++k) {
        const NtResult result = nt_paint_track_sample(&p->channel[k], time, n, &v[k]);
        if (result != NT_RESULT_OK) return result;
    }
    if (p->alpha) {
        const NtResult result = nt_paint_track_sample(p->alpha, time, n, &alpha);
        if (result != NT_RESULT_OK) return result;
        alpha = clamp_unit(alpha);
    }
    if (p->stop_count) {
        if (p->stop_count > INT32_MAX) return NT_RESULT_OUT_OF_RANGE;
        double phase;
        NtResult result = nt_paint_track_sample(&p->stop_position, time, n, &phase);
        if (result != NT_RESULT_OK) return result;
        phase += n * p->stop_spacing;
        if (!isfinite(phase) || fabs(phase) >= 0x1p62) return NT_RESULT_OUT_OF_RANGE;
        phase -= floor(phase);
        phase *= (double)p->stop_count;
        size_t a = (size_t)phase;
        if (a >= p->stop_count) a = p->stop_count - 1;
        const size_t b = (a + 1) % p->stop_count;
        const double t = phase - (double)a;
        NtColor from, to;
        result = nt_color_convert(p->stops[a], p->space, NT_GAMUT_CLIP, &from);
        if (result == NT_RESULT_OK) result = nt_color_convert(p->stops[b], p->space, NT_GAMUT_CLIP, &to);
        if (result != NT_RESULT_OK) return result;
        for (int k = 0; k < 4; ++k) {
            double d = to.channel[k] - from.channel[k];
            if (k == 2 && p->space == NT_COLOR_OKLCH) {
                while (d > 180) d -= 360;
                while (d < -180) d += 360;
            }
            v[k] = from.channel[k] + d * t;
        }
    }
    if (p->palette.count) {
        if (p->palette.count > INT32_MAX) return NT_RESULT_OUT_OF_RANGE;
        const double count = (double)p->palette.count;
        double f = v[0];
        if (!isfinite(f) || fabs(f) >= 0x1p62) return NT_RESULT_OUT_OF_RANGE;
        f -= count * floor(f / count);
        size_t i = (size_t)f;
        if (i >= p->palette.count) i = p->palette.count - 1;
        NtColor c = nt_color_from_rgba(p->palette.colors[i]);
        c.alpha *= alpha;
        *out = c;
        return NT_RESULT_OK;
    }
    if (p->space == NT_COLOR_OKLCH) v[2] += p->hue_step * n;
    else if (p->space == NT_COLOR_HSL || p->space == NT_COLOR_HSV) v[0] += p->hue_step * n;
    for (int k = 0; k < 4; ++k) if (!isfinite(v[k])) return NT_RESULT_OUT_OF_RANGE;
    *out = in_domain(p->space, v, alpha);
    return NT_RESULT_OK;
}

NtResult nt_paint_sampler_sample(const NtPaintSampler *s, NtPaintSample sample, double index, NtColor *out)
{
    if (!s->sample || !isfinite(index)) return NT_RESULT_INVALID_ARGUMENT;
    if (sample.motion == NT_MOTION_REDUCED) sample.elapsed_us = 0;
    NtColor color;
    const NtResult result = s->sample(s->user, sample, index, &color);
    if (result != NT_RESULT_OK) return NT_RESULT_CALLBACK_FAILED;
    NtColor checked;
    if (nt_color_convert(color, color.space, NT_GAMUT_CLIP, &checked) != NT_RESULT_OK)
        return NT_RESULT_CALLBACK_FAILED;
    *out = checked;
    return NT_RESULT_OK;
}

static NtResult sample_at(const NtMaterialHook *m, const NtPaint *paint, NtCellPoint local, NtTimeUs now,
                          NtMotionPolicy motion, double index, NtRgba *out)
{
    const double bias = m->centers ? .5 : 0;
    const NtPaintSample sample = {.x = (double)m->origin.x + local.x + bias, .y = (double)m->origin.y + local.y + bias,
                                  .elapsed_us = now, .motion = motion};
    return nt_paint_sample_index_rgba(paint, sample, index, m->conversion, out);
}

NtResult nt_material_sample(const NtMaterialHook *m, const NtPaint *paint, NtCellPoint local,
                            NtTimeUs now, NtMotionPolicy motion, NtRgba *out)
{
    if (!m || !paint || !out) return NT_RESULT_INVALID_ARGUMENT;
    return sample_at(m, paint, local, now, motion, m->index, out);
}

static NtRgba fade(NtRgba color, double opacity)
{
    if (opacity > 0 && opacity < 1) color.alpha = (uint8_t)(color.alpha * opacity + .5);
    return color;
}

/* A copy of the painting context whose surface no longer offers writes to
 * this hook, so a mixed write is not offered back to it. */
typedef struct Untapped { NtSurfaceView view; NtPaintContext context; } Untapped;

static bool untapped(const NtMaterialHook *m, Untapped *out)
{
    if (!m->painting) return false;
    out->context = *m->painting;
    out->view = *out->context.surface;
    out->view.tap = NULL;
    out->context.surface = &out->view;
    return true;
}

static double coverage_of(double rule, NtRgba color)
{
    return rule > 0 ? rule : color.alpha / 255.0;
}

static NtRgba opaque(NtRgba color)
{
    color.alpha = 255;
    return color;
}

static bool composed(const NtMaterialHook *m) { return m->ink_composite || m->fill_composite; }

static bool record_valid(const NtMaterialHook *m)
{
    return nt_color_effects_valid(m->ink_effects, m->ink_effect_count) &&
           nt_color_effects_valid(m->fill_effects, m->fill_effect_count) && isfinite(m->index_step) &&
           isfinite(m->fill_index_step) && !(m->mix && composed(m));
}

/* One composite with the cell as the dissolve sample. */
static NtResult compose(const NtCompositeOptions *options, NtRgba backdrop, NtRgba source, NtCellPoint cell, uint32_t columns,
                        NtRgba *out)
{
    if (!options) return nt_rgba_composite(backdrop, source, NULL, out);
    NtCompositeOptions here = *options;
    if (cell.x >= 0 && cell.y >= 0) here.sample_index += (uint64_t)cell.y * columns + (uint64_t)cell.x;
    return nt_rgba_composite(backdrop, source, &here, out);
}

static NtResult material_glyph(void *user, NtPaintCell *cell, bool *keep)
{
    const NtMaterialHook *m = user;
    if (!record_valid(m)) return NT_RESULT_INVALID_ARGUMENT;
    if (m->ink) {
        NtRgba ink;
        const NtResult result = sample_at(m, m->ink, cell->lead, cell->now, cell->motion,
                                          m->index + m->index_step * (double)cell->sequence, &ink);
        if (result != NT_RESULT_OK) return result;
        cell->style.foreground = fade(ink, m->ink_opacity);
    }
    cell->style.foreground = nt_rgba_apply_effects(cell->style.foreground, m->ink_effects, m->ink_effect_count);
    /* A glyph written with a background of its own carries a fill. */
    if (cell->style.background.alpha)
        cell->style.background = nt_rgba_apply_effects(cell->style.background, m->fill_effects, m->fill_effect_count);
    Untapped plain;
    if (!m->mix || cell->columns != 1 || !untapped(m, &plain)) return NT_RESULT_OK;
    *keep = false;
    const NtRgba ink = cell->style.foreground;
    return nt_paint_mix_glyph(&plain.context, cell->lead, cell->glyph, opaque(ink),
                              coverage_of(m->mix->ink_alpha, ink), &m->mix->glyph);
}

static NtResult material_fill(void *user, NtPaintFill *fill, bool *keep)
{
    const NtMaterialHook *m = user;
    if (!record_valid(m)) return NT_RESULT_INVALID_ARGUMENT;
    fill->color = nt_rgba_apply_effects(fill->color, m->fill_effects, m->fill_effect_count);
    Untapped plain;
    if (!m->mix || !untapped(m, &plain)) return NT_RESULT_OK;
    *keep = false;
    if (!fill->color.alpha && !(m->mix->fill_alpha > 0)) return NT_RESULT_OK;
    return nt_paint_mix_fill(&plain.context, fill->bounds, opaque(fill->color),
                             coverage_of(m->mix->fill_alpha, fill->color), &m->mix->fill);
}

/* Every cell the node writes, under a composite: the fill over the cell's
 * background, then the ink over the result. */
static NtResult material_blend(void *user, NtPaintBlend *cell)
{
    const NtMaterialHook *m = user;
    NtRgba background = cell->beneath.background;
    NtResult result = NT_RESULT_OK;
    if (cell->style.background.alpha)
        result = compose(m->fill_composite, background, cell->style.background, cell->lead, cell->assigned.columns, &background);
    if (result != NT_RESULT_OK) return result;
    if (cell->fill) {
        /* The glyph a fill covers takes the same composite, so text and
         * marks beneath show through as the background does. */
        if (cell->glyph.count && cell->style.background.alpha)
            result = compose(m->fill_composite, cell->style.foreground, cell->style.background, cell->lead,
                             cell->assigned.columns, &cell->style.foreground);
    } else
        result = compose(m->ink_composite, background, cell->style.foreground, cell->lead, cell->assigned.columns,
                         &cell->style.foreground);
    if (result != NT_RESULT_OK) return result;
    cell->style.background = background;
    return NT_RESULT_OK;
}

static NtResult material_before(void *user, NtPaintContext *paint, NtCellSize assigned)
{
    NtMaterialHook *m = user;
    if (!record_valid(m)) return NT_RESULT_INVALID_ARGUMENT;
    m->painting = paint;
    if (!m->fill) return NT_RESULT_OK;
    const NtTimeUs now = nt_paint_time(paint);
    const NtMotionPolicy motion = nt_paint_motion(paint);
    for (uint32_t y = 0; y < assigned.rows && y <= INT32_MAX; ++y)
        for (uint32_t x = 0; x < assigned.columns && x <= INT32_MAX; ++x) {
            const NtCellPoint at = {(int32_t)x, (int32_t)y};
            NtRgba color;
            NtResult result = sample_at(m, m->fill, at, now, motion,
                                        m->index + m->fill_index_step * ((double)y * assigned.columns + x), &color);
            if (result != NT_RESULT_OK) return result;
            color = nt_rgba_apply_effects(fade(color, m->fill_opacity), m->fill_effects, m->fill_effect_count);
            if (composed(m)) {
                /* What lies beneath shows through the composite; the result
                 * replaces the cell's background. */
                NtCellView beneath = {0};
                NtRgba backdrop = {0}, ink = {0};
                const bool seen = nt_paint_peek(paint, at, &beneath);
                if (seen) backdrop = beneath.style.background;
                const bool glyph = seen && beneath.glyph.count && beneath.glyph_columns == 1;
                if (glyph) result = compose(m->fill_composite, beneath.style.foreground, color, at, assigned.columns, &ink);
                if (result == NT_RESULT_OK) result = compose(m->fill_composite, backdrop, color, at, assigned.columns, &color);
                if (result == NT_RESULT_OK && color.alpha) result = nt_surface_ground(paint->surface, (NtCellRect){at, {1, 1}}, color, paint->owner);
                /* The glyph beneath shows through the same composite. */
                if (result == NT_RESULT_OK && glyph && ink.alpha == 255)
                    result = nt_paint_glyph(paint, at, beneath.glyph, 1, (NtCellStyle){.foreground = ink, .background = {0}});
            } else
                result = m->mix ? nt_paint_mix_fill(paint, (NtCellRect){at, {1, 1}}, opaque(color),
                                                    coverage_of(m->mix->fill_alpha, color), &m->mix->fill) :
                                  nt_paint_fill(paint, (NtCellRect){at, {1, 1}}, color);
            if (result != NT_RESULT_OK) return result;
        }
    return NT_RESULT_OK;
}

static NtResult material_after(void *user, NtPaintContext *paint, NtCellSize assigned)
{
    (void)paint; (void)assigned;
    ((NtMaterialHook *)user)->painting = NULL;
    return NT_RESULT_OK;
}

NtPaintHook nt_material_hook(NtMaterialHook *material)
{
    NtPaintHook hook = {0};
    if (!material) return hook;
    const bool mixed = material->mix != NULL;
    hook.glyph = material->ink || mixed || material->ink_effect_count || material->fill_effect_count ? material_glyph : NULL;
    hook.fill = mixed || material->fill_effect_count ? material_fill : NULL;
    hook.before = material->fill || mixed || composed(material) ? material_before : NULL;
    hook.after = mixed ? material_after : NULL;
    hook.blend = composed(material) && !mixed ? material_blend : NULL;
    hook.repaint_us = material->repaint_us ? material->repaint_us : 20000;
    hook.user = material;
    return hook;
}
