#ifndef NOCTURNE_PLOT_H
#define NOCTURNE_PLOT_H

#include <nocturne/canvas.h>
#include <nocturne/paint_mix.h>
#include <nocturne/paint_sample.h>
#include <nocturne/skin.h>
#include <nocturne/component.h>
#include <nocturne/motion.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct NtPlotDomain { double min, max; } NtPlotDomain;
typedef struct NtPlotBounds { NtPlotDomain x, y; } NtPlotBounds;
typedef struct NtPlotViewport {
    NtPlotBounds domain;
    NtCellRect cells;
    double cell_aspect; /* Physical cell width divided by height. Zero selects 0.5. */
    bool equal_units;
} NtPlotViewport;

/* Inclusive domain, x increasing right and y increasing up. Project to
 * continuous cell edges. A constant axis places its value at the center. */
NtResult nt_plot_project(const NtPlotViewport *viewport, NtPoint value, NtPoint *out);
/* Clip a directed segment to the inclusive domain. A hidden segment leaves
 * both endpoints untouched. Endpoints and visibility are written on success. */
NtResult nt_plot_clip_segment(NtPlotBounds domain, NtPoint a, NtPoint b,
                              bool *visible, NtPoint *first, NtPoint *last);

typedef enum NtPlotKind {
    NT_PLOT_BARS, NT_PLOT_PIE, NT_PLOT_DONUT, NT_PLOT_SCATTER, NT_PLOT_LINE, NT_PLOT_EDGES
} NtPlotKind;
typedef struct NtPlotDatum { NtPoint point; NtRgba color; } NtPlotDatum;
/* A wipe uncovers the plot from its leading edge. Grow raises bars from
 * the baseline instead. Pies and donuts always sweep. */
typedef enum NtPlotRevealStyle { NT_PLOT_REVEAL_WIPE, NT_PLOT_REVEAL_GROW } NtPlotRevealStyle;
typedef struct NtPlotReveal {
    NtTimeUs start_us, duration_us;
    NtEasing easing;
    NtPlotRevealStyle style;
} NtPlotReveal;
typedef enum NtPlotMarker { NT_PLOT_MARK_POINT, NT_PLOT_MARK_PLUS } NtPlotMarker;

/* What a chart's samples are drawn over.
 *   FILL     the stock rule: the box is filled with the background and a
 *            lit cell reduces its ink samples alone.
 *   BENEATH  nothing is filled. Every sample of a lit cell starts as the
 *            cell already beneath, flattened to one color by
 *            nt_glyph_flatten with mix.rules; uncovered samples keep that ground
 *            and it is the color beneath geometric braille and blocks.
 *            Cells without ink are left as they are.
 * ink_alpha mixes each covered sample's ink over its ground (the
 * background under FILL) at that coverage by nt_rgba_mix with mix.rules; zero
 * selects 1. With FILL and a zero ink_alpha inks are used as given. */
typedef enum NtPlotGroundKind { NT_PLOT_GROUND_FILL, NT_PLOT_GROUND_BENEATH } NtPlotGroundKind;
typedef struct NtPlotGround {
    NtPlotGroundKind kind;
    double ink_alpha;
    NtMixOptions mix;
} NtPlotGround;

/* An optional paint for every lit sample, as a pattern material colors a
 * chart dot by dot: each covered sample's ink becomes the paint sampled at
 * the sample's center, in cells, with the node's upper left at origin, at
 * the given index and converted by conversion. It replaces the datum (or
 * segment) ink before the ground mix. A nonzero repaint_us repaints on
 * that cadence under full motion. The paint is borrowed for as long as the
 * options are mounted; a failing sample fails the frame. */
typedef struct NtPlotPaint {
    const NtPaint *paint;
    NtPoint origin;
    double index;
    NtRgbaConversion conversion;
    NtTimeUs repaint_us;
} NtPlotPaint;

/* One datum as it is about to be drawn: its index, the point as drawn
 * (a growing bar's value is its revealed end), the reveal progress and
 * the clock. */
typedef struct NtPlotInkAt {
    size_t index;
    NtPoint point;
    double progress;
    NtTimeUs now;
    NtMotionPolicy motion;
} NtPlotInkAt;
/* Optional ink for each datum, asked once per datum per paint. color
 * receives the datum's ink (or the foreground) and may replace it. A
 * nonzero repaint_us repaints on that cadence under full motion. The user
 * pointer must outlive the mount. */
typedef struct NtPlotInk {
    NtResult (*color)(void *user, const NtPlotInkAt *at, NtRgba *color);
    void *user;
    NtTimeUs repaint_us;
} NtPlotInk;
typedef struct NtPlotOptions {
    NtPlotKind kind;
    const NtPlotDatum *data;
    size_t count, data_limit;    /* Zero limit uses the full supplied array. */
    size_t sample_stride;        /* Zero or one uses every sample. */
    NtPlotBounds domain;
    bool auto_x, auto_y;
    double baseline;            /* Bars extend from this value to datum.y. */
    double hole_ratio;          /* Donut inner radius in (0,1). Zero selects 0.5. */
    double cell_aspect;
    bool equal_units, sample_colors, ascii;
    NtSamplingMode sampling;
    NtCellSize preferred;
    NtRgba foreground, background;
    NtPlotReveal reveal;
    /* Bars. */
    double bar_fill;            /* Centered fraction of a slot each bar covers, in (0,1]. Zero selects 0.8. */
    uint32_t bar_gap;           /* Sample columns cut from the trailing edge of a wider bar. */
    bool bar_snap;              /* Slots are whole sample columns, packed from the leading edge. */
    bool bar_horizontal;        /* Bars run left to right from the baseline, datum.y on domain.y mapped
                                   across the columns, in slots stacked from the top; slots, fill, gap
                                   and snap then count sample rows. */
    /* Pie and donut. */
    double start_degrees;       /* Where the first slice begins, clockwise from twelve o'clock. */
    double sweep_degrees;       /* Arc the slices share. Zero selects 360. */
    double visible_degrees;     /* Arc drawn from the start. Zero draws the whole sweep. */
    bool counterclockwise;
    double rim_inset;           /* Sample columns cut from the outer radius. */
    double radius;              /* Outer radius in sample columns, about center. Zero fits the circle to the box. */
    NtPoint center;             /* With a radius: the circle's center in cells from the upper left. */
    /* Optional angle rule for each sample: its offset from the center in
     * sample columns and rows, x right and y down, to the turn clockwise
     * from twelve o'clock in [0,1). Start, direction and sweep apply after. */
    NtResult (*turn)(void *user, NtPoint offset, double *turn);
    void *turn_user;
    /* Scatter, line and edges. */
    bool sample_centers;        /* Map the domain onto sample centers, so both ends land on a sample. */
    NtPlotMarker marker;        /* Scatter mark. */
    NtSampleAverage average;    /* How mixed samples in one cell combine. */
    NtLineRule line_rule;       /* How lines and edges choose their samples. */
    NtPlotGround ground;
    NtCellRule cell_rule;       /* Cell sampling of lit tiles. */
    NtPlotInk ink;
    NtPlotPaint sample_paint;
} NtPlotOptions;

/* The mount owns the dataset. Bars use datum.y, pies and donuts use
 * nonnegative datum.y weights, edges take consecutive endpoint pairs.
 * Set replaces the complete configuration and dataset on success. */
NtResult nt_plot_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                       const NtPlotOptions *options, NtNodeId *out);
NtResult nt_plot_set(NtTree *tree, NtNodeId node, const NtPlotOptions *options);

/* STROKES draws five-row, three-column characters, one glyph per cell.
 * SEGMENTS draws seven-segment characters on the 2 by 4 sample grid, in
 * equal slots that fill the assigned box, so the digits scale with it.
 * Neighbouring digits are one whole cell apart (the last has no gap after
 * it, a lone digit fills the box), so strokes never touch under any
 * sampling. A digit narrower than two cells is not drawn.
 * BLOCKS draws seven segments in a four-column, five-row slot of whole
 * cells, one blank column apart: the top and middle strokes span the two
 * inner columns of rows 0 and 2 in a lower-half glyph, the bottom stroke
 * the inner columns of row 4 in an upper-half glyph, and each vertical
 * stroke one full cell at an outer column of row 1 or 3.
 * CELLS draws each character from a caller's face, any slot size: see
 * NtDigitsCellFace. BLOCKS is the stock face of that kind. */
typedef enum NtDigitsFace { NT_DIGITS_STROKES, NT_DIGITS_SEGMENTS, NT_DIGITS_BLOCKS, NT_DIGITS_CELLS } NtDigitsFace;

/* One cell of a character in a cell face: its glyph (empty leaves the cell
 * untouched) and the segment, 0 to 7 in NtDigitsSegment order, whose ink
 * colors it. */
typedef struct NtDigitsCell { NtGlyph glyph; uint32_t segment; } NtDigitsCell;
/* A character slot of columns by rows face cells, slots gap face columns
 * apart; each face cell covers scale by scale cells. cell describes face
 * cell (x, y) of a character, which is any byte of the text or value. */
typedef struct NtDigitsCellFace {
    uint32_t columns, rows, gap;
    NtResult (*cell)(void *user, char character, uint32_t x, uint32_t y, NtDigitsCell *out);
    void *user;
} NtDigitsCellFace;

/* One lit segment: its character slot from the left, and its place in the
 * order top, upper right, lower right, bottom, lower left, upper left,
 * middle. A decimal point and a colon report segment 7. */
typedef struct NtDigitsSegment {
    uint32_t slot, segment;
    NtTimeUs now;
    NtMotionPolicy motion;
} NtDigitsSegment;
/* Optional ink for the segments face. color receives the foreground and
 * may replace it. A nonzero repaint_us repaints on that cadence under
 * full motion. The user pointer must outlive the mount. */
typedef struct NtDigitsInk {
    NtResult (*color)(void *user, NtDigitsSegment segment, NtRgba *color);
    void *user;
    NtTimeUs repaint_us;
} NtDigitsInk;

typedef struct NtDigitsOptions {
    int64_t value;
    uint8_t fractional_digits;   /* Decimal placement, from 0 to 18. */
    bool ascii;
    NtRgba foreground, background;
    NtDigitsFace face;
    uint8_t minimum_digits;      /* Pad the whole part with leading zeros, up to 19. */
    NtGlyph glyph;               /* Strokes face: the cell glyph. Empty selects a full block. */
    uint32_t stroke;             /* Segments face: thickness in samples. Zero selects 2. */
    NtSamplingMode sampling;     /* Segments face. */
    NtSampleAverage average;
    NtDigitsInk ink;              /* Segments and blocks faces. */
    NtByteView text;              /* Nonempty replaces the value; see below. */
    uint32_t scale;               /* Strokes and blocks faces: each face cell covers scale by scale cells. Zero selects 1. */
    NtGlyph low_glyph, high_glyph; /* Blocks face: the lower- and upper-half strokes. Empty selects ▄ and ▀. */
    NtDigitsCellFace cells;       /* Cells face. */
    /* Segments face: a wipe uncovers the digits from the left, sample
     * column by sample column (the reveal style is unused); the ground and
     * cell rule are the plot's. */
    NtPlotReveal reveal;
    NtPlotGround ground;
    NtCellRule cell_rule;
    NtPlotPaint sample_paint;
} NtDigitsOptions;

/* Draw a signed fixed-point number, or the characters of text: one slot
 * per byte, with digits, '-', '.' and ':' drawn and any other byte left as
 * a blank slot (a cell face decides for itself), at most 40 bytes. A cell
 * face needs a callback and a nonempty slot, and a callback that fails or
 * names a segment past 7 for a glyph fails the frame with CALLBACK_FAILED.
 * The mount copies the text. In the blocks face, glyph is the vertical
 * stroke (empty selects a full block). An invalid face, sampling mode,
 * average or glyph fails with INVALID_ARGUMENT, and longer text with
 * OUT_OF_RANGE. */
NtResult nt_digits_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                         const NtDigitsOptions *options, NtNodeId *out);
NtResult nt_digits_set(NtTree *tree, NtNodeId node, const NtDigitsOptions *options);

#ifdef __cplusplus
}
#endif
#endif
