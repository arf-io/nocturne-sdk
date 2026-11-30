/* The atlas `window` scene: three windows in 3D over the plasma
 * environment and its starfield (the "windows" screen). The sky, stars and glass meshes go through nt_backdrop_render;
 * each window's readable panel is a stock panel, labels and chrome drawn
 * into a frame of their own, then composited with the interface
 * blend; the dock is a translucent shade. Formulas are the example's art. */
#include "atlas.h"
#include "look_math.h"
#include "ui.h"

#include <nocturne/backdrop.h>
#include <nocturne/layout.h>
#include <nocturne/shade.h>
#include <nocturne/widgets.h>
#include <nocturne/window_chrome.h>
#include <nocturne/window_transition.h>

#include <math.h>
#include <stdlib.h>
#include <string.h>

#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

#define RGB(v) ((NtRgba){(uint8_t)((v) >> 16), (uint8_t)((v) >> 8), (uint8_t)(v), 255})

enum { W = 160, H = 52, VIEW_ROWS = 48, PROMPT_TOP = 49 };
static const uint32_t seed = 2030, environment_background = 0x111018;
static const double fov = 65, near_plane = .15, far_plane = 500, star_far = 150;
static const Vec3 camera_position = {0, 12, 48};
static const double camera_pitch = -9;

typedef struct AtlasWindow {
    const char *title, *text;
    Vec3 position;
    double width, height, yaw;
    int material;
    const char *effect;
} AtlasWindow;

static const AtlasWindow windows[3] = {
    {"ATLAS / orchestration", "Requests keep their identity.\nProgress is authoritative.\nPerspective never shreds text",
     {-17, 9, 0}, 25, 20, -15, 2, "ribbon-genie"},
    {"IRIS / evidence", "Source: explicit record\nState: waiting for review\nHash: full value in metadata",
     {13, 10, -8}, 26, 19, 18, 3, "orbital-bloom"},
    {"PEARL / signal", "Native status and geometry.\nAll channels share time.\n[foreground / background]",
     {1, -7, 5}, 24, 18, 0, 1, "petal-bloom"},
};

/* The default materials: OKLab lightness .76 and chroma .08 at hue 55, 190 or 290. */
static uint32_t material_color(int material)
{
    const double hue = material == 1 ? 55 : material == 2 ? 190 : 290;
    return look_lab_color(.76, .08 * look_cos(hue), .08 * look_sin(hue));
}

/* ---- The workbench camera ---- */

typedef struct Camera3 { Vec3 position, right, up, forward; double cx, cy, focal; } Camera3;

static Camera3 scene_camera(void)
{
    Camera3 c = {.position = camera_position};
    look_basis(0, camera_pitch, 0, &c.right, &c.up, &c.forward);
    c.cx = W;
    c.cy = VIEW_ROWS * 2;
    c.focal = VIEW_ROWS * 2 * look_cos(fov * .5) / look_sin(fov * .5);
    return c;
}

/* Sample coordinates: two per column and four per row. */
static NtResult project_samples(const void *user, NtVec3 world, bool *visible, double *x, double *y, double *depth)
{
    const Camera3 *c = user;
    const Vec3 d = v3_sub(v3(world.x, world.y, world.z), c->position);
    const double z = v3_dot(d, c->forward);
    *visible = false;
    if (z < near_plane || z > far_plane) return NT_RESULT_OK;
    const double f = c->focal / z;
    *x = c->cx + v3_dot(d, c->right) * f;
    *y = c->cy - v3_dot(d, c->up) * f;
    *depth = z;
    *visible = true;
    return NT_RESULT_OK;
}

/* ---- Environment: plasma field and the default starfield ---- */

typedef struct Sky { uint32_t palette[256]; NtTimeUs time; bool ready; Camera3 camera; } Sky;

static NtResult env_scalar(void *user, const NtBackdropView *view, NtBackdropSample at, double *out)
{
    (void)user;
    const double x = at.x * 2, y = at.y * 4, t = view->time / 1e6;
    *out = .25 * (look_sin(x * .9 + t * 24) + look_sin(y * 1.7 - t * 18) + look_sin((x + y) * .55 + t * 11) +
                  look_sin(look_sqrt((x - 180.0) * (x - 180) + (y - 80.0) * (y - 80)) * 1.4 - t * 14));
    return NT_RESULT_OK;
}

static NtResult env_color(void *user, const NtBackdropView *view, double p, NtRgba *out)
{
    Sky *sky = user;
    if (!sky->ready || sky->time != view->time) {
        const double t = view->time / 1e6;
        for (int i = 0; i < 256; i++) {
            const uint32_t c = look_oklch((int32_t)((.32 + .13 * look_sin(i * 360.0 / 256)) * 1e6), 50000,
                                         (int32_t)((220 + i * 1.1 + t * 4) * 1000));
            sky->palette[i] = look_lerp(environment_background, c, .42);
        }
        sky->time = view->time;
        sky->ready = true;
    }
    int ix = (int)(p * 63 + 128);
    ix = ((ix % 256) + 256) % 256;
    *out = RGB(sky->palette[ix]);
    return NT_RESULT_OK;
}

/* A cell with no geometry: a braille dot over mean + 1 luminance when the
 * absolute deviation exceeds 12. */
static NtResult env_contrast(void *user, const NtRgba pixels[8], unsigned *dots)
{
    (void)user;
    double lum[8], mean = 0, variance = 0;
    unsigned mask = 0;
    for (int i = 0; i < 8; i++) {
        lum[i] = pixels[i].red * .3 + pixels[i].green * .59 + pixels[i].blue * .11;
        mean += lum[i] / 8;
    }
    for (int i = 0; i < 8; i++) {
        variance += fabs(lum[i] - mean);
        if (lum[i] > mean + 1) mask |= 1u << i;
    }
    *dots = variance > 12 && mask && mask != 255 ? mask : 0;
    return NT_RESULT_OK;
}

static NtResult star_cell(void *user, const NtBackdropView *view, int32_t x, int32_t y, int32_t z, uint32_t k, NtStar *out)
{
    (void)user; (void)view;
    const double side = 50;
    const uint32_t s = look_hash(seed ^ (uint32_t)x * 0x9e3779b9u ^ (uint32_t)y * 0x85ebca6bu ^ (uint32_t)z * 0xc2b2ae35u);
    *out = (NtStar){.position = {(x + look_random(s, k, 1)) * side, (y + look_random(s, k, 2)) * side,
                                 (z + look_random(s, k, 3)) * side},
                    .luminance = look_random(s, k, 5), .hue = look_random(s, k, 6), .phase = look_random(s, k, 4), .seed = s};
    return NT_RESULT_OK;
}

static NtResult star_look(void *user, const NtBackdropView *view, const NtStar *star, double distance_ignored,
                          double depth, NtStarLook *out)
{
    (void)user; (void)distance_ignored; (void)depth;
    const Vec3 d = v3_sub(v3(star->position.x, star->position.y, star->position.z),
                          v3(view->camera.position.x, view->camera.position.y, view->camera.position.z));
    const double distance = look_sqrt(v3_dot(d, d));
    *out = (NtStarLook){0};
    if (distance > star_far || distance < .4) return NT_RESULT_OK;
    double exposure = look_clamp(1 / (.65 + distance * distance / 1800), .12, 1);
    exposure *= look_ease((star_far - distance) / (star_far * .2), 3) * look_ease((distance - .4) / 1.5, 3);
    const double twinkle = .83 + .17 * look_sin(view->time / 1e6 * 40 + star->phase * 360);
    out->color = RGB(look_oklch((int32_t)((.73 + star->luminance * .16) * 1e6), 20000,
                               (int32_t)((40 + star->hue * 270) * 1000)));
    out->marks[out->mark_count++] = (NtStarMark){.alpha = exposure * twinkle};
    if (exposure > .7) out->marks[out->mark_count++] = (NtStarMark){.dx = 1, .alpha = exposure * .2};
    return NT_RESULT_OK;
}

static NtResult star_project(void *user, const NtBackdropView *view, const NtCameraPose *pose, NtVec3 world,
                             bool *visible, double *x, double *y, double *depth)
{
    (void)view; (void)pose;
    Sky *sky = user;
    double px, py;
    const NtResult r = project_samples(&sky->camera, world, visible, &px, &py, depth);
    if (r != NT_RESULT_OK || !*visible) return r;
    if (!(fabs(px) < 1e9 && fabs(py) < 1e9)) { *visible = false; return NT_RESULT_OK; }
    *x = (double)(int)px;
    *y = (double)(int)py;
    return NT_RESULT_OK;
}

/* ---- Glass: each window's mesh, translucent faces and its outline ---- */

static double visibility(NtTimeUs now)
{
    return look_ease(look_clamp((double)now / 600000.0, 0, 1), 3);
}

/* The window's stock NATIVE transition at its size. */
static NtResult posed(const AtlasWindow *w, NtWindowTransition **out)
{
    const NtWindowTransitionOptions o = {.width = w->width, .height = w->height};
    return nt_window_transition_create(NULL, w->effect, seed, &o, out);
}

static NtVec3 window_point(const AtlasWindow *w, const NtWindowTransition *t, double u, double v, double vis, double *alpha)
{
    Vec3 r, up, f;
    look_basis(w->yaw, 0, 0, &r, &up, &f);
    NtVec3 p = {0, 0, 0};
    bool visible;
    *alpha = 0;
    (void)nt_window_transition_point(t, (NtPoint){u, v}, vis, (NtCellSize){0, 0}, &p, alpha, &visible);
    const Vec3 local = v3(p.x, p.y, p.z);
    const Vec3 world = v3_add(w->position, v3_add(v3_scale(r, local.x), v3_add(v3_scale(up, local.y), v3_scale(f, -local.z))));
    return (NtVec3){world.x, world.y, world.z};
}

/* The glass of each window into the layer raster: faces at 28% and the
 * mesh outline at 80%, owned as half-block surfaces beneath the stars. */
static NtResult draw_glass(NtLayerRaster *raster, const Camera3 *c, NtTimeUs now)
{
    const NtLayerCamera view = {.position = {c->position.x, c->position.y, c->position.z},
                              .right = {c->right.x, c->right.y, c->right.z}, .up = {c->up.x, c->up.y, c->up.z},
                              .forward = {c->forward.x, c->forward.y, c->forward.z}, .center = {c->cx, c->cy},
                              .focal = c->focal, .near_plane = near_plane, .far_plane = far_plane};
    const NtLayerTag glass = {.owner = 4, .role = NT_LAYER_FILL, .priority = 0, .sampling = NT_SAMPLE_HALF_BLOCK};
    const double vis = visibility(now);
    if (vis < .001) return NT_RESULT_OK;
    for (int i = 0; i < 3; ++i) {
        const AtlasWindow *w = &windows[i];
        NtWindowTransition *t;
        NtResult made = posed(w, &t);
        if (made != NT_RESULT_OK) return made;
        const NtRgba color = RGB(material_color(w->material));
        const int columns = 12, rows = 8;
        for (int row = 0; row < rows; ++row) for (int col = 0; col < columns; ++col) {
            const double u0 = col / (double)columns, u1 = (col + 1) / (double)columns;
            const double v0 = row / (double)rows, v1 = (row + 1) / (double)rows;
            double a[4];
            const NtVec3 p[4] = {window_point(w, t, u0, v0, vis, &a[0]), window_point(w, t, u1, v0, vis, &a[1]),
                                 window_point(w, t, u1, v1, vis, &a[2]), window_point(w, t, u0, v1, vis, &a[3])};
            const double opacity = (a[0] + a[1] + a[2] + a[3]) * .25 * .8 * 1;
            if (opacity < .001) continue;
            const NtLayerInk face = {.color = color, .alpha = opacity * .28, .tag = glass}, edge = {.color = color, .alpha = opacity * .8, .tag = glass};
            const NtVec3 first[3] = {p[0], p[1], p[2]}, second[3] = {p[0], p[2], p[3]};
            NtResult r = nt_layer_raster_triangle(raster, &view, first, face);
            if (r == NT_RESULT_OK) r = nt_layer_raster_triangle(raster, &view, second, face);
            if (r == NT_RESULT_OK && row == 0) r = nt_layer_raster_line(raster, &view, p[0], p[1], edge);
            if (r == NT_RESULT_OK && col == 0) r = nt_layer_raster_line(raster, &view, p[0], p[3], edge);
            if (r == NT_RESULT_OK && row == rows - 1) r = nt_layer_raster_line(raster, &view, p[3], p[2], edge);
            if (r == NT_RESULT_OK && col == columns - 1) r = nt_layer_raster_line(raster, &view, p[1], p[2], edge);
            if (r != NT_RESULT_OK) { nt_window_transition_destroy(t); return r; }
        }
        nt_window_transition_destroy(t);
    }
    return NT_RESULT_OK;
}

static NtLabelStyle label(uint32_t color)
{
    return (NtLabelStyle){.width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO}, .wrap = NT_WRAP_CLUSTER, .tab_stop = 4,
                          .color = {.foreground = RGB(color), .background = {0}}};
}

static NtResult publish(NtTree *tree, NtCellSize size) { NtResult r = nt_tree_tick(tree, 0, NT_MOTION_FULL); return r ? r : nt_tree_publish(tree, size); }

static NtResult draw_panel(NtFrame *screen, const AtlasWindow *w, const Camera3 *camera, double vis)
{
    if (vis < .002) return NT_RESULT_OK;
    const NtVec3 center = {w->position.x, w->position.y, w->position.z};
    bool visible;
    double x, y, z;
    project_samples((void *)camera, center, &visible, &x, &y, &z);
    if (!visible) return NT_RESULT_OK;
    const int pad = 2;
    int width = 30, measure;
    if ((measure = ui_longest_line(w->text) + 2 * pad) > width) width = measure;
    if ((measure = ui_longest_line(w->title) + 2 * pad) > width) width = measure;
    if (3 * 3 + 6 > width) width = 15;
    if (width > 78) width = 78;
    if (width > W - 4) width = W - 4;
    const int inner = width - 2 * pad, title_rows = ui_text_lines(w->title, inner), body_rows = ui_text_lines(w->text, inner);
    const int height = body_rows + title_rows + 2 * pad + 1;
    if (height > PROMPT_TOP - 4) return NT_RESULT_OK;
    const double pw = w->width * (camera->focal / z) / 2, ph = w->height * (camera->focal / z) / 4;
    double ratio = pw / width;
    if (ph / height < ratio) ratio = ph / height;
    const double alpha = vis * look_ease((ratio - .22) / (1 - .22), 3);
    if (alpha < .01) return NT_RESULT_OK;
    int xx = (int)(x / 2) - width / 2, yy = (int)(y / 4) - height / 2;
    if (xx < 1) xx = 1;
    if (xx + width >= W) xx = W - width - 1;
    if (yy < 1) yy = 1;
    if (yy + height > PROMPT_TOP - 3) yy = PROMPT_TOP - 3 - height;
    if (yy < 1) yy = 1;

    /* Stock components: a framed panel holding the title and the body, and
     * the three tools as window chrome on the frame's top row. */
    const uint32_t material = material_color(w->material);
    NtTree *panel_tree = NULL, *tool_tree = NULL;
    NtNodeId panel, column, title, body, tools;
    const NtPanelOptions frame = {.fill = RGB(look_lerp(material, 0x10131d, .78)), .framed = true,
                                  .border = {.foreground = RGB(material), .background = {0}}, .padding = {.left = 1, .top = 1, .right = 1, .bottom = 1},
                                  .glyphs = nt_border_glyphs(NT_BORDER_ROUNDED)};
    const NtBoxItem items[2] = {{.columns = {.min = 0, .max = (uint32_t)inner, .bounded = true}, .rows = {.min = (uint32_t)title_rows, .max = (uint32_t)title_rows, .bounded = true}, .grow_columns = false, .grow_rows = false},
                                {.columns = {.min = 0, .max = (uint32_t)inner, .bounded = true}, .rows = {.min = (uint32_t)(height - title_rows - 2 * pad - 1),
                                                              .max = (uint32_t)(height - title_rows - 2 * pad - 1), .bounded = true}, .grow_columns = false, .grow_rows = false}};
    const NtBoxLayout stack = {.kind = NT_BOX_LAYOUT_COLUMN, .gap = 1, .items = items, .item_count = 2};
    const NtLabelOptions title_label = {.text = {w->title, strlen(w->title)}, .style = label(0xd7dcca)};
    const NtLabelOptions body_label = {.text = {w->text, strlen(w->text)}, .style = label(0xe0dcd0)};
    const uint32_t tool_colors[3] = {0xddbf88, 0xa0d2b2, 0xeb989a};
    const uint32_t tool_glyphs[3] = {'-', '+', 'x'};
    const NtWindowAction actions[3] = {NT_WINDOW_ACTION_MINIMIZE, NT_WINDOW_ACTION_MAXIMIZE, NT_WINDOW_ACTION_CLOSE};
    NtWindowChrome chrome = {.count = 3, .side = NT_WINDOW_CHROME_RIGHT, .control = {3, 1}, .inset = 1, .gap = 1,
                             .placement = NT_WINDOW_CHROME_TEXT_CENTERED};
    for (int i = 0; i < 3; ++i)
        chrome.controls[i] = (NtWindowControl){.action = actions[i], .glyph = nt_glyph_scalar(tool_glyphs[i]),
                                               .ink = {.foreground = RGB(tool_colors[i]), .background = RGB(tool_colors[i])}};
    const NtMountOptions plain = {.enabled = true, .focusable = false, .hit_testable = false};
    NtResult r = nt_tree_create(NULL, &panel_tree);
    if (r == NT_RESULT_OK) r = nt_panel_mount(panel_tree, (NtNodeId){0}, plain, &frame, &panel);
    if (r == NT_RESULT_OK) r = nt_box_layout_mount(panel_tree, panel, plain, &stack, &column);
    if (r == NT_RESULT_OK) r = nt_label_mount(panel_tree, column, plain, &title_label, &title);
    if (r == NT_RESULT_OK) r = nt_label_mount(panel_tree, column, plain, &body_label, &body);
    if (r == NT_RESULT_OK) r = publish(panel_tree, (NtCellSize){(uint32_t)width, (uint32_t)height});
    if (r == NT_RESULT_OK) r = nt_tree_create(NULL, &tool_tree);
    if (r == NT_RESULT_OK) r = nt_window_chrome_mount(tool_tree, (NtNodeId){0}, plain, &chrome, &tools);
    if (r == NT_RESULT_OK) r = publish(tool_tree, (NtCellSize){(uint32_t)width, 1});
    if (r == NT_RESULT_OK) {
        r = ui_overlay(screen, (NtCellRect){{xx, yy}, {(uint32_t)width, (uint32_t)height}}, nt_tree_frame(panel_tree),
                       nt_tree_frame(tool_tree), .8 * alpha, alpha);
    }
    if (panel_tree) nt_tree_destroy(panel_tree);
    if (tool_tree) nt_tree_destroy(tool_tree);
    return r;
}

int atlas_render(NtFrame *screen, NtTimeUs now)
{
    Sky *sky = calloc(1, sizeof(*sky));
    if (!sky) return 1;
    sky->camera = scene_camera();
    /* One layer raster holds the sky's samples, the stars and the glass;
     * the raster's resolve decides every cell. */
    NtLayerRaster *raster = NULL;
    const NtLayerRasterOptions options = {.cells = {W, H}, .sampling = NT_SAMPLE_HYBRID};
    NtResult r = nt_layer_raster_create(NULL, &options, &raster);
    NtBackdropLayer layers[2] = {{0}, {0}};
    layers[0].kind = NT_BACKDROP_LAYER_FIELD;
    layers[0].field = (NtBackdropField){.scalar = env_scalar, .color = env_color, .contrast = env_contrast, .user = sky,
                                        .grid = NT_BACKDROP_SAMPLES, .sampling = NT_SAMPLE_HYBRID,
                                        .average = NT_AVERAGE_SRGB};
    layers[1].kind = NT_BACKDROP_LAYER_STARS;
    layers[1].stars = (NtStarfield){.source = NT_STARS_LATTICE, .cell_size = 50, .radius = star_far,
                                    .per_cell = 1 + 250 / 125, .max_extent = 8, .cull = NT_STARS_CUBE,
                                    .output = NT_STARS_DOTS, .star = star_cell, .look = star_look,
                                    .project = star_project, .user = sky,
                                    .tag = {.owner = 0x10000000u, .role = NT_LAYER_DETAIL, .priority = 2, .sampling = NT_SAMPLE_BRAILLE}};
    const NtBackdropView view = {.size = {W, H}, .time = now, .background = RGB(environment_background),
                                 .camera = {.position = {camera_position.x, camera_position.y, camera_position.z}, .yaw = 0, .pitch = camera_pitch, .roll = 0},
                                 .fov_degrees = fov, .near_depth = near_plane, .far_depth = far_plane, .target = raster};
    if (r == NT_RESULT_OK) r = nt_backdrop_render(layers, 2, &view, NULL);
    if (r == NT_RESULT_OK) r = draw_glass(raster, &sky->camera, now);
    NtFrame *scene = NULL;
    if (r == NT_RESULT_OK) r = nt_layer_raster_frame(raster, NULL, &scene);
    if (r == NT_RESULT_OK) {
        NtSurfaceView root;
        const NtSurfaceLayer copy = {.source = scene, .region = {{0, 0}, {W, H}}, .opacity = 1};
        r = nt_surface_root(screen, &root);
        if (r == NT_RESULT_OK) r = nt_surface_compose(&root, &copy, 1);
    }
    if (scene) nt_frame_destroy(scene);
    if (raster) nt_layer_raster_destroy(raster);
    const double vis = visibility(now);
    for (int i = 0; i < 3 && r == NT_RESULT_OK; ++i) r = draw_panel(screen, &windows[i], &sky->camera, vis);
    const char *titles[3] = {windows[0].title, windows[1].title, windows[2].title};
    if (r == NT_RESULT_OK) r = ui_dock(screen, titles, 3, PROMPT_TOP);
    free(sky);
    return r != NT_RESULT_OK;
}
