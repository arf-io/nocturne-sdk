/* Support for the bundled fdlibm sources in this directory. Each source
 * keeps its Sun Microsystems notice; NOTICE repeats it. The originals
 * read and wrote the words of a double through pointer aliasing. These
 * helpers copy the bits instead, which is defined behavior for any byte
 * order. fabs, floor, scalbn and sqrt come from the C library: IEEE 754
 * specifies each of them exactly, so they do not vary by platform. */
#ifndef NOCTURNE_FDLIBM_INTERNAL_H
#define NOCTURNE_FDLIBM_INTERNAL_H

#include <nocturne/numeric.h>

#include <float.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#if !defined(FLT_EVAL_METHOD) || FLT_EVAL_METHOD != 0
#error "The bundled math requires FLT_EVAL_METHOD 0 (on 32-bit x86 build with -msse2 -mfpmath=sse)"
#endif

static inline int nt_fdlibm_hi(double x)
{
    uint64_t bits;
    memcpy(&bits, &x, sizeof bits);
    return (int)(int32_t)(uint32_t)(bits >> 32);
}

static inline unsigned nt_fdlibm_lo(double x)
{
    uint64_t bits;
    memcpy(&bits, &x, sizeof bits);
    return (unsigned)(uint32_t)bits;
}

static inline double nt_fdlibm_with_hi(double x, uint32_t hi)
{
    uint64_t bits;
    memcpy(&bits, &x, sizeof bits);
    bits = (bits & UINT64_C(0xffffffff)) | ((uint64_t)hi << 32);
    memcpy(&x, &bits, sizeof bits);
    return x;
}

static inline double nt_fdlibm_with_lo(double x, uint32_t lo)
{
    uint64_t bits;
    memcpy(&bits, &x, sizeof bits);
    bits = (bits & UINT64_C(0xffffffff00000000)) | lo;
    memcpy(&x, &bits, sizeof bits);
    return x;
}

#define NT_HI(x) nt_fdlibm_hi(x)
#define NT_LO(x) nt_fdlibm_lo(x)
#define NT_SET_HI(x, v) ((x) = nt_fdlibm_with_hi((x), (uint32_t)(v)))
#define NT_SET_LO(x, v) ((x) = nt_fdlibm_with_lo((x), (uint32_t)(v)))

double nt_fdlibm_kernel_sin(double x, double y, int iy);
double nt_fdlibm_kernel_cos(double x, double y);
double nt_fdlibm_kernel_tan(double x, double y, int k);
int nt_fdlibm_rem_pio2(double x, double *y);
int nt_fdlibm_kernel_rem_pio2(double *x, double *y, int e0, int nx, int prec, const int *ipio2);

#endif
