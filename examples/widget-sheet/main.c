/* Widget Sheet: the 18 nocturne-tui-sdk widget kinds, mounted from the
 * stock SDK components with the old atlas geometry and colors.
 *
 *   widget_sheet <kind> <default|active> [--sampling MODE] [--reveal MS]
 *                [--time MS] [--disabled] [--pulse] [--selected]
 *                [--change MS] [--replay] [--pattern KIND:PALETTE --palettes FILE]
 *                [--plus] [--start DEG] [--sweep DEG] [--border] [--dump PATH]
 *
 * The chart kinds (progress, bars, pie, donut, scatter, line, digits and
 * edge) take the old plot options: --sampling cell, half, braille, hybrid
 * or inherit (the solid scene's hybrid); --reveal draws them in over that
 * many milliseconds from time zero, eased by smoothstep; --disabled draws
 * their ink at 0.38; --pulse is the old active flag, a breathing fill in
 * the widget ink; --selected the selected fill. --change switches to the
 * active state's value and data at that time without restarting the
 * reveal, and --replay restarts it there. --time sets the clock.
 * --pattern gives the widgets the old pattern material (asset-lab's
 * integer pattern formula, a palette from the original palettes.json):
 * charts take it dot by dot, the pulse cell by cell. --plus marks scatter
 * points with a plus (the old mode 1); --start and --sweep turn and cut a
 * pie or donut (the old startAngle and sweepAngle); --border draws the old
 * rounded border with one cell of padding inside it.
 *
 * Each state matches the old component atlas request: an 80 x 24 screen
 * with background 0x101319 and the widget at column 8, row 5. Default
 * states use the 0.3-alpha fill at time zero, active states the 0.7-alpha
 * fill and the active value at 650 ms. Only stock components are mounted.
 * The old look comes from their skins: glyph ramps and patterns from
 * <nocturne/skin.h>, and a paint hook for the rule's travelling hue.
 */
#include <nocturne/component.h>
#include <nocturne/controls.h>
#include <nocturne/layout.h>
#include <nocturne/numeric.h>
#include <nocturne/palette.h>
#include <nocturne/plot.h>
#include <nocturne/present.h>
#include <nocturne/widgets.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../asset-lab/asset_lab.h"

#define RGB(v) ((NtRgba){(uint8_t)((v) >> 16), (uint8_t)((v) >> 8), (uint8_t)(v), 255})
#define TEXT(s) ((NtByteView){(s), sizeof(s) - 1})

static const NtMountOptions plain = {.enabled = true, .focusable = false, .hit_testable = false};
static const NtMountOptions control = {.enabled = true, .focusable = true, .hit_testable = true};

typedef struct Sheet {
    NtTree *tree;
    NtNodeId slot;          /* Fill-only panel at the widget rectangle. */
    NtNodeId chart;         /* The mounted plot or digits, for a change. */
    NtNodeId body;          /* Where a chart mounts: the slot, or inside a border. */
    uint32_t body_columns;
    bool plus;
    double start, sweep;    /* Degrees, clockwise from three o'clock; zero sweep is whole. */
    NtRgba fill, ink;
    bool active;            /* The atlas active state: value, data and fill. */
    NtSamplingMode sampling;
    NtPlotReveal reveal;
    bool disabled, pulse;
    const SourcePattern *pattern;   /* The widgets' pattern material, or NULL. */
} Sheet;

static const NtCellPoint origin = {8, 5};   /* The widget's place on the screen. */

/* The old pattern material at a point in cells, sampled in Q8 as the
 * original sampled it: cell corners for fills, sample centers for dots. */
static NtResult pattern_paint(void *user, NtPaintSample at, double index, NtColor *out)
{
    (void)index;
    const uint32_t c = source_pattern_sample(user, at.elapsed_us, (int32_t)floor(at.x * 256),
                                             (int32_t)floor(at.y * 256));
    *out = nt_color_from_rgba(RGB(c));
    return NT_RESULT_OK;
}

static NtPaint pattern_material;

/* Blend toward a highlight the way the old meters brighten with value. */
static NtRgba mix(NtRgba a, NtRgba b, double amount)
{
    return (NtRgba){(uint8_t)(a.red + (b.red - a.red) * amount + .5),
                    (uint8_t)(a.green + (b.green - a.green) * amount + .5),
                    (uint8_t)(a.blue + (b.blue - a.blue) * amount + .5), 255};
}

/* A fixed-size region at the slot's upper left, for a one-row meter or a
 * one-column scrollbar inside a larger widget rectangle. */
static NtResult region(Sheet *s, uint32_t columns, uint32_t rows, NtNodeId *out)
{
    const NtBoxLayout layout = {.kind = NT_BOX_LAYOUT_STACK,
                                .fallback = {.columns = {.min = columns, .max = columns, .bounded = true}, .rows = {.min = rows, .max = rows, .bounded = true}, .grow_columns = false, .grow_rows = false}};
    return nt_box_layout_mount(s->tree, s->body, (NtMountOptions){.enabled = true, .focusable = false, .hit_testable = false}, &layout, out);
}

/* The original's OKLCH to bytes: its table cosine, 16 chroma bisection
 * steps and the byte nearest in linear light. */
static NtResult oklch(double lightness, double chroma, double hue, NtRgba *out)
{
    static const NtMath table = {.source = NT_MATH_TABLE};
    return nt_color_to_rgba_with((NtColor){.space = NT_COLOR_OKLCH, .channel = {lightness, chroma, hue}, .alpha = 1},
                                 (NtRgbaConversion){.gamut = NT_GAMUT_REDUCE_CHROMA, .rounding = NT_QUANTIZE_LINEAR, .chroma_steps = 16, .math = &table}, out);
}

/* The old rule inks each cell with an OKLCH hue that advances along the
 * rule and with time. A paint hook recolors the stock rule's glyphs. */
static NtResult rule_hue(void *user, NtPaintCell *cell, bool *keep)
{
    (void)user; (void)keep;
    return oklch(.70, .065, (double)((cell->lead.x * 7 + (int64_t)(cell->now / 20000)) % 360), &cell->style.foreground);
}

static NtResult check(NtResult result, const char *what)
{
    if (result != NT_RESULT_OK) fprintf(stderr, "widget_sheet: %s failed (%d)\n", what, (int)result);
    return result;
}

static NtControlStyle control_style(const Sheet *s)
{
    NtControlStyle style = nt_control_style_default();
    style.normal = style.focused = style.engaged = (NtCellStyle){.foreground = s->ink, .background = s->fill};
    /* The old button, item and select are a label on a fill, with no marks.
     * The checkbox and radio keep the stock marks, which the old ones share. */
    style.custom_marks = true;
    style.marks.button_open = style.marks.button_close = (NtMark){0};
    style.marks.item_off = style.marks.item_on = (NtMark){0};
    style.marks.select_closed = style.marks.select_open = (NtMark){0};
    return style;
}

static NtResult label(Sheet *s, NtByteView text)
{
    NtLabelOptions options = {.text = text, .style = {.width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO}, .wrap = NT_WRAP_NONE, .align = NT_TEXT_ALIGN_START,
                                     .direction = NT_DIRECTION_AUTO, .tab_stop = 4, .ellipsis = false, .color = {.foreground = s->ink, .background = s->fill}}};
    NtNodeId node;
    return nt_label_mount(s->tree, s->slot, plain, &options, &node);
}

/* The old digits give each segment an OKLCH hue that turns with time. */
static NtResult segment_hue(void *user, NtDigitsSegment at, NtRgba *color)
{
    (void)user;
    return oklch(.78, .11, (double)((at.segment * 47 + at.slot * 90 + at.now / 20000) % 360), color);
}

/* The old bars brighten with their level as drawn, so a growing bar
 * brightens as it rises. */
static NtResult bar_ink(void *user, const NtPlotInkAt *at, NtRgba *color)
{
    const Sheet *s = user;
    *color = mix(s->ink, RGB(0xe3e1cbu), at->point.y * .3);
    return NT_RESULT_OK;
}

/* The old charts draw on the sample grid over a fixed unit range, with
 * both ends of each axis on a sample, and average mixed dots as integers.
 * Each lit cell starts from the cell beneath; cell sampling draws a lit
 * cell as a full block of its ink. Bars grow, the meter extends, pies
 * sweep and the rest are wiped in from the left. */
static NtPlotOptions plot_options(Sheet *s, NtPlotKind kind, const NtPlotDatum *data, size_t count)
{
    NtPlotOptions options = {0};
    options.kind = kind;
    options.data = data;
    options.count = count;
    options.sampling = s->sampling;
    options.average = NT_AVERAGE_SRGB;
    options.foreground = s->ink;
    options.background = s->fill;
    options.domain = (NtPlotBounds){.x = {.min = 0, .max = 1}, .y = {.min = 0, .max = 1}};
    options.sample_centers = true;
    options.ground = (NtPlotGround){.kind = NT_PLOT_GROUND_BENEATH, .ink_alpha = s->disabled ? .38 : 0};
    options.cell_rule = NT_CELL_RULE_BLOCK;
    options.reveal = s->reveal;
    if (s->pattern)
        options.sample_paint = (NtPlotPaint){.paint = &pattern_material, .origin = {origin.x, origin.y}, .index = 0, .conversion = {0}, .repaint_us = 20000};
    /* Lines step along the major axis with the minor offset rounded half
     * away from the start, which is integer Bresenham. */
    options.line_rule = NT_LINE_BRESENHAM;
    if (kind == NT_PLOT_BARS) {
        /* Whole-sample slots packed from the left, one cell between bars. */
        options.sample_colors = true;
        options.bar_fill = 1;
        options.bar_gap = 2;
        options.bar_snap = true;
        options.reveal.style = NT_PLOT_REVEAL_GROW;
        options.ink = (NtPlotInk){.color = bar_ink, .user = s, .repaint_us = 0};
    } else if (kind == NT_PLOT_PIE || kind == NT_PLOT_DONUT) {
        /* Slices start at three o'clock, half a sample inside the fitted circle. */
        options.sample_colors = true;
        /* The old angles count from three o'clock; the slices share the
         * whole turn and the sweep only cuts them off. */
        options.start_degrees = 90 + s->start;
        options.visible_degrees = s->sweep;
        options.rim_inset = .5;
        options.hole_ratio = .6164414002968976;
    }
    return options;
}

/* The old progress is a chart too: one bar across the top row of the box,
 * extending from the left, one sample column per half cell. */
static NtPlotOptions meter_options(Sheet *s, const NtPlotDatum *datum)
{
    NtPlotOptions options = plot_options(s, NT_PLOT_BARS, datum, 1);
    options.bar_horizontal = true;
    options.bar_gap = 0;
    options.ink = (NtPlotInk){0};
    return options;
}

static NtDigitsOptions digits_options(const Sheet *s)
{
    return (NtDigitsOptions){.value = s->active ? 92 : 67, .foreground = s->ink, .background = s->fill,
        .face = NT_DIGITS_SEGMENTS, .minimum_digits = 2, .sampling = s->sampling,
        .average = NT_AVERAGE_SRGB, .ink = {.color = segment_hue, .user = NULL, .repaint_us = 20000}, .reveal = s->reveal,
        .ground = {.kind = NT_PLOT_GROUND_BENEATH, .ink_alpha = s->disabled ? .38 : 0},
        .cell_rule = NT_CELL_RULE_BLOCK,
        .sample_paint = {.paint = s->pattern ? &pattern_material : NULL, .origin = {origin.x, origin.y}, .index = 0, .conversion = {0}, .repaint_us = 20000}};
}

/* The datasets of both atlas states. */
typedef struct Dataset { NtPlotDatum data[8]; size_t count; NtPlotKind kind; NtPlotMarker marker; } Dataset;

static NtResult dataset(const Sheet *s, const char *kind, Dataset *out)
{
    const bool a = s->active;
    const double series[] = {.15, .8, .35, .65};
    *out = (Dataset){.count = 4};
    if (!strcmp(kind, "progress")) {
        /* The meter brightens with its value, not with the reveal. */
        const double value = a ? .8 : .35;
        out->data[0] = (NtPlotDatum){.point = {0, value}, .color = mix(s->ink, RGB(0xe4e8bfu), value * .3)};
        out->count = 1;
        out->kind = NT_PLOT_BARS;
    } else if (!strcmp(kind, "bars") || !strcmp(kind, "line")) {
        /* The active state reverses the series. */
        for (size_t i = 0; i < 4; ++i)
            out->data[i] = (NtPlotDatum){.point = {(double)i / 3, series[a ? 3 - i : i]}, .color = s->ink};
        out->kind = !strcmp(kind, "bars") ? NT_PLOT_BARS : NT_PLOT_LINE;
    } else if (!strcmp(kind, "pie") || !strcmp(kind, "donut")) {
        /* Slice hues step around OKLCH. The active state reverses the weights. */
        const double weights[] = {3, 5, 2, 4};
        for (size_t i = 0; i < 4; ++i) {
            NtRgba color;
            const NtResult result = oklch(.72, .09, (double)((i * 79 + 180) % 360), &color);
            if (result != NT_RESULT_OK) return result;
            out->data[i] = (NtPlotDatum){.point = {(double)i, weights[a ? 3 - i : i]}, .color = color};
        }
        out->kind = !strcmp(kind, "pie") ? NT_PLOT_PIE : NT_PLOT_DONUT;
    } else if (!strcmp(kind, "scatter")) {
        /* Pairs of x and y. The active state reverses the whole list. */
        const double points[] = {.1, .3, .4, .8, .7, .2, .9, .7};
        for (size_t i = 0; i < 4; ++i)
            out->data[i] = (NtPlotDatum){.point = {points[a ? 7 - 2 * i : 2 * i], points[a ? 6 - 2 * i : 2 * i + 1]}, .color = s->ink};
        out->kind = NT_PLOT_SCATTER;
        out->marker = s->plus ? NT_PLOT_MARK_PLUS : NT_PLOT_MARK_POINT;
    } else if (!strcmp(kind, "edge")) {
        /* The old edge joins (.15, .8) and (.35, .65) with y growing downward. */
        out->data[0] = (NtPlotDatum){.point = {.15, 1 - .8}, .color = s->ink};
        out->data[1] = (NtPlotDatum){.point = {.35, 1 - .65}, .color = s->ink};
        out->count = 2;
        out->kind = NT_PLOT_EDGES;
    } else return NT_RESULT_UNSUPPORTED_CAPABILITY;
    return NT_RESULT_OK;
}

static bool chart_kind(const char *kind)
{
    static const char *const charts[] = {"progress", "bars", "pie", "donut", "scatter", "line", "digits", "edge"};
    for (size_t i = 0; i < sizeof(charts) / sizeof(*charts); ++i)
        if (!strcmp(kind, charts[i])) return true;
    return false;
}

/* Replace a mounted chart's value and data, keeping or restarting its reveal. */
static NtResult chart_change(Sheet *s, const char *kind, bool replay, NtTimeUs now)
{
    s->active = true;
    if (replay) s->reveal.start_us = now;
    if (!strcmp(kind, "digits")) {
        const NtDigitsOptions options = digits_options(s);
        return nt_digits_set(s->tree, s->chart, &options);
    }
    Dataset d;
    const NtResult result = dataset(s, kind, &d);
    if (result != NT_RESULT_OK) return result;
    NtPlotOptions options = !strcmp(kind, "progress") ? meter_options(s, d.data) :
                            plot_options(s, d.kind, d.data, d.count);
    options.marker = d.marker;
    return nt_plot_set(s->tree, s->chart, &options);
}

/* The old active flag breathes a fill of the widget ink over the box at
 * 0.2 + 0.15 sin(phase), one cycle a second on the table sine, at 0.38
 * of that when disabled. It tints half blocks and braille beneath. */
static NtResult pulse_paint(void *user, NtPaintContext *paint, NtCellSize size)
{
    const Sheet *s = user;
    const double phase = (double)(nt_paint_time(paint) % 1000000) * 360.0 / 1000000.0;
    const double alpha = (.2 + .15 * nt_table_sin(phase)) * (s->disabled ? .38 : 1);
    static const NtMixOptions tinted = {.ink = NT_MIX_INK_TINTED};
    if (!s->pattern) return nt_paint_mix_fill(paint, (NtCellRect){{0, 0}, size}, s->ink, alpha, &tinted);
    /* A pattern material breathes cell by cell, sampled at each cell's corner. */
    NtResult r = NT_RESULT_OK;
    for (int32_t y = 0; r == NT_RESULT_OK && y < (int32_t)size.rows; ++y)
        for (int32_t x = 0; r == NT_RESULT_OK && x < (int32_t)size.columns; ++x) {
            const uint32_t c = source_pattern_sample(s->pattern, nt_paint_time(paint), (origin.x + x) * 256,
                                                     (origin.y + y) * 256);
            r = nt_paint_mix_fill(paint, (NtCellRect){{x, y}, {1, 1}}, RGB(c), alpha, &tinted);
        }
    return r;
}

/* KIND:PALETTE, as asset-lab loads its pattern materials: a 3 s period,
 * full brightness and saturation, the palette's colors and background. */
static int load_pattern(const char *spec, const char *palettes, SourcePattern *out)
{
    static const char *const kinds[] = {"solid", "linear", "diagonal", "wave", "rotating-linear", "plasma",
                                        "concentric", "moire", "aurora", "interference", "chevrons", "diamond"};
    const char *colon = strchr(spec, ':');
    if (!colon || !palettes) return 0;
    source_pattern_defaults(out);
    out->kind = 12;
    for (uint32_t k = 0; k < 12; ++k)
        if (strlen(kinds[k]) == (size_t)(colon - spec) && !strncmp(spec, kinds[k], (size_t)(colon - spec))) out->kind = k;
    out->period_ms = 3000;
    out->brightness_milli = out->saturation_milli = 1000;
    FILE *file = fopen(palettes, "rb");
    static char text[1 << 20];
    const size_t length = file ? fread(text, 1, sizeof text, file) : 0;
    if (file) fclose(file);
    NtPaletteSet *set = NULL;
    NtNamedPalette palette;
    int ok = out->kind < 12 && nt_palette_set_decode_json((NtByteView){text, length}, NULL, NULL, &set) == NT_RESULT_OK &&
             nt_palette_set_find(set, (NtByteView){colon + 1, strlen(colon + 1)}, &palette) == NT_RESULT_OK;
    if (ok) {
        out->palette_count = (uint32_t)(palette.colors.count > 32 ? 32 : palette.colors.count);
        for (uint32_t i = 0; i < out->palette_count; ++i) {
            const NtRgba c = palette.colors.colors[i];
            out->palette[i] = (uint32_t)c.red << 16 | (uint32_t)c.green << 8 | c.blue;
        }
        out->base_rgb = (uint32_t)palette.background.red << 16 | (uint32_t)palette.background.green << 8 |
                        palette.background.blue;
    }
    nt_palette_set_destroy(set);
    return ok;
}

static NtResult build(Sheet *s, const char *kind)
{
    const bool a = s->active;
    const double value = a ? .8 : .35;
    NtNodeId node;
    if (!strcmp(kind, "text")) return label(s, a ? TEXT("Text active") : TEXT("Text"));
    if (!strcmp(kind, "box")) return NT_RESULT_OK;     /* The slot panel is the box. */
    if (!strcmp(kind, "rule")) {
        const NtRuleOptions rule = {.color = {.foreground = s->ink, .background = s->fill},
                                    .pattern = nt_glyph_pattern("─·_‾-━", 150000)};
        const NtPaintHook hue = {.glyph = rule_hue, .repaint_us = 20000};
        NtResult result = nt_rule_mount(s->tree, s->slot, plain, rule, &node);
        if (result == NT_RESULT_OK) result = nt_tree_set_paint_hook(s->tree, node, &hue);
        return result;
    }
    if (!strcmp(kind, "button")) {
        const NtControlStyle style = control_style(s);
        return nt_button_mount(s->tree, s->slot, control, a ? TEXT("Button active") : TEXT("Button"),
                               &style, &node);
    }
    if (!strcmp(kind, "item")) {
        const NtControlStyle style = control_style(s);
        return nt_item_mount(s->tree, s->slot, control, a ? TEXT("Item active") : TEXT("Item"),
                             &style, a, &node);
    }
    if (!strcmp(kind, "checkbox")) {
        const NtControlStyle style = control_style(s);
        return nt_checkbox_mount(s->tree, s->slot, control,
                                 a ? TEXT("Checkbox active") : TEXT("Checkbox"), &style, a, &node);
    }
    if (!strcmp(kind, "radio") || !strcmp(kind, "select")) {
        const bool radio = !strcmp(kind, "radio");
        const NtControlStyle style = control_style(s);
        const NtChoiceEntry entry = {.label = radio ? (a ? TEXT("Radio active") : TEXT("Radio")) :
                                             (a ? TEXT("Select active") : TEXT("Select")), .disabled = false};
        /* The old radio is unselected until active. A select always shows its entry. */
        const NtChoiceOptions options = {.kind = radio ? NT_CHOICE_RADIO : NT_CHOICE_SELECT, .entries = &entry, .count = 1,
                                         .selected = radio && !a ? NT_CHOICE_NONE : 0, .visible_rows = 0, .style = &style};
        return nt_choice_mount(s->tree, s->slot, control, &options, &node);
    }
    if (!strcmp(kind, "cursor")) {
        /* A lower-half cursor: the upper half takes the slot fill. */
        const NtCursorOptions options = {.style = {.foreground = s->fill, .background = RGB(a ? 0x5c9c98u : 0x416d6du)}, .visible = true,
                                         .glyph = nt_glyph_text("▀")};
        return nt_cursor_mount(s->tree, s->slot, plain, options, &node);
    }
    if (!strcmp(kind, "progress")) {
        Dataset d;
        NtNodeId row;
        NtResult result = dataset(s, kind, &d);
        if (result == NT_RESULT_OK) result = region(s, s->body_columns, 1, &row);
        const NtPlotOptions options = meter_options(s, d.data);
        return result != NT_RESULT_OK ? result : nt_plot_mount(s->tree, row, plain, &options, &s->chart);
    }
    if (!strcmp(kind, "scrollbar")) {
        const NtScrollBarOptions options = {.content = 1200, .viewport = 100,
            .offset = (uint32_t)(value * 1100 + .5), .thumb = {.foreground = s->ink, .background = s->fill},
            .track = {.foreground = RGB(a ? 0x395b58u : 0x294246u), .background = s->fill}, .vertical = true};
        NtNodeId column;
        const NtResult result = region(s, 1, 12, &column);
        return result != NT_RESULT_OK ? result : nt_scrollbar_mount(s->tree, column, plain, options, &node);
    }
    if (!strcmp(kind, "digits")) {
        /* Two seven-segment digits that fill the box, each segment its own hue. */
        const NtDigitsOptions options = digits_options(s);
        return nt_digits_mount(s->tree, s->body, plain, &options, &s->chart);
    }
    if (chart_kind(kind)) {
        Dataset d;
        const NtResult result = dataset(s, kind, &d);
        if (result != NT_RESULT_OK) return result;
        NtPlotOptions options = plot_options(s, d.kind, d.data, d.count);
        options.marker = d.marker;
        return nt_plot_mount(s->tree, s->body, plain, &options, &s->chart);
    }
    fprintf(stderr, "widget_sheet: unknown kind %s\n", kind);
    return NT_RESULT_INVALID_ARGUMENT;
}

typedef struct Geometry { const char *kind; uint32_t columns, rows; } Geometry;
static const Geometry geometry[] = {
    {"text", 60, 3}, {"box", 60, 10}, {"rule", 60, 3}, {"button", 60, 3}, {"item", 60, 3},
    {"cursor", 2, 2}, {"progress", 60, 10}, {"bars", 60, 10}, {"pie", 28, 12}, {"donut", 28, 12},
    {"scatter", 60, 10}, {"line", 60, 10}, {"digits", 30, 10}, {"edge", 60, 10},
    {"checkbox", 60, 3}, {"radio", 60, 3}, {"select", 60, 3}, {"scrollbar", 2, 12},
};

static uint32_t decode(NtByteView g)
{
    const unsigned char *b = (const unsigned char *)g.data;
    if (g.count == 1) return b[0];
    if (g.count == 2) return ((b[0] & 31u) << 6) | (b[1] & 63u);
    if (g.count == 3) return ((b[0] & 15u) << 12) | ((b[1] & 63u) << 6) | (b[2] & 63u);
    return 0xfffd;
}

static NtResult file_write(void *stream, NtByteView bytes)
{
    return fwrite(bytes.data, 1, bytes.count, stream) == bytes.count ?
        NT_RESULT_OK : NT_RESULT_TRANSPORT_FAILED;
}

/* The old border: rounded strokes in the widget ink over the fill, at the
 * widget's alpha, with one cell of padding inside, so the chart is inset
 * by two cells on every side. */
static NtResult border(Sheet *s, const Geometry *g)
{
    const NtBoxItem whole = {.columns = {.min = g->columns, .max = g->columns, .bounded = true}, .rows = {.min = g->rows, .max = g->rows, .bounded = true}, .grow_columns = false, .grow_rows = false};
    const NtBoxLayout stack = {.kind = NT_BOX_LAYOUT_STACK, .horizontal = NT_BOX_START, .vertical = NT_BOX_START,
                               .fallback = whole};
    const NtBoxLayout inset = {.kind = NT_BOX_LAYOUT_STACK, .padding = {.left = 2, .top = 2, .right = 2, .bottom = 2}, .horizontal = NT_BOX_START,
                               .vertical = NT_BOX_START,
                               .fallback = {.columns = {.min = g->columns - 4, .max = g->columns - 4, .bounded = true}, .rows = {.min = g->rows - 4, .max = g->rows - 4, .bounded = true},
                                            .grow_columns = false, .grow_rows = false}};
    const NtMixFrameOptions frame = {.glyphs = nt_border_glyphs(NT_BORDER_ROUNDED),
                                     .ink = {.color = s->ink, .alpha = s->disabled ? .38 : 1}};
    NtNodeId layers, node;
    NtResult r = nt_box_layout_mount(s->tree, s->slot, plain, &stack, &layers);
    if (r == NT_RESULT_OK) r = nt_mix_frame_mount(s->tree, layers, plain, &frame, &node);
    if (r == NT_RESULT_OK) r = nt_box_layout_mount(s->tree, layers, plain, &inset, &s->body);
    s->body_columns = g->columns - 4;
    return r;
}

static int usage(void)
{
    fputs("usage: widget_sheet <kind> <default|active> [--sampling cell|half|braille|hybrid|inherit]\n"
          "                    [--reveal MS] [--time MS] [--disabled] [--pulse] [--selected]\n"
          "                    [--change MS] [--replay] [--pattern KIND:PALETTE --palettes FILE]\n"
          "                    [--plus] [--start DEG] [--sweep DEG] [--border] [--dump PATH]\n",
          stderr);
    return 2;
}

int main(int argc, char **argv)
{
    if (argc < 3) return usage();
    const Geometry *g = NULL;
    for (size_t i = 0; i < sizeof(geometry) / sizeof(*geometry); ++i)
        if (!strcmp(argv[1], geometry[i].kind)) g = &geometry[i];
    if (!g || (strcmp(argv[2], "default") && strcmp(argv[2], "active"))) {
        fputs("widget_sheet: unknown kind or state\n", stderr);
        return 2;
    }
    Sheet s = {0};
    s.active = !strcmp(argv[2], "active");
    s.sampling = NT_SAMPLE_BRAILLE;
    s.reveal.easing = NT_SMOOTH;
    bool selected = s.active, replay = false, change = false, bordered = false;
    NtTimeUs now = s.active ? 650000 : 0, change_at = 0;
    const char *dump = NULL, *pattern = NULL, *palettes = NULL;
    for (int i = 3; i < argc; ++i) {
        const char *arg = argv[i], *next = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(arg, "--disabled")) s.disabled = true;
        else if (!strcmp(arg, "--pulse")) s.pulse = true;
        else if (!strcmp(arg, "--selected")) selected = true;
        else if (!strcmp(arg, "--replay")) replay = true;
        else if (!strcmp(arg, "--plus")) s.plus = true;
        else if (!strcmp(arg, "--border")) bordered = true;
        else if (!next) return usage();
        else if (!strcmp(arg, "--dump")) dump = argv[++i];
        else if (!strcmp(arg, "--pattern")) pattern = argv[++i];
        else if (!strcmp(arg, "--start")) s.start = atof(argv[++i]);
        else if (!strcmp(arg, "--sweep")) s.sweep = atof(argv[++i]);
        else if (!strcmp(arg, "--palettes")) palettes = argv[++i];
        else if (!strcmp(arg, "--time")) now = strtoull(argv[++i], NULL, 10) * 1000;
        else if (!strcmp(arg, "--reveal")) s.reveal.duration_us = strtoull(argv[++i], NULL, 10) * 1000;
        else if (!strcmp(arg, "--change")) { change = true; change_at = strtoull(argv[++i], NULL, 10) * 1000; }
        else if (!strcmp(arg, "--sampling")) {
            /* The old names; an inherited mode is the scene's hybrid, which
             * draws geometry as braille. */
            static const char *const names[] = {"cell", "half", "braille", "hybrid", "inherit"};
            static const NtSamplingMode modes[] = {NT_SAMPLE_CELL, NT_SAMPLE_HALF_BLOCK, NT_SAMPLE_BRAILLE,
                                                   NT_SAMPLE_HYBRID, NT_SAMPLE_HYBRID};
            size_t k = 0;
            while (k < 5 && strcmp(argv[i + 1], names[k])) ++k;
            if (k == 5) return usage();
            s.sampling = modes[k];
            ++i;
        } else return usage();
    }
    if (change && (!chart_kind(g->kind) || s.active || change_at > now)) return usage();
    if (bordered && (!chart_kind(g->kind) || g->columns < 5 || g->rows < 5)) return usage();
    static SourcePattern material;
    if (pattern) {
        source_pattern_init();
        if (!chart_kind(g->kind) || !load_pattern(pattern, palettes, &material)) return usage();
        s.pattern = &material;
        pattern_material = (NtPaint){.kind = NT_PAINT_SAMPLER, .content.sampler = {.sample = pattern_paint, .user = &material},
                                     .opacity = 1};
    }
    /* The widget fill: 0x142029, or 0x304844 when selected, mixed over the
     * screen at the state's alpha. */
    s.fill = nt_rgba_mix(RGB(0x101319u), RGB(selected ? 0x304844u : 0x142029u), s.active ? .7 : .3, NULL);
    s.ink = RGB(0x71c2bcu);
    const NtCellSize screen = {80, 24};
    NtNodeId root, place;
    const NtPanelOptions background = {.fill = RGB(0x101319u)};
    const NtBoxItem item = {.columns = {.min = g->columns, .max = g->columns, .bounded = true}, .rows = {.min = g->rows, .max = g->rows, .bounded = true}, .grow_columns = false, .grow_rows = false};
    const NtBoxLayout layout = {.kind = NT_BOX_LAYOUT_STACK, .padding = {.left = 8, .top = 5, .right = 0, .bottom = 0},
                                .horizontal = NT_BOX_START, .vertical = NT_BOX_START, .fallback = item};
    const NtPanelOptions slot = {.fill = s.fill};
    const NtPaintHook pulse = {.after = pulse_paint, .user = &s, .repaint_us = 20000};
    if (check(nt_tree_create(NULL, &s.tree), "tree") ||
        check(nt_panel_mount(s.tree, (NtNodeId){0}, plain, &background, &root), "background") ||
        check(nt_box_layout_mount(s.tree, root, plain, &layout, &place), "layout") ||
        check(nt_panel_mount(s.tree, place, plain, &slot, &s.slot), "slot") ||
        (s.pulse && check(nt_tree_set_paint_hook(s.tree, s.slot, &pulse), "pulse")) ||
        (s.body = s.slot, s.body_columns = g->columns, bordered && check(border(&s, g), "border")) ||
        check(build(&s, g->kind), g->kind) ||
        (change && (check(nt_tree_tick(s.tree, change_at, NT_MOTION_FULL), "tick") ||
                    check(chart_change(&s, g->kind, replay, change_at), "change"))) ||
        check(nt_tree_tick(s.tree, now, NT_MOTION_FULL), "tick") ||
        check(nt_tree_publish(s.tree, screen), "publish")) return 1;
    const NtFrame *frame = nt_tree_frame(s.tree);
    int ok = 1;
    if (dump) {
        FILE *out = fopen(dump, "w");
        ok = out != NULL;
        for (int32_t y = 0; ok && y < (int32_t)screen.rows; ++y)
            for (int32_t x = 0; ok && x < (int32_t)screen.columns; ++x) {
                NtCellView cell;
                ok = nt_frame_cell(frame, (NtCellPoint){x, y}, &cell) == NT_RESULT_OK;
                const NtRgba f = cell.style.foreground, b = cell.style.background;
                if (ok) fprintf(out, "%d\t%d\t%u\t%u\t%u\n", x, y, cell.glyph.count ? decode(cell.glyph) : 32,
                                ((unsigned)f.red << 16) | ((unsigned)f.green << 8) | f.blue,
                                ((unsigned)b.red << 16) | ((unsigned)b.green << 8) | b.blue);
            }
        if (out && fclose(out)) ok = 0;
    } else {
        NtAnsiPresenter presenter = {.capabilities = {.color = NT_COLOR_TRUECOLOR, .interactive = false,
                                                      .utf8 = true, .half_blocks = true, .braille = true,
                                                      .width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO}},
                                     .matte = RGB(0x101319u), .write = file_write, .write_context = stdout};
        const NtFrameSink sink = {.context = &presenter, .present = nt_ansi_present};
        ok = nt_frame_present(&sink, frame, 0) == NT_RESULT_OK;
    }
    nt_tree_destroy(s.tree);
    return ok ? 0 : 1;
}
