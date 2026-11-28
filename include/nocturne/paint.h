#ifndef NOCTURNE_PAINT_H
#define NOCTURNE_PAINT_H

#include <nocturne/present.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct NtPaintContext NtPaintContext;
/* The returned clip is in component-local coordinates. */
NtCellRect nt_paint_clip(const NtPaintContext *paint);
NtResult nt_paint_glyph(NtPaintContext *paint, NtCellPoint lead, NtByteView glyph,
                       uint8_t columns, NtCellStyle style);
NtResult nt_paint_fill(NtPaintContext *paint, NtCellRect bounds, NtRgba color);
NtResult nt_paint_erase_glyph(NtPaintContext *paint, NtCellPoint lead);
/* The tree time and motion policy of the latest tick. A component that
 * derives its look from time reads them here instead of keeping a clock. */
NtTimeUs nt_paint_time(const NtPaintContext *paint);
NtMotionPolicy nt_paint_motion(const NtPaintContext *paint);

/* One glyph a component is about to write, by any route. */
typedef struct NtPaintCell {
    NtCellPoint lead;        /* Component-local. */
    NtByteView glyph;        /* May be replaced; the bytes must outlive the callback. */
    uint8_t columns;
    NtCellStyle style;
    NtCellSize assigned;     /* The component's assigned size. */
    NtTimeUs now;
    NtMotionPolicy motion;
    uint32_t sequence;       /* Glyphs the component offered before this one in this paint. */
} NtPaintCell;

/* One background fill a component is about to write. */
typedef struct NtPaintFill {
    NtCellRect bounds;       /* Component-local. */
    NtRgba color;
    NtCellSize assigned;
    NtTimeUs now;
    NtMotionPolicy motion;
} NtPaintFill;

/* One cell a glyph or fill is about to change, for a hook that composites
 * by its own rule. beneath is what the cell holds now: the covering glyph
 * (empty for none) with its foreground, and the cell's background. glyph
 * and style arrive as written, after the glyph and fill callbacks (a fill
 * brings the glyph beneath and its foreground, with the fill color as
 * background), and the cell stores them exactly as the callback leaves
 * them. An empty glyph clears the cell. Replacement bytes must outlive the
 * callback. Under a fill, a cell covered by a wide glyph keeps that glyph
 * and its foreground. */
typedef struct NtPaintBlend {
    NtCellPoint lead;        /* Component-local. */
    bool fill;
    NtByteView beneath_glyph;
    NtCellStyle beneath;
    NtByteView glyph;
    NtCellStyle style;
    NtCellSize assigned;
    NtTimeUs now;
    NtMotionPolicy motion;
} NtPaintBlend;

/* A paint hook restyles, augments or replaces what one mounted node draws,
 * for a stock component as much as a custom one. Every member is optional.
 *   glyph    runs for each glyph the component writes: single glyphs,
 *            label and editor text, text effects, sampled canvases and
 *            rasters alike. It can change the glyph, its columns, its
 *            colors and its position, or clear *keep to drop it.
 *   fill     runs for each background fill, with the same powers.
 *   before   paints beneath the component's own output.
 *   after    paints above it.
 *   replace  skips the component's own paint, leaving before and after.
 *   repaint_us  repaints the node on this cadence under full motion, so
 *            a hook can animate a component that is otherwise static.
 *   blend    replaces the stock compositing of every cell the component
 *            writes: it decides the glyph and colors the cell keeps.
 * Hook output is owned by the node, clipped to it and not passed back
 * through the glyph or fill callbacks. Cells composited from another frame
 * (projected panels) are not offered. A failing callback fails the frame. */
typedef struct NtPaintHook {
    NtResult (*glyph)(void *user, NtPaintCell *cell, bool *keep);
    NtResult (*before)(void *user, NtPaintContext *paint, NtCellSize assigned);
    NtResult (*after)(void *user, NtPaintContext *paint, NtCellSize assigned);
    bool replace;
    NtTimeUs repaint_us;
    void *user;
    NtResult (*fill)(void *user, NtPaintFill *fill, bool *keep);
    NtResult (*blend)(void *user, NtPaintBlend *cell);
} NtPaintHook;

#ifdef __cplusplus
}
#endif
#endif
