#ifndef NOCTURNE_INTERNAL_SPATIAL_PROJECTION_H
#define NOCTURNE_INTERNAL_SPATIAL_PROJECTION_H

#if defined(__clang__) && !defined(__wasm__)
#pragma STDC FENV_ACCESS ON
#elif defined(_MSC_VER)
#pragma fenv_access(on)
#endif

#include "spatial_internal.h"
#include "spatial_exact_internal.h"

typedef enum NtSpatialPlane {
    NT_SPATIAL_NEAR, NT_SPATIAL_FAR,
    NT_SPATIAL_LEFT, NT_SPATIAL_RIGHT, NT_SPATIAL_BOTTOM, NT_SPATIAL_TOP,
    NT_SPATIAL_WEIGHT_A, NT_SPATIAL_WEIGHT_B, NT_SPATIAL_WEIGHT_C
} NtSpatialPlane;

typedef struct NtSpatialWeights {
    NtSpatialExact value[3];
    NtSpatialExact divisor;
} NtSpatialWeights;

typedef struct NtSpatialScreenBounds {
    NtSpatialScreen minimum, maximum;
    bool empty;
} NtSpatialScreenBounds;

typedef struct NtSpatialScreenRatio {
    NtSpatialScreen numerator, denominator;
} NtSpatialScreenRatio;

/* What plain doubles, with a bound on their error, can say of a triangle under a ray. Where neither miss nor hit is set,
 * or ranged is not, the exact arithmetic has to decide. [low, high] certainly contains the depth of the hit. */
typedef struct NtSpatialEstimate { bool miss, hit, ranged; double low, high; } NtSpatialEstimate;
/* The three weights and their sum in pairs of doubles, each with a bound on its error. */
typedef struct NtSpatialPair { double high, low; } NtSpatialPair;
typedef struct NtSpatialQuick { NtSpatialPair weight[3], divisor; double error[3], divisor_error; } NtSpatialQuick;

NtResult nt_spatial_begin_projection(const NtSpatialProjection *projection, fenv_t *saved);
static inline NtResult nt_spatial_end_projection(const fenv_t *saved, NtResult status)
{
    return nt_finish_standard_fp(saved) ? status : NT_RESULT_OUT_OF_RANGE;
}
bool nt_spatial_screen_finite(NtSpatialScreen screen);
bool nt_spatial_screen_inside(NtSpatialScreen screen);
void nt_spatial_plane_score(const NtSpatialProjection *projection, NtSpatialPlane plane, NtVec3 view,
                             NtSpatialExact *out);
bool nt_spatial_intersect_weights(const NtSpatialExact first[3], const NtSpatialExact second[3],
                                  NtSpatialWeights *out);
void nt_spatial_weighted(const NtSpatialWeights *weights, double a, double b, double c,
                         NtSpatialExact *out);
NtVec3 nt_spatial_weights_value(const NtSpatialWeights *weights);
void nt_spatial_project_vertex(const NtSpatialProjection *projection, const NtSpatialExact *x,
                                const NtSpatialExact *y, const NtSpatialExact *depth,
                                const NtSpatialExact *divisor, NtSpatialProjected *out);
void nt_spatial_clipped_vertex(const NtSpatialProjection *projection, const NtVec3 view[3],
                                const NtSpatialWeights *weights, NtSpatialClipVertex *out);
bool nt_spatial_nearest_weights(const NtSpatialProjection *projection, NtSpatialScreenRatio screen,
                               const NtSpatialPickTriangle *triangles, const NtSpatialScreenBounds *bounds,
                               size_t count, size_t *index, NtSpatialWeights *selected,
                               NtSpatialExact *best_depth);
NtSpatialEstimate nt_spatial_estimate(const NtSpatialProjection *projection, NtSpatialScreenRatio screen,
                                      const NtVec3 view[3]);
/* The exact weights of a triangle under a ray; false when the ray misses it. */
bool nt_spatial_ray_weights(const NtSpatialProjection *projection, NtSpatialScreenRatio screen,
                            const NtVec3 view[3], NtSpatialWeights *weights);
/* False when the numbers are too large or too small for pairs, or the target has no plain double arithmetic. */
bool nt_spatial_quick_weights(const NtSpatialProjection *projection, NtSpatialScreenRatio screen,
                              const NtVec3 view[3], NtSpatialQuick *out);
/* The weighted mean of a, b and c, rounded to nearest: the same double the exact weights give. False, with nothing
 * written, when the error bound leaves more than one double possible. */
bool nt_spatial_quick_mean(const NtSpatialQuick *quick, double a, double b, double c, double *out);
/* Whether a screen position lies outside a triangle's bounds. */
static inline bool nt_spatial_outside(const NtSpatialScreenBounds *bounds, NtSpatialScreen at)
{
    return bounds->empty || at.x < bounds->minimum.x || at.x > bounds->maximum.x ||
           at.y < bounds->minimum.y || at.y > bounds->maximum.y;
}
/* The nearest hit strictly after (floor depth, floor index) in depth then
 * input order. A NULL floor is the plain nearest search. */
bool nt_spatial_nearest_weights_after(const NtSpatialProjection *projection, NtSpatialScreenRatio screen,
                               const NtSpatialPickTriangle *triangles, const NtSpatialScreenBounds *bounds,
                               size_t count, const NtSpatialExact *floor_depth,
                               const NtSpatialExact *floor_divisor, size_t floor_index, size_t *index,
                               NtSpatialWeights *selected, NtSpatialExact *best_depth);
/* The same search over an ascending list of candidate triangle indices. */
bool nt_spatial_nearest_candidate(const NtSpatialProjection *projection, NtSpatialScreenRatio screen,
                               const NtSpatialPickTriangle *triangles, const NtSpatialScreenBounds *bounds,
                               const uint32_t *candidates, size_t count, const NtSpatialExact *floor_depth,
                               const NtSpatialExact *floor_divisor, size_t floor_index, size_t *index,
                               NtSpatialWeights *selected, NtSpatialExact *best_depth);
#endif
