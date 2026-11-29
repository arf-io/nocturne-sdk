#ifndef NOCTURNE_PAINT_MIX_H
#define NOCTURNE_PAINT_MIX_H

#include <nocturne/component.h>
#include <nocturne/mix.h>
#include <nocturne/skin.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Mixing paints over what is already in the frame, in encoded sRGB with an
 * exact coverage instead of the surface's linear-light byte alpha, by the
 * rules of <nocturne/mix.h>. Stock rules mix by ROUND_NEAREST and flatten
 * by COVERAGE. A cell keeps its glyph unless an option removes or restyles
 * it. */

/* A color mixed over the frame at a coverage. A zero alpha draws nothing. */
typedef struct NtTint { NtRgba color; double alpha; } NtTint;

typedef enum NtMixInk {
    NT_MIX_INK_KEEP,          /* Leave every glyph's ink. */
    NT_MIX_INK_TINTED,        /* Tint the ink of glyphs whose class has tint set. */
    NT_MIX_INK_ALL            /* Tint the ink of every glyph. */
} NtMixInk;
typedef enum NtMixErase {
    NT_MIX_ERASE_NONE, NT_MIX_ERASE_TEXT, /* Every glyph that is not decorative. */
    NT_MIX_ERASE_ALL
} NtMixErase;
/* A zero record keeps glyphs and their ink and uses the stock rules.
 *   rules  every mix these options drive and the flatten a glyph written
 *          over a cell folds the cell to. A classify callback also decides
 *          which glyphs a fill tints or erases; otherwise nt_glyph_ink. */
typedef struct NtMixOptions {
    NtMixInk ink;
    NtMixErase erase;
    NtMixRules rules;
    NtWidthPolicy width;      /* Measure glyphs under this policy; zero writes every glyph one column. */
} NtMixOptions;

/* Mix color into the background of each visible cell in local bounds. A
 * NULL options pointer is the zero record. Erasing keeps the mixed
 * background. Alpha must be finite. */
NtResult nt_paint_mix_fill(NtPaintContext *paint, NtCellRect bounds, NtRgba color, double alpha,
                           const NtMixOptions *options);
/* Write one single-column glyph whose ink is color mixed over the cell at
 * alpha. The background first folds in the coverage of the glyph it
 * replaces. Nonpositive alpha writes nothing. The node's glyph hook sees
 * the mixed colors and may restyle or drop the glyph. */
NtResult nt_paint_mix_glyph(NtPaintContext *paint, NtCellPoint lead, NtByteView glyph, NtRgba color,
                            double alpha, const NtMixOptions *options);
/* Write one glyph over a scrim: the background folds in the replaced
 * glyph's coverage and then mixes toward the scrim color, and the ink
 * mixes over that background. A zero scrim alpha is nt_paint_mix_glyph.
 * A cluster that measures wide under a nonzero options->width writes two
 * columns. */
NtResult nt_paint_mix_cell(NtPaintContext *paint, NtCellPoint lead, NtByteView glyph, NtTint ink, NtTint scrim,
                           const NtMixOptions *options);
/* Read the cell at a local position as it stands under this paint. False
 * when the cell is outside the node's visible clip. */
bool nt_paint_peek(const NtPaintContext *paint, NtCellPoint local, NtCellView *out);

/* ---- Layers ---------------------------------------------------------
 * Per-cell ink: the cell is node-local, index counts the run's clusters
 * (text) or the frame's position (see below). Set the tint to restyle. */
typedef NtResult (*NtMixInkAt)(void *user, NtCellPoint cell, size_t index, NtTimeUs now, NtTint *ink);

/* A run of text mixed over what lies beneath, one cluster per cell from
 * the node's origin; a hard break starts the next row at column zero.
 * Nothing wraps; cells past the node are dropped. Text is copied. */
typedef struct NtMixTextOptions {
    NtByteView text;
    NtTint ink, scrim;
    NtMixInkAt ink_at;
    void *user;
    NtMixOptions mix;
    NtTimeUs repaint_us;       /* Repaint cadence under full motion; zero for none. */
} NtMixTextOptions;
NtResult nt_mix_text_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount, const NtMixTextOptions *options,
                           NtNodeId *out);
NtResult nt_mix_text_set(NtTree *tree, NtNodeId node, const NtMixTextOptions *options);

/* A frame around the node, mixed over what lies beneath. Top and bottom
 * rows are drawn first, column by column, then the sides. The ink index is
 * the cell's offset along its side: x for the top, the node's width plus
 * height plus x for the bottom, y for the left and the width plus y for
 * the right. Empty strokes fall back to the square set. */
typedef struct NtMixFrameOptions {
    NtBorderGlyphs glyphs;
    NtTint ink, scrim;
    NtMixInkAt ink_at;
    void *user;
    NtMixOptions mix;
    NtTimeUs repaint_us;
} NtMixFrameOptions;
NtResult nt_mix_frame_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount, const NtMixFrameOptions *options,
                            NtNodeId *out);
NtResult nt_mix_frame_set(NtTree *tree, NtNodeId node, const NtMixFrameOptions *options);

#ifdef __cplusplus
}
#endif
#endif
