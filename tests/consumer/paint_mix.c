#include <nocturne/paint_mix.h>
#include <nocturne/paint_view.h>
#include <nocturne/widgets.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"paint_mix consumer line %d: %s\n",__LINE__,#condition); \
    exit(EXIT_FAILURE); \
} } while (0)
#define TEXT(s) ((NtByteView){(s),sizeof(s)-1})

static const NtMountOptions display = {.enabled=true,.focusable=false,.hit_testable=false};
static const NtRgba base = {0x11,0x10,0x18,255}, tint = {0x0b,0x12,0x1b,255};

static uint8_t expect(uint8_t a, uint8_t b, double t) { return (uint8_t)floor(a + (b - a) * t + .5); }

static NtResult leaf_measure(const void *state, NtMeasureContext *context, NtConstraints constraints,
                             NtCellSize *out)
{
    (void)state; (void)context;
    *out = (NtCellSize){constraints.columns.max,constraints.rows.max};
    return NT_RESULT_OK;
}
static NtResult leaf_layout(const void *state, NtLayoutContext *context, NtCellSize assigned)
{
    (void)state; (void)context; (void)assigned;
    return NT_RESULT_OK;
}

/* Lower layer: text, a braille cell, a half block and a full block. */
static NtResult under(const void *state, NtPaintContext *paint, NtCellSize size)
{
    (void)state; (void)size;
    const NtCellStyle ink = {.foreground={200,180,160,255},.background=base};
    NtResult r = nt_paint_glyph(paint,(NtCellPoint){0,0},TEXT("A"),1,ink);
    if (r == NT_RESULT_OK) r = nt_paint_glyph(paint,(NtCellPoint){1,0},TEXT("\xe2\xa3\xbf"),1,ink); /* 8 dots */
    if (r == NT_RESULT_OK) r = nt_paint_glyph(paint,(NtCellPoint){2,0},TEXT("\xe2\xa0\x83"),1,ink); /* 2 dots */
    if (r == NT_RESULT_OK) r = nt_paint_glyph(paint,(NtCellPoint){3,0},TEXT("\xe2\x96\x80"),1,ink);
    if (r == NT_RESULT_OK) r = nt_paint_glyph(paint,(NtCellPoint){4,0},TEXT("\xe2\x96\x88"),1,ink);
    if (r == NT_RESULT_OK) r = nt_paint_glyph(paint,(NtCellPoint){5,0},TEXT("B"),1,ink);
    return r;
}

static int mode;
static NtResult over(const void *state, NtPaintContext *paint, NtCellSize size)
{
    (void)state;
    if (mode == 0) return nt_paint_mix_fill(paint,(NtCellRect){{0,0},{size.columns,1}},tint,.22,
                                            &(NtMixOptions){.ink=NT_MIX_INK_TINTED});
    if (mode == 1) return nt_paint_mix_fill(paint,(NtCellRect){{0,0},{size.columns,1}},tint,.32,
                                            &(NtMixOptions){.ink=NT_MIX_INK_ALL,.erase=NT_MIX_ERASE_TEXT});
    NtResult r = NT_RESULT_OK;
    for (int32_t x = 0; x < 6 && r == NT_RESULT_OK; ++x)
        r = nt_paint_mix_glyph(paint,(NtCellPoint){x,0},TEXT("x"),(NtRgba){0xe4,0xda,0xcc,255},.5,NULL);
    return r;
}

static NtCellView cell(NtTree *tree, int32_t x)
{
    NtCellView view;
    CHECK(nt_frame_cell(nt_tree_frame(tree),(NtCellPoint){x,0},&view) == NT_RESULT_OK);
    return view;
}

static bool same(NtRgba a, uint8_t r, uint8_t g, uint8_t b) { return a.red == r && a.green == g && a.blue == b; }

static void run(int which)
{
    mode = which;
    NtTree *tree;
    NtNodeId root, a, b;
    const NtPanelOptions fill = {.fill = base};
    const NtComponentOps lower = {.measure=leaf_measure,.layout=leaf_layout,.update=NULL,.paint=under,.event=NULL,.dispose=NULL};
    const NtComponentOps upper = {.measure=leaf_measure,.layout=leaf_layout,.update=NULL,.paint=over,.event=NULL,.dispose=NULL};
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    CHECK(nt_panel_mount(tree,(NtNodeId){0},display,&fill,&root) == NT_RESULT_OK);
    const NtBoxLayout stack = {.kind=NT_BOX_LAYOUT_STACK,.fallback={.columns={.min=0,.max=UINT32_MAX,.bounded=false},.rows={.min=0,.max=UINT32_MAX,.bounded=false},.grow_columns=true,.grow_rows=true}};
    NtNodeId layers;
    CHECK(nt_box_layout_mount(tree,root,display,&stack,&layers) == NT_RESULT_OK);
    CHECK(nt_tree_mount(tree,layers,&lower,NULL,display,&a) == NT_RESULT_OK);
    CHECK(nt_tree_mount(tree,layers,&upper,NULL,display,&b) == NT_RESULT_OK);
    CHECK(nt_tree_tick(tree,0,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,1}) == NT_RESULT_OK);
    const NtRgba ink = {200,180,160,255};
    if (which == 0) {
        const double t = .22;
        const NtRgba bg = {expect(base.red,tint.red,t),expect(base.green,tint.green,t),expect(base.blue,tint.blue,t),255};
        for (int32_t x = 0; x < 8; ++x) CHECK(same(cell(tree,x).style.background,bg.red,bg.green,bg.blue));
        CHECK(cell(tree,0).glyph.count == 1 && same(cell(tree,0).style.foreground,200,180,160));
        CHECK(same(cell(tree,1).style.foreground,expect(200,tint.red,t),expect(180,tint.green,t),expect(160,tint.blue,t)));
        CHECK(same(cell(tree,3).style.foreground,expect(200,tint.red,t),expect(180,tint.green,t),expect(160,tint.blue,t)));
        CHECK(same(cell(tree,4).style.foreground,200,180,160));   /* A full block is not a shade. */
        CHECK(same(nt_rgba_mix(base,tint,t, NULL),bg.red,bg.green,bg.blue));
    } else if (which == 1) {
        CHECK(cell(tree,0).glyph.count == 0 && cell(tree,5).glyph.count == 0);  /* Text erased. */
        CHECK(cell(tree,1).glyph.count == 3 && cell(tree,3).glyph.count == 3);   /* Decorations kept. */
        CHECK(cell(tree,4).glyph.count == 0);                                    /* A block is text. */
        CHECK(same(cell(tree,1).style.foreground,expect(200,tint.red,.32),expect(180,tint.green,.32),
                   expect(160,tint.blue,.32)));
    } else {
        /* Writing folds the replaced glyph's coverage into the background. */
        const double cover[6] = {0,1,.25,.5,1,0};
        for (int32_t x = 0; x < 6; ++x) {
            const NtRgba bg = {expect(base.red,ink.red,cover[x]),expect(base.green,ink.green,cover[x]),
                               expect(base.blue,ink.blue,cover[x]),255};
            const NtCellView v = cell(tree,x);
            CHECK(v.glyph.count == 1 && v.glyph.data[0] == 'x');
            CHECK(same(v.style.background,bg.red,bg.green,bg.blue));
            CHECK(same(v.style.foreground,expect(bg.red,0xe4,.5),expect(bg.green,0xda,.5),expect(bg.blue,0xcc,.5)));
        }
    }
    nt_tree_destroy(tree);
}

static double decode(double c) { return c <= .04045 ? c / 12.92 : pow((c + .055) / 1.055, 2.4); }

/* Linear-nearest quantization: every byte round-trips, and a value picks
 * the byte nearest in linear light even where encoded rounding differs. */
static void linear_nearest(void)
{
    for (unsigned b = 0; b < 256; ++b) {
        NtRgba out;
        CHECK(nt_color_to_rgba_quantized(nt_color_from_rgba((NtRgba){(uint8_t)b,0,0,255}),NT_GAMUT_CLIP,NT_QUANTIZE_LINEAR,&out) == NT_RESULT_OK);
        CHECK(out.red == b);
    }
    unsigned differ = 0;
    for (unsigned i = 0; i <= 20000; ++i) {
        const double v = i / 20000.0, linear = decode(v);
        unsigned best = 0;
        for (unsigned b = 1; b < 256; ++b)
            if (fabs(decode(b / 255.0) - linear) < fabs(decode(best / 255.0) - linear)) best = b;
        NtRgba out;
        CHECK(nt_color_to_rgba_quantized((NtColor){.space=NT_COLOR_SRGB,.channel={v,v,v,0},.alpha=1},NT_GAMUT_CLIP,NT_QUANTIZE_LINEAR,&out) == NT_RESULT_OK);
        CHECK(out.red == best);
        differ += (unsigned)floor(v * 255 + .5) != best;
    }
    CHECK(differ > 0);
}

static NtResult ink_by_index(void *user, NtCellPoint cell, size_t index, NtTimeUs now, NtTint *ink)
{
    (void)user; (void)cell; (void)now;
    ink->color = (NtRgba){(uint8_t)index,(uint8_t)(index * 2),9,255};
    return NT_RESULT_OK;
}

static NtResult checker(void *user, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    int *seen = user;
    if (sample->below.glyph.count == 1 && sample->below.glyph.data[0] == 'A') ++*seen;
    *keep = (sample->position.x + sample->position.y) % 2 == 0;
    *out = (NtShadeCell){.glyph = TEXT("#"), .columns = 1, .style = {.foreground = {1,2,3,255},
                         .background = {(uint8_t)sample->position.x,(uint8_t)sample->position.y,(uint8_t)(sample->now / 1000),255}}};
    return NT_RESULT_OK;
}

/* Truncated permille, a scrimmed cell, a shade and the two mixed layers. */
static void layers(void)
{
    const NtRgba a = {200,10,0,255}, b = {0,100,255,255};
    const NtRgba t = nt_rgba_mix(a,b,.3335,&(NtMixRules){.rounding = NT_MIX_TRUNCATE_PERMILLE});
    CHECK(t.red == 200 - 200 * 334 / 1000 && t.green == 10 + 90 * 334 / 1000 && t.blue == 255 * 334 / 1000);
    const NtRgba n = nt_rgba_mix(a,b,.3335, NULL);
    CHECK(n.red != t.red || n.green != t.green || n.blue != t.blue);

    NtTree *tree;
    NtNodeId root, stack, field, text, frame, slot;
    const NtPanelOptions fill = {.fill = base};
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    CHECK(nt_panel_mount(tree,(NtNodeId){0},display,&fill,&root) == NT_RESULT_OK);
    const NtBoxLayout all = {.kind=NT_BOX_LAYOUT_STACK,.fallback={.columns={.min=0,.max=UINT32_MAX,.bounded=false},.rows={.min=0,.max=UINT32_MAX,.bounded=false},.grow_columns=true,.grow_rows=true}};
    CHECK(nt_box_layout_mount(tree,root,display,&all,&stack) == NT_RESULT_OK);
    const NtComponentOps lower = {.measure=leaf_measure,.layout=leaf_layout,.update=NULL,.paint=under,.event=NULL,.dispose=NULL};
    CHECK(nt_tree_mount(tree,stack,&lower,NULL,display,&slot) == NT_RESULT_OK);
    int seen = 0;
    const NtShadeViewOptions cells = {.shade=checker,.context=&seen};
    CHECK(nt_shade_view_mount(tree,stack,display,&cells,&field) == NT_RESULT_OK);
    const NtMixTextOptions run = {.text = TEXT("ab\ncd"), .ink = {.color={0},.alpha=1}, .scrim = {.color=tint,.alpha=.5}, .ink_at = ink_by_index,
                                  .mix = {.rules = {.rounding = NT_MIX_TRUNCATE_PERMILLE}}};
    CHECK(nt_mix_text_mount(tree,stack,display,&run,&text) == NT_RESULT_OK);
    const NtMixFrameOptions box = {.glyphs = nt_border_glyphs(NT_BORDER_ROUNDED), .ink = {.color={0},.alpha=1}, .ink_at = ink_by_index};
    const NtBoxLayout corner = {.kind=NT_BOX_LAYOUT_STACK,.padding={.left=4,.top=0,.right=0,.bottom=0},.gap=0,.horizontal=NT_BOX_START,.vertical=NT_BOX_START,
                                .fallback={.columns={.min=4,.max=4,.bounded=true},.rows={.min=3,.max=3,.bounded=true},.grow_columns=false,.grow_rows=false},.items=NULL,.item_count=0};
    NtNodeId place;
    CHECK(nt_box_layout_mount(tree,stack,display,&corner,&place) == NT_RESULT_OK);
    CHECK(nt_mix_frame_mount(tree,place,display,&box,&frame) == NT_RESULT_OK);
    CHECK(nt_tree_tick(tree,7000,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,3}) == NT_RESULT_OK);
    CHECK(seen == 1);                                  /* The field saw the 'A' beneath. */
    /* (0,0) field wrote '#'; the run then wrote 'a' over a half-way scrim. */
    NtCellView v = cell(tree,0);
    CHECK(v.glyph.count && v.glyph.data[0] == 'a' && v.style.foreground.red == 0 && v.style.foreground.green == 0);
    CHECK(v.style.background.red == 0 + (tint.red - 0) * 500 / 1000);
    NtCellView w;
    CHECK(nt_frame_cell(nt_tree_frame(tree),(NtCellPoint){1,1},&w) == NT_RESULT_OK);
    CHECK(w.glyph.count && w.glyph.data[0] == 'd' && w.style.foreground.red == 4);   /* "ab\ncd": d is cluster 4. */
    CHECK(nt_frame_cell(nt_tree_frame(tree),(NtCellPoint){2,2},&w) == NT_RESULT_OK);
    CHECK(w.glyph.count && w.glyph.data[0] == '#' && w.style.background.blue == 7);  /* Kept field cell at 7 ms. */
    CHECK(nt_frame_cell(nt_tree_frame(tree),(NtCellPoint){2,1},&w) == NT_RESULT_OK && w.glyph.count == 0);
    /* Frame indices: top x, bottom w+h+x, left y, right w+y. */
    CHECK(nt_frame_cell(nt_tree_frame(tree),(NtCellPoint){6,0},&w) == NT_RESULT_OK && w.style.foreground.red == 2);
    CHECK(nt_frame_cell(nt_tree_frame(tree),(NtCellPoint){5,2},&w) == NT_RESULT_OK && w.style.foreground.red == 8);
    CHECK(nt_frame_cell(nt_tree_frame(tree),(NtCellPoint){4,1},&w) == NT_RESULT_OK && w.style.foreground.red == 1);
    CHECK(nt_frame_cell(nt_tree_frame(tree),(NtCellPoint){7,1},&w) == NT_RESULT_OK && w.style.foreground.red == 5);
    const NtShadeViewOptions none = {0};
    CHECK(nt_shade_view_set(tree,field,&none) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_mix_text_set(tree,field,&run) == NT_RESULT_INVALID_ARGUMENT);
    nt_tree_destroy(tree);
}

int main(void)
{
    layers();
    linear_nearest();
    CHECK(nt_glyph_ink(TEXT("\xe2\xa3\xbf")).coverage == 1 && nt_glyph_ink(TEXT("\xe2\xa0\x83")).coverage == .25);
    CHECK(nt_glyph_ink((NtByteView){0}).decorative && !nt_glyph_ink(TEXT("A")).decorative);
    const NtRgba half = nt_rgba_mix((NtRgba){0,0,0,255},(NtRgba){255,1,3,255},.5, NULL);
    CHECK(half.red == 128 && half.green == 1 && half.blue == 2);
    /* 56 + (11 - 56) * 0.9 rounds to 15.5 exactly and so to 16; fused into
     * one multiply-add it is 15.4999999999999982 and would give 15. */
    CHECK(nt_rgba_mix((NtRgba){56,0,0,255},(NtRgba){11,0,0,255},.9, NULL).red == 16);
    run(0);
    run(1);
    run(2);
    puts("paint_mix consumer: ok");
    return 0;
}
