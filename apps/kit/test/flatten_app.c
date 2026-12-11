/* An application that draws translucent colors three ways over the matte,
 * for kit_flatten. Never installed.
 *
 *   rows 0 and 1   a translucent fill (nk_fill), with a translucent "A" at 0,0
 *   rows 2 and 3   nk_thumb of a frame whose only cell color is a translucent panel
 *
 * Each must show what the presenter's linear-light source-over gives. */
#include "nk.h"
#include <nocturne/widgets.h>

static const NtRgba fill = {200, 100, 50, 128};
static const NtRgba matte = {20, 40, 200, 255};
static const NtRgba ghost = {255, 255, 255, 128};

typedef struct Test {
    NtTree *source;
} Test;

static NtResult stage_measure(const void *state, NtMeasureContext *context, NtConstraints constraints, NtCellSize *preferred)
{
    (void)state; (void)context; (void)constraints;
    *preferred = (NtCellSize){12, 4};
    return NT_RESULT_OK;
}

static NtResult stage_layout(const void *state, NtLayoutContext *context, NtCellSize assigned)
{
    (void)state; (void)context; (void)assigned;
    return NT_RESULT_OK;
}

static NtResult stage_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    const Test *test = state;
    const NkInk ink = nk_ink(paint, assigned);
    nk_fill(&ink, 0, 0, 12, 2, fill);
    nk_text(&ink, 0, 0, "A", ghost);
    nk_thumb(&ink, 0, 2, 12, 2, nt_tree_frame(test->source), matte, 0.0);
    return NT_RESULT_OK;
}

static const NtComponentOps stage_ops = {.measure = stage_measure, .layout = stage_layout, .paint = stage_paint};

int main(int argc, char **argv)
{
    Test test = {0};
    NtTree *tree = NULL;
    NtNodeId node;
    if (nt_tree_create(NULL, &test.source) != NT_RESULT_OK) return 1;
    const NtPanelOptions panel = {.fill = fill};
    if (nt_panel_mount(test.source, (NtNodeId){0}, (NtMountOptions){.enabled = true}, &panel, &node) != NT_RESULT_OK) return 1;
    if (nt_tree_tick(test.source, 0, NT_MOTION_FULL) != NT_RESULT_OK) return 1;
    if (nt_tree_publish(test.source, (NtCellSize){8, 4}) != NT_RESULT_OK) return 1;
    if (nt_tree_create(NULL, &tree) != NT_RESULT_OK) return 1;
    if (nt_tree_mount(tree, (NtNodeId){0}, &stage_ops, &test, (NtMountOptions){.enabled = true}, &node) != NT_RESULT_OK) return 1;
    const NkAppOptions options = {.name = "kit flatten", .tree = tree, .matte = matte, .size = {12, 4}};
    const int status = nk_app_run(&options, &argc, argv);
    nt_tree_destroy(tree);
    nt_tree_destroy(test.source);
    return status;
}
