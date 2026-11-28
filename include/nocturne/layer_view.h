#ifndef NOCTURNE_LAYER_VIEW_H
#define NOCTURNE_LAYER_VIEW_H

#include <nocturne/backdrop.h>
#include <nocturne/component.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A leaf that draws a picture with the spatial layer machinery and writes it
 * into its assigned cells, so a tree (and a scene document) can hold a
 * weather field or a simulated surface beside ordinary components (a sky
 * alone is nt_backdrop_mount).
 * Each measures to preferred on an unbounded axis and fills a bounded one.
 * Arrays are copied; callbacks, their users and borrowed inputs must
 * outlive the node or the next set. Under full motion the node repaints
 * every frame_us when it is nonzero. */

/* What a formula sees: the node's cells, the tree time and motion. */
typedef struct NtLayerViewFrame {
    NtCellSize cells;
    NtTimeUs now;
    NtMotionPolicy motion;
} NtLayerViewFrame;

/* Sample-stage geometry into the raster, before cells are resolved. */
typedef struct NtLayerViewDraw {
    NtResult (*draw)(void *user, NtLayerRaster *raster, const NtLayerViewFrame *frame);
    void *user;
} NtLayerViewDraw;

/* Cell-stage painting over the resolved cells. */
typedef struct NtLayerViewPaint {
    NtResult (*paint)(void *user, NtCellLayer *cells, const NtLayerViewFrame *frame);
    void *user;
} NtLayerViewPaint;

/* A layer raster of the node's size (raster.cells is ignored) cleared to
 * background; the backdrop's sample-stage layers drawn into it as their
 * target (backdrop_view.size and time are the node's); then draws in
 * order; every cell resolved by resolve (NULL: the stock rule) into a cell
 * layer; then paints in order. Each cell is written as its background,
 * and its scalar in its foreground unless skip_spaces is set and the
 * scalar is a space. */
typedef struct NtLayerViewOptions {
    NtLayerRasterOptions raster;
    NtRgba background;
    const NtBackdropLayer *backdrop;
    size_t backdrop_count;
    NtBackdropView backdrop_view;
    const NtLayerViewDraw *draws;
    size_t draw_count;
    NtLayerResolve resolve;
    void *resolve_user;
    const NtLayerViewPaint *paints;
    size_t paint_count;
    bool skip_spaces;
    NtTimeUs frame_us;
    NtCellSize preferred;
} NtLayerViewOptions;

NtResult nt_layer_view_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                             const NtLayerViewOptions *options, NtNodeId *out);
NtResult nt_layer_view_set(NtTree *tree, NtNodeId node, const NtLayerViewOptions *options);

#ifdef __cplusplus
}
#endif
#endif
