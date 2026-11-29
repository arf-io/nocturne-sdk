#ifndef CAMERA_SKY_DEFAULT_STARS_H
#define CAMERA_SKY_DEFAULT_STARS_H

#include <nocturne/backdrop.h>

/* far culls by distance; fov and the viewport feed the workbench
 * projection in camera-sky (scenic-art projects through its raster). */
typedef struct DefaultStars {
    uint32_t seed;
    double far, fov;
    int viewport_columns, viewport_rows;
} DefaultStars;

/* NtStarfield.star and .look for render.c's starfield; user is DefaultStars. */
NtResult default_star_cell(void *user, const NtBackdropView *view, int32_t x, int32_t y, int32_t z, uint32_t k, NtStar *out);
NtResult default_star_look(void *user, const NtBackdropView *view, const NtStar *star, double distance, double depth,
                       NtStarLook *out);

#endif
