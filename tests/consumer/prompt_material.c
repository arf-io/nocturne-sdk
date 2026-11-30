/* A prompt as a material, with no callback: a paint for the field behind
 * it, for the selection and for the ink of each character, and stock
 * twinkling cells beneath the text. In C and from a scene document. */
#include <nocturne/editor.h>
#include <nocturne/prompt.h>
#include <nocturne/scene.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "prompt material consumer line %d: %s\n", __LINE__, #condition); \
    exit(EXIT_FAILURE); \
} } while (0)
#define OK(call) CHECK((call) == NT_RESULT_OK)

enum { W = 24, H = 3 };
static const NtCellSize SIZE = {W, H};
static const NtMountOptions display = {.enabled = true, .focusable = false, .hit_testable = false};

static bool same(NtRgba a, NtRgba b) { return a.red == b.red && a.green == b.green && a.blue == b.blue; }

static NtCellView cell(NtTree *tree, int32_t x, int32_t y)
{
    NtCellView c;
    OK(nt_frame_cell(nt_tree_frame(tree), (NtCellPoint){x, y}, &c));
    return c;
}

/* A hue that turns 40 degrees per index, and a lightness that falls per index. */
static NtPaint hue(void)
{
    NtPaint p = {.kind = NT_PAINT_CHANNELS, .opacity = 1};
    p.content.channels = (NtPaintChannels){.space = NT_COLOR_OKLCH, .per_index = true, .hue_step = 40,
        .channel = {nt_paint_track_constant(.78), nt_paint_track_constant(.13), nt_paint_track_constant(30), nt_paint_track_constant(0)}};
    return p;
}
static NtPaint bands(void)
{
    NtPaint p = {.kind = NT_PAINT_CHANNELS, .opacity = 1};
    p.content.channels = (NtPaintChannels){.space = NT_COLOR_OKLCH, .per_index = true,
        .channel = {{.initial = .5, .step = -.15, .minimum = 0, .maximum = 1}, nt_paint_track_constant(.08), nt_paint_track_constant(260), nt_paint_track_constant(0)}};
    return p;
}

static void in_c(void)
{
    NtEditor *editor;
    NtTree *tree;
    NtNodeId prompt;
    OK(nt_editor_create(NULL, (NtByteView){"night\nsky", 9}, NULL, &editor));
    OK(nt_editor_set_selection(editor, (NtEditorSelection){.anchor = {.offset = 1}, .active = {.offset = 3}}));
    OK(nt_tree_create(NULL, &tree));
    const NtPaint ink = hue(), field = bands();
    NtPaint chosen = {.kind = NT_PAINT_SOLID, .opacity = 1, .content.solid = {.space = NT_COLOR_SRGB, .channel = {1, .8, .2, 0}, .alpha = 1}};
    static const uint32_t kinds[] = {'*'};
    const NtCellStars stars = {.seed = 4, .density = .5, .glyphs = kinds, .glyph_count = 1, .color = {255, 255, 255, 255},
                               .twinkle = {.shape = NT_TWINKLE_SINE, .period_us = 2000000, .period_range_us = 2000000, .floor = .2}};
    NtPromptOptions options = nt_prompt_options_default();
    options.editor = editor;
    options.flow = NT_PROMPT_GROW;
    options.min_rows = options.max_rows = 3;
    options.text.color = (NtRgba){200, 200, 200, 255};
    options.fill_paint = &field;
    options.fill_index_rows = true;
    options.ink_paint = &ink;
    options.ink_index_step = 1;
    options.selection_paint = &chosen;
    options.stars = &stars;
    OK(nt_prompt_mount(tree, (NtNodeId){0}, display, &options, &prompt));
    OK(nt_tree_tick(tree, 0, NT_MOTION_FULL));
    OK(nt_tree_publish(tree, SIZE));
    /* No cadence was given: a prompt with a material repaints by itself. */
    CHECK(nt_tree_next_update(tree).scheduled && nt_tree_next_update(tree).at == 33333);

    /* The ink steps along the characters: every cluster has the next hue. */
    NtRgba expected, previous = {0};
    for (int x = 0; x < 5; ++x) {
        const NtCellView c = cell(tree, x, 0);
        CHECK(c.glyph.count == 1 && c.glyph.data[0] == "night"[x]);
        OK(nt_paint_sample_index_rgba(&ink, (NtPaintSample){.x = x, .y = 0, .motion = NT_MOTION_FULL}, x, (NtRgbaConversion){0}, &expected));
        if (x != 1 && x != 2) CHECK(same(c.style.foreground, expected));
        CHECK(!same(c.style.foreground, previous));
        previous = c.style.foreground;
    }
    CHECK(cell(tree, 0, 1).glyph.data[0] == 's');

    /* The field is banded by distance from the caret's row (the caret is on
     * row 0, at offset 3): rows further away are darker, and a row is one color. */
    const NtRgba row0 = cell(tree, 20, 0).style.background, row1 = cell(tree, 20, 1).style.background, row2 = cell(tree, 20, 2).style.background;
    CHECK(row0.blue > row1.blue && row1.blue > row2.blue);
    CHECK(same(cell(tree, 10, 2).style.background, row2) || cell(tree, 10, 2).glyph.count);

    /* The selection takes its paint: clusters 1 and 2 sit on a warm ground. */
    const NtRgba picked = cell(tree, 1, 0).style.background;
    CHECK(picked.red > 200 && picked.blue < 120 && same(cell(tree, 2, 0).style.background, picked) && !same(cell(tree, 3, 0).style.background, picked));

    /* Stars lie on the field beneath the text, and twinkle. */
    unsigned stars_now = 0, changed = 0;
    NtRgba before[W * H];
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
        const NtCellView c = cell(tree, x, y);
        before[y * W + x] = c.style.foreground;
        if (c.glyph.count == 1 && c.glyph.data[0] == '*') ++stars_now;
    }
    CHECK(stars_now > 10 && stars_now < 60);
    OK(nt_tree_tick(tree, 700000, NT_MOTION_FULL));
    CHECK(nt_tree_pending(tree) != NT_INVALIDATE_NONE);
    OK(nt_tree_publish(tree, SIZE));
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
        const NtCellView c = cell(tree, x, y);
        if (c.glyph.count == 1 && c.glyph.data[0] == '*' && !same(c.style.foreground, before[y * W + x])) ++changed;
    }
    CHECK(changed > stars_now / 3);
    CHECK(cell(tree, 0, 0).glyph.data[0] == 'n');            /* text stays above the stars */

    /* Invalid stars are refused at set. */
    const NtCellStars bad = {.density = 3};
    options.stars = &bad;
    CHECK(nt_prompt_set(tree, prompt, &options) == NT_RESULT_INVALID_ARGUMENT);
    nt_tree_destroy(tree);
    nt_editor_destroy(editor);
    puts("prompt material: field paint banded by row, ink stepping by character, selection paint and stars");
}

static void in_a_document(void)
{
    NtScene *scene;
    OK(nt_scene_create(NULL, NULL, &scene));
    OK(nt_scene_register_stock(scene));
    const char *doc =
        "[{\"op\":\"paint\",\"id\":\"hue\",\"kind\":\"channels\",\"channels\":{\"space\":\"oklch\",\"perIndex\":true,\"hueStep\":40,"
        "\"channels\":[{\"initial\":0.78,\"minimum\":0.78,\"maximum\":0.78},{\"initial\":0.13,\"minimum\":0.13,\"maximum\":0.13},"
        "{\"initial\":30,\"minimum\":30,\"maximum\":30},{}]}},"
        "{\"op\":\"paint\",\"id\":\"dusk\",\"kind\":\"solid\",\"solid\":{\"space\":\"srgb\",\"channels\":[0.1,0.1,0.3,0]}},"
        "{\"op\":\"prompt\",\"id\":\"p\",\"text\":\"abc\",\"fillPaint\":\"dusk\",\"inkPaint\":\"hue\",\"inkIndexStep\":1,"
        "\"stars\":{\"seed\":4,\"density\":0.5,\"glyphs\":\"*\",\"twinkle\":{\"shape\":\"sine\",\"periodUs\":2000000,\"floor\":0.2}}}]";
    if (nt_scene_command(scene, (NtByteView){doc, strlen(doc)}) != NT_RESULT_OK) {
        fprintf(stderr, "scene refused: %s\n", nt_scene_error(scene));
        exit(EXIT_FAILURE);
    }
    OK(nt_scene_advance(scene, 0, NT_MOTION_FULL));
    const NtFrame *frame;
    OK(nt_scene_render(scene, (NtCellSize){24, 2}, &frame));
    NtCellView a, b, c, far;
    OK(nt_frame_cell(frame, (NtCellPoint){0, 0}, &a));
    OK(nt_frame_cell(frame, (NtCellPoint){1, 0}, &b));
    OK(nt_frame_cell(frame, (NtCellPoint){2, 0}, &c));
    OK(nt_frame_cell(frame, (NtCellPoint){23, 0}, &far));
    CHECK(a.glyph.data[0] == 'a' && b.glyph.data[0] == 'b' && c.glyph.data[0] == 'c');
    CHECK(!same(a.style.foreground, b.style.foreground) && !same(b.style.foreground, c.style.foreground));
    CHECK(far.style.background.blue > far.style.background.red && far.style.background.blue >= 70);
    unsigned stars = 0;
    for (int x = 3; x < 24; ++x) {
        NtCellView s;
        OK(nt_frame_cell(frame, (NtCellPoint){x, 0}, &s));
        stars += s.glyph.count == 1 && s.glyph.data[0] == '*';
    }
    CHECK(stars > 3);
    nt_scene_destroy(scene);
    puts("prompt material: the same from a scene document");
}

int main(void)
{
    in_c();
    in_a_document();
    return 0;
}
