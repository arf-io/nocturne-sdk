#ifndef NOCTURNE_PAINT_SAMPLE_H
#define NOCTURNE_PAINT_SAMPLE_H

#include <nocturne/animation.h>
#include <nocturne/color.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum NtPaintAddress {
    NT_PAINT_PAD, NT_PAINT_REPEAT, NT_PAINT_REFLECT
} NtPaintAddress;

typedef struct NtGradientStop {
    double position;
    NtColor color;
    NtEasing from_here;
} NtGradientStop;

typedef struct NtGradient {
    const NtGradientStop *stops;
    size_t count;
    NtPaintAddress address;
    NtColorInterpolation interpolation;
} NtGradient;

typedef enum NtPaletteFilter {
    NT_PALETTE_LINEAR, NT_PALETTE_STEP
} NtPaletteFilter;

typedef struct NtPaletteRamp {
    NtPaletteView palette;
    NtPaletteFilter filter;
    NtPaintAddress address;
    NtColorInterpolation interpolation;
    NtEasing easing;
} NtPaletteRamp;

/* Stops are nondecreasing in [0,1]. Equal positions form a hard stop,
 * and the last stop at the position wins. Coordinates are finite. A
 * repeating linear palette includes the last-to-first interval. */
NtResult nt_gradient_sample(const NtGradient *gradient, double coordinate, NtColor *out);
NtResult nt_palette_sample(const NtPaletteRamp *ramp, double coordinate, NtColor *out);

typedef enum NtPaintPattern {
    NT_PAINT_LINEAR,
    NT_PAINT_RADIAL,
    NT_PAINT_CONIC,
    NT_PAINT_WAVE,
    NT_PAINT_PLASMA,
    NT_PAINT_MOIRE,
    NT_PAINT_AURORA,
    NT_PAINT_INTERFERENCE,
    NT_PAINT_CHEVRONS,
    NT_PAINT_DIAMOND,
    NT_PAINT_CHECKER,
    NT_PAINT_UNIFORM
} NtPaintPattern;

typedef enum NtPaintRotation {
    NT_PAINT_FIXED, NT_PAINT_SPIN, NT_PAINT_SWING
} NtPaintRotation;

typedef struct NtPaintField {
    NtPaintPattern pattern;
    double origin_x, origin_y;
    double scale_x, scale_y;
    double angle_degrees;
    NtPaintRotation rotation;
    NtTimeUs rotation_period_us;
    double swing_degrees;
    bool reverse_rotation;
    double phase, wave_amplitude;
    const NtTween *phase_track;
} NtPaintField;

typedef struct NtPaintSample {
    double x, y;
    NtTimeUs elapsed_us;
    NtMotionPolicy motion;
} NtPaintSample;

/* Transform coordinates from the supplied origin to rotated, scaled axes
 * and return the pattern's scalar plus phase. Sampling takes explicit
 * time. Reduced motion samples all animated controls at elapsed time zero. */
NtResult nt_paint_coordinate(const NtPaintField *field, NtPaintSample sample, double *out);

/* A value that moves with time and with the sample index. At elapsed
 * time t and index i the raw value is
 *     initial + step * i + rate * t / period_us
 * and the boundary maps it into [minimum, maximum]:
 *   CLAMP          stops at the ends.
 *   LOOP           wraps from the maximum back to the minimum.
 *   BOUNCE         travels back and forth.
 *   RANDOM         holds a seeded random level for each unit of travel.
 *   SMOOTH_RANDOM  eases between successive random levels.
 * The easing shapes the position inside the range. A period of zero is
 * one second. An empty range (maximum <= minimum) is the minimum, so
 * nt_paint_track_constant(v) is a fixed value. Reduced motion samples at
 * elapsed time zero. */
typedef enum NtPaintBoundary {
    NT_PAINT_CLAMP, NT_PAINT_LOOP, NT_PAINT_BOUNCE, NT_PAINT_RANDOM, NT_PAINT_SMOOTH_RANDOM
} NtPaintBoundary;

typedef struct NtPaintTrack {
    double initial, step, rate;
    double minimum, maximum;
    NtTimeUs period_us;
    NtPaintBoundary boundary;
    NtEasing easing;
    uint32_t seed;
    /* Sine easing's cosine source. NULL eases with nt_ease; a record
     * eases as 0.5 - 0.5 cos(180 p) with nt_math_cos (with NT_MATH_TABLE,
     * the table cosine's exact values). */
    const NtMath *math;
} NtPaintTrack;

NtPaintTrack nt_paint_track_constant(double value);
NtResult nt_paint_track_sample(const NtPaintTrack *track, NtTimeUs elapsed_us, double index, double *out);

/* Color authored as channels in one space, each its own track: the
 * channel material model.
 *   space     Channels follow the space's order (see color.h). Values
 *             outside a channel's domain are clamped before conversion.
 *   alpha     Optional track for straight alpha; NULL is opaque.
 *   per_index When false every sample uses index zero, so one color
 *             covers the whole target; when true the sample's index (which
 *             character or entity) drives each track's step, hue_step and
 *             stop_spacing.
 *   hue_step  Degrees added to the hue of HSL, HSV or OKLCH per index.
 *   stops     Optional cyclic gradient that replaces the channel tracks:
 *             stop_count colors in `space`, equally spaced around a loop.
 *             stop_position (plus index * stop_spacing) picks the place;
 *             its fractional part runs once around. Channels interpolate
 *             linearly, and OKLCH hue takes the shorter arc.
 *   palette   Optional indexed colors: the first channel's value, floored
 *             and wrapped, selects the entry. The result is sRGB.
 * The result stays in `space`; nt_paint_sample_rgba's gamut policy
 * brings OKLab and OKLCH into sRGB (REDUCE_CHROMA keeps lightness and
 * hue). */
typedef struct NtPaintChannels {
    NtColorSpace space;
    NtPaintTrack channel[4];
    const NtPaintTrack *alpha;
    bool per_index;
    double hue_step;
    const NtColor *stops;
    size_t stop_count;
    NtPaintTrack stop_position;
    double stop_spacing;
    NtPaletteView palette;
} NtPaintChannels;

NtResult nt_paint_channels_sample(const NtPaintChannels *paint, NtPaintSample sample, double index,
                                  NtColor *out);

/* A caller formula used wherever a paint is: it returns the color of one
 * sample at one index. The callback must be pure for given arguments; a
 * failure or an invalid color fails the sample with CALLBACK_FAILED. */
typedef struct NtPaintSampler {
    NtResult (*sample)(void *user, NtPaintSample sample, double index, NtColor *out);
    void *user;
} NtPaintSampler;

/* Where a paint is strongest. A sample's distance from the focus is
 * measured in cells by mode: ROW by rows from center_y, COLUMN by columns
 * from center_x, RADIAL from the center with a row counted as two columns,
 * DIAGONAL across the band through the center that falls one row every two
 * columns. Distances beyond `reach` count as reach (zero: no limit). With
 * distance d, the paint's clock runs at (1 - speed_falloff)^d of its rate,
 * and the sampled color keeps (1 - saturation_falloff)^d of its chroma and
 * (1 - brightness_falloff)^d of its lightness, in OKLCH. Falloffs are
 * shares in [0, 1]; all zero, or mode NONE, leaves the paint as it is. */
typedef enum NtPaintFocusMode {
    NT_PAINT_FOCUS_NONE, NT_PAINT_FOCUS_ROW, NT_PAINT_FOCUS_COLUMN, NT_PAINT_FOCUS_RADIAL, NT_PAINT_FOCUS_DIAGONAL
} NtPaintFocusMode;
typedef struct NtPaintFocus {
    NtPaintFocusMode mode;
    double center_x, center_y;
    double speed_falloff, saturation_falloff, brightness_falloff;
    double reach;
} NtPaintFocus;

typedef enum NtPaintKind {
    NT_PAINT_SOLID, NT_PAINT_GRADIENT, NT_PAINT_PALETTE, NT_PAINT_CHANNELS, NT_PAINT_SAMPLER
} NtPaintKind;

typedef struct NtPaint {
    NtPaintKind kind;
    NtPaintField field; /* Used by gradient and palette paint. */
    union {
        NtColor solid;
        NtGradient gradient;
        NtPaletteRamp palette;
        NtPaintChannels channels;
        NtPaintSampler sampler;
    } content;
    double opacity;
    const NtKeyframeTrack *opacity_track; /* Optional normalized factor. */
    NtPaintFocus focus;                   /* Every kind; see NtPaintFocus. */
} NtPaint;

/* Descriptors and all arrays are borrowed through the call. Sampling is
 * allocation-free and stateless. Opacity multiplies straight alpha. All
 * result-pointer APIs preserve outputs on invalid input or overflow. */
NtResult nt_paint_sample(const NtPaint *paint, NtPaintSample sample, NtColor *out);
NtResult nt_paint_sample_rgba(const NtPaint *paint, NtPaintSample sample,
                              NtGamutPolicy gamut, NtRgba *out);
/* The same at a sample index, for per-index channel paint and samplers,
 * converted to bytes by an explicit rule (see color.h). The calls above
 * sample at index zero. */
NtResult nt_paint_sample_index(const NtPaint *paint, NtPaintSample sample, double index, NtColor *out);
NtResult nt_paint_sample_index_rgba(const NtPaint *paint, NtPaintSample sample, double index,
                                    NtRgbaConversion conversion, NtRgba *out);

#ifdef __cplusplus
}
#endif
#endif
