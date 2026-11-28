#ifndef NOCTURNE_INTERNAL_SKIN_H
#define NOCTURNE_INTERNAL_SKIN_H

#include <nocturne/skin.h>

bool nt_glyph_ramp_valid(const NtGlyphRamp *ramp);
bool nt_glyph_pattern_valid(const NtGlyphPattern *pattern);
bool nt_border_glyphs_valid(const NtBorderGlyphs *border);
/* The glyph's bytes, or the NUL-terminated stock glyph when it is empty. */
NtByteView nt_glyph_view(const NtGlyph *glyph, const char *stock);
NtByteView nt_glyph_pattern_at(const NtGlyphPattern *pattern, int64_t index, NtTimeUs now,
                               NtMotionPolicy motion, const char *stock);

#endif
