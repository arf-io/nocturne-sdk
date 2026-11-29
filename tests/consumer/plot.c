#include <nocturne/plot.h>
#include <nocturne/property.h>

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(e) do { if (!(e)) { fprintf(stderr,"plot line %d: %s\n",__LINE__,#e); exit(EXIT_FAILURE); } } while (0)
#define OK(e) CHECK((e) == NT_RESULT_OK)

static const NtRgba red = {255,0,0,255}, green = {0,255,0,255};
static const NtMountOptions enabled = {.enabled=true};

static void same(NtPoint actual, double x, double y)
{
    CHECK(fabs(actual.x-x) < 1e-12 && fabs(actual.y-y) < 1e-12);
}

static void geometry(void)
{
    NtPlotViewport view = {.domain={.x={.min=-2,.max=6},.y={.min=1,.max=5}},.cells={{-3,7},{20,8}}};
    NtPoint out;
    OK(nt_plot_project(&view,(NtPoint){-2,1},&out)); same(out,-3,15);
    OK(nt_plot_project(&view,(NtPoint){6,5},&out)); same(out,17,7);
    OK(nt_plot_project(&view,(NtPoint){0,4},&out)); same(out,2,9);
    view.equal_units = true;
    OK(nt_plot_project(&view,(NtPoint){-2,1},&out)); same(out,-3,13.5);
    OK(nt_plot_project(&view,(NtPoint){6,5},&out)); same(out,17,8.5);
    view.cell_aspect = 1;
    OK(nt_plot_project(&view,(NtPoint){-2,1},&out)); same(out,-1,15);
    OK(nt_plot_project(&view,(NtPoint){6,5},&out)); same(out,15,7);
    view.domain.x = (NtPlotDomain){.min=4,.max=4};
    OK(nt_plot_project(&view,(NtPoint){4,4},&out)); same(out,7,9);
    CHECK(nt_plot_project(&view,(NtPoint){5,4},&out) == NT_RESULT_OUT_OF_RANGE); same(out,7,9);
    view.domain = (NtPlotBounds){.x={.min=-DBL_MAX,.max=DBL_MAX},.y={.min=-DBL_MAX,.max=DBL_MAX}};
    OK(nt_plot_project(&view,(NtPoint){0,0},&out)); same(out,7,11);
    view.domain = (NtPlotBounds){.x={.min=0,.max=0x1p-1073},.y={.min=0,.max=0x1p-1073}};
    view.equal_units = false;
    OK(nt_plot_project(&view,(NtPoint){0x1p-1074,0x1p-1074},&out)); same(out,7,11);
    view.cell_aspect = NAN;
    CHECK(nt_plot_project(&view,(NtPoint){0,0},&out) == NT_RESULT_INVALID_ARGUMENT); same(out,7,11);

    bool visible = false;
    NtPoint a, b;
    const NtPlotBounds domain = {.x={.min=-1,.max=1},.y={.min=-2,.max=2}};
    OK(nt_plot_clip_segment(domain,(NtPoint){-4,-3},(NtPoint){4,1},&visible,&a,&b));
    CHECK(visible); same(a,-1,-1.5); same(b,1,-.5);
    OK(nt_plot_clip_segment(domain,(NtPoint){4,1},(NtPoint){-4,-3},&visible,&a,&b));
    CHECK(visible); same(a,1,-.5); same(b,-1,-1.5);
    OK(nt_plot_clip_segment(domain,(NtPoint){-DBL_MAX,-DBL_MAX},(NtPoint){DBL_MAX,DBL_MAX},&visible,&a,&b));
    CHECK(visible); same(a,-1,-1); same(b,1,1);
    OK(nt_plot_clip_segment(domain,(NtPoint){-7,3},(NtPoint){9,3},&visible,&a,&b));
    CHECK(!visible); same(a,-1,-1); same(b,1,1);
    OK(nt_plot_clip_segment(domain,(NtPoint){1,2},(NtPoint){4,9},&visible,&a,&b));
    CHECK(visible); same(a,1,2); same(b,1,2);
    const NtPlotBounds constant = {.x={.min=1,.max=1},.y={.min=-2,.max=2}};
    OK(nt_plot_clip_segment(constant,(NtPoint){-7,0},(NtPoint){9,0},&visible,&a,&b));
    CHECK(visible); same(a,1,0); same(b,1,0);
    const NtPlotBounds corner = {.x={.min=0,.max=4},.y={.min=0,.max=4}};
    OK(nt_plot_clip_segment(corner,(NtPoint){2,-10},(NtPoint){-1,5},&visible,&a,&b));
    CHECK(visible && a.x == 0 && a.y == 0 && b.x == 0 && b.y == 0);
    OK(nt_plot_clip_segment(corner,(NtPoint){-1,5},(NtPoint){2,-10},&visible,&a,&b));
    CHECK(visible && a.x == 0 && a.y == 0 && b.x == 0 && b.y == 0);
    OK(nt_plot_clip_segment(corner,(NtPoint){2,nextafter(-10,-INFINITY)},(NtPoint){-1,5},&visible,&a,&b));
    CHECK(!visible);
}

static NtCellView cell(const NtTree *tree, int32_t x, int32_t y)
{
    NtCellView result;
    OK(nt_frame_cell(nt_tree_frame(tree),(NtCellPoint){x,y},&result));
    return result;
}

static bool marked(const NtTree *tree, int32_t x, int32_t y)
{
    const NtCellView view = cell(tree,x,y);
    return view.glyph.count == 1 && view.glyph.data[0] == '#';
}

static NtPlotOptions options(NtPlotKind kind, const NtPlotDatum *data, size_t count)
{
    return (NtPlotOptions){.kind=kind,.data=data,.count=count,.auto_x=true,.auto_y=true,
                           .ascii=true,.foreground=red,.sampling=NT_SAMPLE_BRAILLE};
}

static void bars_and_reveal(void)
{
    NtTree *tree;
    NtNodeId node;
    OK(nt_tree_create(NULL,&tree));
    NtPlotDatum data[] = {{.point={0,-2},.color={0}},{.point={0,2},.color={0}}};
    NtPlotOptions spec = options(NT_PLOT_BARS,data,2);
    spec.reveal = (NtPlotReveal){.start_us=10,.duration_us=600,.easing=NT_LINEAR};
    OK(nt_plot_mount(tree,(NtNodeId){0},enabled,&spec,&node));
    data[0].point.y = 7;
    const NtCellSize size = {8,4};
    OK(nt_tree_publish(tree,size));
    CHECK(!marked(tree,1,3) && !marked(tree,6,0));
    OK(nt_tree_tick(tree,0,NT_MOTION_FULL));
    CHECK(nt_tree_next_update(tree).scheduled && nt_tree_next_update(tree).at == 10);
    OK(nt_tree_tick(tree,310,NT_MOTION_FULL));
    OK(nt_tree_publish(tree,size));
    CHECK(marked(tree,1,3) && !marked(tree,6,0));
    CHECK(cell(tree,1,3).owner == nt_node_owner(node));
    OK(nt_tree_tick(tree,320,NT_MOTION_REDUCED));
    OK(nt_tree_publish(tree,size));
    CHECK(marked(tree,6,0) && !marked(tree,6,3) && !marked(tree,1,0));
    CHECK(!nt_tree_next_update(tree).scheduled);
    const NtFrame *frame = nt_tree_frame(tree);
    spec.data_limit = 1;
    CHECK(nt_plot_set(tree,node,&spec) == NT_RESULT_OUT_OF_RANGE && nt_tree_frame(tree) == frame);
    CHECK(nt_tree_pending(tree) == NT_INVALIDATE_NONE);
    spec.data_limit = 0;
    spec.reveal.duration_us = 0;
    spec.count = 0;
    OK(nt_plot_set(tree,node,&spec));
    OK(nt_tree_publish(tree,size));
    CHECK(!marked(tree,1,3) && !marked(tree,6,0));
    nt_tree_destroy(tree);
}

static void sectors(void)
{
    NtTree *tree;
    NtNodeId node;
    OK(nt_tree_create(NULL,&tree));
    const NtPlotDatum data[] = {{.point={0,DBL_MAX},.color={255,0,0,255}},{.point={0,DBL_MAX},.color={0,255,0,255}}};
    NtPlotOptions spec = options(NT_PLOT_PIE,data,2);
    spec.sample_colors = true;
    const NtCellSize size = {12,6};
    OK(nt_plot_mount(tree,(NtNodeId){0},enabled,&spec,&node));
    OK(nt_tree_publish(tree,size));
    CHECK(cell(tree,3,2).style.foreground.green == 255);
    CHECK(cell(tree,8,2).style.foreground.red == 255);
    CHECK(!marked(tree,0,0) && marked(tree,5,2));
    spec.kind = NT_PLOT_DONUT;
    OK(nt_plot_set(tree,node,&spec));
    OK(nt_tree_publish(tree,size));
    CHECK(!marked(tree,5,2) && !marked(tree,6,3));
    CHECK(marked(tree,8,2) && marked(tree,2,2));
    spec.kind = NT_PLOT_PIE;
    spec.cell_aspect = 1;
    OK(nt_plot_set(tree,node,&spec));
    OK(nt_tree_publish(tree,size));
    CHECK(!marked(tree,2,2) && marked(tree,8,2));
    const NtPlotDatum zero[] = {{.point={0,0},.color={0}},{.point={0,0},.color={0}}};
    spec.data = zero;
    OK(nt_plot_set(tree,node,&spec));
    OK(nt_tree_publish(tree,size));
    CHECK(!marked(tree,8,2));
    nt_tree_destroy(tree);
}

typedef struct Container { bool clipped; } Container;

static NtResult measure_parent(const void *value, NtMeasureContext *ctx, NtConstraints bounds, NtCellSize *out)
{
    (void)value;
    NtNodeId child;
    NtResult result = nt_measure_child_at(ctx,0,&child);
    if (result == NT_RESULT_OK) result = nt_measure_child(ctx,child,bounds,out);
    return result;
}

static NtResult layout_parent(const void *value, NtLayoutContext *ctx, NtCellSize size)
{
    const Container *state = value;
    NtNodeId child;
    const NtResult result = nt_layout_child_at(ctx,0,&child);
    if (result != NT_RESULT_OK) return result;
    const NtCellRect bounds = {{0,0},size};
    return state->clipped ? nt_layout_place_clipped(ctx,child,bounds,0,(NtCellRect){{3,1},{5,3}}) :
                            nt_layout_place(ctx,child,bounds,0,NULL);
}

static NtResult paint_parent(const void *value, NtPaintContext *paint, NtCellSize size)
{
    (void)value;
    (void)paint;
    (void)size;
    return NT_RESULT_OK;
}

static void clipped_plot(void)
{
    NtTree *tree;
    NtNodeId root, chart;
    Container state = {0};
    const NtComponentOps ops = {.measure=measure_parent,.layout=layout_parent,.paint=paint_parent};
    OK(nt_tree_create(NULL,&tree));
    OK(nt_tree_mount(tree,(NtNodeId){0},&ops,&state,enabled,&root));
    const NtPlotDatum data[] = {{.point={-4,-1},.color={0}},{.point={4,1},.color={0}}};
    NtPlotOptions spec = options(NT_PLOT_LINE,data,2);
    spec.auto_x = false;
    spec.auto_y = false;
    spec.domain = (NtPlotBounds){.x={.min=-2,.max=2},.y={.min=-.5,.max=.5}};
    spec.ascii = false;
    OK(nt_plot_mount(tree,root,enabled,&spec,&chart));
    OK(nt_tree_publish(tree,(NtCellSize){10,5}));
    char baseline[5][10][3] = {0};
    size_t visible = 0;
    for (int32_t y = 0; y < 5; ++y) for (int32_t x = 0; x < 10; ++x) {
        const NtCellView view = cell(tree,x,y);
        if (view.glyph.count) {
            CHECK(view.owner == nt_node_owner(chart) && view.glyph.count == 3);
            memcpy(baseline[y][x],view.glyph.data,3);
            ++visible;
        }
    }
    CHECK(visible >= 10);
    state.clipped = true;
    OK(nt_tree_invalidate(tree,root,NT_INVALIDATE_LAYOUT));
    OK(nt_tree_publish(tree,(NtCellSize){10,5}));
    for (int32_t y = 0; y < 5; ++y) for (int32_t x = 0; x < 10; ++x) {
        const NtCellView view = cell(tree,x,y);
        if (x >= 3 && x < 8 && y >= 1 && y < 4 && baseline[y][x][0])
            CHECK(view.glyph.count == 3 && !memcmp(view.glyph.data,baseline[y][x],3));
        else CHECK(view.glyph.count == 0);
    }
    state.clipped = false;
    spec.kind = NT_PLOT_EDGES;
    const NtPlotDatum pair[] = {{.point={-2,-.5},.color={0}},{.point={-2,.5},.color={0}},{.point={2,-.5},.color={0}},{.point={2,.5},.color={0}}};
    spec.ascii = true;
    spec.data = pair;
    spec.count = 4;
    OK(nt_plot_set(tree,chart,&spec));
    OK(nt_tree_invalidate(tree,root,NT_INVALIDATE_LAYOUT));
    OK(nt_tree_publish(tree,(NtCellSize){10,5}));
    CHECK(marked(tree,0,2) && marked(tree,9,2) && !marked(tree,5,2));
    const NtPlotDatum dots[] = {{.point={0,0},.color={0}},{.point={1,0},.color={0}},{.point={2,0},.color={0}},{.point={3,0},.color={0}}};
    spec = options(NT_PLOT_SCATTER,dots,4);
    spec.sample_stride = SIZE_MAX;
    OK(nt_plot_set(tree,chart,&spec));
    OK(nt_tree_publish(tree,(NtCellSize){10,5}));
    CHECK(marked(tree,0,2) && marked(tree,9,2) && !marked(tree,3,2) && !marked(tree,6,2));
    NtValue ink = {.kind=NT_VALUE_RGBA,.as.rgba=green};
    OK(nt_tree_property_set(tree,(NtPropertyRef){.node=chart,.id=NT_PROPERTY_FOREGROUND},ink));
    OK(nt_tree_publish(tree,(NtCellSize){10,5}));
    CHECK(cell(tree,0,2).style.foreground.green == 255);
    nt_tree_destroy(tree);
}

static void digits(void)
{
    NtTree *tree;
    NtNodeId node;
    OK(nt_tree_create(NULL,&tree));
    NtDigitsOptions spec = {.value=-12,.fractional_digits=1,.ascii=true,.foreground=green};
    OK(nt_digits_mount(tree,(NtNodeId){0},enabled,&spec,&node));
    OK(nt_tree_publish(tree,(NtCellSize){14,5}));
    CHECK(marked(tree,1,2) && !marked(tree,1,1));
    CHECK(marked(tree,6,1) && !marked(tree,4,1));
    CHECK(marked(tree,8,4) && !marked(tree,8,3));
    CHECK(marked(tree,10,0) && marked(tree,10,3));
    OK(nt_tree_property_set(tree,(NtPropertyRef){.node=node,.id=NT_PROPERTY_VALUE},(NtValue){.kind=NT_VALUE_I64,.as.i64=INT64_MIN}));
    OK(nt_tree_publish(tree,(NtCellSize){88,5}));
    CHECK(marked(tree,1,2) && marked(tree,4,0) && marked(tree,6,1));
    NtValue actual;
    OK(nt_tree_property_get(tree,(NtPropertyRef){.node=node,.id=NT_PROPERTY_VALUE},&actual));
    CHECK(actual.kind == NT_VALUE_I64 && actual.as.i64 == INT64_MIN);
    spec.fractional_digits = 19;
    CHECK(nt_digits_set(tree,node,&spec) == NT_RESULT_OUT_OF_RANGE);
    nt_tree_destroy(tree);
}

/* A cell carries ink if anything was written to it with a visible color. */
static bool inked(const NtTree *tree, int32_t x, int32_t y)
{
    const NtCellView view = cell(tree,x,y);
    return view.style.foreground.alpha || view.style.background.alpha;
}

/* The columns of a box with ink in them, counted as runs of neighbours. */
static unsigned runs(const NtTree *tree, uint32_t columns, uint32_t rows, bool *column_inked)
{
    unsigned count = 0;
    bool previous = false;
    for (uint32_t x = 0; x < columns; ++x) {
        bool now = false;
        for (uint32_t y = 0; y < rows; ++y) now = now || inked(tree,(int32_t)x,(int32_t)y);
        if (column_inked) column_inked[x] = now;
        if (now && !previous) ++count;
        previous = now;
    }
    return count;
}

static unsigned digit_runs(NtDigitsOptions spec, uint32_t columns, uint32_t rows)
{
    NtTree *tree;
    NtNodeId node;
    OK(nt_tree_create(NULL,&tree));
    spec.foreground = green;
    OK(nt_digits_mount(tree,(NtNodeId){0},enabled,&spec,&node));
    OK(nt_tree_publish(tree,(NtCellSize){columns,rows}));
    const unsigned count = runs(tree,columns,rows,NULL);
    nt_tree_destroy(tree);
    return count;
}

/* Neighbouring digits sit in their own slots with a clear cell between them,
 * in every sampling mode, and ':' and '.' are drawn in every face. */
static void digit_slots(void)
{
    const NtSamplingMode modes[] = {NT_SAMPLE_BRAILLE,NT_SAMPLE_CELL,NT_SAMPLE_HALF_BLOCK,NT_SAMPLE_HYBRID};
    for (size_t i = 0; i < sizeof modes/sizeof *modes; ++i) {
        for (uint32_t stroke = 1; stroke <= 2; ++stroke) {
            NtDigitsOptions spec = {.value=806,.face=NT_DIGITS_SEGMENTS,.sampling=modes[i],.stroke=stroke};
            CHECK(digit_runs(spec,34,5) == 3);
            CHECK(digit_runs(spec,60,9) == 3);
            spec.text = (NtByteView){"12:34",5};
            CHECK(digit_runs(spec,40,5) == 5);
            spec.text = (NtByteView){"3.14",4};
            CHECK(digit_runs(spec,40,5) == 4);
            spec.text = (NtByteView){"-42",3};
            CHECK(digit_runs(spec,30,5) == 3);
        }
    }
    /* Sizes where the digits only just fit: two cells each and a clear cell
     * between them. Below that nothing is drawn, as it is for a slot under
     * two cells. */
    NtDigitsOptions tight = {.value=806,.face=NT_DIGITS_SEGMENTS,.sampling=NT_SAMPLE_BRAILLE,.stroke=1};
    CHECK(digit_runs(tight,8,5) == 3);
    CHECK(digit_runs(tight,7,5) == 0);
    /* One digit still fills its box to the edge. */
    NtDigitsOptions single = {.value=7,.face=NT_DIGITS_SEGMENTS,.sampling=NT_SAMPLE_BRAILLE,.stroke=1};
    NtTree *tree;
    NtNodeId node;
    OK(nt_tree_create(NULL,&tree));
    single.foreground = green;
    OK(nt_digits_mount(tree,(NtNodeId){0},enabled,&single,&node));
    OK(nt_tree_publish(tree,(NtCellSize){10,5}));
    bool column[10];
    CHECK(runs(tree,10,5,column) == 1 && column[0] && column[9]);
    nt_tree_destroy(tree);

    /* The strokes face: ':' is two cells in a column of its own, '.' one on the
     * bottom row. */
    NtDigitsOptions strokes = {.text={"1:.",3},.ascii=true,.foreground=green};
    OK(nt_tree_create(NULL,&tree));
    OK(nt_digits_mount(tree,(NtNodeId){0},enabled,&strokes,&node));
    OK(nt_tree_publish(tree,(NtCellSize){12,5}));
    CHECK(marked(tree,2,1) && !marked(tree,2,2) && marked(tree,2,3) && !marked(tree,0,2));
    CHECK(marked(tree,4,1) && !marked(tree,4,2) && marked(tree,4,3) && !marked(tree,4,0) && !marked(tree,4,4));
    CHECK(marked(tree,6,4) && !marked(tree,6,3) && !marked(tree,6,1));
    nt_tree_destroy(tree);

    /* The blocks face: ':' is two half blocks and '.' one, in the second column of a slot. */
    NtDigitsOptions blocks = {.text={":.",2},.face=NT_DIGITS_BLOCKS,.foreground=green};
    OK(nt_tree_create(NULL,&tree));
    OK(nt_digits_mount(tree,(NtNodeId){0},enabled,&blocks,&node));
    OK(nt_tree_publish(tree,(NtCellSize){10,5}));
    CHECK(inked(tree,1,1) && inked(tree,1,3) && !inked(tree,1,0) && !inked(tree,1,2) && !inked(tree,1,4));
    CHECK(inked(tree,6,4) && !inked(tree,6,3) && !inked(tree,6,1));
    nt_tree_destroy(tree);
}

static void line_ink(void)
{
    NtTree *tree;
    NtNodeId chart;
    OK(nt_tree_create(NULL,&tree));
    NtPlotDatum data[] = {{.point={0,0},.color={0,0,255,255}},{.point={1,0},.color={0,255,0,0}}};
    NtPlotOptions spec = options(NT_PLOT_LINE,data,2);
    spec.sample_colors = true;
    const NtCellSize size = {4,2};
    OK(nt_plot_mount(tree,(NtNodeId){0},enabled,&spec,&chart));
    OK(nt_tree_publish(tree,size));
    CHECK(!marked(tree,0,1) && !marked(tree,3,1));
    data[1].color.alpha = 128;
    OK(nt_plot_set(tree,chart,&spec));
    OK(nt_tree_publish(tree,size));
    const NtRgba first = cell(tree,0,1).style.foreground;
    const NtRgba last = cell(tree,3,1).style.foreground;
    CHECK(first.green == 255 && first.blue == 0 && first.alpha == 128);
    CHECK(last.green == 255 && last.blue == 0 && last.alpha == 128);
    spec.count = 1;
    OK(nt_plot_set(tree,chart,&spec));
    OK(nt_tree_publish(tree,size));
    CHECK(marked(tree,2,1) && cell(tree,2,1).style.foreground.blue == 255);
    nt_tree_destroy(tree);
}

int main(void)
{
    geometry();
    bars_and_reveal();
    sectors();
    clipped_plot();
    line_ink();
    digits();
    digit_slots();
    return EXIT_SUCCESS;
}
