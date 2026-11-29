#include <nocturne/controls.h>
#include <nocturne/layout.h>
#include <nocturne/notification.h>
#include <nocturne/plot.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"stage consumer line %d: %s\n",__LINE__,#condition); \
    exit(EXIT_FAILURE); \
} } while (0)

static const NtNodeId root;
static const NtMountOptions display = {.enabled=true,.focusable=false,.hit_testable=false};
static const NtRgba backdrop = {10,20,30,255};

static NtCellView cell(NtTree *tree, int32_t x, int32_t y)
{
    NtCellView view;
    CHECK(nt_frame_cell(nt_tree_frame(tree),(NtCellPoint){x,y},&view) == NT_RESULT_OK);
    return view;
}

static void glyph(NtTree *tree, int32_t x, int32_t y, const char *expected)
{
    const NtByteView actual = cell(tree,x,y).glyph;
    const size_t count = strlen(expected);
    if (actual.count != count || (count && memcmp(actual.data,expected,count))) {
        fprintf(stderr,"cell (%d,%d): expected '%s', got '%.*s'\n",
                x,y,expected,(int)actual.count,actual.data ? actual.data : "");
        exit(EXIT_FAILURE);
    }
}

static bool same(NtRgba a, NtRgba b)
{
    return a.red == b.red && a.green == b.green && a.blue == b.blue && a.alpha == b.alpha;
}

/* A fixed-size placement at x, y inside a stack. */
static NtNodeId place(NtTree *tree, NtNodeId parent, uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    const NtBoxLayout layout = {.kind=NT_BOX_LAYOUT_STACK,.padding={.left=x,.top=y,.right=0,.bottom=0},
                                .fallback={.columns={.min=w,.max=w,.bounded=true},.rows={.min=h,.max=h,.bounded=true},.grow_columns=false,.grow_rows=false}};
    NtNodeId node;
    CHECK(nt_box_layout_mount(tree,parent,display,&layout,&node) == NT_RESULT_OK);
    return node;
}

static NtNodeId screen(NtTree *tree, uint32_t w, uint32_t h)
{
    NtNodeId panel;
    CHECK(nt_panel_mount(tree,root,display,&(NtPanelOptions){.fill=backdrop},&panel) == NT_RESULT_OK);
    return place(tree,panel,0,0,w,h);
}

static NtNodeId text(NtTree *tree, NtNodeId parent, const char *bytes, NtRgba ink)
{
    const NtLabelOptions options = {.text={bytes,strlen(bytes)},.style={.width={.ambiguous=NT_WIDTH_ONE,.emoji=NT_WIDTH_ONE},.wrap=NT_WRAP_CLUSTER,
        .align=NT_TEXT_ALIGN_START,.direction=NT_DIRECTION_LTR,.tab_stop=4,.ellipsis=false,.color={.foreground=ink,.background={0}}}};
    NtNodeId node;
    CHECK(nt_label_mount(tree,parent,display,&options,&node) == NT_RESULT_OK);
    return node;
}

typedef struct Blend {
    unsigned glyphs, fills, sequences[8];
    NtPaintBlend seen[8];
    char under[8];
} Blend;

static NtResult note_sequence(void *user, NtPaintCell *cell, bool *keep)
{
    Blend *b = user;
    (void)keep;
    if (b->glyphs < 8) b->sequences[b->glyphs] = cell->sequence;
    return NT_RESULT_OK;
}

/* Record each offered cell, then decide it: 'a' becomes 'X', a fill clears
 * the cell at column 0 and recolors the rest, and colors are stored as given. */
static NtResult decide(void *user, NtPaintBlend *cell)
{
    Blend *b = user;
    const unsigned at = b->glyphs + b->fills;
    if (at < 8) {
        b->seen[at] = *cell;
        b->under[at] = cell->beneath_glyph.count ? cell->beneath_glyph.data[0] : 0;
    }
    if (cell->fill) {
        ++b->fills;
        if (cell->lead.x == 0) cell->glyph = (NtByteView){0};
        cell->style.foreground = (NtRgba){7,7,7,99};
        return NT_RESULT_OK;
    }
    ++b->glyphs;
    if (cell->glyph.count == 1 && cell->glyph.data[0] == 'a') cell->glyph = (NtByteView){"X",1};
    cell->style.foreground.red = (uint8_t)(cell->beneath.background.red + 1);
    cell->style.foreground.alpha = 128;
    cell->style.background = (NtRgba){1,2,3,255};
    return NT_RESULT_OK;
}

static void compositor(void)
{
    NtTree *tree;
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    const NtNodeId stage = screen(tree,4,2);
    const NtNodeId label = text(tree,place(tree,stage,0,0,4,2),"ab\nc",(NtRgba){200,200,200,255});
    Blend b = {0};
    NtPaintHook hook = {.glyph=note_sequence,.blend=decide,.user=&b};
    CHECK(nt_tree_set_paint_hook(tree,label,&hook) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){4,2}) == NT_RESULT_OK);
    /* Every glyph is offered with the cell beneath, in order, and stored exactly. */
    CHECK(b.glyphs == 3 && !b.fills);
    CHECK(b.sequences[0] == 0 && b.sequences[1] == 1 && b.sequences[2] == 2);
    CHECK(!b.seen[0].fill && !b.seen[0].beneath_glyph.count && same(b.seen[0].beneath.background,backdrop));
    CHECK(b.seen[2].lead.x == 0 && b.seen[2].lead.y == 1);
    glyph(tree,0,0,"X");
    glyph(tree,1,0,"b");
    glyph(tree,0,1,"c");
    CHECK(same(cell(tree,0,0).style.foreground,(NtRgba){11,200,200,128}));
    CHECK(same(cell(tree,1,0).style.background,(NtRgba){1,2,3,255}));
    CHECK(same(cell(tree,3,0).style.background,backdrop));

    /* A fill over the label is offered per cell with the glyph beneath. */
    NtNodeId cover;
    CHECK(nt_panel_mount(tree,place(tree,stage,0,0,2,1),display,&(NtPanelOptions){.fill={90,0,0,255}},&cover) ==
          NT_RESULT_OK);
    Blend f = {0};
    const NtPaintHook fills = {.blend=decide,.user=&f};
    CHECK(nt_tree_set_paint_hook(tree,label,NULL) == NT_RESULT_OK);
    CHECK(nt_tree_set_paint_hook(tree,cover,&fills) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){4,2}) == NT_RESULT_OK);
    CHECK(f.fills == 2 && !f.glyphs);
    CHECK(f.seen[0].fill && f.under[0] == 'a' && f.under[1] == 'b');
    CHECK(f.seen[1].glyph.count == 1 && same(f.seen[1].style.background,(NtRgba){90,0,0,255}));
    CHECK(same(f.seen[1].style.foreground,(NtRgba){200,200,200,255}));
    glyph(tree,0,0,"");
    glyph(tree,1,0,"b");
    CHECK(same(cell(tree,1,0).style.foreground,(NtRgba){7,7,7,99}));
    CHECK(same(cell(tree,0,0).style.background,(NtRgba){90,0,0,255}));

    /* A transparent fill offers nothing. */
    CHECK(nt_panel_set(tree,cover,&(NtPanelOptions){.fill={90,0,0,0}}) == NT_RESULT_OK);
    f = (Blend){0};
    CHECK(nt_tree_publish(tree,(NtCellSize){4,2}) == NT_RESULT_OK);
    CHECK(!f.fills && !f.glyphs);
    glyph(tree,0,0,"a");
    nt_tree_destroy(tree);
    puts("compositor: cells beneath, glyph order, exact storage, per-cell fills, transparent fills");
}

static void newest_average(void)
{
    NtCanvas *canvas;
    CHECK(nt_canvas_create(NULL,(NtCellSize){2,4},&canvas) == NT_RESULT_OK);
    const NtRgba red = {255,0,0,255}, green = {0,255,0,255}, blue = {0,0,255,255};
    CHECK(nt_canvas_point(canvas,(NtCellPoint){0,0},(NtCanvasInk){.color=red}) == NT_RESULT_OK);
    CHECK(nt_canvas_point(canvas,(NtCellPoint){1,3},(NtCanvasInk){.color=green}) == NT_RESULT_OK);
    CHECK(nt_canvas_point(canvas,(NtCellPoint){0,0},(NtCanvasInk){.color=blue}) == NT_RESULT_OK);
    NtCanvasPixel pixel;
    CHECK(nt_canvas_pixel(canvas,(NtCellPoint){0,0},&pixel) == NT_RESULT_OK && pixel.stamp == 3);
    CHECK(nt_canvas_pixel(canvas,(NtCellPoint){1,3},&pixel) == NT_RESULT_OK && pixel.stamp == 2);
    CHECK(nt_canvas_pixel(canvas,(NtCellPoint){1,0},&pixel) == NT_RESULT_OK && !pixel.stamp);
    NtSampledCell newest, last;
    CHECK(nt_canvas_cell(canvas,(NtCellPoint){0,0},(NtCanvasRender){.sample={.mode=NT_SAMPLE_BRAILLE,.average=NT_AVERAGE_NEWEST}},
                         &newest) == NT_RESULT_OK);
    CHECK(nt_canvas_cell(canvas,(NtCellPoint){0,0},(NtCanvasRender){.sample={.mode=NT_SAMPLE_BRAILLE,.average=NT_AVERAGE_LAST}},
                         &last) == NT_RESULT_OK);
    CHECK(same(newest.style.foreground,blue) && same(last.style.foreground,green));
    CHECK(!strcmp(newest.glyph,"⢁"));
    CHECK(nt_canvas_clear(canvas,(NtRgba){0}) == NT_RESULT_OK);
    CHECK(nt_canvas_pixel(canvas,(NtCellPoint){0,0},&pixel) == NT_RESULT_OK && !pixel.stamp);
    CHECK(nt_canvas_point(canvas,(NtCellPoint){1,1},(NtCanvasInk){.color=red}) == NT_RESULT_OK);
    CHECK(nt_canvas_pixel(canvas,(NtCellPoint){1,1},&pixel) == NT_RESULT_OK && pixel.stamp == 1);
    const NtCellSamples unstamped = {.pixels={{.color=red,.covered=true},{.color=green,.covered=true}}};
    CHECK(nt_cell_sample_with(&unstamped,(NtSampleOptions){.mode=NT_SAMPLE_BRAILLE,.average=NT_AVERAGE_NEWEST},&newest) ==
          NT_RESULT_OK && same(newest.style.foreground,green));
    CHECK(nt_cell_sample_with(&unstamped,(NtSampleOptions){.mode=NT_SAMPLE_BRAILLE,.average=(NtSampleAverage)8},&newest) ==
          NT_RESULT_INVALID_ARGUMENT);
    nt_canvas_destroy(canvas);
    puts("newest average: write stamps, the latest stroke wins, clear resets, unstamped falls back");
}

static bool lit(const NtCanvas *canvas, int32_t x, int32_t y)
{
    NtCanvasPixel pixel;
    CHECK(nt_canvas_pixel(canvas,(NtCellPoint){x,y},&pixel) == NT_RESULT_OK);
    return pixel.covered;
}

static void line_rules(void)
{
    const NtCanvasInk ink = {.color={255,255,255,255}};
    NtCanvas *rounded, *stepped, *cut;
    CHECK(nt_canvas_create(NULL,(NtCellSize){4,4},&rounded) == NT_RESULT_OK);
    CHECK(nt_canvas_create(NULL,(NtCellSize){4,4},&stepped) == NT_RESULT_OK);
    CHECK(nt_canvas_create(NULL,(NtCellSize){4,4},&cut) == NT_RESULT_OK);
    /* A tie traversed right to left: rounding works from the lower end, stepping from the start. */
    CHECK(nt_canvas_line_with(rounded,(NtCellPoint){2,0},(NtCellPoint){0,1},ink,NT_LINE_ROUNDED) == NT_RESULT_OK);
    CHECK(nt_canvas_line_with(stepped,(NtCellPoint){2,0},(NtCellPoint){0,1},ink,NT_LINE_BRESENHAM) == NT_RESULT_OK);
    CHECK(lit(rounded,1,0) && !lit(rounded,1,1) && lit(rounded,0,1) && lit(rounded,2,0));
    CHECK(lit(stepped,1,1) && !lit(stepped,1,0) && lit(stepped,0,1) && lit(stepped,2,0));
    /* Cut at x = 0 to (0, 6/7 -> 0) and at x = 3 to (3, 9/5 -> 1), then stepped. */
    CHECK(nt_canvas_line_with(cut,(NtCellPoint){-2,0},(NtCellPoint){5,3},ink,NT_LINE_CUT_BRESENHAM) == NT_RESULT_OK);
    CHECK(lit(cut,0,0) && lit(cut,1,0) && lit(cut,2,1) && lit(cut,3,1) && !lit(cut,0,1) && !lit(cut,3,2));
    CHECK(nt_canvas_clear(stepped,(NtRgba){0}) == NT_RESULT_OK);
    CHECK(nt_canvas_line_with(stepped,(NtCellPoint){-2,0},(NtCellPoint){5,3},ink,NT_LINE_BRESENHAM) == NT_RESULT_OK);
    CHECK(lit(stepped,0,1) && !lit(stepped,0,0));
    CHECK(nt_canvas_line_with(cut,(NtCellPoint){-4,-4},(NtCellPoint){-1,-1},ink,NT_LINE_CUT_BRESENHAM) == NT_RESULT_OK);
    CHECK(nt_canvas_line_with(cut,(NtCellPoint){0,0},(NtCellPoint){1,1},ink,(NtLineRule)9) ==
          NT_RESULT_INVALID_ARGUMENT);
    nt_canvas_destroy(rounded);
    nt_canvas_destroy(stepped);
    nt_canvas_destroy(cut);
    puts("line rules: rounded, Bresenham from the first endpoint, cut to the canvas before stepping");
}

typedef struct Turn { double value; unsigned calls; bool fractional; } Turn;

static NtResult fixed_turn(void *user, NtPoint offset, double *turn)
{
    Turn *t = user;
    ++t->calls;
    if (offset.x != (double)(int64_t)offset.x || offset.y != (double)(int64_t)offset.y) t->fractional = true;
    *turn = t->value;
    return NT_RESULT_OK;
}

static void placed_pie(void)
{
    NtTree *tree;
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    const NtNodeId stage = screen(tree,3,3);
    const NtRgba a = {200,10,10,255}, b = {10,200,10,255};
    const NtPlotDatum data[] = {{.point={0,1},.color=a},{.point={1,1},.color=b}};
    Turn turn = {.25,0,false};
    NtPlotOptions options = {.kind=NT_PLOT_PIE,.data=data,.count=2,.sample_colors=true,.sampling=NT_SAMPLE_BRAILLE,
                             .average=NT_AVERAGE_LAST,.radius=1.2,.center={1.25,1.125},
                             .turn=fixed_turn,.turn_user=&turn};
    NtNodeId pie;
    CHECK(nt_plot_mount(tree,place(tree,stage,0,0,3,3),display,&options,&pie) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){3,3}) == NT_RESULT_OK);
    /* Five samples within 1.2 of sample (2, 4): the center, left, right, above and below. */
    glyph(tree,1,1,"⠋");
    glyph(tree,0,1,"⠈");
    glyph(tree,1,0,"⡀");
    glyph(tree,0,0,"");
    glyph(tree,2,1,"");
    CHECK(turn.calls == 5 && !turn.fractional);
    CHECK(same(cell(tree,1,1).style.foreground,a));
    turn = (Turn){.75,0,false};
    CHECK(nt_plot_set(tree,pie,&options) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){3,3}) == NT_RESULT_OK);
    CHECK(same(cell(tree,1,1).style.foreground,b));
    /* An inset of 0.3 sample columns on a radius of 1.2 leaves 0.9: only the center. */
    options.rim_inset = .3;
    CHECK(nt_plot_set(tree,pie,&options) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){3,3}) == NT_RESULT_OK);
    glyph(tree,1,1,"⠁");
    glyph(tree,0,1,"");
    glyph(tree,1,0,"");
    options.rim_inset = .1;
    CHECK(nt_plot_set(tree,pie,&options) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){3,3}) == NT_RESULT_OK);
    glyph(tree,1,1,"⠋");
    options.rim_inset = 0;
    /* A turn outside [0, 1) fails the frame and keeps the last one. */
    turn = (Turn){1,0,false};
    CHECK(nt_plot_set(tree,pie,&options) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){3,3}) == NT_RESULT_CALLBACK_FAILED);
    CHECK(same(cell(tree,1,1).style.foreground,b));
    options.radius = -1;
    CHECK(nt_plot_set(tree,pie,&options) == NT_RESULT_INVALID_ARGUMENT);
    options.radius = 1.2;
    options.line_rule = (NtLineRule)7;
    CHECK(nt_plot_set(tree,pie,&options) == NT_RESULT_INVALID_ARGUMENT);
    nt_tree_destroy(tree);
    puts("placed pie: center and radius in samples, an angle rule, failing rules, invalid options");
}

typedef struct Segments { unsigned calls, mask; uint32_t slots; } Segments;

static NtResult note_segment(void *user, NtDigitsSegment segment, NtRgba *color)
{
    Segments *s = user;
    ++s->calls;
    s->mask |= 1u << segment.segment;
    s->slots |= 1u << segment.slot;
    color->blue = (uint8_t)(segment.segment * 10);
    return NT_RESULT_OK;
}

/* A two by three face: a '1' is a column of bars, '7' adds a cap, and the
 * cap's segment is the top. Segment 9 is out of range. */
static NtResult tall_face(void *user, char character, uint32_t x, uint32_t y, NtDigitsCell *out)
{
    unsigned *calls = user;
    ++*calls;
    *out = (NtDigitsCell){.glyph={.utf8={0},.length=0},.segment=0};
    if (character == '!') { *out = (NtDigitsCell){.glyph=nt_glyph_text("x"),.segment=9}; return NT_RESULT_OK; }
    if (character == '?') return NT_RESULT_OUT_OF_RANGE;
    if (x == 1 && (character == '1' || character == '7')) *out = (NtDigitsCell){.glyph=nt_glyph_text("|"),.segment=y < 1 ? 1 : 2};
    if (y == 0 && x == 0 && character == '7') *out = (NtDigitsCell){.glyph=nt_glyph_text("="),.segment=0};
    return NT_RESULT_OK;
}

static void cell_face(void)
{
    NtTree *tree;
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    const NtNodeId stage = screen(tree,12,6);
    unsigned calls = 0;
    Segments seen = {0};
    NtDigitsOptions options = {.foreground={250,250,250,255},.face=NT_DIGITS_CELLS,.text={"71",2},
                               .ink={.color=note_segment,.user=&seen,.repaint_us=0},.cells={.columns=2,.rows=3,.gap=2,.cell=tall_face,.user=&calls}};
    NtNodeId digits;
    /* Its natural size is two slots of two columns, one gap of two between. */
    const NtBoxLayout natural = {.kind=NT_BOX_LAYOUT_STACK};
    NtNodeId holder;
    CHECK(nt_box_layout_mount(tree,stage,display,&natural,&holder) == NT_RESULT_OK);
    CHECK(nt_digits_mount(tree,holder,display,&options,&digits) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){12,6}) == NT_RESULT_OK);
    NtNodeGeometry geometry;
    CHECK(nt_tree_geometry(tree,digits,&geometry) == NT_RESULT_OK);
    CHECK(geometry.bounds.size.columns == 6 && geometry.bounds.size.rows == 3);
    glyph(tree,0,0,"=");
    glyph(tree,1,0,"|");
    glyph(tree,1,2,"|");
    glyph(tree,2,0,"");
    glyph(tree,4,0,"");
    glyph(tree,5,1,"|");
    CHECK(calls == 12 && seen.calls == 5 && seen.mask == 7 && seen.slots == 3);
    CHECK(cell(tree,0,0).style.foreground.blue == 0 && cell(tree,1,2).style.foreground.blue == 20);
    /* Scaled, each face cell covers a square. */
    options.scale = 2;
    CHECK(nt_digits_set(tree,digits,&options) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){12,6}) == NT_RESULT_OK);
    CHECK(nt_tree_geometry(tree,digits,&geometry) == NT_RESULT_OK && geometry.bounds.size.columns == 12 &&
          geometry.bounds.size.rows == 6);
    glyph(tree,0,1,"=");
    glyph(tree,1,1,"=");
    glyph(tree,3,5,"|");
    glyph(tree,9,0,"");
    glyph(tree,11,5,"|");
    /* A face that names no segment for a glyph, or fails, fails the frame. */
    options.text = (NtByteView){"!",1};
    CHECK(nt_digits_set(tree,digits,&options) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){12,6}) == NT_RESULT_CALLBACK_FAILED);
    options.text = (NtByteView){"?",1};
    CHECK(nt_digits_set(tree,digits,&options) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){12,6}) == NT_RESULT_CALLBACK_FAILED);
    options.cells.cell = NULL;
    CHECK(nt_digits_set(tree,digits,&options) == NT_RESULT_INVALID_ARGUMENT);
    options.cells = (NtDigitsCellFace){.columns=0,.rows=3,.gap=0,.cell=tall_face,.user=&calls};
    CHECK(nt_digits_set(tree,digits,&options) == NT_RESULT_INVALID_ARGUMENT);
    nt_tree_destroy(tree);
    puts("cell face: any slot size and gap, glyph and segment per face cell, scale, failing faces");
}

static void block_digits(void)
{
    NtTree *tree;
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    const NtNodeId stage = screen(tree,20,10);
    Segments seen = {0};
    NtDigitsOptions options = {.foreground={250,250,250,255},.face=NT_DIGITS_BLOCKS,.text={"8",1},
                               .ink={.color=note_segment,.user=&seen,.repaint_us=0}};
    NtNodeId digits;
    CHECK(nt_digits_mount(tree,place(tree,stage,0,0,20,10),display,&options,&digits) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){20,10}) == NT_RESULT_OK);
    const char *const eight[5][4] = {{"","▄","▄",""},{"█","","","█"},{"","▄","▄",""},{"█","","","█"},{"","▀","▀",""}};
    for (int32_t y = 0; y < 5; ++y)
        for (int32_t x = 0; x < 4; ++x) glyph(tree,x,y,eight[y][x]);
    CHECK(seen.calls == 7 && seen.mask == 127 && seen.slots == 1);
    CHECK(cell(tree,1,4).style.foreground.blue == 30 && cell(tree,0,1).style.foreground.blue == 50);

    /* Scale two, a blank slot for an unknown byte, and replaced stroke glyphs. */
    seen = (Segments){0};
    options.text = (NtByteView){"x-",2};
    options.scale = 2;
    options.low_glyph = nt_glyph_text("_");
    CHECK(nt_digits_set(tree,digits,&options) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){20,10}) == NT_RESULT_OK);
    CHECK(seen.calls == 1 && seen.mask == 64 && seen.slots == 2);
    for (int32_t x = 12; x < 16; ++x) { glyph(tree,x,4,"_"); glyph(tree,x,5,"_"); }
    glyph(tree,11,4,"");
    glyph(tree,16,4,"");
    glyph(tree,12,3,"");
    glyph(tree,12,6,"");

    /* The text is copied, and too much text or a bad glyph is refused. */
    char changing[] = "1";
    options.text = (NtByteView){changing,1};
    options.scale = 1;
    CHECK(nt_digits_set(tree,digits,&options) == NT_RESULT_OK);
    changing[0] = '7';
    seen = (Segments){0};
    CHECK(nt_tree_publish(tree,(NtCellSize){20,10}) == NT_RESULT_OK);
    CHECK(seen.mask == 6);
    options.text = (NtByteView){"0123456789012345678901234567890123456789x",41};
    CHECK(nt_digits_set(tree,digits,&options) == NT_RESULT_OUT_OF_RANGE);
    options.text = (NtByteView){NULL,1};
    CHECK(nt_digits_set(tree,digits,&options) == NT_RESULT_INVALID_ARGUMENT);
    options.text = (NtByteView){"1",1};
    options.high_glyph = (NtGlyph){.utf8="ab",.length=2};
    CHECK(nt_digits_set(tree,digits,&options) == NT_RESULT_INVALID_ARGUMENT);
    options.high_glyph = (NtGlyph){0};
    options.face = (NtDigitsFace)4;
    CHECK(nt_digits_set(tree,digits,&options) == NT_RESULT_INVALID_ARGUMENT);

    /* The strokes face scales too. */
    options = (NtDigitsOptions){.foreground={250,250,250,255},.face=NT_DIGITS_STROKES,.value=1,.scale=2};
    CHECK(nt_digits_set(tree,digits,&options) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){20,10}) == NT_RESULT_OK);
    /* A one in the strokes face is its two right-hand strokes. */
    glyph(tree,4,2,"█");
    glyph(tree,5,7,"█");
    glyph(tree,4,0,"");
    glyph(tree,3,2,"");
    nt_tree_destroy(tree);
    puts("block digits: half-block segments, ink per segment, scale, text slots, copied text, limits");
}

/* The segments face gives ':' a whole slot, so its natural width counts it as a
 * digit: five slots of four columns less the last gap, with 3-cell digits. */
static void natural_segments(void)
{
    NtTree *tree;
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    const NtNodeId stage = screen(tree,40,6);
    const NtBoxLayout natural = {.kind=NT_BOX_LAYOUT_STACK};
    NtNodeId holder, digits;
    CHECK(nt_box_layout_mount(tree,stage,display,&natural,&holder) == NT_RESULT_OK);
    const NtDigitsOptions options = {.foreground={250,250,250,255},.face=NT_DIGITS_SEGMENTS,.text={"12:34",5},
                                     .sampling=NT_SAMPLE_BRAILLE,.stroke=1};
    CHECK(nt_digits_mount(tree,holder,display,&options,&digits) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){40,6}) == NT_RESULT_OK);
    NtNodeGeometry geometry;
    CHECK(nt_tree_geometry(tree,digits,&geometry) == NT_RESULT_OK);
    CHECK(geometry.bounds.size.columns == 19 && geometry.bounds.size.rows == 5);
    unsigned runs = 0;
    bool previous = false;
    for (int32_t x = 0; x < 19; ++x) {
        bool now = false;
        for (int32_t y = 0; y < 5; ++y) now = now || cell(tree,x,y).style.foreground.alpha;
        runs += now && !previous;
        previous = now;
    }
    CHECK(runs == 5);
    nt_tree_destroy(tree);
    puts("segments digits: natural size counts ':' as a slot, five runs of ink");
}

static void backward_pattern(void)
{
    NtTree *tree;
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    NtGlyphPattern pattern = nt_glyph_pattern("abc",100);
    pattern.backward = true;
    NtNodeId rule;
    const NtCellStyle ink = {.foreground={255,255,255,255},.background={0}};
    CHECK(nt_rule_mount(tree,root,display,(NtRuleOptions){.color=ink,.pattern=pattern},&rule) == NT_RESULT_OK);
    CHECK(nt_tree_tick(tree,100,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){3,1}) == NT_RESULT_OK);
    glyph(tree,0,0,"c");
    glyph(tree,1,0,"a");
    pattern.backward = false;
    CHECK(nt_rule_set(tree,rule,(NtRuleOptions){.color=ink,.pattern=pattern}) == NT_RESULT_OK);
    CHECK(nt_tree_tick(tree,100,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){3,1}) == NT_RESULT_OK);
    glyph(tree,0,0,"b");
    nt_tree_destroy(tree);
    puts("backward pattern: travels toward the start");
}

static void wrapping_item(void)
{
    NtTree *tree;
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    const NtNodeId stage = screen(tree,3,2);
    NtControlStyle style = nt_control_style_default();
    style.custom_marks = true;
    style.marks = (NtControlMarks){0};
    style.wrap = NT_WRAP_CLUSTER;
    NtNodeId item;
    CHECK(nt_item_mount(tree,place(tree,stage,0,0,3,2),display,(NtByteView){"abcdef",6},&style,false,&item) ==
          NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){3,2}) == NT_RESULT_OK);
    glyph(tree,0,0,"a");
    glyph(tree,0,1,"d");
    glyph(tree,2,1,"f");
    style.wrap = (NtWrapMode)9;
    CHECK(nt_item_mount(tree,stage,display,(NtByteView){"a",1},&style,false,&item) == NT_RESULT_INVALID_ARGUMENT);

    NtTree *single;
    CHECK(nt_tree_create(NULL,&single) == NT_RESULT_OK);
    style.wrap = NT_WRAP_NONE;
    CHECK(nt_item_mount(single,place(single,screen(single,3,2),0,0,3,2),display,(NtByteView){"abcdef",6},&style,
                        false,&item) == NT_RESULT_OK);
    CHECK(nt_tree_publish(single,(NtCellSize){3,2}) == NT_RESULT_OK);
    glyph(single,0,0,"a");
    glyph(single,0,1,"");
    nt_tree_destroy(single);
    nt_tree_destroy(tree);
    puts("wrapping item: a press label over its rows, one row by default");
}

static void offset_layout(void)
{
    NtTree *tree;
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    const NtNodeId stage = screen(tree,4,2);
    const NtBoxLayout layout = {.kind=NT_BOX_LAYOUT_STACK,.fallback={.columns={.min=4,.max=4,.bounded=true},.rows={.min=3,.max=3,.bounded=true},.grow_columns=false,.grow_rows=false},
                                .offset={-2,-1}};
    NtNodeId shifted;
    CHECK(nt_box_layout_mount(tree,stage,display,&layout,&shifted) == NT_RESULT_OK);
    text(tree,shifted,"abcd\nefgh",(NtRgba){200,200,200,255});
    CHECK(nt_tree_publish(tree,(NtCellSize){4,2}) == NT_RESULT_OK);
    glyph(tree,0,0,"g");
    glyph(tree,1,0,"h");
    glyph(tree,2,0,"");
    const NtBoxLayout away = {.kind=NT_BOX_LAYOUT_STACK,.fallback={.columns={.min=4,.max=4,.bounded=true},.rows={.min=3,.max=3,.bounded=true},.grow_columns=false,.grow_rows=false},
                              .offset={-9,0}};
    CHECK(nt_box_layout_set(tree,shifted,&away) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){4,2}) == NT_RESULT_OK);
    glyph(tree,0,0,"");
    nt_tree_destroy(tree);
    puts("offset layout: a child placed before the content box is clipped to it");
}

/* A host that sleeps until the next update and publishes only pending
 * changes must still see a posted message fade, expire and leave. */
static void status_wakes(void)
{
    NtTree *tree;
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    const NtNodeId stage = screen(tree,20,3);
    NtStatusAreaOptions options = {.text = {.color={200,200,200,255},.alpha=1},.fade_us = 400000};
    NtNodeId area;
    CHECK(nt_status_area_mount(tree,place(tree,stage,0,0,20,3),display,&options,&area) == NT_RESULT_OK);
    CHECK(nt_tree_tick(tree,0,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){20,3}) == NT_RESULT_OK);
    CHECK(!nt_tree_next_update(tree).scheduled);
    const NtStatusMessage message = {.text={"leaving",7},.mode=NT_STATUS_FADE,.duration_us=1000000};
    uint64_t id;
    CHECK(nt_status_post(tree,area,&message,&id) == NT_RESULT_OK);
    CHECK(nt_tree_tick(tree,0,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){20,3}) == NT_RESULT_OK);
    NtTimeUs now = 0;
    unsigned wakes = 0;
    while (nt_tree_next_update(tree).scheduled && wakes < 200) {
        now = nt_tree_next_update(tree).at;
        CHECK(nt_tree_tick(tree,now,NT_MOTION_FULL) == NT_RESULT_OK);
        if (nt_tree_pending(tree) != NT_INVALIDATE_NONE) CHECK(nt_tree_publish(tree,(NtCellSize){20,3}) == NT_RESULT_OK);
        ++wakes;
        if (now >= 500000 && now < 520000) glyph(tree,0,0,"l");
    }
    NtStatusRecord record;
    CHECK(nt_status_record(tree,area,id,&record) == NT_RESULT_OK && record.state == NT_STATUS_EXPIRED);
    CHECK(wakes > 10 && now >= 1000000);
    glyph(tree,0,0,"");
    nt_tree_destroy(tree);
    puts("status wakes: a posted message schedules its own updates until it expires");
}

int main(void)
{
    compositor();
    newest_average();
    line_rules();
    placed_pie();
    block_digits();
    cell_face();
    natural_segments();
    backward_pattern();
    wrapping_item();
    offset_layout();
    status_wakes();
    return 0;
}
