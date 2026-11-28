#include <nocturne/numeric.h>

#include <math.h>
#include <string.h>

#include "math_source_internal.h"
#include "numeric_sine.inc"
#include "nt_math.h"

static const double pi = 3.14159265358979323846;
static const double ln2 = .6931471805599453094;

uint32_t nt_hash32(uint32_t x)
{
    x ^= x >> 16;
    x *= UINT32_C(0x7feb352d);
    x ^= x >> 15;
    x *= UINT32_C(0x846ca68b);
    return x ^ (x >> 16);
}

double nt_table_sin(double degrees)
{
    double phase = degrees/360.0;
    phase -= floor(phase);
    phase *= 4096;
    int index = (int)phase;
    if (index > 4095) index = 4095;
    return (sine_q30[index]+(sine_q30[index+1]-(double)sine_q30[index])*(phase-index))/1073741824.0;
}

double nt_table_cos(double degrees)
{
    return nt_table_sin(degrees+90);
}

double nt_series_sin(double radians)
{
    const double tau = 2*pi;
    radians -= tau*floor(radians/tau+.5);
    if (radians > pi/2) radians = pi-radians;
    else if (radians < -pi/2) radians = -pi-radians;
    double square = radians*radians, term = radians, sum = radians;
    for (int i = 1; i <= 12; ++i) {
        term *= -square/((2*i)*(2*i+1));
        sum += term;
    }
    return sum;
}

double nt_series_cos(double radians)
{
    const double tau = 2*pi;
    radians -= tau*floor(radians/tau+.5);
    double sign = 1;
    if (radians > pi/2) {
        radians = pi-radians;
        sign = -1;
    } else if (radians < -pi/2) {
        radians = -pi-radians;
        sign = -1;
    }
    double square = radians*radians, term = 1, sum = 1;
    for (int i = 1; i <= 12; ++i) {
        term *= -square/((2*i-1)*(2*i));
        sum += term;
    }
    return sign*sum;
}

double nt_series_exp_negative(double x)
{
    if (!(x >= 0)) return NAN;
    if (x > 745) return 0;
    int squares = 0;
    while (x > .125) {
        x *= .5;
        ++squares;
    }
    double value = 1, term = 1;
    for (int i = 1; i <= 20; ++i) {
        term *= -x/i;
        value += term;
    }
    while (squares--) value *= value;
    return value;
}

/* 2*atanh((x-1)/(x+1)) for x in [.75, 1.5]: twenty odd terms. */
static double log_reduced(double x)
{
    double z = (x-1)/(x+1), square = z*z, term = z, sum = z;
    for (int i = 3; i <= 39; i += 2) {
        term *= square;
        sum += term/i;
    }
    return 2*sum;
}

double nt_series_pow(double x, double power)
{
    if (x <= 0) return power == 0 ? 1 : 0;
    if (power == 0 || x == 1) return 1;
    int e = 0;
    while (x < .75) {
        x *= 2;
        --e;
    }
    while (x > 1.5) {
        x *= .5;
        ++e;
    }
    double y = (log_reduced(x)+e*ln2)*power;
    if (y < -700) return 0;
    if (y > 700) y = 700;
    int n = (int)floor(y/ln2+.5);
    double r = y-n*ln2, value = 1, t = 1;
    for (int i = 1; i <= 18; ++i) {
        t *= r/i;
        value += t;
    }
    while (n > 0) {
        value *= 2;
        --n;
    }
    while (n < 0) {
        value *= .5;
        ++n;
    }
    return value;
}

double nt_series_pow_unit(double x, double power)
{
    if (x <= 0) return 0;
    if (x >= 1) return 1;
    int exponent = 0;
    while (x < .75) {
        x *= 2;
        --exponent;
    }
    return nt_series_exp_negative(-power*(log_reduced(x)+exponent*ln2));
}

double nt_newton_sqrt(double v)
{
    if (!(v > 0)) return 0;
    uint64_t bits;
    memcpy(&bits,&v,sizeof(bits));
    bits = (bits >> 1)+UINT64_C(0x1ff8000000000000);
    double r;
    memcpy(&r,&bits,sizeof(r));
    for (int i = 0; i < 7; ++i) r = (r+v/r)*.5;
    return r;
}

bool nt_math_valid(const NtMath *math)
{
    return !math || (math->source >= NT_MATH_STOCK && math->source <= NT_MATH_BUNDLED &&
                     (math->unit == NT_ANGLE_DEGREES || math->unit == NT_ANGLE_RADIANS));
}

double nt_math_sin(const NtMath *math, double degrees)
{
    if (!nt_math_valid(math)) return NAN;
    double out;
    if (math && math->sine) return math->sine(math->user, nt_math_in(math, degrees, NT_ANGLE_DEGREES));
    if (math && nt_math_source_sin(math, degrees, NT_ANGLE_DEGREES, &out)) return out;
    return nt_sin(degrees * 0.017453292519943295769);
}

double nt_math_cos(const NtMath *math, double degrees)
{
    if (!nt_math_valid(math)) return NAN;
    double out;
    if (math && math->cosine) return math->cosine(math->user, nt_math_in(math, degrees, NT_ANGLE_DEGREES));
    if (math && nt_math_source_cos(math, degrees, NT_ANGLE_DEGREES, &out)) return out;
    return nt_cos(degrees * 0.017453292519943295769);
}
