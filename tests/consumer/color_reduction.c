/* Colour reductions (<nocturne/color_reduction.h>): the two stock palettes
 * are the xterm entries in their search order; the nearest colour wins and
 * the earliest wins a tie; the post-process leaves only palette colours in
 * a frame and its map can be replaced; a reduction node reduces its tree
 * while it is mounted, follows a set, and its removal clears the
 * post-process only when it is the one installed; and the scene's
 * color-reduction element draws the C frames, stops reducing when removed
 * or reset, reduces again after a restore, and refuses bad fields. */
#include <nocturne/color_reduction.h>
#include <nocturne/layout.h>
#include <nocturne/palette.h>
#include <nocturne/scene.h>
#include <nocturne/widgets.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(condition) do { if (!(condition)) { ++failures; fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)
#define OK(call) CHECK((call) == NT_RESULT_OK)

static const NtCellSize screen = {40, 6};
static const NtMountOptions plain = {.enabled = true, .focusable = false, .hit_testable = false};

static bool same(NtRgba a, NtRgba b) { return a.red == b.red && a.green == b.green && a.blue == b.blue && a.alpha == b.alpha; }

static void stock(void)
{
    CHECK(nt_color_reduction_count() == 2);
    NtColorReductionInfo info;
    size_t index;
    OK(nt_color_reduction_info(0, &info));
    CHECK(!strcmp(info.name, "ansi16") && info.colors == 16 && info.description[0]);
    OK(nt_color_reduction_info(1, &info));
    CHECK(!strcmp(info.name, "xterm256") && info.colors == 256);
    CHECK(nt_color_reduction_info(2, &info) == NT_RESULT_OUT_OF_RANGE);
    OK(nt_color_reduction_find("xterm256", &index));
    CHECK(index == 1);
    CHECK(nt_color_reduction_find("vga", &index) == NT_RESULT_INVALID_ARGUMENT);
    NtColorReduction r = {.count = 7};
    CHECK(nt_color_reduction("vga", &r) == NT_RESULT_INVALID_ARGUMENT && r.count == 7);

    OK(nt_color_reduction("ansi16", &r));
    CHECK(r.count == 16 && !r.map);
    for (uint32_t i = 0; i < 16; ++i) {
        NtRgba x;
        OK(nt_palette_xterm(i, &x));
        CHECK(same(r.colors[i], x));
    }
    OK(nt_color_reduction("xterm256", &r));
    CHECK(r.count == 256);
    for (uint32_t i = 0; i < 256; ++i) {
        NtRgba x;
        OK(nt_palette_xterm(i < 240 ? 16 + i : i - 240, &x));
        CHECK(same(r.colors[i], x));
    }
    /* The nearest colour; a tie takes the earliest, so 256 colours give
     * the cube's black (entry 16) before the VGA black. */
    NtRgba out;
    OK(nt_color_reduction("ansi16", &r));
    OK(nt_color_reduction_color(&r, &(NtFrameColor){.color = {200, 20, 30, 255}}, &out));
    CHECK(same(out, (NtRgba){0xaa, 0, 0, 255}));
    OK(nt_color_reduction_color(&r, &(NtFrameColor){.color = {250, 250, 90, 255}}, &out));
    CHECK(same(out, (NtRgba){0xff, 0xff, 0x55, 255}));
    const NtRgba two[] = {{0, 0, 0, 255}, {20, 0, 0, 255}};
    OK(nt_color_reduction_palette((NtPaletteView){.colors = two, .count = 2}, &r));
    OK(nt_color_reduction_color(&r, &(NtFrameColor){.color = {10, 0, 0, 255}}, &out));
    CHECK(same(out, two[0]));
    const NtRgba swapped[] = {{20, 0, 0, 255}, {0, 0, 0, 255}};
    OK(nt_color_reduction_palette((NtPaletteView){.colors = swapped, .count = 2}, &r));
    OK(nt_color_reduction_color(&r, &(NtFrameColor){.color = {10, 0, 0, 0}}, &out));
    CHECK(same(out, swapped[0]));
    /* Palettes are taken opaque; empty and oversized ones are refused. */
    const NtRgba clear[] = {{1, 2, 3, 0}};
    OK(nt_color_reduction_palette((NtPaletteView){.colors = clear, .count = 1}, &r));
    CHECK(r.count == 1 && same(r.colors[0], (NtRgba){1, 2, 3, 255}));
    CHECK(nt_color_reduction_palette((NtPaletteView){.colors = clear, .count = 0}, &r) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_color_reduction_palette((NtPaletteView){.colors = clear, .count = 257}, &r) == NT_RESULT_INVALID_ARGUMENT);
    r.count = 0;
    CHECK(nt_color_reduction_color(&r, &(NtFrameColor){0}, &out) == NT_RESULT_INVALID_ARGUMENT);
}

/* A screen of colours that are in no palette: a fill and a label. */
static NtResult screen_of(NtTree *tree, NtNodeId *box)
{
    NtNodeId root, label;
    const NtPanelOptions fill = {.fill = {0x12, 0x34, 0x56, 255}};
    const NtBoxLayout stack = {.kind = NT_BOX_LAYOUT_STACK, .fallback = {.columns = {40, 40, true}, .rows = {6, 6, true}}};
    const NtLabelOptions text = {.text = {"Reduced colours", 15},
        .style = {.width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO}, .wrap = NT_WRAP_NONE, .align = NT_TEXT_ALIGN_START,
                  .direction = NT_DIRECTION_LTR, .tab_stop = 4, .color = {.foreground = {0xe2, 0xd9, 0xc9, 255}}}};
    NtResult r = nt_panel_mount(tree, (NtNodeId){0}, plain, &fill, &root);
    if (!r) r = nt_box_layout_mount(tree, root, plain, &stack, box);
    if (!r) r = nt_label_mount(tree, *box, plain, &text, &label);
    return r;
}

/* Whether every colour of the frame is in the palette. */
static bool reduced(const NtFrame *frame, const NtColorReduction *r)
{
    if (!frame) return false;
    const NtCellSize size = nt_frame_size(frame);
    for (int32_t y = 0; y < (int32_t)size.rows; ++y)
        for (int32_t x = 0; x < (int32_t)size.columns; ++x) {
            NtCellView cell;
            if (nt_frame_cell(frame, (NtCellPoint){x, y}, &cell)) return false;
            bool fg = !cell.glyph.count, bg = false;
            for (size_t i = 0; i < r->count; ++i) {
                fg = fg || same(cell.style.foreground, r->colors[i]);
                bg = bg || same(cell.style.background, r->colors[i]);
            }
            if (!fg || !bg) return false;
        }
    return true;
}

static NtRgba at(const NtFrame *frame, int32_t x, int32_t y, bool foreground)
{
    NtCellView cell = {0};
    if (frame) nt_frame_cell(frame, (NtCellPoint){x, y}, &cell);
    return foreground ? cell.style.foreground : cell.style.background;
}

static NtResult grey(void *user, const NtFrameColor *color, NtRgba *out)
{
    (void)user;
    const uint8_t l = (uint8_t)((color->color.red + color->color.green + color->color.blue) / 3);
    *out = (NtRgba){l, l, l, 255};
    return NT_RESULT_OK;
}

static void post_process(void)
{
    NtTree *tree;
    NtNodeId box;
    OK(nt_tree_create(NULL, &tree));
    OK(screen_of(tree, &box));
    NtColorReduction ansi;
    OK(nt_color_reduction("ansi16", &ansi));
    OK(nt_tree_tick(tree, 0, NT_MOTION_FULL));
    OK(nt_tree_publish(tree, screen));
    CHECK(!reduced(nt_tree_frame(tree), &ansi));
    OK(nt_tree_set_post_process(tree, nt_color_reduction_frame, &ansi));
    OK(nt_tree_publish(tree, screen));
    CHECK(reduced(nt_tree_frame(tree), &ansi));
    CHECK(same(at(nt_tree_frame(tree), 20, 4, false), (NtRgba){0x55, 0x55, 0x55, 255}));   /* #123456's nearest */
    /* The map replaces the formula. */
    ansi.map = grey;
    OK(nt_tree_publish(tree, screen));
    CHECK(same(at(nt_tree_frame(tree), 20, 4, false), (NtRgba){0x34, 0x34, 0x34, 255}));
    nt_tree_destroy(tree);
}

static void node(void)
{
    NtTree *tree;
    NtNodeId box, a, b;
    OK(nt_tree_create(NULL, &tree));
    OK(screen_of(tree, &box));
    NtColorReduction ansi, xterm, bad = {.count = 0};
    OK(nt_color_reduction("ansi16", &ansi));
    OK(nt_color_reduction("xterm256", &xterm));
    CHECK(nt_color_reduction_mount(tree, box, plain, &bad, &a) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_color_reduction_mount(tree, box, plain, NULL, &a) == NT_RESULT_INVALID_ARGUMENT);
    OK(nt_color_reduction_mount(tree, box, plain, &ansi, &a));
    ansi.colors[0] = (NtRgba){1, 1, 1, 255};      /* The node keeps its own copy. */
    OK(nt_tree_tick(tree, 0, NT_MOTION_FULL));
    OK(nt_tree_publish(tree, screen));
    OK(nt_color_reduction("ansi16", &ansi));
    CHECK(reduced(nt_tree_frame(tree), &ansi));
    /* It takes no cells: the label still reads, in reduced colours. */
    NtCellView cell;
    CHECK(!nt_frame_cell(nt_tree_frame(tree), (NtCellPoint){0, 0}, &cell) && cell.glyph.count == 1 && cell.glyph.data[0] == 'R');
    OK(nt_color_reduction_set(tree, a, &xterm));
    OK(nt_tree_publish(tree, screen));
    CHECK(reduced(nt_tree_frame(tree), &xterm) && !reduced(nt_tree_frame(tree), &ansi));
    CHECK(nt_color_reduction_set(tree, a, &bad) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_color_reduction_set(tree, box, &ansi) != NT_RESULT_OK);   /* Not a reduction node. */
    /* Removing the node clears the reduction. */
    OK(nt_tree_remove(tree, a));
    OK(nt_tree_publish(tree, screen));
    CHECK(!reduced(nt_tree_frame(tree), &xterm) && same(at(nt_tree_frame(tree), 20, 4, false), (NtRgba){0x12, 0x34, 0x56, 255}));
    /* Two nodes: the later reduces; removing the earlier keeps it, removing
     * the later clears it. */
    OK(nt_color_reduction_mount(tree, box, plain, &ansi, &a));
    OK(nt_color_reduction_mount(tree, box, plain, &xterm, &b));
    OK(nt_tree_publish(tree, screen));
    CHECK(reduced(nt_tree_frame(tree), &xterm) && !reduced(nt_tree_frame(tree), &ansi));
    OK(nt_tree_remove(tree, a));
    OK(nt_tree_publish(tree, screen));
    CHECK(reduced(nt_tree_frame(tree), &xterm) && !reduced(nt_tree_frame(tree), &ansi));
    OK(nt_tree_remove(tree, b));
    OK(nt_tree_publish(tree, screen));
    CHECK(!reduced(nt_tree_frame(tree), &xterm));
    /* Another post-process replaces the node's until the node is set again;
     * the node's removal then leaves the other alone. */
    OK(nt_color_reduction_mount(tree, box, plain, &ansi, &a));
    NtColorReduction greyed = ansi;
    greyed.map = grey;
    OK(nt_tree_set_post_process(tree, nt_color_reduction_frame, &greyed));
    OK(nt_tree_remove(tree, a));
    OK(nt_tree_publish(tree, screen));
    CHECK(same(at(nt_tree_frame(tree), 20, 4, false), (NtRgba){0x34, 0x34, 0x34, 255}));
    nt_tree_destroy(tree);
    /* A node can be destroyed with its tree. */
    OK(nt_tree_create(NULL, &tree));
    OK(screen_of(tree, &box));
    OK(nt_color_reduction_mount(tree, box, plain, &ansi, &a));
    nt_tree_destroy(tree);
}

/* ---- the scene element ---- */

static NtResult command(NtScene *scene, const char *json) { return nt_scene_command(scene, (NtByteView){json, strlen(json)}); }

#define SCREEN "{\"op\":\"panel\",\"id\":\"screen\",\"fill\":\"#123456\"}," \
               "{\"op\":\"box\",\"id\":\"stack\",\"parent\":\"screen\",\"kind\":\"stack\"," \
               "\"item\":{\"columns\":{\"min\":40,\"max\":40,\"bounded\":true},\"rows\":{\"min\":6,\"max\":6,\"bounded\":true}}}," \
               "{\"op\":\"label\",\"id\":\"text\",\"parent\":\"stack\",\"text\":\"Reduced colours\",\"foreground\":\"#e2d9c9\"}"

static const NtFrame *render(NtScene *scene)
{
    const NtFrame *frame;
    return nt_scene_render(scene, screen, &frame) ? NULL : frame;
}

static void scene_element(void)
{
    NtScene *scene;
    OK(nt_scene_create(NULL, NULL, &scene));
    OK(nt_scene_register_stock(scene));
    OK(command(scene, "[" SCREEN ",{\"op\":\"color-reduction\",\"id\":\"r\",\"parent\":\"stack\",\"reduction\":\"xterm256\"}]"));
    NtColorReduction ansi, xterm;
    OK(nt_color_reduction("ansi16", &ansi));
    OK(nt_color_reduction("xterm256", &xterm));
    /* The frame the C post-process gives. */
    NtTree *tree;
    NtNodeId box;
    OK(nt_tree_create(NULL, &tree));
    OK(screen_of(tree, &box));
    OK(nt_tree_set_post_process(tree, nt_color_reduction_frame, &xterm));
    OK(nt_tree_tick(tree, 0, NT_MOTION_FULL));
    OK(nt_tree_publish(tree, screen));
    const NtFrame *view = render(scene);
    size_t differ = 0;
    for (int32_t y = 0; view && y < 6; ++y)
        for (int32_t x = 0; x < 40; ++x)
            if (!same(at(view, x, y, true), at(nt_tree_frame(tree), x, y, true)) ||
                !same(at(view, x, y, false), at(nt_tree_frame(tree), x, y, false)))
                ++differ;
    CHECK(view && differ == 0);
    nt_tree_destroy(tree);
    CHECK(reduced(view, &xterm));
    /* Updated in place, to a palette of its own: fields merge, so the
     * stock name is reset to null; both at once are refused. */
    CHECK(command(scene, "{\"op\":\"color-reduction\",\"id\":\"r\",\"colors\":[\"#000000\",\"#ffffff\"]}") != NT_RESULT_OK);
    OK(command(scene, "{\"op\":\"color-reduction\",\"id\":\"r\",\"reduction\":null,\"colors\":[\"#000000\",\"#ffffff\"]}"));
    view = render(scene);
    CHECK(same(at(view, 20, 4, false), (NtRgba){0, 0, 0, 255}) && same(at(view, 0, 0, true), (NtRgba){255, 255, 255, 255}));
    OK(command(scene, "{\"op\":\"color-reduction\",\"id\":\"r\",\"colors\":null}"));   /* Neither is ansi16. */
    CHECK(reduced(render(scene), &ansi));
    /* A snapshot restores the reduction. */
    NtJsonWriter *writer;
    OK(nt_json_writer_create(NULL, 0, &writer));
    OK(nt_scene_snapshot(scene, writer));
    /* Removing the element stops the reduction. */
    OK(command(scene, "{\"op\":\"remove\",\"id\":\"r\"}"));
    view = render(scene);
    CHECK(!reduced(view, &ansi) && same(at(view, 20, 4, false), (NtRgba){0x12, 0x34, 0x56, 255}));
    OK(nt_scene_restore(scene, nt_json_writer_view(writer)));
    CHECK(reduced(render(scene), &ansi));
    OK(command(scene, "{\"op\":\"reset\"}"));
    OK(command(scene, "[" SCREEN "]"));
    view = render(scene);
    CHECK(!reduced(view, &ansi) && same(at(view, 20, 4, false), (NtRgba){0x12, 0x34, 0x56, 255}));
    static const char *const bad[] = {
        "{\"op\":\"color-reduction\",\"id\":\"x\",\"parent\":\"stack\",\"reduction\":\"vga\"}",
        "{\"op\":\"color-reduction\",\"id\":\"x\",\"parent\":\"stack\",\"reduction\":\"ansi16\",\"colors\":[\"#000000\"]}",
        "{\"op\":\"color-reduction\",\"id\":\"x\",\"parent\":\"stack\",\"colors\":[]}",
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i)
        if (command(scene, bad[i]) == NT_RESULT_OK) { ++failures; fprintf(stderr, "scene accepted %s\n", bad[i]); }
    CHECK(!reduced(render(scene), &ansi));
    nt_json_writer_destroy(writer);
    nt_scene_destroy(scene);
}

int main(void)
{
    stock();
    post_process();
    node();
    scene_element();
    if (failures) fprintf(stderr, "%d failures\n", failures);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
