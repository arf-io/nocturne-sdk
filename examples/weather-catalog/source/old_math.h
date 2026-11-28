#ifndef WEATHER_CATALOG_OLD_MATH_H
#define WEATHER_CATALOG_OLD_MATH_H

#include <nocturne/camera_rig.h>
#include <stdint.h>

double old_floor(double x);
double old_clamp(double v, double lo, double hi);
double old_sin(double degrees);
double old_cos(double degrees);
double old_sqrt(double v);
double old_angle(double y, double x);
double old_ease(double p, int easing);
uint32_t old_hash(uint32_t x);
double old_random(uint32_t seed, uint32_t index, uint32_t axis);
uint32_t old_mix(uint32_t a, uint32_t b, double t);
uint32_t old_lab_color(double L, double a, double b);
uint32_t old_oklch(int32_t lightness, int32_t chroma, int32_t hue);
double old_pow_positive(double x, double power);

/* The eased (legacy) flight and the default projection used the table
 * sine, the polynomial arc tangent and the Newton square root. */
extern const NtMath old_table_math;

#endif
