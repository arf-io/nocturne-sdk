#include <nocturne/backdrop.h>
#include <nocturne/layout.h>
#include <nocturne/widgets.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"backdrop view consumer line %d: %s\n",__LINE__,#condition); \
    exit(EXIT_FAILURE); \
} } while (0)

static const NtMountOptions display = {.enabled=true,.focusable=false,.hit_testable=false};

/* A field whose color follows x and the time, and a digit of the time in tenths per cell. */
static NtResult scalar(void *user, const NtBackdropView *view, NtBackdropSample sample, double *out)
{
    (void)user;
    *out = sample.x * 10 + (double)(view->time / 100000);
    return NT_RESULT_OK;
}

static NtResult color(void *user, const NtBackdropView *view, double value, NtRgba *out)
{
    (void)user;
    (void)view;
    *out = (NtRgba){(uint8_t)value,40,90,255};
    return NT_RESULT_OK;
}

static NtResult digit(void *user, const NtBackdropView *view, int32_t x, int32_t y, bool *visible,
                      uint32_t *glyph, NtRgba *ink, double *alpha)
{
    unsigned *calls = user;
    ++*calls;
    *visible = x == 1 && y == 0;
    *glyph = '0' + (uint32_t)(view->time / 100000 % 10);
    *ink = (NtRgba){250,250,250,255};
    *alpha = 1;
    return NT_RESULT_OK;
}

static bool same_cell(const NtFrame *a, NtCellPoint pa, const NtFrame *b, NtCellPoint pb)
{
    NtCellView x, y;
    if (nt_frame_cell(a,pa,&x) != NT_RESULT_OK || nt_frame_cell(b,pb,&y) != NT_RESULT_OK) return false;
    return x.glyph.count == y.glyph.count && (!x.glyph.count || !memcmp(x.glyph.data,y.glyph.data,x.glyph.count)) &&
           !memcmp(&x.style.background,&y.style.background,sizeof(NtRgba)) &&
           (!x.glyph.count || !memcmp(&x.style.foreground,&y.style.foreground,sizeof(NtRgba)));
}

/* The mounted backdrop equals a direct render at the node's size and time. */
static void matches_render(NtTree *tree, const NtBackdropLayer *layers, size_t count, NtTimeUs time)
{
    NtFrame *direct;
    CHECK(nt_frame_create(NULL,(NtCellSize){4,2},&direct) == NT_RESULT_OK);
    const NtBackdropView view = {.size = {4,2}, .time = time, .background = {0,0,0,255}};
    CHECK(nt_backdrop_render(layers,count,&view,direct) == NT_RESULT_OK);
    for (int32_t y = 0; y < 2; ++y)
        for (int32_t x = 0; x < 4; ++x)
            CHECK(same_cell(nt_tree_frame(tree),(NtCellPoint){x + 2,y + 1},direct,(NtCellPoint){x,y}));
    nt_frame_destroy(direct);
}

/* A program's own node over the sky: one letter, the rest of it lets what is beneath through. */
typedef struct Mark { const char *letter; unsigned paints; } Mark;

static NtResult mark_measure(const void *state, NtMeasureContext *context, NtConstraints limits, NtCellSize *out)
{
    (void)state;
    (void)context;
    (void)limits;
    *out = (NtCellSize){8,4};
    return NT_RESULT_OK;
}

static NtResult mark_layout(const void *state, NtLayoutContext *context, NtCellSize assigned)
{
    (void)state;
    (void)context;
    (void)assigned;
    return NT_RESULT_OK;
}

static NtResult mark_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    Mark *mark = (Mark *)state;
    (void)assigned;
    ++mark->paints;
    return nt_paint_glyph(paint,(NtCellPoint){0,0},(NtByteView){mark->letter,1},1,
                          (NtCellStyle){.foreground={255,255,255,255},.background={0}});
}

/* What an application with a sky does each frame: set the backdrop, and name only its own node. The frame is the one
 * every node painted again gives, so the sky is not left as it was. */
static void set_beneath_a_named_node(NtTree *tree, NtNodeId parent, NtNodeId sky, NtBackdropOptions options)
{
    static const NtComponentOps ops = {.measure=mark_measure,.layout=mark_layout,.paint=mark_paint};
    const NtCellSize size = {8,4};
    Mark mark = {.letter = "a"};
    NtNodeId node;
    CHECK(nt_tree_mount(tree,parent,&ops,&mark,display,&node) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,size) == NT_RESULT_OK);
    static const char *const letters[] = {"b", "c", "d", "e"};
    for (size_t frame = 0; frame < 4; ++frame) {
        const unsigned paints = mark.paints;
        mark.letter = letters[frame];
        options.count = 1 + (frame + 1) % 2;     /* With and without the digits. */
        CHECK(nt_backdrop_set(tree,sky,&options) == NT_RESULT_OK);
        CHECK(nt_tree_invalidate(tree,node,NT_INVALIDATE_PAINT) == NT_RESULT_OK);
        CHECK(nt_tree_publish(tree,size) == NT_RESULT_OK && mark.paints == paints + 1);
        char text[32][4] = {{0}};
        NtCellStyle style[32];
        for (int32_t i = 0; i < 32; ++i) {
            NtCellView cell;
            CHECK(nt_frame_cell(nt_tree_frame(tree),(NtCellPoint){i % 8,i / 8},&cell) == NT_RESULT_OK && cell.glyph.count <= 4);
            if (cell.glyph.count) memcpy(text[i],cell.glyph.data,cell.glyph.count);
            style[i] = cell.style;
        }
        CHECK(text[0][0] == letters[frame][0] && (text[8 + 3][0] == '0') == (options.count == 2));
        CHECK(nt_tree_publish(tree,size) == NT_RESULT_OK && mark.paints == paints + 2);
        for (int32_t i = 0; i < 32; ++i) {
            NtCellView cell;
            char whole[4] = {0};
            CHECK(nt_frame_cell(nt_tree_frame(tree),(NtCellPoint){i % 8,i / 8},&cell) == NT_RESULT_OK && cell.glyph.count <= 4);
            if (cell.glyph.count) memcpy(whole,cell.glyph.data,cell.glyph.count);
            CHECK(!memcmp(whole,text[i],4) && !memcmp(&cell.style,&style[i],sizeof style[i]));
        }
    }
    CHECK(nt_tree_remove(tree,node) == NT_RESULT_OK);
}

int main(void)
{
    unsigned calls = 0;
    NtBackdropLayer layers[2] = {{0}};
    layers[0].kind = NT_BACKDROP_LAYER_FIELD;
    layers[0].field = (NtBackdropField){.scalar = scalar, .color = color, .grid = NT_BACKDROP_CELL};
    layers[1].kind = NT_BACKDROP_LAYER_CELLS;
    layers[1].cells = (NtBackdropCells){.cell = digit, .user = &calls};

    NtTree *tree;
    NtNodeId panel, root, place, sky, cover;
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    CHECK(nt_panel_mount(tree,(NtNodeId){0},display,&(NtPanelOptions){.fill={9,9,9,255}},&panel) == NT_RESULT_OK);
    const NtBoxLayout layers_stack = {.kind = NT_BOX_LAYOUT_STACK, .fallback = {.columns={.min=8,.max=8,.bounded=true},.rows={.min=4,.max=4,.bounded=true},.grow_columns=false,.grow_rows=false}};
    CHECK(nt_box_layout_mount(tree,panel,display,&layers_stack,&root) == NT_RESULT_OK);
    const NtBoxLayout at = {.kind = NT_BOX_LAYOUT_STACK, .padding = {.left=2,.top=1,.right=0,.bottom=0}, .fallback = {.columns={.min=4,.max=4,.bounded=true},.rows={.min=2,.max=2,.bounded=true},.grow_columns=false,.grow_rows=false}};
    CHECK(nt_box_layout_mount(tree,root,display,&at,&place) == NT_RESULT_OK);
    NtBackdropOptions options = {.layers=layers,.count=2,.view={.background = {0,0,0,255}},.repaint_us=100000};
    CHECK(nt_backdrop_mount(tree,place,display,&options,&sky) == NT_RESULT_OK);

    CHECK(nt_tree_tick(tree,0,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,4}) == NT_RESULT_OK);
    matches_render(tree,layers,2,0);
    CHECK(calls == 16);              /* Eight cells by the tree, eight by the direct render. */
    NtCellView cell;
    CHECK(nt_frame_cell(nt_tree_frame(tree),(NtCellPoint){3,1},&cell) == NT_RESULT_OK && cell.glyph.data[0] == '0');
    CHECK(nt_frame_cell(nt_tree_frame(tree),(NtCellPoint){0,0},&cell) == NT_RESULT_OK && cell.style.background.red == 9);

    /* The cadence wakes the host, and each frame follows the tree clock. */
    CHECK(nt_tree_next_update(tree).scheduled && nt_tree_next_update(tree).at == 100000);
    CHECK(nt_tree_tick(tree,300000,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_pending(tree) != NT_INVALIDATE_NONE);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,4}) == NT_RESULT_OK);
    matches_render(tree,layers,2,300000);
    CHECK(nt_frame_cell(nt_tree_frame(tree),(NtCellPoint){3,1},&cell) == NT_RESULT_OK && cell.glyph.data[0] == '3');

    /* Reduced motion holds the time at which it began. */
    CHECK(nt_tree_tick(tree,700000,NT_MOTION_REDUCED) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,4}) == NT_RESULT_OK);
    matches_render(tree,layers,2,700000);
    CHECK(nt_tree_tick(tree,900000,NT_MOTION_REDUCED) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,4}) == NT_RESULT_OK);
    CHECK(nt_frame_cell(nt_tree_frame(tree),(NtCellPoint){3,1},&cell) == NT_RESULT_OK && cell.glyph.data[0] == '7');

    /* A later sibling paints over it; set replaces the layers. */
    const NtBoxLayout corner = {.kind = NT_BOX_LAYOUT_STACK, .padding = {.left=2,.top=1,.right=0,.bottom=0}, .fallback = {.columns={.min=1,.max=1,.bounded=true},.rows={.min=1,.max=1,.bounded=true},.grow_columns=false,.grow_rows=false}};
    NtNodeId slot;
    CHECK(nt_box_layout_mount(tree,root,display,&corner,&slot) == NT_RESULT_OK);
    CHECK(nt_panel_mount(tree,slot,display,&(NtPanelOptions){.fill={200,0,0,255}},&cover) == NT_RESULT_OK);
    options.count = 1;
    CHECK(nt_backdrop_set(tree,sky,&options) == NT_RESULT_OK);
    CHECK(nt_tree_tick(tree,1000000,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){8,4}) == NT_RESULT_OK);
    CHECK(nt_frame_cell(nt_tree_frame(tree),(NtCellPoint){3,1},&cell) == NT_RESULT_OK &&
          (!cell.glyph.count || cell.glyph.data[0] == ' '));
    CHECK(nt_frame_cell(nt_tree_frame(tree),(NtCellPoint){2,1},&cell) == NT_RESULT_OK && cell.style.background.red == 200);
    CHECK(nt_frame_cell(nt_tree_frame(tree),(NtCellPoint){4,1},&cell) == NT_RESULT_OK && cell.style.background.red == 20 + 10);

    set_beneath_a_named_node(tree,root,sky,options);

    options.layers = NULL;
    CHECK(nt_backdrop_set(tree,sky,&options) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_backdrop_set(tree,cover,&(NtBackdropOptions){.layers=layers,.count=1,.view={.time=0},.repaint_us=0}) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_backdrop_mount(tree,root,display,NULL,&sky) == NT_RESULT_INVALID_ARGUMENT);
    nt_tree_destroy(tree);
    puts("backdrop view: renders as nt_backdrop_render does, on the tree clock and cadence, held under reduced motion");
    return 0;
}
