#include "spatial_projection_internal.h"

#include <float.h>
#include <math.h>

static void ray_scores(const NtSpatialProjection *projection, const NtVec3 view[3],
                        double numerator, double denominator, bool horizontal, NtSpatialExact out[3])
{
    NtSpatialExact factor, product, slope, scale, position;
    nt_spatial_exact_number(&factor, numerator, 0);
    nt_spatial_exact_number(&product, horizontal ? projection->half_width : projection->half_height, 0);
    nt_spatial_exact_multiply(&slope, &factor, &product);
    nt_spatial_exact_number(&scale, denominator, 0);
    for (unsigned i = 0; i < 3; ++i) {
        nt_spatial_exact_number(&factor, projection->kind == NT_SPATIAL_PERSPECTIVE ? -view[i].z : 1, 0);
        nt_spatial_exact_multiply(&product, &slope, &factor);
        nt_spatial_exact_number(&factor, horizontal ? view[i].x : view[i].y, 0);
        nt_spatial_exact_multiply(&position, &factor, &scale);
        nt_spatial_exact_subtract(&out[i], &position, &product);
    }
}

/* The exact test below decides every hit. This is the same arithmetic in
 * doubles with a bound on its error, used only to leave out candidates the
 * exact test is certain to refuse:
 *
 *   miss    one weight is certainly positive and another certainly
 *           negative, so whichever sign the divisor takes, one normalized
 *           weight is negative, which is the exact test's own reason
 *   range   [low, high] certainly contains the candidate's depth, so one
 *           whose low is beyond another's high is certainly behind it
 *
 * Anything uncertain is reported as neither, and goes to the exact
 * arithmetic. No result depends on this function. */
typedef struct Approximate { bool miss, ranged; double low, high; } Approximate;

static Approximate approximate(const NtSpatialProjection *projection, NtSpatialScreenRatio screen, const NtVec3 view[3])
{
    const double tiny = 4*DBL_EPSILON, least = 1e-290;
    Approximate out = {false,false,0,0};
    double h[3], v[3], eh[3], ev[3], w[3], ew[3];
    const double slope_x = screen.numerator.x*projection->half_width, slope_y = screen.numerator.y*projection->half_height;
    for (unsigned i = 0; i < 3; ++i) {
        const double scale = projection->kind == NT_SPATIAL_PERSPECTIVE ? -view[i].z : 1;
        const double ax = view[i].x*screen.denominator.x, bx = slope_x*scale;
        const double ay = view[i].y*screen.denominator.y, by = slope_y*scale;
        h[i] = ax-bx; eh[i] = tiny*(fabs(ax)+fabs(bx));
        v[i] = ay-by; ev[i] = tiny*(fabs(ay)+fabs(by));
    }
    bool positive = false, negative = false;
    for (unsigned i = 0; i < 3; ++i) {
        const unsigned j = (i+1)%3, k = (i+2)%3;
        const double first = h[j]*v[k], second = h[k]*v[j];
        w[i] = first-second;
        ew[i] = tiny*(fabs(first)+fabs(second)) +
            2*(fabs(h[j])*ev[k]+fabs(v[k])*eh[j]+eh[j]*ev[k]+fabs(h[k])*ev[j]+fabs(v[j])*eh[k]+eh[k]*ev[j]);
        if (!isfinite(w[i]) || !isfinite(ew[i])) return out;
        /* The least keeps products that underflowed out of the decision. */
        positive |= w[i] > ew[i]+least;
        negative |= w[i] < -ew[i]-least;
    }
    if (positive && negative) { out.miss = true; return out; }
    double divisor = 0, e_divisor = 0, depth = 0, e_depth = 0;
    for (unsigned i = 0; i < 3; ++i) {
        const double term = w[i]*-view[i].z;
        divisor += w[i]; e_divisor += ew[i]+tiny*fabs(w[i]);
        depth += term; e_depth += ew[i]*fabs(view[i].z)+2*tiny*fabs(term);
    }
    if (!isfinite(depth) || !isfinite(e_depth) || !(fabs(divisor) > 2*e_divisor+least)) return out;
    double low = INFINITY, high = -INFINITY;
    for (unsigned corner = 0; corner < 4; ++corner) {
        const double q = (depth+(corner&1 ? e_depth : -e_depth))/(divisor+(corner&2 ? e_divisor : -e_divisor));
        low = fmin(low,q); high = fmax(high,q);
    }
    const double slack = tiny*fmax(fabs(low),fabs(high))+least;
    if (!isfinite(low) || !isfinite(high)) return out;
    out.ranged = true; out.low = low-slack; out.high = high+slack;
    return out;
}

static bool ray_weights(const NtSpatialProjection *projection, NtSpatialScreenRatio screen,
                        const NtVec3 view[3], NtSpatialWeights *weights)
{
    NtSpatialExact horizontal[3], vertical[3];
    ray_scores(projection, view, screen.numerator.x, screen.denominator.x, true, horizontal);
    ray_scores(projection, view, screen.numerator.y, screen.denominator.y, false, vertical);
    return nt_spatial_intersect_weights(horizontal, vertical, weights) &&
        !weights->value[0].negative && !weights->value[1].negative && !weights->value[2].negative;
}

static NtSpatialHit hit_value(const NtSpatialPickTriangle *triangle, size_t index,
                               const NtSpatialWeights *weights, const NtSpatialExact *depth)
{
    NtSpatialExact x, y;
    const NtVec3 *view = triangle->view;
    const NtSpatialExact *divisor = &weights->divisor;
    nt_spatial_weighted(weights, view[0].x, view[1].x, view[2].x, &x);
    nt_spatial_weighted(weights, view[0].y, view[1].y, view[2].y, &y);
    const double at = nt_spatial_exact_quotient(depth, divisor);
    return (NtSpatialHit){
        .object_id = triangle->object_id, .primitive_id = triangle->primitive_id,
        .triangle_index = index,
        .view = {nt_spatial_exact_quotient(&x, divisor), nt_spatial_exact_quotient(&y, divisor), -at},
        .weights = nt_spatial_weights_value(weights),
        .depth = at
    };
}

bool nt_spatial_nearest_weights(const NtSpatialProjection *projection, NtSpatialScreenRatio screen,
                               const NtSpatialPickTriangle *triangles, const NtSpatialScreenBounds *bounds,
                               size_t count, size_t *index, NtSpatialWeights *selected,
                               NtSpatialExact *best_depth)
{
    return nt_spatial_nearest_weights_after(projection, screen, triangles, bounds, count, NULL, NULL, 0,
                                            index, selected, best_depth);
}

bool nt_spatial_nearest_weights_after(const NtSpatialProjection *projection, NtSpatialScreenRatio screen,
                               const NtSpatialPickTriangle *triangles, const NtSpatialScreenBounds *bounds,
                               size_t count, const NtSpatialExact *floor_depth,
                               const NtSpatialExact *floor_divisor, size_t floor_index, size_t *index,
                               NtSpatialWeights *selected, NtSpatialExact *best_depth)
{
    return nt_spatial_nearest_candidate(projection, screen, triangles, bounds, NULL, count, floor_depth,
                                        floor_divisor, floor_index, index, selected, best_depth);
}

/* One candidate through the exact test. The nearest wins; of equals, the
 * lowest index, whatever order candidates are considered in. */
static bool consider(const NtSpatialProjection *projection, NtSpatialScreenRatio screen,
                     const NtSpatialPickTriangle *triangles, size_t i, const NtSpatialExact *floor_depth,
                     const NtSpatialExact *floor_divisor, size_t floor_index, bool found, size_t *index,
                     NtSpatialWeights *selected, NtSpatialExact *best_depth)
{
    const NtVec3 *view = triangles[i].view;
    NtSpatialWeights weights;
    if (!ray_weights(projection, screen, view, &weights)) return false;
    NtSpatialExact depth;
    nt_spatial_weighted(&weights, -view[0].z, -view[1].z, -view[2].z, &depth);
    if (nt_spatial_exact_compare_scaled(&depth, &weights.divisor, projection->near_depth) < 0 ||
        nt_spatial_exact_compare_scaled(&depth, &weights.divisor, projection->far_depth) > 0) return false;
    if (floor_depth) {
        const int order = nt_spatial_compare_ratios(&depth, &weights.divisor, floor_depth, floor_divisor);
        if (order < 0 || (!order && i <= floor_index)) return false;
    }
    if (found) {
        const int order = nt_spatial_compare_ratios(&depth, &weights.divisor, best_depth, &selected->divisor);
        if (order > 0 || (!order && i > *index)) return false;
    }
    nt_spatial_exact_copy(best_depth, &depth);
    nt_spatial_exact_copy(&selected->divisor, &weights.divisor);
    for (unsigned j = 0; j < 3; ++j) nt_spatial_exact_copy(&selected->value[j], &weights.value[j]);
    *index = i;
    return true;
}

bool nt_spatial_nearest_candidate(const NtSpatialProjection *projection, NtSpatialScreenRatio screen,
                               const NtSpatialPickTriangle *triangles, const NtSpatialScreenBounds *bounds,
                               const uint32_t *candidates, size_t count, const NtSpatialExact *floor_depth,
                               const NtSpatialExact *floor_divisor, size_t floor_index, size_t *index,
                               NtSpatialWeights *selected, NtSpatialExact *best_depth)
{
    /* The screen bounds and this grid center use the same monotone rounding.
     * The exact ratio is still needed for triangle and depth predicates. */
    const NtSpatialScreen rounded = {.x=screen.numerator.x/screen.denominator.x,
                                      .y=screen.numerator.y/screen.denominator.y};
#define OUTSIDE(i) (bounds && (bounds[i].empty || \
    rounded.x < bounds[i].minimum.x || rounded.x > bounds[i].maximum.x || \
    rounded.y < bounds[i].minimum.y || rounded.y > bounds[i].maximum.y))
    bool found = false;
    /* Whatever is nearest by the estimate goes first, so the rest can be
     * left out as certainly behind it without their exact arithmetic. */
    size_t first = count;
    double best_high = INFINITY, first_high = INFINITY;
    if (count > 1 && !floor_depth)
        for (size_t at = 0; at < count; ++at) {
            const size_t i = candidates ? candidates[at] : at;
            if (OUTSIDE(i)) continue;
            const Approximate estimate = approximate(projection, screen, triangles[i].view);
            if (!estimate.miss && estimate.ranged && estimate.low >= projection->near_depth && estimate.high < first_high) {
                first_high = estimate.high;
                first = at;
            }
        }
    if (first < count) {
        const size_t i = candidates ? candidates[first] : first;
        found = consider(projection, screen, triangles, i, floor_depth, floor_divisor, floor_index, false,
                         index, selected, best_depth);
        if (found) best_high = first_high;
    }
    for (size_t at = 0; at < count; ++at) {
        const size_t i = candidates ? candidates[at] : at;
        if (at == first || OUTSIDE(i)) continue;
        const Approximate estimate = approximate(projection, screen, triangles[i].view);
        if (estimate.miss || (found && estimate.ranged && estimate.low > best_high)) continue;
        if (consider(projection, screen, triangles, i, floor_depth, floor_divisor, floor_index, found,
                     index, selected, best_depth)) {
            found = true;
            best_high = estimate.ranged ? estimate.high : INFINITY;
        }
    }
#undef OUTSIDE
    return found;
}

NtResult nt_spatial_pick(const NtSpatialProjection *projection, NtSpatialScreen screen,
                         const NtSpatialPickTriangle *triangles, size_t count,
                         bool *hit, NtSpatialHit *out)
{
    if (!projection || (count && !triangles) || !hit || !out)
        return NT_RESULT_INVALID_ARGUMENT;
    if (count > SIZE_MAX/sizeof(triangles[0])) return NT_RESULT_OUT_OF_RANGE;
    fenv_t saved;
    const NtResult status = nt_spatial_begin_projection(projection, &saved);
    if (status != NT_RESULT_OK) return status;
    if (!nt_spatial_screen_finite(screen)) return nt_spatial_end_projection(&saved, NT_RESULT_INVALID_ARGUMENT);
    for (size_t i = 0; i < count; ++i)
        for (unsigned j = 0; j < 3; ++j)
            if (!nt_spatial_finite_vec(triangles[i].view[j]))
                return nt_spatial_end_projection(&saved, NT_RESULT_INVALID_ARGUMENT);
    NtSpatialWeights selected;
    NtSpatialExact depth;
    size_t index;
    const NtSpatialScreenRatio ray = {screen,{.x=1,.y=1}};
    const bool found = nt_spatial_screen_inside(screen) &&
        nt_spatial_nearest_weights(projection, ray, triangles, NULL, count, &index, &selected, &depth);
    NtSpatialHit value;
    if (found) value = hit_value(&triangles[index], index, &selected, &depth);
    if (!nt_finish_standard_fp(&saved)) return NT_RESULT_OUT_OF_RANGE;
    *hit = found;
    if (found) *out = value;
    return NT_RESULT_OK;
}
