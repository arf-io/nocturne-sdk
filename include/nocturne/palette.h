#ifndef NOCTURNE_PALETTE_H
#define NOCTURNE_PALETTE_H

#include <nocturne/color.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Named palettes as the original engine kept them (native/palettes.json):
 * a JSON array of objects, each with a string "id", an array "colors" of
 * "#rrggbb" strings or 0..0xffffff integers, and optional "background"
 * and "ink" colors and "name", "group" and "note" strings. Other members
 * are skipped. Strings are borrowed from the set and are UTF-8 without a
 * terminator; an absent background or ink has alpha zero. */
typedef struct NtNamedPalette {
    NtByteView id, name, group, note;
    NtRgba background, ink;
    NtPaletteView colors;
} NtNamedPalette;

typedef struct NtPaletteSet NtPaletteSet;

/* Zero limits are 4096 palettes of at most 256 colors each; the input is
 * at most 16 MiB and nests at most 64 deep. Malformed JSON, a duplicate
 * member, a duplicate id, a wrong type or a color out of range is
 * INVALID_ARGUMENT; exceeding a limit is OUT_OF_RANGE. Errors leave *out
 * unchanged. */
typedef struct NtPaletteLimits { uint32_t max_palettes, max_colors; } NtPaletteLimits;
NtResult nt_palette_set_decode_json(NtByteView json, const NtPaletteLimits *limits,
                                    const NtAllocator *allocator, NtPaletteSet **out);
void nt_palette_set_destroy(NtPaletteSet *set);
size_t nt_palette_set_count(const NtPaletteSet *set);
NtResult nt_palette_set_entry(const NtPaletteSet *set, size_t index, NtNamedPalette *out);
NtResult nt_palette_set_find(const NtPaletteSet *set, NtByteView id, NtNamedPalette *out);

/* "#rrggbb" or "#rgb", either case, opaque. */
NtResult nt_color_parse_hex(NtByteView text, NtRgba *out);
/* Entry 0..255 of the xterm palette: the 16 VGA colors, the 6x6x6 cube
 * and the 24 grays, as the original engine's ANSI importer used them. */
NtResult nt_palette_xterm(uint32_t index, NtRgba *out);

#ifdef __cplusplus
}
#endif
#endif
