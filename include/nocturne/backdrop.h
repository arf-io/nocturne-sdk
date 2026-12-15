#ifndef NOCTURNE_BACKDROP_H
#define NOCTURNE_BACKDROP_H

#include <nocturne/camera_rig.h>
#include <nocturne/canvas.h>
#include <nocturne/component.h>
#include <nocturne/cell_layer.h>
#include <nocturne/layer_raster.h>
#include <nocturne/twinkle.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Backdrop ------------------------------------------------------------- */

/* What one backdrop render sees. fov is horizontal, in degrees; the stock
 * projection treats a cell as twice as tall as it is wide. previous is the
 * camera a trail's exposure earlier, used for star trails.
 *
 * With a `flight`, the camera moves by itself: every render samples the
 * plan at time - flight_start_us into camera, and exposure_us earlier into
 * previous (has_previous when exposure_us is nonzero), so a mounted backdrop
 * flies and leaves trails with no per-frame work by the application. The
 * plan and its steps are borrowed. Zero values are
 * stock: the frame's size, a 60 degree field of view and depths 0.1 to
 * 1000; callbacks receive the resolved view. Dot starfields draw into an
 * NtLayerRaster built from `raster` (its cells and sampling are the
 * backdrop's; zero fields are the raster's stock values).
 *
 * With a `target`, the sample stage draws into the caller's raster
 * instead: sample fields set each sample's background and dot starfields
 * add fragments, for the caller to layer other geometry over and resolve.
 * The target must have the view's cells. Cell-stage layers are refused,
 * nothing is encoded and the frame may be NULL. A starfield without a tag
 * of its own takes `star_tag`, or the stock tag when that has no owner.
 * The target's rules govern: fragments merge as duplicates only under a
 * nonzero owner, and its resolve replaces a field's sampling. */
typedef struct NtBackdropView {
    NtCellSize size;
    NtTimeUs time;
    NtRgba background;
    NtCameraPose camera, previous;
    bool has_previous;
    double fov_degrees, near_depth, far_depth;
    const NtMath *math;
    const NtAllocator *allocator;   /* Scratch samples; NULL is the C heap. */
    NtLayerRasterOptions raster;
    NtLayerRaster *target;
    NtLayerTag star_tag;
    const NtFlightPlan *flight;
    NtTimeUs flight_start_us, exposure_us;
} NtBackdropView;

/* A point of a field layer: the top-left corner and extent of the sample,
 * in cell units. */
typedef struct NtBackdropSample {
    double x, y, width, height;
} NtBackdropSample;

/* How a field reaches cells.
 *   SAMPLES   2 x 4 samples per cell, reduced by `sampling` and `average`.
 *   HALF      top and bottom halves as U+2580.
 *   VERTICAL  left and right halves as U+258C.
 *   CELL      one sample per cell as the background.
 *   DITHER    a braille dot per sample where the fractional part of the
 *             scalar exceeds threshold(x, y, dot); the foreground is the
 *             cell-center color over field.background. */
typedef enum NtBackdropGrid {
    NT_BACKDROP_SAMPLES, NT_BACKDROP_HALF, NT_BACKDROP_VERTICAL, NT_BACKDROP_CELL, NT_BACKDROP_DITHER
} NtBackdropGrid;

/* A NULL scalar is zero everywhere; a NULL color is the view background. */
typedef struct NtBackdropField {
    NtResult (*scalar)(void *user, const NtBackdropView *view, NtBackdropSample sample, double *out);
    NtResult (*color)(void *user, const NtBackdropView *view, double scalar, NtRgba *out);
    /* DITHER only: the threshold in [0, 1) of dot (0..7, row-major) of a cell. */
    NtResult (*threshold)(void *user, int32_t x, int32_t y, unsigned dot, double *out);
    /* SAMPLES with braille or hybrid sampling: which samples of a cell no
     * star covers are foreground (bit k is sample k, row-major). Zero keeps
     * the sampler's fallback. NULL uses the sampler's own contrast rule. */
    NtResult (*contrast)(void *user, const NtRgba pixels[8], unsigned *dots);
    void *user;
    NtBackdropGrid grid;
    NtSamplingMode sampling;
    NtSampleAverage average;
    NtRgba background;          /* DITHER cell background. */
} NtBackdropField;

/* One star. Lattice layers ask for star `index` of a lattice cell; list
 * layers ask for star `index` of `count`. `previous`, when has_previous,
 * is where the star was trail_us earlier (a moving star); otherwise
 * trails use the view's previous camera. */
typedef struct NtStar {
    NtVec3 position, previous;
    bool has_previous;
    double luminance, hue, phase;
    uint32_t seed;
} NtStar;

/* When a mark of a glyph layer is drawn, relative to the star's trail. */
typedef enum NtStarMarkWhen { NT_STAR_MARK_ALWAYS, NT_STAR_MARK_WITHOUT_TRAIL, NT_STAR_MARK_WITH_TRAIL } NtStarMarkWhen;

/* One mark of a star at its projected position. Glyph layers write scalar
 * into the cell at offset (dx, dy) cells, or with dot light the braille
 * dot nearest the projected point (offset in cells); dot layers add a
 * layer-raster fragment at offset (dx, dy) samples. Alpha is clamped to
 * [0, 1]. */
typedef struct NtStarMark {
    int32_t dx, dy;
    double alpha;
    uint32_t scalar;
    bool dot;
    NtStarMarkWhen when;
} NtStarMark;

enum { NT_STAR_MARKS = 4 };
typedef struct NtStarLook {
    NtRgba color;
    size_t mark_count;          /* Zero: no marks; the star is skipped. */
    NtStarMark marks[NT_STAR_MARKS];
    double trail_alpha;         /* Zero: no trail. */
} NtStarLook;

/* Where a world point lands: x and y in the layer's grid (cells for
 * glyph layers, samples for dot layers), depth along the view. Return
 * visible=false to cull. */
typedef NtResult (*NtStarProject)(void *user, const NtBackdropView *view, const NtCameraPose *camera,
                                  NtVec3 world, bool *visible, double *x, double *y, double *depth);

/* The stock look as data, used when a starfield has no look callback. A
 * star takes palette[floor(hue * palette_count)] when a palette is given,
 * else color; its alpha fades toward the layer's radius, scaled by its
 * luminance, by alpha and by the twinkle. As the twinkle rises the color
 * moves toward peak. A nonzero trail_alpha draws the star's trail when the
 * view or the star has a previous position. The twinkle also scales the
 * marks a custom look returns. Zero fields are stock: a pale white, the
 * glyph U+00B7, no trail, a steady light. The palette is borrowed.
 * A star's light is its alpha before the style's alpha and twinkle,
 * (1 - distance / radius) (0.35 + 0.65 luminance). On a glyph layer a star
 * whose light reaches 0.45, 0.62 or 0.8 draws glyphs[0], glyphs[1] or
 * glyphs[2] in place of glyph (a zero entry keeps the glyph below it), so
 * near bright stars read as larger ones. With trail_by_light the trail's
 * alpha is trail_alpha times the light, so near stars streak and far ones
 * barely do. */
typedef struct NtStarStyle {
    NtRgba color;
    const NtRgba *palette;
    size_t palette_count;
    NtRgba peak;                /* Zero alpha: the star keeps its color. */
    uint32_t glyph;             /* Glyph layers only. */
    double alpha;               /* Zero: 1. */
    double trail_alpha;
    NtTwinkle twinkle;
    uint32_t glyphs[3];         /* Glyph layers: the brighter stars' glyphs; zero: glyph. */
    bool trail_by_light;
} NtStarStyle;

/* Stars that move under a still camera. Every star, stock or from a
 * callback, is carried along velocity (world units a second) by the view's
 * time, and the field never runs out: a lattice moves as a whole, and the
 * cells around the camera are the ones it has reached by then; a list is
 * wrapped into the cube of half-size wrap around the camera (zero: the
 * layer's radius), which for a lattice only leaves out the stars beyond it
 * (zero: none). A velocity changed at some time changes where the field
 * has been carried by then: move the camera by the same amount to keep the
 * stars in their places. With trail_us the star
 * also reports where it was that much earlier, which a look's trail (or
 * the style's trail_alpha) draws as a streak. */
typedef struct NtStarDrift {
    NtVec3 velocity;
    double wrap;
    NtTimeUs trail_us;
} NtStarDrift;

typedef enum NtStarSource { NT_STARS_LATTICE, NT_STARS_LIST } NtStarSource;
typedef enum NtStarCull {
    NT_STARS_SPHERE,           /* Lattice cells whose box meets the sphere of radius. */
    NT_STARS_CUBE              /* The cube of floor(radius / cell)+1 cells (at most max_extent). */
} NtStarCull;
typedef enum NtStarOutput { NT_STARS_GLYPHS, NT_STARS_DOTS } NtStarOutput;

/* A starfield layer. A lattice fills space with per_cell stars (zero: one)
 * in each cell of size cell_size (zero: 10) within radius (zero: 100) of
 * the camera, visiting cells by z, then y, then x, ascending (z descending
 * into -Z when mirror_z). A list layer has count stars. Each star is
 * generated, projected, looked up, then drawn: glyph layers paint cells
 * (nt_cell_layer_glyph, _dot, _line under `paint`) after any trail; dot
 * layers add fragments tagged `tag` to the layer raster (a zero owner is
 * the stock tag: owner layer index + 1, detail, priority 2, braille), each
 * first passing `visible` when given, for example a depth test against a
 * scene drawn beneath (see nt_backdrop_render_over). */
typedef struct NtStarfield {
    NtStarSource source;
    double cell_size, radius;
    unsigned per_cell, max_extent;
    NtStarCull cull;
    bool mirror_z;
    size_t count;
    NtStarOutput output;
    double trail_limit;         /* Longest trail in cells (y counted twice); zero: no limit. */
    /* NULL: nt_star_hash placed in its lattice cell, or uniformly in the
     * cube of half-size radius around the camera for a list. */
    NtResult (*star)(void *user, const NtBackdropView *view, int32_t cell_x, int32_t cell_y, int32_t cell_z,
                     uint32_t index, NtStar *out);
    /* NULL: the stock look, one dot or glyph drawn as `style` says. */
    NtResult (*look)(void *user, const NtBackdropView *view, const NtStar *star, double distance, double depth,
                     NtStarLook *out);
    NtStarProject project;      /* NULL: nt_backdrop_project, scaled to samples for dots. */
    NtResult (*visible)(void *user, const NtBackdropView *view, NtCellPoint sample, double depth, bool *out);
    void *user;
    NtMixRules paint;
    NtLayerTag tag;
    NtStarStyle style;          /* The stock look as data; its twinkle also scales a custom look. */
    NtStarDrift drift;
} NtStarfield;

/* A cell layer: one optional glyph per cell, stamped with
 * nt_cell_layer_glyph (a twinkling sky, a cell texture). The glyph comes
 * from the callback, or from `stars` when there is none. */
typedef struct NtBackdropCells {
    NtResult (*cell)(void *user, const NtBackdropView *view, int32_t x, int32_t y, bool *visible,
                     uint32_t *scalar, NtRgba *color, double *alpha);
    void *user;
    NtMixRules paint;
    NtCellStars stars;
} NtBackdropCells;

/* The escape hatch: paint the resolved cells directly with <nocturne/cell_layer.h>. */
typedef struct NtBackdropPaint {
    NtResult (*paint)(void *user, const NtBackdropView *view, NtCellLayer *cells);
    void *user;
} NtBackdropPaint;

typedef enum NtBackdropLayerKind {
    NT_BACKDROP_LAYER_FIELD, NT_BACKDROP_LAYER_STARS, NT_BACKDROP_LAYER_CELLS, NT_BACKDROP_LAYER_PAINT
} NtBackdropLayerKind;

typedef struct NtBackdropLayer {
    NtBackdropLayerKind kind;
    NtBackdropField field;
    NtStarfield stars;
    NtBackdropCells cells;
    NtBackdropPaint paint;
} NtBackdropLayer;

/* Render layers in order into a frame of view->size. Sample-stage layers
 * (SAMPLES fields and dot starfields) build samples that start at
 * view->background; they are encoded into cells before the first other
 * layer, so sample-stage layers come first. A cell a dot starfield owns
 * resolves through the layer raster; the rest use the field's sampling.
 * Every callback failure stops the render. */
NtResult nt_backdrop_render(const NtBackdropLayer *layers, size_t count, const NtBackdropView *view,
                            NtFrame *frame);
/* The same over a scene already drawn into a canvas of view->size cells:
 * the scene's samples are the starting samples, a cell no star owns
 * encodes exactly as nt_canvas_cell(scene, cell, encode) would, and a
 * starfield's `visible` callback can test against the scene's depth plane. */
NtResult nt_backdrop_render_over(const NtBackdropLayer *layers, size_t count, const NtBackdropView *view,
                                 const NtCanvas *scene, NtCanvasRender encode, NtFrame *frame);

/* The stock projection: perspective along the camera's forward with a
 * horizontal field of view across view->size.columns, y halved for the
 * cell aspect, depth in [near_depth, far_depth]. Output is in cells. */
NtResult nt_backdrop_project(void *user, const NtBackdropView *view, const NtCameraPose *camera, NtVec3 world,
                             bool *visible, double *x, double *y, double *depth);

/* ---- A backdrop as a component -------------------------------------- */

/* A leaf that renders the layers into its own cells at every paint, so a
 * sky or scene field sits in a tree beneath other components. The view is
 * copied; its size becomes the node's assigned size and its time the tree
 * time of the paint (under reduced motion, the time the motion stopped).
 * Every cell is written as rendered, glyph, foreground and background,
 * over whatever lies beneath. A nonzero repaint_us repaints on that
 * cadence under full motion; with a zero repaint_us a backdrop whose view
 * has a flight or whose layers twinkle repaints 30 times a second, and
 * any other backdrop only when the tree repaints it. The layers, and
 * everything their callbacks and arrays reference, are borrowed for the
 * life of the mount. */
typedef struct NtBackdropOptions {
    const NtBackdropLayer *layers;
    size_t count;
    NtBackdropView view;
    NtTimeUs repaint_us;
} NtBackdropOptions;
NtResult nt_backdrop_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount, const NtBackdropOptions *options,
                           NtNodeId *out);
NtResult nt_backdrop_set(NtTree *tree, NtNodeId node, const NtBackdropOptions *options);
/* Whether a render of these layers under this view changes with time by
 * itself: the view flies, a stock layer twinkles or a starfield drifts. */
bool nt_backdrop_animates(const NtBackdropLayer *layers, size_t count, const NtBackdropView *view);

/* A stock lattice star: uniform position in the cell, luminance, hue and
 * phase in [0, 1), all from an integer hash of seed and the cell. */
typedef struct NtStarHash { uint32_t seed; } NtStarHash;
NtResult nt_star_hash(void *user, const NtBackdropView *view, int32_t cell_x, int32_t cell_y, int32_t cell_z,
                      uint32_t index, NtStar *out);

#ifdef __cplusplus
}
#endif
#endif
