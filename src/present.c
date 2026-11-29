#include <nocturne/present.h>

#include <nocturne/blend.h>
#include <nocturne/text.h>

#include "allocator.h"
#include "grapheme_internal.h"
#include "present_internal.h"

#include <string.h>

NtResult nt_frame_present(const NtFrameSink *sink, const NtFrame *frame, NtTimeUs now)
{
    if (!sink || !sink->present || !frame) return NT_RESULT_INVALID_ARGUMENT;
    return sink->present(sink->context, frame, now);
}

#define LITERAL(text) ((NtByteView){text, sizeof(text) - 1})

NtResult nt_xterm256_palette(NtRgba *colors, size_t count)
{
    if (!colors) return NT_RESULT_INVALID_ARGUMENT;
    if (count < NT_XTERM256_COLORS) return NT_RESULT_INSUFFICIENT_BUFFER;
    static const NtRgba basic[] = {
        {0,0,0,255}, {205,0,0,255}, {0,205,0,255}, {205,205,0,255},
        {0,0,238,255}, {205,0,205,255}, {0,205,205,255}, {229,229,229,255},
        {127,127,127,255}, {255,0,0,255}, {0,255,0,255}, {255,255,0,255},
        {92,92,255,255}, {255,0,255,255}, {0,255,255,255}, {255,255,255,255},
    };
    for (size_t i = 0; i < sizeof(basic) / sizeof(*basic); ++i) colors[i] = basic[i];
    static const uint8_t levels[] = {0, 95, 135, 175, 215, 255};
    for (size_t i = 0; i < 216; ++i)
        colors[16 + i] = (NtRgba){levels[i / 36], levels[i / 6 % 6], levels[i % 6], 255};
    for (size_t i = 232; i < NT_XTERM256_COLORS; ++i) {
        const uint8_t value = (uint8_t)(8 + 10 * (i - 232));
        colors[i] = (NtRgba){value, value, value, 255};
    }
    return NT_RESULT_OK;
}

static bool glyph_supported(NtByteView glyph, uint8_t columns, NtTerminalCapabilities caps)
{
    if (!glyph.count) return false;
    unsigned regional_indicators = 0;
    bool hangul_base = false, trailing_jamo = false;
    for (size_t offset = 0; offset < glyph.count;) {
        uint32_t scalar;
        if (nt_utf8_decode(glyph, &offset, &scalar) != NT_RESULT_OK || scalar < 0x20 ||
            (scalar >= 0x7f && scalar <= 0x9f) || (!caps.utf8 && scalar >= 0x80) ||
            (!caps.half_blocks && (scalar == 0x2580 || scalar == 0x2584)) ||
            (!caps.braille && scalar >= 0x2800 && scalar <= 0x28ff))
            return false;
        if (scalar >= 0x1f1e6 && scalar <= 0x1f1ff) ++regional_indicators;
        if ((scalar >= 0x1100 && scalar <= 0x115e) || (scalar >= 0xa960 && scalar <= 0xa97c) ||
            (scalar >= 0xac00 && scalar <= 0xd7a3)) hangul_base = true;
        if ((scalar >= 0x1160 && scalar <= 0x11ff) || (scalar >= 0xd7b0 && scalar <= 0xd7c6) ||
            (scalar >= 0xd7cb && scalar <= 0xd7fb)) trailing_jamo = true;
    }
    /* Terminals can advance only one column for a lone regional indicator,
     * absorb trailing Jamo into the preceding cell, or give those with only
     * a leading filler (U+115F) an extra column. */
    if ((columns == 2 && regional_indicators == 1) || (trailing_jamo && !hangul_base)) return false;
    NtGlyphMetrics metrics;
    return nt_glyph_measure(glyph, caps.width, &metrics) == NT_RESULT_OK &&
           (metrics.presentation == NT_GLYPH_PRESENTATION_TEXT || metrics.presentation == NT_GLYPH_PRESENTATION_EMOJI) &&
           metrics.columns == columns &&
           nt_grapheme_separates(LITERAL(" "), glyph) &&
           nt_grapheme_separates(glyph, LITERAL(" "));
}

uint8_t nt_ansi_glyph_class(NtTerminalCapabilities caps, NtByteView glyph, uint8_t columns)
{
    if (!glyph.count) return 0;
    /* Printable ASCII measures as one column of text under every policy and
     * separates from a space on both sides. */
    if (glyph.count == 1 && (unsigned char)glyph.data[0] >= 0x20 && (unsigned char)glyph.data[0] < 0x7f)
        return columns == 1 ? NT_ANSI_GLYPH_SUPPORTED : 0;
    char based[3 + NT_ANSI_BASED_LIMIT];
    uint8_t glyph_class = 0;
    NtGlyphMetrics metrics;
    /* A lone combining mark goes out on a dotted circle, or it would attach
     * to the cell before it. */
    if (glyph.count <= NT_ANSI_BASED_LIMIT &&
        nt_glyph_measure(glyph, caps.width, &metrics) == NT_RESULT_OK &&
        metrics.presentation == NT_GLYPH_PRESENTATION_ISOLATED_MARK) {
        glyph_class |= NT_ANSI_GLYPH_BASED;
        glyph = nt_ansi_glyph_candidate(glyph_class, glyph, based);
    }
    if (glyph_supported(glyph, columns, caps)) glyph_class |= NT_ANSI_GLYPH_SUPPORTED;
    return glyph_class;
}

NtByteView nt_ansi_glyph_candidate(uint8_t glyph_class, NtByteView glyph, char *based)
{
    if (!(glyph_class & NT_ANSI_GLYPH_BASED)) return glyph;
    memcpy(based, "\xe2\x97\x8c", 3);
    memcpy(based + 3, glyph.data, glyph.count);
    return (NtByteView){based, glyph.count + 3};
}

NtAnsiGlyphKind nt_ansi_glyph_kind(uint8_t glyph_class, size_t glyph_bytes, uint8_t foreground_alpha,
                                   NtByteView previous, NtByteView candidate)
{
    if (!glyph_bytes || !foreground_alpha) return NT_ANSI_SPACE;
    return (glyph_class & NT_ANSI_GLYPH_SUPPORTED) && nt_grapheme_separates(previous, candidate)
        ? NT_ANSI_GLYPH : NT_ANSI_FALLBACK;
}

NtByteView nt_ansi_glyph_bytes(NtAnsiGlyphKind kind, NtByteView candidate, uint8_t columns)
{
    if (kind == NT_ANSI_GLYPH) return candidate;
    if (kind == NT_ANSI_SPACE) return columns == 2 ? LITERAL("  ") : LITERAL(" ");
    return columns == 2 ? LITERAL("??") : LITERAL("?");
}

static NtRgba flatten(NtRgba below, NtRgba above)
{
    NtRgba color = below;
    (void)nt_rgba_composite(below, above, NULL, &color);
    return color;
}

static uint32_t rgb_code(NtRgba color)
{
    return (uint32_t)color.red << 16 | (uint32_t)color.green << 8 | color.blue;
}

NtResult nt_ansi_cell_colors(const NtAnsiPresenter *presenter, NtCellStyle style,
                             uint32_t *foreground, uint32_t *background)
{
    NtRgba matte = presenter->matte;
    matte.alpha = 255;
    const NtRgba bg = flatten(matte, style.background);
    const NtRgba fg = flatten(bg, style.foreground);
    if (presenter->capabilities.color != NT_COLOR_INDEXED) {
        *foreground = rgb_code(fg);
        *background = rgb_code(bg);
        return NT_RESULT_OK;
    }
    size_t near_fg, near_bg;
    NtResult result = nt_palette_nearest(presenter->palette, nt_color_from_rgba(fg), NT_GAMUT_CLIP, &near_fg);
    if (result != NT_RESULT_OK) return result;
    result = nt_palette_nearest(presenter->palette, nt_color_from_rgba(bg), NT_GAMUT_CLIP, &near_bg);
    if (result != NT_RESULT_OK) return result;
    *foreground = (uint32_t)near_fg;
    *background = (uint32_t)near_bg;
    return NT_RESULT_OK;
}

char *nt_ansi_put_decimal(char *at, uint32_t value)
{
    char digits[10];
    int count = 0;
    do digits[count++] = (char)('0' + value % 10); while (value /= 10);
    while (count) *at++ = digits[--count];
    return at;
}

char *nt_ansi_put_color(char *at, NtColorMode mode, bool foreground, uint32_t code)
{
    *at++ = foreground ? '3' : '4';
    *at++ = '8';
    *at++ = ';';
    if (mode == NT_COLOR_INDEXED) {
        *at++ = '5';
        *at++ = ';';
        return nt_ansi_put_decimal(at, code);
    }
    *at++ = '2';
    *at++ = ';';
    at = nt_ansi_put_decimal(at, code >> 16 & 0xff);
    *at++ = ';';
    at = nt_ansi_put_decimal(at, code >> 8 & 0xff);
    *at++ = ';';
    return nt_ansi_put_decimal(at, code & 0xff);
}

char *nt_ansi_buffer_reserve(NtAnsiBuffer *buffer, size_t extra)
{
    if (extra > SIZE_MAX - buffer->count) return NULL;
    const size_t needed = buffer->count + extra;
    if (needed > buffer->capacity) {
        size_t capacity = buffer->capacity ? buffer->capacity : 4096;
        while (capacity < needed) capacity = capacity > SIZE_MAX / 2 ? needed : capacity * 2;
        char *data = nt_allocate(&buffer->allocator, capacity, 1);
        if (!data) return NULL;
        if (buffer->count) memcpy(data, buffer->data, buffer->count);
        nt_release(&buffer->allocator, buffer->data, buffer->capacity, 1);
        buffer->data = data;
        buffer->capacity = capacity;
    }
    return buffer->data + buffer->count;
}

NtResult nt_ansi_buffer_append(NtAnsiBuffer *buffer, NtByteView bytes)
{
    if (!bytes.count) return NT_RESULT_OK;
    char *at = nt_ansi_buffer_reserve(buffer, bytes.count);
    if (!at) return NT_RESULT_ALLOCATION_FAILED;
    memcpy(at, bytes.data, bytes.count);
    buffer->count += bytes.count;
    return NT_RESULT_OK;
}

void nt_ansi_buffer_release(NtAnsiBuffer *buffer)
{
    nt_release(&buffer->allocator, buffer->data, buffer->capacity, 1);
    buffer->data = NULL;
    buffer->count = buffer->capacity = 0;
}

/* Full presentation writes through the presenter per slice, or into a buffer. */
typedef struct AnsiOutput {
    const NtAnsiPresenter *presenter;
    NtAnsiBuffer *buffer;
} AnsiOutput;

static NtResult out(const AnsiOutput *output, NtByteView bytes)
{
    if (output->buffer) return nt_ansi_buffer_append(output->buffer, bytes);
    return output->presenter->write(output->presenter->write_context, bytes);
}

typedef struct AnsiStyle {
    uint32_t foreground, background;
    bool active;
} AnsiStyle;

static NtResult emit_style(const AnsiOutput *output, NtCellStyle style, AnsiStyle *previous)
{
    const NtColorMode mode = output->presenter->capabilities.color;
    if (mode == NT_COLOR_MONO) return NT_RESULT_OK;
    uint32_t fg_code, bg_code;
    const NtResult result = nt_ansi_cell_colors(output->presenter, style, &fg_code, &bg_code);
    if (result != NT_RESULT_OK) return result;
    if (previous->active && previous->foreground == fg_code && previous->background == bg_code)
        return NT_RESULT_OK;
    char sequence[48] = "\x1b[";
    char *end = nt_ansi_put_color(sequence + 2, mode, true, fg_code);
    *end++ = ';';
    end = nt_ansi_put_color(end, mode, false, bg_code);
    *end++ = 'm';
    const NtResult written = out(output, (NtByteView){sequence, (size_t)(end - sequence)});
    if (written == NT_RESULT_OK) *previous = (AnsiStyle){fg_code, bg_code, true};
    return written;
}

static NtResult emit_row_position(const AnsiOutput *output, uint32_t row)
{
    char position[24] = "\x1b[";
    char *end = nt_ansi_put_decimal(position + 2, row + 1);
    memcpy(end, ";1H", 3);
    return out(output, (NtByteView){position, (size_t)(end + 3 - position)});
}

static NtResult present_frame(const NtAnsiPresenter *presenter, const NtFrame *frame, NtByteView clear,
                              NtAnsiBuffer *buffer)
{
    if (!frame || !presenter || !presenter->write ||
        !nt_ansi_capabilities_valid(presenter->capabilities, presenter->palette))
        return NT_RESULT_INVALID_ARGUMENT;
    const AnsiOutput output = {presenter, buffer};
    NtResult result;
    const bool interactive = presenter->capabilities.interactive;
    if (interactive) {
        result = out(&output, clear);
        if (result != NT_RESULT_OK) return result;
    }
    const NtCellSize size = nt_frame_size(frame);
    AnsiStyle previous = {0};
    /* The cell to the left can be the based form of a mark, so keep two. */
    char based[2][3 + NT_ANSI_BASED_LIMIT];
    for (uint32_t y = 0; size.columns && y < size.rows; ++y) {
        if (interactive) {
            result = emit_row_position(&output, y);
            if (result != NT_RESULT_OK) return result;
        }
        NtByteView previous_glyph = {0};
        unsigned spare = 0;
        for (uint32_t x = 0; x < size.columns;) {
            NtCellView cell;
            result = nt_frame_cell(frame, (NtCellPoint){(int32_t)x,(int32_t)y}, &cell);
            if (result != NT_RESULT_OK) return result;
            const uint8_t columns = cell.glyph_columns ? cell.glyph_columns : 1;
            if (interactive) {
                result = emit_style(&output, cell.style, &previous);
                if (result != NT_RESULT_OK) return result;
            }
            const uint8_t glyph_class = nt_ansi_glyph_class(presenter->capabilities, cell.glyph, columns);
            const NtByteView candidate = nt_ansi_glyph_candidate(glyph_class, cell.glyph, based[spare]);
            const NtAnsiGlyphKind kind = nt_ansi_glyph_kind(glyph_class, cell.glyph.count,
                                                            cell.style.foreground.alpha, previous_glyph, candidate);
            const NtByteView bytes = nt_ansi_glyph_bytes(kind, candidate, columns);
            result = out(&output, bytes);
            if (result != NT_RESULT_OK) return result;
            previous_glyph = bytes;
            if (bytes.data == based[spare]) spare ^= 1u;
            x += columns;
        }
        if (!interactive) {
            result = out(&output, LITERAL("\n"));
            if (result != NT_RESULT_OK) return result;
        }
    }
    return interactive ? out(&output, LITERAL("\x1b[0m")) : NT_RESULT_OK;
}

NtResult nt_ansi_encode_full(const NtAnsiPresenter *presenter, const NtFrame *frame, NtByteView clear,
                             NtAnsiBuffer *buffer)
{
    return present_frame(presenter, frame, clear, buffer);
}

NtResult nt_ansi_present(void *context, const NtFrame *frame, NtTimeUs now)
{
    (void)now;
    return present_frame(context, frame, LITERAL("\x1b[0m\x1b[2J"), NULL);
}

NtResult nt_ansi_present_in_place(const NtAnsiPresenter *presenter, const NtFrame *frame)
{
    /* Conhost's ED 2 can advance the viewport and add its contents to the scrollback. */
    return present_frame(presenter, frame, LITERAL("\x1b[0m\x1b[H\x1b[J"), NULL);
}
