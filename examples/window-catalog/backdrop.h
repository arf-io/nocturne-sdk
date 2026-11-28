/* The 15 original Window Theatre backdrops: a scalar field over the
 * screen, turned by two axes and drifting with time, looked up in the
 * window palette's ramp, with twinkling stars. Art data of the example. */
#ifndef WINDOW_CATALOG_BACKDROP_H
#define WINDOW_CATALOG_BACKDROP_H

#include "palette.h"

#include <nocturne/backdrop.h>
#include <nocturne/shade.h>

extern const char *const backdrop_styles[15];
int backdrop_style(const char *name);

typedef struct Backdrop {
    int style;
    NtSubcellLayout layout;
    double gradient_screens, gradient_angle, gradient_speed, gradient_phase, pivot_x, pivot_y, axis_pitch;
    double rotation_speed, second_axis_speed, star_density;
    uint64_t now_us;
    const Palette *palette;
    uint32_t paper, ink;
    NtSubcellPaint paint;
    char star[4];
} Backdrop;

/* Original defaults at application time zero. */
Backdrop backdrop_defaults(int style, const Palette *palette, const PaletteConfig *config);
double backdrop_field(const Backdrop *b, double nx, double ny);
/* An NtCellShade: subcell-sampled field, then stars. Context is a Backdrop. */
NtResult backdrop_shade(void *context, const NtShadeSample *sample, NtShadeCell *out, bool *keep);
/* Warp: the field as a paint layer, then 420 stars flying toward the
 * camera at 5 units/s with 65 ms braille trails, through nt_backdrop_render.
 * The camera is the scene's (position, yaw, pitch), fov horizontal. */
NtResult backdrop_render_warp(Backdrop *b, NtCameraPose camera, double fov, double near_depth, double far_depth,
                              NtFrame *frame);

#endif
