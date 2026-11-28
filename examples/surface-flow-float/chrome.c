/* The screen around the scene, as the original drew it after resolving
 * the scene's cells: the node card travelling its path, the status line,
 * the compact prompt and the header bar. The scene is the stock simulation
 * view; everything else is stock SDK components and paint hooks over it,
 * in that order. The looks are the prompt stream's options
 * (examples/prompt-catalog), repeated here as data. */
#include "scene.h"

#include <nocturne/component.h>
#include <nocturne/controls.h>
#include <nocturne/layout.h>
#include <nocturne/notification.h>
#include <nocturne/paint_mix.h>
#include <nocturne/prompt.h>
#include <nocturne/widgets.h>

#include <math.h>
#include <string.h>

#define TEXT(s) ((NtByteView){(s), sizeof(s) - 1})

static const NtMountOptions plain = {.enabled = true, .focusable = false, .hit_testable = false};
static const NtMountOptions focusable = {.enabled = true, .focusable = true, .hit_testable = true};

typedef struct Screen {
    const Scene *scene;
    const NtSimulation *simulation;
    NtTimeUs now;
    NtTree *tree;
    NtNodeId layers;
    NtCellSize size;
} Screen;

static NtResult band(Screen *c, NtBoxInsets padding, NtBoxItem item, NtBoxAlign cross, NtNodeId *out)
{
    const NtBoxLayout layout = {.kind = NT_BOX_LAYOUT_STACK, .padding = padding, .horizontal = NT_BOX_START,
                                .vertical = cross, .fallback = item};
    return nt_box_layout_mount(c->tree, c->layers, plain, &layout, out);
}

static NtResult full_layer(Screen *c, const NtPaintHook *hook)
{
    const uint32_t w = c->size.columns, h = c->size.rows;
    const NtBoxItem whole = {.columns = {.min = w, .max = w, .bounded = true}, .rows = {.min = h, .max = h, .bounded = true}, .grow_columns = false, .grow_rows = false};
    const NtBoxLayout layout = {.kind = NT_BOX_LAYOUT_STACK, .horizontal = NT_BOX_START, .vertical = NT_BOX_START,
                                .fallback = whole};
    NtNodeId slot, layer;
    NtResult r = band(c, (NtBoxInsets){0}, whole, NT_BOX_START, &slot);
    if (r == NT_RESULT_OK) r = nt_box_layout_mount(c->tree, slot, plain, &layout, &layer);
    if (r == NT_RESULT_OK) r = nt_tree_set_paint_hook(c->tree, layer, hook);
    return r;
}

/* ---- The node card ---------------------------------------------------- */

static size_t text_length(const char *s) { return s ? strlen(s) : 0; }

/* A card of the original graph: width from its longest line plus two
 * cells of padding each side (22 to 44), its kind then its label, centred
 * on the node's projected position; a panel of 0x14202a at 0.91 and a
 * rounded border in the node's color, both faded by distance. */
static NtResult node_paint(void *user, NtPaintContext *paint, NtCellSize size)
{
    const Screen *c = user;
    const Scene *s = c->scene;
    (void)size;
    NtSpatialPath *path = NULL;
    const NtSpatialPathOptions o = {.points = s->chrome.path, .count = s->chrome.path_count, .closed = true, .boundary = NT_LOOP};
    NtSpatialPathSample at;
    NtResult r = nt_spatial_path_create(NULL, &o, &path);
    if (r == NT_RESULT_OK) r = nt_spatial_path_sample(path, s->chrome.path_speed * (c->now / 1e6), &at);
    nt_spatial_path_destroy(path);
    if (r != NT_RESULT_OK) return r;
    NtLayerCamera view;
    TRY(nt_simulation_camera(c->simulation, c->size, &view));
    bool visible;
    NtPoint p;
    double z;
    TRY(nt_layer_camera_project(&view, at.position, &visible, &p, &z));
    if (!visible) return NT_RESULT_OK;
    const double x = p.x, y = p.y;
    const char *kind = "sample", *label = s->chrome.node_label;
    const int pad = 2, inner_min = (int)(text_length(label) > text_length(kind) ? text_length(label) : text_length(kind));
    int width = inner_min + 2 * pad;
    width = width < 22 ? 22 : width > 44 ? 44 : width;
    const int height = 2 * pad + 2;
    const int left = (int)floor(x / 2 - width / 2.0 + .5), top = (int)floor(y / 4 - height / 2.0 + .5);
    if (left + width < 0 || left >= (int)c->size.columns || top + height < 1) return NT_RESULT_OK;
    double fade = 150 / (z + 30);
    fade = fade < .25 ? .25 : fade > 1 ? 1 : fade;
    static const NtMixOptions tinted = {.ink = NT_MIX_INK_TINTED};
    const NtRgba ink = RGB(s->chrome.node_color);
    r = nt_paint_mix_fill(paint, (NtCellRect){{left, top}, {(uint32_t)width, (uint32_t)height}}, RGB(0x14202a), .91 * fade,
                          &tinted);
    for (int yy = top; yy < top + height && r == NT_RESULT_OK; ++yy)
        for (int xx = left; xx < left + width && r == NT_RESULT_OK; ++xx)
            r = nt_paint_mix_glyph(paint, (NtCellPoint){xx, yy}, TEXT(" "), RGB(0), 1, NULL);
    const NtBorderGlyphs b = nt_border_glyphs(NT_BORDER_ROUNDED);
    for (int xx = left + 1; xx < left + width - 1 && r == NT_RESULT_OK; ++xx) {
        r = nt_paint_mix_glyph(paint, (NtCellPoint){xx, top}, (NtByteView){b.horizontal.utf8, b.horizontal.length}, ink, fade, NULL);
        if (r == NT_RESULT_OK) r = nt_paint_mix_glyph(paint, (NtCellPoint){xx, top + height - 1}, (NtByteView){b.horizontal.utf8, b.horizontal.length}, ink, fade, NULL);
    }
    for (int yy = top + 1; yy < top + height - 1 && r == NT_RESULT_OK; ++yy) {
        r = nt_paint_mix_glyph(paint, (NtCellPoint){left, yy}, (NtByteView){b.vertical.utf8, b.vertical.length}, ink, fade, NULL);
        if (r == NT_RESULT_OK) r = nt_paint_mix_glyph(paint, (NtCellPoint){left + width - 1, yy}, (NtByteView){b.vertical.utf8, b.vertical.length}, ink, fade, NULL);
    }
    if (r == NT_RESULT_OK) r = nt_paint_mix_glyph(paint, (NtCellPoint){left, top}, (NtByteView){b.top_left.utf8, b.top_left.length}, ink, fade, NULL);
    if (r == NT_RESULT_OK) r = nt_paint_mix_glyph(paint, (NtCellPoint){left + width - 1, top}, (NtByteView){b.top_right.utf8, b.top_right.length}, ink, fade, NULL);
    if (r == NT_RESULT_OK) r = nt_paint_mix_glyph(paint, (NtCellPoint){left, top + height - 1}, (NtByteView){b.bottom_left.utf8, b.bottom_left.length}, ink, fade, NULL);
    if (r == NT_RESULT_OK)
        r = nt_paint_mix_glyph(paint, (NtCellPoint){left + width - 1, top + height - 1}, (NtByteView){b.bottom_right.utf8, b.bottom_right.length}, ink, fade, NULL);
    for (int i = 0; kind[i] && r == NT_RESULT_OK; ++i)
        r = nt_paint_mix_glyph(paint, (NtCellPoint){left + pad + i, top + pad}, (NtByteView){&kind[i], 1}, ink, fade, NULL);
    for (int i = 0; label[i] && r == NT_RESULT_OK; ++i)
        r = nt_paint_mix_glyph(paint, (NtCellPoint){left + pad + i, top + pad + 1}, (NtByteView){&label[i], 1},
                               RGB(0xe4dfd2), fade, NULL);
    return r;
}

/* ---- Status, prompt, header ------------------------------------------- */

/* The fallback status line: the bottom row from column 1, unframed and
 * unfilled, in material 2's ink, carrying one message posted at the start. */
static NtResult status_line(Screen *c, const char *text, uint32_t ink)
{
    const uint32_t w = c->size.columns - 2;
    const NtBoxLayout layout = {.kind = NT_BOX_LAYOUT_STACK, .padding = {.left = 1, .top = c->size.rows - 1, .right = 0, .bottom = 0},
                                .horizontal = NT_BOX_START, .vertical = NT_BOX_START,
                                .fallback = {.columns = {.min = w, .max = w, .bounded = true}, .rows = {.min = 1, .max = 1, .bounded = true}, .grow_columns = false, .grow_rows = false}};
    NtStatusAreaOptions o = {0};
    o.fill = (NtTint){.color = RGB(0x122028), .alpha = 0};
    o.fill_mix.ink = NT_MIX_INK_TINTED;
    o.border = nt_border_glyphs(NT_BORDER_ROUNDED);
    o.border_ink = (NtTint){.color = RGB(ink), .alpha = .7};
    o.layout = NT_STATUS_ORDERED;
    o.speed_x = 8;
    o.speed_y = 1;
    o.fade_us = 500000;
    o.gap_us = 300000;
    o.text = (NtTint){.color = RGB(ink), .alpha = 1};
    o.action_border = nt_border_glyphs(NT_BORDER_ROUNDED);
    o.action = (NtStatusActionStyle){.fill = {.color = RGB(0x27433d), .alpha = .78}, .border = {.color = RGB(ink), .alpha = .9}, .label = {.color = RGB(ink), .alpha = 1}};
    o.action_used = (NtStatusActionStyle){.fill = {.color = RGB(0x17262b), .alpha = .78}, .border = {.color = RGB(ink), .alpha = .4}, .label = {.color = RGB(ink), .alpha = .45}};
    NtNodeId slot, area;
    NtResult r = nt_box_layout_mount(c->tree, c->layers, plain, &layout, &slot);
    if (r == NT_RESULT_OK) r = nt_status_area_mount(c->tree, slot, focusable, &o, &area);
    if (r == NT_RESULT_OK) r = nt_tree_tick(c->tree, 0, NT_MOTION_FULL);
    if (r == NT_RESULT_OK) r = nt_tree_publish(c->tree, c->size);
    const NtStatusMessage m = {.text = {text, strlen(text)}, .mode = NT_STATUS_HORIZONTAL};
    if (r == NT_RESULT_OK) r = nt_status_post(c->tree, area, &m, NULL);
    return r;
}

/* The compact caret breathes: 0xaaa0a2 tinted into the cell at 0.25 +
 * 0.15 sin(t / 12000 degrees), with the original's table sine. */
static NtResult breathe(void *user, NtCaretState *caret)
{
    (void)user;
    caret->tint_alpha = caret->motion == NT_MOTION_FULL ? .25 + .15 * nt_table_sin((double)caret->now / 12000.0) : .4;
    return NT_RESULT_OK;
}

static NtResult prompt(Screen *c, NtEditor *editor)
{
    NtPromptOptions o = nt_prompt_options_default();
    o.editor = editor;
    o.flow = NT_PROMPT_MARQUEE;
    o.insets = (NtBoxInsets){.left = 2, .top = 0, .right = 1, .bottom = 0};
    o.fill = (NtTint){.color = RGB(0x0b121b), .alpha = .22};
    o.fill_mix.ink = NT_MIX_INK_TINTED;
    o.text = (NtTint){.color = RGB(0xe4dacc), .alpha = 1};
    o.selection = (NtTint){.color = RGB(0x43637f), .alpha = .8};
    o.caret = (NtCaretOptions){.shape = NT_CARET_TINT, .color = RGB(0xaaa0a2), .style = breathe};
    o.min_rows = 1;
    o.max_rows = 8 < c->size.rows - 5 ? 8 : c->size.rows - 5;
    o.labels[o.label_count++] = (NtPromptLabel){.text = TEXT(">"), .anchor = NT_PROMPT_TOP_LEFT, .max_columns = 1,
                                                .ink = {.color = RGB(0xbbd7c5), .alpha = 1}, .above = true};
    o.repaint_us = 20000;
    NtNodeId slot, node;
    const uint32_t w = c->size.columns;
    NtResult r = band(c, (NtBoxInsets){.left = 0, .top = 0, .right = 0, .bottom = 2}, (NtBoxItem){.columns = {.min = w, .max = w, .bounded = true}, .rows = {.min = 0, .max = 0, .bounded = false}, .grow_columns = false, .grow_rows = false},
                      NT_BOX_END, &slot);
    if (r == NT_RESULT_OK) r = nt_prompt_mount(c->tree, slot, focusable, &o, &node);
    if (r == NT_RESULT_OK) r = nt_tree_tick(c->tree, 0, NT_MOTION_FULL);
    if (r == NT_RESULT_OK) r = nt_tree_publish(c->tree, c->size);
    if (r == NT_RESULT_OK) r = nt_tree_set_focus(c->tree, node);
    return r;
}

/* The header bar: 0x0b1118 mixed in at 0.9, tinting half blocks and
 * braille, then the title over it. */
static NtResult header_paint(void *user, NtPaintContext *paint, NtCellSize size)
{
    const Screen *c = user;
    static const NtMixOptions tinted = {.ink = NT_MIX_INK_TINTED};
    NtResult r = nt_paint_mix_fill(paint, (NtCellRect){{0, 0}, size}, RGB(0x0b1118), .9, &tinted);
    const char *title = c->size.columns < 60 ? "NOCTURNE | F1 help" : "NOCTURNE | F1 Help | F6 Reader";
    for (int32_t i = 0; r == NT_RESULT_OK && title[i] && i + 1 < (int32_t)size.columns - 1; ++i)
        r = nt_paint_mix_glyph(paint, (NtCellPoint){i + 1, 0}, (NtByteView){&title[i], 1}, RGB(0xbcc3bb), 1, NULL);
    return r;
}

static NtResult header(Screen *c, const NtPaintHook *hook)
{
    const uint32_t w = c->size.columns;
    NtNodeId slot, bar;
    const NtBoxLayout row = {.kind = NT_BOX_LAYOUT_STACK, .horizontal = NT_BOX_START, .vertical = NT_BOX_START,
                             .fallback = {.columns = {.min = w, .max = w, .bounded = true}, .rows = {.min = 1, .max = 1, .bounded = true}, .grow_columns = false, .grow_rows = false}};
    NtResult r = band(c, (NtBoxInsets){0}, (NtBoxItem){.columns = {.min = w, .max = w, .bounded = true}, .rows = {.min = 1, .max = 1, .bounded = true}, .grow_columns = false, .grow_rows = false}, NT_BOX_START, &slot);
    if (r == NT_RESULT_OK) r = nt_box_layout_mount(c->tree, slot, plain, &row, &bar);
    if (r == NT_RESULT_OK) r = nt_tree_set_paint_hook(c->tree, bar, hook);
    return r;
}

NtResult screen_frame(Scene *s, NtTimeUs now, FrameUse use, void *user)
{
    Screen screen_state = {0};
    Screen *c = &screen_state;
    c->scene = s;
    c->now = now;
    c->size = (NtCellSize){s->width, s->height};
    const uint32_t w = c->size.columns, h = c->size.rows;
    NtNodeId root, view;
    const NtPanelOptions screen = {.fill = s->sim.background};
    const NtBoxLayout stack = {.kind = NT_BOX_LAYOUT_STACK, .horizontal = NT_BOX_START, .vertical = NT_BOX_START,
                               .fallback = {.columns = {.min = w, .max = w, .bounded = true}, .rows = {.min = h, .max = h, .bounded = true}, .grow_columns = false, .grow_rows = false}};
    NtSimulationViewOptions options;
    scene_options(s, &options);
    NtEditor *editor = NULL;
    NtSimulation *simulation = NULL;
    NtResult r = nt_tree_create(NULL, &c->tree);
    if (r == NT_RESULT_OK) r = nt_editor_create(NULL, (NtByteView){0}, NULL, &editor);
    if (r == NT_RESULT_OK) r = nt_panel_mount(c->tree, (NtNodeId){0}, plain, &screen, &root);
    if (r == NT_RESULT_OK) r = nt_box_layout_mount(c->tree, root, plain, &stack, &c->layers);
    if (r == NT_RESULT_OK) r = nt_simulation_view_mount(c->tree, c->layers, plain, &options, &view);
    if (r == NT_RESULT_OK) r = nt_simulation_view_get(c->tree, view, &simulation);
    c->simulation = simulation;
    NtPaintHook node_hook = {.after = node_paint, .user = c}, header_hook = {.after = header_paint, .user = c};
    if (r == NT_RESULT_OK && s->chrome.node_label) r = full_layer(c, &node_hook);
    if (r == NT_RESULT_OK && s->chrome.prompt) r = prompt(c, editor);
    if (r == NT_RESULT_OK && s->chrome.status) r = status_line(c, s->chrome.status, s->chrome.status_color ? s->chrome.status_color : 0x71c2bc);
    if (r == NT_RESULT_OK && s->chrome.header) r = header(c, &header_hook);
    if (r == NT_RESULT_OK) r = nt_tree_tick(c->tree, now, NT_MOTION_FULL);
    if (r == NT_RESULT_OK) r = nt_tree_publish(c->tree, c->size);
    if (r == NT_RESULT_OK) r = use(nt_tree_frame(c->tree), simulation, user);
    nt_tree_destroy(c->tree);
    nt_editor_destroy(editor);
    return r;
}
