/* Color effects: a list of adjustments applied to one RGBA color. */
#include <nocturne/color.h>

#include "color_internal.h"
#include "nt_math.h"

#include <string.h>

static bool unit(double v) { return v >= 0 && v <= 1; }

static bool effect_valid(NtColorEffect e)
{
    if (!isfinite(e.amount)) return false;
    switch (e.kind) {
    case NT_EFFECT_INVERT: case NT_EFFECT_OPACITY: case NT_EFFECT_GRAYSCALE: case NT_EFFECT_THRESHOLD: return unit(e.amount);
    case NT_EFFECT_CONTRAST: case NT_EFFECT_SATURATE: case NT_EFFECT_BRIGHTNESS: return e.amount >= 0;
    case NT_EFFECT_GAMMA: return e.amount > 0;
    case NT_EFFECT_POSTERIZE: return e.amount >= 2 && e.amount <= 256;
    case NT_EFFECT_EXPOSURE: return fabs(e.amount) <= 64;
    case NT_EFFECT_HUE: return true;
    }
    return false;
}

bool nt_color_effects_valid(const NtColorEffect *effects, size_t count)
{
    if (!effects && count) return false;
    for (size_t i = 0; i < count; ++i) if (!effect_valid(effects[i])) return false;
    return true;
}

static double clamp(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
static uint8_t byte(double encoded) { return (uint8_t)floor(clamp(encoded) * 255 + .5); }

/* Relative luminance of encoded sRGB bytes, in linear light. */
static double luminance(NtRgba c)
{
    return .2126 * nt_srgb_decode_byte(c.red) + .7152 * nt_srgb_decode_byte(c.green) + .0722 * nt_srgb_decode_byte(c.blue);
}

static NtRgba encoded_map(NtRgba c, NtColorEffect e)
{
    uint8_t *channel[3] = {&c.red, &c.green, &c.blue};
    for (int k = 0; k < 3; ++k) {
        const double v = *channel[k] / 255.0;
        double out = v;
        switch (e.kind) {
        case NT_EFFECT_INVERT: out = v + (1 - 2 * v) * e.amount; break;
        case NT_EFFECT_CONTRAST: out = (v - .5) * e.amount + .5; break;
        case NT_EFFECT_GAMMA: out = v > 0 ? nt_pow(v, 1 / e.amount) : 0; break;
        case NT_EFFECT_BRIGHTNESS: out = v * e.amount; break;
        case NT_EFFECT_POSTERIZE: {
            const double levels = floor(e.amount + .5) - 1;
            out = floor(v * levels + .5) / levels;
            break;
        }
        default: break;
        }
        *channel[k] = byte(out);
    }
    return c;
}

static NtRgba apply(NtRgba c, NtColorEffect e)
{
    switch (e.kind) {
    case NT_EFFECT_INVERT: case NT_EFFECT_CONTRAST: case NT_EFFECT_GAMMA: case NT_EFFECT_BRIGHTNESS: case NT_EFFECT_POSTERIZE:
        return encoded_map(c, e);
    case NT_EFFECT_OPACITY:
        c.alpha = (uint8_t)floor(c.alpha * e.amount + .5);
        return c;
    case NT_EFFECT_GRAYSCALE: {
        const double gray = luminance(c);
        const double lin[3] = {nt_srgb_decode_byte(c.red), nt_srgb_decode_byte(c.green), nt_srgb_decode_byte(c.blue)};
        c.red = nt_srgb_encode_byte(clamp(lin[0] + (gray - lin[0]) * e.amount));
        c.green = nt_srgb_encode_byte(clamp(lin[1] + (gray - lin[1]) * e.amount));
        c.blue = nt_srgb_encode_byte(clamp(lin[2] + (gray - lin[2]) * e.amount));
        return c;
    }
    case NT_EFFECT_EXPOSURE: {
        const double gain = nt_pow(2, e.amount);
        c.red = nt_srgb_encode_byte(clamp(nt_srgb_decode_byte(c.red) * gain));
        c.green = nt_srgb_encode_byte(clamp(nt_srgb_decode_byte(c.green) * gain));
        c.blue = nt_srgb_encode_byte(clamp(nt_srgb_decode_byte(c.blue) * gain));
        return c;
    }
    case NT_EFFECT_THRESHOLD: {
        const uint8_t v = luminance(c) >= e.amount ? 255 : 0;
        return (NtRgba){v, v, v, c.alpha};
    }
    case NT_EFFECT_HUE: {
        NtRgba out;
        return nt_rgba_rotate_hue(c, e.amount, NT_COLOR_OKLCH, NT_GAMUT_CLIP, NT_QUANTIZE_ENCODED, &out) == NT_RESULT_OK ? out : c;
    }
    case NT_EFFECT_SATURATE: {
        NtColor lch;
        NtRgba out;
        if (nt_color_convert(nt_color_from_rgba(c), NT_COLOR_OKLCH, NT_GAMUT_CLIP, &lch) != NT_RESULT_OK) return c;
        lch.channel[1] *= e.amount;
        if (nt_color_to_rgba(lch, NT_GAMUT_CLIP, &out) != NT_RESULT_OK) return c;
        out.alpha = c.alpha;
        return out;
    }
    }
    return c;
}

NtRgba nt_rgba_apply_effects(NtRgba color, const NtColorEffect *effects, size_t count)
{
    if (!nt_color_effects_valid(effects, count)) return color;
    for (size_t i = 0; i < count; ++i) color = apply(color, effects[i]);
    return color;
}

NtResult nt_color_effect_parse(const char *name, NtColorEffectKind *out)
{
    static const char *const names[] = {"invert", "opacity", "grayscale", "exposure", "contrast", "gamma", "posterize",
                                        "threshold", "hue", "saturate", "brightness"};
    if (!name || !out) return NT_RESULT_INVALID_ARGUMENT;
    for (size_t i = 0; i < sizeof names / sizeof *names; ++i)
        if (!strcmp(name, names[i])) {
            *out = (NtColorEffectKind)i;
            return NT_RESULT_OK;
        }
    return NT_RESULT_UNSUPPORTED_CAPABILITY;
}
