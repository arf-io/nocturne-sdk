/* The original engine's arithmetic, kept bit-for-bit so the catalog's
 * formulas land on the same cells: a 4096-step interpolated sine table
 * taking degrees, Newton square roots, a series power, the radian series
 * the original window equations use, and OKLab/OKLCh conversions.
 *
 * Every example file takes its deterministic math from this header. The
 * table and series trigonometry, Newton roots, series power, hash, the two
 * interface mixes and the OKLab/OKLCh conversions forward to the SDK
 * (<nocturne/numeric.h>, <nocturne/cell_layer.h>, <nocturne/color.h>) and
 * give the same bits. What stays here has no equal method in the SDK: the
 * compensated sine of the RC2 window equations, the texture path's
 * 24-step root and short series, and the floor and random helpers. */
#ifndef WINDOW_CATALOG_OLD_MATH_H
#define WINDOW_CATALOG_OLD_MATH_H

#include <stdint.h>

#define OLD_PI 3.14159265358979323846

typedef struct Vec3 { double x, y, z; } Vec3;

void old_math_init(void);
double old_floor(double x);
double old_clamp(double v, double lo, double hi);
double old_abs(double x);
double old_sin(double degrees);
double old_cos(double degrees);
double old_sqrt(double v);
double old_pow_positive(double x, double power);
uint32_t old_hash(uint32_t x);
double old_random(uint32_t seed, uint32_t index, uint32_t salt);
double old_source_sin_precise(double radians);
double old_source_sin(double radians);
double old_source_cos(double radians);
/* Texture-path square root and sine/cosine. */
double old_texture_sqrt(double v);
double old_texture_sin(double radians);
double old_texture_cos(double radians);

Vec3 v3(double x, double y, double z);
Vec3 v3_add(Vec3 a, Vec3 b);
Vec3 v3_sub(Vec3 a, Vec3 b);
Vec3 v3_scale(Vec3 a, double b);
double v3_dot(Vec3 a, Vec3 b);
/* Camera basis from yaw, pitch and roll in degrees. */
void old_basis(double yaw, double pitch, double roll, Vec3 *right, Vec3 *up, Vec3 *forward);

/* Byte-wise sRGB mix with +.5 rounding, amount clamped to [0,1], as the
 * texture path computes it: a*(1-t)+b*t. */
uint32_t old_mix(uint32_t a, uint32_t b, double amount);
/* The interface painter's mix: a+(b-a)*t. */
uint32_t old_lerp(uint32_t a, uint32_t b, double amount);
/* The interface painter's reading of a cell's visible background: half
 * blocks average, braille weighs by dot count, a full block is its ink. */
uint32_t old_flattened(uint32_t glyph, uint32_t fg, uint32_t bg);

/* The engine's easing curves: 1 in, 2 out, 3 smoothstep, 4 smootherstep, 5 cosine, 6 step. */
double old_ease(double p, int easing);
/* OKLab to sRGB with chroma reduced into gamut, and fixed-point OKLCh
 * (L and C in millionths, hue in thousandths of a degree). */
uint32_t old_lab_color(double L, double a, double b);
uint32_t old_oklch(int32_t lightness, int32_t chroma, int32_t hue);

#endif
