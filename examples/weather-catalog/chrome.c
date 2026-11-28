/* The study screen's chrome over the scene: the original Workbench header
 * bar on row 0 and the stock compact prompt on the bottom rows, drawn by
 * the SDK's label and prompt components after the scene, as the original
 * drew its UI after weather. The looks are the prompt stream's options
 * (examples/prompt-catalog), repeated here as data. */
#include "scene.h"

#include <nocturne/component.h>
#include <nocturne/controls.h>
#include <nocturne/layout.h>
#include <nocturne/notification.h>
#include <nocturne/paint_mix.h>
#include <nocturne/prompt.h>
#include <nocturne/widgets.h>

#include <string.h>

#define TEXT(s) ((NtByteView){(s), sizeof(s) - 1})

static const NtMountOptions plain = {.enabled = true, .focusable = false, .hit_testable = false};
static const NtMountOptions focusable = {.enabled = true, .focusable = true, .hit_testable = true};

typedef struct Chrome {
    double prompt_alpha;
    const char *draft;
    NtTree *tree;
    NtNodeId layers;
    const NtCellLayer *scene;
    NtCellSize size;
} Chrome;

static NtResult scene_measure(const void *state, NtMeasureContext *m, NtConstraints bounds, NtCellSize *out)
{
    (void)state; (void)m;
    *out = (NtCellSize){bounds.columns.max, bounds.rows.max};
    return NT_RESULT_OK;
}

static NtResult scene_layout(const void *state, NtLayoutContext *l, NtCellSize area)
{
    (void)state; (void)l; (void)area;
    return NT_RESULT_OK;
}

static size_t utf8(uint32_t s, char out[4])
{
    if (s < 0x80) { out[0] = (char)s; return 1; }
    if (s < 0x800) { out[0] = (char)(0xc0 | s >> 6); out[1] = (char)(0x80 | (s & 63)); return 2; }
    out[0] = (char)(0xe0 | s >> 12); out[1] = (char)(0x80 | ((s >> 6) & 63)); out[2] = (char)(0x80 | (s & 63));
    return 3;
}

/* The scene, cell for cell, as the bottom layer. */
static NtResult scene_paint(const void *state, NtPaintContext *paint, NtCellSize size)
{
    const Chrome *c = state;
    for (int32_t y = 0; y < (int32_t)size.rows; ++y)
        for (int32_t x = 0; x < (int32_t)size.columns; ++x) {
            NtLayerCell cell;
            NtResult r = nt_cell_layer_get(c->scene, (NtCellPoint){x, y}, &cell);
            if (r == NT_RESULT_OK) r = nt_paint_fill(paint, (NtCellRect){{x, y}, {1, 1}}, cell.background);
            if (r == NT_RESULT_OK && cell.scalar != 32) {
                char bytes[4];
                r = nt_paint_glyph(paint, (NtCellPoint){x, y}, (NtByteView){bytes, utf8(cell.scalar, bytes)}, 1,
                                   (NtCellStyle){.foreground = cell.foreground, .background = cell.background});
            }
            if (r != NT_RESULT_OK) return r;
        }
    return NT_RESULT_OK;
}

/* The header bar: 0x0b1118 mixed in at 0.9, tinting half blocks and
 * braille, then the title, each glyph folding the ink it covers into the
 * background first, as the original wrote text over a painted cell. */
static NtResult header_paint(void *user, NtPaintContext *paint, NtCellSize size)
{
    const Chrome *c = user;
    static const NtMixOptions tinted = {.ink = NT_MIX_INK_TINTED};
    NtResult r = nt_paint_mix_fill(paint, (NtCellRect){{0, 0}, size}, rgb(0x0b1118), .9, &tinted);
    const char *title = c->size.columns < 60 ? "NOCTURNE | F1 help" : "NOCTURNE | F1 Help | F6 Reader";
    for (int32_t i = 0; r == NT_RESULT_OK && title[i] && i + 1 < (int32_t)size.columns - 1; ++i)
        r = nt_paint_mix_glyph(paint, (NtCellPoint){i + 1, 0}, (NtByteView){&title[i], 1}, rgb(0xbcc3bb), 1, NULL);
    return r;
}

static NtResult band(Chrome *c, NtBoxInsets padding, NtBoxItem item, NtBoxAlign cross, NtNodeId *out)
{
    const NtBoxLayout layout = {.kind = NT_BOX_LAYOUT_STACK, .padding = padding, .vertical = cross, .fallback = item};
    return nt_box_layout_mount(c->tree, c->layers, plain, &layout, out);
}

static NtResult header(Chrome *c)
{
    static NtPaintHook hook;
    hook = (NtPaintHook){.after = header_paint, .user = c};
    const uint32_t w = c->size.columns;
    NtNodeId slot, bar;
    const NtBoxLayout row = {.kind = NT_BOX_LAYOUT_STACK, .fallback = {.columns = {.min = w, .max = w, .bounded = true}, .rows = {.min = 1, .max = 1, .bounded = true}, .grow_columns = false, .grow_rows = false}};
    NtResult r = band(c, (NtBoxInsets){0}, (NtBoxItem){.columns = {.min = w, .max = w, .bounded = true}, .rows = {.min = 1, .max = 1, .bounded = true}, .grow_columns = false, .grow_rows = false}, NT_BOX_START, &slot);
    if (r == NT_RESULT_OK) r = nt_box_layout_mount(c->tree, slot, plain, &row, &bar);
    if (r == NT_RESULT_OK) r = nt_tree_set_paint_hook(c->tree, bar, &hook);
    return r;
}

/* The compact prompt's caret breathes: 0xaaa0a2 tinted into the cell at
 * 0.25 + 0.15 sin(t / 12000 degrees). */
static NtResult breathe(void *user, NtCaretState *caret)
{
    (void)user;
    caret->tint_alpha = caret->motion == NT_MOTION_FULL ?
        .25 + .15 * sin(fmod((double)caret->now / 12000.0, 360.0) * PI / 180.0) : .4;
    return NT_RESULT_OK;
}

static NtResult prompt(Chrome *c, NtEditor *editor)
{
    NtPromptOptions o = nt_prompt_options_default();
    o.editor = editor;
    o.flow = NT_PROMPT_MARQUEE;
    o.insets = (NtBoxInsets){.left = 2, .top = 0, .right = 1, .bottom = 0};
    o.fill = (NtTint){.color = rgb(0x0b121b), .alpha = c->prompt_alpha ? c->prompt_alpha : .22};
    o.fill_mix.ink = NT_MIX_INK_TINTED;
    o.text = (NtTint){.color = rgb(0xe4dacc), .alpha = 1};
    o.selection = (NtTint){.color = rgb(0x43637f), .alpha = .8};
    o.caret = (NtCaretOptions){.shape = NT_CARET_TINT, .color = rgb(0xaaa0a2), .style = breathe};
    o.min_rows = 1;
    o.max_rows = 8 < c->size.rows - 5 ? 8 : c->size.rows - 5;
    o.labels[o.label_count++] = (NtPromptLabel){.text = TEXT(">"), .anchor = NT_PROMPT_TOP_LEFT, .max_columns = 1,
                                                .ink = {.color = rgb(0xbbd7c5), .alpha = 1}, .above = true};
    o.repaint_us = 20000;
    NtNodeId slot, node;
    const uint32_t w = c->size.columns;
    NtResult r = band(c, (NtBoxInsets){.left = 0, .top = 0, .right = 0, .bottom = 2}, (NtBoxItem){.columns = {.min = w, .max = w, .bounded = true}, .rows = {.min = 0, .max = 0, .bounded = false}, .grow_columns = false, .grow_rows = false},
                      NT_BOX_END, &slot);
    if (r == NT_RESULT_OK) r = nt_prompt_mount(c->tree, slot, focusable, &o, &node);
    if (r == NT_RESULT_OK) r = nt_tree_tick(c->tree, 0, NT_MOTION_FULL);
    if (r == NT_RESULT_OK) r = nt_tree_publish(c->tree, c->size);
    if (r == NT_RESULT_OK) r = nt_tree_set_focus(c->tree, node);
    if (r == NT_RESULT_OK && c->draft)
        r = nt_prompt_draft(c->tree, node, (NtByteView){c->draft, strlen(c->draft)}, strlen(c->draft));
    return r;
}

/* The fallback status line: the bottom row from column 1, unframed and
 * unfilled, in material 2, carrying one message posted at the start. */
static NtResult status_line(Chrome *c, const char *text)
{
    const uint32_t w = c->size.columns - 2;
    const NtBoxLayout layout = {.kind = NT_BOX_LAYOUT_STACK, .padding = {.left = 1, .top = c->size.rows - 1, .right = 0, .bottom = 0},
                                .fallback = {.columns = {.min = w, .max = w, .bounded = true}, .rows = {.min = 1, .max = 1, .bounded = true}, .grow_columns = false, .grow_rows = false}};
    NtStatusAreaOptions o = {0};
    o.fill = (NtTint){.color = rgb(0x122028), .alpha = 0};
    o.fill_mix.ink = NT_MIX_INK_TINTED;
    o.border = nt_border_glyphs(NT_BORDER_ROUNDED);
    o.border_ink = (NtTint){.color = rgb(0x71c2bc), .alpha = .7};
    o.layout = NT_STATUS_ORDERED;
    o.speed_x = 8;
    o.speed_y = 1;
    o.fade_us = 500000;
    o.gap_us = 300000;
    o.text = (NtTint){.color = rgb(0x71c2bc), .alpha = 1};
    o.action_border = nt_border_glyphs(NT_BORDER_ROUNDED);
    o.action = (NtStatusActionStyle){.fill = {.color = rgb(0x27433d), .alpha = .78}, .border = {.color = rgb(0x71c2bc), .alpha = .9}, .label = {.color = rgb(0x71c2bc), .alpha = 1}};
    o.action_used = (NtStatusActionStyle){.fill = {.color = rgb(0x17262b), .alpha = .78}, .border = {.color = rgb(0x71c2bc), .alpha = .4}, .label = {.color = rgb(0x71c2bc), .alpha = .45}};
    NtNodeId slot, area;
    NtResult r = nt_box_layout_mount(c->tree, c->layers, plain, &layout, &slot);
    if (r == NT_RESULT_OK) r = nt_status_area_mount(c->tree, slot, focusable, &o, &area);
    if (r == NT_RESULT_OK) r = nt_tree_tick(c->tree, 0, NT_MOTION_FULL);
    if (r == NT_RESULT_OK) r = nt_tree_publish(c->tree, c->size);
    const NtStatusMessage m = {.text = {text, strlen(text)}, .mode = NT_STATUS_HORIZONTAL};
    if (r == NT_RESULT_OK) r = nt_status_post(c->tree, area, &m, NULL);
    return r;
}

/* Text widgets: each glyph written over the scene, folding the ink it
 * covers into the background, in the label's color. */
typedef struct Labels { const Scene *scene; } Labels;
static Labels labels;

static NtResult labels_paint(void *user, NtPaintContext *paint, NtCellSize size)
{
    const Labels *l = user;
    (void)size;
    NtResult r = NT_RESULT_OK;
    for (int k = 0; k < l->scene->label_count && r == NT_RESULT_OK; ++k) {
        const char *text = l->scene->labels[k].text;
        for (int32_t i = 0; text[i] && r == NT_RESULT_OK; ++i)
            r = nt_paint_mix_glyph(paint, (NtCellPoint){l->scene->labels[k].x + i, l->scene->labels[k].y},
                                   (NtByteView){&text[i], 1}, rgb(l->scene->labels[k].color), 1, NULL);
    }
    return r;
}

NtResult chrome_compose(const Scene *scene, const NtCellLayer *layer, NtTree **tree_out, NtEditor **editor_out)
{
    static Chrome chrome;
    Chrome *c = &chrome;
    memset(c, 0, sizeof(*c));
    c->scene = layer;
    c->size = scene->size;
    c->prompt_alpha = scene->prompt_alpha;
    c->draft = scene->draft;
    NtNodeId root, leaf;
    const NtPanelOptions screen = {.fill = rgb(scene->background)};
    const NtBoxLayout stack = {.kind = NT_BOX_LAYOUT_STACK,
                               .fallback = {.columns = {.min = c->size.columns, .max = c->size.columns, .bounded = true}, .rows = {.min = c->size.rows, .max = c->size.rows, .bounded = true},
                                            .grow_columns = false, .grow_rows = false}};
    static const NtComponentOps ops = {.measure = scene_measure, .layout = scene_layout, .update = NULL, .paint = scene_paint, .event = NULL, .dispose = NULL};
    NtEditor *editor = NULL;
    NtResult r = nt_tree_create(NULL, &c->tree);
    if (r == NT_RESULT_OK) r = nt_editor_create(NULL, (NtByteView){0}, NULL, &editor);
    if (r == NT_RESULT_OK) r = nt_panel_mount(c->tree, (NtNodeId){0}, plain, &screen, &root);
    if (r == NT_RESULT_OK) r = nt_box_layout_mount(c->tree, root, plain, &stack, &c->layers);
    if (r == NT_RESULT_OK) r = nt_tree_mount(c->tree, c->layers, &ops, c, plain, &leaf);
    static NtPaintHook text_hook;
    NtNodeId text_slot, text_layer;
    labels = (Labels){scene};
    text_hook = (NtPaintHook){.after = labels_paint, .user = &labels};
    if (r == NT_RESULT_OK && scene->label_count) {
        r = band(c, (NtBoxInsets){0}, (NtBoxItem){.columns = {.min = c->size.columns, .max = c->size.columns, .bounded = true},
                                                   .rows = {.min = c->size.rows, .max = c->size.rows, .bounded = true}, .grow_columns = false, .grow_rows = false},
                 NT_BOX_START, &text_slot);
        const NtBoxLayout whole = {.kind = NT_BOX_LAYOUT_STACK,
                                   .fallback = {.columns = {.min = c->size.columns, .max = c->size.columns, .bounded = true},
                                                .rows = {.min = c->size.rows, .max = c->size.rows, .bounded = true}, .grow_columns = false, .grow_rows = false}};
        if (r == NT_RESULT_OK) r = nt_box_layout_mount(c->tree, text_slot, plain, &whole, &text_layer);
        if (r == NT_RESULT_OK) r = nt_tree_set_paint_hook(c->tree, text_layer, &text_hook);
    }
    if (r == NT_RESULT_OK) r = prompt(c, editor);
    if (r == NT_RESULT_OK && scene->status_text) r = status_line(c, scene->status_text);
    if (r == NT_RESULT_OK) r = header(c);
    if (r == NT_RESULT_OK) r = nt_tree_tick(c->tree, scene->now, NT_MOTION_FULL);
    if (r == NT_RESULT_OK) r = nt_tree_publish(c->tree, c->size);
    *tree_out = c->tree;
    *editor_out = editor;
    return r;
}
