#ifndef NOCTURNE_STAGE_LOOK_H
#define NOCTURNE_STAGE_LOOK_H

#include <nocturne/paint.h>
#include <nocturne/plot.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Stage inks ----------------------------------------------------------
 *
 * The colour animations of a stage screen, as a paint: each glyph or dot is
 * inked by its index along the node (a label's glyph number, a rule's
 * column) and the clock, in integers: t is whole milliseconds, a turn of a
 * phase is 1024 steps of the SDK's pinned sine table.
 *   solid    color.
 *   hsv      hue hue_base + index * hue_step + (t mod 360000) * hue_speed
 *            / 1000 degrees at saturation and brightness (thousandths), in
 *            integer HSV.
 *   palette  the palette paint at index 37 index + (t mod 360000) *
 *            hue_speed / 350 (nt_paint_sample_index_rgba; NULL is the
 *            stock pattern material's palette, nt_pattern_material_palette_paint).
 *   oklch    OKLCH lightness brightness / 1000, chroma saturation / 2500,
 *            hue hue_base + index * hue_step + (t mod 360000) * hue_speed /
 *            1000 degrees, in Q20 fixed point with the chroma reduced by
 *            bisection into gamut and each channel encoded by the sRGB
 *            byte whose interval holds it.
 * Then, with dim, 330 / 1000 of the colour over base, and with pulse,
 * 400 + 600 nt_stage_pulse / 1000 of it over base. Mixes are per channel,
 * truncated. */
typedef enum NtStageHue { NT_STAGE_HUE_SOLID, NT_STAGE_HUE_HSV, NT_STAGE_HUE_PALETTE, NT_STAGE_HUE_OKLCH } NtStageHue;

/* Ranges (nt_stage_ink_valid refuses others): hue its enumeration;
 * saturation and brightness 0..1000; hue_base, hue_step and hue_speed
 * +-1000000. Colors are read without their alpha. */
typedef struct NtStageInk {
    NtStageHue hue;
    NtRgba color;
    int32_t hue_base, hue_step, hue_speed, saturation, brightness;
    const NtPaint *palette;
    NtRgba base;
    bool dim, pulse;
} NtStageInk;

typedef struct NtStageInkInfo { const char *name, *description; } NtStageInkInfo;

size_t nt_stage_ink_count(void);
NtResult nt_stage_ink_info(size_t index, NtStageInkInfo *out);
/* The index of an ink by name; unknown names are INVALID_ARGUMENT. */
NtResult nt_stage_ink_find(const char *name, size_t *index);
/* The named stock ink: color #e2d9c9, hue step 17, speed 24, saturation
 * 620, brightness 830, base #101319, the stock palette, no dim or pulse.
 * *out is unchanged on failure. */
NtResult nt_stage_ink_stock(const char *name, NtStageInk *out);
bool nt_stage_ink_valid(const NtStageInk *ink);

/* The ink of index at time_us. An invalid ink, or a palette paint that
 * fails, fails. */
NtResult nt_stage_ink_color(const NtStageInk *ink, int64_t index, NtTimeUs time_us, NtRgba *out);
/* NtPaintSampler over a const NtStageInk (user): the index rounded to an
 * integer, the sample's elapsed time (zero under reduced motion). */
NtResult nt_stage_ink_paint(void *user, NtPaintSample sample, double index, NtColor *out);

/* The cursor pulse in thousandths: (1000 + sin(turn)) / 2 over a 1.6 s
 * turn of whole milliseconds, on the pinned table. */
int32_t nt_stage_pulse(NtTimeUs time_us);

/* ---- The stage digit face -----------------------------------------------
 *
 * A cell face (NT_DIGITS_CELLS) four columns by five rows, one column
 * apart: the top and middle strokes span the inner columns of rows 0 and 2
 * in a lower half block, the bottom stroke the inner columns of row 4 in an
 * upper half block, and each vertical stroke one full block at an outer
 * column of row 1 or 3. Segments are numbered top, upper left, upper right,
 * middle, lower left, lower right, bottom (0..6), so an ink that varies by
 * segment walks the strokes in that order; '-' lights the middle, and any
 * other character, ':' and '.' included, is blank. NT_DIGITS_BLOCKS draws
 * the same strokes but numbers them as NtDigitsSegment does and draws ':'
 * and '.'. */
NtResult nt_stage_digit_cell(void *user, char character, uint32_t x, uint32_t y, NtDigitsCell *out);
/* The face record: 4 x 5, gap 1, nt_stage_digit_cell. */
NtDigitsCellFace nt_stage_digit_face(void);

#ifdef __cplusplus
}
#endif
#endif
