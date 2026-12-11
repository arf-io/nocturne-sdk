#include <nocturne/backdrop.h>
#include <nocturne/graph_spatial.h>

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"graph scene line %d: %s\n",__LINE__,#condition); \
    exit(EXIT_FAILURE); \
} } while (0)
#define OK(call) CHECK((call) == NT_RESULT_OK)
#define TEXT(s) ((NtByteView){(s),sizeof(s)-1})

static const NtRgba ground = {16,16,16,255};

static bool glyph_is(const NtFrame *frame, int32_t x, int32_t y, const char *utf8)
{
    NtCellView cell;
    OK(nt_frame_cell(frame,(NtCellPoint){x,y},&cell));
    return cell.glyph.count == strlen(utf8) && !memcmp(cell.glyph.data,utf8,cell.glyph.count);
}

/* ---- card text and size ---- */

static void cards(void)
{
    NtGraphSceneCard card = {.rows = {{.text=TEXT("node"),.color={220,220,220,255},.indent=0,.width=0,.gap=0,.link=0}}, .row_count = 1, .bordered = true};
    NtCellSize size;
    OK(nt_graph_scene_card_size(&card,&size));
    CHECK(size.columns == 6 && size.rows == 3);
    /* A wide cluster takes two columns; a combining mark stays on its base. */
    card.rows[0].text = TEXT("\xe6\xbc\xa2" "e\xcc\x81");
    OK(nt_graph_scene_card_size(&card,&size));
    CHECK(size.columns == 5);
    card.rows[0].text = TEXT("abcdef");
    card.max_columns = 5;
    card.padding = (NtBoxInsets){.left=1,.top=0,.right=0,.bottom=0};
    card.rows[0].gap = 2;
    card.min_rows = 9;
    OK(nt_graph_scene_card_size(&card,&size));
    CHECK(size.columns == 5 && size.rows == 9);
    card.min_rows = 0;
    OK(nt_graph_scene_card_size(&card,&size));
    CHECK(size.rows == 2+3+2);
    card.max_rows = 4;
    OK(nt_graph_scene_card_size(&card,&size));
    CHECK(size.rows == 4);
    card.min_rows = 5;
    CHECK(nt_graph_scene_card_size(&card,&size) == NT_RESULT_INVALID_ARGUMENT);
    card.min_rows = card.max_rows = 0;
    card.row_count = NT_GRAPH_SCENE_MAX_ROWS+1;
    CHECK(nt_graph_scene_card_size(&card,&size) == NT_RESULT_INVALID_ARGUMENT);
}

/* ---- stars drawn into the graph's layer raster (a backdrop target) ---- */

static NtResult one_star(void *user, const NtBackdropView *view, int32_t x, int32_t y, int32_t z, uint32_t index,
                         NtStar *out)
{
    (void)user; (void)view; (void)x; (void)y; (void)z; (void)index;
    *out = (NtStar){.position = {0,0,-10}};
    return NT_RESULT_OK;
}

static NtResult one_look(void *user, const NtBackdropView *view, const NtStar *star, double distance, double depth,
                         NtStarLook *out)
{
    (void)user; (void)view; (void)star; (void)distance; (void)depth;
    *out = (NtStarLook){.color = {200,100,50,255}, .mark_count = 2, .marks = {{.dx=0,.dy=0,.alpha=1,.scalar=0,.dot=false,.when=0},{.dx=1,.dy=0,.alpha=.5,.scalar=0,.dot=false,.when=0}}};
    return NT_RESULT_OK;
}

static NtResult at_sample(void *user, const NtBackdropView *view, const NtCameraPose *camera, NtVec3 world,
                          bool *visible, double *x, double *y, double *depth)
{
    (void)user; (void)view; (void)camera; (void)world;
    *visible = true;
    *x = 2.7;
    *y = 1.2;
    *depth = 10;
    return NT_RESULT_OK;
}

static void star_fragments(void)
{
    NtLayerRaster *raster;
    OK(nt_layer_raster_create(NULL,&(NtLayerRasterOptions){.cells = {2,1}, .sampling = NT_SAMPLE_BRAILLE},&raster));
    OK(nt_layer_raster_clear(raster,ground));
    const NtStarfield stars = {.source = NT_STARS_LIST, .count = 1, .output = NT_STARS_DOTS, .star = one_star,
                               .look = one_look, .project = at_sample};
    const NtBackdropView view = {.size = {2,1}, .camera = {.position={0,0,0},.yaw=0,.pitch=0,.roll=0}, .target = raster,
                                 .star_tag = {.owner=7,.role=NT_LAYER_DETAIL,.priority=1,.sampling=NT_SAMPLE_BRAILLE}};
    const NtBackdropLayer layer = {.kind = NT_BACKDROP_LAYER_STARS, .stars = stars};
    OK(nt_backdrop_render(&layer,1,&view,NULL));
    NtSampledCell cell;
    OK(nt_layer_raster_cell(raster,(NtCellPoint){1,0},&cell));
    /* Samples (2,1) and (3,1): dots 2 and 5 of the second cell, owned by the star. */
    CHECK(cell.owner == 7 && cell.glyph_size == 3 && !memcmp(cell.glyph,"\xe2\xa0\x92",3));
    NtBackdropLayer glyphs = layer;
    glyphs.stars.output = NT_STARS_GLYPHS;
    CHECK(nt_backdrop_render(&glyphs,1,&view,NULL) != NT_RESULT_OK);
    nt_layer_raster_destroy(raster);
}

/* ---- the view ---- */

static int calls;
static NtResult restyle(void *user, const NtGraphSceneCardState *state, NtGraphSceneCard *card)
{
    CHECK(user == &calls);
    ++calls;
    if (state->selected) card->border = nt_border_glyphs(NT_BORDER_DOUBLE);
    if (state->node == 3) card->hidden = true;
    return NT_RESULT_OK;
}

/* A camera at the origin looking down -z, one world unit a sample at
 * depth 20 (focal 20), the view axis at sample (40, 40) of 80 x 80. */
static NtGraphSceneOptions scene(NtGraphSceneNode *nodes, NtGraphSceneEdge *edges)
{
    const NtGraphSceneCard card = {.rows = {{.text=TEXT("node"),.color={220,220,220,255},.indent=0,.width=0,.gap=0,.link=0}}, .row_count = 1,
                                   .bordered = true, .border_color = {120,200,200,255}, .fill = {20,32,42,255}};
    nodes[0] = (NtGraphSceneNode){.node={.id=1,.pinned=false,.position={-8,0,-20},.width=0,.height=0},.from={-8,0,-20},.card=card};
    nodes[1] = (NtGraphSceneNode){.node={.id=2,.pinned=false,.position={8,0,-20},.width=0,.height=0},.from={-8,0,-20},.card=card};
    nodes[2] = (NtGraphSceneNode){.node={.id=3,.pinned=false,.position={0,6,-20},.width=0,.height=0},.from={0,6,-20},.card=card};
    edges[0] = (NtGraphSceneEdge){.edge={.source=1,.target=2,.weight=0},.color={92,143,145,255},.opacity=.5,.selected_opacity=1,.tip=.5};
    return (NtGraphSceneOptions){.nodes = nodes, .node_count = 3, .edges = edges, .edge_count = 1, .fixed = true,
        .transition_start = 0, .transition_us = 1000000, .easing = NT_LINEAR,
        .view = {.position={0,0,0},.right={1,0,0},.up={0,1,0},.forward={0,0,-1},.center={40,40},.focal=20,.scale=1,.near_plane=1,.far_plane=100,.orthographic=false},
        .raster = {.sampling = NT_SAMPLE_HYBRID}, .background = ground,
        .edge_tag = {.owner=100,.role=NT_LAYER_DETAIL,.priority=2,.sampling=NT_SAMPLE_BRAILLE}, .tip_size = .1,
        .card = restyle, .user = &calls, .preferred = {40,20}};
}

static NtResult publish(NtTree *tree, NtTimeUs now)
{
    const NtResult r = nt_tree_tick(tree,now,NT_MOTION_FULL);
    return r == NT_RESULT_OK ? nt_tree_publish(tree,(NtCellSize){40,20}) : r;
}

static void view(void)
{
    NtGraphSceneNode nodes[3];
    NtGraphSceneEdge edges[1];
    NtGraphSceneOptions options = scene(nodes,edges);
    NtTree *tree;
    NtNodeId node;
    OK(nt_tree_create(NULL,&tree));
    OK(nt_graph_scene_mount(tree,(NtNodeId){0},(NtMountOptions){.enabled=true,.focusable=false,.hit_testable=true},&options,&node));
    OK(publish(tree,500000));
    CHECK(calls == 3);
    const NtVec3 *positions;
    size_t count;
    OK(nt_graph_scene_positions(tree,node,&positions,&count));
    CHECK(count == 3 && positions[1].x == 0 && positions[0].x == -8);
    CHECK(nt_tree_next_update(tree).scheduled);
    OK(publish(tree,2000000));
    OK(nt_graph_scene_positions(tree,node,&positions,NULL));
    CHECK(positions[1].x == 8);
    /* Node 2 at (8,0,-20) projects to sample (48,40): its 6 x 3 card spans
     * cells 21..26 on rows 9..11. Node 3 is hidden. */
    const NtFrame *frame = nt_tree_frame(tree);
    CHECK(glyph_is(frame,21,9,"\xe2\x95\xad") && glyph_is(frame,22,10,"n"));
    NtGraphSceneHit hit;
    OK(nt_graph_scene_hit(tree,node,(NtCellPoint){23,10},&hit));
    CHECK(hit.kind == NT_GRAPH_SCENE_NODE && hit.id == 2);
    OK(nt_graph_scene_hit(tree,node,(NtCellPoint){20,10},&hit));
    CHECK(hit.kind == NT_GRAPH_SCENE_EDGE && hit.id == 1);
    OK(nt_graph_scene_hit(tree,node,(NtCellPoint){20,7},&hit));
    CHECK(hit.kind == NT_GRAPH_SCENE_NONE);
    NtCellView cell;
    OK(nt_frame_cell(frame,(NtCellPoint){20,10},&cell));
    const NtRgba dim = cell.style.foreground;
    /* Selecting an end raises the edge to its selected opacity and restyles the card. */
    OK(nt_graph_scene_select(tree,node,2,0));
    OK(publish(tree,2100000));
    frame = nt_tree_frame(tree);
    OK(nt_frame_cell(frame,(NtCellPoint){20,10},&cell));
    CHECK(cell.style.foreground.green > dim.green);
    CHECK(glyph_is(frame,21,9,"\xe2\x95\x94"));
    CHECK(nt_graph_scene_select(tree,node,99,0) == NT_RESULT_INVALID_ARGUMENT);
    /* A layout places the nodes when positions are not fixed. */
    options.fixed = false;
    options.view = (NtLayerCamera){0};
    options.transition_us = 0;
    OK(nt_graph_scene_set(tree,node,&options));
    OK(publish(tree,2200000));
    OK(nt_graph_scene_positions(tree,node,&positions,NULL));
    CHECK(positions[0].y > positions[1].y);
    edges[0].edge.target = 42;
    CHECK(nt_graph_scene_set(tree,node,&options) == NT_RESULT_INVALID_ARGUMENT);
    nt_tree_destroy(tree);
}

/* A zero view means "fit the graph". The record has padding after its last
 * member, so whether it is zero must be decided by its members: a caller that
 * set every member to zero over bytes that were not zero asked for the fitted
 * view all the same. */
static size_t corners(const NtFrame *frame)
{
    size_t count = 0;
    for (int32_t y = 0; y < 20; ++y)
        for (int32_t x = 0; x < 40; ++x) {
            NtCellView cell;
            OK(nt_frame_cell(frame,(NtCellPoint){x,y},&cell));
            if (cell.glyph.count == 3 && !memcmp(cell.glyph.data,"\xe2\x95\xad",3)) ++count;  /* A card's corner. */
        }
    return count;
}

static size_t fitted_view(bool dirty_padding)
{
    NtGraphSceneNode nodes[3];
    NtGraphSceneEdge edges[1];
    NtGraphSceneOptions options = scene(nodes,edges);
    options.fixed = true;
    options.transition_us = 0;
    options.view = (NtLayerCamera){0};
    if (dirty_padding) {
        /* Every member is zero; the bytes after the last one are not. */
        const size_t end = offsetof(NtLayerCamera,orthographic) + sizeof options.view.orthographic;
        CHECK(end < sizeof options.view);
        memset((unsigned char *)&options.view + end,0xff,sizeof options.view - end);
    }
    NtTree *tree;
    NtNodeId node;
    OK(nt_tree_create(NULL,&tree));
    OK(nt_graph_scene_mount(tree,(NtNodeId){0},(NtMountOptions){.enabled=true,.focusable=false,.hit_testable=true},&options,&node));
    OK(publish(tree,0));
    const size_t count = corners(nt_tree_frame(tree));
    nt_tree_destroy(tree);
    return count;
}

static void padding(void)
{
    const size_t clean = fitted_view(false);
    CHECK(clean > 0);
    CHECK(fitted_view(true) == clean);
}

/* A selection gathers the graph around the node in the view plane:
 * parents above, children below, over the focus duration; clearing it
 * returns the layout. A primary press on a card selects it. */
static void focus(void)
{
    NtGraphSceneNode nodes[3];
    NtGraphSceneEdge edges[1];
    NtGraphSceneOptions options = scene(nodes,edges);
    options.transition_us = 0;
    options.focus = (NtGraphSceneFocus){.enabled = true, .duration_us = 1000000, .easing = NT_LINEAR,
                                        .anchor = {0,0,-20}, .min_card = {10,3}, .gap = {2,1}, .top = .5};
    NtTree *tree;
    NtNodeId node;
    OK(nt_tree_create(NULL,&tree));
    OK(nt_graph_scene_mount(tree,(NtNodeId){0},(NtMountOptions){.enabled=true,.focusable=false,.hit_testable=true},&options,&node));
    OK(publish(tree,0));
    options.selected = 1;
    OK(nt_graph_scene_set(tree,node,&options));
    OK(publish(tree,1000000));
    const NtVec3 *p;
    OK(nt_graph_scene_positions(tree,node,&p,NULL));
    /* The selected node at the view centre at depth 20; its child one slot
     * (3 + 1 rows, 4 samples each) below; node 3, unrelated, below that. */
    CHECK(fabs(p[0].x) < 1e-9 && fabs(p[0].y) < 1e-9 && fabs(p[0].z+20) < 1e-9);
    CHECK(fabs(p[1].y+16) < 1e-9 && fabs(p[2].y+32) < 1e-9);
    /* Half way back after clearing. */
    options.selected = 0;
    OK(nt_graph_scene_set(tree,node,&options));
    OK(publish(tree,1500000));
    OK(nt_graph_scene_positions(tree,node,&p,NULL));
    CHECK(fabs(p[1].x-4) < 1e-9 && fabs(p[1].y+8) < 1e-9);
    OK(publish(tree,2500000));
    /* A press on node 2's card selects it and starts the motion. */
    NtEvent press = {.kind = NT_EVENT_POINTER_DOWN, .at = 2500000,
                     .data.pointer = {.id = 1, .position = {23,10}, .button = NT_BUTTON_PRIMARY,
                                      .pressed = NT_BUTTON_PRIMARY, .has_position = true}};
    NtDispatchResult result;
    OK(nt_tree_dispatch(tree,&press,(NtByteView){0},NULL,&result));
    uint64_t selected;
    OK(nt_graph_scene_selection(tree,node,&selected));
    CHECK(selected == 2 && result.consumed);
    NtEventIntentView intent;
    CHECK(nt_tree_peek_event_intent(tree,&intent));
    uint64_t decoded = 0;
    OK(nt_graph_scene_event_decode(intent,&decoded));
    CHECK(decoded == 2);
    nt_tree_pop_intent(tree);
    OK(publish(tree,3500000));
    OK(nt_graph_scene_positions(tree,node,&p,NULL));
    CHECK(fabs(p[1].x) < 1e-9 && fabs(p[1].y) < 1e-9);
    nt_tree_destroy(tree);
}

/* An overlay card draws over everything; a linked row hits as its node. */
static void overlays(void)
{
    NtGraphSceneNode nodes[3];
    NtGraphSceneEdge edges[1];
    NtGraphSceneOptions options = scene(nodes,edges);
    const NtGraphSceneCard panel = {.rows = {{.text=TEXT("TITLE"),.color={200,200,200,255},.indent=0,.width=0,.gap=1,.link=0},
                                             {.text=TEXT("\xe6\xbc\xa2" "go"),.color={100,200,200,255},.indent=1,.width=0,.gap=0,.link=3}},
                                    .row_count = 2, .padding = {.left=1,.top=0,.right=1,.bottom=0}, .bordered = true,
                                    .fill = {10,10,30,255}, .placed = true, .origin = {20,8}};
    options.overlays = &panel;
    options.overlay_count = 1;
    NtTree *tree;
    NtNodeId node;
    OK(nt_tree_create(NULL,&tree));
    OK(nt_graph_scene_mount(tree,(NtNodeId){0},(NtMountOptions){.enabled=true,.focusable=false,.hit_testable=true},&options,&node));
    OK(publish(tree,2000000));
    const NtFrame *frame = nt_tree_frame(tree);
    /* Title on the first inner row; the linked row one gap below, indented
     * one cell, its wide glyph over two columns. */
    CHECK(glyph_is(frame,22,9,"T"));
    CHECK(glyph_is(frame,23,11,"\xe6\xbc\xa2") && glyph_is(frame,25,11,"g"));
    NtCellView wide;
    OK(nt_frame_cell(frame,(NtCellPoint){23,11},&wide));
    CHECK(wide.glyph_columns == 2);
    NtGraphSceneHit hit;
    OK(nt_graph_scene_hit(tree,node,(NtCellPoint){25,11},&hit));
    CHECK(hit.kind == NT_GRAPH_SCENE_NODE && hit.id == 3);
    OK(nt_graph_scene_hit(tree,node,(NtCellPoint){22,9},&hit));
    CHECK(hit.kind == NT_GRAPH_SCENE_OVERLAY && hit.id == 1);
    /* Scrolled two lines under a fixed title: the linked row moves up to
     * the clip's first line, its gap row is gone, and the title stays. */
    NtGraphSceneCard scrolled = panel;
    scrolled.rows[0].gap = 2;
    scrolled.fixed_rows = 1;
    scrolled.scroll = 2;
    options.overlays = &scrolled;
    OK(nt_graph_scene_set(tree,node,&options));
    OK(publish(tree,2100000));
    frame = nt_tree_frame(tree);
    CHECK(glyph_is(frame,22,9,"T") && glyph_is(frame,25,10,"g"));
    OK(nt_graph_scene_hit(tree,node,(NtCellPoint){25,10},&hit));
    CHECK(hit.kind == NT_GRAPH_SCENE_NODE && hit.id == 3);
    scrolled.scroll = 3;
    OK(nt_graph_scene_set(tree,node,&options));
    OK(publish(tree,2200000));
    frame = nt_tree_frame(tree);
    CHECK(!glyph_is(frame,25,9,"g") && glyph_is(frame,22,9,"T"));
    OK(nt_graph_scene_hit(tree,node,(NtCellPoint){25,9},&hit));
    CHECK(hit.kind == NT_GRAPH_SCENE_OVERLAY);
    nt_tree_destroy(tree);
}

int main(void)
{
    cards();
    star_fragments();
    view();
    padding();
    focus();
    overlays();
    puts("graph scene ok");
    return 0;
}
