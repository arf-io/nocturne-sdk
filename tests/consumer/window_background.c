/* The window palette, the stock window backgrounds, glass and the warp
 * starfield: names resolve; the palette ramp and wheel follow their options
 * and refuse bad ones; every background animates in every sampling, its
 * options change frames, its stars twinkle (and only when asked); glass lays
 * text over a tinted pane; the warp's stars fly; and the shade op's
 * `background` and `glass` fields and the backdrop op's `windowBackground`
 * draw the same frames as the C calls. */
#include <nocturne/backdrop.h>
#include <nocturne/paint_view.h>
#include <nocturne/scene.h>
#include <nocturne/scene_spatial.h>
#include <nocturne/surface.h>
#include <nocturne/window_background.h>
#include <nocturne/window_background_warp.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(condition) do { if (!(condition)) { ++failures; fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)
#define OK(call) CHECK((call) == NT_RESULT_OK)

static const NtCellSize screen = {60, 20};
static const NtMountOptions plain = {.enabled = true, .focusable = false, .hit_testable = false};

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

static bool rgba_equal(NtRgba a, NtRgba b) { return a.red == b.red && a.green == b.green && a.blue == b.blue && a.alpha == b.alpha; }

/* ---- the palette ---- */

static bool palettes_equal(const NtWindowPalette *a, const NtWindowPalette *b)
{
    for (int i = 0; i < NT_WINDOW_PALETTE_RAMP; ++i) if (!rgba_equal(a->ramp[i], b->ramp[i])) return false;
    for (int i = 0; i < NT_WINDOW_PALETTE_WHEEL; ++i) if (!rgba_equal(a->wheel[i], b->wheel[i])) return false;
    return a->stop_total == b->stop_total && rgba_equal(a->background, b->background) && rgba_equal(a->ink, b->ink);
}

static NtWindowPalette stock, other;

static void palette(void)
{
    OK(nt_window_palette_prepare(NULL, &stock));
    CHECK(stock.stop_total == 5 && rgba_equal(stock.background, (NtRgba){0x10, 0x13, 0x19, 255}) &&
          rgba_equal(stock.ink, (NtRgba){0xdf, 0xd8, 0xcc, 255}));
    size_t distinct = 0;
    for (int i = 1; i < NT_WINDOW_PALETTE_RAMP; ++i) distinct += !rgba_equal(stock.ramp[i], stock.ramp[i - 1]);
    CHECK(distinct > 50);
    NtRgba a, b;
    OK(nt_window_palette_color_at(&stock, 1.25, &a));
    OK(nt_window_palette_color_at(&stock, 1.25 + stock.stop_total * 3, &b));
    CHECK(rgba_equal(a, b) && rgba_equal(a, stock.ramp[512]));
    OK(nt_window_palette_ink(&stock, 359.6, &a));
    CHECK(rgba_equal(a, stock.wheel[0]));
    OK(nt_window_palette_ink(&stock, -90, &a));
    CHECK(rgba_equal(a, stock.wheel[270]));
    CHECK(nt_window_palette_color_at(&stock, NAN, &a) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_window_palette_ink(&stock, INFINITY, &a) == NT_RESULT_INVALID_ARGUMENT);
    /* Each option changes the palette; the stock values through `set` do not. */
    const NtRgba colors[3] = {{0xff, 0x40, 0x40, 255}, {0x40, 0xff, 0x40, 255}, {0x40, 0x40, 0xff, 255}};
    const double weights[3] = {1, 2, .5};
    NtWindowPaletteOptions o;
    size_t cases = 0, shown = 0;
#define CHANGES(assign) do { o = (NtWindowPaletteOptions){0}; assign; ++cases; \
        if (nt_window_palette_prepare(&o, &other) == NT_RESULT_OK && !palettes_equal(&stock, &other)) ++shown; \
        else { ++failures; fprintf(stderr, "palette: %s changes nothing\n", #assign); } } while (0)
    CHANGES((o.colors = colors, o.color_count = 3));
    CHANGES((o.colors = colors, o.color_count = 3, o.weights = weights, o.weight_count = 3));
    CHANGES((o.weights = weights, o.weight_count = 2));
    CHANGES((o.set = NT_WINDOW_PALETTE_SET_BACKGROUND, o.background = (NtRgba){0x30, 0x10, 0x10, 255}));
    CHANGES((o.set = NT_WINDOW_PALETTE_SET_INK, o.ink = (NtRgba){0xff, 0xff, 0xff, 255}));
    CHANGES((o.set = NT_WINDOW_PALETTE_SET_LOCK_LIGHTNESS));
    CHANGES((o.set = NT_WINDOW_PALETTE_SET_LIGHTNESS, o.lightness = .8));
    CHANGES((o.set = NT_WINDOW_PALETTE_SET_CHROMA, o.chroma = .02));
    CHANGES((o.set = NT_WINDOW_PALETTE_SET_BRIGHTNESS, o.brightness = .9));
    CHANGES((o.hue_offset = 120));
    CHANGES((o.set = NT_WINDOW_PALETTE_SET_FEATHER, o.feather = 0));
    CHANGES((o.set = NT_WINDOW_PALETTE_SET_TEXT_LIGHTNESS, o.text_lightness = .5));
    CHANGES((o.set = NT_WINDOW_PALETTE_SET_TEXT_CHROMA, o.text_chroma = 0));
#undef CHANGES
    CHECK(shown == cases);
    o = (NtWindowPaletteOptions){.set = 0x1ff, .background = {0x10, 0x13, 0x19, 255}, .ink = {0xdf, 0xd8, 0xcc, 255}, .lock_lightness = true,
                                 .lightness = .62, .chroma = .14, .brightness = .28, .feather = 1, .text_lightness = .83, .text_chroma = .1};
    OK(nt_window_palette_prepare(&o, &other));
    CHECK(palettes_equal(&stock, &other));
    /* Refusals. */
    const double zero_weight[1] = {0};
    NtRgba many[33];
    memset(many, 0, sizeof many);
#define REFUSED(assign, expected) do { o = (NtWindowPaletteOptions){0}; assign; CHECK(nt_window_palette_prepare(&o, &other) == (expected)); } while (0)
    REFUSED((o.set = NT_WINDOW_PALETTE_SET_LIGHTNESS, o.lightness = 1.2), NT_RESULT_OUT_OF_RANGE);
    REFUSED((o.set = NT_WINDOW_PALETTE_SET_CHROMA, o.chroma = .5), NT_RESULT_OUT_OF_RANGE);
    REFUSED((o.set = NT_WINDOW_PALETTE_SET_TEXT_CHROMA, o.text_chroma = NAN), NT_RESULT_OUT_OF_RANGE);
    REFUSED((o.hue_offset = 4000), NT_RESULT_OUT_OF_RANGE);
    REFUSED((o.weights = zero_weight, o.weight_count = 1), NT_RESULT_OUT_OF_RANGE);
    REFUSED((o.colors = many, o.color_count = 33), NT_RESULT_OUT_OF_RANGE);
    REFUSED((o.color_count = 2), NT_RESULT_INVALID_ARGUMENT);
    REFUSED((o.set = 1u << 12), NT_RESULT_INVALID_ARGUMENT);
#undef REFUSED
    CHECK(nt_window_palette_prepare(NULL, NULL) == NT_RESULT_INVALID_ARGUMENT);
    printf("window palette: a 2048-step ramp and 360-step wheel; %zu options each change it, stock values through set do not; bad options are refused\n", cases);
}

/* ---- backgrounds ---- */

static NtFrame *shaded(const char *name, const NtWindowBackgroundOptions *o, NtTimeUs time)
{
    NtWindowBackground *b;
    NtFrame *f = NULL;
    NtSurfaceView root;
    if (nt_window_background_create(NULL, name, o, &b)) return NULL;
    if (nt_frame_create(NULL, screen, &f) || nt_surface_root(f, &root) ||
        nt_surface_shade(&root, (NtCellRect){{0, 0}, screen}, time, NT_MOTION_FULL, nt_window_background_shade, b, 0)) {
        nt_frame_destroy(f);
        f = NULL;
    }
    nt_window_background_destroy(b);
    return f;
}

static size_t glyph_cells(const NtFrame *f, uint32_t first, uint32_t last)
{
    size_t n = 0;
    for (int32_t y = 0; f && y < (int32_t)nt_frame_size(f).rows; ++y)
        for (int32_t x = 0; x < (int32_t)nt_frame_size(f).columns; ++x) {
            NtCellView c;
            if (nt_frame_cell(f, (NtCellPoint){x, y}, &c)) continue;
            const unsigned char *g = (const unsigned char *)c.glyph.data;
            uint32_t s = c.glyph.count == 1 ? g[0] : c.glyph.count == 2 ? ((g[0] & 31u) << 6) | (g[1] & 63u)
                       : c.glyph.count == 3 ? ((g[0] & 15u) << 12) | ((g[1] & 63u) << 6) | (g[2] & 63u) : 0;
            n += s >= first && s <= last;
        }
    return n;
}

static void backgrounds(void)
{
    CHECK(nt_window_background_count() == 15);
    size_t index;
    for (size_t i = 0; i < nt_window_background_count(); ++i) {
        NtWindowBackgroundInfo info;
        OK(nt_window_background_info(i, &info));
        CHECK(info.name && info.description && strlen(info.description) > 10);
        CHECK(nt_window_background_find(info.name, &index) == NT_RESULT_OK && index == i);
    }
    CHECK(nt_window_background_find("no-such", &index) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_window_background_info(15, &(NtWindowBackgroundInfo){0}) == NT_RESULT_INVALID_ARGUMENT);
    /* Every style animates in every sampling; stars are hashed cells that differ from a starless frame. */
    size_t animated = 0, twinkled = 0;
    for (size_t i = 0; i < 15; ++i) {
        NtWindowBackgroundInfo info;
        OK(nt_window_background_info(i, &info));
        for (int s = 0; s < 4; ++s) {
            const NtWindowBackgroundOptions o = {.sampling = (NtWindowBackgroundSampling)s};
            NtFrame *a = shaded(info.name, &o, 0), *b = shaded(info.name, &o, 3000000);
            if (differ(a, b) > 0 && differ(a, b) != SIZE_MAX) ++animated;
            else { ++failures; fprintf(stderr, "%s sampling %d does not move\n", info.name, s); }
            nt_frame_destroy(a);
            nt_frame_destroy(b);
        }
        const NtWindowBackgroundOptions starless = {.stars = NT_WINDOW_BACKGROUND_NO_STARS}, dense = {.set = NT_WINDOW_BACKGROUND_SET_STAR_DENSITY, .star_density = .3};
        NtFrame *with = shaded(info.name, &dense, 1700000), *without = shaded(info.name, &starless, 1700000);
        const size_t stars = differ(with, without);
        if (strcmp(info.name, "warp") ? stars > 0 : stars == 0) ++twinkled;
        else { ++failures; fprintf(stderr, "%s: %zu star cells\n", info.name, stars); }
        nt_frame_destroy(with);
        nt_frame_destroy(without);
    }
    CHECK(animated == 60 && twinkled == 15);
    /* Every option changes frames. */
    const NtWindowBackgroundOptions stock_options = {0};
    NtWindowBackgroundOptions o;
    size_t cases = 0, shown = 0;
    const NtWindowPaletteOptions turned = {.hue_offset = 120};
    OK(nt_window_palette_prepare(&turned, &other));
#define SHOWS(name, assign) do { o = stock_options; assign; ++cases; \
        NtFrame *x = shaded(name, &stock_options, 2500000), *y = shaded(name, &o, 2500000); \
        if (x && y && differ(x, y) > 0) ++shown; else { ++failures; fprintf(stderr, "%s: %s changes nothing\n", name, #assign); } \
        nt_frame_destroy(x); nt_frame_destroy(y); } while (0)
    SHOWS("plasma", (o.set = NT_WINDOW_BACKGROUND_SET_SCREENS, o.gradient_screens = 2));
    SHOWS("linear", (o.set = NT_WINDOW_BACKGROUND_SET_ANGLE, o.gradient_angle = 60));
    SHOWS("plasma", (o.set = NT_WINDOW_BACKGROUND_SET_SPEED, o.gradient_speed = 1));
    SHOWS("plasma", (o.gradient_phase = .3));
    SHOWS("vortex", (o.set = NT_WINDOW_BACKGROUND_SET_PIVOT_X, o.pivot_x = .2));
    SHOWS("vortex", (o.set = NT_WINDOW_BACKGROUND_SET_PIVOT_Y, o.pivot_y = .8));
    SHOWS("double-axis", (o.set = NT_WINDOW_BACKGROUND_SET_AXIS_PITCH, o.axis_pitch = 70));
    SHOWS("aurora", (o.set = NT_WINDOW_BACKGROUND_SET_ROTATION, o.rotation_speed = 40));
    SHOWS("double-axis", (o.set = NT_WINDOW_BACKGROUND_SET_SECOND_AXIS, o.second_axis_speed = 30));
    SHOWS("tunnel", (o.set = NT_WINDOW_BACKGROUND_SET_STAR_DENSITY, o.star_density = 0));
    SHOWS("tunnel", (o.palette = &other));
    SHOWS("woven", (o.sampling = NT_WINDOW_BACKGROUND_BRAILLE));
#undef SHOWS
    CHECK(shown == cases);
    /* The field alone, and the palette the background draws with. */
    NtWindowBackground *b;
    OK(nt_window_background_create(NULL, "linear", NULL, &b));
    double p0, p1;
    OK(nt_window_background_field(b, .25, .5, 0, &p0));
    OK(nt_window_background_field(b, .25, .5, 1000000, &p1));
    CHECK(fabs((p1 - p0) - .06 / .75) < 1e-12);
    CHECK(palettes_equal(nt_window_background_palette(b), &stock));
    CHECK(nt_window_background_field(b, NAN, .5, 0, &p0) == NT_RESULT_INVALID_ARGUMENT);
    nt_window_background_destroy(b);
    /* Refusals. */
#define REFUSED(name, assign, expected) do { o = stock_options; assign; b = (NtWindowBackground *)&b; \
        CHECK(nt_window_background_create(NULL, name, &o, &b) == (expected) && b == NULL); } while (0)
    REFUSED("nope", (void)0, NT_RESULT_INVALID_ARGUMENT);
    REFUSED("plasma", (o.set = NT_WINDOW_BACKGROUND_SET_SCREENS, o.gradient_screens = 0), NT_RESULT_OUT_OF_RANGE);
    REFUSED("plasma", (o.set = NT_WINDOW_BACKGROUND_SET_STAR_DENSITY, o.star_density = 1.5), NT_RESULT_OUT_OF_RANGE);
    REFUSED("plasma", (o.set = NT_WINDOW_BACKGROUND_SET_ANGLE, o.gradient_angle = NAN), NT_RESULT_OUT_OF_RANGE);
    REFUSED("plasma", (o.sampling = (NtWindowBackgroundSampling)4), NT_RESULT_INVALID_ARGUMENT);
    REFUSED("plasma", (o.stars = (NtWindowBackgroundStars)2), NT_RESULT_INVALID_ARGUMENT);
    REFUSED("plasma", (o.set = 1u << 10), NT_RESULT_INVALID_ARGUMENT);
#undef REFUSED
    printf("window background: 15 styles animate in all 4 samplings; 14 twinkle and warp does not; %zu options each change frames; "
           "bad options are refused\n", cases);
}

/* ---- glass ---- */

static void glass(void)
{
    NtFrame *f;
    NtSurfaceView root;
    OK(nt_frame_create(NULL, (NtCellSize){20, 3}, &f));
    OK(nt_surface_root(f, &root));
    OK(nt_surface_fill(&root, (NtCellRect){{0, 0}, {20, 3}}, (NtRgba){200, 0, 0, 255}, 0));
    const NtWindowGlass g = {.color = {0, 0, 200, 255}, .alpha = .5, .lines = {{"TOP", 3}, {"", 0}, {"a long line of text", 19}},
                             .ink = {{255, 255, 0, 255}, {0, 0, 0, 0}, {0, 255, 0, 255}}, .indent = 2};
    OK(nt_surface_shade(&root, (NtCellRect){{0, 0}, {20, 3}}, 0, NT_MOTION_FULL, nt_window_glass_shade, (void *)&g, 0));
    NtCellView c;
    OK(nt_frame_cell(f, (NtCellPoint){2, 0}, &c));
    CHECK(c.glyph.count == 1 && c.glyph.data[0] == 'T' && c.style.foreground.red == 255 && c.style.foreground.green == 255);
    CHECK(c.style.background.red == 100 && c.style.background.blue == 100);
    OK(nt_frame_cell(f, (NtCellPoint){1, 0}, &c));
    CHECK(c.glyph.count == 1 && c.glyph.data[0] == ' ');
    OK(nt_frame_cell(f, (NtCellPoint){18, 2}, &c));   /* Inside the right indent: blank. */
    CHECK(c.glyph.data[0] == ' ');
    OK(nt_frame_cell(f, (NtCellPoint){17, 2}, &c));   /* Column 15 of the line. */
    CHECK(c.glyph.data[0] == 't');
    const NtWindowGlass bad = {.alpha = 1.5};
    CHECK(nt_surface_shade(&root, (NtCellRect){{0, 0}, {20, 3}}, 0, NT_MOTION_FULL, nt_window_glass_shade, (void *)&bad, 0) != NT_RESULT_OK);
    nt_frame_destroy(f);
    printf("window glass: the pane tints, the lines draw in their inks inside the indent, and an alpha out of range is refused\n");
}

/* ---- the warp ---- */

static const NtBackdropView warp_view = {.size = {100, 40}, .background = {0x10, 0x13, 0x19, 255}, .camera = {.position = {0, 10, 48}, .pitch = -8},
                                         .fov_degrees = 65, .near_depth = .15, .far_depth = 500};

static NtFrame *warped(NtTimeUs time)
{
    NtWindowBackground *b;
    NtBackdropLayer layers[NT_WINDOW_WARP_LAYERS];
    NtFrame *f = NULL;
    NtBackdropView view = warp_view;
    view.time = time;
    if (nt_window_background_create(NULL, "warp", NULL, &b)) return NULL;
    if (nt_window_background_warp(b, layers) || nt_frame_create(NULL, view.size, &f) || nt_backdrop_render(layers, NT_WINDOW_WARP_LAYERS, &view, f)) {
        nt_frame_destroy(f);
        f = NULL;
    }
    nt_window_background_destroy(b);
    return f;
}

static void warp(void)
{
    NtFrame *a = warped(500000), *b = warped(2500000);
    const size_t stars = glyph_cells(b, '*', '*') + glyph_cells(b, 0xb7, 0xb7) + glyph_cells(b, 0x2219, 0x2219);
    CHECK(a && b && differ(a, b) > 0 && stars > 20);
    CHECK(nt_window_background_warp(NULL, NULL) == NT_RESULT_INVALID_ARGUMENT);
    nt_frame_destroy(a);
    nt_frame_destroy(b);
    printf("window background warp: the starfield flies (%zu star glyphs at 2.5 s) over the field\n", stars);
}

/* A background has no seam: across the line where an angle starts again the colour is the same, at any length of the
 * gradient. The colours repeat after the whole palette, so a step of the field by that much shows nothing. */
static void seamless(void)
{
    static const double screens[] = {.1, .2, .3, .75, 1, 2.5};
    size_t pairs = 0;
    for (size_t i = 0; i < nt_window_background_count(); ++i)
        for (size_t k = 0; k < sizeof screens / sizeof *screens; ++k)
            for (int variant = 0; variant < 2; ++variant) {
                NtWindowBackgroundInfo info;
                NtWindowBackground *b;
                const NtWindowBackgroundOptions o = {.set = NT_WINDOW_BACKGROUND_SET_SCREENS | NT_WINDOW_BACKGROUND_SET_ANGLE | NT_WINDOW_BACKGROUND_SET_ROTATION |
                                                            NT_WINDOW_BACKGROUND_SET_AXIS_PITCH | NT_WINDOW_BACKGROUND_SET_SECOND_AXIS,
                                                     .gradient_screens = screens[k], .variant = (NtWindowBackgroundVariant)variant};
                OK(nt_window_background_info(i, &info));
                OK(nt_window_background_create(NULL, info.name, &o, &b));
                for (double x = .02; x < .48; x += .02) {
                    double above, below;
                    OK(nt_window_background_field(b, x, .5 + 1e-9, 1700000, &above));
                    OK(nt_window_background_field(b, x, .5 - 1e-9, 1700000, &below));
                    const double round = nt_window_background_palette(b)->stop_total, step = fabs(above - below) / round, part = fabs(step - floor(step + .5));
                    NtRgba over, under;
                    OK(nt_window_palette_color_at(nt_window_background_palette(b), above, &over));
                    OK(nt_window_palette_color_at(nt_window_background_palette(b), below, &under));
                    CHECK(abs(over.red - under.red) < 4 && abs(over.green - under.green) < 4 && abs(over.blue - under.blue) < 4);
                    if (part > 1e-5) fprintf(stderr, "%s at %.2f, %.2f screens: a step of %g\n", info.name, x, screens[k], step);
                    CHECK(part <= 1e-5);
                    ++pairs;
                }
                nt_window_background_destroy(b);
            }
    printf("window background: no seam in any style (%zu places)\n", pairs);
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

/* The C call through a tree: a shade view or a backdrop at the root. */
static NtFrame *tree_frame(const NtShadeViewOptions *shade, const NtBackdropOptions *backdrop, NtTimeUs time, NtCellSize size)
{
    NtTree *tree;
    NtNodeId node;
    NtFrame *out = NULL;
    if (nt_tree_create(NULL, &tree)) return NULL;
    NtResult r = shade ? nt_shade_view_mount(tree, (NtNodeId){0}, plain, shade, &node) : nt_backdrop_mount(tree, (NtNodeId){0}, plain, backdrop, &node);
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

static void scene_fields(void)
{
    static const NtRgba two[2] = {{0x22, 0x88, 0xcc, 255}, {0xcc, 0x44, 0x88, 255}};
    static const double widths[2] = {1, 3};
    static NtWindowPalette custom;
    const NtWindowPaletteOptions po = {.set = NT_WINDOW_PALETTE_SET_LIGHTNESS | NT_WINDOW_PALETTE_SET_BRIGHTNESS | NT_WINDOW_PALETTE_SET_BACKGROUND |
                                              NT_WINDOW_PALETTE_SET_LOCK_LIGHTNESS | NT_WINDOW_PALETTE_SET_INK,
                                       .colors = two, .color_count = 2, .weights = widths, .weight_count = 2, .background = {0x08, 0x08, 0x10, 255},
                                       .ink = {0xff, 0xee, 0xdd, 255}, .lock_lightness = true, .lightness = .7, .brightness = .5, .hue_offset = 30};
    OK(nt_window_palette_prepare(&po, &custom));
    static const struct { const char *name, *json; NtWindowBackgroundOptions c; } cases[] = {
        {"aurora", "", {0}},
        {"plasma", "\"sampling\":\"braille\"", {.sampling = NT_WINDOW_BACKGROUND_BRAILLE}},
        {"plasma", "\"sampling\":\"vertical\",\"stars\":\"none\"", {.sampling = NT_WINDOW_BACKGROUND_VERTICAL, .stars = NT_WINDOW_BACKGROUND_NO_STARS}},
        {"woven", "\"sampling\":\"cell\",\"gradientScreens\":2", {.sampling = NT_WINDOW_BACKGROUND_CELL, .set = NT_WINDOW_BACKGROUND_SET_SCREENS, .gradient_screens = 2}},
        {"linear", "\"gradientAngle\":45", {.set = NT_WINDOW_BACKGROUND_SET_ANGLE, .gradient_angle = 45}},
        {"plasma", "\"gradientSpeed\":0.5,\"gradientPhase\":0.25", {.set = NT_WINDOW_BACKGROUND_SET_SPEED, .gradient_speed = .5, .gradient_phase = .25}},
        {"vortex", "\"pivotX\":0.3,\"pivotY\":0.7", {.set = NT_WINDOW_BACKGROUND_SET_PIVOT_X | NT_WINDOW_BACKGROUND_SET_PIVOT_Y, .pivot_x = .3, .pivot_y = .7}},
        {"double-axis", "\"axisPitch\":60,\"rotationSpeed\":20,\"secondAxisSpeed\":12",
         {.set = NT_WINDOW_BACKGROUND_SET_AXIS_PITCH | NT_WINDOW_BACKGROUND_SET_ROTATION | NT_WINDOW_BACKGROUND_SET_SECOND_AXIS,
          .axis_pitch = 60, .rotation_speed = 20, .second_axis_speed = 12}},
        {"tunnel", "\"starDensity\":0.2", {.set = NT_WINDOW_BACKGROUND_SET_STAR_DENSITY, .star_density = .2}},
        {"caustics", "\"palette\":{\"colors\":[\"#2288cc\",\"#cc4488\"],\"stopWidths\":[1,3],\"background\":\"#080810\",\"ink\":\"#ffeedd\","
                     "\"lightness\":0.7,\"brightness\":0.5,\"hueOffset\":30,\"lockLightness\":true}", {.palette = &custom}},
    };
    const size_t count = sizeof cases / sizeof *cases;
    const NtTimeUs times[] = {0, 900000, 2600000};
    size_t frames = 0;
    for (size_t k = 0; k < count; ++k) {
        char doc[1024];
        snprintf(doc, sizeof doc, "{\"op\":\"shade\",\"id\":\"bg\",\"background\":\"%s\",\"backgroundOptions\":{%s}}", cases[k].name, cases[k].json);
        NtScene *scene = scene_of(doc);
        CHECK(scene != NULL);
        NtWindowBackground *b;
        OK(nt_window_background_create(NULL, cases[k].name, &cases[k].c, &b));
        const NtShadeViewOptions shade = {.shade = nt_window_background_shade, .context = b};
        for (size_t t = 0; scene && t < 3; ++t) {
            NtFrame *c = tree_frame(&shade, NULL, times[t], screen);
            const size_t n = scene_differs(scene, times[t], c, screen);
            if (n) { ++failures; fprintf(stderr, "scene background %s {%s} at %llu: %zu cells differ\n", cases[k].name, cases[k].json, (unsigned long long)times[t], n); }
            frames += !n;
            nt_frame_destroy(c);
        }
        nt_window_background_destroy(b);
        nt_scene_destroy(scene);
    }
    /* Glass over a filled panel. */
    NtScene *scene = scene_of("[{\"op\":\"shade\",\"id\":\"g\",\"glass\":{\"color\":\"#1b2830\",\"alpha\":0.95,\"lines\":[\"\",\"F6: full reader\"],"
                              "\"ink\":[\"#bad9cd\",\"#8ba5b0\"],\"indent\":1}}]");
    const NtWindowGlass g = {.color = {0x1b, 0x28, 0x30, 255}, .alpha = .95, .lines = {{"", 0}, {"F6: full reader", 15}},
                             .ink = {{0xba, 0xd9, 0xcd, 255}, {0x8b, 0xa5, 0xb0, 255}}, .indent = 1};
    const NtShadeViewOptions glass_view = {.shade = nt_window_glass_shade, .context = (void *)&g};
    NtFrame *c = tree_frame(&glass_view, NULL, 0, (NtCellSize){18, 2});
    const size_t glass_off = scene ? scene_differs(scene, 0, c, (NtCellSize){18, 2}) : SIZE_MAX;
    CHECK(glass_off == 0);
    frames += !glass_off;
    nt_frame_destroy(c);
    nt_scene_destroy(scene);
    /* The warp on the backdrop op. */
    scene = scene_of("{\"op\":\"backdrop\",\"id\":\"sky\",\"windowBackground\":\"warp\",\"windowBackgroundOptions\":{\"sampling\":\"braille\"},"
                     "\"view\":{\"background\":\"#101319\",\"camera\":{\"pose\":{\"position\":[0,10,48],\"pitch\":-8}},"
                     "\"fovDegrees\":65,\"nearDepth\":0.15,\"farDepth\":500}}");
    NtWindowBackground *b;
    NtBackdropLayer layers[NT_WINDOW_WARP_LAYERS];
    const NtWindowBackgroundOptions braille = {.sampling = NT_WINDOW_BACKGROUND_BRAILLE};
    OK(nt_window_background_create(NULL, "warp", &braille, &b));
    OK(nt_window_background_warp(b, layers));
    NtBackdropOptions bo = {.layers = layers, .count = NT_WINDOW_WARP_LAYERS, .view = warp_view};
    bo.view.size = (NtCellSize){0, 0};
    for (size_t t = 0; scene && t < 3; ++t) {
        NtFrame *w = tree_frame(NULL, &bo, times[t], (NtCellSize){100, 40});
        const size_t n = scene_differs(scene, times[t], w, (NtCellSize){100, 40});
        if (n) { ++failures; fprintf(stderr, "scene warp at %llu: %zu cells differ\n", (unsigned long long)times[t], n); }
        frames += !n;
        nt_frame_destroy(w);
    }
    nt_window_background_destroy(b);
    nt_scene_destroy(scene);
    CHECK(frames == count * 3 + 1 + 3);
    /* "none" draws no star: neither the ones in the background's cells nor the ones that fly past. */
    scene = scene_of("{\"op\":\"backdrop\",\"id\":\"sky\",\"windowBackground\":\"aurora\",\"windowBackgroundOptions\":{\"sampling\":\"half\",\"stars\":\"none\"}}");
    for (NtTimeUs t = 1; scene && t < 4000000; t += 400000) {
        const NtFrame *f = NULL;
        OK(nt_scene_advance(scene, t, NT_MOTION_FULL));
        OK(nt_scene_render(scene, (NtCellSize){80, 24}, &f));
        CHECK(glyph_cells(f, 0x2580, 0x2580) == 80 * 24);
    }
    nt_scene_destroy(scene);
    /* Refusals. */
    OK(nt_scene_create(NULL, NULL, &scene));
    OK(nt_scene_register_stock(scene));
    OK(nt_scene_register_spatial(scene));
    static const char *const bad[] = {
        "{\"op\":\"shade\",\"id\":\"a\",\"background\":\"no-such\"}",
        "{\"op\":\"shade\",\"id\":\"a\",\"background\":\"plasma\",\"backgroundOptions\":{\"gradientScreens\":0}}",
        "{\"op\":\"shade\",\"id\":\"a\",\"background\":\"plasma\",\"backgroundOptions\":{\"palette\":{\"lightness\":2}}}",
        "{\"op\":\"shade\",\"id\":\"a\",\"backgroundOptions\":{\"sampling\":\"cell\"}}",
        "{\"op\":\"shade\",\"id\":\"a\",\"background\":\"plasma\",\"glass\":{\"alpha\":0.5}}",
        "{\"op\":\"shade\",\"id\":\"a\",\"glass\":{\"alpha\":0.5,\"lines\":[\"caf\\u00e9\"]}}",
        "{\"op\":\"shade\",\"id\":\"a\",\"glass\":{\"alpha\":1.5}}",
        "{\"op\":\"backdrop\",\"id\":\"b\",\"windowBackgroundOptions\":{\"sampling\":\"cell\"}}",
        "{\"op\":\"backdrop\",\"id\":\"b\",\"windowBackground\":\"nope\"}",
        /* Over a window background a layer draws on cells: a samples field and dot stars are refused, not taken and left undrawable. */
        "{\"op\":\"backdrop\",\"id\":\"b\",\"windowBackground\":\"warp\",\"layers\":[{\"kind\":\"field\"}]}",
        "{\"op\":\"backdrop\",\"id\":\"b\",\"windowBackground\":\"warp\",\"layers\":[{\"kind\":\"stars\",\"stars\":{\"output\":\"dots\"}}]}",
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i)
        if (command(scene, bad[i]) == NT_RESULT_OK) { ++failures; fprintf(stderr, "scene accepted %s\n", bad[i]); }
    /* A cell layer over a window background is taken and drawn. */
    OK(command(scene, "{\"op\":\"backdrop\",\"id\":\"over\",\"windowBackground\":\"warp\",\"layers\":[{\"kind\":\"field\",\"field\":{\"grid\":\"half\"}}]}"));
    {
        const NtFrame *drawn;
        OK(nt_scene_render(scene, screen, &drawn));
        OK(command(scene, "{\"op\":\"remove\",\"id\":\"over\"}"));
    }
    /* A failed update keeps drawing the background it had; a valid one then takes effect. */
    OK(command(scene, "{\"op\":\"shade\",\"id\":\"kept\",\"background\":\"plasma\"}"));
    const NtFrame *view;
    OK(nt_scene_advance(scene, 1000000, NT_MOTION_FULL));
    OK(nt_scene_render(scene, screen, &view));
    NtWindowBackground *plasma;
    OK(nt_window_background_create(NULL, "plasma", NULL, &plasma));
    const NtShadeViewOptions plasma_view = {.shade = nt_window_background_shade, .context = plasma};
    NtFrame *expected = tree_frame(&plasma_view, NULL, 1000000, screen);
    CHECK(differ(view, expected) == 0);
    CHECK(command(scene, "{\"op\":\"shade\",\"id\":\"kept\",\"background\":\"plasma\",\"backgroundOptions\":{\"palette\":{\"chroma\":0.9}}}") != NT_RESULT_OK);
    OK(nt_scene_render(scene, screen, &view));
    CHECK(differ(view, expected) == 0);
    OK(command(scene, "{\"op\":\"shade\",\"id\":\"kept\",\"background\":\"tunnel\"}"));
    OK(nt_scene_render(scene, screen, &view));
    CHECK(differ(view, expected) > 0);
    nt_frame_destroy(expected);
    nt_window_background_destroy(plasma);
    /* The help lists every name, in the SDK's order. */
    NtJsonWriter *writer;
    OK(nt_json_writer_create(NULL, 0, &writer));
    OK(nt_scene_help(scene, writer));
    const NtByteView help = nt_json_writer_view(writer);
    char *text = malloc(help.count + 1);
    memcpy(text, help.data, help.count);
    text[help.count] = 0;
    const char *choices = strstr(text, "\"linear\",\"double-axis\"");
    CHECK(choices != NULL);
    for (size_t i = 0; choices && i < nt_window_background_count(); ++i) {
        NtWindowBackgroundInfo info;
        OK(nt_window_background_info(i, &info));
        const size_t n = strlen(info.name);
        CHECK(choices[0] == '"' && !strncmp(choices + 1, info.name, n) && choices[n + 1] == '"');
        choices += n + 2 + (choices[n + 2] == ',');
    }
    free(text);
    nt_json_writer_destroy(writer);
    nt_scene_destroy(scene);
    printf("window background: the shade op's background and glass and the backdrop op's windowBackground draw the C calls' frames "
           "(%zu of %zu), refuse bad input, keep a failed update's old frame, and help lists all 15 names in order\n", frames, count * 3 + 4);
}

int main(void)
{
    palette();
    backgrounds();
    glass();
    warp();
    seamless();
    scene_fields();
    if (failures) fprintf(stderr, "%d failures\n", failures);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
