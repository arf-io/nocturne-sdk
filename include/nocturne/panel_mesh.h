#ifndef NOCTURNE_PANEL_MESH_H
#define NOCTURNE_PANEL_MESH_H

#include <nocturne/panel_transform.h>
#include <nocturne/shade.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A panel drawn as a textured grid of quads. The caller places every grid
 * vertex; the SDK splits each quad into two triangles, rasterizes them at
 * cell centers with perspective-correct texture coordinates and nearest
 * source cells, runs an optional depth test, and lets a shade callback
 * decide each written cell. Transition geometry, shape masks and the blend
 * are all supplied by the caller, so any warp, fold, scatter or genie that
 * maps grid points to the view can be drawn. */

typedef struct NtMeshVertex {
    NtPoint position;   /* View-local cells. Cell (x,y) samples at (x+.5,y+.5). */
    double depth;       /* Positive. Texture coordinates interpolate in 1/depth. */
    double opacity;     /* Interpolated linearly in the view. */
} NtMeshVertex;

/* uv is the grid point in [0,1]x[0,1], u across and v down. Clearing
 * *visible drops every quad that uses the vertex. */
typedef NtResult (*NtMeshPlace)(void *context, NtPoint uv, NtMeshVertex *out, bool *visible);

typedef struct NtMeshFragment {
    NtCellPoint position;    /* View-local destination cell. */
    NtPoint uv;              /* Perspective-correct texture coordinate. */
    double depth, opacity;   /* Opacity is interpolated, not clamped. */
    NtCellPoint texel;       /* Region-local source cell at floor(uv*size), clamped. */
    NtCellSize region_size;
    NtShadeCell source;       /* The texel. A continuation reports no glyph and two columns. */
    NtShadeCell destination;  /* The destination as drawn so far in this call. */
} NtMeshFragment;

/* *out starts as the stock result and *keep as true. Clearing *keep leaves
 * the cell and its depth unchanged. Glyph bytes written to *out must stay
 * valid until the callback returns; the SDK copies them. */
typedef NtResult (*NtMeshShade)(void *context, const NtMeshFragment *fragment,
                                NtShadeCell *out, bool *keep);

typedef struct NtPanelMesh {
    const NtFrame *source;
    NtCellRect region;          /* Source crop sampled as the texture. */
    NtCellRect viewport;        /* View-local clip for this mesh. */
    uint32_t columns, rows;     /* Quads across and down, each at least one. */
    double seam;                /* Pulled from each quad's far u and v, in [0,1/(2*max(columns,rows))). */
    NtMeshPlace place;
    void *place_context;
    NtMeshShade shade;          /* NULL selects the stock shade. */
    void *shade_context;
    NtOwnerToken owner;
} NtPanelMesh;

/* Caller-owned depth, one value per cell of the view's bounds, row-major.
 * Shared across calls so later meshes are hidden behind earlier ones.
 * Initialize to INFINITY. A fragment is hidden when its depth exceeds the
 * stored value by more than the tolerance; a written fragment stores its
 * depth. */
typedef struct NtMeshDepth {
    double *values;
    size_t count;
    double tolerance;
} NtMeshDepth;

/* Quads are visited row by row, triangles (a,b,d) then (a,d,e) for corners
 * a=(u,v), b=(u2,v), d=(u2,v2), e=(u,v2). A cell is covered when each
 * barycentric weight of its center is at least -1e-4; triangles whose
 * doubled area is below 1e-8 in magnitude, that reach depth zero, or whose
 * arithmetic is not finite are skipped. The stock shade composites the
 * source background and glyph over the destination with the clamped
 * opacity and skips cells at zero opacity. A wide glyph is read only where
 * both its texels land side by side in the mesh; elsewhere its two cells
 * have backgrounds and no glyph. Meshes draw in array order and
 * the whole batch publishes on success; a shade sees earlier writes of the
 * same call. Depth may be NULL. Callbacks must not reenter the frame. */
NtResult nt_surface_project_meshes(const NtSurfaceView *view, const NtPanelMesh *meshes, size_t count,
                                   NtMeshDepth *depth);

/* The mounted node owns every write; mesh owners are ignored. */
NtResult nt_paint_project_meshes(NtPaintContext *paint, const NtPanelMesh *meshes, size_t count,
                                 NtMeshDepth *depth);

/* ---- Splat panels ----
 * A forward-mapped panel: a callback places every source cell, and each
 * cell's background covers the screen from its point toward the point of
 * its diagonal neighbour, while its glyph lands on the cell under its own
 * point. Folds, warps and lifts that would tear a mesh stay closed. */
typedef struct NtSplatPoint {
    NtPoint position;           /* View-local cells. */
    double depth, opacity;
} NtSplatPoint;

/* texel is region-local: (x + .5, y + .5) is the center of source cell
 * (x, y). neighbour marks the query for the diagonal neighbour
 * (x + 1.5, y + 1.5), which may lie outside the region and only sizes the
 * splat, so a callback can apply per-cell culling to the cell itself only. */
typedef NtResult (*NtSplatPlace)(void *context, NtPoint texel, bool neighbour, NtSplatPoint *out, bool *visible);

typedef enum NtSplatPass { NT_SPLAT_BACKGROUND, NT_SPLAT_GLYPH } NtSplatPass;

typedef struct NtSplatFragment {
    NtSplatPass pass;
    NtCellPoint position;       /* View-local destination cell. */
    NtCellPoint texel;          /* Region-local source cell. */
    double depth, opacity;
    NtShadeCell source, destination;
} NtSplatFragment;

/* *out starts as the stock result: the source background composited at
 * the opacity in the background pass; in the glyph pass the source glyph
 * with its ink composited at the opacity over the background beneath,
 * which it keeps. */
typedef NtResult (*NtSplatShade)(void *context, const NtSplatFragment *fragment, NtShadeCell *out, bool *keep);

typedef struct NtPanelSplat {
    const NtFrame *source;
    NtCellRect region;
    NtCellRect viewport;        /* View-local clip. */
    NtSplatPlace place;
    void *place_context;
    NtSplatShade shade;         /* NULL selects the stock shade. */
    void *shade_context;
    NtCellSize max_extent;      /* Largest background splat; zero extents are one cell. */
    NtOwnerToken owner;
} NtPanelSplat;

/* Every splat draws its backgrounds, then its glyphs, in row-major source
 * order: a background covers the rows floor(y - h/2 + 1e-7) through
 * ceil(y + h/2 - 1e-7) - 1, and likewise across, where w and h are the
 * distances to the neighbour's point, clamped to max_extent, or one when
 * the neighbour is not visible. A glyph lands at (floor x, floor y); a
 * wide one only when its second texel is visible and lands on the same row
 * at least a column further on.
 * Splats draw in painter's order; with depth they record each background
 * cell's depth for later meshes and do not test it. The batch publishes
 * atomically. */
NtResult nt_surface_splat_panels(const NtSurfaceView *view, const NtPanelSplat *splats, size_t count,
                                 NtMeshDepth *depth);

/* The mounted node owns every write; splat owners are ignored. */
NtResult nt_paint_splat_panels(NtPaintContext *paint, const NtPanelSplat *splats, size_t count,
                               NtMeshDepth *depth);

#ifdef __cplusplus
}
#endif
#endif
