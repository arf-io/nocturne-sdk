#ifndef NOCTURNE_CONTROLS_INTERNAL_H
#define NOCTURNE_CONTROLS_INTERNAL_H

#include <nocturne/controls.h>

#include "component_internal.h"
#include <string.h>

typedef struct NtControlPress {
    NtPointerId pointer;
    bool tracking, inside;
} NtControlPress;

NtResult nt_control_validate_mount(const NtTree *tree, NtNodeId parent, const NtNodeId *out);
NtResult nt_control_lookup(const NtTree *tree, NtNodeId node, const NtComponentOps *ops, void **out);
NtResult nt_control_leaf(const void *state, NtLayoutContext *context, NtCellSize assigned);
NtCellSize nt_control_fit(NtCellSize size, NtConstraints constraints);
NtCellStyle nt_control_colors(NtNodeId node, NtControlStyle style, bool engaged);
bool nt_control_style_valid(NtControlStyle style);
/* Whether two records draw alike. Bytes past a mark's length may differ, which only makes two marks count as two. */
bool nt_control_style_same(const NtControlStyle *a, const NtControlStyle *b);
static inline bool nt_cell_style_same(NtCellStyle a, NtCellStyle b)
{
    return !memcmp(&a,&b,sizeof(a));
}
static inline bool nt_bytes_same(NtByteView a, NtByteView b)
{
    return a.count == b.count && (!a.count || !memcmp(a.data,b.data,a.count));
}
/* The marks a style draws with: its own when custom, the stock set otherwise. */
const NtControlMarks *nt_control_marks(const NtControlStyle *style);
uint32_t nt_mark_columns(const NtMark *mark);
/* Draw at most limit columns of the mark from (x, y). */
NtResult nt_mark_paint(NtPaintContext *paint, const NtMark *mark, uint32_t x, uint32_t y,
                       uint32_t limit, NtCellStyle colors);
const NtAllocator *nt_control_allocator(const NtAllocator *allocator);
NtResult nt_control_text_layout(const NtAllocator *allocator, const NtText *text, NtWidthPolicy width,
                                NtWrapMode wrap, NtConstraints bounds, bool owned, NtTextLayout **out);
NtResult nt_control_draw_label(const NtAllocator *allocator, const NtText *text, NtWidthPolicy width,
                                NtPaintContext *paint, uint32_t x, uint32_t y, uint32_t columns,
                                NtCellStyle colors);
/* As above, wrapping over rows when wrap is not NT_WRAP_NONE. */
NtResult nt_control_draw_wrapped(const NtAllocator *allocator, const NtText *text, NtWidthPolicy width,
                                 NtWrapMode wrap, NtPaintContext *paint, uint32_t x, uint32_t y,
                                 NtCellSize box, NtCellStyle colors);
NtResult nt_control_emit(NtEventContext *context, NtControlEventKind kind, uint64_t value);
bool nt_control_pointer_inside(NtNodeId node, const NtPointerInput *pointer);
bool nt_control_pressed(NtNodeId node, NtControlPress press);
bool nt_control_press(NtNodeId node, NtControlPress *press, const NtEvent *event, NtEventReply *reply);
uint32_t nt_control_key(const NtEvent *event, bool repeat);

#endif
