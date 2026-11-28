#ifndef CAMERA_SKY_OLD_STARS_H
#define CAMERA_SKY_OLD_STARS_H

#include <nocturne/backdrop.h>

/* far culls by distance; fov and the viewport feed the workbench
 * projection in camera-sky (scenic-art projects through its raster). */
typedef struct OldStars {
    uint32_t seed;
    double far, fov;
    int viewport_columns, viewport_rows;
} OldStars;

/* NtStarfield.star and .look for render.c's starfield; user is OldStars. */
NtResult old_star_cell(void *user, const NtBackdropView *view, int32_t x, int32_t y, int32_t z, uint32_t k, NtStar *out);
NtResult old_star_look(void *user, const NtBackdropView *view, const NtStar *star, double distance, double depth,
                       NtStarLook *out);

#endif
