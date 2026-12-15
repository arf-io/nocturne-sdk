#ifndef NOCTURNE_INTERNAL_FRAME_H
#define NOCTURNE_INTERNAL_FRAME_H

#include <nocturne/frame.h>
#include "render_list.h"

/* A cell's glyph. Most are one scalar or a short cluster, held in the cell itself so that writing, staging and
 * releasing a frame allocate nothing for them; a longer one is allocated. Which of the two is decided by the
 * glyph's length alone (nt_frame_glyph_small). */
typedef union FrameGlyph {
    char *heap;
    char small[8];
} FrameGlyph;

typedef struct FrameCell {
    FrameGlyph glyph;
    size_t bytes;
    NtRgba foreground;
    NtOwnerToken glyph_owner;
    NtCellBackground background;
    uint8_t columns;
    bool continuation, attached_background;
} FrameCell;

struct NtFrame {
    NtAllocator allocator;
    NtCellSize size;
    FrameCell *cells;
    NtRenderCounters *render; /* Borrowed from a publishing tree, including in nested stages. */
    NtPaintWatch *watch;      /* Set by a publishing tree while one node paints, on the frame it paints into and the
                               * one the tree shows; NULL otherwise and in stages. */
};

/* For the node painting now: a cell is about to be written for owner. */
static inline void nt_frame_watch_write(const NtFrame *frame, size_t index, uint64_t owner)
{
    NtPaintWatch *watch = frame->watch;
    if (!watch) return;
    const uint32_t x = (uint32_t)(index % frame->size.columns), y = (uint32_t)(index / frame->size.columns);
    const NtCellRect clip = watch->clip;
    if (owner != watch->owner) watch->marks |= NT_PAINT_ENTANGLED;
    /* Beyond its clip the node changes what others painted before it, wherever they lie. */
    if (x < (uint32_t)clip.origin.x || x - (uint32_t)clip.origin.x >= clip.size.columns ||
        y < (uint32_t)clip.origin.y || y - (uint32_t)clip.origin.y >= clip.size.rows)
        watch->marks |= NT_PAINT_READ_FRAME | NT_PAINT_ENTANGLED;
}

/* For the node painting now: cells of the frame are about to be read, by any route. What the node paints then
 * follows from them, and they are not all there while it is painted alone. */
static inline void nt_frame_watch_read(const NtFrame *frame)
{
    if (frame->watch) frame->watch->marks |= NT_PAINT_READ_FRAME | NT_PAINT_ENTANGLED;
}

/* For a call that can change cells outside the painting node's clip: true when it must not be made, because the node
 * is painted alone and such a cell could not be put back. The mark has the tree painted instead, and the call is
 * made then. */
static inline bool nt_frame_watch_beyond(const NtFrame *frame, size_t index, size_t count)
{
    const NtPaintWatch *watch = frame->watch;
    if (!watch || !watch->alone) return false;
    const uint32_t x = (uint32_t)(index % frame->size.columns), y = (uint32_t)(index / frame->size.columns);
    const NtCellRect clip = watch->clip;
    if (x >= (uint32_t)clip.origin.x && y >= (uint32_t)clip.origin.y && y - (uint32_t)clip.origin.y < clip.size.rows &&
        x - (uint32_t)clip.origin.x < clip.size.columns && count <= clip.size.columns - (x - (uint32_t)clip.origin.x))
        return false;
    nt_frame_watch_read(frame);
    return true;
}

static inline bool nt_frame_glyph_small(size_t bytes)
{
    return bytes <= sizeof(((FrameGlyph *)0)->small);
}

/* The glyph's bytes, or NULL for a cell without one. Valid until the cell changes or its frame is mutated. */
static inline const char *nt_frame_glyph_data(const FrameCell *cell)
{
    return !cell->bytes ? NULL : nt_frame_glyph_small(cell->bytes) ? cell->glyph.small : cell->glyph.heap;
}

static inline NtByteView nt_frame_glyph_view(const FrameCell *cell)
{
    return (NtByteView){nt_frame_glyph_data(cell), cell->bytes};
}

static inline size_t nt_frame_index(const NtFrame *frame, NtCellPoint cell)
{
    return (size_t)cell.y * frame->size.columns + (uint32_t)cell.x;
}

static inline size_t nt_frame_lead(const NtFrame *frame, size_t index)
{
    return index - frame->cells[index].continuation;
}

NtResult nt_frame_validate_glyph(NtByteView glyph);
NtResult nt_frame_copy_glyph(const NtFrame *frame, NtByteView glyph, FrameGlyph *out);
void nt_frame_release_glyph(const NtFrame *frame, FrameGlyph glyph, size_t bytes);
bool nt_frame_holds_glyph(const NtFrame *frame, size_t index, NtByteView glyph, uint8_t columns);
void nt_frame_remove_glyph(NtFrame *frame, size_t index, bool preserve_background);
void nt_frame_store_glyph(NtFrame *frame, size_t index, FrameGlyph glyph, size_t bytes,
                          uint8_t columns, NtRgba foreground, NtOwnerToken owner,
                          bool preserve_background);
NtResult nt_frame_stage(const NtFrame *frame, NtFrame *out);
void nt_frame_discard(NtFrame *frame);
/* Every cell back to empty, as nt_frame_create makes them, without allocating. */
void nt_frame_empty(NtFrame *frame);
void nt_frame_publish(NtFrame *frame, NtFrame *stage);
/* A cell set aside and put back, for a paint that may have to be undone. nt_frame_save_cell copies the cell at
 * index, with a copy of its own of a glyph too long to be held in the cell. nt_frame_restore_cell puts a saved
 * cell back in place of whatever the cell holds now; nt_frame_drop_cell releases a saved cell that is not needed. */
NtResult nt_frame_save_cell(const NtFrame *frame, size_t index, FrameCell *out);
void nt_frame_restore_cell(NtFrame *frame, size_t index, const FrameCell *saved);
void nt_frame_drop_cell(const NtFrame *frame, const FrameCell *saved);

#endif
