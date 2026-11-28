/* The 43 named window transitions of the original engine, as data and
 * formulas. Each maps a grid point of the window and a visibility in
 * [0,1] to a local point (x right, y up, z toward the viewer, in world
 * units about the window center) and an opacity. Two geometry families
 * exist: the engine's own ("native") and the preserved original RC2
 * equations ("source"). */
#ifndef WINDOW_CATALOG_TRANSITIONS_H
#define WINDOW_CATALOG_TRANSITIONS_H

#include "old_math.h"

#include <stdbool.h>

typedef struct TransitionInfo { const char *name; int profile, algorithm; } TransitionInfo;
extern const TransitionInfo transitions[43];
const TransitionInfo *transition_find(const char *name);

typedef struct TransitionWindow {
    double width, height;           /* World units. */
    double overshoot, bend, scatter, anchor_x, anchor_y;
    int folds, shape;
    uint32_t seed;
    int profile, algorithm;
} TransitionWindow;

Vec3 transition_native_point(const TransitionWindow *w, double u, double v, double visibility, double *opacity);
Vec3 transition_source_point(const TransitionWindow *w, double u, double v, double visibility, double *opacity);
/* Texture-path window shapes 0..9, the original WINDOW_SHAPES order. */
bool transition_shape_contains(int shape, double u, double v);

#endif
