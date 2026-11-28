#ifndef NOCTURNE_MATERIAL_H
#define NOCTURNE_MATERIAL_H

#include <nocturne/paint.h>
#include <nocturne/paint_mix.h>
#include <nocturne/paint_sample.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Paint a mounted node's colors from NtPaint samples, so a material (any
 * paint kind: solid, gradient, palette, channel tracks or a sampler
 * callback) colors a stock component. Install with nt_tree_set_paint_hook.
 *   ink       Recolors every glyph the node writes, label and editor
 *             text included. NULL leaves glyph ink alone.
 *   fill      Fills the node's area beneath its own output, cell by cell.
 *   origin    Where the node's local (0, 0) lies in the paint's space,
 *             normally the node's position on screen, so a pattern lines
 *             up across nodes. Each cell samples at origin + local, plus
 *             one half when centers is set.
 *   index     The sample index for every cell of the node.
 *   ink_opacity, fill_opacity  Multiply the sampled alpha. Zero is opaque.
 *   conversion  How sampled colors become bytes; zero is the stock rule.
 *   repaint_us  Repaint cadence under full motion; zero is every 20 ms.
 *   mix       Optional: the node's fills and glyphs are written by the
 *             encoded-sRGB rule of <nocturne/paint_mix.h> instead of the
 *             surface's linear-light blend (see NtMaterialMix).
 *   painting  Set by the hook while its node paints; leave it zero.
 * The record and the paints it points to are borrowed for as long as the
 * hook is installed, and the record is written while the node paints. */
/* How a node's own writes mix over the frame, as the original engine mixed
 * every translucent widget, panel and glyph.
 *   fill_alpha  The exact coverage of each fill; zero uses the fill
 *               color's alpha / 255. Fills go through nt_paint_mix_fill
 *               with the fill options (stock: half blocks and braille
 *               beneath take the tint, as the original did).
 *   ink_alpha   The same for glyph ink. A single-column glyph goes through
 *               nt_paint_mix_glyph with the glyph options: it folds the
 *               coverage of the glyph it replaces into the background and
 *               mixes its ink over that. Its own background is not written;
 *               a node's background comes from its fills. Wide glyphs are
 *               written as the component wrote them. */
typedef struct NtMaterialMix {
    double fill_alpha, ink_alpha;
    NtMixOptions fill, glyph;
} NtMaterialMix;
typedef struct NtMaterialHook {
    const NtPaint *ink, *fill;
    NtCellPoint origin;
    bool centers;
    double index;
    double ink_opacity, fill_opacity;
    NtRgbaConversion conversion;
    NtTimeUs repaint_us;
    const NtMaterialMix *mix;
    NtPaintContext *painting;
} NtMaterialHook;

/* The paint hook for a material record. Invalid paints or mix options fail
 * the frame. */
NtPaintHook nt_material_hook(NtMaterialHook *material);

/* One sample of a paint as RGBA at a cell, through a material record. */
NtResult nt_material_sample(const NtMaterialHook *material, const NtPaint *paint,
                            NtCellPoint local, NtTimeUs now, NtMotionPolicy motion, NtRgba *out);

#ifdef __cplusplus
}
#endif
#endif
