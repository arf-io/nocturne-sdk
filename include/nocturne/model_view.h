#ifndef NOCTURNE_MODEL_VIEW_H
#define NOCTURNE_MODEL_VIEW_H

#include <nocturne/component.h>
#include <nocturne/spatial_mesh.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum NtModelDraw {
    NT_MODEL_FACES,            /* Shaded triangles. */
    NT_MODEL_WIRE,             /* Edges only. */
    NT_MODEL_FACES_AND_WIRE,   /* Shaded triangles with their edges drawn over them. */
    NT_MODEL_POINTS            /* Vertices only. */
} NtModelDraw;

/* A mounted view of one mesh, with optional extra lines and points, drawn
 * through nt_spatial_rasterize. The mesh, texture and extra geometry are
 * borrowed and must outlive the node or the next nt_model_view_set.
 *
 * Every member is optional except the mesh. A zero record draws the mesh
 * unlit, one color per cell, framed by an orbit camera that fits its
 * bounds. nt_model_view_options returns the recommended starting point.
 *
 *   preferred      cells to ask for on an axis the parent leaves
 *                  unbounded; zero selects 40 by 20. A bounded axis fills.
 *   transform      model pose; an all-zero matrix is identity.
 *   tint           multiplies mesh colors; zero alpha selects opaque white.
 *   camera         used when custom_camera is set, with projection as
 *                  given. Otherwise the view orbits the mesh bounds:
 *   azimuth, elevation   orbit angles in radians.
 *   distance       orbit radius; zero fits the bounds to the view.
 *   field_of_view  vertical, in radians; zero selects 0.7.
 *   orthographic   fitted orthographic projection instead of perspective.
 *   turn_per_second  adds to the azimuth over time under full motion.
 *   frame_us       repaint cadence while turning; zero selects 33 ms.
 *   light          flat light; a zero direction leaves colors unlit.
 *   wire           edge and point color for the wire and point modes;
 *                  zero alpha selects the mesh's vertex colors, or the
 *                  tint when it has none.
 *   point_radius   in samples, for NT_MODEL_POINTS.
 *   layers, composite, shade, shade_user   as in NtSpatialRasterOptions. */
typedef struct NtModelViewOptions {
    const NtSpatialMesh *mesh;
    NtCellSize preferred;
    NtSpatialTransform transform;
    NtRgba tint, background, wire;
    const NtImageView *texture;
    NtImageSampling texture_sampling;
    NtModelDraw draw;
    bool custom_camera, orthographic;
    NtSpatialCamera camera;
    NtSpatialProjection projection;
    double azimuth, elevation, distance, field_of_view, turn_per_second;
    NtTimeUs frame_us;
    NtSpatialLight light;
    double point_radius;
    NtSampleOptions sample;
    const NtSpatialLines *lines;
    size_t line_count;
    const NtSpatialPoints *points;
    size_t point_count;
    uint32_t layers;
    const NtCompositeOptions *composite;
    NtResult (*shade)(void *user, const NtSpatialFragment *fragment, NtRgba *color);
    void *shade_user;
} NtModelViewOptions;

/* Braille sampling, a light that follows the camera from its upper left,
 * and a three-quarter orbit. */
NtModelViewOptions nt_model_view_options(const NtSpatialMesh *mesh);

/* A leaf that fills its assigned cells. Setters replace all options. */
NtResult nt_model_view_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                             const NtModelViewOptions *options, NtNodeId *out);
NtResult nt_model_view_set(NtTree *tree, NtNodeId node, const NtModelViewOptions *options);
/* The mesh fragment under a component-local cell of the last painted
 * frame. A successful miss writes only found=false. */
NtResult nt_model_view_hit(const NtTree *tree, NtNodeId node, NtCellPoint cell, bool *found,
                           NtSpatialCellHit *out);

#ifdef __cplusplus
}
#endif
#endif
