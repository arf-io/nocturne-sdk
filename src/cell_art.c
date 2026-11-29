/* Retained cell art and its composition rule. The flatten-and-mix rule
 * flattens the cell beneath to one color, then mixes ink and background
 * over it at the art's opacity. */
#include <nocturne/cell_art.h>

#include "cell_art_internal.h"
#include "color_internal.h"
#include "component_internal.h"
#include "frame_internal.h"

#include <string.h>

NT_DECLARE_ALIGNMENT(NtArtCell);
NT_DECLARE_ALIGNMENT(NtCellArt);

bool nt_art_cell_valid(NtArtCell cell)
{
    const uint32_t s = cell.scalar;
    return s == 0 || (s >= 32 && s <= 0x10ffffu && !(s >= 0xd800u && s <= 0xdfffu));
}

NtResult nt_cell_art_allocate(const NtAllocator *allocator, NtCellSize size, NtCellArt **out)
{
    NtAllocator chosen;
    if (!out || !nt_allocator_get(allocator, &chosen) || !size.columns || !size.rows)
        return NT_RESULT_INVALID_ARGUMENT;
    if ((uint64_t)size.columns * size.rows > SIZE_MAX / sizeof(NtArtCell)) return NT_RESULT_OUT_OF_RANGE;
    const size_t count = (size_t)size.columns * size.rows;
    NtCellArt *art = nt_allocate(&chosen, sizeof *art, NT_ALIGNMENT(NtCellArt));
    if (!art) return NT_RESULT_ALLOCATION_FAILED;
    NtArtCell *cells = nt_allocate(&chosen, count * sizeof *cells, NT_ALIGNMENT(NtArtCell));
    if (!cells) {
        nt_release(&chosen, art, sizeof *art, NT_ALIGNMENT(NtCellArt));
        return NT_RESULT_ALLOCATION_FAILED;
    }
    *art = (NtCellArt){chosen, cells, size, count};
    *out = art;
    return NT_RESULT_OK;
}

NtResult nt_cell_art_create(const NtAllocator *allocator, NtCellSize size, NtCellArt **out)
{
    NtCellArt *art;
    const NtResult result = nt_cell_art_allocate(allocator, size, &art);
    if (result != NT_RESULT_OK) return result;
    for (size_t i = 0; i < art->count; ++i) art->cells[i] = (NtArtCell){0};
    *out = art;
    return NT_RESULT_OK;
}

void nt_cell_art_destroy(NtCellArt *art)
{
    if (!art) return;
    const NtAllocator allocator = art->allocator;
    nt_release(&allocator, art->cells, art->count * sizeof *art->cells, NT_ALIGNMENT(NtArtCell));
    nt_release(&allocator, art, sizeof *art, NT_ALIGNMENT(NtCellArt));
}

NtCellArtView nt_cell_art_view(const NtCellArt *art)
{
    return art ? (NtCellArtView){.cells = art->cells, .size = art->size} : (NtCellArtView){0};
}

NtResult nt_cell_art_set(NtCellArt *art, NtCellPoint at, NtArtCell cell)
{
    if (!art || !nt_art_cell_valid(cell)) return NT_RESULT_INVALID_ARGUMENT;
    if (at.x < 0 || at.y < 0 || (uint32_t)at.x >= art->size.columns || (uint32_t)at.y >= art->size.rows)
        return NT_RESULT_OUT_OF_RANGE;
    art->cells[(size_t)at.y * art->size.columns + (size_t)at.x] = cell;
    return NT_RESULT_OK;
}

static NtRgba rgb24(uint32_t value)
{
    return (NtRgba){(uint8_t)(value >> 16), (uint8_t)(value >> 8), (uint8_t)value, 255};
}

NtResult nt_cell_art_from_words(const uint32_t *words, size_t count, NtCellSize size,
                                const NtAllocator *allocator, NtCellArt **out)
{
    if (!out || !size.columns || !size.rows || (count && !words)) return NT_RESULT_INVALID_ARGUMENT;
    const uint64_t cells = (uint64_t)size.columns * size.rows;
    if (cells > SIZE_MAX / 3 || count != (size_t)cells * 3) return NT_RESULT_INVALID_ARGUMENT;
    for (size_t i = 0; i < count; i += 3)
        if (!nt_art_cell_valid((NtArtCell){.scalar = words[i], .foreground = {0}, .background = {0}}) ||
            words[i + 1] > 0xffffffu || words[i + 2] > 0xffffffu)
            return NT_RESULT_INVALID_ARGUMENT;
    NtCellArt *art;
    const NtResult result = nt_cell_art_allocate(allocator, size, &art);
    if (result != NT_RESULT_OK) return result;
    for (size_t i = 0; i < art->count; ++i)
        art->cells[i] = (NtArtCell){.scalar = words[3 * i], .foreground = rgb24(words[3 * i + 1]), .background = rgb24(words[3 * i + 2])};
    *out = art;
    return NT_RESULT_OK;
}

static bool view_valid(NtCellArtView art)
{
    if (!art.size.columns || !art.size.rows || !art.cells) return false;
    if ((uint64_t)art.size.columns * art.size.rows > SIZE_MAX / sizeof(NtArtCell)) return false;
    const size_t count = (size_t)art.size.columns * art.size.rows;
    for (size_t i = 0; i < count; ++i)
        if (!nt_art_cell_valid(art.cells[i])) return false;
    return true;
}

static bool options_valid(const NtCellArtOptions *options)
{
    return options && nt_unit_interval(options->opacity) &&
           nt_mix_rules_valid(&options->mix) &&
           view_valid(options->art);
}

static NtRgba opaque(NtRgba color)
{
    color.alpha = 255;
    return color;
}

static size_t encode_utf8(uint32_t scalar, char *out)
{
    if (scalar < 0x80) { out[0] = (char)scalar; return 1; }
    if (scalar < 0x800) {
        out[0] = (char)(0xc0 | (scalar >> 6)); out[1] = (char)(0x80 | (scalar & 63)); return 2;
    }
    if (scalar < 0x10000) {
        out[0] = (char)(0xe0 | (scalar >> 12)); out[1] = (char)(0x80 | ((scalar >> 6) & 63));
        out[2] = (char)(0x80 | (scalar & 63)); return 3;
    }
    out[0] = (char)(0xf0 | (scalar >> 18)); out[1] = (char)(0x80 | ((scalar >> 12) & 63));
    out[2] = (char)(0x80 | ((scalar >> 6) & 63)); out[3] = (char)(0x80 | (scalar & 63));
    return 4;
}

typedef NtResult (*WriteGlyph)(void *target, NtCellPoint local, NtByteView glyph, NtCellStyle style);

static NtResult draw(const NtSurfaceView *view, NtCellPoint at, const NtCellArtOptions *options,
                     WriteGlyph write, void *target)
{
    if (!view || !view->frame || !options_valid(options)) return NT_RESULT_INVALID_ARGUMENT;
    const double t = options->opacity;
    if (t <= 0) return NT_RESULT_OK;
    const NtCellArtView art = options->art;
    const NtCellSize extent = nt_frame_size(view->frame);
    for (uint32_t row = 0; row < art.size.rows; ++row) {
        for (uint32_t column = 0; column < art.size.columns; ++column) {
            const NtArtCell cell = art.cells[(size_t)row * art.size.columns + column];
            if (!cell.scalar) continue;
            const int64_t lx = (int64_t)at.x + column, ly = (int64_t)at.y + row;
            const int64_t fx = view->bounds.origin.x + lx, fy = view->bounds.origin.y + ly;
            if (lx < INT32_MIN || lx > INT32_MAX || ly < INT32_MIN || ly > INT32_MAX ||
                fx < 0 || fy < 0 || fx >= extent.columns || fy >= extent.rows) continue;
            const NtCellPoint local = {(int32_t)lx, (int32_t)ly};
            double coverage;
            if (nt_surface_coverage(view, local, &coverage) != NT_RESULT_OK || coverage <= 0) continue;
            NtCellView beneath;
            NtResult result = nt_frame_cell(view->frame, (NtCellPoint){(int32_t)fx, (int32_t)fy}, &beneath);
            if (result != NT_RESULT_OK) return result;
            NtCellStyle style = {.foreground = cell.foreground, .background = cell.background};
            if (beneath.style.background.alpha == 255) {
                const NtRgba base = nt_glyph_flatten(beneath.glyph, beneath.style, &options->mix);
                style.foreground = opaque(nt_rgba_mix(base, cell.foreground, t, &options->mix));
                style.background = opaque(nt_rgba_mix(base, cell.background, t, &options->mix));
            } else {
                const uint8_t alpha = (uint8_t)(t * 255.0 + .5);
                style.foreground.alpha = (uint8_t)(cell.foreground.alpha * alpha / 255);
                style.background.alpha = (uint8_t)(cell.background.alpha * alpha / 255);
            }
            char bytes[4];
            NtByteView glyph = {bytes, encode_utf8(cell.scalar, bytes)};
            if (nt_frame_validate_glyph(glyph) != NT_RESULT_OK) glyph = (NtByteView){"\xef\xbf\xbd", 3};
            result = write(target, local, glyph, style);
            if (result != NT_RESULT_OK) return result;
        }
    }
    return NT_RESULT_OK;
}

typedef struct SurfaceTarget { const NtSurfaceView *view; NtOwnerToken owner; } SurfaceTarget;

static NtResult write_surface(void *target, NtCellPoint local, NtByteView glyph, NtCellStyle style)
{
    const SurfaceTarget *s = target;
    return nt_surface_glyph(s->view, local, glyph, 1, style, s->owner);
}

static NtResult write_paint(void *target, NtCellPoint local, NtByteView glyph, NtCellStyle style)
{
    return nt_paint_glyph(target, local, glyph, 1, style);
}

NtResult nt_surface_cell_art(const NtSurfaceView *view, NtCellPoint at,
                             const NtCellArtOptions *options, NtOwnerToken owner)
{
    SurfaceTarget target = {view, owner};
    return draw(view, at, options, write_surface, &target);
}

NtResult nt_paint_cell_art(NtPaintContext *paint, NtCellPoint at, const NtCellArtOptions *options)
{
    if (!paint) return NT_RESULT_INVALID_ARGUMENT;
    return draw(paint->surface, at, options, write_paint, paint);
}

/* The stock component owns a copy of its cells. */
typedef struct ArtState {
    NtAllocator allocator;
    NtCellArtOptions options;
    NtArtCell *cells;
    size_t count;
} ArtState;
NT_DECLARE_ALIGNMENT(ArtState);

static void dispose_art(void *value)
{
    ArtState *state = value;
    const NtAllocator allocator = state->allocator;
    nt_release(&allocator, state->cells, state->count * sizeof *state->cells, NT_ALIGNMENT(NtArtCell));
    nt_release(&allocator, state, sizeof *state, NT_ALIGNMENT(ArtState));
}

static NtResult copy_art(const NtAllocator *allocator, const NtCellArtOptions *options, ArtState **out)
{
    if (!options_valid(options)) return NT_RESULT_INVALID_ARGUMENT;
    const size_t count = (size_t)options->art.size.columns * options->art.size.rows;
    ArtState *state = nt_allocate(allocator, sizeof *state, NT_ALIGNMENT(ArtState));
    if (!state) return NT_RESULT_ALLOCATION_FAILED;
    NtArtCell *cells = nt_allocate(allocator, count * sizeof *cells, NT_ALIGNMENT(NtArtCell));
    if (!cells) {
        nt_release(allocator, state, sizeof *state, NT_ALIGNMENT(ArtState));
        return NT_RESULT_ALLOCATION_FAILED;
    }
    memcpy(cells, options->art.cells, count * sizeof *cells);
    *state = (ArtState){*allocator, *options, cells, count};
    state->options.art.cells = cells;
    *out = state;
    return NT_RESULT_OK;
}

static uint32_t limit(uint32_t value, NtExtentRange range)
{
    if (value < range.min) return range.min;
    return range.bounded && value > range.max ? range.max : value;
}

static NtResult measure_art(const void *value, NtMeasureContext *context, NtConstraints bounds,
                            NtCellSize *out)
{
    const ArtState *state = value;
    if (nt_measure_child_count(context)) return NT_RESULT_INVALID_ARGUMENT;
    *out = (NtCellSize){limit(state->options.art.size.columns, bounds.columns),
                        limit(state->options.art.size.rows, bounds.rows)};
    return NT_RESULT_OK;
}

static NtResult arrange_art(const void *value, NtLayoutContext *context, NtCellSize assigned)
{
    (void)value;
    (void)assigned;
    return nt_layout_child_count(context) ? NT_RESULT_INVALID_ARGUMENT : NT_RESULT_OK;
}

static NtResult paint_art(const void *value, NtPaintContext *paint, NtCellSize assigned)
{
    (void)assigned;
    const ArtState *state = value;
    return nt_paint_cell_art(paint, (NtCellPoint){0, 0}, &state->options);
}

static const NtComponentOps art_ops = {.measure = measure_art, .layout = arrange_art, .update = NULL, .paint = paint_art, .event = NULL, .dispose = dispose_art};

NtResult nt_cell_art_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                           const NtCellArtOptions *options, NtNodeId *out)
{
    if (!tree || !out) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    if (nt_node_null(parent)) {
        if (tree->root != NT_NO_SLOT) return NT_RESULT_INVALID_ARGUMENT;
    } else {
        const NtResult result = nt_node_validate(tree, parent);
        if (result != NT_RESULT_OK) return result;
    }
    ArtState *state;
    tree->busy = true;
    NtResult result = copy_art(&tree->allocator, options, &state);
    tree->busy = false;
    if (result != NT_RESULT_OK) return result;
    result = nt_tree_mount(tree, parent, &art_ops, state, mount, out);
    if (result != NT_RESULT_OK) dispose_art(state);
    return result;
}

NtResult nt_cell_art_update(NtTree *tree, NtNodeId node, const NtCellArtOptions *options)
{
    if (!tree) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    NtResult result = nt_node_validate(tree, node);
    if (result != NT_RESULT_OK) return result;
    NtNode *mounted = &tree->nodes[node.slot];
    if (mounted->ops.measure != art_ops.measure) return NT_RESULT_INVALID_ARGUMENT;
    ArtState *state;
    tree->busy = true;
    result = copy_art(&tree->allocator, options, &state);
    tree->busy = false;
    if (result != NT_RESULT_OK) return result;
    ArtState *old = mounted->state;
    mounted->state = state;
    nt_tree_dirty(tree, NT_INVALIDATE_LAYOUT);
    dispose_art(old);
    return NT_RESULT_OK;
}
