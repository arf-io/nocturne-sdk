#ifndef NOCTURNE_WINDOW_TRANSITION_H
#define NOCTURNE_WINDOW_TRANSITION_H

#include <nocturne/motion.h>
#include <nocturne/panel_mesh.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Stock window transitions -----------------------------------------
 *
 * 43 named ways for a window to enter and leave, each a formula that moves
 * the window's grid with a visibility in [0, 1] (0 hidden, 1 in place),
 * together with the window's shape, its pose in the world, a camera and
 * the blend that lays its cells over what is drawn beneath. Select one by
 * name with a seed and an options record, then draw it at any visibility
 * as the panel mesh nt_window_transition_mesh fills (or, for the TEXEL
 * geometry, the splat panel nt_window_transition_splat fills) with
 * nt_surface_project_meshes, nt_paint_project_meshes,
 * nt_surface_splat_panels or nt_paint_splat_panels. The caller owns the
 * timing: map its clock to a visibility with any easing.
 *
 * Every formula stays replaceable: the place and shade callbacks the
 * programs use are public, so a callback of your own can call them and
 * change the result, and nt_window_transition_point and
 * nt_window_transition_contains give the geometry and the shape alone.
 *
 * Each transition belongs to a kind, which picks its family of formulas:
 *   THEATRE  21 transitions that move the window in depth: genies, rails,
 *            apertures, an iris, a shard burst, folds and orbits.
 *   BLOOM    22 transitions that grow the window in its own plane from an
 *            edge, a corner or its centre, with folds, petals and spirals. */
typedef enum NtWindowTransitionKind { NT_WINDOW_TRANSITION_THEATRE, NT_WINDOW_TRANSITION_BLOOM } NtWindowTransitionKind;

/* Where the formulas run.
 *   NATIVE  over the window's [0,1] grid in world units; angles in degrees
 *           through nt_table_sin. The mesh is 12 x 8 quads.
 *   SOURCE  over the window's [0,1] grid; THEATRE angles in radians through
 *           a compensated sine series, BLOOM positions measured on the
 *           texel grid of the window (width - 1 by height - 1). The mesh is
 *           8 quads across and max(12, 2 * folds) down; shard-burst is 6 x 4
 *           with a seam, so its shards separate.
 *   TEXEL   every texel of the window's texture moved on its own, for a
 *           splat panel: the BLOOM formula of the same slot for both kinds
 *           (portal-fold, orbital-bloom, venetian and ribbon-unfurl hold the
 *           window in place and show it whole at any visibility above 0),
 *           with nt_sin; width and height are the texture's, one world unit
 *           a column and two a row.
 *
 * At visibility 0 nothing is drawn. At visibility 1 every NATIVE and SOURCE
 * transition draws exactly the frame of its kind's dissolve (glass-dissolve
 * or silk-dissolve), the window in place; so does every TEXEL one, except
 * that the rails, the pockets, circular-iris, circle-bloom and
 * ribbon-unspool still trim the texels on the window's edge. */
typedef enum NtWindowGeometry { NT_WINDOW_GEOMETRY_NATIVE, NT_WINDOW_GEOMETRY_SOURCE, NT_WINDOW_GEOMETRY_TEXEL } NtWindowGeometry;

/* The window's outline. NATIVE and SOURCE take RECTANGLE to WAVE; TEXEL
 * takes all twelve, with outlines of its own (POLYGON is the options'
 * polygon, CLOUD three overlapping ellipses). */
typedef enum NtWindowShape {
    NT_WINDOW_SHAPE_RECTANGLE, NT_WINDOW_SHAPE_ROUNDED, NT_WINDOW_SHAPE_ELLIPSE, NT_WINDOW_SHAPE_HEXAGON,
    NT_WINDOW_SHAPE_DIAMOND, NT_WINDOW_SHAPE_CAPSULE, NT_WINDOW_SHAPE_TICKET, NT_WINDOW_SHAPE_SQUIRCLE,
    NT_WINDOW_SHAPE_PETAL, NT_WINDOW_SHAPE_WAVE, NT_WINDOW_SHAPE_CLOUD, NT_WINDOW_SHAPE_POLYGON
} NtWindowShape;

/* How the camera maps the world to cells.
 *   VERTICAL    basis and pose from nt_table_sin in degrees; the field of
 *               view spans the screen's height in quarter-row subcells.
 *   HORIZONTAL  basis and pose from nt_series_sin in radians; the field of
 *               view spans the screen's width, rows counted twice. With
 *               exact, nt_sin, nt_cos and nt_tan replace the series. */
typedef enum NtWindowProjection { NT_WINDOW_PROJECTION_VERTICAL, NT_WINDOW_PROJECTION_HORIZONTAL } NtWindowProjection;

/* A camera at position looking down its forward axis (yaw about y, pitch
 * about x, roll about z, in degrees; zero looks toward -z). A camera with
 * a zero fov_degrees is the stock camera: (0, 0, 40), no rotation, 60
 * degrees, near 0.1, far 1000, in its projection. A zero near or far is
 * 0.1 or 1000; a zero screen is the size of the viewport drawn into. */
typedef struct NtWindowCamera {
    NtVec3 position;
    double yaw, pitch, roll, fov_degrees, near_plane, far_plane;
    NtWindowProjection projection;
    bool exact;
    NtCellSize screen;
} NtWindowCamera;

/* The members of NtWindowTransitionOptions that replace the stock value
 * when their bit is in `set`; zero is a value like any other there. */
typedef enum NtWindowTransitionSet {
    NT_WINDOW_TRANSITION_SET_OVERSHOOT = 1u << 0, NT_WINDOW_TRANSITION_SET_BEND = 1u << 1,
    NT_WINDOW_TRANSITION_SET_SCATTER = 1u << 2, NT_WINDOW_TRANSITION_SET_ANCHOR_X = 1u << 3,
    NT_WINDOW_TRANSITION_SET_ANCHOR_Y = 1u << 4, NT_WINDOW_TRANSITION_SET_ALPHA = 1u << 5,
    NT_WINDOW_TRANSITION_SET_FADE = 1u << 6, NT_WINDOW_TRANSITION_SET_BODY = 1u << 7
} NtWindowTransitionSet;

enum { NT_WINDOW_POLYGON_MAX = 64 };

/* A zero record is the stock: a NATIVE 30 x 14 rectangle at the origin
 * under the stock camera. Stock values and ranges (out of range or not
 * finite is refused):
 *   width, height   world units, 0 (30 x 14) or up to 2^31 - 1; TEXEL ignores them
 *   overshoot  0.18, 0..3       elastic-pop and spring-pop
 *   bend       9, -100..100     the genies' sideways bend
 *   scatter    32, 0..500       shard-burst and fragment-scatter
 *   anchor_x   0.5, -10..10     lamp-genie's anchor, as a share of the window
 *   anchor_y   1.15, -10..10
 *   folds      0 (6), 1..64     concertina and venetian
 *   alpha      0.8, 0..1        the window's opacity
 * position, yaw, pitch and roll pose the window's centre in the world, in
 * degrees; the pose rotates as the camera's projection does (TEXEL with
 * nt_sin and nt_cos). polygon holds polygon_count (3 to
 * NT_WINDOW_POLYGON_MAX) [0,1] points of the POLYGON shape.
 *
 * TEXEL lays the window flat on the screen first: position.x and
 * position.y are its top-left cell on the camera's screen, position.z its
 * depth, and its centre sits at (x + w/2 - W/2, (H/2 - y - h/2) * 2, z) for
 * a w x h texture on a W x H screen. header_rows rows at the top (0..4096) stay outside the
 * shape, and the rows below them fold up toward them by body (1, 0..1;
 * below 0.015 they are hidden); fade (1, 0..1) scales the window's ink and
 * fill; texels whose projected point leaves clip are hidden (a zero size
 * does not clip); with anchored, lamp-genie and ribbon-genie pull the
 * window's bottom centre toward anchor (screen cells) as they hide. */
typedef struct NtWindowTransitionOptions {
    uint32_t set;                   /* NtWindowTransitionSet bits. */
    NtWindowGeometry geometry;
    NtWindowShape shape;
    double width, height;
    double overshoot, bend, scatter, anchor_x, anchor_y;
    uint32_t folds;
    double alpha;
    NtVec3 position;
    double yaw, pitch, roll;
    NtWindowCamera camera;
    const NtPoint *polygon;
    size_t polygon_count;
    uint32_t header_rows;
    double body, fade;
    NtCellRect clip;
    bool anchored;
    NtPoint anchor;
} NtWindowTransitionOptions;

typedef struct NtWindowTransitionInfo {
    const char *name, *description;
    NtWindowTransitionKind kind;
} NtWindowTransitionInfo;

/* The transitions in a fixed order (the THEATRE ones first); index is below
 * the count. */
size_t nt_window_transition_count(void);
NtResult nt_window_transition_info(size_t index, NtWindowTransitionInfo *out);
/* The index of a transition by name; unknown names are INVALID_ARGUMENT. */
NtResult nt_window_transition_find(const char *name, size_t *index);

typedef struct NtWindowTransition NtWindowTransition;
/* One window's transition: the formula, its options (copied, the polygon
 * included) and the seed of its scattered formulas. NULL options are
 * stock. */
NtResult nt_window_transition_create(const NtAllocator *allocator, const char *name, uint32_t seed,
                                     const NtWindowTransitionOptions *options, NtWindowTransition **out);
void nt_window_transition_destroy(NtWindowTransition *transition);

/* The panel mesh of a NATIVE or SOURCE transition at a visibility in
 * [0, 1]: its grid, seam, place and shade with the transition as context,
 * over texture's region, clipped to viewport (view-local cells, like the
 * camera's screen). Below a visibility of 0.001 the window draws nothing.
 * The transition keeps the visibility until the next call; it must outlive
 * every draw of the mesh, and one transition must not be drawn by two
 * threads at once. A TEXEL transition is INVALID_ARGUMENT here. */
NtResult nt_window_transition_mesh(NtWindowTransition *transition, double visibility, const NtFrame *texture,
                                   NtCellRect region, NtCellRect viewport, NtPanelMesh *out);
/* The splat panel of a TEXEL transition, likewise; backgrounds stretch at
 * most 5 x 4 cells. Other geometries are INVALID_ARGUMENT here. */
NtResult nt_window_transition_splat(NtWindowTransition *transition, double visibility, const NtFrame *texture,
                                    NtCellRect region, NtCellRect viewport, NtPanelSplat *out);

/* The formula alone. NATIVE and SOURCE take at as the grid point in [0,1]
 * and give a point about the window's centre in world units (x right, y
 * up, z toward the viewer) and an opacity, always visible. TEXEL takes and
 * gives texel coordinates of a texture of the given size (z is zero) and
 * clears *visible where the formula drops the texel. */
NtResult nt_window_transition_point(const NtWindowTransition *transition, NtPoint at, double visibility,
                                    NtCellSize texture, NtVec3 *local, double *opacity, bool *visible);
/* The shape's outline over the window's [0,1] square. */
bool nt_window_transition_contains(const NtWindowTransition *transition, double u, double v);

/* The programs' callbacks, to wrap: context is the transition.
 * The mesh's place moves the grid point through the formula, the pose and
 * the camera, and scales its opacity by alpha. Its shade keeps the shape
 * (and circular-iris's circle), drops cells below an opacity of 0.005,
 * mixes the texel's background over the cell beneath (half blocks read as
 * the average of their halves) at the opacity and its ink at 1.2 times
 * it, lets the glyph beneath show through a blank texel, and draws a dot
 * (U+2219) on the rim of shapes other than RECTANGLE and ROUNDED, its ink
 * at 1.6 times the opacity. Mixes round as NT_MIX_ROUND_WEIGHTED.
 * A cluster keeps all its code points and its width; a wide one shows only
 * where the shape holds both its cells, off the rim.
 * The splat's place moves the texel and hides it by shape, roll and clip;
 * its shade mixes the texel's background in at fade x alpha x opacity and
 * its glyph (blanks skipped) over the colour beneath at fade x opacity,
 * rounding each byte half up. */
NtResult nt_window_transition_place(void *context, NtPoint uv, NtMeshVertex *out, bool *visible);
NtResult nt_window_transition_shade(void *context, const NtMeshFragment *fragment, NtShadeCell *out, bool *keep);
NtResult nt_window_transition_splat_place(void *context, NtPoint texel, bool neighbour, NtSplatPoint *out, bool *visible);
NtResult nt_window_transition_splat_shade(void *context, const NtSplatFragment *fragment, NtShadeCell *out, bool *keep);

#ifdef __cplusplus
}
#endif
#endif
