#ifndef NOCTURNE_OUTLINE_FONT_H
#define NOCTURNE_OUTLINE_FONT_H

#include <nocturne/canvas.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Outline fonts drawn onto the 2 x 4 sample grid of a canvas, so large
 * type renders through the stock samplers (cell, half block, braille).
 * Supported: TrueType outlines (sfnt 0x00010000 or 'true') and OpenType
 * CFF outlines ('OTTO'): head, maxp, hhea, hmtx, cmap formats 4 and 12,
 * kern format 0 pairs; for TrueType loca (short or long) and glyf simple
 * and composite glyphs (x/y offsets or point matching, scale, x/y scale
 * and 2 x 2 transforms, nested at most 8 deep); for CFF version 1 fonts,
 * name- or CID-keyed (FDSelect formats 0 and 3), Type 2 charstrings with
 * local and global subroutines, hints (skipped) and every flex form. Not
 * supported: CFF2, the retired Type 2 arithmetic and storage operators
 * and seac-style endchar accents (UNSUPPORTED_CAPABILITY), collections
 * ('ttcf', UNSUPPORTED_CAPABILITY), hinting instructions (ignored), GPOS
 * kerning and shaping; text maps one scalar to one glyph.
 *
 * The font is copied and validated table by table. Every offset, count
 * and glyph is bounds-checked when used; a malformed table is
 * INVALID_ARGUMENT. A font above 64 MiB is OUT_OF_RANGE. */
typedef struct NtOutlineFont NtOutlineFont;

typedef struct NtOutlineFontMetrics {
    uint16_t units_per_em;
    int16_t ascender, descender, line_gap;
    uint32_t glyphs;
} NtOutlineFontMetrics;

NtResult nt_outline_font_decode(NtByteView bytes, const NtAllocator *allocator, NtOutlineFont **out);
void nt_outline_font_destroy(NtOutlineFont *font);
NtResult nt_outline_font_metrics(const NtOutlineFont *font, NtOutlineFontMetrics *out);
/* Glyph zero (.notdef) for a scalar the font does not map. */
NtResult nt_outline_font_glyph(const NtOutlineFont *font, uint32_t scalar, uint32_t *out);
NtResult nt_outline_font_advance(const NtOutlineFont *font, uint32_t glyph, int32_t *out);
/* Zero without a kern table or pair. */
NtResult nt_outline_font_kerning(const NtOutlineFont *font, uint32_t left, uint32_t right, int32_t *out);

/* Where and how text is drawn, in canvas samples.
 *   size        Samples per em; must be positive.
 *   x, y        Pen start: the left of the first glyph on the baseline.
 *   aspect      Vertical scale relative to horizontal; zero is 1. The
 *               samples of a cell twice as tall as wide are square.
 *   ink         Color, owner and composite rule of covered samples.
 *   threshold   A sample is drawn when this share of it is inside the
 *               outline (nonzero winding); zero is 0.5.
 *   coverage_alpha  Instead draw every touched sample with the ink's
 *               alpha times its coverage.
 *   oversample  Scanlines per sample row that measure coverage; zero is
 *               16, at most 64. Coverage along each scanline is exact.
 *   kerning     Apply kern pairs.
 *   tracking    Extra samples after every glyph. */
typedef struct NtOutlineTextOptions {
    double size, x, y, aspect;
    NtCanvasInk ink;
    double threshold;
    bool coverage_alpha;
    uint8_t oversample;
    bool kerning;
    double tracking;
} NtOutlineTextOptions;

/* Draw UTF-8 text; malformed UTF-8 is INVALID_ARGUMENT before drawing.
 * *advance (optional) receives the pen travel in samples. Errors from the
 * canvas leave the samples drawn so far. */
NtResult nt_outline_text_draw(const NtOutlineFont *font, NtCanvas *canvas, NtByteView utf8,
                              const NtOutlineTextOptions *options, double *advance);
/* The width in samples the same call would advance. */
NtResult nt_outline_text_measure(const NtOutlineFont *font, NtByteView utf8,
                                 const NtOutlineTextOptions *options, double *advance);

#ifdef __cplusplus
}
#endif
#endif
