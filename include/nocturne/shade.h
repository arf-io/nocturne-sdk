#ifndef NOCTURNE_SHADE_H
#define NOCTURNE_SHADE_H

#include <nocturne/cell_layer.h>
#include <nocturne/mix.h>
#include <nocturne/motion.h>
#include <nocturne/paint.h>
#include <nocturne/surface.h>

#ifdef __cplusplus
extern "C" {
#endif

/* One drawn cell as a shade callback reads and writes it. */
typedef struct NtShadeCell {
    NtByteView glyph;   /* Empty for a cell with background only. */
    uint8_t columns;    /* 1 or 2 when a glyph is present. */
    NtCellStyle style;
} NtShadeCell;

typedef struct NtShadeSample {
    NtCellPoint position;    /* Region-local. */
    NtCellSize size;         /* The shaded region. */
    NtTimeUs now;
    NtMotionPolicy motion;
    NtShadeCell below;       /* The cell as drawn so far. A continuation reports no glyph. */
    NtCellPoint cell;        /* The same cell in its target: view-local, or the layer's cell. */
    const NtMixRules *rules; /* The target's mix rules, its stock resolved, for mixing over below. */
} NtShadeSample;

/* *out starts as the cell below and *keep as true. Clearing *keep leaves
 * the cell unchanged. Glyph bytes written to *out must outlive the
 * callback (static or the context's storage); the SDK copies them when it
 * returns. A two-column glyph that would leave the region is written as
 * its background only. One callback shape serves a frame (nt_surface_shade,
 * nt_paint_shade, the shade view of <nocturne/paint_view.h>) and a cell
 * layer (nt_cell_layer_shade). */
typedef NtResult (*NtCellShade)(void *context, const NtShadeSample *sample, NtShadeCell *out, bool *keep);

/* Mixing over what is beneath, by the rules of <nocturne/mix.h> (NULL is
 * the zero record), with opaque results; pass sample->rules to agree with
 * the target. A tint mixes the background toward color by alpha, starting
 * from the color the cell flattens to when flatten is set; the glyph and
 * its ink stay. A glyph is written in one column over the color the cell
 * flattens to, which becomes its background, with its ink mixed from that
 * color toward color by alpha. The glyph bytes are borrowed. */
NtShadeCell nt_shade_tint(NtShadeCell cell, NtRgba color, double alpha, bool flatten, const NtMixRules *rules);
NtShadeCell nt_shade_glyph(NtShadeCell cell, NtByteView glyph, NtRgba color, double alpha, const NtMixRules *rules);

/* Rewrite every visible cell of a view-local region from what is already
 * drawn there: translucent and tinted glass, dimmed backdrops, procedural
 * and textured fills sampled per cell or per subcell, scanlines. Cells are
 * visited row by row and the region publishes atomically on success. The
 * callback must not reenter the frame. */
NtResult nt_surface_shade(const NtSurfaceView *view, NtCellRect local, NtTimeUs now, NtMotionPolicy motion,
                          NtCellShade shade, void *context, NtOwnerToken owner);
/* With the paint context's time and motion. The mounted node owns every write. */
NtResult nt_paint_shade(NtPaintContext *paint, NtCellRect local, NtCellShade shade, void *context);
/* Rewrite every cell of a region of a cell layer, clipped to the layer, in
 * row order, by the layer's rules (sample->rules: the given ones with the
 * layer's stock). A cell reads below as its scalar in one column (a space
 * is " ") and stores the one scalar written back: an empty glyph is a
 * space, and a glyph of more than one scalar is INVALID_ARGUMENT. Colors
 * are stored opaque. Cells before a failure stay written. */
NtResult nt_cell_layer_shade(NtCellLayer *layer, NtCellRect bounds, NtTimeUs now, NtMotionPolicy motion,
                             NtMixRules rules, NtCellShade shade, void *context);

/* Subcell sampling: a shade that paints a field by sampling it at fixed
 * points inside each cell and encoding the samples as glyph and colors.
 *   CELL         one sample at the center becomes the background; a blank
 *                glyph takes the ink.
 *   UPPER_LOWER  samples at a quarter and three quarters of the height
 *                become the ink and background of an upper half block.
 *   LEFT_RIGHT   the same across the width, for a left half block.
 *   BRAILLE      eight dots at the centers of a 2 x 4 grid; a dot is
 *                raised when its sample level exceeds its threshold. The
 *                ink is the center sample and the background is paper. */
typedef enum NtSubcellLayout {
    NT_SUBCELL_CELL, NT_SUBCELL_UPPER_LOWER, NT_SUBCELL_LEFT_RIGHT, NT_SUBCELL_BRAILLE
} NtSubcellLayout;

typedef struct NtSubcellQuery {
    NtPoint position;        /* Region-local, in cells; (0,0) is the region's upper left. */
    NtCellSize size;         /* The shaded region. */
    NtTimeUs now;
    NtMotionPolicy motion;
} NtSubcellQuery;

/* Return the field's color and a level in any range; only braille reads
 * the level. */
typedef NtResult (*NtSubcellSample)(void *context, const NtSubcellQuery *query, NtRgba *color, double *level);
/* Dots are numbered row-major, left then right, top to bottom, 0..7. */
typedef NtResult (*NtSubcellThreshold)(void *context, NtCellPoint cell, unsigned dot, double *out);

typedef struct NtSubcellPaint {
    NtSubcellLayout layout;
    NtSubcellSample sample;
    void *sample_context;
    NtSubcellThreshold threshold;  /* NULL raises a dot whose level exceeds .5. */
    void *threshold_context;
    NtRgba ink, paper;             /* Ink of CELL; paper beneath BRAILLE. */
} NtSubcellPaint;

/* An NtCellShade whose context is a const NtSubcellPaint. Use it directly
 * as a panel background or call it from a shade that adds to it. Glyph
 * bytes are static. */
NtResult nt_shade_subcells(void *paint, const NtShadeSample *sample, NtShadeCell *out, bool *keep);

#ifdef __cplusplus
}
#endif
#endif
