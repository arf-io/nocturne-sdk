#ifndef NOCTURNE_COLOR_H
#define NOCTURNE_COLOR_H

#include <nocturne/base.h>
#include <nocturne/numeric.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum NtColorSpace {
    NT_COLOR_SRGB,
    NT_COLOR_LINEAR_SRGB,
    NT_COLOR_HSL,
    NT_COLOR_HSV,
    NT_COLOR_OKLAB,
    NT_COLOR_OKLCH,
    NT_COLOR_CMYK
} NtColorSpace;

typedef struct NtColor {
    NtColorSpace space;
    double channel[4];
    double alpha;
} NtColor;

/* Channel order follows the space name. RGB, S/L/V, OK lightness, CMYK,
 * and straight alpha are in [0,1]. Hue is finite degrees modulo 360.
 * OKLab a/b are finite signed values and OKLCH chroma is finite and
 * nonnegative. The fourth channel is used only by CMYK. */

typedef enum NtGamutPolicy {
    NT_GAMUT_CLIP,
    NT_GAMUT_REDUCE_CHROMA,
    NT_GAMUT_REJECT
} NtGamutPolicy;

typedef enum NtHueInterpolation {
    NT_HUE_SHORTER,
    NT_HUE_LONGER,
    NT_HUE_INCREASING,
    NT_HUE_DECREASING
} NtHueInterpolation;

typedef enum NtAlphaInterpolation {
    NT_ALPHA_PREMULTIPLIED,
    NT_ALPHA_STRAIGHT
} NtAlphaInterpolation;

typedef struct NtColorInterpolation {
    NtColorSpace space;
    NtGamutPolicy gamut;
    NtHueInterpolation hue;
    NtAlphaInterpolation alpha;
} NtColorInterpolation;

/* Pure conversion. RGB-based destinations apply the gamut policy to the
 * linear-light RGB intermediate. CMYK uses a device-independent formula.
 * All result-pointer APIs preserve their outputs on error. */
NtResult nt_color_convert(NtColor source, NtColorSpace target, NtGamutPolicy gamut,
                          NtColor *out);
NtColor nt_color_from_rgba(NtRgba rgba);
NtResult nt_color_to_rgba(NtColor source, NtGamutPolicy gamut, NtRgba *out);
/* ENCODED rounds each encoded channel to the nearest byte. LINEAR selects
 * the byte whose decoded value is nearest in linear light, with a tie at a
 * midpoint going to the lower byte. Alpha always rounds directly. */
typedef enum NtQuantize { NT_QUANTIZE_ENCODED, NT_QUANTIZE_LINEAR } NtQuantize;
/* How a color becomes bytes. A zero record is nt_color_to_rgba's rule.
 *   chroma_steps  Bisection steps of REDUCE_CHROMA; zero is 40. Fewer
 *                 steps stop at a slightly lower chroma. */
typedef struct NtRgbaConversion {
    NtGamutPolicy gamut;
    NtQuantize rounding;
    uint8_t chroma_steps;
    const NtMath *math;   /* OKLCH hue to OKLab axes (nt_math_sin, nt_math_cos); NULL is stock. */
} NtRgbaConversion;
NtResult nt_color_to_rgba_with(NtColor source, NtRgbaConversion conversion, NtRgba *out);
/* nt_color_to_rgba_with at the stock chroma steps. */
NtResult nt_color_to_rgba_quantized(NtColor source, NtGamutPolicy gamut, NtQuantize quantize,
                                    NtRgba *out);
/* Rotate hue by finite degrees in HSL or OKLCH (an OKLab a/b rotation),
 * keeping alpha. OKLCH uses lightness clamped to [0,1], the gamut policy
 * and the quantizer; HSL always rounds encoded channels. */
NtResult nt_rgba_rotate_hue(NtRgba color, double degrees, NtColorSpace space, NtGamutPolicy gamut,
                            NtQuantize quantize, NtRgba *out);

/* Both operands convert to interpolation.space. Progress is finite in
 * [0,1]. The result is straight alpha in that space. See the color
 * contract for powerless hue and transparent endpoint behavior. */
NtResult nt_color_mix(NtColor a, NtColor b, double progress,
                      NtColorInterpolation interpolation, NtColor *out);

/* ---- Color effects ------------------------------------------------- */

/* One adjustment of a color. A list applies in order.
 *   INVERT      toward the inverse color; amount 1 is the full inverse.
 *   OPACITY     alpha times amount.
 *   GRAYSCALE   toward the gray of equal luminance; amount 1 is gray.
 *   EXPOSURE    linear light times 2^amount (photographic stops).
 *   CONTRAST    encoded channels away from mid gray; amount 1 is unchanged.
 *   GAMMA       encoded channels raised to 1 / amount; amount 1 is unchanged.
 *   POSTERIZE   amount levels per encoded channel (2 or more, rounded).
 *   THRESHOLD   white where luminance is at least amount, else black.
 *   HUE         hue rotated by amount degrees in OKLCH.
 *   SATURATE    OKLCH chroma times amount.
 *   BRIGHTNESS  encoded channels times amount.
 * Alpha is changed only by OPACITY. Results are clipped to sRGB. */
typedef enum NtColorEffectKind {
    NT_EFFECT_INVERT, NT_EFFECT_OPACITY, NT_EFFECT_GRAYSCALE, NT_EFFECT_EXPOSURE, NT_EFFECT_CONTRAST,
    NT_EFFECT_GAMMA, NT_EFFECT_POSTERIZE, NT_EFFECT_THRESHOLD, NT_EFFECT_HUE, NT_EFFECT_SATURATE,
    NT_EFFECT_BRIGHTNESS
} NtColorEffectKind;
typedef struct NtColorEffect {
    NtColorEffectKind kind;
    double amount;
} NtColorEffect;
/* Amounts must be finite; INVERT, OPACITY, GRAYSCALE and THRESHOLD take 0
 * to 1; CONTRAST, SATURATE and BRIGHTNESS are not negative; GAMMA is
 * positive; POSTERIZE is 2 to 256. An empty list is valid. */
bool nt_color_effects_valid(const NtColorEffect *effects, size_t count);
/* The color after every effect. An invalid list returns the color as given. */
NtRgba nt_rgba_apply_effects(NtRgba color, const NtColorEffect *effects, size_t count);
/* Lowercase names: invert opacity grayscale exposure contrast gamma
 * posterize threshold hue saturate brightness. */
NtResult nt_color_effect_parse(const char *name, NtColorEffectKind *out);

typedef struct NtPaletteView {
    const NtRgba *colors;
    size_t count;
} NtPaletteView;

NtResult nt_palette_lookup(NtPaletteView palette, size_t index, NtRgba *out);

/* Nearest by squared distance in premultiplied linear sRGB plus alpha.
 * Equal distances select the lowest index. */
NtResult nt_palette_nearest(NtPaletteView palette, NtColor source, NtGamutPolicy gamut,
                            size_t *out_index);
/* Nearest by squared distance between the encoded sRGB bytes, alpha
 * ignored, as integer renderers reduce to a palette. Equal distances
 * select the lowest index, so the order of the palette decides ties. */
NtResult nt_palette_nearest_encoded(NtPaletteView palette, NtRgba source, size_t *out_index);

#ifdef __cplusplus
}
#endif
#endif
