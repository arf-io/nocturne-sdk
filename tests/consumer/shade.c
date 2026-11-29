#include <nocturne/shade.h>
#include <nocturne/widgets.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"shade consumer line %d: %s\n",__LINE__,#condition); \
    exit(EXIT_FAILURE); \
} } while (0)

#define RGB(v) ((NtRgba){(uint8_t)((v) >> 16), (uint8_t)((v) >> 8), (uint8_t)(v), 255})

static NtCellView at(const NtFrame *frame, int32_t x, int32_t y)
{
    NtCellView view;
    CHECK(nt_frame_cell(frame,(NtCellPoint){x,y},&view) == NT_RESULT_OK);
    return view;
}

static bool same(NtRgba a, NtRgba b)
{
    return a.red == b.red && a.green == b.green && a.blue == b.blue && a.alpha == b.alpha;
}

static NtFrame *letters(void)
{
    NtFrame *frame;
    CHECK(nt_frame_create(NULL,(NtCellSize){10,4},&frame) == NT_RESULT_OK);
    for (int32_t y = 0; y < 4; ++y)
        for (int32_t x = 0; x < 10; ++x) {
            const char g = (char)('a'+x);
            CHECK(nt_frame_set_glyph(frame,(NtCellPoint){x,y},(NtByteView){&g,1},1,
                                     (NtCellStyle){.foreground=RGB(0xc0c0c0u),.background=RGB(0x204060u)},0) == NT_RESULT_OK);
        }
    return frame;
}

/* Halve the background beneath, keep the glyph, and record what was seen. */
typedef struct Dim { int calls; NtCellPoint last; NtCellSize size; NtTimeUs now; } Dim;
static NtResult dim(void *context, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    Dim *d = context;
    d->calls++;
    d->last = sample->position;
    d->size = sample->size;
    d->now = sample->now;
    /* The view-local cell and the paint mix's stock rules. */
    CHECK(sample->cell.x == sample->position.x+1 && sample->cell.y == sample->position.y && sample->rules &&
          !sample->rules->rounding && !sample->rules->flatten);
    if (sample->position.x == 0 && sample->position.y == 0) { *keep = false; return NT_RESULT_OK; }
    CHECK(sample->below.glyph.count == 1 && same(out->style.background,sample->below.style.background));
    const NtRgba b = sample->below.style.background;
    out->style.background = (NtRgba){(uint8_t)(b.red/2),(uint8_t)(b.green/2),(uint8_t)(b.blue/2),255};
    return NT_RESULT_OK;
}

static void region(void)
{
    NtFrame *frame = letters();
    NtSurfaceView root, child;
    CHECK(nt_surface_root(frame,&root) == NT_RESULT_OK);
    CHECK(nt_surface_child(&root,(NtCellRect){{2,1},{8,3}},NULL,&child) == NT_RESULT_OK);
    Dim d = {0};
    CHECK(nt_surface_shade(&child,(NtCellRect){{1,0},{3,2}},42,NT_MOTION_FULL,dim,&d,5) == NT_RESULT_OK);
    CHECK(d.calls == 6 && d.last.x == 2 && d.last.y == 1 && d.size.columns == 3 && d.size.rows == 2 && d.now == 42);
    CHECK(same(at(frame,3,1).style.background,RGB(0x204060u)));     /* keep cleared at (0,0) */
    CHECK(same(at(frame,4,1).style.background,RGB(0x102030u)) && at(frame,4,1).glyph.data[0] == 'e');
    CHECK(same(at(frame,5,2).style.background,RGB(0x102030u)));
    CHECK(same(at(frame,6,1).style.background,RGB(0x204060u)));     /* outside the region */
    CHECK(same(at(frame,5,3).style.background,RGB(0x204060u)));
    CHECK(at(frame,4,1).owner == 5);
    nt_frame_destroy(frame);
}

/* Replace with a wide glyph; at the right edge only the background lands. */
static NtResult wide(void *context, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    (void)context; (void)keep;
    if (sample->position.x % 2) return NT_RESULT_OK;
    *out = (NtShadeCell){.glyph={"\xe6\xbc\xa2",3},.columns=2,.style={.foreground=RGB(0xffffffu),.background=RGB(0x000000u)}};
    return NT_RESULT_OK;
}

static NtResult failing(void *context, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    (void)context; (void)keep;
    out->style.background = RGB(0xff0000u);
    return sample->position.x == 2 ? NT_RESULT_INVALID_ARGUMENT : NT_RESULT_OK;
}

static void glyphs_and_atomicity(void)
{
    NtFrame *frame = letters();
    NtSurfaceView root;
    CHECK(nt_surface_root(frame,&root) == NT_RESULT_OK);
    CHECK(nt_surface_shade(&root,(NtCellRect){{0,0},{3,1}},0,NT_MOTION_FULL,wide,NULL,0) == NT_RESULT_OK);
    NtCellView lead = at(frame,0,0);
    CHECK(lead.glyph.count == 3 && lead.glyph_columns == 2);
    CHECK(at(frame,2,0).glyph.count == 0 && same(at(frame,2,0).style.background,RGB(0x000000u)));
    CHECK(at(frame,3,0).glyph.data[0] == 'd');

    CHECK(nt_surface_shade(&root,(NtCellRect){{0,2},{5,1}},0,NT_MOTION_FULL,failing,NULL,0) ==
          NT_RESULT_INVALID_ARGUMENT);
    CHECK(same(at(frame,0,2).style.background,RGB(0x204060u)));
    CHECK(nt_surface_shade(&root,(NtCellRect){{0,2},{5,1}},0,NT_MOTION_FULL,NULL,NULL,0) ==
          NT_RESULT_INVALID_ARGUMENT);
    nt_frame_destroy(frame);
}

/* A panel background sees what is beneath the panel and draws under the frame. */
static NtResult tint(void *context, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    int *calls = context;
    (void)keep;
    ++*calls;
    const NtRgba b = sample->below.style.background;
    out->style.background = (NtRgba){b.red,(uint8_t)(b.green+0x10),b.blue,255};
    return NT_RESULT_OK;
}

static void panel_background(void)
{
    int calls = 0;
    NtTree *tree;
    NtNodeId back, glass;
    const NtPanelOptions under = {.fill=RGB(0x300000u)};
    NtPanelOptions over = {.framed=true,.border={.foreground=RGB(0xffffffu),.background=RGB(0x000000u)},
                           .background={.shade=tint,.context=&calls},.title_inset=2,
                           .title={.text={"AB",2},.style={.width={.ambiguous=NT_WIDTH_ONE,.emoji=NT_WIDTH_TWO},.tab_stop=4,
                                                          .color={.foreground=RGB(0xffffffu),.background={0}}}}};
    CHECK(nt_tree_create(NULL,&tree) == NT_RESULT_OK);
    CHECK(nt_panel_mount(tree,(NtNodeId){0},(NtMountOptions){.enabled=true,.focusable=false,.hit_testable=false},&under,&back) == NT_RESULT_OK);
    CHECK(nt_panel_mount(tree,back,(NtMountOptions){.enabled=true,.focusable=false,.hit_testable=false},&over,&glass) == NT_RESULT_OK);
    CHECK(nt_tree_tick(tree,0,NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nt_tree_publish(tree,(NtCellSize){6,4}) == NT_RESULT_OK);
    const NtFrame *frame = nt_tree_frame(tree);
    CHECK(calls == 24);
    CHECK(same(at(frame,2,2).style.background,RGB(0x301000u)));
    CHECK(at(frame,0,0).glyph.count == 3);                           /* The frame is drawn on top. */
    CHECK(at(frame,1,0).glyph.count == 3 && at(frame,2,0).glyph.data[0] == 'A');   /* Title inset. */
    nt_tree_destroy(tree);
}

/* Color encodes the sample position; level is the fractional x. */
static NtResult field(void *context, const NtSubcellQuery *q, NtRgba *color, double *level)
{
    (void)context;
    CHECK(q->size.columns == 4 && q->size.rows == 2);
    *color = (NtRgba){(uint8_t)(int)(q->position.x*100),(uint8_t)(int)(q->position.y*100),0,255};
    *level = q->position.x-(int)q->position.x;
    return NT_RESULT_OK;
}

static void subcells(void)
{
    NtFrame *frame = letters();
    NtSurfaceView root;
    CHECK(nt_surface_root(frame,&root) == NT_RESULT_OK);
    NtSubcellPaint paint = {.layout=NT_SUBCELL_UPPER_LOWER,.sample=field,.ink=RGB(0x111111u),.paper=RGB(0x222222u)};
    CHECK(nt_surface_shade(&root,(NtCellRect){{2,1},{4,2}},0,NT_MOTION_FULL,nt_shade_subcells,&paint,0) == NT_RESULT_OK);
    NtCellView c = at(frame,3,2);                                   /* Region cell (1,1). */
    CHECK(c.glyph.count == 3 && !memcmp(c.glyph.data,"\xe2\x96\x80",3));
    CHECK(same(c.style.foreground,((NtRgba){150,125,0,255})) && same(c.style.background,((NtRgba){150,175,0,255})));
    paint.layout = NT_SUBCELL_LEFT_RIGHT;
    CHECK(nt_surface_shade(&root,(NtCellRect){{2,1},{4,2}},0,NT_MOTION_FULL,nt_shade_subcells,&paint,0) == NT_RESULT_OK);
    c = at(frame,3,2);
    CHECK(!memcmp(c.glyph.data,"\xe2\x96\x8c",3) && c.style.foreground.red == 125 && c.style.background.red == 175);
    paint.layout = NT_SUBCELL_CELL;
    CHECK(nt_surface_shade(&root,(NtCellRect){{2,1},{4,2}},0,NT_MOTION_FULL,nt_shade_subcells,&paint,0) == NT_RESULT_OK);
    c = at(frame,3,2);
    CHECK(c.glyph.data[0] == ' ' && same(c.style.background,((NtRgba){150,150,0,255})));
    /* Braille: the right-hand dots sit at level .75 and rise over .5. */
    paint.layout = NT_SUBCELL_BRAILLE;
    CHECK(nt_surface_shade(&root,(NtCellRect){{2,1},{4,2}},0,NT_MOTION_FULL,nt_shade_subcells,&paint,0) == NT_RESULT_OK);
    c = at(frame,3,2);
    CHECK(c.glyph.count == 3 && !memcmp(c.glyph.data,"\xe2\xa2\xb8",3));  /* U+28B8: dots 4,5,6,8. */
    CHECK(same(c.style.background,RGB(0x222222u)) && same(c.style.foreground,((NtRgba){150,150,0,255})));
    paint.sample = NULL;
    CHECK(nt_surface_shade(&root,(NtCellRect){{2,1},{4,2}},0,NT_MOTION_FULL,nt_shade_subcells,&paint,0) ==
          NT_RESULT_INVALID_ARGUMENT);
    nt_frame_destroy(frame);
}

int main(void)
{
    subcells();
    region();
    glyphs_and_atomicity();
    panel_background();
    puts("shade consumer ok");
    return 0;
}
