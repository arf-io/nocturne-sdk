/* Colour reductions: a frame's colours to the nearest of a palette, as a
 * post-process or as a node that reduces its tree while mounted. */
#include <nocturne/color_reduction.h>
#include <nocturne/palette.h>

#include "controls_internal.h"

#include <string.h>

static const struct { const char *name, *description; size_t colors; } stock[] = {
    {"ansi16", "The 16 VGA colours of a 16-colour terminal.", 16},
    {"xterm256", "The 256 colours of an xterm: the colour cube and the greys before the 16 VGA colours.", 256},
};

size_t nt_color_reduction_count(void) { return sizeof stock / sizeof *stock; }

NtResult nt_color_reduction_info(size_t index, NtColorReductionInfo *out)
{
    if (!out) return NT_RESULT_INVALID_ARGUMENT;
    if (index >= nt_color_reduction_count()) return NT_RESULT_OUT_OF_RANGE;
    *out = (NtColorReductionInfo){stock[index].name, stock[index].description, stock[index].colors};
    return NT_RESULT_OK;
}

NtResult nt_color_reduction_find(const char *name, size_t *index)
{
    if (!name || !index) return NT_RESULT_INVALID_ARGUMENT;
    for (size_t i = 0; i < nt_color_reduction_count(); ++i)
        if (!strcmp(name, stock[i].name)) { *index = i; return NT_RESULT_OK; }
    return NT_RESULT_INVALID_ARGUMENT;
}

NtResult nt_color_reduction(const char *name, NtColorReduction *out)
{
    size_t index;
    if (!out) return NT_RESULT_INVALID_ARGUMENT;
    const NtResult r = nt_color_reduction_find(name, &index);
    if (r) return r;
    NtColorReduction reduction;
    memset(&reduction, 0, sizeof reduction);
    /* The cube and greys first for 256 colours, then the VGA colours. */
    if (index == 1)
        for (uint32_t entry = 16; entry < 256; ++entry) nt_palette_xterm(entry, &reduction.colors[reduction.count++]);
    for (uint32_t entry = 0; entry < 16; ++entry) nt_palette_xterm(entry, &reduction.colors[reduction.count++]);
    *out = reduction;
    return NT_RESULT_OK;
}

NtResult nt_color_reduction_palette(NtPaletteView palette, NtColorReduction *out)
{
    if (!out || !palette.colors || !palette.count || palette.count > NT_COLOR_REDUCTION_COLORS)
        return NT_RESULT_INVALID_ARGUMENT;
    NtColorReduction reduction;
    memset(&reduction, 0, sizeof reduction);
    for (size_t i = 0; i < palette.count; ++i)
        reduction.colors[i] = (NtRgba){palette.colors[i].red, palette.colors[i].green, palette.colors[i].blue, 255};
    reduction.count = palette.count;
    *out = reduction;
    return NT_RESULT_OK;
}

NtResult nt_color_reduction_color(void *user, const NtFrameColor *color, NtRgba *out)
{
    const NtColorReduction *reduction = user;
    if (!reduction || !color || !out || !reduction->count || reduction->count > NT_COLOR_REDUCTION_COLORS)
        return NT_RESULT_INVALID_ARGUMENT;
    size_t index;
    const NtResult result =
        nt_palette_nearest_encoded((NtPaletteView){.colors = reduction->colors, .count = reduction->count}, color->color, &index);
    if (result == NT_RESULT_OK) *out = reduction->colors[index];
    return result;
}

NtResult nt_color_reduction_frame(void *user, NtFrame *frame, NtTimeUs now, NtMotionPolicy motion)
{
    (void)now;
    (void)motion;
    const NtColorReduction *reduction = user;
    if (!reduction || !frame) return NT_RESULT_INVALID_ARGUMENT;
    if (reduction->map) return nt_frame_map_colors(frame, reduction->map, reduction->map_user);
    return nt_frame_map_colors(frame, nt_color_reduction_color, user);
}

/* ---- the node ---- */

typedef struct Reduction {
    NtAllocator allocator;
    NtTree *tree;
    NtColorReduction reduction;
} Reduction;

NT_DECLARE_ALIGNMENT(Reduction);

static NtResult measure(const void *value, NtMeasureContext *context, NtConstraints constraints, NtCellSize *out)
{
    (void)value;
    if (nt_measure_child_count(context)) return NT_RESULT_INVALID_ARGUMENT;
    *out = nt_control_fit((NtCellSize){0, 0}, constraints);
    return NT_RESULT_OK;
}

static NtResult layout(const void *value, NtLayoutContext *context, NtCellSize assigned)
{
    (void)value;
    (void)assigned;
    return nt_layout_child_count(context) ? NT_RESULT_INVALID_ARGUMENT : NT_RESULT_OK;
}

static NtResult paint(const void *value, NtPaintContext *context, NtCellSize assigned)
{
    (void)value;
    (void)context;
    (void)assigned;
    return NT_RESULT_OK;
}

/* Runs while the tree is busy removing the node: clear the post-process
 * directly when it is this node's. */
static void dispose(void *value)
{
    Reduction *state = value;
    if (state->tree && state->tree->post_process == nt_color_reduction_frame && state->tree->post_user == &state->reduction) {
        state->tree->post_process = NULL;
        state->tree->post_user = NULL;
        nt_tree_dirty(state->tree, NT_INVALIDATE_PAINT);
    }
    const NtAllocator allocator = state->allocator;
    nt_release(&allocator, state, sizeof *state, NT_ALIGNMENT(Reduction));
}

static const NtComponentOps ops = {.measure = measure, .layout = layout, .paint = paint, .dispose = dispose};

static bool valid(const NtColorReduction *reduction)
{
    return reduction && reduction->count >= 1 && reduction->count <= NT_COLOR_REDUCTION_COLORS;
}

NtResult nt_color_reduction_mount(NtTree *tree, NtNodeId parent, NtMountOptions options,
                                  const NtColorReduction *reduction, NtNodeId *out)
{
    NtResult result = nt_control_validate_mount(tree, parent, out);
    if (result != NT_RESULT_OK) return result;
    if (!valid(reduction)) return NT_RESULT_INVALID_ARGUMENT;
    tree->busy = true;
    Reduction *state = nt_allocate(&tree->allocator, sizeof *state, NT_ALIGNMENT(Reduction));
    tree->busy = false;
    if (!state) return NT_RESULT_ALLOCATION_FAILED;
    *state = (Reduction){.allocator = tree->allocator, .tree = NULL, .reduction = *reduction};
    NtNodeId node;
    result = nt_tree_mount(tree, parent, &ops, state, options, &node);
    if (result != NT_RESULT_OK) {
        nt_release(&state->allocator, state, sizeof *state, NT_ALIGNMENT(Reduction));
        return result;
    }
    state->tree = tree;
    result = nt_tree_set_post_process(tree, nt_color_reduction_frame, &state->reduction);
    if (result != NT_RESULT_OK) {
        nt_tree_remove(tree, node);
        return result;
    }
    *out = node;
    return NT_RESULT_OK;
}

NtResult nt_color_reduction_set(NtTree *tree, NtNodeId node, const NtColorReduction *reduction)
{
    if (!tree) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    void *value;
    NtResult result = nt_control_lookup(tree, node, &ops, &value);
    if (result != NT_RESULT_OK) return result;
    if (!valid(reduction)) return NT_RESULT_INVALID_ARGUMENT;
    Reduction *state = value;
    state->reduction = *reduction;
    return nt_tree_set_post_process(tree, nt_color_reduction_frame, &state->reduction);
}
