#ifndef NOCTURNE_INTERNAL_FRAME_H
#define NOCTURNE_INTERNAL_FRAME_H

#include <nocturne/frame.h>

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
};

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
void nt_frame_publish(NtFrame *frame, NtFrame *stage);

#endif
