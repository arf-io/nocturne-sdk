#include "scene_fields.h"

#include <nocturne/color_reduction.h>
#include <nocturne/notification.h>
#include <nocturne/stage_look.h>
#include <nocturne/viewport.h>
#include <nocturne/window.h>

#include <stdlib.h>

/* Element ops for the stock components of the core library. Each table
 * mirrors the component's options record field for field; absent fields
 * read as the record's zero value, so a document states only what differs
 * from the stock look. Glyph ramps, patterns, border sets, marks, colors,
 * averaging rules and chart options are data; callbacks are named. */


/* ---- shared records ---- */

const NtSceneField style_fields[] = {
    FLD("foreground", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, "Glyph color."),
    FLD("background", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, "Cell background."),
};
const NtSceneField insets_fields[] = {
    FLD("left", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, NULL), FLD("top", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, NULL),
    FLD("right", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, NULL), FLD("bottom", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, NULL),
};
const NtSceneField width_fields[] = {
    FLD("ambiguous", NT_SCENE_INTEGER, B, 1, 2, NULL, "1", "Columns of East Asian ambiguous characters."),
    FLD("emoji", NT_SCENE_INTEGER, B, 1, 2, NULL, "2", "Columns of emoji presentation."),
};
const NtSceneField pattern_fields[4] = {
    {.name = "glyphs", .type = NT_SCENE_GLYPH, .flags = NT_SCENE_LIST, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = "Glyphs repeated along the run; none selects the stock glyph.",
     .fields = NULL, .field_count = 0, .min_items = 0, .max_items = NT_GLYPH_PATTERN_STEPS, .property = 0},
    FLD("offset", NT_SCENE_INTEGER, B, -2147483647.0, 2147483647.0, NULL, NULL, "Shift of the first cell."),
    FLD("stepUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, "Microseconds per one-cell travel; zero is still."),
    FLD("backward", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, "Travel toward the start."),
};
const NtSceneField ramp_fields[] = {
    FLD("kind", NT_SCENE_CHOICE, 0, 0, 0, "solid eighths-right eighths-up braille-right braille-up shade squares line ascii",
        NULL, "A stock ramp, used when steps are absent."),
    {.name = "steps", .type = NT_SCENE_GLYPH, .flags = NT_SCENE_LIST, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = "Coverage steps from empty to full.", .fields = NULL, .field_count = 0, .min_items = 2,
     .max_items = NT_GLYPH_RAMP_STEPS, .property = 0},
};
const NtSceneField border_fields[] = {
    FLD("style", NT_SCENE_CHOICE, 0, 0, 0, "square rounded double heavy ascii", NULL, "A stock stroke set; strokes override it."),
    FLD("horizontal", NT_SCENE_GLYPH, 0, 0, 0, NULL, NULL, NULL), FLD("vertical", NT_SCENE_GLYPH, 0, 0, 0, NULL, NULL, NULL),
    FLD("topLeft", NT_SCENE_GLYPH, 0, 0, 0, NULL, NULL, NULL), FLD("topRight", NT_SCENE_GLYPH, 0, 0, 0, NULL, NULL, NULL),
    FLD("bottomLeft", NT_SCENE_GLYPH, 0, 0, 0, NULL, NULL, NULL), FLD("bottomRight", NT_SCENE_GLYPH, 0, 0, 0, NULL, NULL, NULL),
};
const NtSceneField extent_fields[] = {
    FLD("min", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, NULL),
    FLD("max", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, NULL),
    FLD("bounded", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, "min == max with bounded fixes the extent."),
};
const NtSceneField item_fields[] = {
    OBJ("columns", extent_fields, NULL), OBJ("rows", extent_fields, NULL),
    FLD("growColumns", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL), FLD("growRows", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
};
#define MARK(n) FLD(n, NT_SCENE_STRING, B, 0, NT_MARK_BYTES, NULL, NULL, NULL)
const NtSceneField marks_fields[] = {
    MARK("buttonOpen"), MARK("buttonClose"), MARK("itemOff"), MARK("itemOn"), MARK("checkboxOff"), MARK("checkboxOn"),
    MARK("radioOff"), MARK("radioOn"), MARK("listOff"), MARK("listOn"), MARK("choiceDisabled"), MARK("selectClosed"),
    MARK("selectOpen"),
};
const NtSceneField control_style_fields[] = {
    OBJ("normal", style_fields, NULL), OBJ("focused", style_fields, NULL), OBJ("engaged", style_fields, NULL),
    OBJ("width", width_fields, NULL),
    OBJ("marks", marks_fields, "Marks drawn exactly as given (absent ones empty); absent selects the stock marks."),
};
const NtSceneField label_style_fields[] = {
    OBJ("width", width_fields, NULL),
    FLD("wrap", NT_SCENE_CHOICE, 0, 0, 0, "none word cluster", NULL, NULL),
    FLD("align", NT_SCENE_CHOICE, 0, 0, 0, "start center end", NULL, NULL),
    FLD("direction", NT_SCENE_CHOICE, 0, 0, 0, "auto ltr rtl", NULL, NULL),
    FLD("tabStop", NT_SCENE_INTEGER, B, 1, 256, NULL, "4", NULL),
    FLD("ellipsis", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    FLD("foreground", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, NULL),
    FLD("background", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, NULL),
};
const NtSceneField title_fields[] = {
    FLD("text", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, NULL), OBJ("style", label_style_fields, NULL),
};

NtCellStyle style_of(NtSceneArg o)
{
    return (NtCellStyle){.foreground = nt_scene_color(nt_scene_member(o, "foreground")), .background = nt_scene_color(nt_scene_member(o, "background"))};
}

NtBoxInsets insets_of(NtSceneArg o)
{
    return (NtBoxInsets){.left = (uint32_t)nt_scene_integer(nt_scene_member(o, "left")), .top = (uint32_t)nt_scene_integer(nt_scene_member(o, "top")),
                         .right = (uint32_t)nt_scene_integer(nt_scene_member(o, "right")), .bottom = (uint32_t)nt_scene_integer(nt_scene_member(o, "bottom"))};
}

NtWidthPolicy width_of(NtSceneArg o)
{
    NtWidthPolicy w = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO};
    if (nt_scene_present(nt_scene_member(o, "ambiguous"))) w.ambiguous = (NtWidthChoice)nt_scene_integer(nt_scene_member(o, "ambiguous"));
    if (nt_scene_present(nt_scene_member(o, "emoji"))) w.emoji = (NtWidthChoice)nt_scene_integer(nt_scene_member(o, "emoji"));
    return w;
}

NtGlyphPattern pattern_of(NtSceneArg o)
{
    NtGlyphPattern p = {0};
    const NtSceneArg glyphs = nt_scene_member(o, "glyphs");
    for (size_t i = 0; i < nt_scene_items(glyphs) && i < NT_GLYPH_PATTERN_STEPS; i++) p.glyphs[p.count++] = nt_scene_glyph(nt_scene_item(glyphs, i));
    p.offset = (int32_t)nt_scene_integer(nt_scene_member(o, "offset"));
    p.step_us = (NtTimeUs)nt_scene_integer(nt_scene_member(o, "stepUs"));
    p.backward = nt_scene_bool(nt_scene_member(o, "backward"));
    return p;
}

NtGlyphRamp ramp_of(NtSceneArg o)
{
    NtGlyphRamp r = {0};
    const NtSceneArg steps = nt_scene_member(o, "steps");
    if (nt_scene_items(steps)) {
        for (size_t i = 0; i < nt_scene_items(steps) && i < NT_GLYPH_RAMP_STEPS; i++) r.steps[r.count++] = nt_scene_glyph(nt_scene_item(steps, i));
    } else if (nt_scene_present(nt_scene_member(o, "kind"))) r = nt_glyph_ramp((NtGlyphRampKind)nt_scene_choice(nt_scene_member(o, "kind")));
    return r;
}

NtBorderGlyphs border_of(NtSceneArg o)
{
    NtBorderGlyphs g = {.horizontal = {.utf8 = {0}, .length = 0}, .vertical = {.utf8 = {0}, .length = 0}, .top_left = {.utf8 = {0}, .length = 0}, .top_right = {.utf8 = {0}, .length = 0}, .bottom_left = {.utf8 = {0}, .length = 0}, .bottom_right = {.utf8 = {0}, .length = 0}};
    if (nt_scene_present(nt_scene_member(o, "style"))) g = nt_border_glyphs((NtBorderStyle)nt_scene_choice(nt_scene_member(o, "style")));
    static const char *const names[] = {"horizontal", "vertical", "topLeft", "topRight", "bottomLeft", "bottomRight"};
    NtGlyph *slots[] = {&g.horizontal, &g.vertical, &g.top_left, &g.top_right, &g.bottom_left, &g.bottom_right};
    for (int i = 0; i < 6; i++)
        if (nt_scene_present(nt_scene_member(o, names[i]))) *slots[i] = nt_scene_glyph(nt_scene_member(o, names[i]));
    return g;
}

NtExtentRange extent_of(NtSceneArg o)
{
    return (NtExtentRange){.min = (uint32_t)nt_scene_integer(nt_scene_member(o, "min")), .max = (uint32_t)nt_scene_integer(nt_scene_member(o, "max")),
                           .bounded = nt_scene_bool(nt_scene_member(o, "bounded"))};
}

NtBoxItem box_item_of(NtSceneArg o)
{
    return (NtBoxItem){.columns = extent_of(nt_scene_member(o, "columns")), .rows = extent_of(nt_scene_member(o, "rows")),
                       .grow_columns = nt_scene_bool(nt_scene_member(o, "growColumns")), .grow_rows = nt_scene_bool(nt_scene_member(o, "growRows"))};
}

NtMark mark_of(NtSceneArg o)
{
    NtMark m = {.utf8 = {0}, .length = 0};
    const NtByteView t = nt_scene_text(o);
    if (t.count && t.count < NT_MARK_BYTES) {
        char text[NT_MARK_BYTES + 1];
        memcpy(text, t.data, t.count);
        text[t.count] = 0;
        m = nt_mark_text(text);
    }
    return m;
}

NtControlStyle control_style_of(NtSceneArg o)
{
    NtControlStyle s = nt_control_style_default();
    if (!nt_scene_present(o)) return s;
    if (nt_scene_present(nt_scene_member(o, "normal"))) s.normal = style_of(nt_scene_member(o, "normal"));
    if (nt_scene_present(nt_scene_member(o, "focused"))) s.focused = style_of(nt_scene_member(o, "focused"));
    if (nt_scene_present(nt_scene_member(o, "engaged"))) s.engaged = style_of(nt_scene_member(o, "engaged"));
    if (nt_scene_present(nt_scene_member(o, "width"))) s.width = width_of(nt_scene_member(o, "width"));
    const NtSceneArg marks = nt_scene_member(o, "marks");
    if (nt_scene_present(marks)) {
        s.custom_marks = true;
        NtMark *slots[] = {&s.marks.button_open, &s.marks.button_close, &s.marks.item_off, &s.marks.item_on,
                           &s.marks.checkbox_off, &s.marks.checkbox_on, &s.marks.radio_off, &s.marks.radio_on,
                           &s.marks.list_off, &s.marks.list_on, &s.marks.choice_disabled, &s.marks.select_closed,
                           &s.marks.select_open};
        for (size_t i = 0; i < sizeof slots / sizeof *slots; i++) *slots[i] = mark_of(nt_scene_member(marks, marks_fields[i].name));
    }
    return s;
}

NtLabelStyle label_style_of(NtSceneArg o, bool top)
{
    const NtSceneArgs *a = o.args;
    NtSceneArg (*get)(NtSceneArg, const char *) = nt_scene_member;
    NtLabelStyle s;
    if (top) {
        s.width = width_of(nt_scene_get(a, "width"));
        s.wrap = (NtWrapMode)nt_scene_choice(nt_scene_get(a, "wrap"));
        s.align = (NtTextAlign)nt_scene_choice(nt_scene_get(a, "align"));
        s.direction = (NtDirection)nt_scene_choice(nt_scene_get(a, "direction"));
        s.tab_stop = (uint32_t)nt_scene_integer(nt_scene_get(a, "tabStop"));
        s.ellipsis = nt_scene_bool(nt_scene_get(a, "ellipsis"));
        s.color = (NtCellStyle){.foreground = nt_scene_color(nt_scene_get(a, "foreground")), .background = nt_scene_color(nt_scene_get(a, "background"))};
    } else {
        s.width = width_of(get(o, "width"));
        s.wrap = (NtWrapMode)nt_scene_choice(get(o, "wrap"));
        s.align = (NtTextAlign)nt_scene_choice(get(o, "align"));
        s.direction = (NtDirection)nt_scene_choice(get(o, "direction"));
        s.tab_stop = nt_scene_present(get(o, "tabStop")) ? (uint32_t)nt_scene_integer(get(o, "tabStop")) : 4;
        s.ellipsis = nt_scene_bool(get(o, "ellipsis"));
        s.color = (NtCellStyle){.foreground = nt_scene_color(get(o, "foreground")), .background = nt_scene_color(get(o, "background"))};
    }
    return s;
}

/* Mount, or update in place when the component has a setter. */
NtResult place(NtSceneContext *c, NtResult mounted, const NtNodeId *node)
{
    return mounted ? mounted : nt_scene_context_bind(c, *node);
}

/* Components without a full setter mount again: the old node goes first. */
static NtResult replace(NtSceneContext *c)
{
    const NtNodeId old = nt_scene_context_node(c);
    return old.tree ? nt_tree_remove(nt_scene_context_tree(c), old) : NT_RESULT_OK;
}

NtMountOptions mount_of(NtSceneContext *c, const NtSceneArgs *a, bool interactive)
{
    NtMountOptions o = nt_scene_context_mount(c);
    if (!nt_scene_present(nt_scene_get(a, "focusable"))) o.focusable = interactive;
    if (!nt_scene_present(nt_scene_get(a, "hitTestable"))) o.hit_testable = interactive;
    return o;
}

/* ---- panel, label, rule, box ---- */

const NtSceneField panel_fields[] = {
    FLD("fill", NT_SCENE_COLOR, NT_SCENE_NULLABLE, 0, 0, NULL, NULL, "Background of the whole panel, over a material's fill. A later material with a fill takes its place, and null takes it off."),
    OBJ("padding", insets_fields, "Cells between the frame and the child."),
    FLD("framed", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, "Draw a frame."),
    FLD("ascii", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, "ASCII frame strokes."),
    OBJ("border", style_fields, "Frame colors."),
    OBJ("title", title_fields, "Label drawn on the top stroke."),
    OBJ("glyphs", border_fields, "Frame strokes."),
};

static NtResult panel_options(const NtSceneArgs *a, NtPanelOptions *p)
{
    memset(p, 0, sizeof *p);
    p->fill = nt_scene_color(nt_scene_get(a, "fill"));
    p->padding = insets_of(nt_scene_get(a, "padding"));
    p->framed = nt_scene_bool(nt_scene_get(a, "framed"));
    p->ascii = nt_scene_bool(nt_scene_get(a, "ascii"));
    p->border = style_of(nt_scene_get(a, "border"));
    const NtSceneArg title = nt_scene_get(a, "title");
    p->title.text = nt_scene_text(nt_scene_member(title, "text"));
    p->title.style = label_style_of(nt_scene_member(title, "style"), false);
    p->glyphs = border_of(nt_scene_get(a, "glyphs"));
    return NT_RESULT_OK;
}

static NtResult op_panel(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtPanelOptions p;
    panel_options(a, &p);
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_panel_set(nt_scene_context_tree(c), node, &p);
    NtNodeId out;
    return place(c, nt_panel_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), &p, &out), &out);
}

static const NtSceneField label_fields[] = {
    PRP("text", NT_SCENE_STRING, NT_PROPERTY_TEXT, "UTF-8 text."),
    OBJ("width", width_fields, NULL),
    FLD("wrap", NT_SCENE_CHOICE, 0, 0, 0, "none word cluster", NULL, NULL),
    FLD("align", NT_SCENE_CHOICE, 0, 0, 0, "start center end", NULL, NULL),
    FLD("direction", NT_SCENE_CHOICE, 0, 0, 0, "auto ltr rtl", NULL, NULL),
    FLD("tabStop", NT_SCENE_INTEGER, B, 1, 256, NULL, "4", NULL),
    FLD("ellipsis", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    PRP("foreground", NT_SCENE_COLOR, NT_PROPERTY_FOREGROUND, NULL),
    PRP("background", NT_SCENE_COLOR, NT_PROPERTY_BACKGROUND, NULL),
};

static NtResult op_label(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    const NtLabelOptions l = {.text = nt_scene_text(nt_scene_get(a, "text")), .style = label_style_of(nt_scene_get(a, "text"), true)};
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_label_set(nt_scene_context_tree(c), node, &l);
    NtNodeId out;
    return place(c, nt_label_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), &l, &out), &out);
}

static const NtSceneField rule_fields[] = {
    FLD("vertical", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    FLD("ascii", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    FLD("foreground", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, NULL),
    FLD("background", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, NULL),
    OBJ("pattern", pattern_fields, "Glyphs repeated along the rule, travelling with a step."),
};

static NtResult op_rule(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    const NtRuleOptions r = {.vertical = nt_scene_bool(nt_scene_get(a, "vertical")), .ascii = nt_scene_bool(nt_scene_get(a, "ascii")),
                             .color = {.foreground = nt_scene_color(nt_scene_get(a, "foreground")), .background = nt_scene_color(nt_scene_get(a, "background"))},
                             .pattern = pattern_of(nt_scene_get(a, "pattern"))};
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_rule_set(nt_scene_context_tree(c), node, r);
    NtNodeId out;
    return place(c, nt_rule_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), r, &out), &out);
}

static const NtSceneField box_fields[] = {
    FLD("kind", NT_SCENE_CHOICE, 0, 0, 0, "row column stack", NULL, "Children side by side, stacked down, or overlaid."),
    OBJ("padding", insets_fields, NULL),
    FLD("gap", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, "Cells between row or column children."),
    FLD("horizontal", NT_SCENE_CHOICE, 0, 0, 0, "start center end", NULL, NULL),
    FLD("vertical", NT_SCENE_CHOICE, 0, 0, 0, "start center end", NULL, NULL),
    OBJ("item", item_fields, "Sizing of children without an override."),
    {.name = "items", .type = NT_SCENE_OBJECT, .flags = NT_SCENE_LIST, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = "Sizing overrides by child insertion index.", .fields = item_fields,
     .field_count = sizeof item_fields / sizeof *item_fields, .min_items = 0, .max_items = 256, .property = 0},
    {.name = "offset", .type = NT_SCENE_INTEGER, .flags = NT_SCENE_LIST | B, .minimum = -2147483647.0, .maximum = 2147483647.0, .choices = NULL, .fallback = NULL,
     .help = "[x, y] moving each placed child. Children stay clipped to this box, so it takes a box with room around the child: one no larger than its child hides what moves out.", .fields = NULL, .field_count = 0, .min_items = 2, .max_items = 2, .property = 0},
};

static NtResult op_box(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtBoxItem items[256];
    const NtSceneArg list = nt_scene_get(a, "items");
    const size_t n = nt_scene_items(list);
    for (size_t i = 0; i < n && i < 256; i++) items[i] = box_item_of(nt_scene_item(list, i));
    const NtBoxLayout b = {.kind = (NtBoxLayoutKind)nt_scene_choice(nt_scene_get(a, "kind")),
                           .padding = insets_of(nt_scene_get(a, "padding")),
                           .gap = (uint32_t)nt_scene_integer(nt_scene_get(a, "gap")),
                           .horizontal = (NtBoxAlign)nt_scene_choice(nt_scene_get(a, "horizontal")),
                           .vertical = (NtBoxAlign)nt_scene_choice(nt_scene_get(a, "vertical")),
                           .fallback = box_item_of(nt_scene_get(a, "item")), .items = n ? items : NULL, .item_count = n,
                           .offset = {(int32_t)nt_scene_integer(nt_scene_item(nt_scene_get(a, "offset"), 0)),
                                      (int32_t)nt_scene_integer(nt_scene_item(nt_scene_get(a, "offset"), 1))}};
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_box_layout_set(nt_scene_context_tree(c), node, &b);
    NtNodeId out;
    return place(c, nt_box_layout_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), &b, &out), &out);
}

/* ---- controls ---- */

static const NtSceneField button_fields[] = {
    FLD("label", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, NULL),
    OBJ("style", control_style_fields, "Colors, widths and marks; absent selects the stock palette."),
};
static const NtSceneField item_op_fields[] = {
    FLD("label", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, NULL),
    OBJ("style", control_style_fields, NULL),
    PRP("selected", NT_SCENE_BOOLEAN, NT_PROPERTY_SELECTED, NULL),
};
static const NtSceneField checkbox_fields[] = {
    FLD("label", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, NULL),
    OBJ("style", control_style_fields, NULL),
    PRP("checked", NT_SCENE_BOOLEAN, NT_PROPERTY_CHECKED, NULL),
};

static NtResult op_button(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    const NtControlStyle style = control_style_of(nt_scene_get(a, "style"));
    const NtByteView label = nt_scene_text(nt_scene_get(a, "label"));
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_button_configure(nt_scene_context_tree(c), node, label, &style);
    NtResult r = replace(c);
    NtNodeId out = {0};
    if (!r) r = nt_button_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, true), label, &style, &out);
    return place(c, r, &out);
}

static NtResult op_item(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    const NtControlStyle style = control_style_of(nt_scene_get(a, "style"));
    const NtByteView label = nt_scene_text(nt_scene_get(a, "label"));
    const bool selected = nt_scene_bool(nt_scene_get(a, "selected"));
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) {
        NtResult r = nt_item_configure(nt_scene_context_tree(c), node, label, &style);
        return r ? r : nt_item_set(nt_scene_context_tree(c), node, selected);
    }
    NtNodeId out = {0};
    return place(c, nt_item_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, true), label, &style,
                                  selected, &out), &out);
}

static NtResult op_checkbox(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    const NtControlStyle style = control_style_of(nt_scene_get(a, "style"));
    const NtByteView label = nt_scene_text(nt_scene_get(a, "label"));
    const bool checked = nt_scene_bool(nt_scene_get(a, "checked"));
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) {
        NtResult r = nt_checkbox_configure(nt_scene_context_tree(c), node, label, &style);
        return r ? r : nt_checkbox_set(nt_scene_context_tree(c), node, checked);
    }
    NtNodeId out = {0};
    return place(c, nt_checkbox_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, true), label,
                                      &style, checked, &out), &out);
}

static const NtSceneField entry_fields[] = {
    FLD("label", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, NULL),
    FLD("disabled", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
};
static const NtSceneField choice_fields[] = {
    FLD("kind", NT_SCENE_CHOICE, 0, 0, 0, "list radio select", NULL, NULL),
    {.name = "entries", .type = NT_SCENE_OBJECT, .flags = NT_SCENE_LIST, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = NULL, .fields = entry_fields, .field_count = 2, .min_items = 0, .max_items = 4096, .property = 0},
    {.name = "selected", .type = NT_SCENE_INTEGER, .flags = B, .minimum = -1, .maximum = 4095, .choices = NULL, .fallback = "0", .help = "Selected entry, or -1 for none.", .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = NT_PROPERTY_SELECTED},
    FLD("visibleRows", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, "Zero shows all available rows."),
    OBJ("style", control_style_fields, NULL),
};

static NtResult op_choice(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    const NtSceneArg list = nt_scene_get(a, "entries");
    const size_t n = nt_scene_items(list);
    NtChoiceEntry stack[64], *entries = stack;
    if (n > 64 && !(entries = (NtChoiceEntry *)nt_heap_alloc(&c->scene->allocator, n * sizeof *entries)))
        return NT_RESULT_ALLOCATION_FAILED;
    for (size_t i = 0; i < n; i++) {
        const NtSceneArg e = nt_scene_item(list, i);
        entries[i] = (NtChoiceEntry){.label = nt_scene_text(nt_scene_member(e, "label")), .disabled = nt_scene_bool(nt_scene_member(e, "disabled"))};
    }
    const NtControlStyle style = control_style_of(nt_scene_get(a, "style"));
    const int64_t selected = nt_scene_integer(nt_scene_get(a, "selected"));
    const NtChoiceOptions o = {.kind = (NtChoiceKind)nt_scene_choice(nt_scene_get(a, "kind")), .entries = n ? entries : NULL, .count = n,
                               .selected = selected < 0 ? NT_CHOICE_NONE : (size_t)selected,
                               .visible_rows = (uint32_t)nt_scene_integer(nt_scene_get(a, "visibleRows")), .style = &style};
    const NtNodeId node = nt_scene_context_node(c);
    NtNodeId out = node;
    const NtResult r = node.tree ? nt_choice_configure(nt_scene_context_tree(c), node, &o) :
        place(c, nt_choice_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, true), &o, &out), &out);
    if (entries != stack) nt_heap_free(&c->scene->allocator, entries);
    return r;
}

static const NtSceneField cursor_fields[] = {
    FLD("foreground", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, NULL), FLD("background", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, NULL),
    FLD("phaseUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, "Blink half period; zero is steady."),
    FLD("visible", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, "true", NULL),
    FLD("glyph", NT_SCENE_GLYPH, 0, 0, 0, NULL, NULL, "Empty selects a full block."),
};

static NtResult op_cursor(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    const NtCursorOptions o = {.style = {.foreground = nt_scene_color(nt_scene_get(a, "foreground")), .background = nt_scene_color(nt_scene_get(a, "background"))},
                               .phase_us = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "phaseUs")), .visible = nt_scene_bool(nt_scene_get(a, "visible")),
                               .glyph = nt_scene_glyph(nt_scene_get(a, "glyph"))};
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_cursor_set(nt_scene_context_tree(c), node, o);
    NtNodeId out;
    return place(c, nt_cursor_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), o, &out), &out);
}

static const NtSceneField wait_fields[] = {
    FLD("foreground", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, NULL), FLD("background", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, NULL),
    FLD("phaseUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, "Time per frame; zero is steady."),
    FLD("ascii", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    {.name = "frames", .type = NT_SCENE_GLYPH, .flags = NT_SCENE_LIST, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = "Frames in order; none selects the stock spinner.", .fields = NULL, .field_count = 0, .min_items = 0,
     .max_items = NT_GLYPH_PATTERN_STEPS, .property = 0},
    FLD("sequence", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, "Frames as one cluster each, any number; takes precedence over frames."),
    FLD("ink", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, "With a positive inkAlpha, the frame's ink mixed over the cell beneath."),
    FLD("inkAlpha", NT_SCENE_NUMBER, B, 0, 1, NULL, NULL, NULL),
};

static NtResult op_wait(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtWaitOptions o = {.style = {.foreground = nt_scene_color(nt_scene_get(a, "foreground")), .background = nt_scene_color(nt_scene_get(a, "background"))},
                       .phase_us = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "phaseUs")),
                       .ascii = nt_scene_bool(nt_scene_get(a, "ascii")),
                       .sequence = nt_scene_text(nt_scene_get(a, "sequence")), .ink = nt_scene_color(nt_scene_get(a, "ink")),
                       .ink_alpha = nt_scene_number(nt_scene_get(a, "inkAlpha"))};
    const NtSceneArg frames = nt_scene_get(a, "frames");
    for (size_t i = 0; i < nt_scene_items(frames) && i < NT_GLYPH_PATTERN_STEPS; i++)
        o.frames.glyphs[o.frames.count++] = nt_scene_glyph(nt_scene_item(frames, i));
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_wait_set(nt_scene_context_tree(c), node, o);
    NtNodeId out;
    return place(c, nt_wait_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), o, &out), &out);
}

static const NtSceneField progress_fields[] = {
    FLD("value", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, NULL),
    FLD("maximum", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, NULL),
    OBJ("filled", style_fields, NULL), OBJ("remaining", style_fields, NULL),
    FLD("vertical", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL), FLD("reversed", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    FLD("ascii", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    OBJ("ramp", ramp_fields, "How the boundary cell resolves."),
};

static NtResult op_progress(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    const NtProgressOptions o = {.value = (uint32_t)nt_scene_integer(nt_scene_get(a, "value")), .maximum = (uint32_t)nt_scene_integer(nt_scene_get(a, "maximum")),
                                 .filled = style_of(nt_scene_get(a, "filled")), .remaining = style_of(nt_scene_get(a, "remaining")),
                                 .vertical = nt_scene_bool(nt_scene_get(a, "vertical")), .reversed = nt_scene_bool(nt_scene_get(a, "reversed")),
                                 .ascii = nt_scene_bool(nt_scene_get(a, "ascii")), .ramp = ramp_of(nt_scene_get(a, "ramp"))};
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_progress_set(nt_scene_context_tree(c), node, o);
    NtNodeId out;
    return place(c, nt_progress_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), o, &out), &out);
}

/* A colour reduction node (<nocturne/color_reduction.h>): while it exists,
 * every frame of the scene is reduced to its palette. */
static const NtSceneField color_reduction_fields[] = {
    FLD("reduction", NT_SCENE_CHOICE, NT_SCENE_NULLABLE, 0, 0, "ansi16 xterm256", NULL,
        "A stock palette: ansi16 (the 16 VGA colours) or xterm256 (the cube and the greys before the VGA colours, so a tie takes "
        "the cube). Absent with no colors: ansi16."),
    {.name = "colors", .type = NT_SCENE_COLOR, .flags = NT_SCENE_LIST | NT_SCENE_NULLABLE, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL,
     .help = "A palette of 1 to 256 colours, searched in order (the earliest wins a tie), in place of reduction (set the other to null to switch).", .fields = NULL,
     .field_count = 0, .min_items = 1, .max_items = NT_COLOR_REDUCTION_COLORS, .property = 0},
};

static NtResult op_color_reduction(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    const NtSceneArg name = nt_scene_get(a, "reduction"), colors = nt_scene_get(a, "colors");
    if (nt_scene_present(name) && nt_scene_present(colors))
        return nt_scene_context_fail(c, "colors", "A reduction takes a stock reduction or colors, not both");
    NtColorReduction reduction;
    NtResult r;
    if (nt_scene_present(colors)) {
        NtRgba palette[NT_COLOR_REDUCTION_COLORS];
        const size_t n = nt_scene_items(colors);
        for (size_t i = 0; i < n && i < NT_COLOR_REDUCTION_COLORS; i++) palette[i] = nt_scene_color(nt_scene_item(colors, i));
        r = nt_color_reduction_palette((NtPaletteView){.colors = palette, .count = n}, &reduction);
    } else {
        NtColorReductionInfo info;
        r = nt_color_reduction_info(nt_scene_present(name) ? nt_scene_choice(name) : 0, &info);
        if (!r) r = nt_color_reduction(info.name, &reduction);
    }
    if (r) return nt_scene_context_fail(c, "reduction", "Invalid colour reduction");
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_color_reduction_set(nt_scene_context_tree(c), node, &reduction);
    NtNodeId out;
    return place(c, nt_color_reduction_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), &reduction, &out), &out);
}

static const NtSceneField scrollbar_fields[] = {
    FLD("content", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, NULL),
    FLD("viewport", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, NULL),
    FLD("offset", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, NULL),
    OBJ("thumb", style_fields, NULL), OBJ("track", style_fields, NULL),
    FLD("vertical", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL), FLD("ascii", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    FLD("thumbGlyph", NT_SCENE_GLYPH, 0, 0, 0, NULL, NULL, NULL), FLD("trackGlyph", NT_SCENE_GLYPH, 0, 0, 0, NULL, NULL, NULL),
    FLD("focusedThumbGlyph", NT_SCENE_GLYPH, 0, 0, 0, NULL, NULL, NULL),
    FLD("focusedTrackGlyph", NT_SCENE_GLYPH, 0, 0, 0, NULL, NULL, NULL),
};

static NtResult op_scrollbar(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    const NtScrollBarOptions o = {.content = (uint32_t)nt_scene_integer(nt_scene_get(a, "content")),
                                  .viewport = (uint32_t)nt_scene_integer(nt_scene_get(a, "viewport")),
                                  .offset = (uint32_t)nt_scene_integer(nt_scene_get(a, "offset")),
                                  .thumb = style_of(nt_scene_get(a, "thumb")), .track = style_of(nt_scene_get(a, "track")),
                                  .vertical = nt_scene_bool(nt_scene_get(a, "vertical")), .ascii = nt_scene_bool(nt_scene_get(a, "ascii")),
                                  .thumb_glyph = nt_scene_glyph(nt_scene_get(a, "thumbGlyph")), .track_glyph = nt_scene_glyph(nt_scene_get(a, "trackGlyph")),
                                  .focused_thumb_glyph = nt_scene_glyph(nt_scene_get(a, "focusedThumbGlyph")),
                                  .focused_track_glyph = nt_scene_glyph(nt_scene_get(a, "focusedTrackGlyph"))};
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_scrollbar_set(nt_scene_context_tree(c), node, o);
    NtNodeId out;
    return place(c, nt_scrollbar_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), o, &out), &out);
}

/* ---- plot and digits ---- */

static const NtSceneField datum_fields[] = {
    FLD("x", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, NULL), FLD("y", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, NULL),
    FLD("color", NT_SCENE_COLOR, 0, 0, 0, NULL, NULL, "Used with sampleColors."),
};
static const NtSceneField domain_fields[] = {
    FLD("min", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, NULL), FLD("max", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, NULL),
};
static const NtSceneField bounds_fields[] = { OBJ("x", domain_fields, NULL), OBJ("y", domain_fields, NULL) };
const NtSceneField size_fields[] = {
    FLD("columns", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, NULL), FLD("rows", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, NULL),
};
static const NtSceneField reveal_fields[] = {
    FLD("startUs", NT_SCENE_INTEGER, B, 0, (double)SCENE_LAST_US, NULL, NULL, NULL),
    FLD("durationUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
    FLD("easing", NT_SCENE_CHOICE, 0, 0, 0, "linear ease-in ease-out ease-in-out smooth smoother sine step-start step-end cubic-in-out bounce-out", NULL, NULL),
    FLD("style", NT_SCENE_CHOICE, 0, 0, 0, "wipe grow", NULL, NULL),
};
static const NtSceneField plot_fields[] = {
    FLD("kind", NT_SCENE_CHOICE, 0, 0, 0, "bars pie donut scatter line edges", NULL, NULL),
    {.name = "data", .type = NT_SCENE_OBJECT, .flags = NT_SCENE_LIST, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = "Samples: bars and pies read y, edges take endpoint pairs.",
     .fields = datum_fields, .field_count = 3, .min_items = 0, .max_items = 65536, .property = 0},
    FLD("dataLimit", NT_SCENE_INTEGER, B, 0, 65536, NULL, NULL, NULL),
    FLD("sampleStride", NT_SCENE_INTEGER, B, 0, 65536, NULL, NULL, NULL),
    OBJ("domain", bounds_fields, NULL),
    FLD("autoX", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL), FLD("autoY", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    FLD("baseline", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, NULL),
    FLD("holeRatio", NT_SCENE_NUMBER, B, 0, 1, NULL, NULL, NULL),
    FLD("cellAspect", NT_SCENE_NUMBER, B, 0, 16, NULL, NULL, NULL),
    FLD("equalUnits", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    FLD("sampleColors", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    FLD("ascii", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    FLD("sampling", NT_SCENE_CHOICE, 0, 0, 0, "cell half-block braille hybrid", NULL, NULL),
    OBJ("preferred", size_fields, NULL),
    PRP("foreground", NT_SCENE_COLOR, NT_PROPERTY_FOREGROUND, NULL),
    PRP("background", NT_SCENE_COLOR, NT_PROPERTY_BACKGROUND, NULL),
    OBJ("reveal", reveal_fields, NULL),
    FLD("barFill", NT_SCENE_NUMBER, B, 0, 1, NULL, NULL, NULL),
    FLD("barGap", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, NULL),
    FLD("barSnap", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    FLD("startDegrees", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, NULL),
    FLD("sweepDegrees", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, NULL),
    FLD("visibleDegrees", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, NULL),
    FLD("counterclockwise", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    FLD("rimInset", NT_SCENE_NUMBER, 0, 0, 0, NULL, NULL, NULL),
    FLD("sampleCenters", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    FLD("marker", NT_SCENE_CHOICE, 0, 0, 0, "point plus", NULL, NULL),
    FLD("average", NT_SCENE_CHOICE, 0, 0, 0, "linear srgb srgb-floor oklab oklch hsl last", NULL, NULL),
    FLD("barHorizontal", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, "Bars run left to right."),
    FLD("radius", NT_SCENE_NUMBER, B, 0, 1e9, NULL, NULL, "Outer radius in sample columns; zero fits the box."),
    {.name = "center", .type = NT_SCENE_NUMBER, .flags = NT_SCENE_LIST, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = "[x, y] circle center in cells, with a radius.", .fields = NULL, .field_count = 0, .min_items = 2, .max_items = 2, .property = 0},
    {.name = "turn", .type = NT_SCENE_CALLBACK, .flags = 0, .minimum = 0, .maximum = 0, .choices = "plot-turn", .fallback = NULL, .help = "Slice turn at an offset: NtResult (*)(void *, NtPoint, double *).", .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
    FLD("lineRule", NT_SCENE_CHOICE, 0, 0, 0, "rounded bresenham cut-bresenham", NULL, NULL),
    OBJ("ground", scene_ground_fields, NULL),
    FLD("cellRule", NT_SCENE_CHOICE, 0, 0, 0, "mean block", NULL, NULL),
    {.name = "ink", .type = NT_SCENE_CALLBACK, .flags = 0, .minimum = 0, .maximum = 0, .choices = "plot-ink", .fallback = NULL, .help = "Per-sample ink: NtResult (*)(void *, const NtPlotInkAt *, NtRgba *).", .fields = NULL, .field_count = 0, .min_items = 0, .max_items = 0, .property = 0},
    FLD("inkRepaintUs", NT_SCENE_INTEGER, B, 0, 86400000000.0, NULL, NULL, NULL),
    OBJ("samplePaint", scene_sample_paint_fields, NULL),
};

static NtResult op_plot(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    const NtSceneArg list = nt_scene_get(a, "data");
    const size_t n = nt_scene_items(list);
    NtPlotDatum stack[64], *data = stack;
    NtResult r = NT_RESULT_OK;
    if (n % 2 && (NtPlotKind)nt_scene_choice(nt_scene_get(a, "kind")) == NT_PLOT_EDGES)
        return nt_scene_context_fail(c, "data", "Edges take two points each, and the number of points is odd");
    if (n > 64 && !(data = (NtPlotDatum *)nt_heap_alloc(&c->scene->allocator, n * sizeof *data))) return NT_RESULT_ALLOCATION_FAILED;
    for (size_t i = 0; i < n; i++) {
        const NtSceneArg d = nt_scene_item(list, i);
        data[i] = (NtPlotDatum){.point = {nt_scene_number(nt_scene_member(d, "x")), nt_scene_number(nt_scene_member(d, "y"))},
                                .color = nt_scene_color(nt_scene_member(d, "color"))};
    }
    NtPlotOptions o;
    memset(&o, 0, sizeof o);
    o.kind = (NtPlotKind)nt_scene_choice(nt_scene_get(a, "kind"));
    o.data = n ? data : NULL;
    o.count = n;
    o.data_limit = (size_t)nt_scene_integer(nt_scene_get(a, "dataLimit"));
    o.sample_stride = (size_t)nt_scene_integer(nt_scene_get(a, "sampleStride"));
    const NtSceneArg domain = nt_scene_get(a, "domain");
    o.domain = (NtPlotBounds){.x = {.min = nt_scene_number(nt_scene_member(nt_scene_member(domain, "x"), "min")),
                               .max = nt_scene_number(nt_scene_member(nt_scene_member(domain, "x"), "max"))},
                              .y = {.min = nt_scene_number(nt_scene_member(nt_scene_member(domain, "y"), "min")),
                               .max = nt_scene_number(nt_scene_member(nt_scene_member(domain, "y"), "max"))}};
    o.auto_x = nt_scene_bool(nt_scene_get(a, "autoX"));
    o.auto_y = nt_scene_bool(nt_scene_get(a, "autoY"));
    o.baseline = nt_scene_number(nt_scene_get(a, "baseline"));
    o.hole_ratio = nt_scene_number(nt_scene_get(a, "holeRatio"));
    o.cell_aspect = nt_scene_number(nt_scene_get(a, "cellAspect"));
    o.equal_units = nt_scene_bool(nt_scene_get(a, "equalUnits"));
    o.sample_colors = nt_scene_bool(nt_scene_get(a, "sampleColors"));
    o.ascii = nt_scene_bool(nt_scene_get(a, "ascii"));
    o.sampling = (NtSamplingMode)nt_scene_choice(nt_scene_get(a, "sampling"));
    const NtSceneArg preferred = nt_scene_get(a, "preferred");
    o.preferred = (NtCellSize){(uint32_t)nt_scene_integer(nt_scene_member(preferred, "columns")),
                               (uint32_t)nt_scene_integer(nt_scene_member(preferred, "rows"))};
    o.foreground = nt_scene_color(nt_scene_get(a, "foreground"));
    o.background = nt_scene_color(nt_scene_get(a, "background"));
    const NtSceneArg reveal = nt_scene_get(a, "reveal");
    o.reveal = (NtPlotReveal){.start_us = (NtTimeUs)nt_scene_integer(nt_scene_member(reveal, "startUs")),
                              .duration_us = (NtTimeUs)nt_scene_integer(nt_scene_member(reveal, "durationUs")),
                              .easing = (NtEasing)nt_scene_choice(nt_scene_member(reveal, "easing")),
                              .style = (NtPlotRevealStyle)nt_scene_choice(nt_scene_member(reveal, "style"))};
    o.bar_fill = nt_scene_number(nt_scene_get(a, "barFill"));
    o.bar_gap = (uint32_t)nt_scene_integer(nt_scene_get(a, "barGap"));
    o.bar_snap = nt_scene_bool(nt_scene_get(a, "barSnap"));
    o.start_degrees = nt_scene_number(nt_scene_get(a, "startDegrees"));
    o.sweep_degrees = nt_scene_number(nt_scene_get(a, "sweepDegrees"));
    o.visible_degrees = nt_scene_number(nt_scene_get(a, "visibleDegrees"));
    o.counterclockwise = nt_scene_bool(nt_scene_get(a, "counterclockwise"));
    o.rim_inset = nt_scene_number(nt_scene_get(a, "rimInset"));
    o.sample_centers = nt_scene_bool(nt_scene_get(a, "sampleCenters"));
    o.marker = (NtPlotMarker)nt_scene_choice(nt_scene_get(a, "marker"));
    o.average = (NtSampleAverage)nt_scene_choice(nt_scene_get(a, "average"));
    o.bar_horizontal = nt_scene_bool(nt_scene_get(a, "barHorizontal"));
    o.radius = nt_scene_number(nt_scene_get(a, "radius"));
    o.center = (NtPoint){nt_scene_number(nt_scene_item(nt_scene_get(a, "center"), 0)), nt_scene_number(nt_scene_item(nt_scene_get(a, "center"), 1))};
    const NtSceneCallback *cb;
    void *user_of = NULL;
    if (nt_scene_present(nt_scene_get(a, "turn"))) {
        r = nt_scene_context_instance(c, nt_scene_get(a, "turn"), &cb, &user_of);
        if (!r) {
            o.turn = (NtResult (*)(void *, NtPoint, double *))cb->function;
            o.turn_user = user_of;
        }
    }
    o.line_rule = (NtLineRule)nt_scene_choice(nt_scene_get(a, "lineRule"));
    o.ground = scene_ground_of(nt_scene_get(a, "ground"));
    o.cell_rule = (NtCellRule)nt_scene_choice(nt_scene_get(a, "cellRule"));
    if (!r && nt_scene_present(nt_scene_get(a, "ink"))) {
        r = nt_scene_context_instance(c, nt_scene_get(a, "ink"), &cb, &user_of);
        if (!r) o.ink = (NtPlotInk){.color = (NtResult (*)(void *, const NtPlotInkAt *, NtRgba *))cb->function, .user = user_of,
                                   .repaint_us = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "inkRepaintUs"))};
    }
    if (!r) r = scene_sample_paint_of(c, nt_scene_get(a, "samplePaint"), &o.sample_paint);
    const NtNodeId node = nt_scene_context_node(c);
    NtNodeId out = node;
    if (r) {}
    else if (node.tree) r = nt_plot_set(nt_scene_context_tree(c), node, &o);
    else r = place(c, nt_plot_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), &o, &out), &out);
    if (data != stack) nt_heap_free(&c->scene->allocator, data);
    return r;
}

static const NtSceneField digit_cells_fields[] = {
    FLD("columns", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, NULL), FLD("rows", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, NULL),
    FLD("gap", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, NULL),
    FLD("cell", NT_SCENE_CALLBACK, 0, 0, 0, "digits-cell", NULL, "NtResult (*)(void *, char, uint32_t x, uint32_t y, NtDigitsCell *)."),
};
static const NtSceneField digits_fields[] = {
    PRP("value", NT_SCENE_INTEGER, NT_PROPERTY_VALUE, "Signed fixed-point value."),
    FLD("fractionalDigits", NT_SCENE_INTEGER, B, 0, 18, NULL, NULL, NULL),
    FLD("ascii", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    PRP("foreground", NT_SCENE_COLOR, NT_PROPERTY_FOREGROUND, NULL),
    PRP("background", NT_SCENE_COLOR, NT_PROPERTY_BACKGROUND, NULL),
    FLD("face", NT_SCENE_CHOICE, 0, 0, 0, "strokes segments blocks cells stage", NULL,
        "stage: the stage digit face (nt_stage_digit_face), a cells face of 4 x 5 cells whose segments run top, upper left, "
        "upper right, middle, lower left, lower right, bottom; it takes no cells field."),
    FLD("minimumDigits", NT_SCENE_INTEGER, B, 0, 19, NULL, NULL, NULL),
    FLD("glyph", NT_SCENE_GLYPH, 0, 0, 0, NULL, NULL, "Strokes face cell glyph."),
    FLD("stroke", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, "Segments face thickness in samples."),
    FLD("sampling", NT_SCENE_CHOICE, 0, 0, 0, "cell half-block braille hybrid", NULL, NULL),
    FLD("average", NT_SCENE_CHOICE, 0, 0, 0, "linear srgb srgb-floor oklab oklch hsl last", NULL, NULL),
    FLD("ink", NT_SCENE_CALLBACK, 0, 0, 0, "digits-ink", NULL, "A registered segment ink."),
    FLD("text", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, "Nonempty replaces the value."),
    FLD("scale", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, "Strokes and blocks faces: cells per face cell."),
    FLD("lowGlyph", NT_SCENE_GLYPH, 0, 0, 0, NULL, NULL, "Blocks face lower-half stroke."),
    FLD("highGlyph", NT_SCENE_GLYPH, 0, 0, 0, NULL, NULL, "Blocks face upper-half stroke."),
    OBJ("cells", digit_cells_fields, "Cells face: a formula draws each face cell."),
    OBJ("reveal", reveal_fields, NULL), OBJ("ground", scene_ground_fields, NULL),
    FLD("cellRule", NT_SCENE_CHOICE, 0, 0, 0, "mean block", NULL, NULL),
    OBJ("samplePaint", scene_sample_paint_fields, NULL),
};

static NtResult op_digits(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtDigitsOptions o;
    memset(&o, 0, sizeof o);
    o.value = nt_scene_integer(nt_scene_get(a, "value"));
    o.fractional_digits = (uint8_t)nt_scene_integer(nt_scene_get(a, "fractionalDigits"));
    o.ascii = nt_scene_bool(nt_scene_get(a, "ascii"));
    o.foreground = nt_scene_color(nt_scene_get(a, "foreground"));
    o.background = nt_scene_color(nt_scene_get(a, "background"));
    const bool stage_face = nt_scene_choice(nt_scene_get(a, "face")) == 4;
    o.face = stage_face ? NT_DIGITS_CELLS : (NtDigitsFace)nt_scene_choice(nt_scene_get(a, "face"));
    o.minimum_digits = (uint8_t)nt_scene_integer(nt_scene_get(a, "minimumDigits"));
    o.glyph = nt_scene_glyph(nt_scene_get(a, "glyph"));
    o.stroke = (uint32_t)nt_scene_integer(nt_scene_get(a, "stroke"));
    o.sampling = (NtSamplingMode)nt_scene_choice(nt_scene_get(a, "sampling"));
    o.average = (NtSampleAverage)nt_scene_choice(nt_scene_get(a, "average"));
    const NtSceneArg ink_arg = nt_scene_get(a, "ink");
    if (nt_scene_present(ink_arg)) {
        const NtSceneCallback *ink;
        void *instance;
        const NtResult r = nt_scene_context_instance(c, ink_arg, &ink, &instance);
        if (r) return r;
        o.ink = ink->ink;
        if (ink->make) o.ink.user = instance;
    }
    o.text = nt_scene_text(nt_scene_get(a, "text"));
    o.scale = (uint32_t)nt_scene_integer(nt_scene_get(a, "scale"));
    o.low_glyph = nt_scene_glyph(nt_scene_get(a, "lowGlyph"));
    o.high_glyph = nt_scene_glyph(nt_scene_get(a, "highGlyph"));
    const NtSceneArg cells = nt_scene_get(a, "cells");
    o.cells = (NtDigitsCellFace){.columns = (uint32_t)nt_scene_integer(nt_scene_member(cells, "columns")),
                                 .rows = (uint32_t)nt_scene_integer(nt_scene_member(cells, "rows")),
                                 .gap = (uint32_t)nt_scene_integer(nt_scene_member(cells, "gap")), .cell = NULL, .user = NULL};
    const NtSceneCallback *cell_cb;
    const NtSceneArg cell_arg = nt_scene_member(cells, "cell");
    if (nt_scene_present(cell_arg)) {
        const NtResult r = nt_scene_context_instance(c, cell_arg, &cell_cb, &o.cells.user);
        if (r) return r;
        o.cells.cell = (NtResult (*)(void *, char, uint32_t, uint32_t, NtDigitsCell *))cell_cb->function;
    }
    if (stage_face) {
        if (nt_scene_present(cells)) return nt_scene_context_fail(c, "cells", "The stage face takes no cells field");
        o.cells = nt_stage_digit_face();
    }
    const NtSceneArg reveal = nt_scene_get(a, "reveal");
    o.reveal = (NtPlotReveal){.start_us = (NtTimeUs)nt_scene_integer(nt_scene_member(reveal, "startUs")),
                              .duration_us = (NtTimeUs)nt_scene_integer(nt_scene_member(reveal, "durationUs")),
                              .easing = (NtEasing)nt_scene_choice(nt_scene_member(reveal, "easing")),
                              .style = (NtPlotRevealStyle)nt_scene_choice(nt_scene_member(reveal, "style"))};
    o.ground = scene_ground_of(nt_scene_get(a, "ground"));
    o.cell_rule = (NtCellRule)nt_scene_choice(nt_scene_get(a, "cellRule"));
    const NtResult paint = scene_sample_paint_of(c, nt_scene_get(a, "samplePaint"), &o.sample_paint);
    if (paint) return paint;
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_digits_set(nt_scene_context_tree(c), node, &o);
    NtNodeId out;
    return place(c, nt_digits_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), &o, &out), &out);
}

/* ---- notification and windows ---- */

static const NtSceneField action_fields[] = {
    FLD("id", NT_SCENE_INTEGER, NT_SCENE_REQUIRED | B, 1, 9007199254740991.0, NULL, NULL, NULL),
    FLD("label", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, NULL),
    FLD("disabled", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
};
static const NtSceneField notification_fields[] = {
    FLD("notification", NT_SCENE_INTEGER, NT_SCENE_REQUIRED | B, 1, 9007199254740991.0, NULL, NULL, "Application identity."),
    FLD("title", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, NULL), FLD("message", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, NULL),
    FLD("dismissLabel", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, NULL),
    {.name = "actions", .type = NT_SCENE_OBJECT, .flags = NT_SCENE_LIST, .minimum = 0, .maximum = 0, .choices = NULL, .fallback = NULL, .help = NULL, .fields = action_fields, .field_count = 3, .min_items = 0, .max_items = NT_NOTIFICATION_MAX_ACTIONS, .property = 0},
    FLD("expiresAt", NT_SCENE_INTEGER, B, 0, (double)SCENE_LAST_US, NULL, NULL, "Absolute tree time; zero is persistent."),
    FLD("columns", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, NULL),
    FLD("messageRows", NT_SCENE_INTEGER, B, 0, NT_NOTIFICATION_MAX_MESSAGE_ROWS, NULL, NULL, NULL),
    OBJ("style", control_style_fields, NULL),
    FLD("dismissible", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    FLD("dismissOnAction", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
};

static NtResult op_notification(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtNotificationOptions o = nt_notification_options_default();
    NtNotificationAction actions[NT_NOTIFICATION_MAX_ACTIONS];
    const NtSceneArg list = nt_scene_get(a, "actions");
    const size_t n = nt_scene_items(list);
    for (size_t i = 0; i < n && i < NT_NOTIFICATION_MAX_ACTIONS; i++) {
        const NtSceneArg e = nt_scene_item(list, i);
        actions[i] = (NtNotificationAction){.id = (uint64_t)nt_scene_integer(nt_scene_member(e, "id")),
                                            .label = nt_scene_text(nt_scene_member(e, "label")), .disabled = nt_scene_bool(nt_scene_member(e, "disabled"))};
    }
    o.id = (uint64_t)nt_scene_integer(nt_scene_get(a, "notification"));
    if (nt_scene_present(nt_scene_get(a, "title"))) o.title = nt_scene_text(nt_scene_get(a, "title"));
    if (nt_scene_present(nt_scene_get(a, "message"))) o.message = nt_scene_text(nt_scene_get(a, "message"));
    if (nt_scene_present(nt_scene_get(a, "dismissLabel"))) o.dismiss_label = nt_scene_text(nt_scene_get(a, "dismissLabel"));
    o.actions = n ? actions : NULL;
    o.action_count = n;
    if (nt_scene_present(nt_scene_get(a, "expiresAt"))) o.expires_at = (NtTimeUs)nt_scene_integer(nt_scene_get(a, "expiresAt"));
    if (nt_scene_present(nt_scene_get(a, "columns"))) o.columns = (uint32_t)nt_scene_integer(nt_scene_get(a, "columns"));
    if (nt_scene_present(nt_scene_get(a, "messageRows"))) o.message_rows = (uint32_t)nt_scene_integer(nt_scene_get(a, "messageRows"));
    if (nt_scene_present(nt_scene_get(a, "style"))) o.style = control_style_of(nt_scene_get(a, "style"));
    if (nt_scene_present(nt_scene_get(a, "dismissible"))) o.dismissible = nt_scene_bool(nt_scene_get(a, "dismissible"));
    if (nt_scene_present(nt_scene_get(a, "dismissOnAction"))) o.dismiss_on_action = nt_scene_bool(nt_scene_get(a, "dismissOnAction"));
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_notification_set(nt_scene_context_tree(c), node, &o);
    NtNodeId out;
    return place(c, nt_notification_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, true), &o, &out), &out);
}

static const NtSceneField workspace_fields[] = { OBJ("preferred", size_fields, NULL) };

static NtResult op_workspace(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    const NtSceneArg preferred = nt_scene_get(a, "preferred");
    const NtCellSize size = {(uint32_t)nt_scene_integer(nt_scene_member(preferred, "columns")),
                             (uint32_t)nt_scene_integer(nt_scene_member(preferred, "rows"))};
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_window_workspace_set(nt_scene_context_tree(c), node, size);
    NtNodeId out = {0};
    return place(c, nt_window_workspace_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), size, &out),
                 &out);
}

const NtSceneField rect_fields[] = {
    FLD("x", NT_SCENE_INTEGER, B, -2147483647.0, 2147483647.0, NULL, NULL, NULL),
    FLD("y", NT_SCENE_INTEGER, B, -2147483647.0, 2147483647.0, NULL, NULL, NULL),
    FLD("columns", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, NULL),
    FLD("rows", NT_SCENE_INTEGER, B, 0, 4294967295.0, NULL, NULL, NULL),
};
static const NtSceneField window_fields[] = {
    OBJ("floating", rect_fields, "Workspace-local rectangle."),
    FLD("mode", NT_SCENE_CHOICE, 0, 0, 0, "normal minimized maximized", NULL, NULL),
    FLD("dock", NT_SCENE_CHOICE, 0, 0, 0, "float left right top bottom", NULL, NULL),
    FLD("dockExtent", NT_SCENE_INTEGER, B, 0, 65535, NULL, NULL, NULL),
    OBJ("panel", panel_fields, "The window's frame, as a panel."),
    FLD("draggable", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    FLD("resizable", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
};

static NtResult op_window(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtWindowOptions o = nt_window_options_default();
    const NtSceneArg f = nt_scene_get(a, "floating");
    o.placement.floating = (NtCellRect){{(int32_t)nt_scene_integer(nt_scene_member(f, "x")), (int32_t)nt_scene_integer(nt_scene_member(f, "y"))},
                                        {(uint32_t)nt_scene_integer(nt_scene_member(f, "columns")),
                                         (uint32_t)nt_scene_integer(nt_scene_member(f, "rows"))}};
    o.placement.mode = (NtWindowMode)nt_scene_choice(nt_scene_get(a, "mode"));
    o.placement.dock = (NtWindowDock)nt_scene_choice(nt_scene_get(a, "dock"));
    o.placement.dock_extent = (uint32_t)nt_scene_integer(nt_scene_get(a, "dockExtent"));
    const NtSceneArg panel = nt_scene_get(a, "panel");
    if (nt_scene_present(panel)) {
        NtPanelOptions *p = &o.panel;
        memset(p, 0, sizeof *p);
        p->fill = nt_scene_color(nt_scene_member(panel, "fill"));
        p->padding = insets_of(nt_scene_member(panel, "padding"));
        p->framed = nt_scene_bool(nt_scene_member(panel, "framed"));
        p->ascii = nt_scene_bool(nt_scene_member(panel, "ascii"));
        p->border = style_of(nt_scene_member(panel, "border"));
        const NtSceneArg title = nt_scene_member(panel, "title");
        p->title.text = nt_scene_text(nt_scene_member(title, "text"));
        p->title.style = label_style_of(nt_scene_member(title, "style"), false);
        p->glyphs = border_of(nt_scene_member(panel, "glyphs"));
    }
    if (nt_scene_present(nt_scene_get(a, "draggable"))) o.draggable = nt_scene_bool(nt_scene_get(a, "draggable"));
    if (nt_scene_present(nt_scene_get(a, "resizable"))) o.resizable = nt_scene_bool(nt_scene_get(a, "resizable"));
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) {
        NtResult r = nt_window_set(nt_scene_context_tree(c), node, o.placement);
        if (!r) r = nt_window_set_behavior(nt_scene_context_tree(c), node, o.draggable, o.resizable);
        return r ? r : nt_window_set_panel(nt_scene_context_tree(c), node, &o.panel);
    }
    NtNodeId out;
    return place(c, nt_window_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, true), &o, &out), &out);
}

/* ---- viewport, editor, caller content ---- */

static const NtSceneField viewport_fields[] = {
    FLD("scrollColumns", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    FLD("scrollRows", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    OBJ("requested", size_fields, "Scroll offset from the content origin."),
};

static NtResult op_viewport(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    const NtSceneArg requested = nt_scene_get(a, "requested");
    const NtViewportOptions o = {.scroll_columns = nt_scene_bool(nt_scene_get(a, "scrollColumns")), .scroll_rows = nt_scene_bool(nt_scene_get(a, "scrollRows")),
                                 .requested = {(uint32_t)nt_scene_integer(nt_scene_member(requested, "columns")),
                                  (uint32_t)nt_scene_integer(nt_scene_member(requested, "rows"))}};
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_viewport_set(nt_scene_context_tree(c), node, o);
    NtNodeId out;
    return place(c, nt_viewport_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), o, &out), &out);
}

static const NtSceneField editor_fields[] = {
    FLD("text", NT_SCENE_STRING, 0, 0, 0, NULL, NULL, "Initial document, used when the element is created."),
    FLD("lines", NT_SCENE_CHOICE, 0, 0, 0, "multiline single-line", NULL, NULL),
    FLD("readOnly", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    FLD("wrap", NT_SCENE_CHOICE, 0, 0, 0, "none word cluster", NULL, NULL),
    FLD("followCaret", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, "true", NULL),
    FLD("showCaret", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, "true", NULL),
    FLD("submitOnEnter", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    FLD("scrollKeys", NT_SCENE_BOOLEAN, 0, 0, 0, NULL, NULL, NULL),
    OBJ("style", control_style_fields, NULL),
    LST("keys", scene_binding_fields, 0, 4096, "Editor key bindings. Absent selects the conventional map (nt_editor_stock_keys); an empty list enables none."),
};

static void editor_release(void *memory)
{
    nt_editor_destroy(*(NtEditor **)memory);
}

/* The element owns its editor: the document survives later realizations. */
static NtResult op_editor(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    NtEditor **editor;
    NtResult r = nt_scene_context_memory(c, sizeof *editor, editor_release, (void **)&editor);
    if (r) return r;
    if (!*editor) {
        const NtEditorOptions options = {.lines = (NtEditorLineMode)nt_scene_choice(nt_scene_get(a, "lines")),
                                         .read_only = nt_scene_bool(nt_scene_get(a, "readOnly"))};
        if ((r = nt_editor_create(nt_allocator_arg(&c->scene->allocator), nt_scene_text(nt_scene_get(a, "text")), &options, editor)))
            return nt_scene_context_fail(c, "text", "Editor rejected its document");
        if (nt_editor_set_undo_limit(*editor, NT_SCENE_UNDO_RECORDS))
            return nt_scene_context_fail(c, "text", "Editor could not keep an undo history");
    }
    const NtControlStyle style = control_style_of(nt_scene_get(a, "style"));
    const NtEditorKeyMap *keys;
    if ((r = scene_keys_of(c, nt_scene_get(a, "keys"), &keys))) return r;
    const NtEditorViewOptions o = {.editor = *editor, .keys = keys, .style = &style, .wrap = (NtWrapMode)nt_scene_choice(nt_scene_get(a, "wrap")),
                                   .follow_caret = nt_scene_bool(nt_scene_get(a, "followCaret")), .show_caret = nt_scene_bool(nt_scene_get(a, "showCaret")),
                                   .submit_on_enter = nt_scene_bool(nt_scene_get(a, "submitOnEnter")), .scroll_keys = nt_scene_bool(nt_scene_get(a, "scrollKeys"))};
    const NtNodeId node = nt_scene_context_node(c);
    if (node.tree) return nt_editor_view_configure(nt_scene_context_tree(c), node, &o);
    NtNodeId out = {0};
    return place(c, nt_editor_view_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, true), &o, &out), &out);
}

/* The edited document and its selection are live state. Undo history is
 * not kept: a restored editor starts a fresh history. */
static NtResult save_editor(NtSceneContext *c, NtJsonWriter *w, void *user)
{
    (void)user;
    NtEditor **editor;
    NtResult r = nt_scene_context_memory(c, sizeof *editor, editor_release, (void **)&editor);
    if (r || !*editor) return r ? r : NT_RESULT_WRONG_PHASE;
    const NtEditorSelection sel = nt_editor_selection(*editor);
    nt_json_write_begin(w, '{');
    nt_json_write_key(w, "text");
    nt_json_write_string(w, nt_text_bytes(nt_editor_text(*editor)));
    nt_json_write_key(w, "anchor");
    nt_json_write_begin(w, '[');
    nt_json_write_integer(w, (int64_t)sel.anchor.offset);
    nt_json_write_integer(w, sel.anchor.affinity);
    nt_json_write_end(w);
    nt_json_write_key(w, "active");
    nt_json_write_begin(w, '[');
    nt_json_write_integer(w, (int64_t)sel.active.offset);
    nt_json_write_integer(w, sel.active.affinity);
    nt_json_write_end(w);
    return nt_json_write_end(w);
}

static bool caret_of(const NtJson *j, uint32_t at, NtCaret *out)
{
    const NtJsonToken *t = nt_json_token(j, at);
    if (!t || t->type != NT_JSON_ARRAY || t->count != 2) return false;
    const NtJsonToken *o = nt_json_token(j, at + 1), *f = nt_json_token(j, o->next);
    if (o->type != NT_JSON_NUMBER || f->type != NT_JSON_NUMBER || o->number < 0 || o->number > 1e15 ||
        o->number != (double)(size_t)o->number || (f->number != 0 && f->number != 1)) return false;
    *out = (NtCaret){.offset = (size_t)o->number, .affinity = f->number ? NT_CARET_TRAILING : NT_CARET_LEADING};
    return true;
}

static NtResult load_editor(NtSceneContext *c, const NtJson *j, uint32_t token, void *user)
{
    (void)user;
    NtEditor **editor;
    NtResult r = nt_scene_context_memory(c, sizeof *editor, editor_release, (void **)&editor);
    if (r || !*editor) return r ? r : NT_RESULT_WRONG_PHASE;
    const uint32_t text = nt_json_field(j, token, "text");
    NtEditorSelection sel;
    if (!nt_json_token(j, text) || nt_json_token(j, text)->type != NT_JSON_STRING ||
        !caret_of(j, nt_json_field(j, token, "anchor"), &sel.anchor) || !caret_of(j, nt_json_field(j, token, "active"), &sel.active))
        return nt_scene_context_fail(c, NULL, "Invalid editor state");
    const NtJsonToken *t = nt_json_token(j, text);
    char *bytes = (char *)malloc(t->end - t->start + 1);
    size_t n = 0;
    if (!bytes || nt_json_string(j, text, bytes, t->end - t->start + 1, &n)) { free(bytes); return NT_RESULT_ALLOCATION_FAILED; }
    const NtByteView now = nt_text_bytes(nt_editor_text(*editor));
    r = nt_editor_replace(*editor, (NtByteSpan){0, now.count}, (NtByteView){bytes, n}, sel);
    free(bytes);
    if (!r) r = nt_scene_forget_undo(*editor);
    if (!r) r = nt_tree_invalidate(nt_scene_context_tree(c), nt_scene_context_node(c), NT_INVALIDATE_LAYOUT);
    return r ? nt_scene_context_fail(c, NULL, "Editor rejected its saved state") : r;
}

/* Caller-drawn content: a registered FUNCTION callback with signature
 * "panel-content" is a NtPanelContentProvider *(*)(void *user, const char
 * *element) that returns a provider record the scene copies. */
static const NtSceneField content_fields[] = {
    FLD("provider", NT_SCENE_CALLBACK, NT_SCENE_REQUIRED, 0, 0, "panel-content", NULL,
        "A registered panel-content function returning the provider."),
};
typedef const NtPanelContentProvider *(*ContentFactory)(void *user, const char *element);

static NtResult op_content(NtSceneContext *c, const NtSceneArgs *a, void *user)
{
    (void)user;
    const NtSceneCallback *cb = nt_scene_context_callback(c, nt_scene_get(a, "provider"));
    if (!cb || cb->kind != NT_SCENE_CALLBACK_FUNCTION) return nt_scene_context_fail(c, "provider", "Unknown provider");
    const NtPanelContentProvider *provider = ((ContentFactory)cb->function)(cb->user, nt_scene_context_element(c));
    if (!provider) return nt_scene_context_fail(c, "provider", "Provider factory returned nothing");
    const NtNodeId node = nt_scene_context_node(c);
    /* A provider of another shape is a genuinely different node. */
    if (node.tree && !nt_panel_content_set(nt_scene_context_tree(c), node, provider)) return NT_RESULT_OK;
    NtResult r = replace(c);
    NtNodeId out = {0};
    if (!r) r = nt_panel_content_mount(nt_scene_context_tree(c), nt_scene_context_parent(c), mount_of(c, a, false), provider, &out);
    return place(c, r, &out);
}


#define EL(name_, help_, fields_, apply_, realizes_) \
    {.name = name_, .help = help_, .kind = NT_SCENE_OP_ELEMENT, .fields = fields_, .field_count = COUNT(fields_), .check = NULL, .apply = apply_, .user = NULL, .flags = 0, .realizes = realizes_, .save = NULL, .load = NULL, .collect = NULL}

NtResult scene_register_components(NtScene *scene)
{
    const NtSceneOp ops[] = {
        EL("panel", "A fill, optional frame and title around at most one child.", panel_fields, op_panel,
           "nt_panel_mount nt_panel_set"),
        EL("label", "Text.", label_fields, op_label, "nt_label_mount nt_label_set"),
        EL("rule", "A line of glyphs, optionally a travelling pattern.", rule_fields, op_rule, "nt_rule_mount nt_rule_set"),
        EL("box", "A row, column or stack layout of children.", box_fields, op_box, "nt_box_layout_mount nt_box_layout_set"),
        EL("button", "A pressable label.", button_fields, op_button, "nt_button_mount nt_button_configure"),
        EL("item", "A selectable label.", item_op_fields, op_item, "nt_item_mount nt_item_configure nt_item_set"),
        EL("checkbox", "A checkable label.", checkbox_fields, op_checkbox, "nt_checkbox_mount nt_checkbox_configure nt_checkbox_set"),
        EL("choice", "A list, radio group or select.", choice_fields, op_choice, "nt_choice_mount nt_choice_configure"),
        EL("cursor", "A blinking caret cell.", cursor_fields, op_cursor, "nt_cursor_mount nt_cursor_set"),
        EL("wait", "A spinner.", wait_fields, op_wait, "nt_wait_mount nt_wait_set"),
        EL("progress", "A bar filled to value of maximum.", progress_fields, op_progress, "nt_progress_mount nt_progress_set"),
        EL("scrollbar", "A scroll position indicator.", scrollbar_fields, op_scrollbar, "nt_scrollbar_mount nt_scrollbar_set"),
        EL("color-reduction", "Reduces every frame to a 16-colour, 256-colour or given palette while it exists; takes no cells.",
           color_reduction_fields, op_color_reduction, "nt_color_reduction_mount nt_color_reduction_set"),
        EL("plot", "Bars, pie, donut, scatter, line or edges on a sampled grid.", plot_fields, op_plot, "nt_plot_mount nt_plot_set"),
        EL("digits", "A large fixed-point number.", digits_fields, op_digits, "nt_digits_mount nt_digits_set"),
        EL("notification", "A card with title, message and actions.", notification_fields, op_notification,
           "nt_notification_mount nt_notification_set"),
        EL("workspace", "A container of windows.", workspace_fields, op_workspace, "nt_window_workspace_mount nt_window_workspace_set"),
        EL("window", "A movable, dockable framed window inside a workspace.", window_fields, op_window,
           "nt_window_mount nt_window_set nt_window_set_panel nt_window_set_behavior"),
        EL("viewport", "A clipped, scrollable view of one child.", viewport_fields, op_viewport, "nt_viewport_mount nt_viewport_set"),
        {.name = "editor", .help = "An editable text document and its view; the element owns the document, which snapshots keep.",
         .kind = NT_SCENE_OP_ELEMENT, .fields = editor_fields, .field_count = COUNT(editor_fields), .check = NULL, .apply = op_editor, .user = NULL, .flags = 0,
         .realizes = "nt_editor_create nt_editor_view_mount nt_editor_view_configure", .save = save_editor, .load = load_editor, .collect = NULL},
        EL("content", "Caller-drawn content from a registered provider.", content_fields, op_content, "nt_panel_content_mount nt_panel_content_set"),
    };
    for (size_t i = 0; i < COUNT(ops); i++) {
        const NtResult r = nt_scene_register(scene, &ops[i]);
        if (r) return r;
    }
    return NT_RESULT_OK;
}
