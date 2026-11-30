#ifndef NOCTURNE_TDF_H
#define NOCTURNE_TDF_H

#include <nocturne/cell_art.h>

#ifdef __cplusplus
extern "C" {
#endif

/* TheDraw fonts (.tdf): large lettering made of CP437 character cells. A
 * file holds one or more fonts; each font defines glyphs for '!'..'~'.
 *   COLOR    each cell stores a character and a DOS color attribute.
 *   BLOCK    each cell stores a character, drawn in the caller's colors.
 *   OUTLINE  each cell stores an outline code ('A'..'R'; '@' and 'O' are
 *            blank) that the caller's style maps to characters.
 * The file is decoded and checked once: glyph streams must end inside
 * their font's block and stay inside the glyph's declared width. Rows
 * below the declared height are descenders (the tail of a Q, a g or a
 * comma) and make the glyph taller, at most 255 rows; a glyph declared
 * zero rows tall is as tall as its descenders, at least one. Byte 0x26 followed
 * by a row separator or the stream's end is the descender mark, which
 * takes no cell and, in a color font, no attribute; any other 0x26 is an
 * ampersand. Malformed input is INVALID_ARGUMENT; a file above 16 MiB is
 * OUT_OF_RANGE. Errors leave *out unchanged. */
typedef enum NtTdfKind { NT_TDF_OUTLINE, NT_TDF_BLOCK, NT_TDF_COLOR } NtTdfKind;

typedef struct NtTdfFontSet NtTdfFontSet;

typedef struct NtTdfFontInfo {
    NtByteView name;        /* Up to 12 bytes as stored, trailing NULs removed. */
    NtTdfKind kind;
    uint8_t spacing;        /* Columns the font puts after every glyph. */
    uint8_t height;         /* Tallest glyph. */
    uint32_t glyphs;        /* How many of the 94 characters are defined. */
} NtTdfFontInfo;

NtResult nt_tdf_decode(NtByteView bytes, const NtAllocator *allocator, NtTdfFontSet **out);
void nt_tdf_destroy(NtTdfFontSet *set);
size_t nt_tdf_font_count(const NtTdfFontSet *set);
NtResult nt_tdf_font_info(const NtTdfFontSet *set, size_t font, NtTdfFontInfo *out);

/* Codes 'A'..'R' of an outline font, in order, as Unicode scalars. The
 * vocabulary: A/B top and bottom edges, C/D left and right edges, E/F
 * outer top corners, G/H inner top corners, I/J inner bottom corners,
 * K/L outer bottom corners, M/N junctions, O a hole, P/Q reserved. */
typedef struct NtTdfOutlineStyle { uint32_t glyphs[18]; } NtTdfOutlineStyle;

/* Lettering is laid out left to right: each glyph's cells, then the
 * font's spacing plus extra_spacing columns (never below zero). '\n'
 * starts a new row of glyphs beneath the tallest one. A character the
 * font does not define is skipped, except a space when space_columns is
 * set. Rows of a line are as tall as its tallest glyph.
 *   ink, paper  Colors of block and outline glyphs and of gaps. A zero
 *               record is an unstyled 0xdddddd on black.
 *   outline     Required by an outline font, ignored otherwise.
 *   transparent_blanks  Spaces, gaps and padding become transparent
 *               cells. By default they are opaque spaces, as ANSI art
 *               would show them.
 *   ice_colors  The attribute's high bit selects a bright background
 *               instead of blinking.
 * Color fonts use the 16 DOS colors. Text is UTF-8; any scalar outside
 * '!'..'~' and space is skipped. */
typedef struct NtTdfTextOptions {
    size_t font;
    NtCellStyle colors;
    const NtTdfOutlineStyle *outline;
    int32_t extra_spacing;
    uint32_t space_columns;
    bool transparent_blanks;
    bool ice_colors;
} NtTdfTextOptions;

NtResult nt_tdf_render(const NtTdfFontSet *set, NtByteView text, const NtTdfTextOptions *options,
                       const NtAllocator *allocator, NtCellArt **out);

/* Unicode for one CP437 byte, with the graphic forms for 1..31 and 127. */
uint32_t nt_cp437_scalar(uint8_t byte);

#ifdef __cplusplus
}
#endif
#endif
