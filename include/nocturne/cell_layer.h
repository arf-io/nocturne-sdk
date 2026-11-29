#ifndef NOCTURNE_CELL_LAYER_H
#define NOCTURNE_CELL_LAYER_H

#include <nocturne/frame.h>
#include <nocturne/mix.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A cell layer is a grid of resolved terminal cells (one scalar, a
 * foreground and a background) for painting after sample resolution:
 * glyph stamps, braille dot accumulation, background tints, and local
 * layers composited onto a host. Colors are opaque RGB; alpha channels
 * are ignored on input and written as 255. */
typedef struct NtLayerCell {
    uint32_t scalar;               /* Unicode scalar; 32 is a space. */
    NtRgba foreground, background;
} NtLayerCell;

/* Painting mixes and flattens by the rules of <nocturne/mix.h>, glyphs
 * classified as single scalars. The layer's stock rules mix by
 * ROUND_WEIGHTED and flatten by HALF_BLOCKS; pass those explicitly to
 * nt_rgba_mix and nt_glyph_flatten to agree with a layer painted with zero
 * rules. Results are opaque. */

typedef struct NtCellLayer NtCellLayer;

NtResult nt_cell_layer_create(const NtAllocator *allocator, NtCellSize size, NtCellLayer **out);
void nt_cell_layer_destroy(NtCellLayer *layer);
NtCellSize nt_cell_layer_size(const NtCellLayer *layer);
NtResult nt_cell_layer_fill(NtCellLayer *layer, NtLayerCell cell);
NtResult nt_cell_layer_get(const NtCellLayer *layer, NtCellPoint at, NtLayerCell *out);
NtResult nt_cell_layer_set(NtCellLayer *layer, NtCellPoint at, NtLayerCell cell);

/* Copy a frame's lead cells (continuations become spaces with their
 * styles) into a layer of the same size, or a layer into a frame. Writing
 * a frame stores each scalar as one column with owner zero. */
NtResult nt_cell_layer_read_frame(NtCellLayer *layer, const NtFrame *frame);
NtResult nt_cell_layer_write_frame(const NtCellLayer *layer, NtFrame *frame);

/* Painting. Positions outside the layer are ignored, not errors. */

/* Stamp a glyph: the background becomes the flattened cell and the
 * foreground mixes from it toward color by alpha. */
NtResult nt_cell_layer_glyph(NtCellLayer *layer, NtCellPoint at, uint32_t scalar, NtRgba color,
                             double alpha, NtMixRules rules);
/* Mix the background toward color by alpha. With flatten, start from the
 * flattened cell rather than the stored background. */
NtResult nt_cell_layer_tint(NtCellLayer *layer, NtCellPoint at, NtRgba color, double alpha,
                            bool flatten, NtMixRules rules);
/* Light one braille dot at a sample of the 2 by 4 grid (sample x / 2,
 * y / 4 is the cell). A cell that is not braille becomes an empty braille
 * cell over its flattened color first. The foreground mixes from the
 * background toward color by alpha, so the last dot sets the cell's ink. */
NtResult nt_cell_layer_dot(NtCellLayer *layer, NtCellPoint sample, NtRgba color, double alpha,
                           NtMixRules rules);
/* A braille line between cell-unit points: clip to the sample grid, round
 * each clipped end to the nearest sample, then light max(|dx|, |dy|, 1)+1
 * evenly spaced samples, each rounded to nearest. */
NtResult nt_cell_layer_line(NtCellLayer *layer, double x0, double y0, double x1, double y1,
                            NtRgba color, double alpha, NtMixRules rules);

/* Place a local layer onto a host. Each source cell maps through place
 * (NULL: floor(origin + source - pivot + 0.5) per axis). A source cell
 * whose background equals key contributes no background; one whose scalar
 * is a space or whose foreground equals key contributes no glyph. A
 * background mixes the flattened host toward it by background_weight; a
 * glyph is then stamped with foreground_weight. Cells run in row order. */
typedef struct NtCellPlacement {
    bool (*place)(void *context, NtCellPoint source, NtCellPoint *destination);
    void *context;
} NtCellPlacement;
typedef struct NtCellCompositeOptions {
    double origin_x, origin_y;
    NtCellPoint pivot;
    NtCellPlacement placement;
    double foreground_weight, background_weight;
    NtRgba key;
    NtMixRules rules;
} NtCellCompositeOptions;
/* Both weights one, black key, pivot and origin zero, stock rules. */
NtCellCompositeOptions nt_cell_composite_options_default(void);
NtResult nt_cell_layer_composite(NtCellLayer *host, const NtCellLayer *source,
                                 const NtCellCompositeOptions *options);

#ifdef __cplusplus
}
#endif
#endif
