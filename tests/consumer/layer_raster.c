#include <nocturne/component.h>
#include <nocturne/frame.h>
#include <nocturne/layer_raster.h>

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#c); ++failures; } } while (0)

static NtLayerFragment at(int x, int y, double depth, NtRgba color, double alpha, uint32_t owner, NtSamplingMode mode)
{
    return (NtLayerFragment){.sample={x,y},.depth=depth,.color=color,.alpha=alpha,.tag={.owner=owner,.role=NT_LAYER_FILL,.priority=0,.sampling=mode}};
}

static NtResult put(NtLayerRaster *r, NtLayerFragment f) { return nt_layer_raster_fragment(r,&f); }

static uint32_t rgb(NtRgba c) { return (uint32_t)c.red<<16 | (uint32_t)c.green<<8 | c.blue; }

static void ordering(void)
{
    NtLayerRaster *r = NULL;
    const NtLayerRasterOptions o = {.cells={1,1},.sampling=NT_SAMPLE_HALF_BLOCK};
    CHECK(nt_layer_raster_create(NULL,&o,&r) == NT_RESULT_OK);
    CHECK(nt_layer_raster_clear(r,(NtRgba){0,0,0,255}) == NT_RESULT_OK);
    /* Arrival order does not matter: nearer red at half alpha over farther white. */
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 2; ++x) {
            CHECK(put(r,at(x,y,1,(NtRgba){200,0,0,255},.5,7,NT_SAMPLE_HALF_BLOCK)) == NT_RESULT_OK);
            CHECK(put(r,at(x,y,9,(NtRgba){255,255,255,255},1,8,NT_SAMPLE_HALF_BLOCK)) == NT_RESULT_OK);
            /* A duplicate of the same owner and color does not blend twice. */
            CHECK(put(r,at(x,y,1.001,(NtRgba){200,0,0,255},.25,7,NT_SAMPLE_HALF_BLOCK)) == NT_RESULT_OK);
        }
    NtSampledCell cell;
    CHECK(nt_layer_raster_cell(r,(NtCellPoint){0,0},&cell) == NT_RESULT_OK);
    CHECK(!strcmp(cell.glyph,"\xe2\x96\x80"));
    /* Alpha is stored in 65535ths: .5 becomes 32768 / 65535, so the
     * halfway mix 227.5 lands just below the rounding point at 227. */
    CHECK(rgb(cell.style.foreground) == 0xe37f7f);
    CHECK(rgb(cell.style.background) == 0);
    CHECK(cell.owner == 7);
    NtFrame *frame = NULL;
    CHECK(nt_layer_raster_frame(r,NULL,&frame) == NT_RESULT_OK && frame);
    nt_frame_destroy(frame);
    nt_layer_raster_destroy(r);
}

static void ownership(void)
{
    NtLayerRaster *r = NULL;
    const NtLayerRasterOptions o = {.cells={1,1},.sampling=NT_SAMPLE_BRAILLE};
    CHECK(nt_layer_raster_create(NULL,&o,&r) == NT_RESULT_OK);
    CHECK(nt_layer_raster_clear(r,(NtRgba){10,10,10,255}) == NT_RESULT_OK);
    /* A far body fills the cell; a nearer object covers the left column only. */
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 2; ++x)
            put(r,at(x,y,5,(NtRgba){0,0,250,255},1,2,NT_SAMPLE_BRAILLE));
        put(r,at(0,y,2,(NtRgba){250,0,0,255},1,3,NT_SAMPLE_BRAILLE));
    }
    NtSampledCell cell;
    CHECK(nt_layer_raster_cell(r,(NtCellPoint){0,0},&cell) == NT_RESULT_OK);
    CHECK(cell.owner == 3);
    CHECK(!strcmp(cell.glyph,"\xe2\xa1\x87"));          /* Dots 1, 2, 3 and 7: U+2847. */
    CHECK(rgb(cell.style.foreground) == 0xfa0000);
    CHECK(rgb(cell.style.background) == 0x0000fa);       /* Blue behind the owner and in its gaps. */
    /* A higher priority wins over a nearer owner. */
    NtLayerFragment top = at(1,0,3,(NtRgba){0,250,0,255},1,4,NT_SAMPLE_BRAILLE);
    top.tag.priority = 1;
    CHECK(nt_layer_raster_fragment(r,&top) == NT_RESULT_OK);
    CHECK(nt_layer_raster_cell(r,(NtCellPoint){0,0},&cell) == NT_RESULT_OK && cell.owner == 4);
    nt_layer_raster_destroy(r);
}

static void geometry(void)
{
    NtLayerRaster *r = NULL;
    const NtLayerRasterOptions o = {.cells={4,2},.sampling=NT_SAMPLE_BRAILLE};
    CHECK(nt_layer_raster_create(NULL,&o,&r) == NT_RESULT_OK);
    CHECK(nt_layer_raster_clear(r,(NtRgba){0,0,0,255}) == NT_RESULT_OK);
    const NtLayerCamera view = {.position={0,0,10},.right={1,0,0},.up={0,1,0},.forward={0,0,-1},
                              .center={4,4},.scale=1,.near_plane=.15,.far_plane=500,.orthographic=true};
    const NtVec3 tri[3] = {{-4,4,0},{4,4,0},{-4,-4,0}};
    const NtLayerInk ink = {.color={255,255,255,255},.alpha=1,.tag={.owner=1,.role=NT_LAYER_FILL,.priority=0,.sampling=NT_SAMPLE_BRAILLE}};
    CHECK(nt_layer_raster_triangle(r,&view,tri,ink) == NT_RESULT_OK);
    NtSampledCell cell;
    CHECK(nt_layer_raster_cell(r,(NtCellPoint){0,0},&cell) == NT_RESULT_OK && !strcmp(cell.glyph,"\xe2\xa3\xbf"));
    CHECK(nt_layer_raster_cell(r,(NtCellPoint){3,1},&cell) == NT_RESULT_OK && cell.owner == 0);
    const NtVec3 behind[3] = {{-4,4,20},{4,4,20},{-4,-4,20}};
    CHECK(nt_layer_raster_triangle(r,&view,behind,ink) == NT_RESULT_OK);   /* Behind the camera: clipped away. */
    CHECK(nt_layer_raster_line(r,&view,(NtVec3){-4,-3,1},(NtVec3){4,-3,1},ink) == NT_RESULT_OK);
    CHECK(nt_layer_raster_cell(r,(NtCellPoint){3,1},&cell) == NT_RESULT_OK && cell.owner == 1);
    CHECK(nt_layer_raster_triangle(r,NULL,tri,ink) == NT_RESULT_INVALID_ARGUMENT);
    const NtLayerRasterOptions bad = {.cells={1,1},.layers=65};
    NtLayerRaster *none = NULL;
    CHECK(nt_layer_raster_create(NULL,&bad,&none) == NT_RESULT_OUT_OF_RANGE && !none);
    nt_layer_raster_destroy(r);
}

/* Picking reads the nearest stored fragment, quantized by depth_scale. */
static void nearest(void)
{
    NtLayerRaster *r = NULL;
    const NtLayerRasterOptions o = {.cells={2,1}};
    CHECK(nt_layer_raster_create(NULL,&o,&r) == NT_RESULT_OK);
    bool found = true;
    double depth = -1;
    NtLayerTag tag = {0};
    CHECK(nt_layer_raster_nearest(r,(NtCellPoint){1,1},&found,&depth,&tag) == NT_RESULT_OK && !found && depth == -1);
    CHECK(put(r,at(1,1,7.25,(NtRgba){9,9,9,255},.5,4,NT_SAMPLE_BRAILLE)) == NT_RESULT_OK);
    CHECK(put(r,at(1,1,3.0004,(NtRgba){9,9,9,255},.5,5,NT_SAMPLE_HALF_BLOCK)) == NT_RESULT_OK);
    CHECK(nt_layer_raster_nearest(r,(NtCellPoint){1,1},&found,&depth,&tag) == NT_RESULT_OK && found);
    CHECK(depth == 3072/1024.0 && tag.owner == 5 && tag.sampling == NT_SAMPLE_HALF_BLOCK);
    CHECK(nt_layer_raster_nearest(r,(NtCellPoint){4,0},&found,&depth,NULL) == NT_RESULT_OUT_OF_RANGE);
    CHECK(nt_layer_raster_nearest(r,(NtCellPoint){0,0},NULL,&depth,NULL) == NT_RESULT_INVALID_ARGUMENT);
    nt_layer_raster_destroy(r);
}

/* A replacement cell rule sees every kept fragment and the background. */
static NtResult count_rule(void *user, const NtLayerResolveCell *cell, NtSampledCell *out)
{
    size_t *seen = user;
    for (int k = 0; k < 8; ++k) seen[k] = cell->samples[k].count;
    const NtLayerSampleView *s = &cell->samples[0];
    *out = (NtSampledCell){.glyph={'0'+(char)s->count,0},.glyph_size=1,.style={.foreground=s->count ? s->fragments[0].color : s->background,.background=s->background},
                           .owner=s->count ? s->fragments[0].tag.owner : 0};
    return NT_RESULT_OK;
}

static NtResult failing_rule(void *user, const NtLayerResolveCell *cell, NtSampledCell *out)
{
    (void)user; (void)cell; (void)out;
    return NT_RESULT_INVALID_ARGUMENT;
}

static void custom_resolve(void)
{
    NtLayerRaster *r = NULL;
    const NtLayerRasterOptions o = {.cells={1,1},.layers=4,.kept_layers=2,.sampling=NT_SAMPLE_BRAILLE};
    CHECK(nt_layer_raster_create(NULL,&o,&r) == NT_RESULT_OK);
    CHECK(nt_layer_raster_clear(r,(NtRgba){9,9,9,255}) == NT_RESULT_OK);
    for (uint32_t k = 0; k < 3; ++k) {
        const NtLayerFragment f = at(0,0,1+k,(NtRgba){(uint8_t)(10*k),0,0,255},.5,7+k,NT_SAMPLE_BRAILLE);
        CHECK(nt_layer_raster_fragment(r,&f) == NT_RESULT_OK);
    }
    NtRgba under;
    CHECK(nt_layer_raster_background(r,(NtCellPoint){1,2},(NtRgba){1,2,3,255}) == NT_RESULT_OK);
    CHECK(nt_layer_raster_background_at(r,(NtCellPoint){1,2},&under) == NT_RESULT_OK && under.red == 1 && under.blue == 3);
    CHECK(nt_layer_raster_background_at(r,(NtCellPoint){2,0},&under) == NT_RESULT_OUT_OF_RANGE);
    size_t seen[8] = {0};
    NtSampledCell cell;
    CHECK(nt_layer_raster_cell_with(r,(NtCellPoint){0,0},count_rule,seen,&cell) == NT_RESULT_OK);
    CHECK(seen[0] == 2 && seen[1] == 0 && !strcmp(cell.glyph,"2") && cell.owner == 7);
    CHECK(cell.style.background.red == 9 && cell.style.foreground.red == 0);
    NtFrame *frame = NULL;
    CHECK(nt_layer_raster_frame_with(r,failing_rule,NULL,NULL,&frame) == NT_RESULT_CALLBACK_FAILED && !frame);
    CHECK(nt_layer_raster_frame_with(r,count_rule,seen,NULL,&frame) == NT_RESULT_OK && frame);
    nt_frame_destroy(frame);
    nt_layer_raster_destroy(r);
}

/* A raster painted by a component lands at its origin, clipped to the
 * component, cell for cell as the raster's own frame. */
static NtResult leaf_measure(const void *state, NtMeasureContext *m, NtConstraints bounds, NtCellSize *out)
{
    (void)state; (void)m;
    *out = (NtCellSize){bounds.columns.max,bounds.rows.max};
    return NT_RESULT_OK;
}
static NtResult leaf_layout(const void *state, NtLayoutContext *l, NtCellSize area)
{
    (void)state; (void)l; (void)area;
    return NT_RESULT_OK;
}
static NtResult leaf_paint(const void *state, NtPaintContext *paint, NtCellSize size)
{
    (void)size;
    return nt_layer_raster_paint(state,paint,(NtCellPoint){2,1},NULL,NULL);
}

static void painted(void)
{
    NtLayerRaster *r = NULL;
    const NtLayerRasterOptions o = {.cells={4,2},.sampling=NT_SAMPLE_BRAILLE};
    CHECK(nt_layer_raster_create(NULL,&o,&r) == NT_RESULT_OK);
    CHECK(nt_layer_raster_clear(r,(NtRgba){10,20,30,255}) == NT_RESULT_OK);
    for (int k = 0; k < 8*8; k += 3)
        CHECK(put(r,at(k%8,k/8,1+k%5,(NtRgba){200,(uint8_t)(k*3),90,255},.75,1+k%3,
                       k%2 ? NT_SAMPLE_BRAILLE : NT_SAMPLE_HALF_BLOCK)) == NT_RESULT_OK);
    NtFrame *expected = NULL;
    CHECK(nt_layer_raster_frame(r,NULL,&expected) == NT_RESULT_OK);
    NtTree *tree = NULL;
    static const NtComponentOps ops = {.measure=leaf_measure,.layout=leaf_layout,.update=NULL,.paint=leaf_paint,.event=NULL,.dispose=NULL};
    NtNodeId leaf;
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    CHECK(nt_tree_mount(tree,(NtNodeId){0},&ops,r,(NtMountOptions){.enabled=true,.focusable=false,.hit_testable=false},&leaf) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){5,3}) == NT_RESULT_OK);
    const NtFrame *frame = nt_tree_frame(tree);
    /* Columns 2 to 4 of rows 1 to 2 hold raster cells 0 to 2 of row 0 to 1;
     * raster column 3 falls outside the component. */
    for (int32_t y = 1; y < 3; ++y)
        for (int32_t x = 2; x < 5; ++x) {
            NtCellView a, b;
            CHECK(nt_frame_cell(frame,(NtCellPoint){x,y},&a) == NT_RESULT_OK);
            CHECK(nt_frame_cell(expected,(NtCellPoint){x-2,y-1},&b) == NT_RESULT_OK);
            CHECK(a.glyph.count == b.glyph.count && !memcmp(a.glyph.data,b.glyph.data,a.glyph.count));
            CHECK(rgb(a.style.foreground) == rgb(b.style.foreground) && rgb(a.style.background) == rgb(b.style.background));
        }
    NtCellView outside;
    CHECK(nt_frame_cell(frame,(NtCellPoint){1,1},&outside) == NT_RESULT_OK && rgb(outside.style.background) != 0x0a141e);
    CHECK(nt_layer_raster_paint(NULL,NULL,(NtCellPoint){0,0},NULL,NULL) == NT_RESULT_INVALID_ARGUMENT);
    nt_tree_destroy(tree);
    nt_frame_destroy(expected);
    nt_layer_raster_destroy(r);
}

static void projection(void)
{
    const NtLayerCamera view = {.position={0,0,10},.right={1,0,0},.up={0,1,0},.forward={0,0,-1},.center={8,4},
                              .focal=2,.scale=3,.near_plane=.5,.far_plane=20};
    bool visible = false;
    NtPoint p;
    double z;
    CHECK(nt_layer_camera_project(&view,(NtVec3){1,2,6},&visible,&p,&z) == NT_RESULT_OK);
    CHECK(visible && p.x == 8.5 && p.y == 3 && z == 4);
    NtLayerCamera flat = view;
    flat.orthographic = true;
    CHECK(nt_layer_camera_project(&flat,(NtVec3){1,2,6},&visible,&p,&z) == NT_RESULT_OK && p.x == 11 && p.y == -2);
    CHECK(nt_layer_camera_project(&view,(NtVec3){0,0,11},&visible,&p,&z) == NT_RESULT_OK && !visible);
}

int main(void)
{
    projection();
    painted();
    custom_resolve();
    ordering();
    ownership();
    geometry();
    nearest();
    if (failures) fprintf(stderr,"%d failures\n",failures);
    return failures != 0;
}
