#ifndef NOCTURNE_SPATIAL_MESH_H
#define NOCTURNE_SPATIAL_MESH_H

#include <nocturne/blend.h>
#include <nocturne/canvas.h>
#include <nocturne/content.h>
#include <nocturne/motion.h>
#include <nocturne/paint.h>
#include <nocturne/spatial.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct NtSpatialMesh NtSpatialMesh;
typedef struct NtSpatialRaster NtSpatialRaster;

typedef struct NtSpatialVertex {
    NtVec3 position;
    NtPoint uv;
} NtSpatialVertex;

typedef struct NtSpatialFace {
    uint32_t indices[3];
    uint64_t primitive_id;
} NtSpatialFace;

/* The color arrays are optional. A fragment's color is the instance tint
 * multiplied by its face color and by its interpolated vertex colors, so
 * any of them can carry translucency. */
typedef struct NtSpatialMeshData {
    const NtSpatialVertex *vertices;
    size_t vertex_count;
    const NtSpatialFace *faces;
    size_t face_count;
    const NtRgba *vertex_colors;               /* One per vertex, or NULL. */
    const NtRgba *face_colors;                 /* One per face, or NULL. */
} NtSpatialMeshData;

/* Own copies of finite vertices and indexed triangles. Borrowed mesh data
 * stays valid until destruction. */
NtResult nt_spatial_mesh_create(const NtAllocator *allocator, const NtSpatialMeshData *data,
                                 NtSpatialMesh **out);
void nt_spatial_mesh_destroy(NtSpatialMesh *mesh);
NtResult nt_spatial_mesh_data(const NtSpatialMesh *mesh, NtSpatialMeshData *out);

enum { NT_SPATIAL_OBJ_MAX_FACE_VERTICES = 256, NT_SPATIAL_OBJ_MAX_NUMBER_BYTES = 128 };

/* Decode the polygonal Wavefront OBJ subset described in the contracts.
 * The parser reads only the supplied bytes. Vertices written with the
 * common "v x y z r g b" extension keep their colors; channels run from 0
 * to 1, or from 0 to 255 in a file where any channel exceeds one. Simple planar
 * polygons triangulate exactly. A nonplanar polygon, as exporters commonly
 * write for curved quads, is cut on the plane it faces most; one that
 * crosses itself becomes a fan from its first vertex. strict_polygons
 * rejects both with INVALID_ARGUMENT instead. */
typedef struct NtSpatialObjOptions { bool strict_polygons; } NtSpatialObjOptions;
NtResult nt_spatial_mesh_decode_obj(const NtAllocator *allocator, NtByteView source, NtSpatialMesh **out);
NtResult nt_spatial_mesh_decode_obj_with(const NtAllocator *allocator, NtByteView source,
                                         const NtSpatialObjOptions *options, NtSpatialMesh **out);

typedef struct NtSpatialMeshInstance {
    const NtSpatialMesh *mesh;
    const NtSpatialTransform *transform;       /* NULL selects identity. */
    uint64_t object_id;
    NtOwnerToken owner;
    NtRgba tint;
    const NtImageView *texture;                /* Optional normalized UV texture. */
    NtImageSampling sampling;
} NtSpatialMeshInstance;

/* Depth-tested line segments. Points are consecutive pairs, or one
 * connected strip. Colors interpolate along each segment. */
typedef struct NtSpatialLines {
    const NtVec3 *points;
    size_t count;
    const NtRgba *colors;                      /* One per point, or NULL to use color. */
    NtRgba color;
    bool strip;
    double depth_bias;                         /* View units toward the camera. */
    const NtSpatialTransform *transform;       /* NULL selects identity. */
    uint64_t object_id;
    NtOwnerToken owner;
} NtSpatialLines;

/* Depth-tested points drawn as discs. radius is in samples and
 * world_radius in world units at the point's depth; they add. A total of
 * zero draws the single nearest sample. */
typedef struct NtSpatialPoints {
    const NtVec3 *points;
    size_t count;
    const NtRgba *colors;                      /* One per point, or NULL to use color. */
    NtRgba color;
    double radius, world_radius, depth_bias;
    const NtSpatialTransform *transform;
    uint64_t object_id;
    NtOwnerToken owner;
} NtSpatialPoints;

/* Flat lighting. A zero direction leaves colors unlit. Faces are lit on
 * the side that faces the viewer. intensity = ambient + (1 - ambient) *
 * max(0, normal . -direction), applied in linear light. */
typedef struct NtSpatialLight {
    NtVec3 direction;                          /* Travel direction of the light, in world space. */
    double ambient;                            /* 0 to 1. */
    bool view_space;                           /* The direction is relative to the camera and follows it. */
} NtSpatialLight;

typedef enum NtSpatialFragmentKind { NT_SPATIAL_TRIANGLE, NT_SPATIAL_LINE, NT_SPATIAL_POINT } NtSpatialFragmentKind;
typedef struct NtSpatialFragment {
    NtSpatialFragmentKind kind;
    uint64_t object_id, primitive_id;
    NtCellPoint sample;
    double depth;
    NtVec3 view;                               /* View-space position. */
    NtVec3 normal;                             /* View-space unit normal toward the viewer; zero off triangles. */
    NtVec3 weights;                            /* Triangle or segment weights. */
    NtPoint uv;
    NtRgba color;                              /* Tint, mesh colors, texture and light applied. */
} NtSpatialFragment;

/* Translucent fragments are kept per sample, nearest first, and mixed
 * back to front over the nearest opaque fragment and the background.
 *   layers     translucent fragments kept per sample. Zero selects 4 and
 *              the largest value is 16; farther ones beyond it are dropped.
 *   composite  how each layer joins the color behind it. NULL is stock.
 *   shade      replaces the color of every fragment before it is layered.
 *              Returning alpha zero discards the fragment. */
typedef struct NtSpatialRasterOptions {
    NtSpatialProjection projection;
    const NtSpatialCamera *camera;             /* NULL treats transformed coordinates as view space. */
    NtCellSize samples;
    NtRgba background;
    size_t sample_limit, triangle_limit;      /* Zero selects the representable limit. */
    const NtSpatialLines *lines;
    size_t line_count;
    const NtSpatialPoints *points;
    size_t point_count;
    NtSpatialLight light;
    uint32_t layers;
    const NtCompositeOptions *composite;
    NtResult (*shade)(void *user, const NtSpatialFragment *fragment, NtRgba *color);
    void *shade_user;
} NtSpatialRasterOptions;

typedef struct NtSpatialRasterSample {
    NtRgba color;
    NtOwnerToken owner;
    bool covered;
    uint64_t object_id, primitive_id;
    double depth;
    NtPoint uv;
} NtSpatialRasterSample;

/* Shade every closed triangle, line and point at each sample center,
 * nearest first. The reported sample identity is the nearest fragment.
 * The snapshot owns its samples and needs no scene, camera or texture
 * after return. */
NtResult nt_spatial_rasterize(const NtAllocator *allocator, const NtSpatialRasterOptions *options,
                              const NtSpatialMeshInstance *instances, size_t count, NtSpatialRaster **out);
void nt_spatial_raster_destroy(NtSpatialRaster *raster);
NtCellSize nt_spatial_raster_size(const NtSpatialRaster *raster);
NtResult nt_spatial_raster_sample(const NtSpatialRaster *raster, NtCellPoint position,
                                  NtSpatialRasterSample *out);
/* Reduce 2 by 4 sample tiles into an ordinary owned terminal frame. */
NtResult nt_spatial_raster_frame(const NtSpatialRaster *raster, NtSamplingMode mode,
                                 const NtAllocator *allocator, NtFrame **out);
NtResult nt_spatial_raster_frame_with(const NtSpatialRaster *raster, NtSampleOptions options,
                                      const NtAllocator *allocator, NtFrame **out);

typedef struct NtSpatialCellHit {
    NtCellPoint sample_position;
    NtSpatialRasterSample sample;
} NtSpatialCellHit;

/* Cell dimensions for the same 2 by 4 reduction used by frame and paint. */
NtCellSize nt_spatial_raster_cell_size(const NtSpatialRaster *raster);
/* Pick the covered sample closest to the cell center, with row then column
 * order on ties. A successful miss writes only found=false. */
NtResult nt_spatial_raster_cell_hit(const NtSpatialRaster *raster, NtCellPoint cell,
                                    bool *found, NtSpatialCellHit *out);
/* Paint at a component-local cell origin through the caller's clipped context. */
NtResult nt_spatial_raster_paint(const NtSpatialRaster *raster, NtPaintContext *paint,
                                 NtCellPoint origin, NtSamplingMode mode);
NtResult nt_spatial_raster_paint_with(const NtSpatialRaster *raster, NtPaintContext *paint,
                                      NtCellPoint origin, NtSampleOptions options);

#ifdef __cplusplus
}
#endif
#endif
