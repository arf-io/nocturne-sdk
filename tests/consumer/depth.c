#include <nocturne/canvas.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"depth consumer line %d: %s\n",__LINE__,#condition); \
    exit(EXIT_FAILURE); \
} } while (0)

static const NtRgba night = {10,20,30,255}, red = {200,0,0,255}, blue = {0,0,200,255};

static NtCanvasPixel pixel(const NtCanvas *canvas, int32_t x, int32_t y)
{
    NtCanvasPixel value;
    CHECK(nt_canvas_pixel(canvas,(NtCellPoint){x,y},&value) == NT_RESULT_OK);
    return value;
}

static bool same(NtRgba a, NtRgba b)
{
    return a.red == b.red && a.green == b.green && a.blue == b.blue && a.alpha == b.alpha;
}

static NtResult halfway(void *user, const NtFragmentBlend *fragment, NtRgba *out)
{
    ++*(int *)user;
    *out = (NtRgba){(uint8_t)((fragment->backdrop.red+fragment->source.red)/2),7,7,255};
    return NT_RESULT_OK;
}

static void depth_plane(void)
{
    NtCanvas *canvas;
    CHECK(nt_canvas_create(NULL,(NtCellSize){4,4},&canvas) == NT_RESULT_OK);
    CHECK(nt_canvas_clear(canvas,night) == NT_RESULT_OK);
    double depth;
    bool drawn = true;
    const NtCanvasFragment near = {.sample={1,1},.depth=2,.ink={.color=red,.owner=7},.opacity=0};
    CHECK(nt_canvas_depth(canvas,(NtCellPoint){0,0},&depth) == NT_RESULT_WRONG_PHASE);
    CHECK(nt_canvas_fragment(canvas,NULL,near,&drawn) == NT_RESULT_WRONG_PHASE);
    CHECK(nt_canvas_depth_clear(canvas,100) == NT_RESULT_OK);
    CHECK(nt_canvas_depth(canvas,(NtCellPoint){1,1},&depth) == NT_RESULT_OK && depth == 100);
    CHECK(nt_canvas_depth(canvas,(NtCellPoint){4,0},&depth) == NT_RESULT_OUT_OF_RANGE);

    /* The zero rule: nearer is smaller, opaque, depth always written. */
    CHECK(nt_canvas_fragment(canvas,NULL,near,&drawn) == NT_RESULT_OK && drawn);
    CHECK(same(pixel(canvas,1,1).color,red) && pixel(canvas,1,1).covered && pixel(canvas,1,1).owner == 7);
    CHECK(nt_canvas_depth(canvas,(NtCellPoint){1,1},&depth) == NT_RESULT_OK && depth == 2);
    const NtCanvasFragment far = {.sample={1,1},.depth=5,.ink={.color=blue},.opacity=0};
    CHECK(nt_canvas_fragment(canvas,NULL,far,&drawn) == NT_RESULT_OK && !drawn);
    CHECK(same(pixel(canvas,1,1).color,red));
    const NtCanvasFragment tie = {.sample={1,1},.depth=2,.ink={.color=blue},.opacity=0};
    CHECK(nt_canvas_fragment(canvas,NULL,tie,&drawn) == NT_RESULT_OK && !drawn);
    const NtDepthRule or_equal = {.compare=NT_DEPTH_LESS_EQUAL};
    CHECK(nt_canvas_fragment(canvas,&or_equal,tie,&drawn) == NT_RESULT_OK && drawn);
    CHECK(same(pixel(canvas,1,1).color,blue));
    const NtCanvasFragment outside = {.sample={9,9},.depth=1,.ink={.color=red},.opacity=0};
    CHECK(nt_canvas_fragment(canvas,NULL,outside,&drawn) == NT_RESULT_OK && !drawn);

    /* Larger is nearer, integer mix, depth kept under a translucent layer. */
    CHECK(nt_canvas_clear(canvas,night) == NT_RESULT_OK && nt_canvas_depth_clear(canvas,0) == NT_RESULT_OK);
    const NtDepthRule glass = {.compare=NT_DEPTH_GREATER_EQUAL,.mix=NT_MIX_RATIO_FLOOR,
        .opacity_scale=1000,.write_threshold=900};
    const NtCanvasFragment wall = {.sample={2,2},.depth=10,.ink={.color=red},.opacity=1000};
    CHECK(nt_canvas_fragment(canvas,&glass,wall,&drawn) == NT_RESULT_OK && drawn);
    const NtCanvasFragment pane = {.sample={2,2},.depth=20,.ink={.color=blue},.opacity=333};
    CHECK(nt_canvas_fragment(canvas,&glass,pane,&drawn) == NT_RESULT_OK && drawn);
    /* 200*667/1000 = 133.4 and 200*333/1000 = 66.6, both rounded down. */
    CHECK(same(pixel(canvas,2,2).color,(NtRgba){133,0,66,255}));
    CHECK(nt_canvas_depth(canvas,(NtCellPoint){2,2},&depth) == NT_RESULT_OK && depth == 10);
    const NtCanvasFragment between = {.sample={2,2},.depth=15,.ink={.color=red},.opacity=1000};
    CHECK(nt_canvas_fragment(canvas,&glass,between,&drawn) == NT_RESULT_OK && drawn);
    CHECK(nt_canvas_depth(canvas,(NtCellPoint){2,2},&depth) == NT_RESULT_OK && depth == 15);
    const NtCanvasFragment nothing = {.sample={2,2},.depth=30,.ink={.color=blue},.opacity=0};
    CHECK(nt_canvas_fragment(canvas,&glass,nothing,&drawn) == NT_RESULT_OK && !drawn);
    NtDepthRule nearest = glass;
    nearest.mix = NT_MIX_RATIO_NEAREST;
    CHECK(nt_canvas_clear(canvas,night) == NT_RESULT_OK && nt_canvas_depth_clear(canvas,0) == NT_RESULT_OK);
    CHECK(nt_canvas_fragment(canvas,&nearest,wall,NULL) == NT_RESULT_OK);
    CHECK(nt_canvas_fragment(canvas,&nearest,pane,NULL) == NT_RESULT_OK);
    CHECK(same(pixel(canvas,2,2).color,(NtRgba){133,0,67,255}));

    /* Stock compositing scales the ink alpha by the opacity ratio. */
    CHECK(nt_canvas_clear(canvas,(NtRgba){0,0,0,255}) == NT_RESULT_OK && nt_canvas_depth_clear(canvas,9) == NT_RESULT_OK);
    const NtCompositeOptions encoded = {.space=NT_COLOR_SRGB};
    const NtDepthRule half = {.opacity_scale=2};
    const NtCanvasFragment veil = {.sample={0,0},.depth=1,.ink={.color={255,255,255,255},.composite=&encoded},.opacity=1};
    CHECK(nt_canvas_fragment(canvas,&half,veil,&drawn) == NT_RESULT_OK && drawn);
    const NtRgba mixed = pixel(canvas,0,0).color;
    CHECK(mixed.red >= 127 && mixed.red <= 129 && mixed.alpha == 255);

    /* A blend callback replaces the mix. */
    int calls = 0;
    const NtDepthRule custom = {.compare=NT_DEPTH_ALWAYS,.blend=halfway,.user=&calls};
    const NtCanvasFragment any = {.sample={3,3},.depth=-4,.ink={.color={100,0,0,255}},.opacity=0};
    CHECK(nt_canvas_fragment(canvas,&custom,any,&drawn) == NT_RESULT_OK && drawn && calls == 1);
    CHECK(same(pixel(canvas,3,3).color,(NtRgba){50,7,7,255}));

    const NtDepthRule bad = {.compare=(NtDepthCompare)9};
    CHECK(nt_canvas_fragment(canvas,&bad,any,NULL) == NT_RESULT_INVALID_ARGUMENT);
    const NtCanvasFragment over = {.sample={0,0},.depth=1,.ink={.color=red},.opacity=3};
    CHECK(nt_canvas_fragment(canvas,&half,over,NULL) == NT_RESULT_INVALID_ARGUMENT);
    nt_canvas_destroy(canvas);
}

static void coverage_and_average(void)
{
    NtCanvas *canvas;
    CHECK(nt_canvas_create(NULL,(NtCellSize){4,4},&canvas) == NT_RESULT_OK);
    CHECK(nt_canvas_clear(canvas,night) == NT_RESULT_OK && nt_canvas_depth_clear(canvas,0) == NT_RESULT_OK);
    const NtDepthRule rule = {.compare=NT_DEPTH_ALWAYS};
    /* Cell 0: one red and one background-colored sample. Cell 1: 10 and 13 red. */
    CHECK(nt_canvas_fragment(canvas,&rule,(NtCanvasFragment){.sample={0,0},.depth=1,.ink={.color=red},.opacity=0},NULL) == NT_RESULT_OK);
    CHECK(nt_canvas_fragment(canvas,&rule,(NtCanvasFragment){.sample={1,0},.depth=1,.ink={.color=night},.opacity=0},NULL) == NT_RESULT_OK);
    CHECK(nt_canvas_fragment(canvas,&rule,(NtCanvasFragment){.sample={2,0},.depth=1,.ink={.color={10,0,0,255}},.opacity=0},NULL) == NT_RESULT_OK);
    CHECK(nt_canvas_fragment(canvas,&rule,(NtCanvasFragment){.sample={3,0},.depth=1,.ink={.color={13,0,0,255}},.opacity=0},NULL) == NT_RESULT_OK);
    NtSampledCell cell;
    const NtCanvasRender geometric = {.sample={.mode=NT_SAMPLE_BRAILLE,.average=NT_AVERAGE_SRGB_FLOOR},.coverage=NT_COVERAGE_GEOMETRIC};
    const NtCanvasRender contrast = {.sample={.mode=NT_SAMPLE_BRAILLE,.average=NT_AVERAGE_SRGB_FLOOR},.coverage=NT_COVERAGE_CONTRAST};
    CHECK(nt_canvas_cell(canvas,(NtCellPoint){0,0},geometric,&cell) == NT_RESULT_OK);
    CHECK(!memcmp(cell.glyph,"\xe2\xa0\x89",3));                       /* dots 1 and 4 */
    CHECK(nt_canvas_cell(canvas,(NtCellPoint){0,0},contrast,&cell) == NT_RESULT_OK);
    CHECK(!memcmp(cell.glyph,"\xe2\xa0\x81",3) && same(cell.style.foreground,red));
    CHECK(same(cell.style.background,night));
    CHECK(nt_canvas_cell(canvas,(NtCellPoint){1,0},contrast,&cell) == NT_RESULT_OK);
    CHECK(cell.style.foreground.red == 11);                            /* (10+13)/2 rounded down */
    NtCanvasRender rounded = contrast;
    rounded.sample.average = NT_AVERAGE_SRGB;
    CHECK(nt_canvas_cell(canvas,(NtCellPoint){1,0},rounded,&cell) == NT_RESULT_OK);
    CHECK(cell.style.foreground.red == 12);
    CHECK(nt_canvas_cell(canvas,(NtCellPoint){2,0},contrast,&cell) == NT_RESULT_OUT_OF_RANGE);
    NtCanvasRender bad = contrast;
    bad.coverage = (NtCanvasCoverage)5;
    CHECK(nt_canvas_cell(canvas,(NtCellPoint){0,0},bad,&cell) == NT_RESULT_INVALID_ARGUMENT);

    NtFrame *frame = NULL;
    CHECK(nt_canvas_render_with(canvas,contrast,NULL,&frame) == NT_RESULT_OK);
    NtCellView view;
    CHECK(nt_frame_cell(frame,(NtCellPoint){0,0},&view) == NT_RESULT_OK);
    CHECK(view.glyph.count == 3 && !memcmp(view.glyph.data,"\xe2\xa0\x81",3));
    nt_frame_destroy(frame);
    nt_canvas_destroy(canvas);
}

/* An empty canvas has a depth plane once it is cleared, and skips every fragment. */
static void empty_canvas(void)
{
    NtCanvas *canvas;
    CHECK(nt_canvas_create(NULL,(NtCellSize){0,4},&canvas) == NT_RESULT_OK);
    bool drawn = true;
    const NtCanvasFragment fragment = {.sample={0,0},.depth=1,.ink={.color=red},.opacity=0};
    CHECK(nt_canvas_fragment(canvas,NULL,fragment,&drawn) == NT_RESULT_WRONG_PHASE);
    CHECK(nt_canvas_depth_clear(canvas,5) == NT_RESULT_OK);
    CHECK(nt_canvas_fragment(canvas,NULL,fragment,&drawn) == NT_RESULT_OK && !drawn);
    double depth;
    CHECK(nt_canvas_depth(canvas,(NtCellPoint){0,0},&depth) == NT_RESULT_OUT_OF_RANGE);
    nt_canvas_destroy(canvas);
}

int main(void)
{
    empty_canvas();
    depth_plane();
    coverage_and_average();
    return 0;
}
