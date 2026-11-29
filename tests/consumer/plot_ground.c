/* Charts drawn over what is beneath them: the block cell rule, glyph
 * flattening, the beneath ground and ink alpha, per-datum ink, horizontal
 * bars and the digits wipe. */
#include <nocturne/plot.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(e) do { if (!(e)) { fprintf(stderr,"plot_ground line %d: %s\n",__LINE__,#e); exit(EXIT_FAILURE); } } while (0)
#define OK(e) CHECK((e) == NT_RESULT_OK)

static const NtRgba red = {255,0,0,255}, green = {0,255,0,255}, blue = {0,0,255,255};
static const NtRgba white = {255,255,255,255}, black = {0,0,0,255};
static const NtMountOptions enabled = {.enabled=true};

static bool rgb(NtRgba c, int r, int g, int b) { return c.red == r && c.green == g && c.blue == b; }

static bool glyph(NtCellView view, const char *utf8)
{
    return view.glyph.count == strlen(utf8) && !memcmp(view.glyph.data,utf8,view.glyph.count);
}

static void block_rule(void)
{
    NtCellSamples samples = {0};
    for (unsigned i = 0; i < 8; ++i) samples.pixels[i].color = samples.background[i] = blue;
    samples.pixels[0] = (NtCanvasPixel){.color=red,.covered=true};
    samples.pixels[3] = (NtCanvasPixel){.color=green,.covered=true};
    NtSampledCell cell;
    const NtSampleOptions options = {.mode=NT_SAMPLE_CELL,.average=NT_AVERAGE_SRGB};
    OK(nt_cell_sample_rule(&samples,options,NT_CELL_RULE_MEAN,&cell));
    CHECK(!strcmp(cell.glyph," ") && rgb(cell.style.background,32,32,191));
    OK(nt_cell_sample_with(&samples,options,&cell));
    CHECK(!strcmp(cell.glyph," "));
    OK(nt_cell_sample_rule(&samples,options,NT_CELL_RULE_BLOCK,&cell));
    CHECK(!strcmp(cell.glyph,"\xe2\x96\x88") && rgb(cell.style.foreground,128,128,0) &&
          rgb(cell.style.background,0,0,255));
    /* The rule is for cell sampling of covered tiles only. */
    OK(nt_cell_sample_rule(&samples,(NtSampleOptions){.mode=NT_SAMPLE_BRAILLE,.average=NT_AVERAGE_SRGB},NT_CELL_RULE_BLOCK,&cell));
    CHECK(!strcmp(cell.glyph,"\xe2\xa0\x91"));
    samples.pixels[0].covered = samples.pixels[3].covered = false;
    OK(nt_cell_sample_rule(&samples,options,NT_CELL_RULE_BLOCK,&cell));
    CHECK(!strcmp(cell.glyph," "));
    CHECK(nt_cell_sample_rule(&samples,options,(NtCellRule)2,&cell) == NT_RESULT_INVALID_ARGUMENT);
}

static NtGlyphInk everything(void *user, NtByteView glyph)
{
    (void)user; (void)glyph;
    return (NtGlyphInk){.coverage=1,.tint=false,.decorative=false};
}

static void flatten(void)
{
    const NtCellStyle style = {.foreground=white,.background=black};
    CHECK(rgb(nt_glyph_flatten((NtByteView){"\xe2\xa1\x87",3},style,NULL),128,128,128));  /* four of eight dots */
    CHECK(rgb(nt_glyph_flatten((NtByteView){"\xe2\x96\x80",3},style,NULL),128,128,128));
    CHECK(rgb(nt_glyph_flatten((NtByteView){"\xe2\x96\x88",3},style,NULL),255,255,255));
    CHECK(rgb(nt_glyph_flatten((NtByteView){"A",1},style,NULL),0,0,0));
    CHECK(rgb(nt_glyph_flatten((NtByteView){0},style,NULL),0,0,0));
    const NtMixRules all = {.classify=everything};
    CHECK(rgb(nt_glyph_flatten((NtByteView){"A",1},style,&all),255,255,255));
    const NtMixRules permille = {.rounding=NT_MIX_TRUNCATE_PERMILLE};
    CHECK(rgb(nt_glyph_flatten((NtByteView){"\xe2\x96\x80",3},(NtCellStyle){.foreground={3,3,3,255},.background={0,0,0,255}},&permille),1,1,1));
}

/* A screen of upper half blocks, white over black, beneath one child. */
static NtResult measure_under(const void *value, NtMeasureContext *ctx, NtConstraints bounds, NtCellSize *out)
{
    (void)value;
    NtNodeId child;
    NtResult result = nt_measure_child_at(ctx,0,&child);
    if (result == NT_RESULT_OK) result = nt_measure_child(ctx,child,bounds,out);
    return result;
}

static NtResult layout_under(const void *value, NtLayoutContext *ctx, NtCellSize size)
{
    (void)value;
    NtNodeId child;
    const NtResult result = nt_layout_child_at(ctx,0,&child);
    return result != NT_RESULT_OK ? result : nt_layout_place(ctx,child,(NtCellRect){{0,0},size},0,NULL);
}

static NtResult paint_under(const void *value, NtPaintContext *paint, NtCellSize size)
{
    (void)value;
    for (uint32_t y = 0; y < size.rows; ++y)
        for (uint32_t x = 0; x < size.columns; ++x) {
            const NtResult result = nt_paint_glyph(paint,(NtCellPoint){(int32_t)x,(int32_t)y},
                                                   (NtByteView){"\xe2\x96\x80",3},1,(NtCellStyle){.foreground=white,.background=black});
            if (result != NT_RESULT_OK) return result;
        }
    return NT_RESULT_OK;
}

static NtCellView cell(const NtTree *tree, int32_t x, int32_t y)
{
    NtCellView view;
    OK(nt_frame_cell(nt_tree_frame(tree),(NtCellPoint){x,y},&view));
    return view;
}

static NtTree *under(NtNodeId *root)
{
    static const NtComponentOps ops = {.measure=measure_under,.layout=layout_under,.paint=paint_under};
    NtTree *tree;
    OK(nt_tree_create(NULL,&tree));
    OK(nt_tree_mount(tree,(NtNodeId){0},&ops,NULL,enabled,root));
    return tree;
}

/* Horizontal bars over the half-block screen; a zero second bar leaves
 * the lower row to the screen. */
static NtPlotOptions meter(const NtPlotDatum *data)
{
    return (NtPlotOptions){.kind=NT_PLOT_BARS,.data=data,.count=2,.domain={.x={.min=0,.max=1},.y={.min=0,.max=1}},.foreground=red,
                           .background=blue,.sampling=NT_SAMPLE_BRAILLE,.average=NT_AVERAGE_SRGB,
                           .bar_fill=1,.bar_snap=true,.bar_horizontal=true,
                           .ground={.kind=NT_PLOT_GROUND_BENEATH}};
}

static void beneath(void)
{
    NtNodeId root, chart;
    NtTree *tree = under(&root);
    const NtPlotDatum data[] = {{.point={0,.375},.color={0}},{.point={1,0},.color={0}}};
    NtPlotOptions spec = meter(data);
    OK(nt_plot_mount(tree,root,enabled,&spec,&chart));
    const NtCellSize size = {4,2};
    OK(nt_tree_publish(tree,size));
    /* Three of eight sample columns: one full cell and a left column, on the
     * top row only. Lit braille sits on the flattened half block. */
    CHECK(glyph(cell(tree,0,0),"\xe2\xa3\xbf") && rgb(cell(tree,0,0).style.foreground,255,0,0) &&
          rgb(cell(tree,0,0).style.background,128,128,128));
    CHECK(glyph(cell(tree,1,0),"\xe2\xa1\x87") && rgb(cell(tree,1,0).style.background,128,128,128));
    /* Unlit cells keep what is beneath: nothing is filled. */
    CHECK(glyph(cell(tree,2,0),"\xe2\x96\x80") && rgb(cell(tree,2,0).style.foreground,255,255,255) &&
          rgb(cell(tree,2,0).style.background,0,0,0));
    CHECK(glyph(cell(tree,0,1),"\xe2\x96\x80"));
    /* Half blocks average the ground into uncovered samples. */
    spec.sampling = NT_SAMPLE_HALF_BLOCK;
    OK(nt_plot_set(tree,chart,&spec));
    OK(nt_tree_publish(tree,size));
    CHECK(glyph(cell(tree,0,0),"\xe2\x96\x80") && rgb(cell(tree,0,0).style.foreground,255,0,0) &&
          rgb(cell(tree,0,0).style.background,255,0,0));
    CHECK(rgb(cell(tree,1,0).style.foreground,192,64,64) && rgb(cell(tree,1,0).style.background,192,64,64));
    /* Cell sampling with the block rule: a partly lit cell is a full block of its ink. */
    spec.sampling = NT_SAMPLE_CELL;
    spec.cell_rule = NT_CELL_RULE_BLOCK;
    OK(nt_plot_set(tree,chart,&spec));
    OK(nt_tree_publish(tree,size));
    CHECK(glyph(cell(tree,1,0),"\xe2\x96\x88") && rgb(cell(tree,1,0).style.foreground,255,0,0) &&
          rgb(cell(tree,1,0).style.background,128,128,128));
    /* Ink alpha mixes the ink over the ground. */
    spec.sampling = NT_SAMPLE_BRAILLE;
    spec.ground.ink_alpha = .5;
    OK(nt_plot_set(tree,chart,&spec));
    OK(nt_tree_publish(tree,size));
    CHECK(rgb(cell(tree,0,0).style.foreground,192,64,64));
    /* The stock ground fills the box and uses inks as given. */
    spec.ground = (NtPlotGround){0};
    OK(nt_plot_set(tree,chart,&spec));
    OK(nt_tree_publish(tree,size));
    CHECK(rgb(cell(tree,0,0).style.foreground,255,0,0) && rgb(cell(tree,0,0).style.background,0,0,255));
    CHECK(rgb(cell(tree,2,0).style.background,0,0,255));
    spec.ground.ink_alpha = 2;
    CHECK(nt_plot_set(tree,chart,&spec) == NT_RESULT_INVALID_ARGUMENT);
    spec.ground = (NtPlotGround){.kind=(NtPlotGroundKind)2};
    CHECK(nt_plot_set(tree,chart,&spec) == NT_RESULT_INVALID_ARGUMENT);
    spec.ground = (NtPlotGround){0};
    spec.cell_rule = (NtCellRule)5;
    CHECK(nt_plot_set(tree,chart,&spec) == NT_RESULT_INVALID_ARGUMENT);
    nt_tree_destroy(tree);
}

typedef struct Seen { double value[4]; double progress; size_t calls; } Seen;

static NtResult brighten(void *user, const NtPlotInkAt *at, NtRgba *color)
{
    Seen *seen = user;
    seen->value[at->index] = at->point.y;
    seen->progress = at->progress;
    ++seen->calls;
    color->green = (uint8_t)(at->point.y * 200);
    return NT_RESULT_OK;
}

static NtResult refuse(void *user, const NtPlotInkAt *at, NtRgba *color)
{
    (void)user; (void)at; (void)color;
    return NT_RESULT_CALLBACK_FAILED;
}

static void ink(void)
{
    NtTree *tree;
    NtNodeId chart;
    OK(nt_tree_create(NULL,&tree));
    const NtPlotDatum data[] = {{.point={0,1},.color={0}},{.point={1,.5},.color={0}}};
    Seen seen = {0};
    NtPlotOptions spec = {.kind=NT_PLOT_BARS,.data=data,.count=2,.domain={.x={.min=0,.max=1},.y={.min=0,.max=1}},.foreground=red,
                          .sampling=NT_SAMPLE_BRAILLE,.reveal={.start_us=0,.duration_us=1000,.easing=NT_LINEAR,.style=NT_PLOT_REVEAL_GROW},
                          .ink={.color=brighten,.user=&seen,.repaint_us=0}};
    OK(nt_plot_mount(tree,(NtNodeId){0},enabled,&spec,&chart));
    OK(nt_tree_tick(tree,500,NT_MOTION_FULL));
    OK(nt_tree_publish(tree,(NtCellSize){4,2}));
    /* Bars are asked for at their revealed height. */
    CHECK(seen.calls == 2 && seen.value[0] == .5 && seen.value[1] == .25 && seen.progress == .5);
    CHECK(cell(tree,0,1).style.foreground.green == 100);
    OK(nt_tree_tick(tree,1000,NT_MOTION_FULL));
    OK(nt_tree_publish(tree,(NtCellSize){4,2}));
    CHECK(seen.value[0] == 1 && cell(tree,0,0).style.foreground.green == 200);
    /* A cadence keeps the chart repainting after its reveal. */
    CHECK(!nt_tree_next_update(tree).scheduled);
    spec.ink.repaint_us = 40000;
    OK(nt_plot_set(tree,chart,&spec));
    OK(nt_tree_tick(tree,2000,NT_MOTION_FULL));
    CHECK(nt_tree_next_update(tree).scheduled && nt_tree_next_update(tree).at == 42000);
    spec.ink.color = refuse;
    OK(nt_plot_set(tree,chart,&spec));
    CHECK(nt_tree_publish(tree,(NtCellSize){4,2}) == NT_RESULT_CALLBACK_FAILED);
    nt_tree_destroy(tree);
}

static void horizontal(void)
{
    NtTree *tree;
    NtNodeId chart;
    OK(nt_tree_create(NULL,&tree));
    const NtPlotDatum data[] = {{.point={0,1},.color={0}},{.point={1,.5},.color={0}}};
    NtPlotOptions spec = {.kind=NT_PLOT_BARS,.data=data,.count=2,.domain={.x={.min=0,.max=1},.y={.min=0,.max=1}},.foreground=red,
                          .sampling=NT_SAMPLE_BRAILLE,.bar_fill=1,.bar_snap=true,.bar_horizontal=true,
                          .reveal={.start_us=0,.duration_us=1000,.easing=NT_LINEAR,.style=NT_PLOT_REVEAL_GROW}};
    OK(nt_plot_mount(tree,(NtNodeId){0},enabled,&spec,&chart));
    /* Two slots of four sample rows, growing from the left. */
    OK(nt_tree_tick(tree,500,NT_MOTION_FULL));
    OK(nt_tree_publish(tree,(NtCellSize){4,2}));
    CHECK(glyph(cell(tree,1,0),"\xe2\xa3\xbf") && !cell(tree,2,0).glyph.count && glyph(cell(tree,0,1),"\xe2\xa3\xbf") &&
          !cell(tree,1,1).glyph.count);
    /* Settled: the first bar spans the row, the second half of it. */
    OK(nt_tree_tick(tree,1000,NT_MOTION_FULL));
    OK(nt_tree_publish(tree,(NtCellSize){4,2}));
    CHECK(glyph(cell(tree,3,0),"\xe2\xa3\xbf") && glyph(cell(tree,1,1),"\xe2\xa3\xbf") && !cell(tree,2,1).glyph.count);
    /* A gap trims the slot's trailing sample rows. */
    spec.bar_gap = 2;
    OK(nt_plot_set(tree,chart,&spec));
    OK(nt_tree_tick(tree,1000,NT_MOTION_FULL));
    OK(nt_tree_publish(tree,(NtCellSize){4,2}));
    CHECK(glyph(cell(tree,0,0),"\xe2\xa0\x9b"));
    nt_tree_destroy(tree);
}

/* A paint whose red follows x and green follows y, in cells. */
static NtResult gradient(void *user, NtPaintSample at, double index, NtColor *out)
{
    (void)user;
    if (index != 3) return NT_RESULT_CALLBACK_FAILED;
    *out = nt_color_from_rgba((NtRgba){(uint8_t)(int)(at.x * 100),(uint8_t)(int)(at.y * 200),0,255});
    return NT_RESULT_OK;
}

static void sample_paint(void)
{
    NtTree *tree;
    NtNodeId chart;
    OK(nt_tree_create(NULL,&tree));
    const NtPaint paint = {.kind=NT_PAINT_SAMPLER,.content.sampler={.sample=gradient,.user=NULL},.opacity=1};
    const NtPlotDatum data[] = {{.point={0,.25},.color={0}}};
    NtPlotOptions spec = {.kind=NT_PLOT_BARS,.data=data,.count=1,.domain={.x={.min=0,.max=1},.y={.min=0,.max=1}},.foreground=red,
                          .sampling=NT_SAMPLE_BRAILLE,.average=NT_AVERAGE_SRGB,.bar_fill=1,.bar_snap=true,
                          .bar_horizontal=true,.sample_paint={.paint=&paint,.origin={0,0},.index=3,.conversion={0},.repaint_us=0}};
    OK(nt_plot_mount(tree,(NtNodeId){0},enabled,&spec,&chart));
    OK(nt_tree_publish(tree,(NtCellSize){2,1}));
    /* The left sample column: centers at x 0.25 and y 0.125, 0.375, 0.625, 0.875. */
    CHECK(glyph(cell(tree,0,0),"\xe2\xa1\x87") && rgb(cell(tree,0,0).style.foreground,25,100,0));
    /* The origin places the node in the paint's space. */
    spec.sample_paint.origin = (NtPoint){1,0};
    OK(nt_plot_set(tree,chart,&spec));
    OK(nt_tree_publish(tree,(NtCellSize){2,1}));
    CHECK(rgb(cell(tree,0,0).style.foreground,125,100,0));
    /* An animated paint repaints on its cadence. */
    spec.sample_paint.repaint_us = 30000;
    OK(nt_plot_set(tree,chart,&spec));
    OK(nt_tree_tick(tree,1000,NT_MOTION_FULL));
    CHECK(nt_tree_next_update(tree).scheduled && nt_tree_next_update(tree).at == 31000);
    spec.sample_paint.index = 1;
    OK(nt_plot_set(tree,chart,&spec));
    CHECK(nt_tree_publish(tree,(NtCellSize){2,1}) == NT_RESULT_CALLBACK_FAILED);
    nt_tree_destroy(tree);
    /* Digits take the same paint. */
    OK(nt_tree_create(NULL,&tree));
    NtNodeId node;
    const NtDigitsOptions digits = {.value=88,.foreground=red,.face=NT_DIGITS_SEGMENTS,.sampling=NT_SAMPLE_BRAILLE,
                                    .average=NT_AVERAGE_SRGB,.sample_paint={.paint=&paint,.origin={0,0},.index=3,.conversion={0},.repaint_us=0}};
    OK(nt_digits_mount(tree,(NtNodeId){0},enabled,&digits,&node));
    OK(nt_tree_publish(tree,(NtCellSize){8,4}));
    /* The top stroke of the left digit, cell (1, 0): samples at x 1.25 and 1.75, y 0.125 and 0.375. */
    CHECK(rgb(cell(tree,1,0).style.foreground,150,50,0));
    nt_tree_destroy(tree);
}

static void digits_wipe(void)
{
    NtNodeId root, node;
    NtTree *tree = under(&root);
    NtDigitsOptions spec = {.value=88,.foreground=red,.background=blue,.face=NT_DIGITS_SEGMENTS,
                            .sampling=NT_SAMPLE_BRAILLE,.reveal={.start_us=100,.duration_us=1000,.easing=NT_LINEAR,.style=NT_PLOT_REVEAL_WIPE},
                            .ground={.kind=NT_PLOT_GROUND_BENEATH}};
    OK(nt_digits_mount(tree,root,enabled,&spec,&node));
    const NtCellSize size = {8,4};
    OK(nt_tree_tick(tree,0,NT_MOTION_FULL));
    OK(nt_tree_publish(tree,size));
    /* Before the reveal nothing is drawn and nothing is filled. */
    for (int32_t x = 0; x < 8; ++x) CHECK(glyph(cell(tree,x,0),"\xe2\x96\x80"));
    CHECK(nt_tree_next_update(tree).scheduled && nt_tree_next_update(tree).at == 100);
    OK(nt_tree_tick(tree,600,NT_MOTION_FULL));
    OK(nt_tree_publish(tree,size));
    /* Half revealed: the first digit's top stroke is lit, the second's is not. */
    CHECK(cell(tree,1,0).glyph.count == 3 && !glyph(cell(tree,1,0),"\xe2\x96\x80") &&
          rgb(cell(tree,1,0).style.background,128,128,128));
    CHECK(glyph(cell(tree,5,0),"\xe2\x96\x80"));
    CHECK(nt_tree_next_update(tree).scheduled);
    OK(nt_tree_tick(tree,1100,NT_MOTION_FULL));
    OK(nt_tree_publish(tree,size));
    CHECK(!glyph(cell(tree,5,0),"\xe2\x96\x80"));
    /* Ink alpha and the block rule apply to digits too. */
    spec.ground.ink_alpha = .5;
    spec.sampling = NT_SAMPLE_CELL;
    spec.cell_rule = NT_CELL_RULE_BLOCK;
    OK(nt_digits_set(tree,node,&spec));
    OK(nt_tree_publish(tree,size));
    CHECK(glyph(cell(tree,1,0),"\xe2\x96\x88") && rgb(cell(tree,1,0).style.foreground,192,64,64));
    spec.reveal.easing = (NtEasing)999;
    CHECK(nt_digits_set(tree,node,&spec) == NT_RESULT_INVALID_ARGUMENT);
    spec.reveal.easing = NT_LINEAR;
    spec.reveal.start_us = UINT64_MAX;
    CHECK(nt_digits_set(tree,node,&spec) == NT_RESULT_INVALID_ARGUMENT);
    nt_tree_destroy(tree);
}

int main(void)
{
    block_rule();
    flatten();
    beneath();
    ink();
    horizontal();
    digits_wipe();
    sample_paint();
    return EXIT_SUCCESS;
}
