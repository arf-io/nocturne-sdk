/* Widget looks: the travelling rule hue, the per-segment digit hue, the
 * brightening bar ink and the breathing pulse fill. */
#include <nocturne/widget_look.h>
#include <nocturne/numeric.h>
#include <nocturne/paint_mix.h>

#include <math.h>
#include <string.h>

static const char *const names[] = {"rule-hue", "segment-hue", "bar-ink", "pulse-fill"};
static const char *const descriptions[] = {
    "An OKLCH hue travelling along a rule and with time (a paint hook).",
    "An OKLCH hue for each digit segment, turning with time (a digits ink).",
    "Bars brightening with their level as drawn (a plot ink).",
    "A fill breathing over a widget in its ink or a pattern material (a paint hook).",
};

size_t nt_widget_look_count(void) { return sizeof names / sizeof *names; }

NtResult nt_widget_look_info(size_t index, NtWidgetLookInfo *out)
{
    if (!out) return NT_RESULT_INVALID_ARGUMENT;
    if (index >= nt_widget_look_count()) return NT_RESULT_OUT_OF_RANGE;
    *out = (NtWidgetLookInfo){names[index], descriptions[index]};
    return NT_RESULT_OK;
}

NtResult nt_widget_look_find(const char *name, size_t *index)
{
    if (!name || !index) return NT_RESULT_INVALID_ARGUMENT;
    for (size_t i = 0; i < nt_widget_look_count(); ++i)
        if (!strcmp(name, names[i])) { *index = i; return NT_RESULT_OK; }
    return NT_RESULT_INVALID_ARGUMENT;
}

static const NtMath table = {.source = NT_MATH_TABLE};
static const NtRgbaConversion widget_conversion = {.gamut = NT_GAMUT_REDUCE_CHROMA, .rounding = NT_QUANTIZE_LINEAR,
                                                   .chroma_steps = 16, .math = &table};
static NtRgba rgb(uint32_t v) { return (NtRgba){(uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v, 255}; }

NtRuleHue nt_rule_hue_stock(void)
{
    return (NtRuleHue){.lightness = .70, .chroma = .065, .column_step = 7, .step_us = 20000, .conversion = widget_conversion};
}

NtSegmentHue nt_segment_hue_stock(void)
{
    return (NtSegmentHue){.lightness = .78, .chroma = .11, .segment_step = 47, .slot_step = 90, .step_us = 20000,
                          .conversion = widget_conversion};
}

NtBarInk nt_bar_ink_stock(void) { return (NtBarInk){.ink = rgb(0x71c2bc), .toward = rgb(0xe3e1cb), .share = .3}; }

NtPulseFill nt_pulse_fill_stock(void)
{
    return (NtPulseFill){.color = rgb(0x71c2bc), .base = .2, .amplitude = .15, .scale = 1, .period_us = 1000000, .pattern = NULL,
                         .origin = {0, 0}};
}

static bool unit(double v) { return v >= 0 && v <= 1; }
static bool step(int32_t v) { return v >= -3600 && v <= 3600; }
static bool period(NtTimeUs v) { return v >= 1 && v <= 3600000000u; }

static NtResult oklch(double lightness, double chroma, double hue, NtRgbaConversion conversion, NtRgba *out)
{
    return nt_color_to_rgba_with((NtColor){.space = NT_COLOR_OKLCH, .channel = {lightness, chroma, hue}, .alpha = 1}, conversion, out);
}

NtResult nt_rule_hue_glyph(void *user, NtPaintCell *cell, bool *keep)
{
    (void)keep;
    const NtRuleHue *h = user;
    if (!h || !cell || !unit(h->lightness) || !(h->chroma >= 0 && h->chroma <= .4) || !step(h->column_step) || !period(h->step_us))
        return NT_RESULT_INVALID_ARGUMENT;
    const double hue = (double)(((int64_t)cell->lead.x * h->column_step + (int64_t)(cell->now / h->step_us)) % 360);
    return oklch(h->lightness, h->chroma, hue, h->conversion, &cell->style.foreground);
}

NtResult nt_segment_hue_color(void *user, NtDigitsSegment segment, NtRgba *color)
{
    const NtSegmentHue *h = user;
    if (!h || !color || !unit(h->lightness) || !(h->chroma >= 0 && h->chroma <= .4) || !step(h->segment_step) ||
        !step(h->slot_step) || !period(h->step_us))
        return NT_RESULT_INVALID_ARGUMENT;
    int64_t hue = ((int64_t)segment.segment * h->segment_step + (int64_t)segment.slot * h->slot_step +
                   (int64_t)(segment.now / h->step_us)) % 360;
    if (hue < 0) hue += 360;
    return oklch(h->lightness, h->chroma, (double)hue, h->conversion, color);
}

/* A channel of a mix that a level far past 1 takes past its ends: held at 0 or 255, rounded, before it is a byte. */
static uint8_t channel(double value)
{
    return value <= 0 ? 0 : value >= 255 ? 255 : (uint8_t)(value + .5);
}

NtResult nt_bar_ink_color(void *user, const NtPlotInkAt *at, NtRgba *color)
{
    const NtBarInk *k = user;
    if (!k || !at || !color || !unit(k->share) || !(at->point.y >= -1e9 && at->point.y <= 1e9)) return NT_RESULT_INVALID_ARGUMENT;
    const double amount = at->point.y * k->share;
    const NtRgba a = k->ink, b = k->toward;
    *color = (NtRgba){channel(a.red + (b.red - a.red) * amount), channel(a.green + (b.green - a.green) * amount),
                      channel(a.blue + (b.blue - a.blue) * amount), 255};
    return NT_RESULT_OK;
}

NtResult nt_pulse_fill_paint(void *user, NtPaintContext *paint, NtCellSize size)
{
    const NtPulseFill *s = user;
    if (!s || !paint || !unit(s->base) || !unit(s->amplitude) || s->base + s->amplitude > 1 || !unit(s->scale) ||
        !period(s->period_us) || (s->pattern && !nt_pattern_material_valid(s->pattern)))
        return NT_RESULT_INVALID_ARGUMENT;
    const double phase = (double)(nt_paint_time(paint) % s->period_us) * 360.0 / (double)s->period_us;
    const double alpha = (s->base + s->amplitude * nt_table_sin(phase)) * s->scale;
    static const NtMixOptions tinted = {.ink = NT_MIX_INK_TINTED};
    if (!s->pattern) return nt_paint_mix_fill(paint, (NtCellRect){{0, 0}, size}, (NtRgba){s->color.red, s->color.green, s->color.blue, 255},
                                              alpha, &tinted);
    /* A pattern material breathes cell by cell, sampled at each cell's corner. */
    NtResult r = NT_RESULT_OK;
    for (int32_t y = 0; r == NT_RESULT_OK && y < (int32_t)size.rows; ++y)
        for (int32_t x = 0; r == NT_RESULT_OK && x < (int32_t)size.columns; ++x) {
            NtRgba c;
            r = nt_pattern_material_color(s->pattern, nt_paint_time(paint), (s->origin.x + x) * 256, (s->origin.y + y) * 256, &c);
            if (r == NT_RESULT_OK)
                r = nt_paint_mix_fill(paint, (NtCellRect){{x, y}, {1, 1}}, (NtRgba){c.red, c.green, c.blue, 255}, alpha, &tinted);
        }
    return r;
}

NtPaintHook nt_rule_hue_hook(const NtRuleHue *hue)
{
    return (NtPaintHook){.glyph = nt_rule_hue_glyph, .repaint_us = 20000, .user = (void *)hue};
}

NtDigitsInk nt_segment_hue_ink(const NtSegmentHue *hue)
{
    return (NtDigitsInk){.color = nt_segment_hue_color, .user = (void *)hue, .repaint_us = 20000};
}

NtPlotInk nt_bar_ink(const NtBarInk *ink) { return (NtPlotInk){.color = nt_bar_ink_color, .user = (void *)ink, .repaint_us = 0}; }

NtPaintHook nt_pulse_fill_hook(const NtPulseFill *pulse)
{
    return (NtPaintHook){.after = nt_pulse_fill_paint, .repaint_us = 20000, .user = (void *)pulse};
}
