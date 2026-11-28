#ifndef NOCTURNE_LAYER_RASTER_H
#define NOCTURNE_LAYER_RASTER_H

#include <nocturne/canvas.h>
#include <nocturne/paint.h>
#include <nocturne/motion.h>
#include <nocturne/spatial.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A layered sample raster. Each sample of a cells.columns * 2 by
 * cells.rows * 4 grid keeps a short depth-sorted list of fragments, every
 * one tagged with the object that drew it. A cell is resolved only after
 * all geometry has arrived: one owner is chosen for the cell, its
 * fragments decide the glyph mask, and every other object stays visible
 * in the mixed colors behind and around it. Different objects may use
 * different sampling modes in one picture.
 *
 * Fragments composite back to front, each mixing the encoded channels by
 * its alpha and rounding to nearest. */

typedef struct NtLayerRaster NtLayerRaster;

/* The role of a fragment within its object.
 *   FILL     the object's body.
 *   DETAIL   fine detail drawn over it: when the cell's owner is chosen
 *            from detail, only the owner's detail fragments set dots.
 *   BLADE    a braille body whose own dot gaps stay empty; its samples
 *            keep every fragment instead of the first kept_layers. */
typedef enum NtLayerRole { NT_LAYER_FILL, NT_LAYER_DETAIL, NT_LAYER_BLADE } NtLayerRole;

/* owner zero draws but never owns a cell. Owners compete by priority
 * (larger first), then nearer depth, then the smaller owner. Fragments of
 * one owner, role, sampling and color within merge_depth of each other
 * are one fragment that keeps the larger alpha, so shared edges do not
 * blend twice. */
typedef struct NtLayerTag {
    uint32_t owner;
    NtLayerRole role;
    uint8_t priority;
    NtSamplingMode sampling;
} NtLayerTag;

typedef struct NtLayerFragment {
    NtCellPoint sample;
    double depth;                  /* View distance, nearer is smaller. */
    NtRgba color;                  /* Alpha is ignored. */
    double alpha;                  /* 0 to 1. */
    NtLayerTag tag;
} NtLayerFragment;

/* Zero fields select the stock values in brackets.
 *   layers       fragments stored per sample [6]. Farther ones are dropped.
 *   kept_layers  fragments a sample without a blade keeps at resolve [3].
 *   depth_scale  depth units per view unit when stored [1024]. Depth is
 *                clamped to 0..100000 view units and truncated.
 *   merge_depth  stored-unit tolerance for merging duplicates [2].
 *   sampling     mode of cells that no owner claims. A claimed cell uses
 *                the sampling of its owner's chosen fragment. */
typedef struct NtLayerRasterOptions {
    NtCellSize cells;
    uint32_t layers, kept_layers;
    double depth_scale;
    uint32_t merge_depth;
    NtSamplingMode sampling;
} NtLayerRasterOptions;

NtResult nt_layer_raster_create(const NtAllocator *allocator, const NtLayerRasterOptions *options,
                                NtLayerRaster **out);
void nt_layer_raster_destroy(NtLayerRaster *raster);
NtCellSize nt_layer_raster_samples(const NtLayerRaster *raster);

/* Remove every fragment and paint every sample's background. */
NtResult nt_layer_raster_clear(NtLayerRaster *raster, NtRgba background);
/* Replace one sample's background, beneath all fragments. */
NtResult nt_layer_raster_background(NtLayerRaster *raster, NtCellPoint sample, NtRgba color);
/* Read one sample's background, so a layer can blend into it. */
NtResult nt_layer_raster_background_at(const NtLayerRaster *raster, NtCellPoint sample, NtRgba *out);
/* Samples outside the grid and zero alpha are skipped. */
NtResult nt_layer_raster_fragment(NtLayerRaster *raster, const NtLayerFragment *fragment);

/* The nearest fragment stored at a sample: its depth in view units (the
 * stored depth over depth_scale) and its tag. found is false for an empty
 * sample. Picking reads what was drawn, as the old engine's pointer did. */
NtResult nt_layer_raster_nearest(const NtLayerRaster *raster, NtCellPoint sample, bool *found, double *depth,
                                 NtLayerTag *tag);

/* A pinhole or orthographic view onto the sample grid. forward points
 * into the scene; right and up span the image plane, y down on screen.
 *   perspective   x = center.x + (d.right) * focal / depth
 *   orthographic  x = center.x + (d.right) * scale
 * Depth is d.forward. Geometry nearer than near_plane or beyond
 * far_plane is clipped. Triangles cover the samples whose centers lie
 * inside or on an edge, with perspective-correct depth. */
typedef struct NtLayerCamera {
    NtVec3 position, right, up, forward;
    NtPoint center;                /* Sample coordinates of the view axis. */
    double focal, scale;
    double near_plane, far_plane;
    bool orthographic;
} NtLayerCamera;

typedef struct NtLayerInk {
    NtRgba color;
    double alpha;
    NtLayerTag tag;
} NtLayerInk;

/* A world point in sample coordinates and view depth, as the drawing
 * functions place it. A point nearer than near_plane or beyond far_plane
 * writes only visible=false. */
NtResult nt_layer_camera_project(const NtLayerCamera *view, NtVec3 point, bool *visible, NtPoint *sample, double *depth);

NtResult nt_layer_raster_triangle(NtLayerRaster *raster, const NtLayerCamera *view,
                                  const NtVec3 points[3], NtLayerInk ink);
/* One sample per step along the longer screen axis, endpoints included. */
NtResult nt_layer_raster_line(NtLayerRaster *raster, const NtLayerCamera *view,
                              NtVec3 first, NtVec3 last, NtLayerInk ink);
/* A disc of world radius size, at least 0.45 and at most 12 samples, with
 * a one-sample soft edge. */
NtResult nt_layer_raster_point(NtLayerRaster *raster, const NtLayerCamera *view,
                               NtVec3 point, double size, NtLayerInk ink);

/* Resolve one cell, or the whole grid into a new frame. A cell of the
 * half-block mode writes U+2580 even where both halves match. */
NtResult nt_layer_raster_cell(const NtLayerRaster *raster, NtCellPoint cell, NtSampledCell *out);
NtResult nt_layer_raster_frame(const NtLayerRaster *raster, const NtAllocator *allocator, NtFrame **out);

/* A cell for an application's own resolve: each of its eight samples
 * (row-major, two per row) with its background and its fragments nearest
 * first, already cut to kept_layers unless a braille blade is among them.
 * Fragment depth is the stored depth over depth_scale and alpha the
 * stored 16-bit coverage over 65535. Borrowed for the callback. */
typedef struct NtLayerSampleView {
    NtRgba background;
    const NtLayerFragment *fragments;
    size_t count;
} NtLayerSampleView;
typedef struct NtLayerResolveCell {
    NtCellPoint cell;
    NtLayerSampleView samples[8];
    NtSamplingMode sampling;           /* The raster's mode for unclaimed cells. */
} NtLayerResolveCell;
typedef NtResult (*NtLayerResolve)(void *user, const NtLayerResolveCell *cell, NtSampledCell *out);
/* The same as nt_layer_raster_cell and nt_layer_raster_frame with the cell
 * rule replaced. A NULL resolve is the stock rule. */
NtResult nt_layer_raster_cell_with(const NtLayerRaster *raster, NtCellPoint cell, NtLayerResolve resolve,
                                   void *user, NtSampledCell *out);
NtResult nt_layer_raster_frame_with(const NtLayerRaster *raster, NtLayerResolve resolve, void *user,
                                    const NtAllocator *allocator, NtFrame **out);

/* Resolve the raster into a component: cell (0, 0) lands at the
 * component-local origin and only cells inside the paint clip are
 * written, each replacing the cell under it. A NULL resolve is the stock
 * rule. Use it from a component's paint callback or paint hook, so the
 * scene is a node of a tree with other components drawn over it. */
NtResult nt_layer_raster_paint(const NtLayerRaster *raster, NtPaintContext *paint, NtCellPoint origin,
                               NtLayerResolve resolve, void *user);

#ifdef __cplusplus
}
#endif
#endif
