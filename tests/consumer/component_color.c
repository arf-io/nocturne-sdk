/* Color on ordinary components without writing a callback: color effects,
 * a material that steps along a label's characters, and blend modes on
 * what a stock component writes. Through the material hook in C and
 * through a scene document. */
#include <nocturne/layout.h>
#include <nocturne/material.h>
#include <nocturne/scene.h>
#include <nocturne/widgets.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "component color consumer line %d: %s\n", __LINE__, #condition); \
    exit(EXIT_FAILURE); \
} } while (0)
#define OK(call) CHECK((call) == NT_RESULT_OK)

static const NtMountOptions display = {.enabled = true, .focusable = false, .hit_testable = false};
static const NtCellSize SIZE = {16, 3};

static bool same(NtRgba a, NtRgba b) { return a.red == b.red && a.green == b.green && a.blue == b.blue && a.alpha == b.alpha; }
static bool near(NtRgba a, NtRgba b)
{
    return abs(a.red - b.red) <= 1 && abs(a.green - b.green) <= 1 && abs(a.blue - b.blue) <= 1;
}

static void effects(void)
{
    const NtRgba teal = {40, 180, 160, 200};
    NtRgba out;
#define ONE(kind_, amount_) nt_rgba_apply_effects(teal, &(NtColorEffect){.kind = kind_, .amount = amount_}, 1)
    CHECK(same(nt_rgba_apply_effects(teal, NULL, 0), teal));
    CHECK(same(ONE(NT_EFFECT_INVERT, 1), (NtRgba){215, 75, 95, 200}) && same(ONE(NT_EFFECT_INVERT, 0), teal));
    CHECK(same(ONE(NT_EFFECT_OPACITY, .5), (NtRgba){40, 180, 160, 100}));
    out = ONE(NT_EFFECT_GRAYSCALE, 1);
    CHECK(out.red == out.green && out.green == out.blue && out.red > 40 && out.red < 180 && out.alpha == 200);
    out = ONE(NT_EFFECT_GRAYSCALE, .5);
    CHECK(out.red > 40 && out.green < 180 && out.green > out.red);
    out = ONE(NT_EFFECT_EXPOSURE, 1);
    CHECK(out.red > 40 && out.green > 180 && out.blue > 160);
    CHECK(same(ONE(NT_EFFECT_EXPOSURE, 0), teal) && ONE(NT_EFFECT_EXPOSURE, -1).green < 180);
    CHECK(same(ONE(NT_EFFECT_CONTRAST, 1), teal) && same(ONE(NT_EFFECT_CONTRAST, 0), (NtRgba){128, 128, 128, 200}));
    out = ONE(NT_EFFECT_CONTRAST, 2);
    CHECK(out.red == 0 && out.green == 233 && out.blue == 193);
    CHECK(same(ONE(NT_EFFECT_GAMMA, 1), teal) && ONE(NT_EFFECT_GAMMA, 2).red > 40 && ONE(NT_EFFECT_GAMMA, .5).red < 40);
    CHECK(same(ONE(NT_EFFECT_POSTERIZE, 2), (NtRgba){0, 255, 255, 200}));
    CHECK(same(ONE(NT_EFFECT_POSTERIZE, 3), (NtRgba){0, 128, 128, 200}));
    CHECK(same(ONE(NT_EFFECT_THRESHOLD, .2), (NtRgba){255, 255, 255, 200}) && same(ONE(NT_EFFECT_THRESHOLD, .6), (NtRgba){0, 0, 0, 200}));
    out = ONE(NT_EFFECT_HUE, 180);
    CHECK(out.red > out.green && out.alpha == 200);                  /* teal turns toward red */
    CHECK(near(ONE(NT_EFFECT_HUE, 360), teal) && near(ONE(NT_EFFECT_SATURATE, 1), teal));
    out = ONE(NT_EFFECT_SATURATE, 0);
    CHECK(abs(out.red - out.green) <= 2 && abs(out.green - out.blue) <= 2);
    CHECK(same(ONE(NT_EFFECT_BRIGHTNESS, .5), (NtRgba){20, 90, 80, 200}) && same(ONE(NT_EFFECT_BRIGHTNESS, 4), (NtRgba){160, 255, 255, 200}));
#undef ONE
    /* A list applies in order. */
    const NtColorEffect chain[] = {{NT_EFFECT_GRAYSCALE, 1}, {NT_EFFECT_INVERT, 1}, {NT_EFFECT_OPACITY, .25}};
    const NtRgba gray = nt_rgba_apply_effects(teal, chain, 1), both = nt_rgba_apply_effects(teal, chain, 3);
    CHECK(both.red == 255 - gray.red && both.alpha == 50);
    /* Out-of-range amounts are invalid, and leave the color alone. */
    const NtColorEffect bad[] = {{NT_EFFECT_INVERT, 2}, {NT_EFFECT_GAMMA, 0}, {NT_EFFECT_POSTERIZE, 1}, {NT_EFFECT_CONTRAST, -1},
                                 {NT_EFFECT_OPACITY, NAN}, {(NtColorEffectKind)40, 1}};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i)
        CHECK(!nt_color_effects_valid(&bad[i], 1) && same(nt_rgba_apply_effects(teal, &bad[i], 1), teal));
    CHECK(nt_color_effects_valid(NULL, 0) && !nt_color_effects_valid(NULL, 1));
    NtColorEffectKind kind;
    CHECK(nt_color_effect_parse("posterize", &kind) == NT_RESULT_OK && kind == NT_EFFECT_POSTERIZE);
    CHECK(nt_color_effect_parse("sepia", &kind) == NT_RESULT_UNSUPPORTED_CAPABILITY);
    puts("effects: eleven adjustments, applied in order, validated");
}

/* A backing panel with a label over it, at (2, 1). */
typedef struct Stage { NtTree *tree; NtNodeId back, stack, label; } Stage;

static Stage stage(NtRgba back, NtRgba ink, NtRgba label_fill)
{
    Stage s;
    NtNodeId slot;
    OK(nt_tree_create(NULL, &s.tree));
    OK(nt_panel_mount(s.tree, (NtNodeId){0}, display, &(NtPanelOptions){.fill = back}, &s.back));
    const NtBoxLayout layers = {.kind = NT_BOX_LAYOUT_STACK, .fallback = {.columns = {.min = 16, .max = 16, .bounded = true}, .rows = {.min = 3, .max = 3, .bounded = true}}};
    OK(nt_box_layout_mount(s.tree, s.back, display, &layers, &s.stack));
    const NtBoxLayout at = {.kind = NT_BOX_LAYOUT_STACK, .padding = {.left = 2, .top = 1, .right = 0, .bottom = 0},
                            .fallback = {.columns = {.min = 8, .max = 8, .bounded = true}, .rows = {.min = 1, .max = 1, .bounded = true}}};
    OK(nt_box_layout_mount(s.tree, s.stack, display, &at, &slot));
    const NtLabelOptions label = {.text = {"NOCTURNE", 8}, .style = {.width = {NT_WIDTH_ONE, NT_WIDTH_TWO}, .tab_stop = 4,
                                  .color = {.foreground = ink, .background = label_fill}}};
    OK(nt_label_mount(s.tree, slot, display, &label, &s.label));
    return s;
}

static NtCellView cell(const Stage *s, int32_t x, int32_t y)
{
    NtCellView c;
    OK(nt_frame_cell(nt_tree_frame(s->tree), (NtCellPoint){x, y}, &c));
    return c;
}

static void show(Stage *s, NtMaterialHook *material)
{
    if (material) {
        const NtPaintHook hook = nt_material_hook(material);
        OK(nt_tree_set_paint_hook(s->tree, s->label, &hook));
    }
    OK(nt_tree_tick(s->tree, 0, NT_MOTION_FULL));
    OK(nt_tree_publish(s->tree, SIZE));
}

static const NtRgba NIGHT = {20, 30, 60, 255}, PAPER = {240, 240, 240, 255};

static void stepping(void)
{
    /* A hue that turns 30 degrees per index. Without a step every character
     * has one color; with a step of one each has the next hue. */
    NtPaint hue = {.kind = NT_PAINT_CHANNELS, .opacity = 1};
    hue.content.channels = (NtPaintChannels){.space = NT_COLOR_OKLCH, .per_index = true, .hue_step = 30,
        .channel = {nt_paint_track_constant(.75), nt_paint_track_constant(.14), nt_paint_track_constant(20), nt_paint_track_constant(0)}};
    NtMaterialHook material = {.ink = &hue};
    Stage s = stage(NIGHT, PAPER, (NtRgba){0});
    show(&s, &material);
    for (int x = 3; x < 10; ++x) CHECK(same(cell(&s, x, 1).style.foreground, cell(&s, 2, 1).style.foreground));
    const NtRgba flat = cell(&s, 2, 1).style.foreground;
    material.index_step = 1;
    OK(nt_tree_invalidate(s.tree, s.label, NT_INVALIDATE_PAINT));
    show(&s, NULL);
    CHECK(same(cell(&s, 2, 1).style.foreground, flat));
    for (int x = 2; x < 10; ++x) {
        NtRgba expected;
        OK(nt_paint_sample_index_rgba(&hue, (NtPaintSample){.x = x - 2, .y = 0, .motion = NT_MOTION_FULL}, x - 2, material.conversion, &expected));
        CHECK(same(cell(&s, x, 1).style.foreground, expected));
        if (x > 2) CHECK(!same(cell(&s, x, 1).style.foreground, cell(&s, x - 1, 1).style.foreground));
    }
    /* The fill paint steps by cell. */
    material = (NtMaterialHook){.fill = &hue, .fill_index_step = 2};
    OK(nt_tree_invalidate(s.tree, s.label, NT_INVALIDATE_PAINT));
    show(&s, &material);
    NtRgba third;
    OK(nt_paint_sample_index_rgba(&hue, (NtPaintSample){.x = 3, .y = 0, .motion = NT_MOTION_FULL}, 6, material.conversion, &third));
    CHECK(same(cell(&s, 5, 1).style.background, third) && !same(cell(&s, 5, 1).style.background, cell(&s, 6, 1).style.background));
    nt_tree_destroy(s.tree);
    puts("stepping: a material's index walks along a label's characters and a fill's cells");
}

static void blending(void)
{
    /* A label with an orange plate over a night panel. */
    const NtRgba orange = {250, 150, 40, 255}, ink = {200, 255, 220, 255};
    const NtCompositeOptions multiply = {.blend = NT_BLEND_MULTIPLY}, screen = {.blend = NT_BLEND_SCREEN};
    NtRgba plain_fill, expected;

    Stage plain = stage(NIGHT, ink, orange);
    show(&plain, NULL);
    plain_fill = cell(&plain, 4, 1).style.background;
    CHECK(same(plain_fill, orange) && same(cell(&plain, 4, 1).style.foreground, ink));
    nt_tree_destroy(plain.tree);

    /* Multiply the plate into the panel; screen the ink over the result. */
    NtMaterialHook material = {.fill_composite = &multiply, .ink_composite = &screen};
    Stage s = stage(NIGHT, ink, orange);
    show(&s, &material);
    OK(nt_rgba_composite(NIGHT, orange, &multiply, &expected));
    CHECK(same(cell(&s, 4, 1).style.background, expected) && !same(expected, orange) && expected.red < NIGHT.red + 1);
    NtRgba lit;
    OK(nt_rgba_composite(expected, ink, &screen, &lit));
    CHECK(same(cell(&s, 4, 1).style.foreground, lit) && cell(&s, 4, 1).glyph.data[0] == 'C');
    CHECK(same(cell(&s, 0, 0).style.background, NIGHT));            /* outside the label nothing changes */

    /* Only the ink composited: fills are plain source-over. */
    material = (NtMaterialHook){.ink_composite = &multiply};
    OK(nt_tree_invalidate(s.tree, s.label, NT_INVALIDATE_PAINT));
    show(&s, &material);
    OK(nt_rgba_composite(orange, ink, &multiply, &expected));
    CHECK(near(cell(&s, 4, 1).style.background, orange) && same(cell(&s, 4, 1).style.foreground, expected));

    /* A fill paint composites over what lies beneath, cell by cell. */
    NtPaint wash = {.kind = NT_PAINT_SOLID, .opacity = 1, .content.solid = {.space = NT_COLOR_SRGB, .channel = {1, .5, .5, 0}, .alpha = 1}};
    material = (NtMaterialHook){.fill = &wash, .fill_composite = &screen};
    Stage clear = stage(NIGHT, ink, (NtRgba){0});
    show(&clear, &material);
    OK(nt_rgba_composite(NIGHT, (NtRgba){255, 128, 128, 255}, &screen, &expected));
    CHECK(same(cell(&clear, 4, 1).style.background, expected) && expected.blue > NIGHT.blue && expected.blue < 255);
    nt_tree_destroy(clear.tree);

    /* A plate screened over text: the text beneath shows through the same
     * composite, as its background does, and stays readable. */
    {
        Stage under = stage(NIGHT, ink, (NtRgba){0});
        NtNodeId plate;
        const NtRgba glass = {90, 60, 200, 255};
        OK(nt_panel_mount(under.tree, under.stack, display, &(NtPanelOptions){.fill = glass}, &plate));
        NtMaterialHook over = {.fill_composite = &screen};
        const NtPaintHook hook = nt_material_hook(&over);
        OK(nt_tree_set_paint_hook(under.tree, plate, &hook));
        show(&under, NULL);
        NtRgba text;
        OK(nt_rgba_composite(NIGHT, glass, &screen, &expected));
        OK(nt_rgba_composite(ink, glass, &screen, &text));
        CHECK(same(cell(&under, 4, 1).style.background, expected) && cell(&under, 4, 1).glyph.data[0] == 'C');
        CHECK(same(cell(&under, 4, 1).style.foreground, text) && same(cell(&under, 0, 0).style.background, expected));
        /* The same with the plate's color coming from a fill paint. */
        NtPaint violet = {.kind = NT_PAINT_SOLID, .opacity = 1, .content.solid = nt_color_from_rgba(glass)};
        OK(nt_panel_set(under.tree, plate, &(NtPanelOptions){.fill = {0}}));
        over = (NtMaterialHook){.fill = &violet, .fill_composite = &screen};
        const NtPaintHook painted = nt_material_hook(&over);
        OK(nt_tree_set_paint_hook(under.tree, plate, &painted));
        show(&under, NULL);
        CHECK(near(cell(&under, 4, 1).style.background, expected) && cell(&under, 4, 1).glyph.data[0] == 'C' &&
              near(cell(&under, 4, 1).style.foreground, text));
        nt_tree_destroy(under.tree);
    }

    /* Dissolve varies by cell: some cells take the plate, some keep the panel. */
    const NtCompositeOptions dissolve = {.blend = NT_BLEND_DISSOLVE, .seed = 5};
    material = (NtMaterialHook){.fill_composite = &dissolve};
    Stage half = stage(NIGHT, ink, (NtRgba){250, 150, 40, 128});
    show(&half, &material);
    unsigned plate = 0, panel = 0;
    for (int x = 2; x < 10; ++x) {
        const NtRgba b = cell(&half, x, 1).style.background;
        if (same(b, NIGHT)) ++panel; else ++plate;
    }
    CHECK(plate && panel);
    nt_tree_destroy(half.tree);

    /* A mix rule and a composite together are refused. */
    const NtMaterialMix mix = {.fill_alpha = .5};
    material = (NtMaterialHook){.fill_composite = &multiply, .mix = &mix};
    const NtPaintHook hook = nt_material_hook(&material);
    OK(nt_tree_set_paint_hook(s.tree, s.label, &hook));
    OK(nt_tree_invalidate(s.tree, s.label, NT_INVALIDATE_PAINT));
    CHECK(nt_tree_publish(s.tree, SIZE) == NT_RESULT_INVALID_ARGUMENT);
    nt_tree_destroy(s.tree);
    puts("blending: blend modes on a stock component's fills, ink and fill paint");
}

static void filtered(void)
{
    const NtRgba orange = {250, 150, 40, 255}, ink = {200, 255, 220, 255};
    const NtColorEffect gray[] = {{NT_EFFECT_GRAYSCALE, 1}}, negative[] = {{NT_EFFECT_INVERT, 1}, {NT_EFFECT_BRIGHTNESS, .5}};
    NtMaterialHook material = {.ink_effects = gray, .ink_effect_count = 1, .fill_effects = negative, .fill_effect_count = 2};
    Stage s = stage(NIGHT, ink, orange);
    show(&s, &material);
    CHECK(same(cell(&s, 4, 1).style.foreground, nt_rgba_apply_effects(ink, gray, 1)));
    CHECK(same(cell(&s, 4, 1).style.background, nt_rgba_apply_effects(orange, negative, 2)));
    CHECK(same(cell(&s, 0, 0).style.background, NIGHT));
    /* After an ink paint, the effects apply to the sampled ink. */
    NtPaint red = {.kind = NT_PAINT_SOLID, .opacity = 1, .content.solid = {.space = NT_COLOR_SRGB, .channel = {1, 0, 0, 0}, .alpha = 1}};
    material = (NtMaterialHook){.ink = &red, .ink_effects = negative, .ink_effect_count = 1};
    OK(nt_tree_invalidate(s.tree, s.label, NT_INVALIDATE_PAINT));
    show(&s, &material);
    CHECK(same(cell(&s, 4, 1).style.foreground, (NtRgba){0, 255, 255, 255}));
    /* An invalid list fails the frame. */
    const NtColorEffect bad[] = {{NT_EFFECT_POSTERIZE, 1}};
    material = (NtMaterialHook){.ink_effects = bad, .ink_effect_count = 1};
    const NtPaintHook hook = nt_material_hook(&material);
    OK(nt_tree_set_paint_hook(s.tree, s.label, &hook));
    OK(nt_tree_invalidate(s.tree, s.label, NT_INVALIDATE_PAINT));
    CHECK(nt_tree_publish(s.tree, SIZE) == NT_RESULT_INVALID_ARGUMENT);
    nt_tree_destroy(s.tree);
    puts("filtered: color effects on a stock component's ink and fills");
}

static void focus(void)
{
    /* A hue that turns with time, strongest on row 2: rows further away are
     * darker, grayer and slower. */
    NtPaint p = {.kind = NT_PAINT_CHANNELS, .opacity = 1};
    p.content.channels = (NtPaintChannels){.space = NT_COLOR_OKLCH,
        .channel = {nt_paint_track_constant(.8), nt_paint_track_constant(.15),
                    {.initial = 0, .rate = 90, .minimum = 0, .maximum = 360, .boundary = NT_PAINT_LOOP}, nt_paint_track_constant(0)}};
    NtColor plain, near_row, far_row, same_row, capped;
    const NtPaintSample at = {.x = 5, .y = 2, .elapsed_us = 2000000, .motion = NT_MOTION_FULL};
    NtPaintSample away = at, further = at, on_band = at;
    away.y = 4;
    further.y = 7;
    OK(nt_paint_sample(&p, at, &plain));
    p.focus = (NtPaintFocus){.mode = NT_PAINT_FOCUS_ROW, .center_y = 2, .speed_falloff = .5, .saturation_falloff = .25, .brightness_falloff = .1};
    OK(nt_paint_sample(&p, at, &same_row));
    OK(nt_paint_sample(&p, away, &near_row));
    OK(nt_paint_sample(&p, further, &far_row));
    /* On the focus the paint is untouched. */
    CHECK(same_row.space == plain.space && same_row.channel[0] == plain.channel[0] && same_row.channel[2] == plain.channel[2]);
    /* Two rows away: lightness 0.9^2, chroma 0.75^2, the clock a quarter as fast. */
    CHECK(fabs(near_row.channel[0] - .8 * .81) < 1e-9 && fabs(near_row.channel[1] - .15 * .5625) < 1e-9);
    CHECK(fabs(near_row.channel[2] - 45) < 1e-6 && fabs(plain.channel[2] - 180) < 1e-6);
    CHECK(far_row.channel[0] < near_row.channel[0] && far_row.channel[1] < near_row.channel[1]);
    /* Reach caps the distance; the other modes measure their own way. */
    p.focus.reach = 2;
    OK(nt_paint_sample(&p, further, &capped));
    CHECK(fabs(capped.channel[0] - near_row.channel[0]) < 1e-12);
    p.focus = (NtPaintFocus){.mode = NT_PAINT_FOCUS_COLUMN, .center_x = 5, .brightness_falloff = .5};
    OK(nt_paint_sample(&p, away, &capped));
    CHECK(fabs(capped.channel[0] - .8) < 1e-12);                   /* same column: no distance */
    p.focus.mode = NT_PAINT_FOCUS_RADIAL;
    p.focus.center_y = 2;
    OK(nt_paint_sample(&p, away, &capped));
    CHECK(fabs(capped.channel[0] - .8 * pow(.5, 4)) < 1e-9);       /* two rows count as four columns */
    p.focus.mode = NT_PAINT_FOCUS_DIAGONAL;
    on_band.x = 9;
    on_band.y = 0;                                                 /* four columns right, two rows up */
    OK(nt_paint_sample(&p, on_band, &capped));
    CHECK(fabs(capped.channel[0] - .8) < 1e-12);
    p.focus.saturation_falloff = 1.5;
    CHECK(nt_paint_sample(&p, at, &capped) == NT_RESULT_INVALID_ARGUMENT);
    puts("focus: a paint dims, desaturates and slows with distance from a row, column, point or band");
}

static NtCellView scene_cell(NtScene *scene, int32_t x, int32_t y)
{
    const NtFrame *frame;
    NtCellView c;
    OK(nt_scene_render(scene, (NtCellSize){12, 2}, &frame));
    OK(nt_frame_cell(frame, (NtCellPoint){x, y}, &c));
    return c;
}

static void documents(void)
{
    NtScene *scene;
    OK(nt_scene_create(NULL, NULL, &scene));
    OK(nt_scene_register_stock(scene));
    const char *doc =
        "[{\"op\":\"paint\",\"id\":\"hue\",\"kind\":\"channels\",\"channels\":{\"space\":\"oklch\",\"perIndex\":true,\"hueStep\":30,"
        "\"channels\":[{\"initial\":0.75,\"minimum\":0.75,\"maximum\":0.75},{\"initial\":0.14,\"minimum\":0.14,\"maximum\":0.14},"
        "{\"initial\":20,\"minimum\":20,\"maximum\":20},{}]}},"
        "{\"op\":\"material\",\"id\":\"rainbow\",\"ink\":\"hue\",\"indexStep\":1,\"fillComposite\":{\"blend\":\"multiply\"},"
        "\"inkEffects\":[{\"kind\":\"brightness\",\"amount\":0.5}]},"
        "{\"op\":\"panel\",\"id\":\"back\",\"fill\":\"#fa9628\"},"
        "{\"op\":\"label\",\"id\":\"word\",\"parent\":\"back\",\"text\":\"NOCTURNE\",\"foreground\":\"#ffffff\",\"material\":\"rainbow\"}]";
    if (nt_scene_command(scene, (NtByteView){doc, strlen(doc)}) != NT_RESULT_OK) {
        fprintf(stderr, "scene refused: %s\n", nt_scene_error(scene));
        exit(EXIT_FAILURE);
    }
    OK(nt_scene_advance(scene, 0, NT_MOTION_FULL));
    NtRgba previous = {0};
    for (int x = 0; x < 8; ++x) {
        const NtCellView c = scene_cell(scene, x, 0);
        CHECK(c.glyph.count == 1 && c.glyph.data[0] == "NOCTURNE"[x]);
        CHECK(!same(c.style.foreground, previous));
        previous = c.style.foreground;
        CHECK(c.style.foreground.red <= 128 && c.style.foreground.green <= 128 && c.style.foreground.blue <= 128);
    }
    nt_scene_destroy(scene);

    /* A mix and a composite, or an effect out of range, are refused by name. */
    static const char *const refused[][2] = {
        {"{\"op\":\"material\",\"id\":\"m\",\"mix\":{\"fillAlpha\":0.5},\"inkComposite\":{\"blend\":\"screen\"}}", "mix"},
        {"{\"op\":\"material\",\"id\":\"m\",\"inkEffects\":[{\"kind\":\"gamma\",\"amount\":0}]}", "inkEffects"},
        {"{\"op\":\"material\",\"id\":\"m\",\"fillEffects\":[{\"kind\":\"sepia\",\"amount\":1}]}", "kind"},
    };
    for (size_t i = 0; i < 3; ++i) {
        OK(nt_scene_create(NULL, NULL, &scene));
        OK(nt_scene_register_stock(scene));
        CHECK(nt_scene_command(scene, (NtByteView){refused[i][0], strlen(refused[i][0])}) != NT_RESULT_OK);
        CHECK(strstr(nt_scene_error(scene), refused[i][1]));
        nt_scene_destroy(scene);
    }
    puts("documents: stepping, effects and blending as material fields");
}

int main(void)
{
    effects();
    stepping();
    blending();
    filtered();
    focus();
    documents();
    return 0;
}
