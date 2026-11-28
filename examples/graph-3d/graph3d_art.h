#ifndef GRAPH3D_ART_H
#define GRAPH3D_ART_H

#include <nocturne/backdrop.h>
#include <nocturne/graph_spatial.h>
#include <nocturne/prompt.h>

/* The original numeric kernels, as NtMath members. */
double graph3d_table_sin(void *user, double degrees);
double graph3d_table_cos(void *user, double degrees);
double graph3d_newton_sqrt(void *user, double value);
/* OKLCH in millionths and thousandths of a degree, the original way. */
NtRgba graph3d_oklch(int32_t l, int32_t c, int32_t h);
NtRgba graph3d_kind_hue(const char *kind);
/* Focal length in samples of a view rows tall with a vertical field in degrees. */
double graph3d_focal(double rows, double fov);
/* The card formula; user points at a bool: compact source cards. */
NtResult graph3d_fade_card(void *user, const NtGraphSceneCardState *state, NtGraphSceneCard *card);
/* The environment's stars under the graph, around the recipe's camera. */
NtResult graph3d_draw_sky(void *user, NtLayerRaster *raster, const NtLayerCamera *view, NtTimeUs now);
NtResult graph3d_header_fill(void *user, NtPaintContext *paint, NtCellSize size);
NtResult graph3d_breathe(void *user, NtCaretState *caret);

#endif
