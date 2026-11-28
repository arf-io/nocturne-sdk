/* The math the library's sources use. Transcendental functions come from
 * the bundled fdlibm (<nocturne/numeric.h>), so frames are identical on
 * every platform: call nt_sin, nt_cos, nt_tan, nt_atan, nt_atan2, nt_exp,
 * nt_expm1, nt_log, nt_log1p, nt_pow, nt_cbrt and nt_hypot, never the C
 * library's. tools/use_bundled_math.py rewrites sources to these names.
 *
 * Policy for the rest: sqrt, fma, floor, ceil, round, trunc, nearbyint,
 * fmod, remainder, remquo, fabs, fmin, fmax, copysign, frexp, ldexp,
 * scalbn, modf and nextafter stay on <math.h>. IEEE 754 and C99 Annex F
 * define each result exactly, so a conforming C library cannot differ.
 * nearbyint depends on the rounding mode, which the library only changes
 * inside scoped fp_environment_internal.h sections. */
#ifndef NOCTURNE_NT_MATH_H
#define NOCTURNE_NT_MATH_H

#include <nocturne/numeric.h>

#include <math.h>

#endif
