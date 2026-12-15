/* An application of two nodes side by side that both change every frame, for
 * kit_whole. Never installed.
 *
 * It names both in its invalidations, as it should. With --stale it names the
 * first only, which is the mistake kit_whole looks for in the real programs:
 * the second then keeps the letter of an earlier frame. */
#include "nk.h"

#include <string.h>

typedef struct Letter { NtNodeId node; char shown[2]; } Letter;
typedef struct App { NtTree *tree; Letter letters[2]; bool stale; } App;

static NtResult fit(const void *state, NtMeasureContext *context, NtConstraints constraints, NtCellSize *preferred)
{
    (void)state; (void)context;
    *preferred = (NtCellSize){constraints.columns.max, constraints.rows.max};
    return NT_RESULT_OK;
}

static NtResult letter_layout(const void *state, NtLayoutContext *context, NtCellSize assigned)
{
    (void)state; (void)context; (void)assigned;
    return NT_RESULT_OK;
}

static NtResult letter_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    const Letter *letter = state;
    const NkInk ink = nk_ink(paint, assigned);
    nk_text(&ink, 0, 0, letter->shown, (NtRgba){255, 255, 255, 255});
    return NT_RESULT_OK;
}

static NtResult pair_measure(const void *state, NtMeasureContext *context, NtConstraints constraints, NtCellSize *preferred)
{
    const App *app = state;
    for (int i = 0; i < 2; ++i) {
        NtCellSize ignored;
        const NtResult result = nt_measure_child(context, app->letters[i].node, constraints, &ignored);
        if (result != NT_RESULT_OK) return result;
    }
    return fit(state, context, constraints, preferred);
}

static NtResult pair_layout(const void *state, NtLayoutContext *context, NtCellSize assigned)
{
    const App *app = state;
    (void)assigned;
    for (int i = 0; i < 2; ++i) {
        const NtResult result = nt_layout_place(context, app->letters[i].node, (NtCellRect){{2 * i, 0}, {1, 1}}, 0, NULL);
        if (result != NT_RESULT_OK) return result;
    }
    return NT_RESULT_OK;
}

static NtResult pair_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    (void)state; (void)paint; (void)assigned;
    return NT_RESULT_OK;
}

static const NtComponentOps letter_ops = {.measure = fit, .layout = letter_layout, .paint = letter_paint};
static const NtComponentOps pair_ops = {.measure = pair_measure, .layout = pair_layout, .paint = pair_paint};

static void frame(void *user, NtTimeUs now, NtCellSize size)
{
    App *app = user;
    (void)now; (void)size;
    for (int i = 0; i < 2; ++i) {
        char *shown = app->letters[i].shown;
        shown[0] = (char)(shown[0] == 'z' ? 'a' : shown[0] + 1);
        if (!i || !app->stale) (void)nt_tree_invalidate(app->tree, app->letters[i].node, NT_INVALIDATE_PAINT);
    }
}

int main(int argc, char **argv)
{
    App app = {.letters = {{.shown = "a"}, {.shown = "n"}}, .stale = argc > 1 && !strcmp(argv[1], "--stale")};
    if (app.stale) { argv[1] = argv[0]; ++argv; --argc; }
    NtNodeId pair;
    if (nt_tree_create(NULL, &app.tree) != NT_RESULT_OK) return 1;
    if (nt_tree_mount(app.tree, (NtNodeId){0}, &pair_ops, &app, (NtMountOptions){.enabled = true}, &pair) != NT_RESULT_OK) return 1;
    for (int i = 0; i < 2; ++i)
        if (nt_tree_mount(app.tree, pair, &letter_ops, &app.letters[i], (NtMountOptions){.enabled = true}, &app.letters[i].node) != NT_RESULT_OK) return 1;
    const NkAppOptions options = {.name = "kit whole", .tree = app.tree, .matte = {0, 0, 0, 255}, .size = {8, 4}, .frame = frame, .user = &app};
    const int status = nk_app_run(&options, &argc, argv);
    nt_tree_destroy(app.tree);
    return status;
}
