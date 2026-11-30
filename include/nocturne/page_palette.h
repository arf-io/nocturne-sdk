#ifndef NOCTURNE_PAGE_PALETTE_H
#define NOCTURNE_PAGE_PALETTE_H

#include <nocturne/base.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Page palettes -------------------------------------------------------
 *
 * A page palette is every colour a whole screen is drawn in, by role: the
 * night itself (ink), a panel resting on it (deep) and one lifted off it
 * (raised), hairlines (line), four weights of type (faint for furniture,
 * dim for labels, text for content, bright for the one thing that
 * matters), five accent stops in order, and good, warn and bad. Eight stock
 * palettes are selected by name; within each, the sixteen roles are
 * sixteen different colours, so a screen drawn in one palette can be
 * redrawn in another role for role (nt_page_palette_recolor).
 *
 *   velvet  ink #0c0d16, accents #647795 #af88bb #69a9a5 #b89477 #7f73ad
 *   tidal   ink #061118, accents #3a7d9c #59b8b0 #8fd6c2 #d9c08a #4d6fa3
 *   copper  ink #110c0a, accents #b5653a #d99a5b #e7c88f #7fa39a #8d5a6b
 *   pearl   ink #0d0e11, accents #9aa7c7 #d7b9c9 #bfd8d2 #e3d3b0 #a99fc9
 *   ember   ink #140b0c, accents #c8553d #e08a4f #f0c27b #8fb3a6 #a45a7a
 *   moss    ink #0b100c, accents #6f9a5b #a9c46c #d8cf8a #6aa7a0 #9a86b8
 *   dusk    ink #100c16, accents #8f6fc2 #d07fa8 #f0a98a #6fa3c9 #b9a4e8
 *   frost   ink #0a0e14, accents #6fa8dc #9fc9e8 #d8e8f2 #8fd0c4 #a3a0dc
 * (every role of every palette: nt_page_palette_get). */

typedef enum NtPageRole {
    NT_PAGE_INK, NT_PAGE_DEEP, NT_PAGE_RAISED, NT_PAGE_LINE, NT_PAGE_FAINT, NT_PAGE_DIM, NT_PAGE_TEXT, NT_PAGE_BRIGHT,
    NT_PAGE_A, NT_PAGE_B, NT_PAGE_C, NT_PAGE_D, NT_PAGE_E, NT_PAGE_GOOD, NT_PAGE_WARN, NT_PAGE_BAD, NT_PAGE_ROLES
} NtPageRole;

typedef struct NtPagePalette {
    const char *name;               /* "velvet" */
    const char *title, *subtitle;   /* "Velvet Circuitry", "smart dark" */
    NtRgba roles[NT_PAGE_ROLES];    /* By NtPageRole; opaque. */
} NtPagePalette;

size_t nt_page_palette_count(void);
NtResult nt_page_palette_get(size_t index, NtPagePalette *out);
/* The index of a palette by name; unknown names are INVALID_ARGUMENT. */
NtResult nt_page_palette_find(const char *name, size_t *index);
/* A role's name ("ink" ... "bad"), or NULL past the last. */
const char *nt_page_role_name(NtPageRole role);

/* Redraw text in another palette: every "#rrggbb" in text (either case,
 * optionally followed by two alpha digits, which are kept) that is a role
 * of `from` becomes the same role of `to`, written in lower case; all else
 * is copied as it is. The text is JSON or anything else; nothing is
 * parsed. out receives at most size bytes and is NUL-terminated when size
 * allows; *written is the length the whole result needs (without the NUL),
 * so a call with too small a buffer is OUT_OF_RANGE and says how much to
 * give. */
NtResult nt_page_palette_recolor(const NtPagePalette *from, const NtPagePalette *to, NtByteView text, char *out, size_t size,
                                 size_t *written);

#ifdef __cplusplus
}
#endif
#endif
