/* The window-catalog example's formulas, compiled from its own source
 * (main.c, with its entry point renamed): the transition placement and
 * blend of a panel mesh, and the glass of an interface panel.
 *
 * "window-transition" provides a panel-mesh's place and shade. Params:
 * transition (a name), source (bool: the source-profile mesh), enter
 * (bool), scene (axis, posed or pair) and window (moving or still). The
 * time comes from the element's clock field, in microseconds, as the
 * example takes it from its command line.
 * "window-glass" is a cell shade. Params: color, alpha, lines (up to four
 * strings), ink (one colour per line) and indent.
 * "window-glass-content" is a panel-content provider (the content op): the
 * dock tab glass of the example, over what lies beneath.
 *
 * "window-scene" is a paint hook drawing generated windows over what is
 * beneath the node, as the original's window pass does: the windows in
 * the order given (far to near) into one depth buffer, the dock, then the
 * theatre toolbar. Params: camera {position, yaw, pitch, roll, fov, near,
 * far}; promptTop; windows [{effect, shape, width, height, overshoot,
 * bend, scatter, anchorX, anchorY, folds, seed, position, yaw, pitch,
 * roll, opacity, visibility and maximize as [from, to, durationUs, atUs]
 * (smoothstep on the paint clock), title, text, label, accentHue, palette
 * {colors, stopWidths, background, ink, lightness, chroma, brightness,
 * hueOffset, feather, textLightness, textChroma, lockLightness},
 * waveform (128)}]; dock (titles) and dockPage; toolbar {left, custom,
 * order (four of close minimize maximize background as 0..3), glyphs
 * (four scalars), width, height, columns}.
 * An Atelier window is {atelier: true, id, effect, shape, width, height,
 * overshoot, bend, scatter, seed, position, yaw, pitch, roll, alpha,
 * order, visibility, maximize, fade and body tweens, title, selected,
 * chrome {profile, left, order, glyphs, toolWidth, toolHeight, colors},
 * palette, polygon ([u, v] points), windows, index}; it sorts by -z.
 * application {style, sampling, gradientScreens, gradientAngle,
 * gradientSpeed, gradientPhase, pivotX, pivotY, axisPitch, rotationSpeed,
 * secondAxisSpeed, starDensity, starGlyphs, fps, atUs, motionMs, palette,
 * draft, tabs [{title, mode, selected}]} draws the Spatial Atelier around
 * the windows, whose tweens then run on the application clock. */
#include "streams.h"

#define main window_catalog_main
#include "../../window-catalog/main.c"
#undef main

#include "../../window-catalog/application.h"

#include <float.h>

typedef struct Transition { Camera view; Placed placed; bool hidden; } Transition;

static NtResult hidden_place(void *context, NtPoint uv, NtMeshVertex *out, bool *visible)
{
    (void)context; (void)uv; (void)out;
    *visible = false;
    return NT_RESULT_OK;
}

static NtResult fill_mesh(void *instance, void *record)
{
    Transition *t = instance;
    NtPanelMesh *mesh = record;
    mesh->place = t->hidden ? hidden_place : place;
    mesh->place_context = &t->placed;
    mesh->shade = shade;
    mesh->shade_context = &t->placed;
    return NT_RESULT_OK;
}

static bool param_flag(const NtJson *params, uint32_t at, const char *name)
{
    const uint32_t field = nt_json_field(params, at, name);
    return field != NT_JSON_NONE && nt_json_token(params, field)->type == NT_JSON_TRUE;
}

static NtResult make_transition(void *user, const NtSceneArgs *element, const NtJson *params, uint32_t at, void **instance)
{
    (void)user;
    char name[64], which[16], scene_name[16];
    if (!params) return NT_RESULT_INVALID_ARGUMENT;
    const TransitionInfo *info = transition_find(param_text(params, at, "transition", name, sizeof name));
    const bool source = param_flag(params, at, "source"), enter = param_flag(params, at, "enter");
    param_text(params, at, "scene", scene_name, sizeof scene_name);
    const Scene *scene = NULL;
    for (size_t i = 0; i < sizeof(scenes) / sizeof(*scenes); ++i) if (!strcmp(scene_name, scenes[i].name)) scene = &scenes[i];
    if (!info || !scene) return NT_RESULT_INVALID_ARGUMENT;
    const bool still = !strcmp(param_text(params, at, "window", which, sizeof which), "still");
    const double t = old_clamp(nt_scene_number(nt_scene_get(element, "clock")) / 1e6, 0, 1), eased = t * t * (3 - 2 * t);
    const double visibility = enter ? eased : 1 - eased;
    Transition *x = calloc(1, sizeof *x);
    if (!x) return NT_RESULT_ALLOCATION_FAILED;
    x->view = camera(scene->camera, 0, scene->camera_pitch, 0, 60, SCREEN_W, SCREEN_H);
    x->placed = still ? placed_window(transition_find("glass-dissolve"), source, 1, scene->second_window, scene->second_yaw,
                                      scene->second_pitch, scene->second_roll, &x->view)
                      : placed_window(info, source, visibility, scene->window, scene->yaw, scene->pitch, scene->roll, &x->view);
    x->placed.camera = &x->view;
    /* The example leaves a nearly invisible moving window out of the batch. */
    x->hidden = !still && visibility < .001;
    *instance = x;
    return NT_RESULT_OK;
}

typedef struct GlassPanel { Glass glass; char lines[4][128]; } GlassPanel;

static NtResult make_glass(void *user, const NtSceneArgs *element, const NtJson *params, uint32_t at, void **instance)
{
    (void)user; (void)element;
    if (!params) return NT_RESULT_INVALID_ARGUMENT;
    GlassPanel *g = calloc(1, sizeof *g);
    if (!g) return NT_RESULT_ALLOCATION_FAILED;
    double v;
    if (param_number(params, at, "color", &v)) g->glass.color = (uint32_t)v;
    if (param_number(params, at, "alpha", &v)) g->glass.alpha = v;
    if (param_number(params, at, "indent", &v)) g->glass.indent = (int32_t)v;
    const uint32_t lines = nt_json_field(params, at, "lines"), ink = nt_json_field(params, at, "ink");
    int k = 0;
    for (uint32_t i = lines != NT_JSON_NONE ? nt_json_first(params, lines) : NT_JSON_NONE; i != NT_JSON_NONE && k < 4;
         i = nt_json_after(params, lines, i), k++) {
        nt_json_string(params, i, g->lines[k], sizeof g->lines[k], NULL);
        g->glass.lines[k] = g->lines[k];
    }
    k = 0;
    for (uint32_t i = ink != NT_JSON_NONE ? nt_json_first(params, ink) : NT_JSON_NONE; i != NT_JSON_NONE && k < 4;
         i = nt_json_after(params, ink, i), k++)
        g->glass.ink[k] = (uint32_t)nt_json_token(params, i)->number;
    *instance = g;
    return NT_RESULT_OK;
}

static void release(void *user, void *instance) { (void)user; free(instance); }

/* The catalogue's dock tab glass, as caller-drawn content. */
static Glass dock_glass = {.color = 0x1b2830u, .alpha = .95, .lines = {"", "F6: full reader"}, .ink = {0xbad9cdu, 0x8ba5b0u}, .indent = 1};

static NtResult paint_glass_content(const void *context, NtPaintContext *paint, NtCellSize assigned)
{
    return nt_paint_shade(paint, (NtCellRect){{0, 0}, assigned}, glass, (void *)context);
}

static const NtPanelContentProvider *glass_content(void *user, const char *element)
{
    (void)user; (void)element;
    static NtPanelContentProvider provider;
    provider = (NtPanelContentProvider){.context = &dock_glass, .preferred = {18, 2}, .paint = paint_glass_content};
    return &provider;
}
/* ---- window-scene ---- */

typedef struct Tween { double from, to, duration_us, at_us; } Tween;

typedef struct SceneWindow {
    ContentWindow content;
    bool atelier;
    AtelierWindow studio;
    AtelierChrome chrome;
    Tween fade, body;
    double polygon[32][2];
    const TransitionInfo *effect;
    Tween visibility, maximize;
    double order, depth;
    bool undrawn;
    char *title, *text, *label;
    Palette palette;
    double waveform[128];
} SceneWindow;

typedef struct WindowScene {
    ContentCamera camera;
    bool exact, application;
    Application app;
    Palette app_palette;
    double app_at_us, app_motion_ms, nova_regularity;
    uint32_t star_glyphs[64];
    char *draft;
    ApplicationTab *tabs;
    int32_t prompt_top;
    SceneWindow *windows;
    size_t count;
    char **dock;
    size_t docked;
    int dock_page;
    NtTree *toolbar;
    double *depth;
    size_t depth_count;
} WindowScene;

/* The original tweens: smoothstep of the elapsed fraction, whole at once
 * when the duration is zero. */
static double tween_at(const Tween *t, NtTimeUs now)
{
    const double elapsed = (double)now >= t->at_us ? (double)now - t->at_us : 0;
    const double p = t->duration_us ? old_clamp(elapsed / t->duration_us, 0, 1) : 1;
    return t->from + (t->to - t->from) * (p * p * (3 - 2 * p));
}

static double json_number(const NtJson *j, uint32_t at, const char *name, double fallback)
{
    const uint32_t f = at == NT_JSON_NONE ? NT_JSON_NONE : nt_json_field(j, at, name);
    return f != NT_JSON_NONE && nt_json_token(j, f)->type == NT_JSON_NUMBER ? nt_json_token(j, f)->number : fallback;
}

static bool json_flag(const NtJson *j, uint32_t at, const char *name)
{
    const uint32_t f = at == NT_JSON_NONE ? NT_JSON_NONE : nt_json_field(j, at, name);
    return f != NT_JSON_NONE && nt_json_token(j, f)->type == NT_JSON_TRUE;
}

static size_t json_numbers(const NtJson *j, uint32_t at, const char *name, double *out, size_t capacity)
{
    const uint32_t f = at == NT_JSON_NONE ? NT_JSON_NONE : nt_json_field(j, at, name);
    size_t n = 0;
    if (f == NT_JSON_NONE || nt_json_token(j, f)->type != NT_JSON_ARRAY) return 0;
    for (uint32_t i = nt_json_first(j, f); i != NT_JSON_NONE && n < capacity; i = nt_json_after(j, f, i))
        out[n++] = nt_json_token(j, i)->number;
    return n;
}

static char *json_text(const NtJson *j, uint32_t token)
{
    /* Decoded text is never longer than its JSON span. */
    const size_t n = token != NT_JSON_NONE ? nt_json_span(j, token).count : 0;
    char *s = malloc(n + 1);
    if (!s) return NULL;
    s[0] = 0;
    if (token != NT_JSON_NONE) nt_json_string(j, token, s, n + 1, NULL);
    return s;
}

static char *json_dup(const NtJson *j, uint32_t at, const char *name)
{
    return json_text(j, at == NT_JSON_NONE ? NT_JSON_NONE : nt_json_field(j, at, name));
}

static Tween json_tween(const NtJson *j, uint32_t at, const char *name, double fallback)
{
    double v[4] = {fallback, fallback, 0, 0};
    json_numbers(j, at, name, v, 4);
    return (Tween){v[0], v[1], v[2], v[3]};
}

static void scene_free(WindowScene *s)
{
    for (size_t i = 0; i < s->count; i++) { free(s->windows[i].title); free(s->windows[i].text); free(s->windows[i].label); }
    for (size_t i = 0; i < s->docked; i++) free(s->dock[i]);
    for (size_t i = 0; i < s->app.tab_count; i++) free((char *)s->tabs[i].title);
    free(s->tabs);
    free(s->draft);
    free(s->windows);
    free(s->dock);
    free(s->depth);
    if (s->toolbar) nt_tree_destroy(s->toolbar);
    free(s);
}

static void release_scene(void *user, void *instance) { (void)user; scene_free(instance); }

static PaletteConfig read_palette(const NtJson *j, uint32_t p)
{
    PaletteConfig config = palette_defaults();
    if (p == NT_JSON_NONE) return config;
    double v[32];
    const size_t n = json_numbers(j, p, "colors", v, 32);
    if (n) { config.count = (uint32_t)n; for (size_t k = 0; k < n; k++) config.colors[k] = (uint32_t)v[k]; }
    if (nt_json_field(j, p, "stopWidths") != NT_JSON_NONE)
        config.weight_count = (uint32_t)json_numbers(j, p, "stopWidths", config.weights, 32);
    config.background = (uint32_t)json_number(j, p, "background", config.background);
    config.ink = (uint32_t)json_number(j, p, "ink", config.ink);
    config.lightness = json_number(j, p, "lightness", config.lightness);
    config.chroma = json_number(j, p, "chroma", config.chroma);
    config.brightness = json_number(j, p, "brightness", config.brightness);
    config.hue_offset = json_number(j, p, "hueOffset", config.hue_offset);
    config.feather = json_number(j, p, "feather", config.feather);
    config.text_lightness = json_number(j, p, "textLightness", config.text_lightness);
    config.text_chroma = json_number(j, p, "textChroma", config.text_chroma);
    if (nt_json_field(j, p, "lockLightness") != NT_JSON_NONE) config.lock_lightness = json_flag(j, p, "lockLightness");
    return config;
}

static NtResult read_atelier(const NtJson *j, uint32_t at, SceneWindow *w)
{
    const PaletteConfig config = read_palette(j, nt_json_field(j, at, "palette"));
    palette_prepare(&config, &w->palette);
    w->fade = json_tween(j, at, "fade", 1);
    w->body = json_tween(j, at, "body", 1);
    w->maximize = json_tween(j, at, "maximize", 0);
    w->order = json_number(j, at, "order", 0);
    w->title = json_dup(j, at, "title");
    if (!w->title) return NT_RESULT_ALLOCATION_FAILED;
    const uint32_t chrome = nt_json_field(j, at, "chrome");
    double order[4] = {0, 1, 2, 3}, glyphs[4] = {0x2013, 0x25a1, 0x25cc, 0xd7}, colors[4] = {0xe9bf65, 0x7fd3ab, 0xbb9ae5, 0xef8b99};
    json_numbers(j, chrome, "order", order, 4);
    json_numbers(j, chrome, "glyphs", glyphs, 4);
    json_numbers(j, chrome, "colors", colors, 4);
    w->chrome = (AtelierChrome){.profile = (int)json_number(j, chrome, "profile", 0), .left = json_flag(j, chrome, "left"),
                                .tool_width = (uint32_t)json_number(j, chrome, "toolWidth", 6),
                                .tool_height = (uint32_t)json_number(j, chrome, "toolHeight", 2)};
    for (int k = 0; k < 4; k++) { w->chrome.order[k] = (int)order[k]; w->chrome.glyphs[k] = (uint32_t)glyphs[k]; }
    size_t points = 0;
    const uint32_t polygon = nt_json_field(j, at, "polygon");
    for (uint32_t i = polygon != NT_JSON_NONE ? nt_json_first(j, polygon) : NT_JSON_NONE; i != NT_JSON_NONE && points < 32;
         i = nt_json_after(j, polygon, i), points++) {
        const uint32_t u = nt_json_first(j, i);
        w->polygon[points][0] = nt_json_token(j, u)->number;
        w->polygon[points][1] = nt_json_token(j, nt_json_after(j, i, u))->number;
    }
    double position[3] = {0, 0, 0};
    json_numbers(j, at, "position", position, 3);
    w->studio = (AtelierWindow){
        .id = (int)json_number(j, at, "id", 1), .algorithm = w->effect->algorithm, .shape = (int)json_number(j, at, "shape", 0),
        .title = w->title, .selected = json_flag(j, at, "selected"), .position = {position[0], position[1], position[2]},
        .width = json_number(j, at, "width", 28), .height = json_number(j, at, "height", 22), .yaw = json_number(j, at, "yaw", 0),
        .pitch = json_number(j, at, "pitch", 0), .roll = json_number(j, at, "roll", 0), .alpha = json_number(j, at, "alpha", .8),
        .overshoot = json_number(j, at, "overshoot", .18), .bend = json_number(j, at, "bend", 9),
        .scatter = json_number(j, at, "scatter", 32), .seed = (uint32_t)json_number(j, at, "seed", 2030), .chrome = &w->chrome,
        .palette = &w->palette, .background = config.background, .ink = config.ink,
        .polygon = (const double (*)[2])w->polygon, .polygon_count = points,
        .windows = (int)json_number(j, at, "windows", 1), .index = (int)json_number(j, at, "index", 0)};
    for (int k = 0; k < 4; k++) w->studio.tool_colors[k] = (uint32_t)colors[k];
    w->content.position = w->studio.position;
    return NT_RESULT_OK;
}

static NtResult read_window(const NtJson *j, uint32_t at, SceneWindow *w)
{
    char name[64];
    w->visibility = json_tween(j, at, "visibility", 1);
    if ((w->undrawn = json_flag(j, at, "undrawn"))) return NT_RESULT_OK;
    w->effect = transition_find(param_text(j, at, "effect", name, sizeof name));
    if (!w->effect) return NT_RESULT_INVALID_ARGUMENT;
    if ((w->atelier = json_flag(j, at, "atelier"))) return read_atelier(j, at, w);
    const PaletteConfig config = read_palette(j, nt_json_field(j, at, "palette"));
    palette_prepare(&config, &w->palette);
    json_numbers(j, at, "waveform", w->waveform, 128);
    double position[3] = {0, 0, 0};
    json_numbers(j, at, "position", position, 3);
    w->maximize = json_tween(j, at, "maximize", 0);
    w->order = json_number(j, at, "order", 0);
    w->title = json_dup(j, at, "title");
    w->text = json_dup(j, at, "text");
    w->label = json_dup(j, at, "label");
    if (!w->title || !w->text || !w->label) return NT_RESULT_ALLOCATION_FAILED;
    w->content = (ContentWindow){
        .window = {.width = json_number(j, at, "width", 28), .height = json_number(j, at, "height", 22),
                   .overshoot = json_number(j, at, "overshoot", .18), .bend = json_number(j, at, "bend", 9),
                   .scatter = json_number(j, at, "scatter", 32), .anchor_x = json_number(j, at, "anchorX", .5),
                   .anchor_y = json_number(j, at, "anchorY", 1.15), .folds = (int)json_number(j, at, "folds", 6),
                   .shape = (int)json_number(j, at, "shape", 0), .seed = (uint32_t)json_number(j, at, "seed", 2030),
                   .profile = w->effect->profile, .algorithm = w->effect->algorithm},
        .position = {position[0], position[1], position[2]},
        .yaw = json_number(j, at, "yaw", 0), .pitch = json_number(j, at, "pitch", 0), .roll = json_number(j, at, "roll", 0),
        .opacity = json_number(j, at, "opacity", .8),
        .title = w->title, .text = w->text, .label = w->label, .palette = &w->palette,
        .background = config.background, .ink = config.ink,
        .accent = palette_ink(&w->palette, json_number(j, at, "accentHue", 180)), .waveform = w->waveform};
    return NT_RESULT_OK;
}

static NtResult make_scene(void *user, const NtSceneArgs *element, const NtJson *params, uint32_t at, void **instance)
{
    (void)user; (void)element;
    if (!params) return NT_RESULT_INVALID_ARGUMENT;
    WindowScene *s = calloc(1, sizeof *s);
    if (!s) return NT_RESULT_ALLOCATION_FAILED;
    const uint32_t camera = nt_json_field(params, at, "camera");
    double position[3] = {0, 10, 48};
    json_numbers(params, camera, "position", position, 3);
    s->camera = (ContentCamera){{position[0], position[1], position[2]}, json_number(params, camera, "yaw", 0),
                                json_number(params, camera, "pitch", -8), json_number(params, camera, "roll", 0),
                                json_number(params, camera, "fov", 65), json_number(params, camera, "near", .15),
                                json_number(params, camera, "far", 500)};
    s->prompt_top = (int32_t)json_number(params, at, "promptTop", 0);
    s->dock_page = (int)json_number(params, at, "dockPage", 0);
    NtResult r = NT_RESULT_OK;
    const uint32_t windows = nt_json_field(params, at, "windows");
    const size_t count = windows != NT_JSON_NONE ? nt_json_token(params, windows)->count : 0;
    if (count && !(s->windows = calloc(count, sizeof *s->windows))) r = NT_RESULT_ALLOCATION_FAILED;
    for (uint32_t i = count ? nt_json_first(params, windows) : NT_JSON_NONE; !r && i != NT_JSON_NONE; i = nt_json_after(params, windows, i))
        r = read_window(params, i, &s->windows[s->count++]);
    /* Far to near along the camera (an Atelier window by -z), then by
     * source order (the original's painter order). */
    for (size_t i = 0; !r && i < s->count; i++)
        s->windows[i].depth = s->windows[i].atelier ? -s->windows[i].content.position.z : content_depth(&s->camera, s->windows[i].content.position);
    for (size_t i = 1; !r && i < s->count; i++)
        for (size_t k = i; k > 0; k--) {
            const SceneWindow *a = &s->windows[k - 1], *b = &s->windows[k];
            if (a->undrawn || b->undrawn || a->depth > b->depth || (a->depth == b->depth && a->order <= b->order)) break;
            const SceneWindow swap = s->windows[k];
            s->windows[k] = s->windows[k - 1];
            s->windows[k - 1] = swap;
        }
    const uint32_t dock = nt_json_field(params, at, "dock");
    const size_t docked = dock != NT_JSON_NONE ? nt_json_token(params, dock)->count : 0;
    if (!r && docked && !(s->dock = calloc(docked, sizeof *s->dock))) r = NT_RESULT_ALLOCATION_FAILED;
    for (uint32_t i = docked ? nt_json_first(params, dock) : NT_JSON_NONE; !r && i != NT_JSON_NONE; i = nt_json_after(params, dock, i))
        if (!(s->dock[s->docked++] = json_text(params, i))) r = NT_RESULT_ALLOCATION_FAILED;
    s->exact = json_flag(params, at, "exact");
    const uint32_t app = nt_json_field(params, at, "application");
    if (!r && app != NT_JSON_NONE) {
        s->application = true;
        const PaletteConfig config = read_palette(params, nt_json_field(params, app, "palette"));
        palette_prepare(&config, &s->app_palette);
        char style[32], sampling[16];
        const int k = backdrop_style(param_text(params, app, "style", style, sizeof style));
        Backdrop b = backdrop_defaults(k < 0 ? 1 : k, &s->app_palette, &config);
        static const char *const samplings[4] = {"half", "vertical", "braille", "cell"};
        static const NtSubcellLayout layouts[4] = {NT_SUBCELL_UPPER_LOWER, NT_SUBCELL_LEFT_RIGHT, NT_SUBCELL_BRAILLE, NT_SUBCELL_CELL};
        param_text(params, app, "sampling", sampling, sizeof sampling);
        for (int m = 0; m < 4; m++) if (!strcmp(sampling, samplings[m])) b.layout = layouts[m];
        b.gradient_screens = json_number(params, app, "gradientScreens", b.gradient_screens);
        b.gradient_angle = json_number(params, app, "gradientAngle", b.gradient_angle);
        b.gradient_speed = json_number(params, app, "gradientSpeed", b.gradient_speed);
        b.gradient_phase = json_number(params, app, "gradientPhase", b.gradient_phase);
        b.pivot_x = json_number(params, app, "pivotX", b.pivot_x);
        b.pivot_y = json_number(params, app, "pivotY", b.pivot_y);
        b.axis_pitch = json_number(params, app, "axisPitch", b.axis_pitch);
        b.rotation_speed = json_number(params, app, "rotationSpeed", b.rotation_speed);
        b.second_axis_speed = json_number(params, app, "secondAxisSpeed", b.second_axis_speed);
        s->app = (Application){.backdrop = b, .star_density = json_number(params, app, "starDensity", .035),
                               .fps = json_number(params, app, "fps", 60), .hue_offset = config.hue_offset,
                               .star_glyphs = s->star_glyphs};
        double glyphs[64];
        const size_t n = json_numbers(params, app, "starGlyphs", glyphs, 64);
        for (size_t g = 0; g < n; g++) s->star_glyphs[g] = (uint32_t)glyphs[g];
        s->app.star_glyph_count = n;
        s->app_at_us = json_number(params, app, "atUs", 0);
        s->app_motion_ms = json_number(params, app, "motionMs", 0);
        s->nova_regularity = json_number(params, app, "novaRegularity", 0);
        if (!(s->draft = json_dup(params, app, "draft"))) r = NT_RESULT_ALLOCATION_FAILED;
        s->app.draft = s->draft;
        const uint32_t tabs = nt_json_field(params, app, "tabs");
        const size_t count = tabs != NT_JSON_NONE ? nt_json_token(params, tabs)->count : 0;
        if (!r && count && !(s->tabs = calloc(count, sizeof *s->tabs))) r = NT_RESULT_ALLOCATION_FAILED;
        s->app.tabs = s->tabs;
        for (uint32_t t = count ? nt_json_first(params, tabs) : NT_JSON_NONE; !r && t != NT_JSON_NONE; t = nt_json_after(params, tabs, t)) {
            ApplicationTab *tab = &s->tabs[s->app.tab_count];
            if (!(tab->title = json_dup(params, t, "title"))) { r = NT_RESULT_ALLOCATION_FAILED; break; }
            tab->mode = (int)json_number(params, t, "mode", 0);
            tab->selected = json_flag(params, t, "selected");
            s->app.tab_count++;
        }
    }
    const uint32_t bar = nt_json_field(params, at, "toolbar");
    if (!r && bar != NT_JSON_NONE) {
        Profile p = {"toolbar", {0, 1, 2, 3}, {0, 0, 0, 0}, json_flag(params, bar, "left")};
        double order[4] = {0, 1, 2, 3}, glyphs[4] = {0, 0, 0, 0};
        json_numbers(params, bar, "order", order, 4);
        json_numbers(params, bar, "glyphs", glyphs, 4);
        for (int k = 0; k < 4; k++) { p.order[k] = (int)order[k]; p.glyphs[k] = (uint32_t)glyphs[k]; }
        r = toolbar_tree(&p, json_flag(params, bar, "custom"), (uint32_t)json_number(params, bar, "width", 10),
                         (uint32_t)json_number(params, bar, "height", 3), (uint32_t)json_number(params, bar, "columns", 80), &s->toolbar);
    }
    if (r) { scene_free(s); return r; }
    *instance = s;
    return NT_RESULT_OK;
}

static NtResult paint_scene(void *user, NtPaintContext *paint, NtCellSize size)
{
    WindowScene *s = user;
    const NtTimeUs now = nt_paint_time(paint);
    const size_t cells = (size_t)size.columns * size.rows;
    if (s->count && s->depth_count < cells) {
        double *grown = realloc(s->depth, cells * sizeof *grown);
        if (!grown) return NT_RESULT_ALLOCATION_FAILED;
        s->depth = grown;
        s->depth_count = cells;
    }
    for (size_t i = 0; s->count && i < cells; i++) s->depth[i] = DBL_MAX;
    /* The application clock: its motion time, then whole milliseconds since it started. */
    NtTimeUs clock = now;
    if (s->application) {
        const double ms = s->app_motion_ms + (double)(now / 1000 - (NtTimeUs)s->app_at_us / 1000) / 1000.0 * 1000;
        clock = (NtTimeUs)(ms * 1000 + .5);
        s->app.now = clock;
    }
    const UiTarget target = {.paint = paint, .now = now};
    const ContentView view = {.screen = size, .camera = s->camera, .clock_ms = (double)clock / 1000.0, .depth = s->depth};
    const AtelierView studio = {.screen = size, .camera = s->camera, .exact = s->exact, .now = clock};
    NtResult r = s->application ? application_backdrop(&target, &s->app, size) : NT_RESULT_OK;
    for (size_t i = 0; !r && i < s->count; i++) {
        SceneWindow *w = &s->windows[i];
        /* A window this renderer was not given to draw must not show. */
        if (w->undrawn) { if (tween_at(&w->visibility, now) >= .002) r = NT_RESULT_UNSUPPORTED_CAPABILITY; continue; }
        if (w->atelier) {
            w->studio.visibility = tween_at(&w->visibility, clock);
            w->studio.maximize = tween_at(&w->maximize, clock);
            w->studio.fade = tween_at(&w->fade, clock);
            w->studio.body = tween_at(&w->body, clock);
            r = atelier_draw_window(&target, &studio, &w->studio);
            continue;
        }
        w->content.visibility = tween_at(&w->visibility, clock);
        w->content.maximized = tween_at(&w->maximize, clock);
        r = content_draw_window(&target, &view, &w->content);
    }
    if (!r && s->docked) r = ui_dock_on(&target, (const char *const *)s->dock, s->docked, s->prompt_top, (int)size.columns, s->dock_page);
    if (!r && s->toolbar) r = toolbar_draw(&target, s->toolbar);
    /* The Atelier's periodic novas are not drawn: a frame showing one fails. */
    if (!r && s->application && s->nova_regularity > 0) {
        const double ms = (double)clock / 1000.0, period = 60000 / s->nova_regularity, n = old_floor(ms / period);
        for (double i = n > 1 ? n - 1 : 1; i <= n; i++) if (ms - i * period < 4200) r = NT_RESULT_UNSUPPORTED_CAPABILITY;
    }
    if (!r && s->application) r = application_chrome(&target, &s->app, size);
    return r;
}


NtResult register_window_stream(NtScene *scene)
{
    old_math_init();
    const NtSceneCallback transition = {
        .name = "window-transition", .kind = NT_SCENE_CALLBACK_FUNCTION, .function = (void (*)(void))fill_mesh,
        .signature = "panel-mesh", .make = make_transition, .release = release,
        .help = "The window catalogue's transition placement and blend: params {transition, source, enter, scene, window}."};
    const NtSceneCallback glass_shade = {
        .name = "window-glass", .kind = NT_SCENE_CALLBACK_FUNCTION, .function = (void (*)(void))glass,
        .signature = "cell-shade", .make = make_glass, .release = release,
        .help = "Translucent interface glass with a line of text per row: params {color, alpha, lines, ink, indent}."};
    const NtSceneCallback glass_panel = {
        .name = "window-glass-content", .kind = NT_SCENE_CALLBACK_FUNCTION, .function = (void (*)(void))glass_content,
        .signature = "panel-content",
        .help = "Caller-drawn content: the window catalogue's dock tab glass with its reader caption."};
    const NtSceneCallback window_scene = {
        .name = "window-scene", .kind = NT_SCENE_CALLBACK_PAINT_HOOK, .paint = {.before = paint_scene, .repaint_us = 10000},
        .make = make_scene, .release = release_scene,
        .help = "Generated windows over what is beneath, the dock and the theatre toolbar: params {camera, promptTop, windows, dock, dockPage, toolbar}."};
    NtResult r = nt_scene_register_callback(scene, &transition);
    if (!r) r = nt_scene_register_callback(scene, &glass_panel);
    if (!r) r = nt_scene_register_callback(scene, &window_scene);
    return r ? r : nt_scene_register_callback(scene, &glass_shade);
}
