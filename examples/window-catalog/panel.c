/* Windows without generated content: the glass goes through a stock window
 * transition posed in the scene's camera, and the readable panel is stock
 * components laid over it with the interface blend. */
#include "panel.h"

#include <nocturne/layout.h>
#include <nocturne/widgets.h>
#include <nocturne/window_chrome.h>

#include <float.h>
#include <math.h>
#include <string.h>

#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

#define RGB(v) ((NtRgba){(uint8_t)((v) >> 16), (uint8_t)((v) >> 8), (uint8_t)(v), 255})
static uint32_t packed(NtRgba c) { return ((uint32_t)c.red << 16) | ((uint32_t)c.green << 8) | c.blue; }

/* ---- The readable panel ---- */

static NtLabelStyle label(uint32_t color)
{
    return (NtLabelStyle){.width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO}, .wrap = NT_WRAP_CLUSTER, .tab_stop = 4,
                          .color = {.foreground = RGB(color), .background = {0}}};
}

/* An empty text takes no rows. */
static NtCellSize text_size_of(const char *text, int columns) { return *text ? ui_text_size(text, columns) : (NtCellSize){0, 0}; }

static NtResult publish(NtTree *tree, NtCellSize size) { const NtResult r = nt_tree_tick(tree, 0, NT_MOTION_FULL); return r ? r : nt_tree_publish(tree, size); }

static NtBoxItem row_item(int columns, int rows)
{
    return (NtBoxItem){.columns = {.min = 0, .max = (uint32_t)columns, .bounded = true},
                       .rows = {.min = (uint32_t)rows, .max = (uint32_t)rows, .bounded = true}};
}

NtResult panel_draw(const UiTarget *target, const ReadablePanel *panel, NtCellSize screen, int bottom, NtPoint center,
                    double columns, double rows, double visibility)
{
    if (visibility < .002) return NT_RESULT_OK;
    const int pad = panel->padding + 1;
    NtResult r;
    NtCellSize title_size = text_size_of(panel->title, 0), text_size = text_size_of(panel->text, 0);
    int width = panel->min_columns;
    if ((int64_t)text_size.columns + 2 * pad > width) width = text_size.columns > 4096 ? 4096 : (int)text_size.columns + 2 * pad;
    if ((int64_t)title_size.columns + 2 * pad > width) width = title_size.columns > 4096 ? 4096 : (int)title_size.columns + 2 * pad;
    if (3 * panel->tool_columns + 6 > width) width = 3 * panel->tool_columns + 6;
    if (width > panel->max_columns) width = panel->max_columns;
    if (width > (int)screen.columns - 4) width = (int)screen.columns - 4;
    const int inner = width - 2 * pad;
    if (inner < 1) return NT_RESULT_OK;
    title_size = text_size_of(panel->title, inner);
    text_size = text_size_of(panel->text, inner);
    /* A text taller than the room there is loses its last rows. */
    const int room = bottom - 4 - 2 * pad, title_rows = (int)title_size.rows, gap = title_rows && text_size.rows ? 1 : 0;
    const int body_rows = (int)text_size.rows > room - title_rows - gap ? room - title_rows - gap : (int)text_size.rows;
    if (title_rows > room || body_rows < 0) return NT_RESULT_OK;
    const int height = body_rows + title_rows + gap + 2 * pad;
    double ratio = columns / width;
    if (rows / height < ratio) ratio = rows / height;
    const double alpha = visibility * look_ease((ratio - panel->gone) / (panel->whole - panel->gone), 3);
    if (alpha < .01) return NT_RESULT_OK;
    int x = (int)center.x - width / 2, y = (int)center.y - height / 2;
    if (x < 1) x = 1;
    if (x + width >= (int)screen.columns) x = (int)screen.columns - width - 1;
    if (y < 1) y = 1;
    if (y + height > bottom - 3) y = bottom - 3 - height;
    if (y < 1) y = 1;

    /* Stock components: a framed panel holding the title and the body, and
     * the three tools as window chrome on the frame's top row. */
    NtTree *panel_tree = NULL, *tool_tree = NULL;
    NtNodeId frame_node, column, node;
    const uint32_t inset = (uint32_t)panel->padding + (panel->framed ? 0 : 1);
    const NtPanelOptions frame = {.fill = RGB(look_lerp(panel->ink, 0x10131d, .78)), .framed = panel->framed,
                                  .border = {.foreground = RGB(panel->ink), .background = {0}},
                                  .padding = {.left = inset, .top = inset, .right = inset, .bottom = inset},
                                  .glyphs = nt_border_glyphs(panel->border)};
    NtBoxItem items[2];
    size_t count = 0;
    if (title_rows) items[count++] = row_item(inner, title_rows);
    if (body_rows) items[count++] = row_item(inner, body_rows);
    const NtBoxLayout stack = {.kind = NT_BOX_LAYOUT_COLUMN, .gap = 1, .items = items, .item_count = count};
    const NtLabelOptions title_label = {.text = {panel->title, strlen(panel->title)}, .style = label(0xd7dcca)};
    const NtLabelOptions body_label = {.text = {panel->text, strlen(panel->text)}, .style = label(0xe0dcd0)};
    const uint32_t tool_colors[3] = {0xddbf88, 0xa0d2b2, 0xeb989a}, tool_glyphs[3] = {'-', '+', 'x'};
    const NtWindowAction actions[3] = {NT_WINDOW_ACTION_MINIMIZE, NT_WINDOW_ACTION_MAXIMIZE, NT_WINDOW_ACTION_CLOSE};
    NtWindowChrome chrome = {.count = 3, .side = NT_WINDOW_CHROME_RIGHT, .control = {(uint32_t)panel->tool_columns, 1}, .inset = 1,
                             .gap = 1, .placement = NT_WINDOW_CHROME_TEXT_CENTERED};
    for (int i = 0; i < 3; ++i)
        chrome.controls[i] = (NtWindowControl){.action = actions[i], .glyph = nt_glyph_scalar(tool_glyphs[i]),
                                               .ink = {.foreground = RGB(tool_colors[i]), .background = RGB(tool_colors[i])}};
    const NtMountOptions plain = {.enabled = true, .focusable = false, .hit_testable = false};
    r = nt_tree_create(NULL, &panel_tree);
    if (!r) r = nt_panel_mount(panel_tree, (NtNodeId){0}, plain, &frame, &frame_node);
    if (!r && count) r = nt_box_layout_mount(panel_tree, frame_node, plain, &stack, &column);
    if (!r && title_rows) r = nt_label_mount(panel_tree, column, plain, &title_label, &node);
    if (!r && body_rows) r = nt_label_mount(panel_tree, column, plain, &body_label, &node);
    if (!r) r = publish(panel_tree, (NtCellSize){(uint32_t)width, (uint32_t)height});
    if (!r) r = nt_tree_create(NULL, &tool_tree);
    if (!r) r = nt_window_chrome_mount(tool_tree, (NtNodeId){0}, plain, &chrome, &node);
    if (!r) r = publish(tool_tree, (NtCellSize){(uint32_t)width, 1});
    if (!r) r = ui_overlay(target, (NtCellRect){{x, y}, {(uint32_t)width, (uint32_t)height}}, nt_tree_frame(panel_tree),
                           nt_tree_frame(tool_tree), panel->opacity * alpha, alpha);
    if (panel_tree) nt_tree_destroy(panel_tree);
    if (tool_tree) nt_tree_destroy(tool_tree);
    return r;
}

/* ---- The scene's camera ---- */

NtWeatherView scene_camera_view(const ContentCamera *c, NtCellSize screen)
{
    return (NtWeatherView){.size = screen, .viewport_rows = c->rows ? c->rows : (int32_t)screen.rows,
                           .camera = {.pose = {.position = {c->position.x, c->position.y, c->position.z}, .yaw = c->yaw, .pitch = c->pitch,
                                               .roll = c->roll},
                                      .fov_degrees = c->fov, .near_depth = c->near_plane, .far_depth = c->far_plane,
                                      .orthographic = c->orthographic, .span = c->span}};
}

static bool to_cell(const NtWeatherView *view, Vec3 world, double *x, double *y, double *depth)
{
    bool visible = false;
    NtVec3 at;
    if (nt_weather_view_project(view, NT_WEATHER_TRIG_TABLE, (NtVec3){world.x, world.y, world.z}, &visible, &at) || !visible) return false;
    *x = at.x / 2;
    *y = at.y / 4;
    *depth = at.z;
    return true;
}

static NtResult place_mesh(void *context, NtPoint uv, NtMeshVertex *out, bool *visible)
{
    const ScenePlace *p = context;
    NtVec3 local;
    double opacity = 0, x, y, depth;
    const NtResult r = nt_window_transition_point(p->transition, uv, p->visibility, (NtCellSize){0, 0}, &local, &opacity, visible);
    if (r || !*visible) return r;
    const double toward = p->source ? local.z : -local.z;
    const Vec3 world = v3_add(p->position, v3_add(v3_scale(p->right, local.x), v3_add(v3_scale(p->up, local.y), v3_scale(p->forward, toward))));
    if (!to_cell(&p->view, world, &x, &y, &depth)) { *visible = false; return NT_RESULT_OK; }
    /* The mesh reads its texture by the ratios of the depths. Parallel rays
     * need them equal, so the differences are kept but made slight. */
    *out = (NtMeshVertex){.position = {x, y}, .depth = p->view.camera.orthographic ? depth + 1e6 : depth, .opacity = opacity * p->alpha};
    return NT_RESULT_OK;
}

void scene_place(ScenePlace *p, double yaw, double pitch, double roll, NtPanelMesh *mesh)
{
    look_basis(yaw, p->source ? -pitch : pitch, roll, &p->right, &p->up, &p->forward);
    mesh->place = place_mesh;
    mesh->place_context = p;
}

/* ---- The glass ---- */

typedef struct Glass { const NtWindowTransition *outline; uint32_t ink; } Glass;

/* The outline is the transition's own, or that of outline for the two
 * shapes its formula does not draw. The faces are a thin tint, and the
 * edge a stronger one. */
static NtResult shade_glass(void *context, const NtMeshFragment *f, NtShadeCell *out, bool *keep)
{
    const Glass *g = context;
    const double u = f->uv.x, v = f->uv.y, opacity = look_clamp(f->opacity, 0, 1), du = 1.0 / f->region_size.columns, dv = 1.0 / f->region_size.rows;
    if (opacity < .005 || !nt_window_transition_contains(g->outline, u, v)) { *keep = false; return NT_RESULT_OK; }
    const bool edge = !nt_window_transition_contains(g->outline, u - du, v) || !nt_window_transition_contains(g->outline, u + du, v) ||
                      !nt_window_transition_contains(g->outline, u, v - dv) || !nt_window_transition_contains(g->outline, u, v + dv);
    /* Half blocks and braille carry part of the picture beneath in their ink. */
    const NtCellStyle below = f->destination.style;
    UiCell c = {ui_decode(f->destination.glyph), packed(below.foreground), packed(below.background)};
    ui_fill(&c, g->ink, opacity * (edge ? .55 : .28));
    *out = f->destination;
    out->style.foreground = RGB(c.fg);
    out->style.background = RGB(c.bg);
    return NT_RESULT_OK;
}

static double clamped(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }

NtResult panel_draw_window(const UiTarget *target, const ContentView *view, int bottom, const PanelWindow *window)
{
    const double vis = window->visibility, t = window->maximized;
    const NtCellSize screen = view->screen;
    if (vis < .002 || bottom < 1) return NT_RESULT_OK;
    const NtWeatherView camera = scene_camera_view(&view->camera, screen);
    Vec3 position = window->position;
    double width = window->window.width, height = window->window.height, yaw = window->yaw, pitch = window->pitch, roll = window->roll;
    if (t > 0) {
        /* Maximized: toward a rectangle facing the camera, 34 ahead, nine tenths of the view wide. */
        Vec3 right, up, forward;
        look_basis(view->camera.yaw, view->camera.pitch, view->camera.roll, &right, &up, &forward);
        const double tall = 2 * 34 * look_sin(view->camera.fov * .5) / look_cos(view->camera.fov * .5);
        const double wide = view->camera.orthographic ? view->camera.span : tall * screen.columns / (2.0 * camera.viewport_rows);
        const double w = wide * .9, h = wide * 2 * (bottom > 6 ? bottom - 6 : 1) / screen.columns;
        position = v3_add(v3_scale(position, 1 - t), v3_scale(v3_add(view->camera.position, v3_scale(forward, 34)), t));
        width = width * (1 - t) + w * t;
        height = height * (1 - t) + h * t;
        yaw = yaw * (1 - t) + view->camera.yaw * t;
        pitch = pitch * (1 - t) + view->camera.pitch * t;
        roll = roll * (1 - t) + view->camera.roll * t;
    }
    /* What it covers on the screen: samples a world unit at its centre. */
    double x, y, depth;
    if (!to_cell(&camera, position, &x, &y, &depth)) return NT_RESULT_OK;
    const double half = view->camera.fov * .5;
    const double scale = view->camera.orthographic ? screen.columns * 2 / view->camera.span
                                                   : camera.viewport_rows * 2 * look_cos(half) / look_sin(half) / depth;
    const double columns = width * scale / 2, rows = height * scale / 4;

    const int shape = window->window.shape;
    const bool own = shape > NT_WINDOW_SHAPE_WAVE;
    const NtWindowTransitionOptions options = {
        .set = NT_WINDOW_TRANSITION_SET_OVERSHOOT | NT_WINDOW_TRANSITION_SET_BEND | NT_WINDOW_TRANSITION_SET_SCATTER |
               NT_WINDOW_TRANSITION_SET_ANCHOR_X | NT_WINDOW_TRANSITION_SET_ANCHOR_Y,
        .shape = own ? NT_WINDOW_SHAPE_RECTANGLE : (NtWindowShape)shape, .width = width, .height = height,
        .overshoot = window->window.overshoot, .bend = window->window.bend, .scatter = window->window.scatter,
        .anchor_x = window->window.anchor_x, .anchor_y = window->window.anchor_y, .folds = (uint32_t)window->window.folds};
    NtWindowTransition *transition = NULL, *outline = NULL;
    NtFrame *texture = NULL;
    NtPanelMesh mesh;
    NtResult r = nt_window_transition_create(NULL, window->window.effect, window->window.seed, &options, &transition);
    if (!r && own) {
        NtPoint points[NT_WINDOW_POLYGON_MAX];
        NtWindowTransitionOptions o = {.geometry = NT_WINDOW_GEOMETRY_TEXEL, .shape = (NtWindowShape)shape};
        if (shape == NT_WINDOW_SHAPE_POLYGON) {
            for (size_t i = 0; i < window->polygon_count && i < NT_WINDOW_POLYGON_MAX; i++)
                points[i] = (NtPoint){window->polygon[i][0], window->polygon[i][1]};
            o.polygon = points;
            o.polygon_count = window->polygon_count;
        }
        r = nt_window_transition_create(NULL, window->window.effect, window->window.seed, &o, &outline);
    }
    /* The faces have one color, so the texture only says how fine the edge is. */
    const NtCellSize grid = {(uint32_t)clamped(columns, 4, 512), (uint32_t)clamped(rows, 4, 256)};
    if (!r) r = nt_frame_create(NULL, grid, &texture);
    if (!r) r = nt_window_transition_mesh(transition, vis, texture, (NtCellRect){{0, 0}, grid},
                                          (NtCellRect){{0, 0}, {screen.columns, (uint32_t)bottom}}, &mesh);
    if (!r) {
        Glass glass = {outline ? outline : transition, window->panel.ink};
        ScenePlace place = {.transition = transition, .view = camera, .position = position, .visibility = vis, .alpha = window->glass};
        scene_place(&place, yaw, pitch, roll, &mesh);
        mesh.columns = (uint32_t)window->mesh_columns;
        mesh.rows = (uint32_t)window->mesh_rows;
        mesh.shade = shade_glass;
        mesh.shade_context = &glass;
        NtMeshDepth buffer = {.values = view->depth, .count = (size_t)screen.columns * screen.rows, .tolerance = .001};
        r = ui_meshes(target, &mesh, 1, &buffer);
    }
    nt_window_transition_destroy(transition);
    nt_window_transition_destroy(outline);
    nt_frame_destroy(texture);
    return r ? r : panel_draw(target, &window->panel, screen, bottom, (NtPoint){x, y}, columns, rows, vis);
}
