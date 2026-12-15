#include <nocturne/present.h>

#include "allocator.h"
#include "frame_internal.h"
#include "present_internal.h"

#include <string.h>

#define LITERAL(text) ((NtByteView){text, sizeof(text) - 1})

/* What one terminal column was presented as. A slot starts at a column of
 * nonzero width; the column after a two-column slot has width zero. */
typedef struct DiffCell {
    NtRgba foreground_in, background_in;   /* the frame style the codes resolve */
    uint32_t foreground, background;       /* terminal colour codes, as they were sent */
    uint32_t glyph, bytes;                 /* the frame glyph, copied into the grid pool */
    uint8_t width, columns, glyph_class, kind;
    bool blank;                            /* goes out as spaces: its foreground is not seen and not sent */
    bool held;                             /* shows colours within the tolerance, and not the cell's own */
} DiffCell;

typedef struct DiffGrid {
    DiffCell *cells;
    size_t cell_capacity;
    char *pool;
    size_t pool_count, pool_capacity;
    NtCellSize size;
} DiffGrid;

/* The presenter settings a resolved grid depends on. */
typedef struct DiffConfig {
    NtColorMode color;
    bool utf8, half_blocks, braille;
    NtWidthPolicy width;
    NtRgba matte;
    size_t palette_count;
    NtRgba palette[256];
} DiffConfig;

enum { COLOR_SLOTS = 4096, GLYPH_SLOTS = 1024, GLYPH_KEY = 13 };
#define DEFAULT_COLOR UINT32_MAX   /* after SGR 0: no truecolor or index code */

typedef struct ColorSlot {
    uint32_t foreground_in, background_in, foreground, background;
    bool used;
} ColorSlot;

typedef struct GlyphSlot {
    uint8_t bytes, columns, glyph_class;
    char glyph[GLYPH_KEY];
} GlyphSlot;

struct NtAnsiDiff {
    NtAllocator allocator;
    DiffGrid grids[2];
    unsigned current;          /* the grid of the latest successful present */
    bool retained;             /* grids[current] is a resolution under `config` */
    bool shown;                /* and the terminal shows it */
    bool configured, sgr_known;
    uint8_t tolerance;
    size_t held;               /* columns that show colours within the tolerance, and not their own */
    uint32_t sgr_foreground, sgr_background;
    DiffConfig config;
    NtAnsiBuffer buffer;
    NtAnsiDiffStats stats;
    ColorSlot colors[COLOR_SLOTS];
    GlyphSlot glyphs[GLYPH_SLOTS];
};

NT_DECLARE_ALIGNMENT(NtAnsiDiff);
NT_DECLARE_ALIGNMENT(DiffCell);

NtResult nt_ansi_diff_create(const NtAllocator *provided, NtAnsiDiff **out)
{
    NtAllocator allocator;
    if (!out || !nt_allocator_get(provided, &allocator)) return NT_RESULT_INVALID_ARGUMENT;
    NtAnsiDiff *diff = nt_allocate(&allocator, sizeof(*diff), NT_ALIGNMENT(NtAnsiDiff));
    if (!diff) return NT_RESULT_ALLOCATION_FAILED;
    memset(diff, 0, sizeof(*diff));
    diff->allocator = allocator;
    diff->buffer.allocator = allocator;
    *out = diff;
    return NT_RESULT_OK;
}

static void release_grid(const NtAllocator *allocator, DiffGrid *grid)
{
    nt_release(allocator, grid->cells, grid->cell_capacity * sizeof(DiffCell), NT_ALIGNMENT(DiffCell));
    nt_release(allocator, grid->pool, grid->pool_capacity, 1);
    *grid = (DiffGrid){0};
}

void nt_ansi_diff_destroy(NtAnsiDiff *diff)
{
    if (!diff) return;
    const NtAllocator allocator = diff->allocator;
    release_grid(&allocator, &diff->grids[0]);
    release_grid(&allocator, &diff->grids[1]);
    nt_ansi_buffer_release(&diff->buffer);
    nt_release(&allocator, diff, sizeof(*diff), NT_ALIGNMENT(NtAnsiDiff));
}

void nt_ansi_diff_invalidate(NtAnsiDiff *diff)
{
    if (!diff) return;
    diff->shown = false;
    diff->sgr_known = false;
}

NtResult nt_ansi_diff_set_tolerance(NtAnsiDiff *diff, uint8_t levels)
{
    if (!diff || levels > NT_ANSI_TOLERANCE_LIMIT) return NT_RESULT_INVALID_ARGUMENT;
    diff->tolerance = levels;
    return NT_RESULT_OK;
}

size_t nt_ansi_diff_held(const NtAnsiDiff *diff)
{
    return diff && diff->shown ? diff->held : 0;
}

NtAnsiDiffStats nt_ansi_diff_stats(const NtAnsiDiff *diff)
{
    return diff ? diff->stats : (NtAnsiDiffStats){0};
}

static DiffConfig config_of(const NtAnsiPresenter *presenter)
{
    const NtTerminalCapabilities caps = presenter->capabilities;
    DiffConfig config;
    memset(&config, 0, sizeof(config));
    config.color = caps.color;
    config.utf8 = caps.utf8;
    config.half_blocks = caps.half_blocks;
    config.braille = caps.braille;
    config.width = caps.width;
    if (caps.color != NT_COLOR_MONO) config.matte = (NtRgba){presenter->matte.red, presenter->matte.green,
                                                             presenter->matte.blue, 0};
    if (caps.color == NT_COLOR_INDEXED) {
        config.palette_count = presenter->palette.count;
        memcpy(config.palette, presenter->palette.colors, presenter->palette.count * sizeof(NtRgba));
    }
    return config;
}

static bool same_rgba(NtRgba a, NtRgba b)
{
    return a.red == b.red && a.green == b.green && a.blue == b.blue && a.alpha == b.alpha;
}

static bool same_config(const DiffConfig *a, const DiffConfig *b)
{
    return a->color == b->color && a->utf8 == b->utf8 && a->half_blocks == b->half_blocks &&
           a->braille == b->braille && a->width.ambiguous == b->width.ambiguous &&
           a->width.emoji == b->width.emoji && same_rgba(a->matte, b->matte) &&
           a->palette_count == b->palette_count &&
           !memcmp(a->palette, b->palette, a->palette_count * sizeof(NtRgba));
}

/* A change of any setting the resolution depends on starts over. */
static void configure(NtAnsiDiff *diff, const NtAnsiPresenter *presenter)
{
    const DiffConfig config = config_of(presenter);
    if (diff->configured && same_config(&diff->config, &config)) return;
    diff->config = config;
    diff->configured = true;
    diff->retained = diff->shown = diff->sgr_known = false;
    memset(diff->colors, 0, sizeof(diff->colors));
    memset(diff->glyphs, 0, sizeof(diff->glyphs));
}

static uint32_t pack(NtRgba color)
{
    return (uint32_t)color.red << 24 | (uint32_t)color.green << 16 | (uint32_t)color.blue << 8 | color.alpha;
}

static NtResult resolve_colors(NtAnsiDiff *diff, const NtAnsiPresenter *presenter, NtRgba foreground,
                               NtRgba background, uint32_t *fg_code, uint32_t *bg_code)
{
    const uint32_t fg = pack(foreground), bg = pack(background);
    const uint32_t hash = (fg * UINT32_C(0x9e3779b1)) ^ (bg * UINT32_C(0x85ebca77));
    ColorSlot *slot = &diff->colors[(hash ^ hash >> 15) & (COLOR_SLOTS - 1)];
    if (slot->used && slot->foreground_in == fg && slot->background_in == bg) {
        *fg_code = slot->foreground;
        *bg_code = slot->background;
        return NT_RESULT_OK;
    }
    const NtResult result = nt_ansi_cell_colors(presenter, (NtCellStyle){foreground, background}, fg_code, bg_code);
    if (result == NT_RESULT_OK) *slot = (ColorSlot){fg, bg, *fg_code, *bg_code, true};
    return result;
}

static uint8_t classify(NtAnsiDiff *diff, NtTerminalCapabilities caps, NtByteView glyph, uint8_t width)
{
    if (glyph.count <= 1 || glyph.count > GLYPH_KEY) return nt_ansi_glyph_class(caps, glyph, width);
    uint32_t hash = UINT32_C(2166136261) ^ width;
    for (size_t i = 0; i < glyph.count; ++i) hash = (hash ^ (unsigned char)glyph.data[i]) * UINT32_C(16777619);
    GlyphSlot *slot = &diff->glyphs[(hash ^ hash >> 16) & (GLYPH_SLOTS - 1)];
    if (slot->bytes == glyph.count && slot->columns == width && !memcmp(slot->glyph, glyph.data, glyph.count))
        return slot->glyph_class;
    const uint8_t glyph_class = nt_ansi_glyph_class(caps, glyph, width);
    slot->bytes = (uint8_t)glyph.count;
    slot->columns = width;
    slot->glyph_class = glyph_class;
    memcpy(slot->glyph, glyph.data, glyph.count);
    return glyph_class;
}

static NtResult prepare_grid(const NtAllocator *allocator, DiffGrid *grid, NtCellSize size)
{
    const size_t cells = (size_t)size.columns * size.rows;
    if (size.rows && cells / size.rows != size.columns) return NT_RESULT_OUT_OF_RANGE;
    if (cells > grid->cell_capacity) {
        if (cells > SIZE_MAX / sizeof(DiffCell)) return NT_RESULT_OUT_OF_RANGE;
        DiffCell *storage = nt_allocate(allocator, cells * sizeof(DiffCell), NT_ALIGNMENT(DiffCell));
        if (!storage) return NT_RESULT_ALLOCATION_FAILED;
        nt_release(allocator, grid->cells, grid->cell_capacity * sizeof(DiffCell), NT_ALIGNMENT(DiffCell));
        grid->cells = storage;
        grid->cell_capacity = cells;
    }
    grid->size = size;
    grid->pool_count = 0;
    return NT_RESULT_OK;
}

static NtResult pool_append(const NtAllocator *allocator, DiffGrid *grid, NtByteView glyph, uint32_t *offset)
{
    if (glyph.count > UINT32_MAX - grid->pool_count) return NT_RESULT_OUT_OF_RANGE;
    const size_t needed = grid->pool_count + glyph.count;
    if (needed > grid->pool_capacity) {
        size_t capacity = grid->pool_capacity ? grid->pool_capacity : 4096;
        while (capacity < needed) capacity *= 2;
        char *pool = nt_allocate(allocator, capacity, 1);
        if (!pool) return NT_RESULT_ALLOCATION_FAILED;
        if (grid->pool_count) memcpy(pool, grid->pool, grid->pool_count);
        nt_release(allocator, grid->pool, grid->pool_capacity, 1);
        grid->pool = pool;
        grid->pool_capacity = capacity;
    }
    *offset = (uint32_t)grid->pool_count;
    if (glyph.count) memcpy(grid->pool + grid->pool_count, glyph.data, glyph.count);
    grid->pool_count = needed;
    return NT_RESULT_OK;
}

/* The bytes a resolved slot goes out as. `based` holds 3 + NT_ANSI_BASED_LIMIT bytes. */
static NtByteView slot_bytes(const DiffGrid *grid, const DiffCell *cell, char *based)
{
    const NtByteView glyph = {cell->bytes ? grid->pool + cell->glyph : NULL, cell->bytes};
    return nt_ansi_glyph_bytes((NtAnsiGlyphKind)cell->kind,
                               nt_ansi_glyph_candidate(cell->glyph_class, glyph, based), cell->width);
}

/* Whether two truecolor codes differ by no more than `levels` in each channel. */
static bool near_to(uint32_t a, uint32_t b, int levels)
{
    if (a == b) return true;
    if (a == DEFAULT_COLOR || b == DEFAULT_COLOR) return false;
    for (unsigned shift = 0; shift < 24; shift += 8) {
        const int apart = (int)(a >> shift & 0xff) - (int)(b >> shift & 0xff);
        if (apart > levels || apart < -levels) return false;
    }
    return true;
}

typedef struct Emitter {
    NtAnsiBuffer *buffer;
    const DiffGrid *grid;
    NtColorMode mode;
    bool sgr_known, cursor_known;
    uint32_t foreground, background, x, y;
    size_t cells, runs;
} Emitter;

static unsigned digits(uint32_t value)
{
    unsigned count = 1;
    while (value >= 10) value /= 10, ++count;
    return count;
}

static size_t forward_cost(uint32_t columns)
{
    return columns == 1 ? 3 : 3 + digits(columns);
}

static char *put_forward(char *at, uint32_t columns)
{
    *at++ = '\x1b';
    *at++ = '[';
    if (columns != 1) at = nt_ansi_put_decimal(at, columns);
    *at++ = 'C';
    return at;
}

/* Append one slot's colour changes and bytes; the cursor advances by its width. */
static NtResult put_slot(Emitter *e, const DiffCell *cell, NtByteView bytes)
{
    char *at = nt_ansi_buffer_reserve(e->buffer, 48 + bytes.count);
    if (!at) return NT_RESULT_ALLOCATION_FAILED;
    char *const start = at;
    if (!e->sgr_known) {
        memcpy(at, "\x1b[0m", 4);
        at += 4;
        e->sgr_known = true;
        e->foreground = e->background = DEFAULT_COLOR;
    }
    const bool ink = !cell->blank && cell->foreground != e->foreground, ground = cell->background != e->background;
    if (e->mode != NT_COLOR_MONO && (ink || ground)) {
        *at++ = '\x1b';
        *at++ = '[';
        if (ink) at = nt_ansi_put_color(at, e->mode, true, cell->foreground);
        if (ink && ground) *at++ = ';';
        if (ground) at = nt_ansi_put_color(at, e->mode, false, cell->background);
        *at++ = 'm';
        if (ink) e->foreground = cell->foreground;
        e->background = cell->background;
    }
    memcpy(at, bytes.data, bytes.count);
    at += bytes.count;
    e->buffer->count += (size_t)(at - start);
    e->x += cell->width;
    return NT_RESULT_OK;
}

/* Rewriting an unchanged gap is cheaper than moving over it when its slots
 * need no colour change and their bytes are fewer than the move. */
static bool bridge(Emitter *e, const DiffCell *row, uint32_t to, size_t limit)
{
    size_t bytes = 0;
    char based[3 + NT_ANSI_BASED_LIMIT];
    for (uint32_t x = e->x; x < to; x += row[x].width) {
        const DiffCell *cell = &row[x];
        if (!cell->width || (e->mode != NT_COLOR_MONO &&
                             ((!cell->blank && cell->foreground != e->foreground) || cell->background != e->background)))
            return false;
        bytes += slot_bytes(e->grid, cell, based).count;
        if (bytes >= limit) return false;
    }
    return true;
}

static NtResult move_to(Emitter *e, const DiffCell *row, uint32_t x, uint32_t y)
{
    if (e->cursor_known && e->y == y && e->x == x) return NT_RESULT_OK;
    if (e->cursor_known && e->y == y && e->x < x && e->sgr_known && bridge(e, row, x, forward_cost(x - e->x))) {
        char based[3 + NT_ANSI_BASED_LIMIT];
        while (e->x < x) {
            const NtResult result = put_slot(e, &row[e->x], slot_bytes(e->grid, &row[e->x], based));
            if (result != NT_RESULT_OK) return result;
        }
        return NT_RESULT_OK;
    }
    char *at = nt_ansi_buffer_reserve(e->buffer, 32);
    if (!at) return NT_RESULT_ALLOCATION_FAILED;
    char *const start = at;
    const size_t absolute = x ? 4 + digits(y + 1) + digits(x + 1) : 3 + digits(y + 1);
    if (e->cursor_known && e->y == y && e->x < x && forward_cost(x - e->x) < absolute) {
        at = put_forward(at, x - e->x);
    } else if (e->cursor_known && e->y + 1 == y && 2 + (x ? forward_cost(x) : 0) < absolute) {
        *at++ = '\r';
        *at++ = '\n';
        if (x) at = put_forward(at, x);
    } else {
        *at++ = '\x1b';
        *at++ = '[';
        at = nt_ansi_put_decimal(at, y + 1);
        if (x) {
            *at++ = ';';
            at = nt_ansi_put_decimal(at, x + 1);
        }
        *at++ = 'H';
    }
    e->buffer->count += (size_t)(at - start);
    e->cursor_known = true;
    e->x = x;
    e->y = y;
    ++e->runs;
    return NT_RESULT_OK;
}

/* The left neighbour a cell's separation is checked against. */
typedef struct Left {
    NtAnsiGlyphKind kind;
    uint8_t glyph_class, width;
    NtByteView glyph;
    bool present;
} Left;

static NtByteView left_bytes(const Left *left, char *based)
{
    if (!left->present) return (NtByteView){0};
    return nt_ansi_glyph_bytes(left->kind, nt_ansi_glyph_candidate(left->glyph_class, left->glyph, based),
                               left->width);
}

static NtResult present_rows(NtAnsiDiff *diff, const NtAnsiPresenter *presenter, const NtFrame *frame,
                             const DiffGrid *old, DiffGrid *next, bool repaint, Emitter *e)
{
    const NtTerminalCapabilities caps = presenter->capabilities;
    const uint32_t columns = frame->size.columns;
    size_t held = 0;
    char based[2][3 + NT_ANSI_BASED_LIMIT];
    for (uint32_t y = 0; columns && y < frame->size.rows; ++y) {
        const FrameCell *frame_row = frame->cells + (size_t)y * columns;
        DiffCell *row = next->cells + (size_t)y * columns;
        const DiffCell *old_row = old ? old->cells + (size_t)y * columns : NULL;
        Left left = {0};
        bool left_same = true;
        for (uint32_t x = 0; x < columns;) {
            const FrameCell *cell = &frame_row[x];
            const FrameCell *lead = cell - cell->continuation;
            const NtByteView glyph = nt_frame_glyph_view(lead);
            const uint8_t width = lead->columns ? lead->columns : 1;
            DiffCell *n = &row[x];
            const DiffCell *o = old_row ? &old_row[x] : NULL;
            uint32_t offset;
            NtResult result = pool_append(&diff->allocator, next, glyph, &offset);
            if (result != NT_RESULT_OK) return result;
            *n = (DiffCell){.foreground_in = lead->foreground, .background_in = cell->background.color,
                            .glyph = offset, .bytes = (uint32_t)glyph.count, .width = width,
                            .columns = lead->columns};
            const bool same_glyph = o && o->width == width && o->columns == lead->columns &&
                                    o->bytes == glyph.count &&
                                    (!glyph.count || !memcmp(old->pool + o->glyph, glyph.data, glyph.count));
            n->glyph_class = same_glyph ? o->glyph_class : classify(diff, caps, glyph, width);
            if (caps.color != NT_COLOR_MONO) {
                /* A second half holds no resolution of its own, and a held cell not that of its own colours. */
                if (o && o->width && !o->held && same_rgba(o->foreground_in, n->foreground_in) &&
                    same_rgba(o->background_in, n->background_in)) {
                    n->foreground = o->foreground;
                    n->background = o->background;
                } else {
                    result = resolve_colors(diff, presenter, n->foreground_in, n->background_in,
                                            &n->foreground, &n->background);
                    if (result != NT_RESULT_OK) return result;
                }
            }
            if (same_glyph && left_same && !o->foreground_in.alpha == !n->foreground_in.alpha) {
                n->kind = o->kind;
            } else {
                const NtByteView previous = left_bytes(&left, based[0]);
                const NtByteView candidate = nt_ansi_glyph_candidate(n->glyph_class, glyph, based[1]);
                n->kind = (uint8_t)nt_ansi_glyph_kind(n->glyph_class, glyph.count, n->foreground_in.alpha,
                                                      previous, candidate);
            }
            n->blank = n->kind == NT_ANSI_SPACE || (n->kind == NT_ANSI_GLYPH && glyph.count == 1 && glyph.data[0] == ' ');
            /* A slot is unchanged when the same columns went out as the same bytes in the same colours.
             * Any other layout of a column, such as half of a wide glyph, compares unequal. */
            const bool same_output = o && o->width == width && o->kind == n->kind &&
                                     (n->kind != NT_ANSI_GLYPH || same_glyph);
            if (diff->tolerance && caps.color == NT_COLOR_TRUECOLOR) {
                /* Near enough to what the cell shows, it stays; near enough to the colour that is set, it takes that.
                 * Both are measured from the cell's own colours, so nothing adds up from frame to frame. */
                const int levels = diff->tolerance;
                const uint32_t ink = n->foreground, ground = n->background;
                const bool stays = !repaint && same_output && near_to(o->background, ground, levels) &&
                                   (n->blank || near_to(o->foreground, ink, levels));
                if (stays || near_to(e->foreground, ink, levels)) n->foreground = stays ? o->foreground : e->foreground;
                if (stays || near_to(e->background, ground, levels)) n->background = stays ? o->background : e->background;
                n->held = n->background != ground || (!n->blank && n->foreground != ink);
                if (n->held) held += width;
            }
            const bool same_colors = caps.color == NT_COLOR_MONO ||
                                     (o && (n->blank || o->foreground == n->foreground) && o->background == n->background);
            if (repaint || !same_output || !same_colors) {
                result = move_to(e, row, x, y);
                if (result != NT_RESULT_OK) return result;
                result = put_slot(e, n, slot_bytes(next, n, based[1]));
                if (result != NT_RESULT_OK) return result;
                e->cells += width;
            }
            left = (Left){(NtAnsiGlyphKind)n->kind, n->glyph_class, width, glyph, true};
            left_same = same_output;
            if (width == 2 && x + 1 < columns) row[x + 1] = (DiffCell){0};
            x += width;
        }
    }
    diff->held = held;
    return NT_RESULT_OK;
}

static void count(NtAnsiDiff *diff, size_t bytes, size_t cells, size_t runs)
{
    ++diff->stats.frames;
    diff->stats.bytes += bytes;
    diff->stats.cells_changed += cells;
    diff->stats.runs += runs;
    diff->stats.last_bytes = bytes;
    diff->stats.last_cells_changed = cells;
}

NtResult nt_ansi_diff_present_full(NtAnsiDiff *diff, const NtAnsiPresenter *presenter, const NtFrame *frame,
                                   bool synchronized)
{
    if (!diff || !frame || !presenter || !presenter->write ||
        !nt_ansi_capabilities_valid(presenter->capabilities, presenter->palette))
        return NT_RESULT_INVALID_ARGUMENT;
    diff->shown = diff->sgr_known = false;
    const bool interactive = presenter->capabilities.interactive;
    const bool bracket = synchronized && interactive;
    NtAnsiBuffer *buffer = &diff->buffer;
    buffer->count = 0;
    NtResult result = bracket ? nt_ansi_buffer_append(buffer, LITERAL("\x1b[?2026h")) : NT_RESULT_OK;
    if (result == NT_RESULT_OK)
        result = nt_ansi_encode_full(presenter, frame, LITERAL("\x1b[0m\x1b[2J"), buffer);
    if (result == NT_RESULT_OK && bracket) result = nt_ansi_buffer_append(buffer, LITERAL("\x1b[?2026l"));
    if (result == NT_RESULT_OK && buffer->count)
        result = presenter->write(presenter->write_context, (NtByteView){buffer->data, buffer->count});
    if (result != NT_RESULT_OK) return result;
    const NtCellSize size = nt_frame_size(frame);
    count(diff, buffer->count, size.columns ? (size_t)size.columns * size.rows : 0, size.columns ? size.rows : 0);
    return NT_RESULT_OK;
}

NtResult nt_ansi_diff_present(NtAnsiDiff *diff, const NtAnsiPresenter *presenter, const NtFrame *frame,
                              bool synchronized)
{
    if (!diff || !frame || !presenter || !presenter->write ||
        !nt_ansi_capabilities_valid(presenter->capabilities, presenter->palette))
        return NT_RESULT_INVALID_ARGUMENT;
    if (!presenter->capabilities.interactive) return nt_ansi_diff_present_full(diff, presenter, frame, false);
    configure(diff, presenter);
    const DiffGrid *old = diff->retained ? &diff->grids[diff->current] : NULL;
    if (old && (old->size.columns != frame->size.columns || old->size.rows != frame->size.rows)) old = NULL;
    const bool repaint = !old || !diff->shown;
    DiffGrid *next = &diff->grids[diff->current ^ 1u];
    NtAnsiBuffer *buffer = &diff->buffer;
    buffer->count = 0;
    Emitter e = {.buffer = buffer, .grid = next, .mode = presenter->capabilities.color,
                 .sgr_known = diff->sgr_known, .foreground = diff->sgr_foreground,
                 .background = diff->sgr_background};
    NtResult result = prepare_grid(&diff->allocator, next, frame->size);
    if (result == NT_RESULT_OK && synchronized) result = nt_ansi_buffer_append(buffer, LITERAL("\x1b[?2026h"));
    const size_t header = buffer->count;
    if (result == NT_RESULT_OK) result = present_rows(diff, presenter, frame, old, next, repaint, &e);
    if (result == NT_RESULT_OK && buffer->count == header) buffer->count = 0;
    if (result == NT_RESULT_OK && buffer->count && synchronized)
        result = nt_ansi_buffer_append(buffer, LITERAL("\x1b[?2026l"));
    if (result == NT_RESULT_OK && buffer->count)
        result = presenter->write(presenter->write_context, (NtByteView){buffer->data, buffer->count});
    if (result != NT_RESULT_OK) {
        diff->shown = diff->sgr_known = false;
        return result;
    }
    diff->current ^= 1u;
    diff->retained = diff->shown = true;
    diff->sgr_known = e.sgr_known;
    diff->sgr_foreground = e.foreground;
    diff->sgr_background = e.background;
    count(diff, buffer->count, e.cells, e.runs);
    return NT_RESULT_OK;
}
