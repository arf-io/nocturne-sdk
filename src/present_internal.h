#ifndef NOCTURNE_PRESENT_INTERNAL_H
#define NOCTURNE_PRESENT_INTERNAL_H

#include <nocturne/present.h>

NtResult nt_ansi_present_in_place(const NtAnsiPresenter *presenter, const NtFrame *frame);

static inline bool nt_ansi_capabilities_valid(NtTerminalCapabilities capabilities,
                                               NtPaletteView palette)
{
    if (capabilities.color < NT_COLOR_MONO || capabilities.color > NT_COLOR_TRUECOLOR ||
        (capabilities.width.ambiguous != NT_WIDTH_ONE && capabilities.width.ambiguous != NT_WIDTH_TWO) ||
        (capabilities.width.emoji != NT_WIDTH_ONE && capabilities.width.emoji != NT_WIDTH_TWO))
        return false;
    if (capabilities.interactive && capabilities.color == NT_COLOR_INDEXED) {
        if (!palette.colors || !palette.count || palette.count > 256) return false;
        for (size_t i = 0; i < palette.count; ++i)
            if (palette.colors[i].alpha != 255) return false;
    }
    return true;
}

/* Per-cell resolution shared by the full and differential presenters, so
 * the two cannot drift. A cell presents `columns` (1 or 2) terminal columns:
 * its glyph, a dotted-circle base plus an isolated mark, `?`/`??` for a
 * glyph the terminal cannot show in place, or spaces. */
enum { NT_ANSI_GLYPH_BASED = 1, NT_ANSI_GLYPH_SUPPORTED = 2 };
enum { NT_ANSI_BASED_LIMIT = 32 };   /* Longest isolated mark given a base. */
typedef enum NtAnsiGlyphKind { NT_ANSI_SPACE, NT_ANSI_FALLBACK, NT_ANSI_GLYPH } NtAnsiGlyphKind;

/* Neighbour-independent class of a glyph: zero or NT_ANSI_GLYPH_* flags. */
uint8_t nt_ansi_glyph_class(NtTerminalCapabilities capabilities, NtByteView glyph, uint8_t columns);
/* The bytes a supported glyph goes out as; `based` holds 3 + NT_ANSI_BASED_LIMIT bytes. */
NtByteView nt_ansi_glyph_candidate(uint8_t glyph_class, NtByteView glyph, char *based);
/* `previous` is what the cell to the left in the row went out as, empty at a row start. */
NtAnsiGlyphKind nt_ansi_glyph_kind(uint8_t glyph_class, size_t glyph_bytes, uint8_t foreground_alpha,
                                   NtByteView previous, NtByteView candidate);
NtByteView nt_ansi_glyph_bytes(NtAnsiGlyphKind kind, NtByteView candidate, uint8_t columns);
/* Terminal colour codes: 0xRRGGBB for truecolor, palette indexes for indexed.
 * Not called for monochrome. */
NtResult nt_ansi_cell_colors(const NtAnsiPresenter *presenter, NtCellStyle style,
                             uint32_t *foreground, uint32_t *background);
/* Append `\x1b[38;2;R;G;Bm`-style parameters for one code; returns the end. */
char *nt_ansi_put_color(char *at, NtColorMode mode, bool foreground, uint32_t code);
char *nt_ansi_put_decimal(char *at, uint32_t value);

/* A growable output buffer. */
typedef struct NtAnsiBuffer {
    NtAllocator allocator;
    char *data;
    size_t count, capacity;
} NtAnsiBuffer;
/* Make room for `extra` more bytes; returns where they go or NULL. */
char *nt_ansi_buffer_reserve(NtAnsiBuffer *buffer, size_t extra);
NtResult nt_ansi_buffer_append(NtAnsiBuffer *buffer, NtByteView bytes);
void nt_ansi_buffer_release(NtAnsiBuffer *buffer);

/* Encode a full presentation (clear and repaint, or plain rows) into a
 * buffer instead of writing per cell. `clear` is used when interactive. */
NtResult nt_ansi_encode_full(const NtAnsiPresenter *presenter, const NtFrame *frame, NtByteView clear,
                             NtAnsiBuffer *buffer);

/* The full repaint of nt_ansi_present (ESC[2J then every cell), or plain
 * rows, accumulated in the differ's buffer and written in one call. With
 * `synchronized`, interactive output is bracketed by DEC 2026. The differ
 * forgets what the terminal shows; its statistics count the frame. */
NtResult nt_ansi_diff_present_full(NtAnsiDiff *diff, const NtAnsiPresenter *presenter, const NtFrame *frame,
                                   bool synchronized);

#endif
