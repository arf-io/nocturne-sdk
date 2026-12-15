#ifndef NOCTURNE_PAINT_VIEW_H
#define NOCTURNE_PAINT_VIEW_H

#include <nocturne/component.h>
#include <nocturne/panel_mesh.h>
#include <nocturne/shade.h>
#include <nocturne/text_effect.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Leaves that run one paint capability over their assigned cells, so a
 * component tree, and a scene document, can draw what otherwise takes
 * painting a frame by hand. Each measures to preferred on an axis its
 * parent leaves unbounded (zero: nothing on that axis) and fills a bounded
 * one. Callbacks, their contexts and borrowed inputs must outlive the node
 * or the next set; set replaces every option and keeps the node. */

/* Text through a text effect. The text and the span and alphabet arrays
 * are copied. The layout is built at paint from layout (a zero tab stop
 * selects 4) and placed at position; elapsed_us is the tree time minus
 * start_us, and the motion policy is the tree's. Under full motion the
 * node repaints every frame_us (zero: 16 ms) until done_us after start.
 * With a zero done_us that is when the last cluster and the trail behind it
 * have settled: at once for text without an effect, and never for a
 * transform of settled clusters (transform_all). */
typedef struct NtTextEffectViewOptions {
    NtByteView text;
    NtTextLayoutOptions layout;
    NtCellPoint position;
    NtTextPaintOptions paint;
    NtTextEffect effect;
    NtTimeUs start_us, done_us, frame_us;
    NtCellSize preferred;
} NtTextEffectViewOptions;

NtResult nt_text_effect_view_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                                   const NtTextEffectViewOptions *options, NtNodeId *out);
NtResult nt_text_effect_view_set(NtTree *tree, NtNodeId node, const NtTextEffectViewOptions *options);

/* A shade over a region of the node (zero size: the whole node), rewriting
 * what lies beneath: glass, dims, procedural fills. With a NULL shade the
 * subcell paint is used (nt_shade_subcells). Repaints every repaint_us
 * under full motion when nonzero. */
typedef struct NtShadeViewOptions {
    NtCellShade shade;
    void *context;
    NtSubcellPaint subcells;
    NtCellRect region;
    NtTimeUs repaint_us;
    NtCellSize preferred;
} NtShadeViewOptions;

NtResult nt_shade_view_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                             const NtShadeViewOptions *options, NtNodeId *out);
NtResult nt_shade_view_set(NtTree *tree, NtNodeId node, const NtShadeViewOptions *options);

/* Panel meshes projected over the node (nt_paint_project_meshes), in array
 * order, sharing one depth buffer of the node's size when depth is set.
 * The mesh array is copied; sources and callbacks are borrowed. */
typedef struct NtMeshViewOptions {
    const NtPanelMesh *meshes;
    size_t count;
    bool depth;
    double depth_tolerance;
    NtTimeUs repaint_us;
    NtCellSize preferred;
} NtMeshViewOptions;

NtResult nt_mesh_view_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                            const NtMeshViewOptions *options, NtNodeId *out);
NtResult nt_mesh_view_set(NtTree *tree, NtNodeId node, const NtMeshViewOptions *options);

#ifdef __cplusplus
}
#endif
#endif
