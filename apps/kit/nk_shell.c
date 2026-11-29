#include "nk.h"

/* The shell lays every child over the whole window, in mount order. */
static NtResult shell_measure(const void *state, NtMeasureContext *context, NtConstraints constraints, NtCellSize *preferred)
{
    (void)state;
    const NtCellSize size = {constraints.columns.bounded ? constraints.columns.max : 132,
                             constraints.rows.bounded ? constraints.rows.max : 40};
    NtNodeId child = {0};
    for (;;) {
        if (nt_measure_child_after(context, child, &child) != NT_RESULT_OK || !child.tree) break;
        NtCellSize ignored;
        const NtConstraints exact = {{size.columns, size.columns, true}, {size.rows, size.rows, true}};
        const NtResult result = nt_measure_child(context, child, exact, &ignored);
        if (result != NT_RESULT_OK) return result;
    }
    *preferred = size;
    return NT_RESULT_OK;
}

static NtResult shell_layout(const void *state, NtLayoutContext *context, NtCellSize assigned)
{
    (void)state;
    NtNodeId child = {0};
    int32_t z = 0;
    for (;;) {
        if (nt_layout_child_after(context, child, &child) != NT_RESULT_OK || !child.tree) break;
        const NtResult result = nt_layout_place(context, child, (NtCellRect){{0, 0}, assigned}, z++, NULL);
        if (result != NT_RESULT_OK) return result;
    }
    return NT_RESULT_OK;
}

static NtResult shell_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    (void)state; (void)paint; (void)assigned;
    return NT_RESULT_OK;
}

static const NtComponentOps shell_ops = {.measure = shell_measure, .layout = shell_layout, .paint = shell_paint};

NtResult nk_shell_mount(NtTree *tree, NtNodeId *out)
{
    return nt_tree_mount(tree, (NtNodeId){0}, &shell_ops, NULL, (NtMountOptions){true, false, false}, out);
}

