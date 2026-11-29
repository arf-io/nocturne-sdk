#ifndef NOCTURNE_CANVAS_H
#define NOCTURNE_CANVAS_H

#include <nocturne/blend.h>
#include <nocturne/frame.h>
#include <nocturne/mix.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum NtSamplingMode {
    NT_SAMPLE_CELL,
    NT_SAMPLE_HALF_BLOCK,
    NT_SAMPLE_BRAILLE,
    NT_SAMPLE_HYBRID
} NtSamplingMode;

typedef struct NtCanvasPixel {
    NtRgba color;
    NtOwnerToken owner;
    bool covered;                  /* Geometric coverage, independent of brightness. */
    uint64_t stamp;                /* Draw order: the canvas numbers each sample write from one. */
} NtCanvasPixel;

typedef struct NtCellSamples {
    NtCanvasPixel pixels[8];       /* Row-major 2 by 4, top-left first. */
    NtRgba background[8];          /* Colors beneath geometric fragments. */
} NtCellSamples;

typedef struct NtSampledCell {
    char glyph[4];                 /* Null-terminated UTF-8. */
    size_t glyph_size;             /* Excludes the terminator. */
    NtCellStyle style;
    NtOwnerToken owner;
} NtSampledCell;

NtResult nt_sampling_mode_parse(const char *name, NtSamplingMode *out);
/* Pure sample reduction. Geometric braille preserves all eight dots,
 * including a full mask. Output colors are straight RGBA8. */
NtResult nt_cell_sample(const NtCellSamples *samples, NtSamplingMode mode, NtSampledCell *out);

/* How the samples behind one cell color are combined. Every rule weights
 * a sample by its alpha.
 *   LINEAR  mean in linear light. The stock rule, used by nt_cell_sample.
 *   SRGB    integer mean of the encoded channels, rounded to nearest.
 *   SRGB_FLOOR  the same mean rounded down.
 *   OKLAB   mean of OKLab lightness and both opponent axes.
 *   OKLCH   mean lightness and chroma with a chroma-weighted circular
 *           mean of hue, so mixed hues keep their saturation.
 *   HSL     mean saturation and lightness with a saturation-weighted
 *           circular mean of hue.
 *   LAST    no mixing: the last contributing sample in row-major order.
 *   NEWEST  no mixing: the most recently drawn sample, by stamp, so the
 *           latest stroke through a cell sets its color. Equal stamps and
 *           colors without one fall back to LAST. */
typedef enum NtSampleAverage {
    NT_AVERAGE_LINEAR, NT_AVERAGE_SRGB, NT_AVERAGE_SRGB_FLOOR, NT_AVERAGE_OKLAB, NT_AVERAGE_OKLCH,
    NT_AVERAGE_HSL, NT_AVERAGE_LAST, NT_AVERAGE_NEWEST
} NtSampleAverage;
typedef struct NtSampleOptions { NtSamplingMode mode; NtSampleAverage average; } NtSampleOptions;
NtResult nt_cell_sample_with(const NtCellSamples *samples, NtSampleOptions options, NtSampledCell *out);
/* What cell sampling writes for a tile with geometric coverage.
 *   MEAN   the stock rule: a space over the mean of all eight samples.
 *   BLOCK  a full block in the mean of the covered samples over the mean
 *          of the eight colors beneath them, as geometric braille colors
 *          its dots, so a partly covered tile shows its ink at full
 *          strength. A tile without coverage keeps the stock rule.
 * Other modes ignore the rule. */
typedef enum NtCellRule { NT_CELL_RULE_MEAN, NT_CELL_RULE_BLOCK } NtCellRule;
NtResult nt_cell_sample_rule(const NtCellSamples *samples, NtSampleOptions options, NtCellRule cell,
                             NtSampledCell *out);

typedef struct NtCanvas NtCanvas;

typedef struct NtCanvasInk {
    NtRgba color;
    NtOwnerToken owner;
    const NtCompositeOptions *composite;
} NtCanvasInk;

/* Coordinates are signed sample-grid positions. Each cell encodes a 2 by
 * 4 sample tile when rasterized. Either sample extent may be zero. */
NtResult nt_canvas_create(const NtAllocator *allocator, NtCellSize samples, NtCanvas **out);
void nt_canvas_destroy(NtCanvas *canvas);
NtCellSize nt_canvas_size(const NtCanvas *canvas);
NtResult nt_canvas_clear(NtCanvas *canvas, NtRgba background);
NtResult nt_canvas_pixel(const NtCanvas *canvas, NtCellPoint sample, NtCanvasPixel *out);

/* Draw clipped primitives with the supplied ink. Lines include endpoints.
 * Filled triangles include their edges, with a collinear triangle drawing
 * the outer segment. Rectangle dimensions are sample counts. Errors
 * preserve the previous canvas. */
NtResult nt_canvas_point(NtCanvas *canvas, NtCellPoint point, NtCanvasInk ink);
NtResult nt_canvas_line(NtCanvas *canvas, NtCellPoint a, NtCellPoint b, NtCanvasInk ink);
/* How a line chooses its samples.
 *   ROUNDED    the stock rule: the nearest sample to the exact line along
 *              the major axis, halves rounding away from the lower end.
 *   BRESENHAM  integer error stepping from a toward b; on a tie the rule
 *              depends on the direction of travel.
 *   CUT_BRESENHAM  the segment is first cut to the canvas, each crossing
 *              placed by an integer quotient truncated toward zero, and
 *              the cut segment is stepped as BRESENHAM. */
typedef enum NtLineRule { NT_LINE_ROUNDED, NT_LINE_BRESENHAM, NT_LINE_CUT_BRESENHAM } NtLineRule;
NtResult nt_canvas_line_with(NtCanvas *canvas, NtCellPoint a, NtCellPoint b, NtCanvasInk ink, NtLineRule rule);
NtResult nt_canvas_triangle(NtCanvas *canvas, NtCellPoint a, NtCellPoint b, NtCellPoint c,
                             NtCanvasInk ink);
NtResult nt_canvas_fill(NtCanvas *canvas, NtCellRect rect, NtCanvasInk ink);
NtResult nt_canvas_border(NtCanvas *canvas, NtCellRect rect, NtCanvasInk ink);

/* Depth-tested fragments. A canvas gains a depth plane the first time
 * nt_canvas_depth_clear is called. Each sample then remembers one depth,
 * and nt_canvas_fragment draws one sample through a depth test, a mix and
 * a conditional depth write. The two-dimensional primitives above ignore
 * the plane and leave it untouched. Depth is any finite number; the rule
 * decides which direction is nearer. */
typedef enum NtDepthCompare {
    NT_DEPTH_LESS, NT_DEPTH_LESS_EQUAL, NT_DEPTH_GREATER, NT_DEPTH_GREATER_EQUAL, NT_DEPTH_ALWAYS
} NtDepthCompare;

typedef struct NtCanvasFragment {
    NtCellPoint sample;
    double depth;
    NtCanvasInk ink;
    uint32_t opacity;              /* Numerator over NtDepthRule.opacity_scale. */
} NtCanvasFragment;

typedef struct NtFragmentBlend {
    NtCellPoint sample;
    NtRgba backdrop, source;
    double depth, stored_depth;
    uint32_t opacity, opacity_scale;
} NtFragmentBlend;

/* A zero rule passes nearer-is-smaller fragments, composites by ink alpha
 * and always writes depth.
 *   mix              how a passing fragment joins the color beneath it.
 *                    STOCK sends ink.composite through the stock
 *                    compositor, the fragment opacity scaling the ink
 *                    alpha. Any other rounding of <nocturne/mix.h> mixes
 *                    the encoded channels by the opacity over
 *                    opacity_scale, ignoring ink alpha: RATIO_NEAREST and
 *                    RATIO_FLOOR are the exact integer interpolations.
 *   opacity_scale    zero ignores NtCanvasFragment.opacity (fully opaque).
 *                    Otherwise opacity / opacity_scale is the coverage of
 *                    the fragment and a zero opacity draws nothing.
 *   write_threshold  a passing fragment stores its depth only when its
 *                    opacity is at least this numerator, so translucent
 *                    fragments can leave the depth of what is behind them.
 *   blend            replaces the mix. It returns the new sample color. */
typedef struct NtDepthRule {
    NtDepthCompare compare;
    NtMixRounding mix;
    uint32_t opacity_scale, write_threshold;
    NtResult (*blend)(void *user, const NtFragmentBlend *fragment, NtRgba *out);
    void *user;
} NtDepthRule;

/* Allocate the depth plane if needed and set every sample to depth. */
NtResult nt_canvas_depth_clear(NtCanvas *canvas, double depth);
/* WRONG_PHASE until the canvas has a depth plane. */
NtResult nt_canvas_depth(const NtCanvas *canvas, NtCellPoint sample, double *out);
/* A NULL rule is the zero rule. Samples outside the canvas are skipped.
 * *drawn, when given, reports whether the fragment passed and drew. */
NtResult nt_canvas_fragment(NtCanvas *canvas, const NtDepthRule *rule, NtCanvasFragment fragment,
                            bool *drawn);

/* Which samples count as lit when a tile becomes a cell.
 *   GEOMETRIC  every sample a primitive or fragment covered.
 *   CONTRAST   covered samples whose color differs from the canvas
 *              background; ink in the background color reads as empty. */
typedef enum NtCanvasCoverage { NT_COVERAGE_GEOMETRIC, NT_COVERAGE_CONTRAST } NtCanvasCoverage;
typedef struct NtCanvasRender {
    NtSampleOptions sample;
    NtCanvasCoverage coverage;
} NtCanvasRender;

/* Create a frame with ownership of its glyph bytes. The optional allocator
 * belongs to the resulting frame. Edge samples outside the canvas use
 * its background. Errors preserve the caller's output pointer. */
NtResult nt_canvas_render(const NtCanvas *canvas, NtSamplingMode mode,
                           const NtAllocator *allocator, NtFrame **out);
NtResult nt_canvas_render_with(const NtCanvas *canvas, NtCanvasRender options,
                                const NtAllocator *allocator, NtFrame **out);
/* Reduce the tile of one cell without building a frame. */
NtResult nt_canvas_cell(const NtCanvas *canvas, NtCellPoint cell, NtCanvasRender options,
                        NtSampledCell *out);

#ifdef __cplusplus
}
#endif
#endif
