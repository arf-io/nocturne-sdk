#ifndef NOCTURNE_SKIN_H
#define NOCTURNE_SKIN_H

#include <nocturne/base.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The glyphs a stock component draws with. Every skin field is optional:
 * a zero value selects the component's stock look, so a zero-initialized
 * options record always paints. Skins are plain values and copy with the
 * options that carry them. */

/* One single-column grapheme cluster of UTF-8, held inline. A zero length
 * is the empty glyph, which a skin field reads as "use the stock glyph". */
enum { NT_GLYPH_BYTES = 15 };
typedef struct NtGlyph { char utf8[NT_GLYPH_BYTES]; uint8_t length; } NtGlyph;

/* Malformed, multi-cluster, wide, zero-width or oversized input returns the
 * empty glyph. A lone combining mark is not zero-width: it is presented on
 * a dotted circle in one column, so it is a glyph. nt_glyph_text reads a
 * NUL-terminated string. */
NtGlyph nt_glyph_utf8(NtByteView utf8);
NtGlyph nt_glyph_text(const char *utf8);
NtGlyph nt_glyph_scalar(uint32_t scalar);
/* True for the empty glyph and for any glyph the constructors can return. */
bool nt_glyph_valid(NtGlyph glyph);

/* Coverage steps for one cell, from untouched (first) to full (last). A
 * bar with a nine-step ramp resolves an eighth of a cell. Two steps give
 * whole cells. A count of zero selects the component's stock ramp. */
enum { NT_GLYPH_RAMP_STEPS = 9 };
typedef struct NtGlyphRamp { NtGlyph steps[NT_GLYPH_RAMP_STEPS]; uint8_t count; } NtGlyphRamp;
typedef enum NtGlyphRampKind {
    NT_RAMP_SOLID,          /* space, full block */
    NT_RAMP_EIGHTHS_RIGHT,  /* left-anchored eighth blocks, growing right */
    NT_RAMP_EIGHTHS_UP,     /* bottom-anchored eighth blocks, growing up */
    NT_RAMP_BRAILLE_RIGHT,  /* braille columns, growing right */
    NT_RAMP_BRAILLE_UP,     /* braille rows, growing up */
    NT_RAMP_SHADE,          /* space, light, medium, dark, full */
    NT_RAMP_SQUARES,        /* hollow square, filled square */
    NT_RAMP_LINE,           /* light line, lower half block */
    NT_RAMP_ASCII           /* '-', '#' */
} NtGlyphRampKind;
NtGlyphRamp nt_glyph_ramp(NtGlyphRampKind kind);

/* Glyphs repeated along a run of cells. Cell i shows
 * glyphs[(i + offset + elapsed / step_us) mod count], so a nonzero step
 * makes the pattern travel under full motion; backward subtracts the
 * steps instead, so it travels toward the start. A count of zero selects
 * the component's stock glyph. */
enum { NT_GLYPH_PATTERN_STEPS = 8 };
typedef struct NtGlyphPattern {
    NtGlyph glyphs[NT_GLYPH_PATTERN_STEPS];
    uint8_t count;
    int32_t offset;
    NtTimeUs step_us;
    bool backward;
} NtGlyphPattern;
/* A pattern of one glyph per scalar in a NUL-terminated string, at most
 * NT_GLYPH_PATTERN_STEPS. Invalid input returns the empty pattern. */
NtGlyphPattern nt_glyph_pattern(const char *utf8, NtTimeUs step_us);

/* The six strokes of a rectangular frame. An empty member falls back to
 * the stock stroke for that position. */
typedef struct NtBorderGlyphs {
    NtGlyph horizontal, vertical, top_left, top_right, bottom_left, bottom_right;
} NtBorderGlyphs;
typedef enum NtBorderStyle {
    NT_BORDER_SQUARE, NT_BORDER_ROUNDED, NT_BORDER_DOUBLE, NT_BORDER_HEAVY, NT_BORDER_ASCII
} NtBorderStyle;
NtBorderGlyphs nt_border_glyphs(NtBorderStyle style);

#ifdef __cplusplus
}
#endif
#endif
