/* The catalog widget op, drawn by stock components with the widget-sheet
 * example's looks: its plot, meter, digits and control options, its rule
 * hue, segment hue, bar ink and pulse formulas are compiled from
 * examples/widget-sheet/main.c where they are. */
#include "screen.h"

#define main widget_sheet_main
#include "../../../examples/widget-sheet/main.c"
#undef main

#include <nocturne/paint_mix.h>

enum { KIND_TEXT, KIND_BOX, KIND_RULE, KIND_BUTTON, KIND_ITEM, KIND_CURSOR, KIND_PROGRESS, KIND_BARS, KIND_PIE, KIND_DONUT,
       KIND_SCATTER, KIND_LINE, KIND_DIGITS, KIND_EDGE, KIND_CHECKBOX, KIND_RADIO, KIND_SELECT, KIND_SCROLLBAR };
static const char *const kinds[] = {"text", "box", "rule", "button", "item", "cursor", "progress", "bars", "pie", "donut",
                                    "scatter", "line", "digits", "edge", "checkbox", "radio", "select", "scrollbar"};

/* What a widget's nodes borrow, kept with its element. */
typedef struct Widget {
    Sheet sheet;
    double start, aspect, ink_alpha;
    NtPlotDatum data[128];
    NtChoiceEntry entry;
    NtRgba screen, fill_color, cursor_ink;
    double fill_alpha, pulse_alpha;
    char text[4096], rule[64];
} Widget;

static size_t kind_of(NtSceneArg arg)
{
    if (!nt_scene_present(arg)) return KIND_TEXT;
    const NtByteView v = nt_scene_text(arg);
    for (size_t k = 0; k < sizeof kinds / sizeof *kinds; k++)
        if (strlen(kinds[k]) == v.count && !memcmp(kinds[k], v.data, v.count)) return k;
    return KIND_TEXT;
}

static double number(const NtSceneArgs *a, const char *name, double fallback)
{
    const NtSceneArg v = nt_scene_get(a, name);
    return nt_scene_present(v) ? nt_scene_number(v) : fallback;
}

static bool flag(const NtSceneArgs *a, const char *name, bool fallback)
{
    const NtSceneArg v = nt_scene_get(a, name);
    return nt_scene_present(v) ? nt_scene_bool(v) : fallback;
}

static bool text_is(NtSceneArg v, const char *s)
{
    const NtByteView t = nt_scene_text(v);
    return nt_scene_present(v) && t.count == strlen(s) && !memcmp(t.data, s, t.count);
}

/* The widget fill: the fill color mixed over what is beneath at its
 * alpha, half blocks and braille taking the tint too. */
static NtResult fill_paint(void *user, NtPaintContext *paint, NtCellSize size)
{
    const Widget *w = user;
    static const NtMixOptions tinted = {.ink = NT_MIX_INK_TINTED};
    return nt_paint_mix_fill(paint, (NtCellRect){{0, 0}, size}, w->fill_color, w->fill_alpha, &tinted);
}

/* The rule's stock hue (<nocturne/widget_look.h>) under the hook the text
 * blend shares. */
static NtResult rule_glyph(void *user, NtPaintCell *cell, bool *keep)
{
    Widget *w = user;
    return nt_rule_hue_glyph(&w->sheet.rule, cell, keep);
}

static NtResult slot_paint(void *user, NtPaintContext *paint, NtCellSize size)
{
    Widget *w = user;
    return w->sheet.pulse ? nt_pulse_fill_paint(&w->sheet.breath, paint, size) : NT_RESULT_OK;
}

/* The cursor: one cell whose background takes the ink at
 * 0.5 + 0.25 sin(t / 10 ms), the table sine in degrees, keeping the cell's
 * glyph and foreground. */
static NtResult cursor_blend(void *user, NtPaintBlend *cell)
{
    const Widget *w = user;
    const double alpha = .5 + .25 * nt_table_sin((double)cell->now / 10000.0);
    cell->glyph = cell->beneath_glyph;
    cell->style.foreground = cell->beneath.foreground;
    cell->style.background = nt_rgba_mix(cell->beneath.background, w->cursor_ink, alpha, NULL);
    return NT_RESULT_OK;
}

/* Widget text writes each glyph over what is beneath it:
 * the cell's background is the color the cell read as, the ink is mixed
 * over it at the widget's alpha (0.38 when disabled), and the control's
 * own background fills leave the cell as it was. */
static NtResult text_blend(void *user, NtPaintBlend *cell)
{
    const Widget *w = user;
    if (cell->fill) {
        cell->glyph = cell->beneath_glyph;
        cell->style = cell->beneath;
        return NT_RESULT_OK;
    }
    const NtRgba ink = cell->style.foreground;
    cell->style.background = nt_glyph_flatten(cell->beneath_glyph, cell->beneath, NULL);
    cell->style.foreground = nt_rgba_mix(cell->style.background, ink, w->ink_alpha, NULL);
    return NT_RESULT_OK;
}

/* The scrollbar writes its thumb at the widget's alpha and its track
 * at a quarter, each glyph over what is beneath it as text does. */
static NtResult scroll_blend(void *user, NtPaintBlend *cell)
{
    const Widget *w = user;
    if (cell->fill) {
        cell->glyph = cell->beneath_glyph;
        cell->style = cell->beneath;
        return NT_RESULT_OK;
    }
    const bool thumb = cell->glyph.count == 3 && !memcmp(cell->glyph.data, "\xe2\x96\x88", 3);
    cell->style.background = nt_glyph_flatten(cell->beneath_glyph, cell->beneath, NULL);
    cell->style.foreground = nt_rgba_mix(cell->style.background, w->sheet.ink, thumb ? w->ink_alpha : .25, NULL);
    return NT_RESULT_OK;
}

/* The pie angle: a 16-step bisection on the table sine, clockwise from three o'clock on a y-down screen, less the start. */
static NtResult table_turn(void *user, NtPoint offset, double *turn)
{
    const Widget *w = user;
    const double x = offset.x, y = offset.y * w->aspect * .5, ax = fabs(x), ay = fabs(y);
    double lo = 0, hi = 90;
    for (int k = 0; k < 16; k++) {
        const double middle = (lo + hi) * .5;
        if (ax * nt_table_sin(middle) < ay * nt_table_cos(middle)) lo = middle;
        else hi = middle;
    }
    double angle = (lo + hi) * .5;
    if (x < 0) angle = 180 - angle;
    if (y < 0) angle = 360 - angle;
    angle -= w->start;
    angle -= 360 * floor(angle / 360);
    *turn = angle / 360;
    return NT_RESULT_OK;
}

/* The checkbox and radio write their mark and their text from the
 * fifth column; the fourth keeps what is beneath. */
static NtResult mark_gap(void *user, NtPaintCell *cell, bool *keep)
{
    (void)user;
    if (cell->lead.x == 3 && cell->glyph.count == 1 && cell->glyph.data[0] == ' ') *keep = false;
    return NT_RESULT_OK;
}

static NtResult place(NtTree *tree, NtNodeId parent, int32_t x, int32_t y, uint32_t columns, uint32_t rows, NtNodeId *out)
{
    const NtBoxLayout layout = {.kind = NT_BOX_LAYOUT_STACK, .horizontal = NT_BOX_START, .vertical = NT_BOX_START,
                                .offset = {x, y},
                                .fallback = {.columns = {.min = columns, .max = columns, .bounded = true},
                                             .rows = {.min = rows, .max = rows, .bounded = true}}};
    return nt_box_layout_mount(tree, parent, plain, &layout, out);
}

static NtResult widget_realize(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    Widget *w;
    NtResult r = nt_scene_context_memory(c, sizeof *w, NULL, (void **)&w);
    if (r) return r;
    NtTree *tree = nt_scene_context_tree(c);
    const NtNodeId old = nt_scene_context_node(c);
    if (old.tree && (r = nt_tree_remove(tree, old))) return r;
    const size_t kind = kind_of(nt_scene_get(a, "kind"));
    const int32_t x = (int32_t)number(a, "x", 0), y = (int32_t)number(a, "y", 0);
    const uint32_t columns = (uint32_t)number(a, "width", 20), rows = (uint32_t)number(a, "height", 3);
    const bool selected = flag(a, "selected", false), enabled = flag(a, "old.enabled", true);
    const double minimum = number(a, "min", 0), maximum = number(a, "max", 1), raw = number(a, "value", 0);
    double value = (raw - minimum) / (maximum - minimum);
    value = value < 0 ? 0 : value > 1 ? 1 : value;
    const uint32_t pad = (uint32_t)number(a, "padding", 0);
    const NtSceneArg border_arg = nt_scene_get(a, "border");
    const bool bordered = nt_scene_present(border_arg) && !text_is(border_arg, "none");
    const uint32_t inset = pad + (bordered ? 1 : 0);
    memset(&w->sheet, 0, sizeof w->sheet);
    Sheet *s = &w->sheet;
    s->tree = tree;
    /* The ink: the widget's material slot. */
    uint32_t ink;
    double ink_alpha;
    if ((r = screen_material_static(c, (int)number(a, "old.material", 2), "material", &ink, &ink_alpha))) return r;
    if (ink_alpha != 1) return nt_scene_context_fail(c, "material", "a translucent widget material is not drawn by the catalog vocabulary so far");
    s->ink = RGB(ink);
    s->disabled = !enabled;
    s->pulse = flag(a, "active", false);
    s->active = false;
    s->sweep = number(a, "sweepAngle", 360);
    s->start = number(a, "startAngle", 0);
    s->plus = ((int)number(a, "mode", 0) & 1) != 0;
    const NtSceneArg sampling = nt_scene_get(a, "sampling");
    char inherited[16];
    catalog_text(catalog_record(c, "old.environment"), "sampling", inherited, sizeof inherited, "hybrid");
    const char *mode = nt_scene_present(sampling) && !text_is(sampling, "inherit") ? NULL : inherited;
    if (mode ? !strcmp(mode, "cell") : text_is(sampling, "cell")) s->sampling = NT_SAMPLE_CELL;
    else if (mode ? !strcmp(mode, "half") : text_is(sampling, "half")) s->sampling = NT_SAMPLE_HALF_BLOCK;
    else if (mode ? !strcmp(mode, "braille") : text_is(sampling, "braille")) s->sampling = NT_SAMPLE_BRAILLE;
    else s->sampling = NT_SAMPLE_HYBRID;
    s->reveal = (NtPlotReveal){.start_us = (NtTimeUs)number(a, "old.atUs", 0), .duration_us = (NtTimeUs)(number(a, "revealMs", 0) * 1000),
                               .easing = NT_SMOOTH};
    uint32_t screen = 0x111018;
    catalog_color(catalog_record(c, "old.environment"), "background", &screen);
    w->screen = RGB(screen);
    w->fill_color = RGB(selected ? 0x304844u : 0x142029u);
    w->fill_alpha = number(a, "alpha", .25);
    /* Components that write their own background take the fill as the
     * screen shows it over the solid environment. */
    s->fill = nt_rgba_mix(w->screen, w->fill_color, w->fill_alpha, NULL);
    w->cursor_ink = s->ink;

    NtNodeId at;
    if ((r = place(tree, nt_scene_context_parent(c), x, y, columns, rows, &at))) return r;
    const NtBoxLayout whole = {.kind = NT_BOX_LAYOUT_STACK,
                               .fallback = {.columns = {.min = columns, .max = columns, .bounded = true}, .rows = {.min = rows, .max = rows, .bounded = true}}};
    const NtPaintHook fill = {.before = fill_paint, .after = slot_paint, .user = w, .repaint_us = s->pulse ? 20000 : 0};
    if ((r = nt_box_layout_mount(tree, at, plain, &whole, &s->slot)) || (r = nt_tree_set_paint_hook(tree, s->slot, &fill))) return r;
    s->body = s->slot;
    s->body_columns = columns;
    if (bordered) {
        static const NtBorderStyle styles[] = {NT_BORDER_ROUNDED, NT_BORDER_SQUARE, NT_BORDER_DOUBLE, NT_BORDER_HEAVY};
        const NtByteView b = nt_scene_text(border_arg);
        const NtBorderStyle style = styles[b.count == 6 && !memcmp(b.data, "square", 6) ? 1 : b.count == 6 && !memcmp(b.data, "double", 6) ? 2 :
                                           b.count == 5 && !memcmp(b.data, "heavy", 5) ? 3 : 0];
        const NtMixFrameOptions frame = {.glyphs = nt_border_glyphs(style), .ink = {.color = s->ink, .alpha = s->disabled ? .38 : 1}};
        NtNodeId node;
        if ((r = nt_mix_frame_mount(tree, s->slot, plain, &frame, &node))) return r;
    }
    if (inset) {
        if (columns <= 2 * inset || rows <= 2 * inset) return nt_scene_context_bind(c, at);
        const NtBoxLayout inner = {.kind = NT_BOX_LAYOUT_STACK, .padding = {.left = inset, .top = inset, .right = inset, .bottom = inset},
                                   .fallback = {.columns = {.min = columns - 2 * inset, .max = columns - 2 * inset, .bounded = true},
                                                .rows = {.min = rows - 2 * inset, .max = rows - 2 * inset, .bounded = true}}};
        if ((r = nt_box_layout_mount(tree, s->slot, plain, &inner, &s->body))) return r;
        s->body_columns = columns - 2 * inset;
    }
    const uint32_t body_rows = rows - 2 * inset;
    const NtByteView text = nt_scene_text(nt_scene_get(a, "text"));
    const size_t n = text.count < sizeof w->text ? text.count : sizeof w->text - 1;
    memcpy(w->text, text.data, n);
    w->text[n] = 0;
    const NtByteView label_text = {w->text, n};
    const NtControlStyle style = control_style(s);
    const NtPaintHook text_hook = {.blend = text_blend, .user = w};
    w->ink_alpha = enabled ? 1 : .38;
    w->start = s->start;
    w->aspect = 2;
    NtNodeId node;
    sheet_looks(s);
    switch (kind) {
    case KIND_TEXT: {
        const NtLabelOptions o = {.text = label_text, .style = {.width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO}, .wrap = NT_WRAP_NONE,
                                  .align = NT_TEXT_ALIGN_START, .direction = NT_DIRECTION_AUTO, .tab_stop = 4, .ellipsis = false,
                                  .color = {.foreground = s->ink, .background = s->fill}}};
        if (!(r = nt_label_mount(tree, s->body, plain, &o, &node))) r = nt_tree_set_paint_hook(tree, node, &text_hook);
        break;
    }
    case KIND_BOX: break;
    case KIND_RULE: {
        /* The rule steps through six glyphs every 150 ms, starting mode glyphs on. */
        static const char *const glyphs[] = {"─", "·", "_", "‾", "-", "━"};
        const int shift = (int)number(a, "mode", 0) % 6;
        w->rule[0] = 0;
        for (int k = 0; k < 6; k++) strcat(w->rule, glyphs[(k + shift) % 6]);
        const NtRuleOptions rule = {.color = {.foreground = s->ink, .background = s->fill}, .pattern = nt_glyph_pattern(w->rule, 150000)};
        /* Each glyph is written over what is beneath it. */
        const NtPaintHook hue = {.glyph = rule_glyph, .blend = text_blend, .user = w, .repaint_us = 20000};
        if (!(r = nt_rule_mount(tree, s->body, plain, rule, &node))) r = nt_tree_set_paint_hook(tree, node, &hue);
        break;
    }
    case KIND_BUTTON:
        if (!(r = nt_button_mount(tree, s->body, control, label_text, &style, &node))) r = nt_tree_set_paint_hook(tree, node, &text_hook);
        break;
    case KIND_ITEM:
        if (!(r = nt_item_mount(tree, s->body, control, label_text, &style, selected, &node))) r = nt_tree_set_paint_hook(tree, node, &text_hook);
        break;
    case KIND_CHECKBOX: {
        const NtPaintHook gap = {.glyph = mark_gap, .blend = text_blend, .user = w};
        if (!(r = nt_checkbox_mount(tree, s->body, control, label_text, &style, selected, &node))) r = nt_tree_set_paint_hook(tree, node, &gap);
        break;
    }
    case KIND_RADIO: case KIND_SELECT: {
        const bool radio = kind == KIND_RADIO;
        w->entry = (NtChoiceEntry){.label = label_text, .disabled = false};
        const NtChoiceOptions o = {.kind = radio ? NT_CHOICE_RADIO : NT_CHOICE_SELECT, .entries = &w->entry, .count = 1,
                                   .selected = radio && !selected ? NT_CHOICE_NONE : 0, .visible_rows = 0, .style = &style};
        const NtPaintHook gap = {.glyph = radio ? mark_gap : NULL, .blend = text_blend, .user = w};
        if (!(r = nt_choice_mount(tree, s->body, control, &o, &node))) r = nt_tree_set_paint_hook(tree, node, &gap);
        break;
    }
    case KIND_CURSOR: {
        const NtCursorOptions o = {.style = {.foreground = s->fill, .background = s->fill}, .visible = true, .glyph = nt_glyph_text("▀")};
        const NtPaintHook blend = {.blend = cursor_blend, .user = w, .repaint_us = 10000};
        NtNodeId cell;
        if (!(r = region(s, 1, 1, &cell)) && !(r = nt_cursor_mount(tree, cell, plain, o, &node))) r = nt_tree_set_paint_hook(tree, node, &blend);
        break;
    }
    case KIND_SCROLLBAR: {
        /* A one-cell thumb at row value * (rows - 1); the track is the ink at a quarter. */
        const NtScrollBarOptions o = {.content = 100 * body_rows, .viewport = 100, .offset = (uint32_t)(value * (100.0 * body_rows - 100) + .5),
                                      .thumb = {.foreground = s->ink, .background = s->fill},
                                      .track = {.foreground = nt_rgba_mix(s->fill, s->ink, .25, NULL), .background = s->fill}, .vertical = true};
        NtNodeId column;
        if (!(r = region(s, 1, body_rows, &column))) {
            const NtPaintHook blend = {.blend = scroll_blend, .user = w};
            if (!(r = nt_scrollbar_mount(tree, column, plain, o, &node))) r = nt_tree_set_paint_hook(tree, node, &blend);
        }
        break;
    }
    case KIND_DIGITS: {
        NtDigitsOptions o = digits_options(s);
        o.value = (int64_t)(raw < 0 ? -raw : raw) % 100;
        r = nt_digits_mount(tree, s->body, plain, &o, &s->chart);
        break;
    }
    case KIND_PROGRESS: {
        NtNodeId row;
        w->data[0] = (NtPlotDatum){.point = {0, value}, .color = mix(s->ink, RGB(0xe4e8bfu), value * .3)};
        const NtPlotOptions o = meter_options(s, w->data);
        if (!(r = region(s, s->body_columns, 1, &row))) r = nt_plot_mount(tree, row, plain, &o, &s->chart);
        break;
    }
    default: {
        /* The chart kinds: the widget's data as the plot's points. */
        const NtSceneArg data = nt_scene_get(a, "data");
        const size_t count = nt_scene_items(data);
        size_t points = 0;
        NtPlotKind plot = NT_PLOT_LINE;
        if (kind == KIND_BARS || kind == KIND_LINE) {
            for (size_t i = 0; i < count; i++)
                w->data[points++] = (NtPlotDatum){.point = {count > 1 ? (double)i / (double)(count - 1) : 0, nt_scene_number(nt_scene_item(data, i))}, .color = s->ink};
            plot = kind == KIND_BARS ? NT_PLOT_BARS : NT_PLOT_LINE;
        } else if (kind == KIND_PIE || kind == KIND_DONUT) {
            for (size_t i = 0; i < count; i++) {
                const double weight = nt_scene_number(nt_scene_item(data, i));
                NtRgba color;
                if ((r = oklch(.72, .09, (double)((i * 79 + 180) % 360), &color))) return r;
                if (weight > 0) w->data[points++] = (NtPlotDatum){.point = {(double)i, weight}, .color = color};
            }
            plot = kind == KIND_PIE ? NT_PLOT_PIE : NT_PLOT_DONUT;
        } else if (kind == KIND_SCATTER) {
            for (size_t i = 0; i + 1 < count; i += 2)
                w->data[points++] = (NtPlotDatum){.point = {nt_scene_number(nt_scene_item(data, i)), nt_scene_number(nt_scene_item(data, i + 1))}, .color = s->ink};
            plot = NT_PLOT_SCATTER;
        } else {
            /* Edges run downward from the top: y is 1 - v. With no points, the diagonal. */
            for (size_t i = 0; i + 1 < count; i += 2)
                w->data[points++] = (NtPlotDatum){.point = {nt_scene_number(nt_scene_item(data, i)), 1 - nt_scene_number(nt_scene_item(data, i + 1))}, .color = s->ink};
            if (!points) {
                w->data[points++] = (NtPlotDatum){.point = {0, 1}, .color = s->ink};
                w->data[points++] = (NtPlotDatum){.point = {1, 0}, .color = s->ink};
            }
            plot = NT_PLOT_EDGES;
        }
        NtPlotOptions o = plot_options(s, plot, w->data, points);
        o.marker = s->plus ? NT_PLOT_MARK_PLUS : NT_PLOT_MARK_POINT;
        if (kind == KIND_DONUT) o.hole_ratio = number(a, "innerRadius", .6164414002968976);
        if (kind == KIND_PIE || kind == KIND_DONUT) {
            o.turn = table_turn;
            o.turn_user = w;
            o.start_degrees = 0;
        }
        r = nt_plot_mount(tree, s->body, plain, &o, &s->chart);
        break;
    }
    }
    return r ? r : nt_scene_context_bind(c, at);
}

static NtResult integer_in(NtSceneContext *c, const NtSceneArgs *a, const char *name, double low, double high)
{
    const NtSceneArg v = nt_scene_get(a, name);
    if (!nt_scene_present(v)) return NT_RESULT_OK;
    const double x = nt_scene_number(v);
    return x >= low && x <= high && x == floor(x) ? NT_RESULT_OK : nt_scene_context_fail(c, name, "Invalid integer parameter");
}

static NtResult number_in(NtSceneContext *c, const NtSceneArgs *a, const char *name, double low, double high)
{
    const NtSceneArg v = nt_scene_get(a, name);
    if (!nt_scene_present(v)) return NT_RESULT_OK;
    const double x = nt_scene_number(v);
    return x >= low && x <= high ? NT_RESULT_OK : nt_scene_context_fail(c, name, "Invalid numeric parameter");
}

/* planWidget's rules, and what the vocabulary does not draw yet. */
static NtResult widget_check(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtResult r = integer_in(c, a, "id", 1, 65535);
    if (!r) r = integer_in(c, a, "x", -2147483648.0, 2147483647.0);
    if (!r) r = integer_in(c, a, "y", -2147483648.0, 2147483647.0);
    if (!r) r = integer_in(c, a, "width", 1, 2147483647.0);
    if (!r) r = integer_in(c, a, "height", 1, 2147483647.0);
    if (!r) r = integer_in(c, a, "padding", 0, 8);
    if (!r) r = number_in(c, a, "alpha", 0, 1);
    if (!r) r = integer_in(c, a, "material", 0, 15);
    if (!r) r = integer_in(c, a, "mode", 0, 15);
    if (!r) r = number_in(c, a, "value", -1000000, 1000000);
    if (!r) r = number_in(c, a, "min", -1000000, 1000000);
    if (!r) r = number_in(c, a, "max", -1000000, 1000000);
    if (!r) r = number_in(c, a, "innerRadius", 0, .98);
    if (!r) r = number_in(c, a, "startAngle", -36000, 36000);
    if (!r) r = number_in(c, a, "sweepAngle", 0, 360);
    if (!r) r = number_in(c, a, "revealMs", 0, 60000);
    const NtSceneArg data = nt_scene_get(a, "data");
    if (!r && nt_scene_present(data)) {
        if (nt_scene_items(data) > 128) r = nt_scene_context_fail(c, "data", "Widget data capacity");
        for (size_t i = 0; !r && i < nt_scene_items(data); i++) {
            const double v = nt_scene_number(nt_scene_item(data, i));
            if (!(v >= -1000000 && v <= 1000000)) r = nt_scene_context_fail(c, "data", "Widget data range");
        }
    }
    return r;
}

/* A widget keeps its creation time for its reveal; replay restarts it. */
static NtResult widget_apply(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    char id[64];
    catalog_record_id("widget", nt_scene_number(nt_scene_get(a, "id")), id);
    const NtJson *record = catalog_record(c, id);
    if (!record) return NT_RESULT_OK;
    const double lo = catalog_number(record, "min", 0), hi = catalog_number(record, "max", 1);
    if (!(hi > lo)) return nt_scene_context_fail(c, "max", "Widget max must exceed min");
    char kind[16];
    catalog_text(record, "kind", kind, sizeof kind, "text");
    const bool plot = strcmp(kind, "progress") == 0 || !strcmp(kind, "bars") || !strcmp(kind, "pie") || !strcmp(kind, "donut") ||
                      !strcmp(kind, "scatter") || !strcmp(kind, "line") || !strcmp(kind, "digits") || !strcmp(kind, "edge");
    const bool circular = !strcmp(kind, "pie") || !strcmp(kind, "donut");
    if (!plot && (nt_scene_present(nt_scene_get(a, "sampling")) || nt_scene_present(nt_scene_get(a, "revealMs")) ||
                  nt_scene_present(nt_scene_get(a, "replay"))))
        return nt_scene_context_fail(c, NULL, "Plot sampling/reveal settings require a geometric widget");
    if (!circular && (nt_scene_present(nt_scene_get(a, "cellAspect")) || nt_scene_present(nt_scene_get(a, "startAngle")) ||
                      nt_scene_present(nt_scene_get(a, "sweepAngle"))))
        return nt_scene_context_fail(c, NULL, "Circular shape settings require pie/donut");
    if (strcmp(kind, "donut") && nt_scene_present(nt_scene_get(a, "innerRadius")))
        return nt_scene_context_fail(c, "innerRadius", "innerRadius requires donut");
    if (!strcmp(kind, "edge")) {
        /* data is x, y, x, y ...; an edge takes two points. */
        const uint32_t data = nt_json_field(record, 0, "data");
        if (data != NT_JSON_NONE && nt_json_token(record, data)->count % 4)
            return nt_scene_context_fail(c, "data", "An edge takes two points, so four numbers (x, y, x, y), and some are left over");
    }
    const bool replay = nt_scene_bool(nt_scene_get(a, "replay"));
    if (catalog_number(record, "old.atUs", -1) >= 0 && !replay) return NT_RESULT_OK;
    CatalogText t = {0};
    catalog_put(&t, "{\"op\":\"catalog.widget\",\"id\":\"%s\",\"old.atUs\":%lld}", id, (long long)nt_scene_context_time(c));
    const NtResult r = catalog_run(c, &t);
    catalog_text_free(&t);
    return r;
}

NtResult catalog_register_core(NtScene *scene)
{
    const CatalogOp widget = {
        .name = "widget",
        .supported = "id kind x y width height padding alpha border material enabled selected active text value min max data mode "
                     "sampling innerRadius startAngle sweepAngle revealMs replay",
        .drives = "nt_label_mount nt_rule_mount nt_button_mount nt_item_mount nt_checkbox_mount nt_choice_mount nt_cursor_mount "
                  "nt_scrollbar_mount nt_plot_mount nt_digits_mount nt_mix_frame_mount nt_paint_mix_fill; widget-sheet looks",
        .check = widget_check, .apply = widget_apply, .realize = widget_realize, .layer = "content"};
    return catalog_implement(scene, &widget);
}
