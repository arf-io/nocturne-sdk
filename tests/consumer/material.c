/* Material paint: tracks, channel colors, stops, indexed palettes, caller
 * samplers and the material paint hook on a stock component.
 *   nocturne_material --track < rows
 * reads "initial rate min max step period_us boundary easing seed time_us
 * index trig" rows (trig 1: the table cosine for sine easing) and prints each value's bits, for tools/parity/material_parity.py
 * to compare with the original engine's nrTrack. */
#include <nocturne/controls.h>
#include <nocturne/editor.h>
#include <nocturne/material.h>
#include <nocturne/cell_art.h>
#include <nocturne/numeric.h>
#include <nocturne/layout.h>
#include <nocturne/skin.h>
#include <nocturne/widgets.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

static uint32_t rgb(NtRgba c) { return (uint32_t)c.red << 16 | (uint32_t)c.green << 8 | c.blue; }

static double track(NtPaintTrack t, NtTimeUs us, double index)
{
    double v;
    CHECK(nt_paint_track_sample(&t, us, index, &v) == NT_RESULT_OK);
    return v;
}

static double half_sine(void *user, double degrees) { (void)user; return nt_table_sin(degrees) / 2; }
static double angle_of(void *user, double angle) { (void)user; return angle; }

/* Math sources: the table cosine reproduces the original sine easing and
 * the one OKLCH color the stock cosine rounds differently. A member wins
 * over the source, a missing one falls back to it, and a radian record
 * sees its angles converted. */
static void trig(void)
{
    static const NtMath table = {.source = NT_MATH_TABLE};
    const NtMath bundled = {.source = NT_MATH_BUNDLED}, halved = {.source = NT_MATH_TABLE, .sine = half_sine};
    CHECK(nt_math_sin(&table, 30) == nt_table_sin(30) && nt_math_cos(NULL, 0) == 1);
    CHECK(nt_math_sin(&bundled, 90) == nt_sin(90 * 0.017453292519943295769));
    CHECK(nt_math_sin(&halved, 90) == .5 && nt_math_cos(&halved, 30) == nt_table_cos(30));
    const NtMath radians = {.unit = NT_ANGLE_RADIANS, .sine = angle_of};
    CHECK(nt_math_sin(&radians, 180) == 180 * 3.14159265358979323846 / 180);
    const NtMath broken = {.source = (NtMathSource)7};
    CHECK(!nt_math_valid(&broken) && isnan(nt_math_cos(&broken, 0)) && nt_math_valid(NULL));
    NtPaintTrack eased = {.rate = 1, .maximum = 1, .easing = NT_SINE, .math = &table};
    double v;
    CHECK(nt_paint_track_sample(&eased, 300000, 0, &v) == NT_RESULT_OK && v == .5 - .5 * nt_table_cos(.3 * 180));
    eased.math = &broken;
    CHECK(nt_paint_track_sample(&eased, 300000, 0, &v) == NT_RESULT_INVALID_ARGUMENT);
    const NtColor color = {.space = NT_COLOR_OKLCH, .channel = {0.7601480013388371, 0.20097916605342014, 75.97924395955144, 0}, .alpha = 1};
    NtRgba out;
    CHECK(nt_color_to_rgba_with(color, (NtRgbaConversion){.gamut = NT_GAMUT_REDUCE_CHROMA, .rounding = NT_QUANTIZE_LINEAR, .chroma_steps = 16, .math = &table},
                                &out) == NT_RESULT_OK && rgb(out) == 0xeaa100);
    CHECK(nt_color_to_rgba_with(color, (NtRgbaConversion){.gamut = NT_GAMUT_REDUCE_CHROMA, .rounding = NT_QUANTIZE_LINEAR, .chroma_steps = 16, .math = NULL},
                                &out) == NT_RESULT_OK && rgb(out) == 0xeaa000);
    CHECK(nt_color_to_rgba_with(color, (NtRgbaConversion){.gamut = NT_GAMUT_REDUCE_CHROMA, .rounding = NT_QUANTIZE_LINEAR, .chroma_steps = 16, .math = &broken},
                                &out) == NT_RESULT_INVALID_ARGUMENT);
}

static void tracks(void)
{
    CHECK(track(nt_paint_track_constant(.3), 123456, 7) == .3);
    const NtPaintTrack ramp = {.initial = 0, .rate = 1, .minimum = 0, .maximum = 1, .period_us = 1000000};
    CHECK(track(ramp, 250000, 0) == .25 && track(ramp, 3000000, 0) == 1);                 /* clamp */
    NtPaintTrack loop = ramp;
    loop.boundary = NT_PAINT_LOOP;
    CHECK(fabs(track(loop, 1250000, 0) - .25) < 1e-12);
    NtPaintTrack bounce = ramp;
    bounce.boundary = NT_PAINT_BOUNCE;
    CHECK(fabs(track(bounce, 1250000, 0) - .75) < 1e-12);
    NtPaintTrack hue = {.initial = 190, .rate = 36, .minimum = 0, .maximum = 360, .boundary = NT_PAINT_LOOP,
                        .step = 10};
    CHECK(fabs(track(hue, 1000000, 2) - 246) < 1e-9);                                   /* step * index */
    NtPaintTrack random = {.rate = 4, .maximum = 1, .boundary = NT_PAINT_RANDOM, .seed = 9};
    const double a = track(random, 100000, 0), b = track(random, 200000, 0), c = track(random, 300000, 0);
    CHECK(a == b && a != c && a >= 0 && a < 1);                                         /* held per unit */
    random.boundary = NT_PAINT_SMOOTH_RANDOM;
    CHECK(track(random, 0, 0) == a && track(random, 250000, 0) == c);
    NtPaintTrack eased = ramp;
    eased.easing = NT_EASE_IN;
    CHECK(track(eased, 500000, 0) == .25);
    NtPaintTrack bad = ramp;
    bad.boundary = (NtPaintBoundary)9;
    double v = 42;
    CHECK(nt_paint_track_sample(&bad, 0, 0, &v) == NT_RESULT_INVALID_ARGUMENT && v == 42);
    bad = ramp;
    bad.rate = NAN;
    CHECK(nt_paint_track_sample(&bad, 0, 0, &v) == NT_RESULT_INVALID_ARGUMENT && v == 42);
    CHECK(nt_paint_track_sample(&ramp, 0, INFINITY, &v) == NT_RESULT_INVALID_ARGUMENT);
}

static NtRgba sample(const NtPaint *paint, NtTimeUs us, double index)
{
    NtRgba out;
    CHECK(nt_paint_sample_index_rgba(paint, (NtPaintSample){.x = 0, .y = 0, .elapsed_us = us, .motion = NT_MOTION_FULL}, index,
                                     (NtRgbaConversion){.gamut = NT_GAMUT_REDUCE_CHROMA, .rounding = NT_QUANTIZE_ENCODED, .chroma_steps = 0, .math = NULL}, &out) ==
          NT_RESULT_OK);
    return out;
}

static NtResult checker_color(void *user, NtPaintSample s, double index, NtColor *out)
{
    (void)user;
    const bool on = ((int)floor(s.x) + (int)floor(s.y) + (int)index) & 1;
    *out = (NtColor){.space = NT_COLOR_SRGB, .channel = {on, on, on, 0}, .alpha = 1};
    return NT_RESULT_OK;
}

static NtResult failing(void *user, NtPaintSample s, double index, NtColor *out)
{
    (void)user; (void)s; (void)index;
    *out = (NtColor){.space = NT_COLOR_SRGB, .channel = {2, 0, 0, 0}, .alpha = 1};   /* out of domain */
    return NT_RESULT_OK;
}

static void channels(void)
{
    /* The original engine's stock material 2: OKLCH .76 / .08 / 190. */
    NtPaint paint = {.kind = NT_PAINT_CHANNELS, .opacity = 1};
    paint.content.channels.space = NT_COLOR_OKLCH;
    paint.content.channels.channel[0] = nt_paint_track_constant(.76);
    paint.content.channels.channel[1] = nt_paint_track_constant(.08);
    paint.content.channels.channel[2] = nt_paint_track_constant(190);
    CHECK(rgb(sample(&paint, 0, 0)) == 0x71c2bc);
    /* hue_step only applies per index. */
    paint.content.channels.hue_step = 90;
    CHECK(rgb(sample(&paint, 0, 1)) == 0x71c2bc);
    paint.content.channels.per_index = true;
    CHECK(rgb(sample(&paint, 0, 1)) != 0x71c2bc);

    /* Two stops on a loop: the position's fraction runs once around. */
    const NtColor stops[] = {{.space = NT_COLOR_SRGB, .channel = {1, 0, 0, 0}, .alpha = 1}, {.space = NT_COLOR_SRGB, .channel = {0, 0, 1, 0}, .alpha = 1}};
    NtPaint ramp = {.kind = NT_PAINT_CHANNELS, .opacity = 1};
    ramp.content.channels.space = NT_COLOR_SRGB;
    ramp.content.channels.stops = stops;
    ramp.content.channels.stop_count = 2;
    ramp.content.channels.stop_position = (NtPaintTrack){.rate = 1, .maximum = 1, .boundary = NT_PAINT_LOOP};
    CHECK(rgb(sample(&ramp, 0, 0)) == 0xff0000 && rgb(sample(&ramp, 500000, 0)) == 0x0000ff);
    CHECK(rgb(sample(&ramp, 250000, 0)) == 0x800080);

    /* Indexed colors by the first channel, wrapped. */
    const NtRgba colors[] = {{1, 2, 3, 255}, {4, 5, 6, 255}, {7, 8, 9, 255}};
    NtPaint indexed = {.kind = NT_PAINT_CHANNELS, .opacity = 1};
    indexed.content.channels.space = NT_COLOR_SRGB;
    indexed.content.channels.palette = (NtPaletteView){.colors = colors, .count = 3};
    indexed.content.channels.channel[0] = (NtPaintTrack){.initial = 0, .rate = 1, .minimum = -100, .maximum = 100,
                                                         .period_us = 100000};
    CHECK(rgb(sample(&indexed, 0, 0)) == 0x010203 && rgb(sample(&indexed, 100000, 0)) == 0x040506 &&
          rgb(sample(&indexed, 400000, 0)) == 0x040506);
    indexed.content.channels.palette.colors = NULL;
    NtColor untouched = {0};
    CHECK(nt_paint_sample(&indexed, (NtPaintSample){.x = 0, .y = 0, .elapsed_us = 0, .motion = NT_MOTION_FULL}, &untouched) == NT_RESULT_INVALID_ARGUMENT);

    /* Reduced motion samples at time zero. */
    NtRgba still;
    CHECK(nt_paint_sample_rgba(&ramp, (NtPaintSample){.x = 0, .y = 0, .elapsed_us = 250000, .motion = NT_MOTION_REDUCED}, NT_GAMUT_CLIP, &still) ==
          NT_RESULT_OK && rgb(still) == 0xff0000);

    NtPaint caller = {.kind = NT_PAINT_SAMPLER, .opacity = 1, .content.sampler = {.sample = checker_color, .user = NULL}};
    NtRgba cell;
    CHECK(nt_paint_sample_index_rgba(&caller, (NtPaintSample){.x = 1, .y = 0, .elapsed_us = 0, .motion = NT_MOTION_FULL}, 0, (NtRgbaConversion){0}, &cell) ==
          NT_RESULT_OK && rgb(cell) == 0xffffff);
    CHECK(nt_paint_sample_index_rgba(&caller, (NtPaintSample){.x = 1, .y = 0, .elapsed_us = 0, .motion = NT_MOTION_FULL}, 1, (NtRgbaConversion){0}, &cell) ==
          NT_RESULT_OK && rgb(cell) == 0);
    caller.content.sampler.sample = failing;
    CHECK(nt_paint_sample_rgba(&caller, (NtPaintSample){.x = 0, .y = 0, .elapsed_us = 0, .motion = NT_MOTION_FULL}, NT_GAMUT_CLIP, &cell) ==
          NT_RESULT_CALLBACK_FAILED);
}

/* A material hook on a stock rule recolors each glyph from the paint at
 * its absolute cell; a failing paint fails the frame. */
static void hook(void)
{
    NtTree *tree;
    CHECK(nt_tree_create(NULL, &tree) == NT_RESULT_OK);
    NtNodeId root, rule;
    const NtBoxLayout layout = {.kind = NT_BOX_LAYOUT_STACK, .padding = {.left = 3, .top = 2, .right = 0, .bottom = 0}, .gap = 0, .horizontal = NT_BOX_START, .vertical = NT_BOX_START,
                                .fallback = {.columns = {.min = 6, .max = 6, .bounded = true}, .rows = {.min = 1, .max = 1, .bounded = true}, .grow_columns = false, .grow_rows = false}, .items = NULL, .item_count = 0};
    CHECK(nt_box_layout_mount(tree, (NtNodeId){0}, (NtMountOptions){.enabled = true, .focusable = false, .hit_testable = false}, &layout, &root) == NT_RESULT_OK);
    const NtRuleOptions options = {.color = {.foreground = {255, 255, 255, 255}, .background = {0, 0, 0, 255}}};
    CHECK(nt_rule_mount(tree, root, (NtMountOptions){.enabled = true, .focusable = false, .hit_testable = false}, options, &rule) == NT_RESULT_OK);
    NtPaint caller = {.kind = NT_PAINT_SAMPLER, .opacity = 1, .content.sampler = {.sample = checker_color, .user = NULL}};
    NtMaterialHook material = {.ink = &caller, .origin = {3, 2}};
    const NtPaintHook paint_hook = nt_material_hook(&material);
    CHECK(paint_hook.glyph && !paint_hook.before && paint_hook.repaint_us == 20000);
    CHECK(nt_tree_set_paint_hook(tree, rule, &paint_hook) == NT_RESULT_OK);
    CHECK(nt_tree_tick(tree, 0, NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree, (NtCellSize){12, 4}) == NT_RESULT_OK);
    for (int x = 3; x < 9; ++x) {
        NtCellView cell;
        CHECK(nt_frame_cell(nt_tree_frame(tree), (NtCellPoint){x, 2}, &cell) == NT_RESULT_OK);
        CHECK(cell.glyph.count && rgb(cell.style.foreground) == ((x + 2) & 1 ? 0xffffffu : 0));
    }
    caller.content.sampler.sample = failing;
    CHECK(nt_tree_invalidate(tree, rule, NT_INVALIDATE_PAINT) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree, (NtCellSize){12, 4}) == NT_RESULT_CALLBACK_FAILED);
    nt_tree_destroy(tree);
}

/* A material paints the text of stock components on a running tree: the
 * hook samples each glyph as the tree draws it and repaints on its
 * cadence, so the ink moves without remounting anything. */
static NtRgba ink_at(const NtTree *tree, int x, int y)
{
    NtCellView cell;
    CHECK(nt_frame_cell(nt_tree_frame(tree), (NtCellPoint){x, y}, &cell) == NT_RESULT_OK && cell.glyph.count);
    return cell.style.foreground;
}

static void running(void)
{
    NtPaint paint = {.kind = NT_PAINT_CHANNELS, .opacity = 1};
    paint.content.channels.space = NT_COLOR_OKLCH;
    paint.content.channels.channel[0] = nt_paint_track_constant(.75);
    paint.content.channels.channel[1] = nt_paint_track_constant(.1);
    paint.content.channels.channel[2] = (NtPaintTrack){.rate = 360, .maximum = 360, .boundary = NT_PAINT_LOOP};
    NtTree *tree;
    CHECK(nt_tree_create(NULL, &tree) == NT_RESULT_OK);
    NtNodeId root, label, button, panel, view, inner;
    const NtBoxLayout column = {.kind = NT_BOX_LAYOUT_COLUMN};
    CHECK(nt_box_layout_mount(tree, (NtNodeId){0}, (NtMountOptions){.enabled = true, .focusable = false, .hit_testable = false}, &column, &root) == NT_RESULT_OK);
    const NtLabelOptions text = {.text = {"Text", 4}, .style = {.width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO}, .wrap = NT_WRAP_NONE, .align = NT_TEXT_ALIGN_START,
                                               .direction = NT_DIRECTION_AUTO, .tab_stop = 4, .ellipsis = false, .color = {.foreground = {9, 9, 9, 255}, .background = {0, 0, 0, 255}}}};
    CHECK(nt_label_mount(tree, root, (NtMountOptions){.enabled = true, .focusable = false, .hit_testable = false}, &text, &label) == NT_RESULT_OK);
    const NtControlStyle style = nt_control_style_default();
    CHECK(nt_button_mount(tree, root, (NtMountOptions){.enabled = true, .focusable = true, .hit_testable = true}, (NtByteView){"Go", 2}, &style, &button) ==
          NT_RESULT_OK);
    NtPanelOptions framed = {.framed = true};
    framed.title = text;
    CHECK(nt_panel_mount(tree, root, (NtMountOptions){.enabled = true, .focusable = false, .hit_testable = false}, &framed, &panel) == NT_RESULT_OK);
    NtEditor *editor;
    CHECK(nt_editor_create(NULL, (NtByteView){"edit", 4}, NULL, &editor) == NT_RESULT_OK);
    const NtEditorViewOptions editing = {.editor = editor};
    CHECK(nt_editor_view_mount(tree, panel, (NtMountOptions){.enabled = true, .focusable = true, .hit_testable = true}, &editing, &view) == NT_RESULT_OK);
    (void)inner;
    NtMaterialHook material = {.ink = &paint, .repaint_us = 50000};
    const NtPaintHook hook = nt_material_hook(&material);
    const NtNodeId nodes[] = {label, button, panel, view};
    for (int i = 0; i < 4; ++i) CHECK(nt_tree_set_paint_hook(tree, nodes[i], &hook) == NT_RESULT_OK);
    NtRgba expected[2];
    for (int step = 0; step < 2; ++step) {
        const NtTimeUs now = step ? 250000 : 0;
        CHECK(nt_tree_tick(tree, now, NT_MOTION_FULL) == NT_RESULT_OK);
        CHECK(nt_tree_publish(tree, (NtCellSize){12, 8}) == NT_RESULT_OK);
        CHECK(nt_material_sample(&material, &paint, (NtCellPoint){0, 0}, now, NT_MOTION_FULL, &expected[step]) ==
              NT_RESULT_OK);
        NtNodeGeometry g;
        for (int i = 0; i < 4; ++i) {
            CHECK(nt_tree_geometry(tree, nodes[i], &g) == NT_RESULT_OK);
            /* The first glyph of each node: the label, the button's text,
             * the panel frame or title, the editor's text. */
            bool found = false;
            for (int32_t y = g.bounds.origin.y; y < g.bounds.origin.y + (int32_t)g.bounds.size.rows && !found; ++y)
                for (int32_t x = g.bounds.origin.x; x < g.bounds.origin.x + (int32_t)g.bounds.size.columns && !found; ++x) {
                    NtCellView cell;
                    CHECK(nt_frame_cell(nt_tree_frame(tree), (NtCellPoint){x, y}, &cell) == NT_RESULT_OK);
                    if (!cell.glyph.count || cell.glyph.data[0] == ' ') continue;
                    found = true;
                    CHECK(rgb(ink_at(tree, x, y)) == rgb(expected[step]));
                }
            CHECK(found);
        }
    }
    CHECK(rgb(expected[0]) != rgb(expected[1]));
    nt_tree_destroy(tree);
    nt_editor_destroy(editor);
}

/* A mix rule writes a node's translucent fill and its text by the encoded
 * rule: the fill mixes at its exact coverage and tints a half block
 * beneath; text folds the half block's ink into its background. */
static void mixing(void)
{
    NtTree *tree;
    CHECK(nt_tree_create(NULL, &tree) == NT_RESULT_OK);
    NtNodeId root, art, panel, label;
    const NtBoxLayout stack = {.kind = NT_BOX_LAYOUT_STACK};
    CHECK(nt_box_layout_mount(tree, (NtNodeId){0}, (NtMountOptions){.enabled = true, .focusable = false, .hit_testable = false}, &stack, &root) == NT_RESULT_OK);
    const NtArtCell cells[3] = {{.scalar = 0x2580, .foreground = {200, 100, 50, 255}, .background = {10, 20, 30, 255}},
                                {.scalar = 0x2580, .foreground = {200, 100, 50, 255}, .background = {10, 20, 30, 255}},
                                {.scalar = 'q', .foreground = {90, 90, 90, 255}, .background = {40, 40, 40, 255}}};
    const NtCellArtOptions under = {.art = {.cells = cells, .size = {3, 1}}, .opacity = 1, .mix = {.rounding = NT_MIX_ROUND_NEAREST, .flatten = NT_FLATTEN_COVERAGE}};
    CHECK(nt_cell_art_mount(tree, root, (NtMountOptions){.enabled = true, .focusable = false, .hit_testable = false}, &under, &art) == NT_RESULT_OK);
    const NtPanelOptions fill = {.fill = {100, 150, 200, 255}};
    const NtBoxLayout sized = {.kind = NT_BOX_LAYOUT_STACK, .padding = {.left = 0, .top = 0, .right = 0, .bottom = 0}, .gap = 0, .horizontal = NT_BOX_START, .vertical = NT_BOX_START,
                               .fallback = {.columns = {.min = 3, .max = 3, .bounded = true}, .rows = {.min = 1, .max = 1, .bounded = true}, .grow_columns = false, .grow_rows = false}, .items = NULL, .item_count = 0};
    NtNodeId box;
    CHECK(nt_box_layout_mount(tree, root, (NtMountOptions){.enabled = true, .focusable = false, .hit_testable = false}, &sized, &box) == NT_RESULT_OK);
    CHECK(nt_panel_mount(tree, box, (NtMountOptions){.enabled = true, .focusable = false, .hit_testable = false}, &fill, &panel) == NT_RESULT_OK);
    const NtLabelOptions text = {.text = {"T", 1}, .style = {.width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO}, .wrap = NT_WRAP_NONE, .align = NT_TEXT_ALIGN_START,
                                            .direction = NT_DIRECTION_AUTO, .tab_stop = 4, .ellipsis = false, .color = {.foreground = {250, 250, 250, 255}, .background = {0, 0, 0, 0}}}};
    CHECK(nt_label_mount(tree, panel, (NtMountOptions){.enabled = true, .focusable = false, .hit_testable = false}, &text, &label) == NT_RESULT_OK);
    const NtMaterialMix fill_rule = {.fill_alpha = .3, .fill = {.ink = NT_MIX_INK_TINTED}}, text_rule = {0};
    NtMaterialHook fill_hook = {.mix = &fill_rule}, text_hook = {.mix = &text_rule};
    const NtPaintHook a = nt_material_hook(&fill_hook), b = nt_material_hook(&text_hook);
    CHECK(nt_tree_set_paint_hook(tree, panel, &a) == NT_RESULT_OK && nt_tree_set_paint_hook(tree, label, &b) == NT_RESULT_OK);
    CHECK(nt_tree_tick(tree, 0, NT_MOTION_FULL) == NT_RESULT_OK && nt_tree_publish(tree, (NtCellSize){3, 1}) == NT_RESULT_OK);
    const NtRgba tint = {100, 150, 200, 255};
    const NtRgba bg = nt_rgba_mix((NtRgba){10, 20, 30, 255}, tint, .3, NULL), ink = nt_rgba_mix((NtRgba){200, 100, 50, 255}, tint, .3, NULL);
    NtCellView cell;
    CHECK(nt_frame_cell(nt_tree_frame(tree), (NtCellPoint){1, 0}, &cell) == NT_RESULT_OK);   /* tinted half block */
    CHECK(rgb(cell.style.background) == rgb(bg) && rgb(cell.style.foreground) == rgb(ink));
    CHECK(nt_frame_cell(nt_tree_frame(tree), (NtCellPoint){2, 0}, &cell) == NT_RESULT_OK);   /* 'q' keeps its ink */
    CHECK(rgb(cell.style.foreground) == 0x5a5a5a && rgb(cell.style.background) == rgb(nt_rgba_mix((NtRgba){40, 40, 40, 255}, tint, .3, NULL)));
    CHECK(nt_frame_cell(nt_tree_frame(tree), (NtCellPoint){0, 0}, &cell) == NT_RESULT_OK);   /* text folds the half */
    CHECK(cell.glyph.count == 1 && cell.glyph.data[0] == 'T' && rgb(cell.style.foreground) == 0xfafafa);
    CHECK(rgb(cell.style.background) == rgb(nt_rgba_mix(bg, ink, .5, NULL)));
    NtMaterialMix broken = {.fill = {.ink = (NtMixInk)9}};
    fill_hook.mix = &broken;
    CHECK(nt_tree_invalidate(tree, panel, NT_INVALIDATE_PAINT) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree, (NtCellSize){3, 1}) == NT_RESULT_INVALID_ARGUMENT);
    nt_tree_destroy(tree);
}

static int dump_tracks(void)
{
    double initial, rate, minimum, maximum, step, index;
    unsigned long long period, time;
    int boundary, easing, trig;
    unsigned seed;
    while (scanf("%lf %lf %lf %lf %lf %llu %d %d %u %llu %lf %d", &initial, &rate, &minimum, &maximum, &step,
                 &period, &boundary, &easing, &seed, &time, &index, &trig) == 12) {
        static const NtMath table = {.source = NT_MATH_TABLE};
        const NtPaintTrack t = {.initial = initial, .step = step, .rate = rate, .minimum = minimum, .maximum = maximum, .period_us = period, .boundary = (NtPaintBoundary)boundary,
                                .easing = (NtEasing)easing, .seed = seed, .math = trig ? &table : NULL};
        double v;
        if (nt_paint_track_sample(&t, time, index, &v) != NT_RESULT_OK) { puts("error"); continue; }
        uint64_t bits;
        memcpy(&bits, &v, sizeof bits);
        printf("%016llx\n", (unsigned long long)bits);
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--track")) return dump_tracks();
    tracks();
    trig();
    channels();
    hook();
    running();
    mixing();
    return 0;
}
