#include <nocturne/backdrop.h>

#include "allocator.h"
#include "component_internal.h"

typedef struct BackdropView {
    NtAllocator allocator;
    NtBackdropOptions options;
    NtTimeUs held;                  /* Time at which reduced motion froze the view. */
    NtMotionPolicy motion;
} BackdropView;

NT_DECLARE_ALIGNMENT(BackdropView);

static bool valid(const NtBackdropOptions *options)
{
    return options && (options->layers || !options->count);
}

static NtResult measure(const void *value, NtMeasureContext *context, NtConstraints bounds, NtCellSize *out)
{
    const BackdropView *state = value;
    if (nt_measure_child_count(context)) return NT_RESULT_INVALID_ARGUMENT;
    const NtCellSize want = state->options.view.size;
    uint32_t columns = want.columns < bounds.columns.min ? bounds.columns.min : want.columns;
    uint32_t rows = want.rows < bounds.rows.min ? bounds.rows.min : want.rows;
    if (bounds.columns.bounded && columns > bounds.columns.max) columns = bounds.columns.max;
    if (bounds.rows.bounded && rows > bounds.rows.max) rows = bounds.rows.max;
    *out = (NtCellSize){columns, rows};
    return NT_RESULT_OK;
}

static NtResult layout(const void *value, NtLayoutContext *context, NtCellSize assigned)
{
    (void)value;
    (void)assigned;
    return nt_layout_child_count(context) ? NT_RESULT_INVALID_ARGUMENT : NT_RESULT_OK;
}

static NtResult update(void *value, NtUpdateInfo info, NtUpdateReply *reply)
{
    BackdropView *state = value;
    if (info.motion == NT_MOTION_REDUCED && state->motion == NT_MOTION_FULL) state->held = info.now;
    state->motion = info.motion;
    NtTimeUs step = state->options.repaint_us;
    if (!step && nt_backdrop_animates(state->options.layers, state->options.count, &state->options.view)) step = 33333;
    if (!step || info.motion != NT_MOTION_FULL) return NT_RESULT_OK;
    reply->invalidate = NT_INVALIDATE_PAINT;
    if (step <= UINT64_MAX - info.now) reply->next = (NtDeadline){.scheduled = true, .at = info.now + step};
    return NT_RESULT_OK;
}

static NtResult paint(const void *value, NtPaintContext *context, NtCellSize assigned)
{
    const BackdropView *state = value;
    if (!assigned.columns || !assigned.rows) return NT_RESULT_OK;
    NtBackdropView view = state->options.view;
    view.size = assigned;
    view.time = nt_paint_motion(context) == NT_MOTION_FULL ? nt_paint_time(context) : state->held;
    NtFrame *frame;
    const NtAllocator *allocator = state->allocator.allocate ? &state->allocator : NULL;
    NtResult result = nt_frame_create(allocator, assigned, &frame);
    if (result != NT_RESULT_OK) return result;
    result = nt_backdrop_render(state->options.layers, state->options.count, &view, frame);
    const NtCellRect clip = nt_paint_clip(context);
    for (uint32_t y = 0; result == NT_RESULT_OK && y < clip.size.rows; ++y)
        for (uint32_t x = 0; result == NT_RESULT_OK && x < clip.size.columns; ++x) {
            const NtCellPoint at = {clip.origin.x + (int32_t)x, clip.origin.y + (int32_t)y};
            NtCellView cell;
            result = nt_frame_cell(frame, at, &cell);
            if (result != NT_RESULT_OK || cell.lead.x != at.x) continue;
            result = nt_paint_fill(context, (NtCellRect){at, {cell.glyph_columns ? cell.glyph_columns : 1, 1}},
                                   cell.style.background);
            if (result == NT_RESULT_OK && cell.glyph.count)
                result = nt_paint_glyph(context, at, cell.glyph, cell.glyph_columns,
                                        (NtCellStyle){.foreground = cell.style.foreground, .background = {0}});
        }
    nt_frame_destroy(frame);
    return result;
}

static void dispose(void *value)
{
    BackdropView *state = value;
    const NtAllocator allocator = state->allocator;
    nt_release(&allocator, state, sizeof(*state), NT_ALIGNMENT(BackdropView));
}

static const NtComponentOps backdrop_ops = {.measure = measure, .layout = layout, .update = update, .paint = paint, .event = NULL, .dispose = dispose};

NtResult nt_backdrop_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount, const NtBackdropOptions *options,
                           NtNodeId *out)
{
    if (!tree || !out || !valid(options)) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    if (!nt_node_null(parent)) {
        const NtResult result = nt_node_validate(tree, parent);
        if (result != NT_RESULT_OK) return result;
    }
    tree->busy = true;
    BackdropView *state = nt_allocate(&tree->allocator, sizeof(*state), NT_ALIGNMENT(BackdropView));
    tree->busy = false;
    if (!state) return NT_RESULT_ALLOCATION_FAILED;
    *state = (BackdropView){.allocator = tree->allocator, .options = *options, .motion = NT_MOTION_FULL};
    const NtResult result = nt_tree_mount(tree, parent, &backdrop_ops, state, mount, out);
    if (result != NT_RESULT_OK) {
        tree->busy = true;
        dispose(state);
        tree->busy = false;
    }
    return result;
}

NtResult nt_backdrop_set(NtTree *tree, NtNodeId node, const NtBackdropOptions *options)
{
    if (!tree || !valid(options)) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    const NtResult result = nt_node_validate(tree, node);
    if (result != NT_RESULT_OK) return result;
    NtNode *mount = &tree->nodes[node.slot];
    if (mount->ops.paint != paint) return NT_RESULT_INVALID_ARGUMENT;
    BackdropView *state = mount->state;
    state->options = *options;
    mount->updated = false;
    nt_tree_dirty(tree, NT_INVALIDATE_LAYOUT);
    return NT_RESULT_OK;
}
