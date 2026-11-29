#ifndef NOCTURNE_INTERNAL_SHADE_H
#define NOCTURNE_INTERNAL_SHADE_H

#include <nocturne/shade.h>

#include "frame_internal.h"

static inline int64_t nt_shade_right(NtCellRect rect) { return (int64_t)rect.origin.x + rect.size.columns; }
static inline int64_t nt_shade_bottom(NtCellRect rect) { return (int64_t)rect.origin.y + rect.size.rows; }

static inline NtCellRect nt_shade_intersect(NtCellRect a, NtCellRect b)
{
    const int64_t x0 = a.origin.x > b.origin.x ? a.origin.x : b.origin.x;
    const int64_t y0 = a.origin.y > b.origin.y ? a.origin.y : b.origin.y;
    const int64_t x1 = nt_shade_right(a) < nt_shade_right(b) ? nt_shade_right(a) : nt_shade_right(b);
    const int64_t y1 = nt_shade_bottom(a) < nt_shade_bottom(b) ? nt_shade_bottom(a) : nt_shade_bottom(b);
    if (x1 <= x0 || y1 <= y0) return (NtCellRect){{(int32_t)x0,(int32_t)y0},{0,0}};
    return (NtCellRect){{(int32_t)x0,(int32_t)y0},{(uint32_t)(x1-x0),(uint32_t)(y1-y0)}};
}

/* A continuation reports its own background and no glyph. */
NtShadeCell nt_shade_cell_at(const NtFrame *frame, size_t index);
/* Write at a frame position. A two-column glyph reaching frame column
 * limit or beyond is written as its background only. */
NtResult nt_shade_write(NtFrame *stage, NtCellPoint at, int64_t limit, const NtShadeCell *cell,
                        NtOwnerToken owner);

#endif
