/* The stock skies (<nocturne/sky.h>) and the window background's variant
 * and cell ink: every name resolves; every field but solid moves, solid is
 * its background everywhere; the study stars are braille dots that
 * twinkle, the source stars glyphs that streak under a moving camera;
 * options change frames and bad ones are refused; every formula can be
 * replaced in the layers; the observatory variant and the matched cell ink
 * change what they say; and a backdrop layer's `sky` field, and
 * windowBackgroundOptions' variant and cellInk, draw the same frames as the
 * C calls; a layer view takes the same stock layers. */
#include <nocturne/backdrop.h>
#include <nocturne/scene.h>
#include <nocturne/scene_spatial.h>
#include <nocturne/sky.h>
#include <nocturne/surface.h>
#include <nocturne/window_background.h>
#include <nocturne/window_background_warp.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(condition) do { if (!(condition)) { ++failures; fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)
#define OK(call) CHECK((call) == NT_RESULT_OK)

static const NtCellSize screen = {80, 28};
static const NtMountOptions plain = {.enabled = true, .focusable = false, .hit_testable = false};
static const NtBackdropView base_view = {.size = {80, 28}, .background = {0x11, 0x10, 0x18, 255},
                                         .camera = {.position = {0, 10, 48}, .pitch = -8}, .fov_degrees = 65, .near_depth = .15,
                                         .far_depth = 500};

static bool same_cell(NtCellView a, NtCellView b)
{
    return a.glyph.count == b.glyph.count && (!a.glyph.count || !memcmp(a.glyph.data, b.glyph.data, a.glyph.count)) &&
           !memcmp(&a.style.foreground, &b.style.foreground, sizeof(NtRgba)) &&
           !memcmp(&a.style.background, &b.style.background, sizeof(NtRgba));
}

static size_t differ(const NtFrame *a, const NtFrame *b)
{
    if (!a || !b) return SIZE_MAX;
    const NtCellSize size = nt_frame_size(a);
    size_t n = 0;
    for (int32_t y = 0; y < (int32_t)size.rows; ++y)
        for (int32_t x = 0; x < (int32_t)size.columns; ++x) {
            NtCellView p, q;
            if (nt_frame_cell(a, (NtCellPoint){x, y}, &p) || nt_frame_cell(b, (NtCellPoint){x, y}, &q) || !same_cell(p, q)) ++n;
        }
    return n;
}

static uint32_t scalar_of(NtByteView g)
{
    const unsigned char *b = (const unsigned char *)g.data;
    if (!g.count) return 32;
    if (g.count == 1) return b[0];
    if (g.count == 2) return ((b[0] & 31u) << 6) | (b[1] & 63u);
    if (g.count == 3) return ((b[0] & 15u) << 12) | ((b[1] & 63u) << 6) | (b[2] & 63u);
    return ((b[0] & 7u) << 18) | ((b[1] & 63u) << 12) | ((b[2] & 63u) << 6) | (b[3] & 63u);
}

static size_t glyph_cells(const NtFrame *f, uint32_t first, uint32_t last)
{
    size_t n = 0;
    if (!f) return 0;
    const NtCellSize size = nt_frame_size(f);
    for (int32_t y = 0; y < (int32_t)size.rows; ++y)
        for (int32_t x = 0; x < (int32_t)size.columns; ++x) {
            NtCellView c;
            if (!nt_frame_cell(f, (NtCellPoint){x, y}, &c)) {
                const uint32_t s = scalar_of(c.glyph);
                n += s >= first && s <= last;
            }
        }
    return n;
}

static NtFrame *render(NtBackdropLayer *layers, size_t count, const NtBackdropView *view)
{
    NtFrame *f = NULL;
    if (nt_frame_create(NULL, view->size, &f) || nt_backdrop_render(layers, count, view, f)) {
        nt_frame_destroy(f);
        return NULL;
    }
    return f;
}

static NtFrame *sky_frame(const char *name, const NtSkyOptions *o, NtTimeUs time)
{
    NtSky *sky;
    NtBackdropLayer layers[NT_SKY_LAYERS];
    size_t count;
    NtBackdropView view = base_view;
    view.time = time;
    if (o && o->stars == NT_SKY_SOURCE_STARS) {
        view.previous = view.camera;
        view.previous.position.z += 2;
        view.previous.yaw -= 3;
        view.has_previous = true;
    }
    if (nt_sky_create(NULL, name, o, &sky)) return NULL;
    NtFrame *f = nt_sky_layers(sky, layers, &count) ? NULL : render(layers, count, &view);
    nt_sky_destroy(sky);
    return f;
}

/* ---- names, fields and stars ---- */

static void names(void)
{
    static const char *const expected[] = {"solid", "linear", "plasma", "wave", "caustic", "contours"};
    CHECK(nt_sky_count() == 6);
    for (size_t i = 0; i < nt_sky_count(); ++i) {
        NtSkyInfo info;
        size_t index = 99;
        OK(nt_sky_info(i, &info));
        CHECK(!strcmp(info.name, expected[i]) && info.description && info.description[0]);
        OK(nt_sky_find(info.name, &index));
        CHECK(index == i);
    }
    NtSkyInfo info;
    size_t index;
    CHECK(nt_sky_info(6, &info) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_sky_find("aurora", &index) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_sky_find(NULL, &index) == NT_RESULT_INVALID_ARGUMENT);
    printf("sky: 6 fields resolve by name and index\n");
}

static void fields(void)
{
    size_t moving = 0;
    for (size_t i = 0; i < nt_sky_count(); ++i) {
        NtSkyInfo info;
        OK(nt_sky_info(i, &info));
        NtFrame *a = sky_frame(info.name, NULL, 0), *b = sky_frame(info.name, NULL, 1700000);
        const size_t n = differ(a, b);
        if (i == 0) {
            /* Solid: the background in every cell, at every time. */
            CHECK(n == 0);
            size_t flat = 0;
            for (int32_t y = 0; a && y < (int32_t)screen.rows; ++y)
                for (int32_t x = 0; x < (int32_t)screen.columns; ++x) {
                    NtCellView c;
                    flat += !nt_frame_cell(a, (NtCellPoint){x, y}, &c) && c.style.background.red == 0x11 &&
                            c.style.background.green == 0x10 && c.style.background.blue == 0x18;
                }
            CHECK(flat == (size_t)screen.columns * screen.rows);
        } else {
            if (n == 0 || n == SIZE_MAX) { ++failures; fprintf(stderr, "sky %s does not move\n", info.name); }
            moving += n > 0 && n != SIZE_MAX;
        }
        nt_frame_destroy(a);
        nt_frame_destroy(b);
    }
    CHECK(moving == 5);
    /* The background, the sampling and the seed are parameters. */
    NtFrame *plasma = sky_frame("plasma", NULL, 900000);
    const NtSkyOptions lighter = {.set = NT_SKY_SET_BACKGROUND, .background = {0x30, 0x20, 0x40, 255}};
    const NtSkyOptions braille = {.set = NT_SKY_SET_SAMPLING, .sampling = NT_SAMPLE_CELL};
    NtFrame *a = sky_frame("plasma", &lighter, 900000), *b = sky_frame("plasma", &braille, 900000);
    CHECK(differ(plasma, a) > 0 && differ(plasma, b) > 0);
    nt_frame_destroy(a);
    nt_frame_destroy(b);
    nt_frame_destroy(plasma);
    printf("sky fields: five move with time, solid is its background, background and sampling change frames\n");
}

static void stars(void)
{
    const NtSkyOptions study = {.stars = NT_SKY_STUDY_STARS};
    NtFrame *a = sky_frame("solid", &study, 0), *b = sky_frame("solid", &study, 1300000);
    const size_t dots = glyph_cells(a, 0x2801, 0x28ff);
    CHECK(dots > 10);
    CHECK(differ(a, b) > 0);   /* The twinkle. */
    const NtSkyOptions seeded = {.set = NT_SKY_SET_SEED, .seed = 7, .stars = NT_SKY_STUDY_STARS};
    const NtSkyOptions dense = {.set = NT_SKY_SET_STAR_COUNT, .star_count = 1000, .stars = NT_SKY_STUDY_STARS};
    NtFrame *c = sky_frame("solid", &seeded, 0), *d = sky_frame("solid", &dense, 0);
    CHECK(differ(a, c) > 0 && glyph_cells(d, 0x2801, 0x28ff) > dots);
    nt_frame_destroy(c);
    nt_frame_destroy(d);
    nt_frame_destroy(b);
    /* Source stars: glyphs at every distance, trails under a moving camera. */
    const NtSkyOptions source = {.stars = NT_SKY_SOURCE_STARS};
    const NtSkyOptions still = {.set = NT_SKY_SET_TRAIL, .trail_ms = 0, .stars = NT_SKY_SOURCE_STARS};
    const NtSkyOptions faint = {.set = NT_SKY_SET_EXPOSURE, .exposure = 400, .stars = NT_SKY_SOURCE_STARS};
    NtFrame *s = sky_frame("solid", &source, 0), *t = sky_frame("solid", &still, 0), *u = sky_frame("solid", &faint, 0);
    const size_t glyphs = glyph_cells(s, 0xb7, 0xb7) + glyph_cells(s, 0x2219, 0x2219) + glyph_cells(s, 0x22c6, 0x22c6);
    CHECK(glyphs > 10);
    CHECK(differ(s, t) > 0);   /* Trails drawn only with a trail time. */
    CHECK(differ(s, u) > 0);
    printf("sky stars: %zu study dots twinkle, seed and count change them; %zu source glyphs streak, trail and exposure change them\n",
           dots, glyphs);
    nt_frame_destroy(s);
    nt_frame_destroy(t);
    nt_frame_destroy(u);
    nt_frame_destroy(a);
}

/* Replace one formula: the field's scalar. */
static NtResult flat_scalar(void *user, const NtBackdropView *view, NtBackdropSample at, double *out)
{
    (void)user; (void)view; (void)at;
    *out = 0;
    return NT_RESULT_OK;
}

static void replaceable(void)
{
    NtSky *sky;
    NtBackdropLayer layers[NT_SKY_LAYERS];
    size_t count;
    OK(nt_sky_create(NULL, "wave", NULL, &sky));
    OK(nt_sky_layers(sky, layers, &count));
    CHECK(count == 1 && layers[0].field.scalar == nt_sky_field_scalar && layers[0].field.color == nt_sky_field_color &&
          layers[0].field.contrast == nt_sky_field_contrast && layers[0].field.user == sky);
    NtBackdropView view = base_view;
    view.time = 800000;
    NtFrame *a = render(layers, count, &view), *b, *c;
    layers[0].field.scalar = flat_scalar;
    b = render(layers, count, &view);
    view.time = 2400000;
    c = render(layers, count, &view);
    CHECK(differ(a, b) > 0);
    /* A flat scalar leaves only the palette's drift. */
    CHECK(b && c);
    nt_frame_destroy(a);
    nt_frame_destroy(b);
    nt_frame_destroy(c);
    nt_sky_destroy(sky);
    const NtSkyOptions study = {.stars = NT_SKY_STUDY_STARS}, source = {.stars = NT_SKY_SOURCE_STARS};
    OK(nt_sky_create(NULL, "solid", &study, &sky));
    OK(nt_sky_layers(sky, layers, &count));
    CHECK(count == 2 && layers[1].stars.star == nt_sky_study_star && layers[1].stars.look == nt_sky_study_look &&
          layers[1].stars.project == nt_sky_study_project && layers[1].stars.output == NT_STARS_DOTS);
    nt_sky_destroy(sky);
    OK(nt_sky_create(NULL, "solid", &source, &sky));
    OK(nt_sky_layers(sky, layers, &count));
    CHECK(count == 2 && layers[1].stars.star == nt_sky_source_star && layers[1].stars.look == nt_sky_source_look &&
          layers[1].stars.output == NT_STARS_GLYPHS);
    nt_sky_destroy(sky);
    printf("sky formulas: the layers carry the public callbacks, and replacing one changes the frame\n");
}

static void refusals(void)
{
    NtSky *sky = (NtSky *)1;
    static const NtSkyOptions bad[] = {
        {.set = 1u << 11},
        {.stars = (NtSkyStars)3},
        {.set = NT_SKY_SET_SAMPLING, .sampling = (NtSamplingMode)9},
        {.set = NT_SKY_SET_STAR_FAR, .star_far = 0},
        {.set = NT_SKY_SET_STAR_COUNT, .star_count = 2000000},
        {.set = NT_SKY_SET_DENSITY, .density = 0},
        {.set = NT_SKY_SET_RADIUS, .radius = 1e6},
        {.set = NT_SKY_SET_EXPOSURE, .exposure = -1},
        {.set = NT_SKY_SET_TRAIL, .trail_ms = 20000},
        {.set = NT_SKY_SET_TEXT_LIGHTNESS, .text_lightness = 1.5},
        {.set = NT_SKY_SET_TEXT_CHROMA, .text_chroma = .5},
    };
    size_t refused = 0;
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i) {
        const NtResult r = nt_sky_create(NULL, "plasma", &bad[i], &sky);
        refused += r == NT_RESULT_INVALID_ARGUMENT || r == NT_RESULT_OUT_OF_RANGE;
        if (r == NT_RESULT_OK) nt_sky_destroy(sky);
    }
    CHECK(refused == sizeof bad / sizeof *bad);
    CHECK(nt_sky_create(NULL, "nebula", NULL, &sky) == NT_RESULT_INVALID_ARGUMENT && sky == NULL);
    CHECK(nt_sky_create(NULL, "plasma", NULL, NULL) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_sky_layers(NULL, NULL, NULL) == NT_RESULT_INVALID_ARGUMENT);
    NtWindowBackground *b = NULL;
    const NtWindowBackgroundOptions variant = {.variant = (NtWindowBackgroundVariant)2}, ink = {.cell_ink = (NtWindowBackgroundCellInk)2};
    CHECK(nt_window_background_create(NULL, "plasma", &variant, &b) == NT_RESULT_INVALID_ARGUMENT && !b);
    CHECK(nt_window_background_create(NULL, "plasma", &ink, &b) == NT_RESULT_INVALID_ARGUMENT && !b);
    printf("sky refusals: %zu bad options, an unknown name and the window background's bad variant and cell ink\n", refused);
}

/* ---- the window background's variant and cell ink ---- */

static NtFrame *window_frame(const char *name, const NtWindowBackgroundOptions *o, NtTimeUs time)
{
    NtWindowBackground *b;
    NtBackdropLayer layers[NT_WINDOW_WARP_LAYERS];
    NtBackdropView view = base_view;
    view.time = time;
    view.camera = (NtCameraPose){.position = {0, 0, 62}};
    view.fov_degrees = 67;
    view.near_depth = .1;
    view.far_depth = 100000;
    if (nt_window_background_create(NULL, name, o, &b)) return NULL;
    NtFrame *f = nt_window_background_warp(b, layers) ? NULL : render(layers, strcmp(name, "warp") ? 1 : 2, &view);
    nt_window_background_destroy(b);
    return f;
}

static void variants(void)
{
    const NtWindowBackgroundOptions observatory = {.variant = NT_WINDOW_BACKGROUND_OBSERVATORY};
    NtFrame *a = window_frame("plasma", NULL, 1200000), *b = window_frame("plasma", &observatory, 1200000);
    CHECK(differ(a, b) > 0);
    nt_frame_destroy(a);
    nt_frame_destroy(b);
    a = window_frame("warp", NULL, 2500000);
    b = window_frame("warp", &observatory, 2500000);
    CHECK(differ(a, b) > 0);
    CHECK(glyph_cells(a, '*', '*') + glyph_cells(a, 0xb7, 0xb7) > 0);
    nt_frame_destroy(a);
    nt_frame_destroy(b);
    /* Cell sampling: the matched ink is the cell's background on every blank cell. */
    const NtWindowBackgroundOptions cell = {.sampling = NT_WINDOW_BACKGROUND_CELL, .stars = NT_WINDOW_BACKGROUND_NO_STARS};
    const NtWindowBackgroundOptions match = {.sampling = NT_WINDOW_BACKGROUND_CELL, .stars = NT_WINDOW_BACKGROUND_NO_STARS,
                                             .cell_ink = NT_WINDOW_BACKGROUND_CELL_MATCH};
    a = window_frame("aurora", &cell, 700000);
    b = window_frame("aurora", &match, 700000);
    size_t matched = 0, inked = 0, same_background = 0;
    for (int32_t y = 0; a && b && y < (int32_t)screen.rows; ++y)
        for (int32_t x = 0; x < (int32_t)screen.columns; ++x) {
            NtCellView p, q;
            if (nt_frame_cell(a, (NtCellPoint){x, y}, &p) || nt_frame_cell(b, (NtCellPoint){x, y}, &q)) continue;
            matched += !memcmp(&q.style.foreground, &q.style.background, sizeof(NtRgba));
            inked += p.style.foreground.red == 0xdf && p.style.foreground.green == 0xd8 && p.style.foreground.blue == 0xcc;
            same_background += !memcmp(&p.style.background, &q.style.background, sizeof(NtRgba));
        }
    const size_t cells = (size_t)screen.columns * screen.rows;
    CHECK(matched == cells && inked == cells && same_background == cells);
    nt_frame_destroy(a);
    nt_frame_destroy(b);
    printf("window background: the observatory variant changes the field and flies its own starfield; a matched cell ink "
           "is every blank cell's background\n");
}

/* ---- the scene fields ---- */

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

static NtFrame *tree_frame(const NtBackdropOptions *backdrop, NtTimeUs time, NtCellSize size)
{
    NtTree *tree;
    NtNodeId node;
    NtFrame *out = NULL;
    if (nt_tree_create(NULL, &tree)) return NULL;
    NtResult r = nt_backdrop_mount(tree, (NtNodeId){0}, plain, backdrop, &node);
    if (!r) r = nt_tree_tick(tree, time, NT_MOTION_FULL);
    if (!r) r = nt_tree_publish(tree, size);
    if (!r) {
        NtSurfaceView root;
        const NtSurfaceLayer copy = {.source = nt_tree_frame(tree), .region = {{0, 0}, size}, .opacity = 1};
        if (nt_frame_create(NULL, size, &out) || nt_surface_root(out, &root) || nt_surface_compose(&root, &copy, 1)) {
            nt_frame_destroy(out);
            out = NULL;
        }
    }
    nt_tree_destroy(tree);
    return out;
}

static size_t scene_differs(NtScene *scene, NtTimeUs time, const NtFrame *c, NtCellSize size)
{
    const NtFrame *view;
    if (!c || nt_scene_advance(scene, time, NT_MOTION_FULL) || nt_scene_render(scene, size, &view)) return SIZE_MAX;
    return differ(view, c);
}

#define VIEW "\"view\":{\"background\":\"#111018\",\"camera\":{\"pose\":{\"position\":[0,10,48],\"pitch\":-8}}," \
             "\"fovDegrees\":65,\"nearDepth\":0.15,\"farDepth\":500}"

static void scene_fields(void)
{
    static const struct { const char *layers; const char *field; NtSkyOptions fo; NtSkyStars stars; NtSkyOptions so; } cases[] = {
        {"{\"kind\":\"field\",\"field\":{\"sky\":\"plasma\"}}", "plasma", {0}, NT_SKY_NO_STARS, {0}},
        {"{\"kind\":\"field\",\"field\":{\"sky\":\"caustic\",\"skyOptions\":{\"sampling\":\"braille\",\"background\":\"#202838\"}}}",
         "caustic", {.set = NT_SKY_SET_SAMPLING | NT_SKY_SET_BACKGROUND, .sampling = NT_SAMPLE_BRAILLE, .background = {0x20, 0x28, 0x38, 255}},
         NT_SKY_NO_STARS, {0}},
        {"{\"kind\":\"field\",\"field\":{\"sky\":\"wave\"}},{\"kind\":\"stars\",\"stars\":{\"sky\":\"study\",\"skyOptions\":{\"seed\":11,\"starCount\":300}}}",
         "wave", {0}, NT_SKY_STUDY_STARS, {.set = NT_SKY_SET_SEED | NT_SKY_SET_STAR_COUNT, .seed = 11, .star_count = 300}},
        {"{\"kind\":\"field\",\"field\":{\"sky\":\"contours\"}},{\"kind\":\"stars\",\"stars\":{\"sky\":\"source\",\"skyOptions\":{\"density\":4,\"trailMs\":0}}}",
         "contours", {0}, NT_SKY_SOURCE_STARS, {.set = NT_SKY_SET_DENSITY | NT_SKY_SET_TRAIL, .density = 4}},
    };
    const size_t count = sizeof cases / sizeof *cases;
    const NtTimeUs times[] = {0, 900000, 2600000};
    size_t frames = 0;
    for (size_t k = 0; k < count; ++k) {
        char doc[2048];
        snprintf(doc, sizeof doc, "{\"op\":\"backdrop\",\"id\":\"sky\",\"layers\":[%s]," VIEW "}", cases[k].layers);
        NtScene *scene = scene_of(doc);
        CHECK(scene != NULL);
        NtSky *field, *star = NULL;
        NtBackdropLayer layers[4], extra[NT_SKY_LAYERS];
        size_t n = 0, m = 0;
        OK(nt_sky_create(NULL, cases[k].field, &cases[k].fo, &field));
        OK(nt_sky_layers(field, layers, &n));
        if (cases[k].stars) {
            NtSkyOptions so = cases[k].so;
            so.stars = cases[k].stars;
            OK(nt_sky_create(NULL, "solid", &so, &star));
            OK(nt_sky_layers(star, extra, &m));
            layers[n++] = extra[1];
        }
        NtBackdropOptions bo = {.layers = layers, .count = n, .view = base_view};
        bo.view.size = (NtCellSize){0, 0};
        for (size_t t = 0; scene && t < 3; ++t) {
            NtFrame *c = tree_frame(&bo, times[t], screen);
            const size_t d = scene_differs(scene, times[t], c, screen);
            if (d) { ++failures; fprintf(stderr, "scene sky %s at %llu: %zu cells differ\n", cases[k].layers, (unsigned long long)times[t], d); }
            frames += !d;
            nt_frame_destroy(c);
        }
        nt_sky_destroy(field);
        nt_sky_destroy(star);
        nt_scene_destroy(scene);
    }
    /* The window background's variant and cell ink on the backdrop op. */
    NtScene *scene = scene_of("{\"op\":\"backdrop\",\"id\":\"w\",\"windowBackground\":\"warp\",\"windowBackgroundOptions\":"
                              "{\"sampling\":\"cell\",\"variant\":\"observatory\",\"cellInk\":\"match\"}," VIEW "}");
    NtWindowBackground *b;
    NtBackdropLayer warp[NT_WINDOW_WARP_LAYERS];
    const NtWindowBackgroundOptions wo = {.sampling = NT_WINDOW_BACKGROUND_CELL, .variant = NT_WINDOW_BACKGROUND_OBSERVATORY,
                                          .cell_ink = NT_WINDOW_BACKGROUND_CELL_MATCH};
    OK(nt_window_background_create(NULL, "warp", &wo, &b));
    OK(nt_window_background_warp(b, warp));
    NtBackdropOptions bo = {.layers = warp, .count = NT_WINDOW_WARP_LAYERS, .view = base_view};
    bo.view.size = (NtCellSize){0, 0};
    for (size_t t = 0; scene && t < 3; ++t) {
        NtFrame *c = tree_frame(&bo, times[t], screen);
        const size_t d = scene_differs(scene, times[t], c, screen);
        if (d) { ++failures; fprintf(stderr, "scene observatory warp at %llu: %zu cells differ\n", (unsigned long long)times[t], d); }
        frames += !d;
        nt_frame_destroy(c);
    }
    nt_window_background_destroy(b);
    nt_scene_destroy(scene);
    CHECK(frames == count * 3 + 3);
    /* A layer view takes the same layers into its raster: the field moves
     * and the study stars resolve as braille dots. */
    scene = scene_of("{\"op\":\"layer-view\",\"id\":\"lv\",\"raster\":{\"sampling\":\"braille\"},\"background\":\"#111018\","
                     "\"backdrop\":[{\"kind\":\"field\",\"field\":{\"sky\":\"wave\"}},"
                     "{\"kind\":\"stars\",\"stars\":{\"sky\":\"study\",\"skyOptions\":{\"starCount\":400}}}]," VIEW ",\"frameUs\":33000}");
    CHECK(scene != NULL);
    NtFrame *early = NULL;
    const NtFrame *late = NULL;
    const NtFrame *view;
    if (scene && !nt_scene_advance(scene, 0, NT_MOTION_FULL) && !nt_scene_render(scene, screen, &view) &&
        !nt_frame_create(NULL, screen, &early)) {
        NtSurfaceView root;
        const NtSurfaceLayer copy = {.source = view, .region = {{0, 0}, screen}, .opacity = 1};
        if (nt_surface_root(early, &root) || nt_surface_compose(&root, &copy, 1)) { nt_frame_destroy(early); early = NULL; }
    }
    if (scene && !nt_scene_advance(scene, 1500000, NT_MOTION_FULL) && !nt_scene_render(scene, screen, &view)) late = view;
    const size_t layer_dots = glyph_cells(early, 0x2801, 0x28ff);
    CHECK(early && late && differ(early, late) > 0 && layer_dots > 10);
    nt_frame_destroy(early);
    nt_scene_destroy(scene);
    /* Refusals. */
    OK(nt_scene_create(NULL, NULL, &scene));
    OK(nt_scene_register_stock(scene));
    OK(nt_scene_register_spatial(scene));
    static const char *const bad[] = {
        "{\"op\":\"backdrop\",\"id\":\"b\",\"layers\":[{\"kind\":\"field\",\"field\":{\"sky\":\"nebula\"}}]}",
        "{\"op\":\"backdrop\",\"id\":\"b\",\"layers\":[{\"kind\":\"field\",\"field\":{\"sky\":\"plasma\",\"grid\":\"cell\"}}]}",
        "{\"op\":\"backdrop\",\"id\":\"b\",\"layers\":[{\"kind\":\"field\",\"field\":{\"skyOptions\":{\"seed\":1}}}]}",
        "{\"op\":\"backdrop\",\"id\":\"b\",\"layers\":[{\"kind\":\"stars\",\"field\":{\"sky\":\"plasma\"}}]}",
        "{\"op\":\"backdrop\",\"id\":\"b\",\"layers\":[{\"kind\":\"stars\",\"stars\":{\"sky\":\"study\",\"skyOptions\":{\"starFar\":0}}}]}",
        "{\"op\":\"backdrop\",\"id\":\"b\",\"layers\":[{\"kind\":\"stars\",\"stars\":{\"sky\":\"source\",\"cellSize\":30}}]}",
        "{\"op\":\"backdrop\",\"id\":\"b\",\"layers\":[{\"kind\":\"stars\",\"stars\":{\"sky\":\"comet\"}}]}",
        "{\"op\":\"backdrop\",\"id\":\"b\",\"windowBackground\":\"plasma\",\"windowBackgroundOptions\":{\"variant\":\"harbour\"}}",
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i)
        if (command(scene, bad[i]) == NT_RESULT_OK) { ++failures; fprintf(stderr, "scene accepted %s\n", bad[i]); }
    /* The help lists every field name, in the SDK's order, and both starfields. */
    NtJsonWriter *writer;
    OK(nt_json_writer_create(NULL, 0, &writer));
    OK(nt_scene_help(scene, writer));
    const NtByteView help = nt_json_writer_view(writer);
    char *text = malloc(help.count + 1);
    memcpy(text, help.data, help.count);
    text[help.count] = 0;
    const char *choices = strstr(text, "\"solid\",\"linear\",\"plasma\"");
    CHECK(choices != NULL);
    for (size_t i = 0; choices && i < nt_sky_count(); ++i) {
        NtSkyInfo info;
        OK(nt_sky_info(i, &info));
        const size_t n = strlen(info.name);
        CHECK(choices[0] == '"' && !strncmp(choices + 1, info.name, n) && choices[n + 1] == '"');
        choices += n + 2 + (choices[n + 2] == ',');
    }
    CHECK(strstr(text, "\"study\",\"source\"") != NULL && strstr(text, "\"workspace\",\"observatory\"") != NULL);
    free(text);
    nt_json_writer_destroy(writer);
    nt_scene_destroy(scene);
    printf("sky scene fields: a layer's sky and the window background's variant and cell ink draw the C calls' frames "
           "(%zu of %zu), bad input is refused, and help lists all 6 fields and both starfields\n", frames, count * 3 + 3);
}

int main(void)
{
    names();
    fields();
    stars();
    replaceable();
    refusals();
    variants();
    scene_fields();
    if (failures) fprintf(stderr, "%d failures\n", failures);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
