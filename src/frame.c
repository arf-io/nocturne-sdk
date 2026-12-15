#include "frame_internal.h"

#include <nocturne/text.h>

#include "allocator.h"
#include "text_internal.h"
#include <string.h>

NT_DECLARE_ALIGNMENT(NtFrame);
NT_DECLARE_ALIGNMENT(FrameCell);

static NtResult allocate_cells(const NtAllocator *allocator, NtCellSize size, FrameCell **out)
{
    const uint32_t limit = (uint32_t)INT32_MAX + 1;
    if (size.columns > limit || size.rows > limit)
        return NT_RESULT_OUT_OF_RANGE;
    if (!size.columns || !size.rows) {
        *out = NULL;
        return NT_RESULT_OK;
    }
    if (size.rows > (SIZE_MAX / sizeof(FrameCell)) / size.columns)
        return NT_RESULT_OUT_OF_RANGE;
    const size_t count = (size_t)size.columns * size.rows;
    FrameCell *cells = nt_allocate(allocator, count * sizeof(*cells), NT_ALIGNMENT(FrameCell));
    if (!cells) return NT_RESULT_ALLOCATION_FAILED;
    for (size_t i = 0; i < count; ++i)
        cells[i] = (FrameCell){0};
    *out = cells;
    return NT_RESULT_OK;
}

static void release_glyph(const NtAllocator *allocator, const FrameCell *cell)
{
    if (!nt_frame_glyph_small(cell->bytes)) nt_release(allocator, cell->glyph.heap, cell->bytes, 1);
}

static void release_cells(const NtFrame *frame)
{
    if (!frame->cells) return;
    const size_t count = (size_t)frame->size.columns * frame->size.rows;
    for (size_t i = 0; i < count; ++i)
        release_glyph(&frame->allocator, &frame->cells[i]);
    nt_release(&frame->allocator, frame->cells, count * sizeof(*frame->cells),
               NT_ALIGNMENT(FrameCell));
}

NtResult nt_frame_create(const NtAllocator *allocator, NtCellSize size, NtFrame **out)
{
    NtAllocator resolved;
    if (!out || !nt_allocator_get(allocator, &resolved)) return NT_RESULT_INVALID_ARGUMENT;
    FrameCell *cells;
    NtResult result = allocate_cells(&resolved, size, &cells);
    if (result != NT_RESULT_OK) return result;

    NtFrame *frame = nt_allocate(&resolved, sizeof(*frame), NT_ALIGNMENT(NtFrame));
    if (!frame) {
        const NtFrame unpublished = { resolved, size, cells, NULL, NULL };
        release_cells(&unpublished);
        return NT_RESULT_ALLOCATION_FAILED;
    }
    *frame = (NtFrame){ resolved, size, cells, NULL, NULL };
    *out = frame;
    return NT_RESULT_OK;
}

void nt_frame_destroy(NtFrame *frame)
{
    if (!frame) return;
    const NtAllocator allocator = frame->allocator;
    release_cells(frame);
    nt_release(&allocator, frame, sizeof(*frame), NT_ALIGNMENT(NtFrame));
}

NtCellSize nt_frame_size(const NtFrame *frame)
{
    return frame ? frame->size : (NtCellSize){0};
}

NtResult nt_frame_resize(NtFrame *frame, NtCellSize size)
{
    if (!frame) return NT_RESULT_INVALID_ARGUMENT;
    if (size.columns == frame->size.columns && size.rows == frame->size.rows)
        return NT_RESULT_OK;
    if (frame->watch) return NT_RESULT_WRONG_PHASE; /* A node is painting into it, and every node was placed for its size. */
    FrameCell *cells;
    NtResult result = allocate_cells(&frame->allocator, size, &cells);
    if (result != NT_RESULT_OK) return result;

    if (cells && frame->cells) {
        const uint32_t rows = size.rows < frame->size.rows ? size.rows : frame->size.rows;
        const uint32_t cols = size.columns < frame->size.columns ? size.columns : frame->size.columns;
        for (uint32_t y = 0; y < rows; ++y) {
            FrameCell *old_row = frame->cells + (size_t)y * frame->size.columns;
            FrameCell *new_row = cells + (size_t)y * size.columns;
            for (uint32_t x = 0; x < cols; ++x) {
                FrameCell *old = &old_row[x];
                if (old->columns > cols - x) {
                    if (!old->attached_background) new_row[x].background = old->background;
                    continue;
                }
                new_row[x] = *old;
                old->bytes = 0;
            }
        }
    }
    release_cells(frame);
    frame->size = size;
    frame->cells = cells;
    return NT_RESULT_OK;
}

static bool contains(const NtFrame *frame, NtCellPoint cell)
{
    return cell.x >= 0 && cell.y >= 0 && (uint32_t)cell.x < frame->size.columns &&
           (uint32_t)cell.y < frame->size.rows;
}

NtResult nt_frame_cell(const NtFrame *frame, NtCellPoint position, NtCellView *out)
{
    if (!frame || !out) return NT_RESULT_INVALID_ARGUMENT;
    if (!contains(frame, position)) return NT_RESULT_OUT_OF_RANGE;
    nt_frame_watch_read(frame);

    const FrameCell *cell = &frame->cells[nt_frame_index(frame, position)];
    const FrameCell *lead = cell - cell->continuation;
    position.x -= cell->continuation;
    const NtOwnerToken owner = lead->columns &&
        (lead->foreground.alpha || !cell->background.color.alpha) ?
        lead->glyph_owner : cell->background.owner;
    *out = (NtCellView){ .glyph = nt_frame_glyph_view(lead), .lead = position, .glyph_columns = lead->columns,
                         .style = {.foreground = lead->foreground, .background = cell->background.color}, .owner = owner };
    return NT_RESULT_OK;
}

NtResult nt_frame_background(const NtFrame *frame, NtCellPoint position, NtCellBackground *out)
{
    if (!frame || !out) return NT_RESULT_INVALID_ARGUMENT;
    if (!contains(frame, position)) return NT_RESULT_OUT_OF_RANGE;
    nt_frame_watch_read(frame);
    *out = frame->cells[nt_frame_index(frame, position)].background;
    return NT_RESULT_OK;
}

void nt_frame_remove_glyph(NtFrame *frame, size_t index, bool preserve_background)
{
    FrameCell *lead = &frame->cells[nt_frame_lead(frame, index)];
    const unsigned count = lead->columns == 2 ? 2 : 1;
    if (frame->watch) {
        /* The node painting now loses what was beneath it: another node's glyph, or the cell's background. */
        nt_frame_watch_write(frame, index, lead->columns ? lead->glyph_owner : frame->watch->owner);
        if (!preserve_background) frame->watch->marks |= NT_PAINT_ENTANGLED;
    }
    release_glyph(&frame->allocator, lead);
    for (unsigned i = 0; i < count; ++i) {
        const NtCellBackground background = preserve_background ?
            lead[i].background : (NtCellBackground){0};
        lead[i] = (FrameCell){.background = background};
    }
}

NtResult nt_frame_validate_glyph(NtByteView glyph)
{
    /* A frame takes every plain glyph: no need to measure. */
    if (glyph.data && glyph.count && nt_plain_glyph(glyph, 0) == glyph.count) return NT_RESULT_OK;
    NtGlyphMetrics metrics;
    const NtWidthPolicy policy = { .ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_ONE };
    const NtResult result = nt_glyph_measure(glyph, policy, &metrics);
    if (result != NT_RESULT_OK) return result;
    return metrics.presentation == NT_GLYPH_PRESENTATION_TEXT || metrics.presentation == NT_GLYPH_PRESENTATION_EMOJI ||
           metrics.presentation == NT_GLYPH_PRESENTATION_ISOLATED_MARK ? NT_RESULT_OK : NT_RESULT_INVALID_ARGUMENT;
}

NtResult nt_frame_copy_glyph(const NtFrame *frame, NtByteView glyph, FrameGlyph *out)
{
    FrameGlyph copy = {0};
    if (nt_frame_glyph_small(glyph.count)) {
        if (glyph.count) memcpy(copy.small, glyph.data, glyph.count);
    } else {
        copy.heap = nt_allocate(&frame->allocator, glyph.count, 1);
        if (!copy.heap) return NT_RESULT_ALLOCATION_FAILED;
        memcpy(copy.heap, glyph.data, glyph.count);
    }
    *out = copy;
    return NT_RESULT_OK;
}

/* A copy that was made and then not stored. */
void nt_frame_release_glyph(const NtFrame *frame, FrameGlyph glyph, size_t bytes)
{
    if (!nt_frame_glyph_small(bytes)) nt_release(&frame->allocator, glyph.heap, bytes, 1);
}

/* Whether the cell at index already leads with exactly this glyph and footprint: writing it again then changes only
 * its colours and owner, and the glyph needs neither measuring nor copying. */
bool nt_frame_holds_glyph(const NtFrame *frame, size_t index, NtByteView glyph, uint8_t columns)
{
    const FrameCell *cell = &frame->cells[index];
    return !cell->continuation && cell->columns == columns && cell->bytes == glyph.count && glyph.count &&
           !memcmp(nt_frame_glyph_data(cell), glyph.data, glyph.count);
}

void nt_frame_store_glyph(NtFrame *frame, size_t index, FrameGlyph glyph, size_t bytes,
                          uint8_t columns, NtRgba foreground, NtOwnerToken owner,
                          bool preserve_background)
{
    nt_frame_watch_write(frame, index, owner);
    nt_frame_remove_glyph(frame, index, preserve_background);
    if (columns == 2) {
        nt_frame_remove_glyph(frame, index + 1, preserve_background);
        frame->cells[index + 1].continuation = true;
    }
    FrameCell *lead = &frame->cells[index];
    lead->glyph = glyph;
    lead->bytes = bytes;
    lead->foreground = foreground;
    lead->glyph_owner = owner;
    lead->columns = columns;
}

NtResult nt_frame_set_glyph(NtFrame *frame, NtCellPoint lead, NtByteView glyph,
                           uint8_t columns, NtCellStyle style, NtOwnerToken owner)
{
    if (!frame || (columns != 1 && columns != 2)) return NT_RESULT_INVALID_ARGUMENT;
    if (!contains(frame, lead) || columns > frame->size.columns - (uint32_t)lead.x)
        return NT_RESULT_OUT_OF_RANGE;
    const size_t index = nt_frame_index(frame, lead);
    if (frame->cells[index].continuation) return NT_RESULT_INVALID_ARGUMENT;
    NtResult result = nt_frame_validate_glyph(glyph);
    if (result != NT_RESULT_OK) return result;

    if (nt_frame_watch_beyond(frame, index, columns)) return NT_RESULT_OK;

    FrameGlyph copy = {0};
    result = nt_frame_copy_glyph(frame, glyph, &copy);
    if (result != NT_RESULT_OK) return result;
    nt_frame_store_glyph(frame, index, copy, glyph.count, columns, style.foreground, owner, false);
    const NtCellBackground background = {.color = style.background, .owner = style.background.alpha ? owner : 0};
    for (unsigned i = 0; i < columns; ++i) {
        frame->cells[index + i].background = background;
        frame->cells[index + i].attached_background = true;
    }
    return NT_RESULT_OK;
}

NtResult nt_frame_clear_glyph(NtFrame *frame, NtCellPoint cell)
{
    if (!frame) return NT_RESULT_INVALID_ARGUMENT;
    if (!contains(frame, cell)) return NT_RESULT_OUT_OF_RANGE;
    if (nt_frame_watch_beyond(frame, nt_frame_index(frame, cell), 1)) return NT_RESULT_OK;
    nt_frame_remove_glyph(frame, nt_frame_index(frame, cell), false);
    return NT_RESULT_OK;
}

NtResult nt_frame_stage(const NtFrame *frame, NtFrame *out)
{
    NtFrame stage = {frame->allocator, frame->size, NULL, frame->render, NULL};
    NtResult result = allocate_cells(&stage.allocator, stage.size, &stage.cells);
    if (result != NT_RESULT_OK) return result;
    const size_t count = (size_t)stage.size.columns * stage.size.rows;
    for (size_t i = 0; i < count; ++i) {
        FrameCell cell = frame->cells[i];
        if (cell.bytes && !nt_frame_glyph_small(cell.bytes)) {
            result = nt_frame_copy_glyph(&stage, nt_frame_glyph_view(&frame->cells[i]), &cell.glyph);
            if (result != NT_RESULT_OK) {
                release_cells(&stage);
                return result;
            }
        }
        stage.cells[i] = cell;
    }
    if (count && frame->render) {
        ++frame->render->full_frame_copies;
        frame->render->cells_copied += count;
    }
    /* What the painting node writes into the copy is not followed cell by cell. */
    nt_frame_watch_read(frame);
    *out = stage;
    return NT_RESULT_OK;
}

void nt_frame_empty(NtFrame *frame)
{
    if (!frame->cells) return;
    const size_t count = (size_t)frame->size.columns * frame->size.rows;
    for (size_t i = 0; i < count; ++i) {
        release_glyph(&frame->allocator, &frame->cells[i]);
        frame->cells[i] = (FrameCell){0};
    }
}

void nt_frame_discard(NtFrame *frame)
{
    release_cells(frame);
}

void nt_frame_publish(NtFrame *frame, NtFrame *stage)
{
    FrameCell *previous = frame->cells;
    frame->cells = stage->cells;
    stage->cells = previous;
    release_cells(stage);
}

NtResult nt_frame_save_cell(const NtFrame *frame, size_t index, FrameCell *out)
{
    FrameCell cell = frame->cells[index];
    if (cell.bytes && !nt_frame_glyph_small(cell.bytes)) {
        const NtResult result = nt_frame_copy_glyph(frame, nt_frame_glyph_view(&frame->cells[index]), &cell.glyph);
        if (result != NT_RESULT_OK) return result;
    }
    *out = cell;
    return NT_RESULT_OK;
}

void nt_frame_restore_cell(NtFrame *frame, size_t index, const FrameCell *saved)
{
    release_glyph(&frame->allocator, &frame->cells[index]);
    frame->cells[index] = *saved;
}

void nt_frame_drop_cell(const NtFrame *frame, const FrameCell *saved)
{
    release_glyph(&frame->allocator, saved);
}

NtResult nt_frame_map_colors(NtFrame *frame, NtFrameColorMap map, void *user)
{
    if (!frame || !map) return NT_RESULT_INVALID_ARGUMENT;
    const size_t count = (size_t)frame->size.columns * frame->size.rows;
    if (nt_frame_watch_beyond(frame, 0, SIZE_MAX)) return NT_RESULT_OK;
    nt_frame_watch_read(frame);
    /* Two passes, so a failing callback changes nothing. */
    for (int commit = 0; commit < 2; ++commit) {
        for (size_t i = 0; i < count; ++i) {
            FrameCell *cell = &frame->cells[i];
            const NtCellPoint at = {(int32_t)(i % frame->size.columns), (int32_t)(i / frame->size.columns)};
            if (cell->bytes && !cell->continuation) {
                NtRgba mapped = cell->foreground;
                const NtFrameColor ink = {.cell = at, .foreground = true, .color = cell->foreground};
                const NtResult result = map(user, &ink, &mapped);
                if (result != NT_RESULT_OK) return result;
                if (commit) cell->foreground = mapped;
            }
            NtRgba mapped = cell->background.color;
            const NtFrameColor paper = {.cell = at, .foreground = false, .color = cell->background.color};
            const NtResult result = map(user, &paper, &mapped);
            if (result != NT_RESULT_OK) return result;
            if (commit) cell->background.color = mapped;
        }
    }
    return NT_RESULT_OK;
}
