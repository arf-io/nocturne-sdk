/* Dot mapping and coverage/fallback policy are informed by native/src/sampling.c,
 * 53191655ec77. Apache-2.0, see LICENSE. */
#include "canvas_internal.h"
#include "color_internal.h"

#include <math.h>
#include <string.h>
#include "nt_math.h"

NtResult nt_sampling_mode_parse(const char *name, NtSamplingMode *out)
{
    if (!name || !out) return NT_RESULT_INVALID_ARGUMENT;
    static const char *const names[] = {"cell", "half-block", "braille", "hybrid"};
    for (unsigned i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        if (!strcmp(name, names[i])) {
            *out = (NtSamplingMode)i;
            return NT_RESULT_OK;
        }
    }
    return NT_RESULT_UNSUPPORTED_CAPABILITY;
}

static NtRgba average_linear(const NtRgba colors[8], unsigned selected)
{
    unsigned count = 0, alpha = 0;
    double linear[3] = {0};
    unsigned encoded[3] = {0}, linear_segment = 7;
    for (unsigned i = 0; i < 8; ++i) {
        if (!(selected & (1u << i))) continue;
        const NtRgba color = colors[i];
        const uint8_t channels[] = {color.red, color.green, color.blue};
        for (unsigned j = 0; j < 3; ++j) {
            if (color.alpha && channels[j] > 10) linear_segment &= ~(1u << j);
            encoded[j] += color.alpha * channels[j];
            linear[j] += color.alpha * nt_srgb_decode_byte(channels[j]);
        }
        alpha += color.alpha;
        ++count;
    }
    if (!alpha) return (NtRgba){0};
    uint8_t rgb[3];
    for (unsigned j = 0; j < 3; ++j) {
        rgb[j] = linear_segment & (1u << j) ? (uint8_t)((encoded[j] + alpha / 2) / alpha) :
                 nt_srgb_encode_byte(linear[j] / alpha);
    }
    return (NtRgba){rgb[0], rgb[1], rgb[2], (uint8_t)((alpha + count / 2) / count)};
}

/* Mean in a perceptual or cylindrical space. Channel 0 or 2 can be a hue,
 * which is averaged on the circle, weighted by the paired chroma or
 * saturation so that a grey sample cannot pull the hue. */
static NtRgba average_space(const NtRgba colors[8], unsigned selected, NtColorSpace space)
{
    const int hue = space == NT_COLOR_OKLCH ? 2 : space == NT_COLOR_HSL ? 0 : -1;
    const int purity = 1; /* OKLCH chroma and HSL saturation. */
    const double radians = 0.017453292519943295769;
    double sum[3] = {0}, sine = 0, cosine = 0;
    unsigned count = 0, alpha = 0;
    for (unsigned i = 0; i < 8; ++i) {
        if (!(selected & (1u << i))) continue;
        ++count;
        const NtRgba color = colors[i];
        if (!color.alpha) continue;
        NtColor converted;
        if (nt_color_convert(nt_color_from_rgba(color), space, NT_GAMUT_CLIP, &converted) != NT_RESULT_OK)
            continue;
        for (int j = 0; j < 3; ++j) if (j != hue) sum[j] += color.alpha * converted.channel[j];
        if (hue >= 0) {
            const double weight = color.alpha * converted.channel[purity];
            sine += weight * nt_sin(converted.channel[hue] * radians);
            cosine += weight * nt_cos(converted.channel[hue] * radians);
        }
        alpha += color.alpha;
    }
    if (!alpha) return (NtRgba){0};
    NtColor mean = {.space = space, .alpha = 1};
    for (int j = 0; j < 3; ++j) if (j != hue) mean.channel[j] = sum[j] / alpha;
    if (hue >= 0) {
        double degrees = sine || cosine ? nt_atan2(sine, cosine) / radians : 0;
        if (degrees < 0) degrees += 360;
        mean.channel[hue] = degrees;
    }
    NtRgba out;
    if (nt_color_to_rgba(mean, NT_GAMUT_CLIP, &out) != NT_RESULT_OK) return average_linear(colors, selected);
    out.alpha = (uint8_t)((alpha + count / 2) / count);
    return out;
}

static NtRgba average(const NtRgba colors[8], unsigned selected, NtSampleAverage rule)
{
    if (rule == NT_AVERAGE_LINEAR) return average_linear(colors, selected);
    if (rule == NT_AVERAGE_OKLAB) return average_space(colors, selected, NT_COLOR_OKLAB);
    if (rule == NT_AVERAGE_OKLCH) return average_space(colors, selected, NT_COLOR_OKLCH);
    if (rule == NT_AVERAGE_HSL) return average_space(colors, selected, NT_COLOR_HSL);
    unsigned count = 0, alpha = 0, encoded[3] = {0};
    NtRgba last = {0};
    for (unsigned i = 0; i < 8; ++i) {
        if (!(selected & (1u << i))) continue;
        const NtRgba color = colors[i];
        encoded[0] += color.alpha * color.red;
        encoded[1] += color.alpha * color.green;
        encoded[2] += color.alpha * color.blue;
        alpha += color.alpha;
        ++count;
        if (color.alpha) last = color;
    }
    if (!alpha) return (NtRgba){0};
    if (rule == NT_AVERAGE_LAST || rule == NT_AVERAGE_NEWEST) return last;
    const unsigned bias = rule == NT_AVERAGE_SRGB ? alpha / 2 : 0;
    return (NtRgba){(uint8_t)((encoded[0] + bias) / alpha), (uint8_t)((encoded[1] + bias) / alpha),
                    (uint8_t)((encoded[2] + bias) / alpha), (uint8_t)((alpha + count / 2) / count)};
}

/* The selected sample drawn last, by stamp; equal stamps keep the later one. */
static NtRgba newest(const NtCellSamples *samples, unsigned selected)
{
    NtRgba color = average((const NtRgba[8]){samples->pixels[0].color, samples->pixels[1].color,
        samples->pixels[2].color, samples->pixels[3].color, samples->pixels[4].color, samples->pixels[5].color,
        samples->pixels[6].color, samples->pixels[7].color}, selected, NT_AVERAGE_LAST);
    uint64_t latest = 0;
    for (unsigned i = 0; i < 8; ++i) {
        const NtCanvasPixel *pixel = &samples->pixels[i];
        if ((selected & (1u << i)) && pixel->color.alpha && pixel->stamp && pixel->stamp >= latest) {
            latest = pixel->stamp;
            color = pixel->color;
        }
    }
    return color;
}

static unsigned contrast_mask(const NtRgba colors[8])
{
    enum { LUMINANCE_SCALE = 25500 };
    uint32_t values[8], sum = 0, deviation = 0;
    for (unsigned i = 0; i < 8; ++i) {
        const NtRgba c = colors[i];
        values[i] = (30u*c.red + 59u*c.green + 11u*c.blue) * c.alpha;
        sum += values[i];
    }
    unsigned mask = 0;
    for (unsigned i = 0; i < 8; ++i) {
        const uint32_t above_mean = 8 * values[i];
        deviation += above_mean > sum ? above_mean - sum : sum - above_mean;
        if (above_mean > sum + 8u * LUMINANCE_SCALE) mask |= 1u << i;
    }
    return deviation > 12u * 8u * LUMINANCE_SCALE && mask != 255 ? mask : 0;
}

static void set_glyph(NtSampledCell *cell, uint32_t scalar)
{
    if (scalar < 128) {
        cell->glyph[0] = (char)scalar;
        cell->glyph_size = 1;
    } else {
        cell->glyph[0] = (char)(0xe0u | (scalar >> 12));
        cell->glyph[1] = (char)(0x80u | ((scalar >> 6) & 0x3fu));
        cell->glyph[2] = (char)(0x80u | (scalar & 0x3fu));
        cell->glyph_size = 3;
    }
}

NtResult nt_cell_sample_rule(const NtCellSamples *samples, NtSampleOptions options, NtCellRule rule_cell,
                             NtSampledCell *out)
{
    const NtSamplingMode mode = options.mode;
    const NtSampleAverage rule = options.average;
    if (!samples || !out || !nt_sampling_valid(mode) || rule < NT_AVERAGE_LINEAR || rule > NT_AVERAGE_NEWEST ||
        rule_cell < NT_CELL_RULE_MEAN || rule_cell > NT_CELL_RULE_BLOCK)
        return NT_RESULT_INVALID_ARGUMENT;
    NtSampledCell cell = {0};
    NtRgba pixels[8];
    unsigned geometry = 0;
    for (unsigned i = 0; i < 8; ++i) {
        const NtCanvasPixel pixel = samples->pixels[i];
        pixels[i] = pixel.color;
        if (pixel.covered) {
            geometry |= 1u << i;
            if (!cell.owner && pixel.color.alpha) cell.owner = pixel.owner;
        }
    }
    unsigned dots = 0;
    if (mode == NT_SAMPLE_BRAILLE || mode == NT_SAMPLE_HYBRID)
        dots = geometry ? geometry : contrast_mask(pixels);
    if (dots) {
        static const unsigned braille_bits[] = {1, 8, 2, 16, 4, 32, 64, 128};
        unsigned braille = 0;
        for (unsigned i = 0; i < 8; ++i) {
            if (dots & (1u << i)) braille |= braille_bits[i];
        }
        set_glyph(&cell, UINT32_C(0x2800) + braille);
        cell.style.foreground = rule == NT_AVERAGE_NEWEST ? newest(samples, dots) : average(pixels, dots, rule);
        cell.style.background = geometry ? average(samples->background, 255, rule) :
                                           average(pixels, 255 ^ dots, rule);
    } else if (mode == NT_SAMPLE_HALF_BLOCK || mode == NT_SAMPLE_HYBRID) {
        set_glyph(&cell, UINT32_C(0x2580));
        cell.style.foreground = average(pixels, 15, rule);
        cell.style.background = average(pixels, 240, rule);
        /* What is clear above is drawn from below: a character without ink would leave the cell to its background. */
        if (!cell.style.foreground.alpha && cell.style.background.alpha) {
            set_glyph(&cell, UINT32_C(0x2584));
            cell.style = (NtCellStyle){.foreground = cell.style.background};
        }
    } else if (mode == NT_SAMPLE_CELL && rule_cell == NT_CELL_RULE_BLOCK && geometry) {
        set_glyph(&cell, UINT32_C(0x2588));
        cell.style.foreground = rule == NT_AVERAGE_NEWEST ? newest(samples, geometry) : average(pixels, geometry, rule);
        cell.style.background = average(samples->background, 255, rule);
    } else {
        set_glyph(&cell, ' ');
        cell.style.background = average(pixels, 255, rule);
    }
    *out = cell;
    return NT_RESULT_OK;
}

NtResult nt_cell_sample_with(const NtCellSamples *samples, NtSampleOptions options, NtSampledCell *out)
{
    return nt_cell_sample_rule(samples, options, NT_CELL_RULE_MEAN, out);
}

NtResult nt_cell_sample(const NtCellSamples *samples, NtSamplingMode mode, NtSampledCell *out)
{
    return nt_cell_sample_with(samples, (NtSampleOptions){.mode = mode, .average = NT_AVERAGE_LINEAR}, out);
}

NtResult nt_frame_write_sampled_cell(NtFrame *frame, NtCellPoint position, const NtSampledCell *cell)
{
    if (!cell->style.foreground.alpha && !cell->style.background.alpha) return NT_RESULT_OK;
    return nt_frame_set_glyph(frame, position, (NtByteView){cell->glyph, cell->glyph_size},
                              1, cell->style, cell->owner);
}

NtResult nt_frame_write_samples(NtFrame *frame, NtCellPoint position, const NtCellSamples *samples,
                                 NtSamplingMode mode)
{
    NtSampledCell cell;
    const NtResult result = nt_cell_sample(samples, mode, &cell);
    return result == NT_RESULT_OK ? nt_frame_write_sampled_cell(frame, position, &cell) : result;
}
