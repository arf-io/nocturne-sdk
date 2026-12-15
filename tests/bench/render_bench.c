/* Run on the measurement host. Scene time is fixed; clock() measures the
 * process CPU cost of the same sequence of input changes on each run. */
#include "../../src/component_internal.h"
#include "counting_allocator.h"
#include <nocturne/controls.h>
#include <nocturne/scene.h>
#include <nocturne/widgets.h>
#ifdef NT_BENCH_SPATIAL
#include <nocturne/scene_spatial.h>
#endif
#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static const char dashboard[] =
    "[{\"op\":\"box\",\"id\":\"root\",\"kind\":\"column\",\"item\":{\"growColumns\":true}},"
    "{\"op\":\"progress\",\"id\":\"gauge\",\"parent\":\"root\",\"maximum\":100,\"hitTestable\":true,"
    "\"filled\":{\"foreground\":\"#55aacc\"},\"remaining\":{\"foreground\":\"#334455\"}},"
    "{\"op\":\"label\",\"id\":\"title\",\"parent\":\"root\",\"text\":\"Transfer\",\"foreground\":\"#eeeeee\"}]";

#ifdef NT_BENCH_SPATIAL
static const char sky[] =
    "[{\"op\":\"box\",\"id\":\"layers\",\"kind\":\"stack\",\"item\":{\"growColumns\":true,\"growRows\":true}},"
    "{\"op\":\"backdrop\",\"id\":\"sky\",\"parent\":\"layers\",\"frameUs\":16000,"
    "\"layers\":[{\"kind\":\"field\",\"field\":{\"sky\":\"haze\"}}],\"view\":{\"background\":\"#101820\"}},"
    "{\"op\":\"label\",\"id\":\"title\",\"parent\":\"layers\",\"text\":\"Forecast\",\"foreground\":\"#eeeeee\"}]";
#endif

/* The cells the last publish painted: the clip of each node it painted. */
static uint64_t cells_painted(const NtTree *tree, NtCellSize size)
{
    const NtTreeDamage *damage = nt_tree_damage_record(tree);
    uint64_t cells = 0;
    if (damage->reason == NT_DAMAGE_NONE) {
        for (size_t i = 0; i < damage->count; ++i)
            cells += (uint64_t)damage->rects[i].size.columns * damage->rects[i].size.rows;
        return cells;
    }
    for (size_t i = 0; i < tree->committed.count; ++i) {
        const NtCellRect clip = nt_render_clip(&tree->committed.placements[tree->committed.order[i].slot], size);
        cells += (uint64_t)clip.size.columns * clip.size.rows;
    }
    return cells;
}

static void print(const char *name, unsigned frames, const NtRenderCounters *before, const NtRenderCounters *after,
                  size_t allocations, uint64_t cells, clock_t ticks)
{
    printf("{\"screen\":\"%s\",\"frames\":%u,\"columns\":200,\"rows\":60,"
           "\"publishes\":%" PRIu64 ",\"nodes_painted\":%" PRIu64 ",\"allocations\":%zu,"
           "\"full_frame_copies\":%" PRIu64 ",\"cells_copied\":%" PRIu64 ",\"partial\":%" PRIu64
           ",\"cells_painted\":%" PRIu64 ",\"leaves_measured\":%" PRIu64 ",\"cpu_seconds\":%.9f}\n",
           name, frames, after->publishes - before->publishes, after->nodes_painted - before->nodes_painted, allocations,
           after->full_frame_copies - before->full_frame_copies, after->cells_copied - before->cells_copied,
           after->partial - before->partial, cells, after->leaves_measured - before->leaves_measured, (double)ticks / CLOCKS_PER_SEC);
}

/* A screen of stock components in one panel. One of them changes at each frame: the progress bar, the scroll bar, the
 * button a pointer presses and lets go, the selected row of the list, or the title's text. `large` is a table of a
 * thousand labels under a bar that moves. */
enum { PANEL, COLUMN, TITLE, BAR, SCROLL, BUTTONS, SAVE, LOAD, LIST, NOTE, PARTS = NOTE + 8 };
static const char *const changing[] = {"bar", "scroll", "button", "choice", "label", "large"};

static NtResult mount_controls(NtTree *tree, NtNodeId part[PARTS])
{
    const NtMountOptions still = {.enabled = true}, live = {.enabled = true, .focusable = true, .hit_testable = true};
    const NtRgba ink = {220, 225, 230, 255}, fill = {20, 28, 36, 255};
    const NtPanelOptions panel = {.fill = fill, .framed = true, .border = {.foreground = {90, 110, 130, 255}}};
    const NtBoxLayout column = {.kind = NT_BOX_LAYOUT_COLUMN, .fallback = {.grow_columns = true}};
    const NtBoxLayout row = {.kind = NT_BOX_LAYOUT_ROW, .gap = 2};
    const NtProgressOptions bar = {.maximum = 1000, .filled = {.foreground = {80, 170, 200, 255}},
                                   .remaining = {.foreground = {50, 65, 80, 255}}};
    const NtScrollBarOptions scroll = {.content = 500, .viewport = 50, .thumb = bar.filled, .track = bar.remaining};
    NtLabelOptions label = {.text = {"Transfer", 8}, .style = {.width = {NT_WIDTH_ONE, NT_WIDTH_TWO}, .tab_stop = 4,
                                                             .color = {.foreground = ink}}};
    const NtChoiceEntry entries[] = {{.label = {"First", 5}}, {.label = {"Second", 6}}, {.label = {"Third", 5}},
                                     {.label = {"Fourth", 6}}, {.label = {"Fifth", 5}}, {.label = {"Sixth", 5}}};
    const NtControlStyle style = nt_control_style_default();
    const NtChoiceOptions list = {.kind = NT_CHOICE_LIST, .entries = entries, .count = 6, .style = &style};
    NtResult result = nt_panel_mount(tree, (NtNodeId){0}, still, &panel, &part[PANEL]);
    if (!result) result = nt_box_layout_mount(tree, part[PANEL], still, &column, &part[COLUMN]);
    if (!result) result = nt_label_mount(tree, part[COLUMN], still, &label, &part[TITLE]);
    if (!result) result = nt_progress_mount(tree, part[COLUMN], still, bar, &part[BAR]);
    if (!result) result = nt_scrollbar_mount(tree, part[COLUMN], live, scroll, &part[SCROLL]);
    if (!result) result = nt_box_layout_mount(tree, part[COLUMN], still, &row, &part[BUTTONS]);
    if (!result) result = nt_button_mount(tree, part[BUTTONS], live, (NtByteView){"Save", 4}, &style, &part[SAVE]);
    if (!result) result = nt_button_mount(tree, part[BUTTONS], live, (NtByteView){"Load", 4}, &style, &part[LOAD]);
    if (!result) result = nt_choice_mount(tree, part[COLUMN], live, &list, &part[LIST]);
    label.text = (NtByteView){"A line of text that stays as it is", 34};
    for (size_t i = NOTE; !result && i < PARTS; ++i) result = nt_label_mount(tree, part[COLUMN], still, &label, &part[i]);
    return result;
}

static NtResult mount_large(NtTree *tree, NtNodeId part[PARTS])
{
    const NtMountOptions still = {.enabled = true};
    const NtBoxLayout column = {.kind = NT_BOX_LAYOUT_COLUMN, .fallback = {.grow_columns = true}};
    const NtBoxLayout row = {.kind = NT_BOX_LAYOUT_ROW, .gap = 2};
    const NtProgressOptions bar = {.maximum = 1000, .filled = {.foreground = {80, 170, 200, 255}},
                                   .remaining = {.foreground = {50, 65, 80, 255}}};
    NtLabelOptions label = {.style = {.width = {NT_WIDTH_ONE, NT_WIDTH_TWO}, .tab_stop = 4,
                                      .color = {.foreground = {220, 225, 230, 255}}}};
    NtResult result = nt_box_layout_mount(tree, (NtNodeId){0}, still, &column, &part[COLUMN]);
    if (!result) result = nt_progress_mount(tree, part[COLUMN], still, bar, &part[BAR]);
    for (unsigned y = 0; !result && y < 50; ++y) {
        NtNodeId line, cell;
        result = nt_box_layout_mount(tree, part[COLUMN], still, &row, &line);
        for (unsigned x = 0; !result && x < 20; ++x) {
            char text[16];
            label.text = (NtByteView){text, (size_t)snprintf(text, sizeof text, "%02u:%02u.%03u", y, x, (y * 37 + x * 11) % 1000)};
            result = nt_label_mount(tree, line, still, &label, &cell);
        }
    }
    return result;
}

static NtResult change_control(NtTree *tree, const NtNodeId part[PARTS], const char *name, unsigned frame)
{
    if (!strcmp(name, "bar") || !strcmp(name, "large")) {
        NtProgressOptions bar;
        const NtResult result = nt_progress_get(tree, part[BAR], &bar);
        bar.value = frame * 7 % (bar.maximum + 1);
        return result ? result : nt_progress_set(tree, part[BAR], bar);
    }
    if (!strcmp(name, "scroll")) {
        NtScrollBarOptions scroll;
        const NtResult result = nt_scrollbar_get(tree, part[SCROLL], &scroll);
        scroll.offset = frame * 7 % (scroll.content - scroll.viewport + 1);
        return result ? result : nt_scrollbar_set(tree, part[SCROLL], scroll);
    }
    if (!strcmp(name, "label")) {
        const NtLabelOptions label = {.text = frame % 2 ? (NtByteView){"Transfer", 8} : (NtByteView){"Transfer of one file", 20},
                                      .style = {.width = {NT_WIDTH_ONE, NT_WIDTH_TWO}, .tab_stop = 4,
                                                .color = {.foreground = {220, 225, 230, 255}}}};
        return nt_label_set(tree, part[TITLE], &label);
    }
    if (!strcmp(name, "choice")) return nt_choice_set(tree, part[LIST], frame % 6);
    NtNodeGeometry at;
    NtResult result = nt_tree_geometry(tree, part[SAVE], &at);
    const NtEvent event = {.kind = frame % 2 ? NT_EVENT_POINTER_DOWN : NT_EVENT_POINTER_UP, .at = frame,
                           .data.pointer = {.position = at.bounds.origin, .has_position = true, .button = NT_BUTTON_PRIMARY,
                                            .pressed = frame % 2 ? NT_BUTTON_PRIMARY : 0}};
    NtDispatchResult dispatched;
    if (!result) result = nt_tree_dispatch(tree, &event, (NtByteView){0}, NULL, &dispatched);
    nt_tree_pop_intent(tree);
    return result;
}

static NtResult sample_controls(const char *name, unsigned frames)
{
    CountingHeap heap = {0};
    const NtAllocator allocator = counting_allocator(&heap);
    const NtCellSize size = {200, 60};
    NtNodeId part[PARTS];
    NtTree *tree = NULL;
    NtRenderCounters before = {0};
    size_t allocations = 0;
    uint64_t cells = 0;
    clock_t start = 0;
    NtResult result = nt_tree_create(&allocator, &tree);
    if (!result) result = (strcmp(name, "large") ? mount_controls : mount_large)(tree, part);
    /* The warm frames of the other screens, and a press and a release, so that every buffer has its size. */
    for (unsigned i = 0; !result && i < frames + 4; ++i) {
        if (i == 4) {
            before = tree->render;
            allocations = heap.calls;
            cells = 0;
            start = clock();
        }
        if (i) result = change_control(tree, part, name, i);
        if (!result) result = nt_tree_publish(tree, size);
        if (!result) cells += cells_painted(tree, size);
    }
    if (!result) print(name, frames, &before, &tree->render, heap.calls - allocations, cells, clock() - start);
    else fprintf(stderr, "%s: result %d\n", name, (int)result);
    nt_tree_destroy(tree);
    return heap.live ? NT_RESULT_CALLBACK_FAILED : result;
}

static bool controls_screen(const char *name)
{
    for (size_t i = 0; i < sizeof changing / sizeof *changing; ++i) if (!strcmp(name, changing[i])) return true;
    return false;
}

static NtResult sample(const char *name, unsigned frames)
{
    const bool changing_gauge = strcmp(name, "dashboard") == 0;
    const char *document = dashboard;
    CountingHeap heap = {0};
    NtAllocator allocator = counting_allocator(&heap);
    NtScene *scene = NULL;
    NtResult result = nt_scene_create(&allocator, NULL, &scene);
    if (!result) result = nt_scene_register_stock(scene);
#ifdef NT_BENCH_SPATIAL
    if (!result && !strcmp(name, "sky")) {
        document = sky;
        result = nt_scene_register_spatial(scene);
    }
#endif
    if (!result) result = nt_scene_command(scene, (NtByteView){document, strlen(document)});
    NtTree *tree = scene ? nt_scene_tree(scene) : NULL;
    NtNodeId gauge = {0};
    NtProgressOptions bar = {0};
    const NtFrame *frame;
    const NtCellSize size = {200, 60};
    NtRenderCounters before = {0};
    clock_t start = 0;
    size_t allocations = 0;
    uint64_t cells = 0;
    /* Two warm frames populate both retained snapshots on changing screens. */
    for (unsigned i = 0; !result && i < frames + 2; ++i) {
        if (i == 2) {
            before = tree->render;
            allocations = heap.calls;
            cells = 0;
            start = clock();
            if (start == (clock_t)-1) { result = NT_RESULT_UNSUPPORTED_CAPABILITY; break; }
        }
        if (i && changing_gauge) {
            bar.value = i % (bar.maximum + 1);
            result = nt_progress_set(tree, gauge, bar);
        }
        if (!result) result = nt_scene_advance(scene, (NtTimeUs)i * 16000, NT_MOTION_FULL);
        const uint64_t published = tree ? tree->render.publishes : 0;
        if (!result) result = nt_scene_render(scene, size, &frame);
        if (!result && tree->render.publishes != published) cells += cells_painted(tree, size);
        if (!result && !i && changing_gauge) {
            result = nt_tree_hit(tree, (NtCellPoint){0, 0}, &gauge);
            if (!result) result = nt_progress_get(tree, gauge, &bar);
        }
    }
    if (!result) {
        const clock_t end = clock();
        if (end == (clock_t)-1 || end < start) result = NT_RESULT_UNSUPPORTED_CAPABILITY;
        else print(name, frames, &before, &tree->render, heap.calls - allocations, cells, end - start);
    }
    if (result && scene) fprintf(stderr, "%s: %s (result %d)\n", name, nt_scene_error(scene), (int)result);
    nt_scene_destroy(scene);
    return heap.live ? NT_RESULT_CALLBACK_FAILED : result;
}

int main(int argc, char **argv)
{
    unsigned frames = 1000;
    if (argc != 2 && argc != 3) goto usage;
    if (strcmp(argv[1], "quiet") && strcmp(argv[1], "dashboard") && !controls_screen(argv[1])
#ifdef NT_BENCH_SPATIAL
        && strcmp(argv[1], "sky")
#endif
    ) goto usage;
    if (argc == 3) {
        char *end;
        if (!argv[2][0] || strspn(argv[2], "0123456789") != strlen(argv[2])) goto usage;
        unsigned long n = strtoul(argv[2], &end, 10);
        if (*end || !n || n > 1000000) goto usage;
        frames = (unsigned)n;
    }
    return (controls_screen(argv[1]) ? sample_controls : sample)(argv[1], frames) != NT_RESULT_OK;
usage:
    fputs("usage: nocturne-bench quiet|dashboard|bar|scroll|button|choice|label|large"
#ifdef NT_BENCH_SPATIAL
          "|sky"
#endif
          " [frames: 1..1000000]\n", stderr);
    return 2;
}
