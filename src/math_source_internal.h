/* How a component resolves an NtMath record. A member is called with the
 * angle in the record's unit; a missing member comes from the record's
 * source, and false means the component's own stock. */
#ifndef NOCTURNE_MATH_SOURCE_INTERNAL_H
#define NOCTURNE_MATH_SOURCE_INTERNAL_H

#include <nocturne/numeric.h>

#include <math.h>

#define NT_MATH_PI 3.14159265358979323846

/* An angle in the component's unit as the record's members take it. */
static inline double nt_math_in(const NtMath *m, double angle, NtAngleUnit native)
{
    if (m->unit == native) return angle;
    return native == NT_ANGLE_RADIANS ? angle * 180 / NT_MATH_PI : angle * NT_MATH_PI / 180;
}
/* A member's arc tangent in the component's unit. */
static inline double nt_math_out(const NtMath *m, double angle, NtAngleUnit native)
{
    if (m->unit == native) return angle;
    return native == NT_ANGLE_RADIANS ? angle * NT_MATH_PI / 180 : angle * 180 / NT_MATH_PI;
}
static inline double nt_math_degrees(double angle, NtAngleUnit native)
{
    return native == NT_ANGLE_DEGREES ? angle : angle * 180 / NT_MATH_PI;
}
static inline double nt_math_radians(double angle, NtAngleUnit native)
{
    return native == NT_ANGLE_RADIANS ? angle : angle * 0.017453292519943295769;
}
static inline bool nt_math_source_sin(const NtMath *m, double angle, NtAngleUnit native, double *out)
{
    if (m->source == NT_MATH_TABLE) { *out = nt_table_sin(nt_math_degrees(angle, native)); return true; }
    if (m->source == NT_MATH_BUNDLED) { *out = nt_sin(nt_math_radians(angle, native)); return true; }
    return false;
}
static inline bool nt_math_source_cos(const NtMath *m, double angle, NtAngleUnit native, double *out)
{
    if (m->source == NT_MATH_TABLE) { *out = nt_table_cos(nt_math_degrees(angle, native)); return true; }
    if (m->source == NT_MATH_BUNDLED) { *out = nt_cos(nt_math_radians(angle, native)); return true; }
    return false;
}
static inline bool nt_math_source_atan2(const NtMath *m, double y, double x, NtAngleUnit native, double *out)
{
    if (m->source != NT_MATH_BUNDLED) return false;
    const double radians = nt_atan2(y, x);
    *out = native == NT_ANGLE_RADIANS ? radians : radians * 180 / NT_MATH_PI;
    return true;
}
/* A square root through the record; the stock is the C library's. */
static inline double nt_math_root(const NtMath *m, double value)
{
    return m && m->square_root ? m->square_root(m->user, value) : sqrt(value);
}

#endif
