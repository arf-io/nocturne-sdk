/* The stock window transitions: every name resolves and is described; every
 * transition, in each geometry, draws nothing hidden, changes cells during
 * its run and ends with the window in place; parameters, pose, camera and
 * the replaceable callbacks change frames; bad names and options are
 * refused; and the panel-mesh op's "transition" field draws the same frames
 * as the C call. */
#include <nocturne/content.h>
#include <nocturne/paint_view.h>
#include <nocturne/scene.h>
#include <nocturne/surface.h>
#include <nocturne/widgets.h>
#include <nocturne/window_transition.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(condition) do { if (!(condition)) { ++failures; fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)
#define OK(call) CHECK((call) == NT_RESULT_OK)

static const NtCellSize screen = {80, 30};
static const NtRgba backdrop = {0x10, 0x13, 0x19, 255};
enum { TW = 24, TH = 10 };

/* The texture: a border, letters, blanks and per-cell colours. */
static uint32_t texel_glyph(int x, int y)
{
    const bool top = y == 0, low = y == TH - 1, left = x == 0, right = x == TW - 1;
    if ((top || low) && (left || right)) return top ? (left ? 0x250c : 0x2510) : (left ? 0x2514 : 0x2518);
    if (top || low) return 0x2500;
    if (left || right) return 0x2502;
    return (x + 2 * y) % 7 == 0 ? 32 : 65 + (uint32_t)(x * 7 + y * 3) % 26;
}
static uint32_t texel_ink(int x, int y) { return ((200u + (uint32_t)(x * 5 % 56)) << 16) | ((180u + (uint32_t)(y * 9 % 76)) << 8) | (150u + (uint32_t)(x * y % 100)); }
static uint32_t texel_paper(int x, int y) { return ((32u + (uint32_t)x * 4) << 16) | ((48u + (uint32_t)y * 6) << 8) | (64u + (uint32_t)(x + y) * 3); }
static NtRgba rgb(uint32_t v) { return (NtRgba){(uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v, 255}; }

static size_t utf8(uint32_t s, char *g)
{
    if (s >= 0x800) { g[0] = (char)(0xe0 | s >> 12); g[1] = (char)(0x80 | ((s >> 6) & 63)); g[2] = (char)(0x80 | (s & 63)); return 3; }
    if (s >= 0x80) { g[0] = (char)(0xc0 | s >> 6); g[1] = (char)(0x80 | (s & 63)); return 2; }
    g[0] = (char)s;
    return 1;
}

static NtFrame *texture(void)
{
    static char glyphs[TW * TH][4];
    NtContentCell cells[TW * TH];
    for (int i = 0; i < TW * TH; ++i) {
        const int x = i % TW, y = i / TW;
        const size_t n = utf8(texel_glyph(x, y), glyphs[i]);
        cells[i] = (NtContentCell){.position = {x, y}, .glyph = {glyphs[i], n}, .columns = 1,
                                   .style = {.foreground = rgb(texel_ink(x, y)), .background = rgb(texel_paper(x, y))}, .owner = 0};
    }
    NtFrame *f = NULL;
    OK(nt_frame_from_cells(NULL, (NtCellSize){TW, TH}, cells, TW * TH, &f));
    return f;
}

/* The C call: a screen of backdrop half blocks, then the program at a visibility. */
static NtFrame *draw(const char *name, uint32_t seed, NtWindowTransitionOptions o, double visibility)
{
    NtFrame *screen_frame = NULL, *tex = texture();
    NtWindowTransition *t = NULL;
    NtSurfaceView root;
    if (!tex || nt_frame_create(NULL, screen, &screen_frame)) { nt_frame_destroy(tex); return NULL; }
    for (int32_t y = 0; y < (int32_t)screen.rows; ++y)
        for (int32_t x = 0; x < (int32_t)screen.columns; ++x)
            nt_frame_set_glyph(screen_frame, (NtCellPoint){x, y}, (NtByteView){"\xe2\x96\x80", 3}, 1,
                               (NtCellStyle){.foreground = backdrop, .background = backdrop}, 0);
    NtResult r = nt_window_transition_create(NULL, name, seed, &o, &t);
    if (!r) r = nt_surface_root(screen_frame, &root);
    const NtCellRect region = {{0, 0}, {TW, TH}}, viewport = {{0, 0}, screen};
    if (!r && o.geometry == NT_WINDOW_GEOMETRY_TEXEL) {
        NtPanelSplat splat;
        r = nt_window_transition_splat(t, visibility, tex, region, viewport, &splat);
        if (!r) r = nt_surface_splat_panels(&root, &splat, 1, NULL);
    } else if (!r) {
        NtPanelMesh mesh;
        r = nt_window_transition_mesh(t, visibility, tex, region, viewport, &mesh);
        if (!r) r = nt_surface_project_meshes(&root, &mesh, 1, NULL);
    }
    nt_window_transition_destroy(t);
    nt_frame_destroy(tex);
    if (r) { nt_frame_destroy(screen_frame); return NULL; }
    return screen_frame;
}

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

static size_t changes(const char *name, NtWindowTransitionOptions a, NtWindowTransitionOptions b, double visibility)
{
    NtFrame *x = draw(name, 2030, a, visibility), *y = draw(name, 2030, b, visibility);
    const size_t n = x && y ? differ(x, y) : 0;
    nt_frame_destroy(x);
    nt_frame_destroy(y);
    return n;
}

/* A TEXEL window laid flat in the middle of the screen, under a camera 62
 * units away with a 67 degree horizontal field. */
static NtWindowTransitionOptions texel_window(void)
{
    return (NtWindowTransitionOptions){.geometry = NT_WINDOW_GEOMETRY_TEXEL, .position = {(80 - TW) / 2, (30 - TH) / 2, 0},
                                       .camera = {.position = {0, 0, 62}, .fov_degrees = 67, .far_plane = 100000,
                                                  .projection = NT_WINDOW_PROJECTION_HORIZONTAL}};
}

/* ---- names ---- */

static void enumeration(void)
{
    const size_t count = nt_window_transition_count();
    CHECK(count == 43);
    size_t theatre = 0, index;
    for (size_t i = 0; i < count; ++i) {
        NtWindowTransitionInfo info, other;
        OK(nt_window_transition_info(i, &info));
        CHECK(info.name && info.name[0] && info.description && strlen(info.description) > 10);
        CHECK(nt_window_transition_find(info.name, &index) == NT_RESULT_OK && index == i);
        theatre += info.kind == NT_WINDOW_TRANSITION_THEATRE;
        CHECK(info.kind == (i < 21 ? NT_WINDOW_TRANSITION_THEATRE : NT_WINDOW_TRANSITION_BLOOM));
        for (size_t k = 0; k < i; ++k) CHECK(!nt_window_transition_info(k, &other) && strcmp(other.name, info.name) != 0);
    }
    CHECK(theatre == 21);
    NtWindowTransitionInfo info;
    CHECK(nt_window_transition_info(count, &info) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_window_transition_info(0, NULL) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_window_transition_find("no-such-transition", &index) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_window_transition_find("window-transition/lamp-genie", &index) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_window_transition_find(NULL, &index) == NT_RESULT_INVALID_ARGUMENT);
}

/* ---- every transition's run ---- */

static bool listed(const char *name, const char *const *list)
{
    for (; *list; ++list) if (!strcmp(name, *list)) return true;
    return false;
}

static void runs(void)
{
    static const NtWindowGeometry geometries[3] = {NT_WINDOW_GEOMETRY_NATIVE, NT_WINDOW_GEOMETRY_SOURCE, NT_WINDOW_GEOMETRY_TEXEL};
    static const char *const geometry_names[3] = {"native", "source", "texel"};
    /* TEXEL documents these: four hold still, and these keep trimming edge texels at 1. */
    static const char *const still[] = {"portal-fold", "orbital-bloom", "venetian", "ribbon-unfurl", NULL};
    static const char *const trimmed[] = {"rail-left", "rail-right", "rail-top", "rail-bottom", "circular-iris", "circle-bloom",
                                          "pocket-left", "pocket-right", "pocket-top", "pocket-bottom", "ribbon-unspool", NULL};
    NtFrame *empty = draw("glass-dissolve", 2030, (NtWindowTransitionOptions){0}, 0);
    size_t runs = 0, settled = 0, moving = 0;
    for (int g = 0; g < 3; ++g) {
        const NtWindowTransitionOptions o = g == 2 ? texel_window() : (NtWindowTransitionOptions){.geometry = geometries[g]};
        NtFrame *dissolve[2] = {draw("glass-dissolve", 2030, o, 1), draw("silk-dissolve", 2030, o, 1)};
        for (size_t i = 0; i < nt_window_transition_count(); ++i) {
            NtWindowTransitionInfo info;
            OK(nt_window_transition_info(i, &info));
            NtFrame *hidden = draw(info.name, 2030, o, 0), *last = draw(info.name, 2030, o, 1);
            CHECK(hidden && last);
            if (differ(hidden, empty)) { ++failures; fprintf(stderr, "%s %s: hidden draws\n", info.name, geometry_names[g]); }
            CHECK(differ(last, empty) > 50);
            /* In place at 1: the frame of the kind's dissolve, but for TEXEL's trimmed edges. */
            const size_t off = differ(last, dissolve[info.kind]);
            const bool trims = g == 2 && listed(info.name, trimmed);
            if (trims ? !off || off > 12 : off != 0) { ++failures; fprintf(stderr, "%s %s ends %zu cells from its dissolve\n", info.name, geometry_names[g], off); }
            settled += !off;
            /* Cells change during the run, except TEXEL's still four, which show at once. */
            size_t during = 0;
            for (double v = .2; v < .95; v += .2) {
                NtFrame *mid = draw(info.name, 2030, o, v);
                during += differ(mid, last) > 0 && differ(mid, empty) > 0;
                if (g == 2 && listed(info.name, still)) CHECK(differ(mid, last) == 0);
                nt_frame_destroy(mid);
            }
            const bool holds = g == 2 && listed(info.name, still);
            if (holds ? during != 0 : !during) { ++failures; fprintf(stderr, "%s %s: moved %zu of 4\n", info.name, geometry_names[g], during); }
            moving += during > 0;
            ++runs;
            nt_frame_destroy(hidden);
            nt_frame_destroy(last);
        }
        nt_frame_destroy(dissolve[0]);
        nt_frame_destroy(dissolve[1]);
    }
    nt_frame_destroy(empty);
    CHECK(runs == 129 && moving == 125 && settled == 118);
    printf("window transition: %zu runs (43 names x 3 geometries) draw nothing hidden; %zu move during the run (TEXEL holds 4 still); "
           "%zu end exactly on their dissolve, the other 11 (TEXEL) trim only edge texels\n", runs, moving, settled);
}

/* ---- parameters, pose and camera ---- */

#define S(bit) NT_WINDOW_TRANSITION_SET_##bit
static void parameters(void)
{
    const NtWindowTransitionOptions stock = {0}, texel = texel_window();
    NtWindowTransitionOptions o;
    size_t shown = 0, cases = 0;
#define SHOWS(name, assign, visibility) do { o = stock; assign; ++cases; const size_t n = changes(name, stock, o, visibility); \
        if (n) ++shown; else { ++failures; fprintf(stderr, "%s: %s changes nothing\n", name, #assign); } } while (0)
#define TEXEL_SHOWS(name, assign, visibility) do { o = texel; assign; ++cases; const size_t n = changes(name, texel, o, visibility); \
        if (n) ++shown; else { ++failures; fprintf(stderr, "%s texel: %s changes nothing\n", name, #assign); } } while (0)
    SHOWS("shard-burst", (o.set = S(SCATTER), o.scatter = 4), .5);
    SHOWS("elastic-pop", (o.set = S(OVERSHOOT), o.overshoot = 1.5), .3);
    SHOWS("ribbon-genie", (o.set = S(BEND), o.bend = -30), .5);
    SHOWS("lamp-genie", (o.set = S(ANCHOR_X), o.anchor_x = 1.5), .5);
    SHOWS("lamp-genie", (o.set = S(ANCHOR_Y), o.anchor_y = -1), .5);
    SHOWS("venetian", (o.folds = 3), .5);
    SHOWS("glass-dissolve", (o.set = S(ALPHA), o.alpha = .3), 1);
    SHOWS("glass-dissolve", (o.shape = NT_WINDOW_SHAPE_ELLIPSE), 1);
    SHOWS("glass-dissolve", (o.shape = NT_WINDOW_SHAPE_WAVE), 1);
    SHOWS("glass-dissolve", (o.width = 40, o.height = 10), 1);
    SHOWS("glass-dissolve", (o.position = (NtVec3){5, -3, 2}), 1);
    SHOWS("glass-dissolve", (o.yaw = 30, o.pitch = -10, o.roll = 8), 1);
    SHOWS("glass-dissolve", (o.camera = (NtWindowCamera){.position = {0, 12, 48}, .pitch = -9, .fov_degrees = 60}), 1);
    SHOWS("glass-dissolve", (o.camera = (NtWindowCamera){.fov_degrees = 80}), 1);
    SHOWS("glass-dissolve", (o.camera.projection = NT_WINDOW_PROJECTION_HORIZONTAL), 1);
    SHOWS("center-bloom", (o.geometry = NT_WINDOW_GEOMETRY_SOURCE), .5);
    SHOWS("glass-dissolve", (o.camera = (NtWindowCamera){.position = {0, 0, 40}, .fov_degrees = 60, .near_plane = 50}), 1);
    SHOWS("glass-dissolve", (o.camera = (NtWindowCamera){.position = {0, 0, 40}, .fov_degrees = 60, .far_plane = 30}), 1);
    SHOWS("glass-dissolve", (o.camera = (NtWindowCamera){.fov_degrees = 60, .position = {0, 0, 40}, .screen = {60, 20}}), 1);
    TEXEL_SHOWS("glass-dissolve", (o.fade = .4, o.set = S(FADE)), 1);
    TEXEL_SHOWS("glass-dissolve", (o.body = .5, o.set = S(BODY), o.header_rows = 2), 1);
    TEXEL_SHOWS("glass-dissolve", (o.shape = NT_WINDOW_SHAPE_CLOUD), 1);
    TEXEL_SHOWS("glass-dissolve", (o.shape = NT_WINDOW_SHAPE_POLYGON, o.polygon = (const NtPoint[]){{.5, 0}, {1, 1}, {0, 1}}, o.polygon_count = 3), 1);
    TEXEL_SHOWS("glass-dissolve", (o.clip = (NtCellRect){{0, 0}, {40, 30}}), 1);
    TEXEL_SHOWS("lamp-genie", (o.anchored = true, o.anchor = (NtPoint){10, 28}), .4);
    TEXEL_SHOWS("glass-dissolve", (o.camera.exact = true, o.yaw = 20), 1);
    /* The seed moves the scattered formulas and nothing else. */
    NtFrame *a = draw("shard-burst", 1, stock, .5), *b = draw("shard-burst", 2, stock, .5), *c = draw("glass-dissolve", 1, stock, .5),
            *d = draw("glass-dissolve", 2, stock, .5);
    CHECK(differ(a, b) > 0 && differ(c, d) == 0);
    nt_frame_destroy(a); nt_frame_destroy(b); nt_frame_destroy(c); nt_frame_destroy(d);
    /* An anchor moves only the genies. */
    o = texel;
    o.anchored = true;
    o.anchor = (NtPoint){10, 28};
    CHECK(changes("elastic-pop", texel, o, .4) == 0);
    /* Explicit stock values through `set` equal the stock. */
    o = stock;
    o.set = S(OVERSHOOT) | S(BEND) | S(SCATTER) | S(ANCHOR_X) | S(ANCHOR_Y) | S(ALPHA);
    o.overshoot = .18; o.bend = 9; o.scatter = 32; o.anchor_x = .5; o.anchor_y = 1.15; o.alpha = .8; o.folds = 6; o.width = 30; o.height = 14;
    CHECK(changes("shard-burst", stock, o, .5) == 0 && changes("lamp-genie", stock, o, .5) == 0);
    CHECK(shown == cases);
    printf("window transition: %zu parameter, pose and camera cases each change frames; set with stock values is the stock\n", cases);
#undef SHOWS
#undef TEXEL_SHOWS
}

/* ---- the callbacks, to wrap, and the formula alone ---- */

static unsigned wrapped;
static NtResult lifted(void *context, NtPoint uv, NtMeshVertex *out, bool *visible)
{
    const NtResult r = nt_window_transition_place(context, uv, out, visible);
    out->position.y -= 3;
    ++wrapped;
    return r;
}
static NtResult reddened(void *context, const NtMeshFragment *f, NtShadeCell *out, bool *keep)
{
    const NtResult r = nt_window_transition_shade(context, f, out, keep);
    out->style.background.red = 255;
    return r;
}

static NtFrame *wrapped_draw(NtMeshPlace place, NtMeshShade shade)
{
    NtFrame *f = draw("glass-dissolve", 2030, (NtWindowTransitionOptions){0}, 0), *tex = texture();
    NtWindowTransition *t;
    NtSurfaceView root;
    NtPanelMesh mesh;
    OK(nt_window_transition_create(NULL, "glass-dissolve", 2030, NULL, &t));
    OK(nt_window_transition_mesh(t, 1, tex, (NtCellRect){{0, 0}, {TW, TH}}, (NtCellRect){{0, 0}, screen}, &mesh));
    CHECK(mesh.place == nt_window_transition_place && mesh.shade == nt_window_transition_shade && mesh.place_context == t &&
          mesh.columns == 12 && mesh.rows == 8);
    if (place) mesh.place = place;
    if (shade) mesh.shade = shade;
    OK(nt_surface_root(f, &root));
    OK(nt_surface_project_meshes(&root, &mesh, 1, NULL));
    nt_window_transition_destroy(t);
    nt_frame_destroy(tex);
    return f;
}

static void hooks(void)
{
    NtFrame *stock = draw("glass-dissolve", 2030, (NtWindowTransitionOptions){0}, 1);
    NtFrame *same = wrapped_draw(NULL, NULL), *up = wrapped_draw(lifted, NULL), *red = wrapped_draw(NULL, reddened);
    CHECK(differ(stock, same) == 0 && differ(stock, up) > 0 && differ(stock, red) > 0 && wrapped > 0);
    nt_frame_destroy(stock); nt_frame_destroy(same); nt_frame_destroy(up); nt_frame_destroy(red);
    /* Grid sizes: SOURCE is 8 x max(12, 2 folds); shard-burst SOURCE is 6 x 4 with a seam. */
    NtWindowTransition *t;
    NtFrame *tex = texture();
    NtPanelMesh m;
    const NtCellRect region = {{0, 0}, {TW, TH}}, view = {{0, 0}, screen};
    const NtWindowTransitionOptions source = {.geometry = NT_WINDOW_GEOMETRY_SOURCE, .folds = 9};
    OK(nt_window_transition_create(NULL, "venetian", 1, &source, &t));
    OK(nt_window_transition_mesh(t, .5, tex, region, view, &m));
    CHECK(m.columns == 8 && m.rows == 18 && m.seam == 0);
    nt_window_transition_destroy(t);
    OK(nt_window_transition_create(NULL, "shard-burst", 1, &source, &t));
    OK(nt_window_transition_mesh(t, .5, tex, region, view, &m));
    CHECK(m.columns == 6 && m.rows == 4 && m.seam > 0);
    NtPanelSplat sp;
    CHECK(nt_window_transition_splat(t, .5, tex, region, view, &sp) == NT_RESULT_INVALID_ARGUMENT);
    nt_window_transition_destroy(t);
    /* The formula alone: in place at 1, scaled at .5, hidden at 0. */
    OK(nt_window_transition_create(NULL, "center-aperture", 1, NULL, &t));
    NtVec3 p;
    double opacity;
    bool visible;
    OK(nt_window_transition_point(t, (NtPoint){0, 0}, 1, (NtCellSize){0, 0}, &p, &opacity, &visible));
    CHECK(p.x == -15 && p.y == 7 && p.z == 0 && opacity == 1 && visible);
    OK(nt_window_transition_point(t, (NtPoint){0, 0}, .5, (NtCellSize){0, 0}, &p, &opacity, &visible));
    CHECK(p.x == -7.5 && p.y == 3.5 && opacity == 1);
    OK(nt_window_transition_point(t, (NtPoint){1, 1}, 0, (NtCellSize){0, 0}, &p, &opacity, &visible));
    CHECK(opacity == 0);
    CHECK(nt_window_transition_point(t, (NtPoint){0, 0}, 1.5, (NtCellSize){0, 0}, &p, &opacity, &visible) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_window_transition_contains(t, .01, .01) && !nt_window_transition_contains(t, 1.2, .5));
    CHECK(nt_window_transition_splat(t, .5, tex, region, view, &sp) == NT_RESULT_INVALID_ARGUMENT);
    nt_window_transition_destroy(t);
    const NtWindowTransitionOptions ellipse = {.shape = NT_WINDOW_SHAPE_ELLIPSE};
    OK(nt_window_transition_create(NULL, "glass-dissolve", 1, &ellipse, &t));
    CHECK(nt_window_transition_contains(t, .5, .5) && !nt_window_transition_contains(t, .02, .02));
    nt_window_transition_destroy(t);
    NtWindowTransitionOptions texel = texel_window();
    OK(nt_window_transition_create(NULL, "rail-left", 1, &texel, &t));
    /* Half in: texels slide right by half the width, and those left of the edge are dropped. */
    OK(nt_window_transition_point(t, (NtPoint){20.5, 2.5}, .5, (NtCellSize){TW, TH}, &p, &opacity, &visible));
    CHECK(visible && p.x == 20.5 - TW * .5 && p.y == 2.5 && opacity == 1);
    OK(nt_window_transition_point(t, (NtPoint){3.5, 2.5}, .5, (NtCellSize){TW, TH}, &p, &opacity, &visible));
    CHECK(!visible);
    CHECK(nt_window_transition_mesh(t, .5, tex, region, view, &m) == NT_RESULT_INVALID_ARGUMENT);
    nt_window_transition_destroy(t);
    texel.shape = NT_WINDOW_SHAPE_POLYGON;
    texel.polygon = (const NtPoint[]){{0, 0}, {1, 0}, {0, 1}};
    texel.polygon_count = 3;
    OK(nt_window_transition_create(NULL, "glass-dissolve", 1, &texel, &t));
    CHECK(nt_window_transition_contains(t, .2, .2) && !nt_window_transition_contains(t, .8, .8));
    nt_window_transition_destroy(t);
    nt_frame_destroy(tex);
    printf("window transition: the place and shade wrap, grids size by geometry, and the formula and outline answer alone\n");
}

/* ---- refusals ---- */

static NtResult made(const char *name, const NtWindowTransitionOptions *o)
{
    NtWindowTransition *t = (NtWindowTransition *)&t;
    const NtResult r = nt_window_transition_create(NULL, name, 1, o, &t);
    if (r) CHECK(t == NULL);
    nt_window_transition_destroy(r ? NULL : t);
    return r;
}

static void refusals(void)
{
    NtWindowTransitionOptions o;
    CHECK(made("nope", NULL) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(made(NULL, NULL) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(made("lamp-genie", NULL) == NT_RESULT_OK);
#define REFUSED(assign, expected) do { o = (NtWindowTransitionOptions){0}; assign; CHECK(made("lamp-genie", &o) == (expected)); } while (0)
    REFUSED((o.set = S(OVERSHOOT), o.overshoot = 3.5), NT_RESULT_OUT_OF_RANGE);
    REFUSED((o.set = S(BEND), o.bend = -101), NT_RESULT_OUT_OF_RANGE);
    REFUSED((o.set = S(SCATTER), o.scatter = 501), NT_RESULT_OUT_OF_RANGE);
    REFUSED((o.set = S(ANCHOR_X), o.anchor_x = 11), NT_RESULT_OUT_OF_RANGE);
    REFUSED((o.set = S(ANCHOR_Y), o.anchor_y = NAN), NT_RESULT_OUT_OF_RANGE);
    REFUSED((o.set = S(ALPHA), o.alpha = 1.5), NT_RESULT_OUT_OF_RANGE);
    REFUSED((o.set = S(FADE), o.fade = -.1), NT_RESULT_OUT_OF_RANGE);
    REFUSED((o.set = S(BODY), o.body = 2), NT_RESULT_OUT_OF_RANGE);
    REFUSED((o.set = 1u << 12), NT_RESULT_INVALID_ARGUMENT);
    REFUSED((o.folds = 65), NT_RESULT_OUT_OF_RANGE);
    REFUSED((o.width = -1), NT_RESULT_OUT_OF_RANGE);
    REFUSED((o.height = INFINITY), NT_RESULT_OUT_OF_RANGE);
    REFUSED((o.header_rows = 5000), NT_RESULT_OUT_OF_RANGE);
    REFUSED((o.geometry = (NtWindowGeometry)3), NT_RESULT_INVALID_ARGUMENT);
    REFUSED((o.shape = NT_WINDOW_SHAPE_CLOUD), NT_RESULT_INVALID_ARGUMENT);
    REFUSED((o.shape = (NtWindowShape)12, o.geometry = NT_WINDOW_GEOMETRY_TEXEL), NT_RESULT_INVALID_ARGUMENT);
    REFUSED((o.shape = NT_WINDOW_SHAPE_POLYGON, o.geometry = NT_WINDOW_GEOMETRY_TEXEL, o.polygon_count = 2,
             o.polygon = (const NtPoint[]){{0, 0}, {1, 1}}), NT_RESULT_INVALID_ARGUMENT);
    REFUSED((o.shape = NT_WINDOW_SHAPE_POLYGON, o.geometry = NT_WINDOW_GEOMETRY_TEXEL, o.polygon_count = 3), NT_RESULT_INVALID_ARGUMENT);
    REFUSED((o.shape = NT_WINDOW_SHAPE_POLYGON, o.geometry = NT_WINDOW_GEOMETRY_TEXEL, o.polygon_count = 3,
             o.polygon = (const NtPoint[]){{0, 0}, {1, NAN}, {0, 1}}), NT_RESULT_OUT_OF_RANGE);
    REFUSED((o.camera.projection = (NtWindowProjection)2), NT_RESULT_INVALID_ARGUMENT);
    REFUSED((o.camera.fov_degrees = 180), NT_RESULT_OUT_OF_RANGE);
    REFUSED((o.camera.fov_degrees = 60, o.camera.near_plane = 10, o.camera.far_plane = 5), NT_RESULT_OUT_OF_RANGE);
    REFUSED((o.camera.fov_degrees = 60, o.camera.near_plane = -1), NT_RESULT_OUT_OF_RANGE);
    REFUSED((o.yaw = NAN), NT_RESULT_OUT_OF_RANGE);
    REFUSED((o.position.z = INFINITY), NT_RESULT_OUT_OF_RANGE);
#undef REFUSED
    CHECK(nt_window_transition_create(NULL, "lamp-genie", 1, NULL, NULL) == NT_RESULT_INVALID_ARGUMENT);
    const NtAllocator half = {.allocate = NULL, .release = NULL, .context = NULL};
    NtWindowTransition *t;
    CHECK(nt_window_transition_create(&half, "lamp-genie", 1, NULL, &t) == NT_RESULT_INVALID_ARGUMENT);
    OK(nt_window_transition_create(NULL, "lamp-genie", 1, NULL, &t));
    NtFrame *tex = texture();
    NtPanelMesh m;
    CHECK(nt_window_transition_mesh(t, NAN, tex, (NtCellRect){{0, 0}, {TW, TH}}, (NtCellRect){{0, 0}, screen}, &m) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_window_transition_mesh(t, -.1, tex, (NtCellRect){{0, 0}, {TW, TH}}, (NtCellRect){{0, 0}, screen}, &m) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_window_transition_mesh(t, .5, NULL, (NtCellRect){{0, 0}, {TW, TH}}, (NtCellRect){{0, 0}, screen}, &m) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_window_transition_mesh(NULL, .5, tex, (NtCellRect){{0, 0}, {TW, TH}}, (NtCellRect){{0, 0}, screen}, &m) == NT_RESULT_INVALID_ARGUMENT);
    nt_window_transition_destroy(t);
    nt_window_transition_destroy(NULL);
    nt_frame_destroy(tex);
    printf("window transition: unknown names, out-of-range and non-finite options, and wrong programs are refused\n");
}

/* ---- the scene field ---- */

static NtResult command(NtScene *scene, const char *json) { return nt_scene_command(scene, (NtByteView){json, strlen(json)}); }

static char *texture_json(void)
{
    const size_t capacity = TW * TH * 40 + 256;
    char *doc = malloc(capacity);
    size_t n = (size_t)snprintf(doc, capacity, "{\"op\":\"frame\",\"id\":\"tex\",\"size\":{\"columns\":%d,\"rows\":%d},\"cells\":[", TW, TH);
    for (int i = 0; i < TW * TH; ++i)
        n += (size_t)snprintf(doc + n, capacity - n, "%s[%u,%u,%u]", i ? "," : "", texel_glyph(i % TW, i / TW), texel_ink(i % TW, i / TW), texel_paper(i % TW, i / TW));
    strcpy(doc + n, "]}");
    return doc;
}

static NtScene *scene_with(const char *name, const char *options)
{
    NtScene *scene;
    if (nt_scene_create(NULL, NULL, &scene) || nt_scene_register_stock(scene)) return NULL;
    char *tex = texture_json(), doc[2048];
    snprintf(doc, sizeof doc,
             "[{\"op\":\"panel\",\"id\":\"screen\",\"fill\":\"#101319\"},"
             "{\"op\":\"panel-mesh\",\"id\":\"w\",\"parent\":\"screen\",\"clock\":{\"expression\":{\"time\":\"us\"}},"
             "\"meshes\":[{\"source\":\"tex\",\"region\":{\"x\":0,\"y\":0,\"columns\":%d,\"rows\":%d},"
             "\"viewport\":{\"x\":0,\"y\":0,\"columns\":80,\"rows\":30},\"owner\":1,\"transition\":\"%s\",\"transitionOptions\":{%s}}]}]",
             TW, TH, name, options);
    if (command(scene, tex) || command(scene, doc)) {
        fprintf(stderr, "scene refused %s {%s}: %s\n", name, options, nt_scene_error(scene));
        nt_scene_destroy(scene);
        free(tex);
        return NULL;
    }
    free(tex);
    return scene;
}

/* The same in C: a panel holding a mesh view of the transition's mesh. */
static NtFrame *tree_draw(const char *name, uint32_t seed, NtWindowTransitionOptions o, double visibility)
{
    NtTree *tree;
    NtNodeId panel, view;
    NtWindowTransition *t;
    NtFrame *tex = texture(), *out = NULL;
    NtPanelMesh mesh;
    const NtMountOptions plain = {.enabled = true, .focusable = false, .hit_testable = false};
    const NtPanelOptions fill = {.fill = backdrop};
    if (nt_window_transition_create(NULL, name, seed, &o, &t)) { nt_frame_destroy(tex); return NULL; }
    NtResult r = nt_window_transition_mesh(t, visibility, tex, (NtCellRect){{0, 0}, {TW, TH}}, (NtCellRect){{0, 0}, screen}, &mesh);
    const NtMeshViewOptions options = {.meshes = &mesh, .count = 1};
    if (!r) r = nt_tree_create(NULL, &tree);
    if (!r) {
        r = nt_panel_mount(tree, (NtNodeId){0}, plain, &fill, &panel);
        if (!r) r = nt_mesh_view_mount(tree, panel, plain, &options, &view);
        if (!r) r = nt_tree_tick(tree, 0, NT_MOTION_FULL);
        if (!r) r = nt_tree_publish(tree, screen);
        if (!r) {
            const NtFrame *f = nt_tree_frame(tree);
            NtSurfaceView root;
            const NtSurfaceLayer copy = {.source = f, .region = {{0, 0}, screen}, .opacity = 1};
            if (!nt_frame_create(NULL, screen, &out) && (nt_surface_root(out, &root) || nt_surface_compose(&root, &copy, 1))) {
                nt_frame_destroy(out);
                out = NULL;
            }
        }
        nt_tree_destroy(tree);
    }
    nt_window_transition_destroy(t);
    nt_frame_destroy(tex);
    return out;
}

static double eased(NtTimeUs time, double duration, bool exit)
{
    if (duration < 0) time %= 600000, duration = 1e6;   /* repeatUs 600000 */
    const double p = time / duration > 1 ? 1 : time / duration, e = p * p * (3 - 2 * p);
    return exit ? 1 - e : e;
}

static void scene_field(void)
{
    static const struct { const char *name, *json; uint32_t seed; double duration; bool exit, held; double visibility; NtWindowTransitionOptions c; } cases[] = {
        {"vortex-fold", "", 2030, 1e6, false, false, 0, {0}},
        {"shard-burst", "\"seed\":77", 77, 1e6, false, false, 0, {0}},
        {"center-bloom", "\"geometry\":\"source\"", 2030, 1e6, false, false, 0, {.geometry = NT_WINDOW_GEOMETRY_SOURCE}},
        {"lamp-genie", "\"phase\":\"exit\"", 2030, 1e6, true, false, 0, {0}},
        {"lamp-genie", "\"durationUs\":400000", 2030, 4e5, false, false, 0, {0}},
        {"lamp-genie", "\"visibility\":0.35", 2030, 1e6, false, true, .35, {0}},
        {"lamp-genie", "\"repeatUs\":600000", 2030, 1e6, false, false, -1, {0}},
        {"glass-dissolve", "\"shape\":\"petal\"", 2030, 1e6, false, false, 0, {.shape = NT_WINDOW_SHAPE_PETAL}},
        {"glass-dissolve", "\"width\":44,\"height\":9", 2030, 1e6, false, false, 0, {.width = 44, .height = 9}},
        {"elastic-pop", "\"overshoot\":1.2", 2030, 1e6, false, false, 0, {.set = S(OVERSHOOT), .overshoot = 1.2}},
        {"ribbon-genie", "\"bend\":-25", 2030, 1e6, false, false, 0, {.set = S(BEND), .bend = -25}},
        {"fragment-scatter", "\"scatter\":0", 2030, 1e6, false, false, 0, {.set = S(SCATTER)}},
        {"lamp-genie", "\"anchorX\":1.4", 2030, 1e6, false, false, 0, {.set = S(ANCHOR_X), .anchor_x = 1.4}},
        {"lamp-genie", "\"anchorY\":-0.5", 2030, 1e6, false, false, 0, {.set = S(ANCHOR_Y), .anchor_y = -.5}},
        {"concertina", "\"folds\":11", 2030, 1e6, false, false, 0, {.folds = 11}},
        {"glass-dissolve", "\"alpha\":0.4", 2030, 1e6, false, false, 0, {.set = S(ALPHA), .alpha = .4}},
        {"glass-dissolve", "\"position\":[6,2,-4],\"yaw\":25,\"pitch\":-10,\"roll\":5", 2030, 1e6, false, false, 0,
         {.position = {6, 2, -4}, .yaw = 25, .pitch = -10, .roll = 5}},
        {"glass-dissolve", "\"camera\":{\"position\":[0,12,48],\"pitch\":-9}", 2030, 1e6, false, false, 0,
         {.camera = {.position = {0, 12, 48}, .pitch = -9, .fov_degrees = 60}}},
        {"glass-dissolve", "\"camera\":{\"yaw\":8,\"roll\":4,\"fov\":75,\"near\":0.5,\"far\":200}", 2030, 1e6, false, false, 0,
         {.camera = {.position = {0, 0, 40}, .yaw = 8, .roll = 4, .fov_degrees = 75, .near_plane = .5, .far_plane = 200}}},
        {"glass-dissolve", "\"camera\":{\"projection\":\"horizontal\",\"exact\":true}", 2030, 1e6, false, false, 0,
         {.camera = {.position = {0, 0, 40}, .fov_degrees = 60, .projection = NT_WINDOW_PROJECTION_HORIZONTAL, .exact = true}}},
        {"glass-dissolve", "\"camera\":{\"screen\":{\"columns\":60,\"rows\":24}}", 2030, 1e6, false, false, 0,
         {.camera = {.position = {0, 0, 40}, .fov_degrees = 60, .screen = {60, 24}}}},
    };
    const size_t count = sizeof cases / sizeof *cases;
    const NtTimeUs times[] = {0, 150000, 400000, 700000, 1000000, 1600000};
    const size_t steps = sizeof times / sizeof *times;
    size_t frames = 0, shown = 0;
    for (size_t k = 0; k < count; ++k) {
        /* The option shows: the C frames with it differ from stock at some time. */
        const bool repeats = cases[k].visibility < 0;
        bool visible = !cases[k].json[0];
        for (size_t t = 0; t < steps && !visible; ++t) {
            NtFrame *a = tree_draw(cases[k].name, 2030, (NtWindowTransitionOptions){0}, eased(times[t], 1e6, false));
            NtFrame *b = tree_draw(cases[k].name, cases[k].seed, cases[k].c,
                                   cases[k].held ? cases[k].visibility : eased(times[t], repeats ? -1 : cases[k].duration, cases[k].exit));
            visible = differ(a, b) > 0;
            nt_frame_destroy(a);
            nt_frame_destroy(b);
        }
        if (!visible) { ++failures; fprintf(stderr, "scene case %s {%s}: the option changes nothing\n", cases[k].name, cases[k].json); }
        shown += visible;
        NtScene *scene = scene_with(cases[k].name, cases[k].json);
        CHECK(scene != NULL);
        if (!scene) continue;
        for (size_t t = 0; t < steps; ++t) {
            const NtFrame *view;
            const double v = cases[k].held ? cases[k].visibility : eased(times[t], repeats ? -1 : cases[k].duration, cases[k].exit);
            NtFrame *c = tree_draw(cases[k].name, cases[k].seed, cases[k].c, v);
            const size_t n = nt_scene_advance(scene, times[t], NT_MOTION_FULL) || nt_scene_render(scene, screen, &view) || !c ? SIZE_MAX : differ(view, c);
            if (n) { ++failures; fprintf(stderr, "scene %s {%s} at %llu: %zu cells differ from the C call\n", cases[k].name, cases[k].json, (unsigned long long)times[t], n); }
            frames += !n;
            nt_frame_destroy(c);
        }
        nt_scene_destroy(scene);
    }
    CHECK(frames == count * steps && shown == count);
    /* Refusals: an unknown name, an option out of range, transition with formula, options without transition, neither. */
    NtScene *scene;
    OK(nt_scene_create(NULL, NULL, &scene));
    OK(nt_scene_register_stock(scene));
    char *tex = texture_json();
    OK(command(scene, tex));
    free(tex);
    static const char *const bad[] = {
        "\"transition\":\"no-such\"",
        "\"transition\":\"lamp-genie\",\"transitionOptions\":{\"overshoot\":4}",
        "\"transition\":\"lamp-genie\",\"transitionOptions\":{\"folds\":65}",
        "\"transition\":\"lamp-genie\",\"transitionOptions\":{\"camera\":{\"fov\":180}}",
        "\"transition\":\"lamp-genie\",\"transitionOptions\":{\"camera\":{\"near\":10,\"far\":5}}",
        "\"transition\":\"lamp-genie\",\"formula\":{\"callback\":\"nope\"}",
        "\"transitionOptions\":{\"seed\":1}",
        "\"owner\":1",
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i) {
        char doc[512];
        snprintf(doc, sizeof doc, "{\"op\":\"panel-mesh\",\"id\":\"m\",\"meshes\":[{\"source\":\"tex\",%s}]}", bad[i]);
        if (command(scene, doc) == NT_RESULT_OK) { ++failures; fprintf(stderr, "scene accepted %s\n", bad[i]); }
    }
    OK(command(scene, "{\"op\":\"panel-mesh\",\"id\":\"m\",\"meshes\":[{\"source\":\"tex\",\"transition\":\"lamp-genie\"}]}"));
    /* A failed update keeps drawing the transition it had, from the memory
     * kept for that realization; a valid one then takes effect. */
    OK(command(scene, "{\"op\":\"panel-mesh\",\"id\":\"m\",\"meshes\":[{\"source\":\"tex\",\"viewport\":{\"x\":0,\"y\":0,\"columns\":80,\"rows\":30},"
                      "\"region\":{\"x\":0,\"y\":0,\"columns\":24,\"rows\":10},\"transition\":\"lamp-genie\",\"transitionOptions\":{\"visibility\":0.5}}]}"));
    const NtFrame *seen;
    NtFrame *before = NULL;
    OK(nt_scene_render(scene, screen, &seen));
    OK(nt_frame_create(NULL, screen, &before));
    NtSurfaceView copy_root;
    const NtSurfaceLayer copy = {.source = seen, .region = {{0, 0}, screen}, .opacity = 1};
    OK(nt_surface_root(before, &copy_root));
    OK(nt_surface_compose(&copy_root, &copy, 1));
    CHECK(command(scene, "{\"op\":\"panel-mesh\",\"id\":\"m\",\"meshes\":[{\"source\":\"tex\",\"viewport\":{\"x\":0,\"y\":0,\"columns\":80,\"rows\":30},"
                         "\"region\":{\"x\":0,\"y\":0,\"columns\":24,\"rows\":10},\"transition\":\"lamp-genie\","
                         "\"transitionOptions\":{\"visibility\":0.5,\"overshoot\":4}}]}") != NT_RESULT_OK);
    OK(nt_scene_render(scene, screen, &seen));
    CHECK(differ(seen, before) == 0 && differ(seen, before) != SIZE_MAX);
    OK(command(scene, "{\"op\":\"panel-mesh\",\"id\":\"m\",\"meshes\":[{\"source\":\"tex\",\"viewport\":{\"x\":0,\"y\":0,\"columns\":80,\"rows\":30},"
                      "\"region\":{\"x\":0,\"y\":0,\"columns\":24,\"rows\":10},\"transition\":\"lamp-genie\",\"transitionOptions\":{\"visibility\":0.8}}]}"));
    OK(nt_scene_render(scene, screen, &seen));
    CHECK(differ(seen, before) > 0);
    nt_frame_destroy(before);
    /* The help lists every name, in the SDK's order. */
    NtJsonWriter *writer;
    OK(nt_json_writer_create(NULL, 0, &writer));
    OK(nt_scene_help(scene, writer));
    const NtByteView help = nt_json_writer_view(writer);
    char *text = malloc(help.count + 1);
    memcpy(text, help.data, help.count);
    text[help.count] = 0;
    const char *choices = strstr(text, "\"glass-dissolve\",\"elastic-pop\"");
    CHECK(choices != NULL);
    for (size_t i = 0; choices && i < nt_window_transition_count(); ++i) {
        NtWindowTransitionInfo info;
        OK(nt_window_transition_info(i, &info));
        const size_t n = strlen(info.name);
        CHECK(choices[0] == '"' && !strncmp(choices + 1, info.name, n) && choices[n + 1] == '"');
        choices += n + 2 + (choices[n + 2] == ',');
    }
    free(text);
    nt_json_writer_destroy(writer);
    nt_scene_destroy(scene);
    printf("window transition: the scene field draws the C call's frames (%zu of %zu, %zu cases, each option shown), refuses bad input, "
           "and help lists all 43 names in order\n", frames, count * steps, count);
}
#undef S

int main(void)
{
    enumeration();
    runs();
    parameters();
    hooks();
    refusals();
    scene_field();
    if (failures) fprintf(stderr, "%d failures\n", failures);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
