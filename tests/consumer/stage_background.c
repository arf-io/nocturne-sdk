/* The stock stage backgrounds (<nocturne/stage_background.h>): every name
 * resolves to a valid record of its pattern kind; every background moves;
 * the stock plasma draws a pinned frame; the grid, seed, stars, novas and
 * impulses change frames; out-of-range records are refused and impulses are
 * copied; both formulas can be replaced in the layers; and the backdrop's
 * `stage` field with `stageOptions` draws the same frames as the C calls,
 * refusing an unknown name, options without a stage, a stage with a window
 * background and options out of range. */
#include <nocturne/backdrop.h>
#include <nocturne/scene.h>
#include <nocturne/scene_spatial.h>
#include <nocturne/stage_background.h>
#include <nocturne/surface.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(condition) do { if (!(condition)) { ++failures; fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)
#define OK(call) CHECK((call) == NT_RESULT_OK)

static const NtCellSize screen = {80, 24};
static const NtMountOptions plain = {.enabled = true, .focusable = false, .hit_testable = false};

static uint32_t scalar_of(NtByteView g)
{
    const unsigned char *b = (const unsigned char *)g.data;
    if (!g.count) return 32;
    if (g.count == 1) return b[0];
    if (g.count == 2) return ((b[0] & 31u) << 6) | (b[1] & 63u);
    if (g.count == 3) return ((b[0] & 15u) << 12) | ((b[1] & 63u) << 6) | (b[2] & 63u);
    return ((b[0] & 7u) << 18) | ((b[1] & 63u) << 12) | ((b[2] & 63u) << 6) | (b[3] & 63u);
}

static uint32_t packed(NtRgba c) { return (uint32_t)c.red << 16 | (uint32_t)c.green << 8 | c.blue; }

/* FNV-1a over each cell's scalar, foreground and background as decimal
 * text "s f b\n", the order of an example's --dump. */
static uint64_t digest(const NtFrame *frame)
{
    uint64_t h = 1469598103934665603ull;
    const NtCellSize size = nt_frame_size(frame);
    for (int32_t y = 0; y < (int32_t)size.rows; ++y)
        for (int32_t x = 0; x < (int32_t)size.columns; ++x) {
            NtCellView cell;
            if (nt_frame_cell(frame, (NtCellPoint){x, y}, &cell)) return 0;
            char line[64];
            const int n = snprintf(line, sizeof line, "%u %u %u\n", scalar_of(cell.glyph), packed(cell.style.foreground),
                                   packed(cell.style.background));
            for (int i = 0; i < n; ++i) { h ^= (unsigned char)line[i]; h *= 1099511628211ull; }
        }
    return h;
}

static size_t differ(const NtFrame *a, const NtFrame *b)
{
    if (!a || !b) return SIZE_MAX;
    const NtCellSize size = nt_frame_size(a);
    size_t n = 0;
    for (int32_t y = 0; y < (int32_t)size.rows; ++y)
        for (int32_t x = 0; x < (int32_t)size.columns; ++x) {
            NtCellView p, q;
            if (nt_frame_cell(a, (NtCellPoint){x, y}, &p) || nt_frame_cell(b, (NtCellPoint){x, y}, &q) ||
                scalar_of(p.glyph) != scalar_of(q.glyph) || packed(p.style.foreground) != packed(q.style.foreground) ||
                packed(p.style.background) != packed(q.style.background))
                ++n;
        }
    return n;
}

/* A copy of the frame a tree publishes with the layers as its backdrop. */
static NtFrame *frame_of(const NtBackdropLayer *layers, size_t count, NtTimeUs time)
{
    NtTree *tree;
    NtNodeId node;
    NtFrame *out = NULL;
    if (nt_tree_create(NULL, &tree)) return NULL;
    const NtBackdropOptions o = {.layers = layers, .count = count, .view = {.background = {0x10, 0x13, 0x19, 255}}, .repaint_us = 1000};
    NtResult r = nt_backdrop_mount(tree, (NtNodeId){0}, plain, &o, &node);
    if (!r) r = nt_tree_tick(tree, time, NT_MOTION_FULL);
    if (!r) r = nt_tree_publish(tree, screen);
    if (!r) {
        NtSurfaceView root;
        const NtSurfaceLayer copy = {.source = nt_tree_frame(tree), .region = {{0, 0}, screen}, .opacity = 1};
        if (nt_frame_create(NULL, screen, &out) || nt_surface_root(out, &root) || nt_surface_compose(&root, &copy, 1)) {
            nt_frame_destroy(out);
            out = NULL;
        }
    }
    nt_tree_destroy(tree);
    return out;
}

static NtFrame *stage_frame(const NtStageBackground *b, NtTimeUs time)
{
    NtStage *stage;
    NtBackdropLayer layers[NT_STAGE_LAYERS];
    if (nt_stage_create(NULL, b, &stage)) return NULL;
    NtFrame *frame = nt_stage_layers(stage, layers) ? NULL : frame_of(layers, NT_STAGE_LAYERS, time);
    nt_stage_destroy(stage);
    return frame;
}

static size_t moved(const NtStageBackground *b, NtTimeUs t0, NtTimeUs t1)
{
    NtFrame *a = stage_frame(b, t0), *c = stage_frame(b, t1);
    const size_t n = differ(a, c);
    nt_frame_destroy(a);
    nt_frame_destroy(c);
    return n;
}

static size_t changed(const NtStageBackground *a, const NtStageBackground *b, NtTimeUs t)
{
    NtFrame *x = stage_frame(a, t), *y = stage_frame(b, t);
    const size_t n = differ(x, y);
    nt_frame_destroy(x);
    nt_frame_destroy(y);
    return n;
}

static void names(void)
{
    CHECK(nt_stage_background_count() == 12);
    static const char *const kinds[] = {"solid", "linear", "diagonal", "wave", "rotating-linear", "plasma", "concentric",
                                        "moire", "aurora", "interference", "chevrons", "diamond"};
    for (size_t i = 0; i < nt_stage_background_count(); ++i) {
        NtStageBackgroundInfo info;
        size_t index = 99;
        OK(nt_stage_background_info(i, &info));
        CHECK(!strcmp(info.name, kinds[i]) && info.description && info.description[0]);
        OK(nt_stage_background_find(info.name, &index));
        CHECK(index == i);
        NtStageBackground b;
        OK(nt_stage_background_stock(info.name, &b));
        CHECK(nt_stage_background_valid(&b) && b.pattern.kind == (NtPatternKind)i && b.grid == NT_STAGE_HALVES && b.stars);
        /* Every background moves: its pattern, or its stars over a solid. */
        CHECK(moved(&b, 0, 1300000) > 0);
    }
    NtStageBackgroundInfo info;
    size_t index;
    CHECK(nt_stage_background_info(12, &info) == NT_RESULT_OUT_OF_RANGE);
    CHECK(nt_stage_background_find("no-such", &index) == NT_RESULT_INVALID_ARGUMENT);
    NtStageBackground b = {.seed = 42};
    CHECK(nt_stage_background_stock("no-such", &b) == NT_RESULT_INVALID_ARGUMENT && b.seed == 42);
    NtStage *stage;
    CHECK(nt_stage_create(NULL, NULL, &stage) == NT_RESULT_OK && nt_stage_background(stage)->pattern.kind == NT_PATTERN_PLASMA);
    nt_stage_destroy(stage);
}

static void pinned(void)
{
    /* The stock plasma at 1.3 s on 80 x 24, as stage_sheet --size 80x24
     * --time 1300 kind=scene s.stars=1 dumps it. */
    NtStageBackground b;
    OK(nt_stage_background_stock("plasma", &b));
    NtFrame *frame = stage_frame(&b, 1300000);
    CHECK(frame && digest(frame) == UINT64_C(0xd0da89f8d5aa5646));
    nt_frame_destroy(frame);
    /* Motion off holds the clock: the same frame at every time. */
    b.pattern.motion = false;
    CHECK(moved(&b, 0, 4000000) == 0);
}

static void parameters(void)
{
    NtStageBackground stock, b;
    OK(nt_stage_background_stock("aurora", &stock));
    b = stock; b.grid = NT_STAGE_BRAILLE;
    CHECK(changed(&stock, &b, 900000) > 100);
    b = stock; b.grid = NT_STAGE_CELLS; b.ink = (NtRgba){255, 0, 0, 255};
    CHECK(changed(&stock, &b, 900000) > 100);
    b = stock; b.seed = 99;
    CHECK(changed(&stock, &b, 900000) > 0);
    b = stock; b.stars = false;
    CHECK(changed(&stock, &b, 900000) > 0);
    b = stock; b.star_density = 400; b.star_peak = 1000;
    CHECK(changed(&stock, &b, 900000) > 0);
    b = stock; b.nova_chance = 1000; b.nova_cycle_ms = 1200; b.nova_duration_ms = 900;
    CHECK(changed(&stock, &b, 400000) > 0);
    /* A ripple spreads: it changes cells while it lives and none after. */
    NtStageImpulse ripple = {.x = 40 * 256, .y = 12 * 256, .at_ms = 100, .strength = 1000, .kind = NT_STAGE_RIPPLE, .id = 5};
    b = stock; b.impulses = &ripple; b.impulse_count = 1; b.ripple_opacity = 1000;
    CHECK(changed(&stock, &b, 50000) == 0);
    CHECK(changed(&stock, &b, 900000) > 10);
    CHECK(changed(&stock, &b, 100000 + 3300000) == 0);
    /* The stage keeps its own copy of the impulses. */
    NtStage *stage;
    OK(nt_stage_create(NULL, &b, &stage));
    ripple.x = 0;
    CHECK(nt_stage_background(stage)->impulses[0].x == 40 * 256 && nt_stage_background(stage)->impulses != &ripple);
    nt_stage_destroy(stage);
}

static void refusals(void)
{
    NtStageBackground stock, b;
    OK(nt_stage_background_stock("plasma", &stock));
    NtStageImpulse e = {.kind = NT_STAGE_RIPPLE, .strength = 500};
#define REFUSED(change) do { b = stock; change; CHECK(!nt_stage_background_valid(&b)); \
        NtStage *s = NULL; CHECK(nt_stage_create(NULL, &b, &s) == NT_RESULT_INVALID_ARGUMENT && !s); } while (0)
    REFUSED(b.grid = (NtStageGrid)4);
    REFUSED(b.star_min_ms = 0);
    REFUSED(b.star_density = 1001);
    REFUSED(b.star_glyph_count = 0);
    REFUSED(b.star_glyph_count = 33);
    REFUSED(b.star_color_count = 0);
    REFUSED(b.nova_glyph_count = 17);
    REFUSED(b.nova_cycle_ms = 0);
    REFUSED(b.ripple_width = 0);
    REFUSED(b.ripple_rings = 17);
    REFUSED(b.pattern.scale = 0);
    REFUSED(b.impulse_count = 1);
    REFUSED(b.impulses = &e; b.impulse_count = 129);
    REFUSED(e.kind = (NtStageImpulseKind)2; b.impulses = &e; b.impulse_count = 1);
    REFUSED(e.kind = NT_STAGE_NOVA; e.strength = 1001; b.impulses = &e; b.impulse_count = 1);
#undef REFUSED
    CHECK(nt_stage_create(NULL, &stock, NULL) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_stage_layers(NULL, NULL) == NT_RESULT_INVALID_ARGUMENT);
}

/* Replaced formulas: the stars painted, then a mark of our own; and a
 * pattern field hook in place of the pattern. */
static NtResult marked(void *user, const NtBackdropView *view, NtCellLayer *cells)
{
    NtResult r = nt_stage_stars_paint(user, view, cells);
    NtLayerCell cell;
    if (!r) r = nt_cell_layer_get(cells, (NtCellPoint){3, 3}, &cell);
    cell.scalar = 'X';
    return r ? r : nt_cell_layer_set(cells, (NtCellPoint){3, 3}, cell);
}

static NtResult flat(void *user, const NtPatternMaterial *material, uint64_t time_us, int32_t x, int32_t y, NtRgba *out)
{
    (void)user; (void)material; (void)time_us; (void)x; (void)y;
    *out = (NtRgba){40, 80, 120, 255};
    return NT_RESULT_OK;
}

static void replaced(void)
{
    NtStageBackground b;
    OK(nt_stage_background_stock("wave", &b));
    NtStage *stage;
    NtBackdropLayer layers[NT_STAGE_LAYERS];
    OK(nt_stage_create(NULL, &b, &stage));
    OK(nt_stage_layers(stage, layers));
    CHECK(layers[0].kind == NT_BACKDROP_LAYER_FIELD && layers[0].field.scalar == nt_stage_field_scalar &&
          layers[1].kind == NT_BACKDROP_LAYER_PAINT && layers[1].paint.paint == nt_stage_stars_paint);
    NtFrame *before = frame_of(layers, NT_STAGE_LAYERS, 700000);
    layers[1].paint.paint = marked;
    NtFrame *after = frame_of(layers, NT_STAGE_LAYERS, 700000);
    CHECK(differ(before, after) == 1);
    NtCellView cell;
    CHECK(after && !nt_frame_cell(after, (NtCellPoint){3, 3}, &cell) && scalar_of(cell.glyph) == 'X');
    nt_frame_destroy(before);
    nt_frame_destroy(after);
    nt_stage_destroy(stage);
    /* The pattern's own hook replaces the field: with stars off, every cell
     * is that one color. */
    b.pattern.field = (NtPatternFieldHook){.color = flat};
    b.stars = false;
    NtFrame *field = stage_frame(&b, 700000);
    size_t other = 0;
    for (int32_t y = 0; field && y < 24; ++y)
        for (int32_t x = 0; x < 80; ++x)
            if (nt_frame_cell(field, (NtCellPoint){x, y}, &cell) || packed(cell.style.background) != 0x285078) ++other;
    CHECK(field && other == 0);
    nt_frame_destroy(field);
}

/* ---- the scene field ---- */

static NtResult command(NtScene *scene, const char *json) { return nt_scene_command(scene, (NtByteView){json, strlen(json)}); }

static NtScene *scene_of(const char *doc)
{
    NtScene *scene;
    if (nt_scene_create(NULL, NULL, &scene) || nt_scene_register_stock(scene) || nt_scene_register_spatial(scene)) return NULL;
    if (command(scene, doc)) {
        fprintf(stderr, "scene refused %s: %s\n", doc, nt_scene_error(scene));
        nt_scene_destroy(scene);
        return NULL;
    }
    return scene;
}

static size_t scene_differs(NtScene *scene, NtTimeUs time, const NtFrame *c)
{
    const NtFrame *view;
    if (!scene || !c || nt_scene_advance(scene, time, NT_MOTION_FULL) || nt_scene_render(scene, screen, &view)) return SIZE_MAX;
    return differ(view, c);
}

static void scene_fields(void)
{
    /* The stock name alone, and every kind of option, against the C record. */
    NtScene *scene = scene_of("{\"op\":\"backdrop\",\"id\":\"b\",\"stage\":\"moire\",\"view\":{\"background\":\"#101319\"},\"frameUs\":1000}");
    NtStageBackground b;
    OK(nt_stage_background_stock("moire", &b));
    for (NtTimeUs t = 0; t <= 2600000; t += 1300000) {
        NtFrame *c = stage_frame(&b, t);
        CHECK(scene_differs(scene, t, c) == 0);
        nt_frame_destroy(c);
    }
    nt_scene_destroy(scene);

    scene = scene_of("{\"op\":\"backdrop\",\"id\":\"b\",\"stage\":\"concentric\",\"view\":{\"background\":\"#101319\"},\"frameUs\":1000,"
                     "\"stageOptions\":{\"pattern\":{\"periodMs\":2500,\"palette\":[\"#6939c7\",\"#ec509d\",\"#ff9966\"],\"base\":\"#10121b\","
                     "\"focus\":\"radial\",\"origin\":[3,-2],\"reverse\":true},\"grid\":\"braille\",\"seed\":11,\"starDensity\":200,"
                     "\"starGlyphs\":[42,43,10022],\"starColors\":[\"#ffffff\",\"#808080\"],\"novaChance\":900,\"novaCycleMs\":1200,"
                     "\"novaDurationMs\":900,\"novaGlyphs\":[46,111,79],\"rippleRings\":4,\"rippleWidth\":600,\"rippleSpeed\":5000,"
                     "\"impulses\":[{\"x\":20,\"y\":10,\"atMs\":0,\"strength\":1000,\"kind\":\"ripple\",\"id\":5},"
                     "{\"x\":60.5,\"y\":15,\"atMs\":100,\"strength\":500,\"kind\":\"nova\",\"id\":9}]}}");
    OK(nt_stage_background_stock("concentric", &b));
    b.pattern.period_ms = 2500;
    b.pattern.palette_count = 3;
    b.pattern.palette[0] = (NtRgba){0x69, 0x39, 0xc7, 255};
    b.pattern.palette[1] = (NtRgba){0xec, 0x50, 0x9d, 255};
    b.pattern.palette[2] = (NtRgba){0xff, 0x99, 0x66, 255};
    b.pattern.base = (NtRgba){0x10, 0x12, 0x1b, 255};
    b.pattern.focus = NT_PATTERN_FOCUS_RADIAL;
    b.pattern.origin_x = 3;
    b.pattern.origin_y = -2;
    b.pattern.reverse = true;
    b.grid = NT_STAGE_BRAILLE;
    b.seed = 11;
    b.star_density = 200;
    b.star_glyph_count = 3; b.star_glyphs[0] = 42; b.star_glyphs[1] = 43; b.star_glyphs[2] = 10022;
    b.star_color_count = 2; b.star_colors[0] = (NtRgba){255, 255, 255, 255}; b.star_colors[1] = (NtRgba){128, 128, 128, 255};
    b.nova_chance = 900; b.nova_cycle_ms = 1200; b.nova_duration_ms = 900;
    b.nova_glyph_count = 3; b.nova_glyphs[0] = 46; b.nova_glyphs[1] = 111; b.nova_glyphs[2] = 79;
    b.ripple_rings = 4; b.ripple_width = 600; b.ripple_speed = 5000;
    const NtStageImpulse impulses[] = {{.x = 5120, .y = 2560, .at_ms = 0, .strength = 1000, .kind = NT_STAGE_RIPPLE, .id = 5},
                                       {.x = 15488, .y = 3840, .at_ms = 100, .strength = 500, .kind = NT_STAGE_NOVA, .id = 9}};
    b.impulses = impulses;
    b.impulse_count = 2;
    for (NtTimeUs t = 0; t <= 1500000; t += 300000) {
        NtFrame *c = stage_frame(&b, t);
        CHECK(scene_differs(scene, t, c) == 0);
        nt_frame_destroy(c);
    }
    /* The document's own layers draw after the stage's two, on cells: a
     * glyph starfield is taken, a sampled field is refused. */
    OK(command(scene, "{\"op\":\"backdrop\",\"id\":\"b\",\"stage\":\"concentric\",\"view\":{\"background\":\"#101319\"},\"frameUs\":1000,"
                      "\"layers\":[{\"kind\":\"stars\",\"stars\":{\"sky\":\"source\"}}]}"));
    const NtFrame *covered;
    CHECK(nt_scene_render(scene, screen, &covered) == NT_RESULT_OK);
    CHECK(command(scene, "{\"op\":\"backdrop\",\"id\":\"b\",\"stage\":\"concentric\",\"layers\":[{\"kind\":\"field\","
                         "\"field\":{\"sky\":\"solid\"}}]}") != NT_RESULT_OK);
    CHECK(strstr(nt_scene_error(scene), "Layers over a stage draw on cells") != NULL);
    static const char *const bad[] = {
        "{\"op\":\"backdrop\",\"id\":\"x\",\"stage\":\"no-such\"}",
        "{\"op\":\"backdrop\",\"id\":\"x\",\"stageOptions\":{\"seed\":3}}",
        "{\"op\":\"backdrop\",\"id\":\"x\",\"stage\":\"plasma\",\"windowBackground\":\"plasma\"}",
        "{\"op\":\"backdrop\",\"id\":\"x\",\"stage\":\"plasma\",\"stageOptions\":{\"starMinMs\":0}}",
        "{\"op\":\"backdrop\",\"id\":\"x\",\"stage\":\"plasma\",\"stageOptions\":{\"pattern\":{\"periodMs\":0}}}",
        "{\"op\":\"backdrop\",\"id\":\"x\",\"stage\":\"plasma\",\"stageOptions\":{\"starGlyphs\":[]}}",
        "{\"op\":\"backdrop\",\"id\":\"x\",\"stage\":\"plasma\",\"stageOptions\":{\"grid\":\"dots\"}}",
        "{\"op\":\"backdrop\",\"id\":\"x\",\"stage\":\"plasma\",\"stageOptions\":{\"impulses\":[{\"x\":1e12,\"y\":0}]}}",
        "{\"op\":\"backdrop\",\"id\":\"x\",\"stage\":\"plasma\",\"stageOptions\":{\"impulses\":[{\"strength\":1001}]}}",
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i)
        if (command(scene, bad[i]) == NT_RESULT_OK) { ++failures; fprintf(stderr, "scene accepted %s\n", bad[i]); }

    /* The help lists every name, in the SDK's order. */
    NtJsonWriter *writer;
    OK(nt_json_writer_create(NULL, 0, &writer));
    OK(nt_scene_help(scene, writer));
    const NtByteView help = nt_json_writer_view(writer);
    char *text = malloc(help.count + 1);
    memcpy(text, help.data, help.count);
    text[help.count] = 0;
    const char *choices = strstr(text, "\"name\":\"stage\"");
    if (choices) choices = strstr(choices, "\"solid\",\"linear\",\"diagonal\"");
    CHECK(choices != NULL);
    for (size_t i = 0; choices && i < nt_stage_background_count(); ++i) {
        NtStageBackgroundInfo info;
        OK(nt_stage_background_info(i, &info));
        const size_t n = strlen(info.name);
        CHECK(choices[0] == '"' && !strncmp(choices + 1, info.name, n) && choices[n + 1] == '"');
        choices += n + 2 + (choices[n + 2] == ',');
    }
    CHECK(strstr(text, "nt_stage_layers") != NULL);
    free(text);
    nt_json_writer_destroy(writer);
    nt_scene_destroy(scene);
}

int main(void)
{
    names();
    pinned();
    parameters();
    refusals();
    replaced();
    scene_fields();
    if (failures) fprintf(stderr, "%d failures\n", failures);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
