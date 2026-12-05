/* Widget looks (<nocturne/widget_look.h>): every name resolves; the rule
 * hue, segment hue and bar ink give the colours their formulas say and
 * move with column, segment and time; the pulse fill breathes and a zero
 * scale leaves the node alone; parameters change the result and bad
 * records fail; and the stock scene callbacks (marked stock in help) draw
 * the C frames, take parameters and refuse bad ones. */
#include <nocturne/layout.h>
#include <nocturne/scene.h>
#include <nocturne/widget_look.h>
#include <nocturne/widgets.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(condition) do { if (!(condition)) { ++failures; fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)
#define OK(call) CHECK((call) == NT_RESULT_OK)

static const NtMountOptions plain = {.enabled = true};
static uint32_t packed(NtRgba c) { return (uint32_t)c.red << 16 | (uint32_t)c.green << 8 | c.blue; }

static void names(void)
{
    static const char *const expected[] = {"rule-hue", "segment-hue", "bar-ink", "pulse-fill"};
    CHECK(nt_widget_look_count() == 4);
    for (size_t i = 0; i < 4; ++i) {
        NtWidgetLookInfo info;
        size_t index = 9;
        OK(nt_widget_look_info(i, &info));
        CHECK(!strcmp(info.name, expected[i]) && info.description[0]);
        OK(nt_widget_look_find(info.name, &index));
        CHECK(index == i);
    }
    size_t index;
    NtWidgetLookInfo info;
    CHECK(nt_widget_look_info(4, &info) == NT_RESULT_OUT_OF_RANGE);
    CHECK(nt_widget_look_find("glow", &index) == NT_RESULT_INVALID_ARGUMENT);
}

static NtRgba oklch(double l, double c, double h, NtRgbaConversion conversion)
{
    NtRgba out = {0};
    nt_color_to_rgba_with((NtColor){.space = NT_COLOR_OKLCH, .channel = {l, c, h}, .alpha = 1}, conversion, &out);
    return out;
}

static void formulas(void)
{
    /* The rule: hue = column * 7 + now / 20 ms, mod 360. */
    NtRuleHue rule = nt_rule_hue_stock();
    NtPaintCell cell = {.lead = {5, 0}, .now = 1230000};
    bool keep = true;
    OK(nt_rule_hue_glyph(&rule, &cell, &keep));
    CHECK(keep && packed(cell.style.foreground) == packed(oklch(.70, .065, (5 * 7 + 61) % 360, rule.conversion)));
    const uint32_t first = packed(cell.style.foreground);
    cell.now = 0;
    OK(nt_rule_hue_glyph(&rule, &cell, &keep));
    CHECK(packed(cell.style.foreground) != first);
    rule.column_step = 3601;
    CHECK(nt_rule_hue_glyph(&rule, &cell, &keep) == NT_RESULT_INVALID_ARGUMENT);
    /* The segments: hue = segment * 47 + slot * 90 + now / 20 ms. */
    NtSegmentHue seg = nt_segment_hue_stock();
    NtRgba c;
    OK(nt_segment_hue_color(&seg, (NtDigitsSegment){.slot = 1, .segment = 3, .now = 400000}, &c));
    CHECK(packed(c) == packed(oklch(.78, .11, (3 * 47 + 90 + 20) % 360, seg.conversion)));
    seg.segment_step = -47;
    OK(nt_segment_hue_color(&seg, (NtDigitsSegment){.slot = 0, .segment = 3, .now = 0}, &c));
    CHECK(packed(c) == packed(oklch(.78, .11, 360 - 141, seg.conversion)));
    seg.chroma = .5;
    CHECK(nt_segment_hue_color(&seg, (NtDigitsSegment){0}, &c) == NT_RESULT_INVALID_ARGUMENT);
    /* The bar: the ink toward #e3e1cb by 0.3 of its level. */
    NtBarInk bar = nt_bar_ink_stock();
    OK(nt_bar_ink_color(&bar, &(NtPlotInkAt){.point = {0, 0}}, &c));
    CHECK(packed(c) == 0x71c2bc);
    OK(nt_bar_ink_color(&bar, &(NtPlotInkAt){.point = {0, 1}}, &c));
    CHECK(c.red == (uint8_t)(0x71 + (0xe3 - 0x71) * .3 + .5) && c.blue == (uint8_t)(0xbc + (0xcb - 0xbc) * .3 + .5));
    /* A level far past 1 either way takes each channel to its end, never past it: white above, black below. */
    OK(nt_bar_ink_color(&bar, &(NtPlotInkAt){.point = {0, 1e6}}, &c));
    CHECK(packed(c) == 0xffffff);
    OK(nt_bar_ink_color(&bar, &(NtPlotInkAt){.point = {0, 1e9}}, &c));
    CHECK(packed(c) == 0xffffff);
    OK(nt_bar_ink_color(&bar, &(NtPlotInkAt){.point = {0, -1e6}}, &c));
    CHECK(packed(c) == 0x000000);
    bar.share = 2;
    CHECK(nt_bar_ink_color(&bar, &(NtPlotInkAt){0}, &c) == NT_RESULT_INVALID_ARGUMENT);
}

/* A 20 x 3 panel of #142029 under a pulse fill, published at a time. */
static uint32_t pulsed(const NtPulseFill *pulse, NtTimeUs now, int32_t x)
{
    NtTree *tree;
    NtNodeId node;
    uint32_t out = 0xffffffff;
    if (nt_tree_create(NULL, &tree)) return out;
    const NtPanelOptions fill = {.fill = {0x14, 0x20, 0x29, 255}};
    const NtPaintHook hook = nt_pulse_fill_hook(pulse);
    NtCellView cell;
    if (!nt_panel_mount(tree, (NtNodeId){0}, plain, &fill, &node) && !nt_tree_set_paint_hook(tree, node, &hook) &&
        !nt_tree_tick(tree, now, NT_MOTION_FULL) && !nt_tree_publish(tree, (NtCellSize){20, 3}) &&
        !nt_frame_cell(nt_tree_frame(tree), (NtCellPoint){x, 1}, &cell))
        out = packed(cell.style.background);
    nt_tree_destroy(tree);
    return out;
}

static void pulse(void)
{
    NtPulseFill p = nt_pulse_fill_stock();
    const uint32_t a = pulsed(&p, 0, 4), b = pulsed(&p, 250000, 4), c = pulsed(&p, 750000, 4);
    CHECK(a != 0x142029 && b != a && c != b && a != 0xffffffff);
    p.scale = 0;
    CHECK(pulsed(&p, 250000, 4) == 0x142029);
    /* A pattern breathes cell by cell. */
    NtPatternMaterial m = nt_pattern_material_defaults();
    m.brightness = 1000;
    p = nt_pulse_fill_stock();
    p.pattern = &m;
    CHECK(pulsed(&p, 250000, 2) != pulsed(&p, 250000, 15));
    p.base = .9;
    CHECK(pulsed(&p, 250000, 2) == 0xffffffff);   /* base + amplitude above 1 fails the frame */
}

/* ---- the scene ---- */

static NtResult command(NtScene *scene, const char *json) { return nt_scene_command(scene, (NtByteView){json, strlen(json)}); }

static NtRuleHue c_rule;
static NtSegmentHue c_segments;
static NtBarInk c_bar;
static NtPulseFill c_pulse;

/* The element under the stock callback and under the C record registered
 * as a callback of its own, compared over a second. */
static size_t compare(const char *stock, const char *own)
{
    NtScene *a, *b;
    size_t differ = 0;
    if (nt_scene_create(NULL, NULL, &a) || nt_scene_register_stock(a) || nt_scene_create(NULL, NULL, &b) || nt_scene_register_stock(b))
        return SIZE_MAX;
    const NtSceneCallback mine[] = {
        {.name = "c-rule", .kind = NT_SCENE_CALLBACK_PAINT_HOOK, .paint = nt_rule_hue_hook(&c_rule)},
        {.name = "c-segments", .kind = NT_SCENE_CALLBACK_DIGITS_INK, .ink = nt_segment_hue_ink(&c_segments)},
        {.name = "c-bar", .kind = NT_SCENE_CALLBACK_FUNCTION, .function = (void (*)(void))nt_bar_ink_color, .user = &c_bar, .signature = "plot-ink"},
        {.name = "c-pulse", .kind = NT_SCENE_CALLBACK_PAINT_HOOK, .paint = nt_pulse_fill_hook(&c_pulse)}};
    for (size_t i = 0; i < 4; ++i) if (nt_scene_register_callback(b, &mine[i])) return SIZE_MAX;
    if (command(a, stock) || command(b, own)) {
        fprintf(stderr, "refused: %s / %s\n", nt_scene_error(a), nt_scene_error(b));
        differ = SIZE_MAX;
    }
    for (NtTimeUs t = 0; differ != SIZE_MAX && t <= 1000000; t += 250000) {
        const NtFrame *x, *y;
        if (nt_scene_advance(a, t, NT_MOTION_FULL) || nt_scene_advance(b, t, NT_MOTION_FULL) ||
            nt_scene_render(a, (NtCellSize){40, 12}, &x) || nt_scene_render(b, (NtCellSize){40, 12}, &y)) { differ = SIZE_MAX; break; }
        for (int32_t r = 0; r < 12; ++r)
            for (int32_t q = 0; q < 40; ++q) {
                NtCellView p, o;
                nt_frame_cell(x, (NtCellPoint){q, r}, &p);
                nt_frame_cell(y, (NtCellPoint){q, r}, &o);
                if (p.glyph.count != o.glyph.count || packed(p.style.foreground) != packed(o.style.foreground) ||
                    packed(p.style.background) != packed(o.style.background)) ++differ;
            }
    }
    nt_scene_destroy(a);
    nt_scene_destroy(b);
    return differ;
}

#define RULE(hook) "{\"op\":\"rule\",\"id\":\"r\",\"foreground\":\"#71c2bc\",\"pattern\":{\"glyphs\":[\"\\u2500\",\"\\u00b7\"],\"stepUs\":150000},\"paintHook\":" hook "}"
#define DIGITS(ink) "{\"op\":\"digits\",\"id\":\"d\",\"value\":67,\"face\":\"segments\",\"sampling\":\"braille\",\"foreground\":\"#71c2bc\",\"ink\":" ink "}"
#define BARS(ink) "{\"op\":\"plot\",\"id\":\"p\",\"kind\":\"bars\",\"sampleColors\":true,\"foreground\":\"#71c2bc\",\"domain\":{\"x\":{\"min\":0,\"max\":1},\"y\":{\"min\":0,\"max\":1}}," \
                  "\"data\":[{\"x\":0,\"y\":0.3},{\"x\":0.5,\"y\":0.9},{\"x\":1,\"y\":0.6}],\"reveal\":{\"durationUs\":800000},\"ink\":" ink "}"
#define PANEL(hook) "{\"op\":\"panel\",\"id\":\"q\",\"fill\":\"#142029\",\"paintHook\":" hook "}"

static void scene(void)
{
    c_rule = nt_rule_hue_stock();
    c_segments = nt_segment_hue_stock();
    c_bar = nt_bar_ink_stock();
    c_pulse = nt_pulse_fill_stock();
    CHECK(compare(RULE("\"rule-hue\""), RULE("\"c-rule\"")) == 0);
    CHECK(compare(DIGITS("\"segment-hue\""), DIGITS("\"c-segments\"")) == 0);
    CHECK(compare(BARS("\"bar-ink\""), BARS("\"c-bar\"")) == 0);
    CHECK(compare(PANEL("\"pulse-fill\""), PANEL("\"c-pulse\"")) == 0);
    /* Parameters reach the record. */
    c_rule.column_step = 30; c_rule.chroma = .1;
    CHECK(compare(RULE("{\"callback\":\"rule-hue\",\"params\":{\"columnStep\":30,\"chroma\":0.1}}"), RULE("\"c-rule\"")) == 0);
    CHECK(compare(RULE("\"rule-hue\""), RULE("\"c-rule\"")) > 0);
    c_segments.slot_step = 10; c_segments.lightness = .6;
    CHECK(compare(DIGITS("{\"callback\":\"segment-hue\",\"params\":{\"slotStep\":10,\"lightness\":0.6}}"), DIGITS("\"c-segments\"")) == 0);
    c_bar.toward = (NtRgba){255, 0, 0, 255}; c_bar.share = 1;
    CHECK(compare(BARS("{\"callback\":\"bar-ink\",\"params\":{\"toward\":16711680,\"share\":1}}"), BARS("\"c-bar\"")) == 0);
    /* A colour param may be written as every scene colour is. */
    CHECK(compare(BARS("{\"callback\":\"bar-ink\",\"params\":{\"toward\":\"#FF0000\",\"share\":1}}"), BARS("\"c-bar\"")) == 0);
    c_pulse.color = (NtRgba){255, 200, 0, 255}; c_pulse.period_us = 400000;
    CHECK(compare(PANEL("{\"callback\":\"pulse-fill\",\"params\":{\"color\":16762880,\"periodUs\":400000}}"), PANEL("\"c-pulse\"")) == 0);

    NtScene *s;
    OK(nt_scene_create(NULL, NULL, &s));
    OK(nt_scene_register_stock(s));
    static const char *const bad[] = {
        RULE("{\"callback\":\"rule-hue\",\"params\":{\"columnStep\":4000}}"),
        RULE("{\"callback\":\"rule-hue\",\"params\":{\"chroma\":\"wide\"}}"),
        DIGITS("{\"callback\":\"segment-hue\",\"params\":{\"stepUs\":0}}"),
        BARS("{\"callback\":\"bar-ink\",\"params\":{\"share\":1.5}}"),
        BARS("{\"callback\":\"bar-ink\",\"params\":{\"ink\":\"#12345\"}}"),
        BARS("{\"callback\":\"bar-ink\",\"params\":{\"ink\":\"teal\"}}"),
        PANEL("{\"callback\":\"pulse-fill\",\"params\":{\"base\":0.9,\"amplitude\":0.2}}"),
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i)
        if (command(s, bad[i]) == NT_RESULT_OK) { ++failures; fprintf(stderr, "scene accepted %s\n", bad[i]); }
    /* Help lists them as stock; a host registering the name again owns it. */
    NtJsonWriter *w;
    OK(nt_json_writer_create(NULL, 0, &w));
    OK(nt_scene_help(s, w));
    NtByteView help = nt_json_writer_view(w);
    char *text = malloc(help.count + 1);
    memcpy(text, help.data, help.count);
    text[help.count] = 0;
    for (const char *const *name = (const char *const[]){"\"rule-hue\"", "\"segment-hue\"", "\"bar-ink\"", "\"pulse-fill\"", "\"caret-breathe\"", NULL};
         *name; ++name) {
        const char *at = strstr(text, *name);
        const char *end = at ? strchr(at, '}') : NULL;
        const char *stock = at ? strstr(at, "\"stock\":true") : NULL;
        CHECK(at && stock && stock < end);
    }
    free(text);
    const NtSceneCallback own = {.name = "rule-hue", .kind = NT_SCENE_CALLBACK_PAINT_HOOK, .paint = nt_rule_hue_hook(&c_rule)};
    OK(nt_scene_register_callback(s, &own));
    OK(nt_scene_help(s, w));
    help = nt_json_writer_view(w);
    text = malloc(help.count + 1);
    memcpy(text, help.data, help.count);
    text[help.count] = 0;
    const char *at = strstr(text, "\"rule-hue\"");
    CHECK(at && (!strstr(at, "\"stock\":true") || strstr(at, "\"stock\":true") > strchr(at, '}')));
    free(text);
    nt_json_writer_destroy(w);
    nt_scene_destroy(s);
}

int main(void)
{
    names();
    formulas();
    pulse();
    scene();
    if (failures) fprintf(stderr, "%d failures\n", failures);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
