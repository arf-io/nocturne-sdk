#include "skin_internal.h"

#include <nocturne/text.h>

#include <string.h>

NtGlyph nt_glyph_utf8(NtByteView utf8)
{
    NtGlyph glyph = {0};
    if (!utf8.data || !utf8.count || utf8.count > NT_GLYPH_BYTES) return glyph;
    NtGlyphMetrics metrics;
    if (nt_glyph_measure(utf8,(NtWidthPolicy){.ambiguous=NT_WIDTH_ONE,.emoji=NT_WIDTH_TWO},&metrics) != NT_RESULT_OK ||
        metrics.columns != 1) return glyph;
    memcpy(glyph.utf8,utf8.data,utf8.count);
    glyph.length = (uint8_t)utf8.count;
    return glyph;
}

NtGlyph nt_glyph_text(const char *utf8)
{
    return utf8 ? nt_glyph_utf8((NtByteView){utf8,strlen(utf8)}) : (NtGlyph){0};
}

NtGlyph nt_glyph_scalar(uint32_t scalar)
{
    char bytes[4];
    size_t count = 0;
    if (scalar < 0x80) bytes[count++] = (char)scalar;
    else if (scalar < 0x800) {
        bytes[count++] = (char)(0xc0 | (scalar >> 6));
        bytes[count++] = (char)(0x80 | (scalar & 0x3f));
    } else if (scalar < 0x10000) {
        bytes[count++] = (char)(0xe0 | (scalar >> 12));
        bytes[count++] = (char)(0x80 | ((scalar >> 6) & 0x3f));
        bytes[count++] = (char)(0x80 | (scalar & 0x3f));
    } else if (scalar <= 0x10ffff) {
        bytes[count++] = (char)(0xf0 | (scalar >> 18));
        bytes[count++] = (char)(0x80 | ((scalar >> 12) & 0x3f));
        bytes[count++] = (char)(0x80 | ((scalar >> 6) & 0x3f));
        bytes[count++] = (char)(0x80 | (scalar & 0x3f));
    }
    return nt_glyph_utf8((NtByteView){bytes,count});
}

bool nt_glyph_valid(NtGlyph glyph)
{
    if (!glyph.length) return true;
    if (glyph.length > NT_GLYPH_BYTES) return false;
    return nt_glyph_utf8((NtByteView){glyph.utf8,glyph.length}).length == glyph.length;
}

bool nt_glyph_ramp_valid(const NtGlyphRamp *ramp)
{
    if (ramp->count == 1 || ramp->count > NT_GLYPH_RAMP_STEPS) return false;
    for (uint8_t i = 0; i < ramp->count; ++i)
        if (!ramp->steps[i].length || !nt_glyph_valid(ramp->steps[i])) return false;
    return true;
}

bool nt_glyph_pattern_valid(const NtGlyphPattern *pattern)
{
    if (pattern->count > NT_GLYPH_PATTERN_STEPS) return false;
    for (uint8_t i = 0; i < pattern->count; ++i)
        if (!pattern->glyphs[i].length || !nt_glyph_valid(pattern->glyphs[i])) return false;
    return true;
}

bool nt_border_glyphs_valid(const NtBorderGlyphs *border)
{
    return nt_glyph_valid(border->horizontal) && nt_glyph_valid(border->vertical) &&
           nt_glyph_valid(border->top_left) && nt_glyph_valid(border->top_right) &&
           nt_glyph_valid(border->bottom_left) && nt_glyph_valid(border->bottom_right);
}

NtByteView nt_glyph_view(const NtGlyph *glyph, const char *stock)
{
    return glyph->length ? (NtByteView){glyph->utf8,glyph->length} : (NtByteView){stock,strlen(stock)};
}

static NtGlyphRamp ramp_of(const char *const *steps, uint8_t count)
{
    NtGlyphRamp ramp = {.count = count};
    for (uint8_t i = 0; i < count; ++i) ramp.steps[i] = nt_glyph_text(steps[i]);
    return ramp;
}

NtGlyphRamp nt_glyph_ramp(NtGlyphRampKind kind)
{
    static const char *const solid[] = {" ","█"};
    static const char *const right[] = {" ","▏","▎","▍","▌","▋","▊","▉","█"};
    static const char *const up[] = {" ","▁","▂","▃","▄","▅","▆","▇","█"};
    static const char *const braille_right[] = {" ","⡇","⣿"};
    static const char *const braille_up[] = {" ","⣀","⣤","⣶","⣿"};
    static const char *const shade[] = {" ","░","▒","▓","█"};
    static const char *const squares[] = {"□","■"};
    static const char *const line[] = {"─","▄"};
    static const char *const ascii[] = {"-","#"};
    switch (kind) {
    case NT_RAMP_SOLID: return ramp_of(solid,2);
    case NT_RAMP_EIGHTHS_RIGHT: return ramp_of(right,9);
    case NT_RAMP_EIGHTHS_UP: return ramp_of(up,9);
    case NT_RAMP_BRAILLE_RIGHT: return ramp_of(braille_right,3);
    case NT_RAMP_BRAILLE_UP: return ramp_of(braille_up,5);
    case NT_RAMP_SHADE: return ramp_of(shade,5);
    case NT_RAMP_SQUARES: return ramp_of(squares,2);
    case NT_RAMP_LINE: return ramp_of(line,2);
    case NT_RAMP_ASCII: return ramp_of(ascii,2);
    }
    return (NtGlyphRamp){0};
}

NtGlyphPattern nt_glyph_pattern(const char *utf8, NtTimeUs step_us)
{
    NtGlyphPattern pattern = {.step_us = step_us};
    if (!utf8) return pattern;
    const NtByteView text = {utf8,strlen(utf8)};
    size_t offset = 0;
    while (offset < text.count) {
        const size_t first = offset;
        uint32_t scalar;
        if (pattern.count == NT_GLYPH_PATTERN_STEPS ||
            nt_utf8_decode(text,&offset,&scalar) != NT_RESULT_OK) return (NtGlyphPattern){0};
        const NtGlyph glyph = nt_glyph_utf8((NtByteView){utf8 + first,offset - first});
        if (!glyph.length) return (NtGlyphPattern){0};
        pattern.glyphs[pattern.count++] = glyph;
    }
    return pattern;
}

NtByteView nt_glyph_pattern_at(const NtGlyphPattern *pattern, int64_t index, NtTimeUs now,
                               NtMotionPolicy motion, const char *stock)
{
    if (!pattern->count) return (NtByteView){stock,strlen(stock)};
    int64_t phase = index + pattern->offset;
    if (pattern->step_us && motion == NT_MOTION_FULL) {
        const int64_t steps = (int64_t)((now / pattern->step_us) % pattern->count);
        phase += pattern->backward ? -steps : steps;
    }
    phase %= pattern->count;
    if (phase < 0) phase += pattern->count;
    return nt_glyph_view(&pattern->glyphs[phase],stock);
}

NtBorderGlyphs nt_border_glyphs(NtBorderStyle style)
{
    static const char *const sets[][6] = {
        {"─","│","┌","┐","└","┘"},
        {"─","│","╭","╮","╰","╯"},
        {"═","║","╔","╗","╚","╝"},
        {"━","┃","┏","┓","┗","┛"},
        {"-","|","+","+","+","+"},
    };
    if (style < NT_BORDER_SQUARE || style > NT_BORDER_ASCII) return (NtBorderGlyphs){0};
    const char *const *set = sets[style];
    return (NtBorderGlyphs){.horizontal=nt_glyph_text(set[0]),.vertical=nt_glyph_text(set[1]),.top_left=nt_glyph_text(set[2]),
                            .top_right=nt_glyph_text(set[3]),.bottom_left=nt_glyph_text(set[4]),.bottom_right=nt_glyph_text(set[5])};
}
