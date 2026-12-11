#include <nocturne/graph_spatial.h>
#include <nocturne/event_rules.h>
#include <nocturne/paint_mix.h>
#include <nocturne/text_layout.h>

#include "component_internal.h"

#include <math.h>
#include <string.h>
#include "nt_math.h"

#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

/* A graph drawn in world space: edges as layered fragments, cards over
 * them as terminal cells, nearest last, overlays on top. */

typedef struct LinkSpan { NtCellRect rect; uint64_t node; } LinkSpan;

typedef struct SceneView {
    NtAllocator allocator;
    NtGraphSceneOptions options;
    NtVec3 *targets, *current, *from;   /* Per node. */
    NtTimeUs start, duration;           /* The motion from `from` to the targets. */
    NtEasing easing;
    bool focusing;                      /* The motion is a selection's. */
    size_t *ends;                       /* Two node indices per edge. */
    NtLayerRaster *raster;              /* Last frame, kept for hits. */
    NtLayerCamera drawn;                  /* Its view. */
    NtCellRect *rects;                  /* Cards drawn last frame, in drawing order... */
    size_t *rect_nodes;                 /* ...and the node index (or SIZE_MAX - overlay) of each. */
    size_t rect_count, rect_capacity;
    LinkSpan *links;
    size_t link_count, link_capacity;
    NtCellRect clip;
    NtNodeId mount;
} SceneView;

NT_DECLARE_ALIGNMENT(SceneView);
NT_DECLARE_ALIGNMENT(NtVec3);
NT_DECLARE_ALIGNMENT(size_t);
NT_DECLARE_ALIGNMENT(NtCellRect);
NT_DECLARE_ALIGNMENT(LinkSpan);
NT_DECLARE_ALIGNMENT(NtGraphSpatialNode);
NT_DECLARE_ALIGNMENT(NtGraphSpatialEdge);
NT_DECLARE_ALIGNMENT(NtGraphSpatialPlacement);

/* ---- card text, laid out by clusters ---- */

static NtWidthPolicy width_policy(const NtGraphSceneCard *card)
{
    return (NtWidthPolicy){.ambiguous=card->width.ambiguous ? card->width.ambiguous : NT_WIDTH_ONE,
                           .emoji=card->width.emoji ? card->width.emoji : NT_WIDTH_ONE};
}

static NtResult row_layout(const NtGraphSceneCard *card, NtByteView text, uint32_t width, NtTextLayout **out)
{
    const NtTextLayoutOptions options = {
        .width = width_policy(card), .bounds = {.columns={.min=0,.max=width ? width : UINT32_MAX,.bounded=width != 0},.rows={.min=0,.max=UINT32_MAX,.bounded=false}},
        .wrap = width ? NT_WRAP_CLUSTER : NT_WRAP_NONE, .align = NT_TEXT_ALIGN_START,
        .base_direction = NT_DIRECTION_LTR, .tab_stop = 1};
    return nt_text_layout_create_borrowed(NULL,text,&options,out);
}

/* Natural width and wrapped line count of a row. */
static NtResult row_measure(const NtGraphSceneCard *card, NtByteView text, uint32_t width, uint32_t *columns,
                            uint32_t *lines)
{
    NtTextLayout *layout = NULL;
    NtResult status = row_layout(card,text,width,&layout);
    if (status != NT_RESULT_OK) return status;
    const NtCellSize size = nt_text_layout_size(layout);
    nt_text_layout_destroy(layout);
    if (columns) *columns = size.columns;
    if (lines) *lines = size.rows ? size.rows : 1;
    return NT_RESULT_OK;
}

static uint32_t sub_floor(uint32_t a, uint64_t b, uint32_t floor_value)
{
    return a > b && a-b >= floor_value ? (uint32_t)(a-b) : floor_value;
}

/* A row's wrap width inside an inner width. */
static uint32_t row_width(const NtGraphSceneRow *row, uint32_t inner)
{
    uint32_t width = sub_floor(inner,row->indent,1);
    if (row->width && row->width < width) width = row->width;
    return width;
}

typedef struct Frame { uint32_t left, top, right, bottom; } Frame;
static Frame frame_of(const NtGraphSceneCard *card)
{
    const uint32_t b = card->bordered ? 1 : 0;
    return (Frame){card->padding.left+b,card->padding.top+b,card->padding.right+b,card->padding.bottom+b};
}

static NtResult card_size(const NtGraphSceneCard *card, NtCellSize *out)
{
    const Frame f = frame_of(card);
    const uint64_t sides = (uint64_t)f.left+f.right;
    uint64_t width = sides;
    for (uint32_t i = 0; i < card->row_count; ++i) {
        uint32_t natural;
        const NtResult status = row_measure(card,card->rows[i].text,0,&natural,NULL);
        if (status != NT_RESULT_OK) return status;
        const uint64_t measure = natural+(uint64_t)card->rows[i].indent+sides;
        if (measure > width) width = measure;
    }
    if (width < card->min_columns) width = card->min_columns;
    if (card->max_columns && width > card->max_columns) width = card->max_columns;
    if (width > UINT32_MAX) width = UINT32_MAX;
    const uint32_t inner = width > sides ? (uint32_t)(width-sides) : 1;
    uint64_t height = (uint64_t)f.top+f.bottom;
    for (uint32_t i = 0; i < card->row_count; ++i) {
        uint32_t lines;
        const NtResult status = row_measure(card,card->rows[i].text,row_width(&card->rows[i],inner),NULL,&lines);
        if (status != NT_RESULT_OK) return status;
        height += lines+(uint64_t)card->rows[i].gap;
    }
    if (height < card->min_rows) height = card->min_rows;
    if (card->max_rows && height > card->max_rows) height = card->max_rows;
    *out = (NtCellSize){(uint32_t)width,height > UINT32_MAX ? UINT32_MAX : (uint32_t)height};
    return NT_RESULT_OK;
}

static bool valid_unit(double v) { return v >= 0 && v <= 1; }

static bool valid_card(const NtGraphSceneCard *card)
{
    if (card->row_count > NT_GRAPH_SCENE_MAX_ROWS || !valid_unit(card->fill_opacity) ||
        !valid_unit(card->ink_opacity) || (card->max_columns && card->max_columns < card->min_columns) ||
        (card->max_rows && card->max_rows < card->min_rows) ||
        (card->width.ambiguous && card->width.ambiguous != NT_WIDTH_ONE && card->width.ambiguous != NT_WIDTH_TWO) ||
        (card->width.emoji && card->width.emoji != NT_WIDTH_ONE && card->width.emoji != NT_WIDTH_TWO)) return false;
    for (uint32_t i = 0; i < card->row_count; ++i)
        if (card->rows[i].text.count && !card->rows[i].text.data) return false;
    return true;
}

NtResult nt_graph_scene_card_size(const NtGraphSceneCard *card, NtCellSize *out)
{
    if (!card || !out || !valid_card(card)) return NT_RESULT_INVALID_ARGUMENT;
    return card_size(card,out);
}

/* ---- drawing cards with the encoded-sRGB mix ---- */

typedef struct Ink {
    NtPaintContext *paint;
    NtCellRect clip;                 /* Intersected with each card's own bounds. */
    NtMixOptions mix;                /* Tinted ink, the card's glyph widths. */
} Ink;

static bool within(NtCellRect r, int64_t x, int64_t y)
{
    return x >= r.origin.x && y >= r.origin.y && x < (int64_t)r.origin.x+r.size.columns &&
           y < (int64_t)r.origin.y+r.size.rows;
}

static NtCellRect intersect(NtCellRect a, NtCellRect b)
{
    const int64_t x0 = a.origin.x > b.origin.x ? a.origin.x : b.origin.x;
    const int64_t y0 = a.origin.y > b.origin.y ? a.origin.y : b.origin.y;
    const int64_t ax = (int64_t)a.origin.x+a.size.columns, bx = (int64_t)b.origin.x+b.size.columns;
    const int64_t ay = (int64_t)a.origin.y+a.size.rows, by = (int64_t)b.origin.y+b.size.rows;
    const int64_t x1 = ax < bx ? ax : bx, y1 = ay < by ? ay : by;
    if (x1 <= x0 || y1 <= y0) return (NtCellRect){{0,0},{0,0}};
    return (NtCellRect){{(int32_t)x0,(int32_t)y0},{(uint32_t)(x1-x0),(uint32_t)(y1-y0)}};
}

static const NtMixOptions tinted = {.ink = NT_MIX_INK_TINTED};

/* A glyph over the color its cell showed. */
static NtResult ink(const Ink *k, int64_t x, int64_t y, NtByteView glyph, uint32_t columns, NtRgba color,
                    double alpha)
{
    if (alpha <= 0 || !within(k->clip,x,y) || (columns > 1 && !within(k->clip,x+columns-1,y))) return NT_RESULT_OK;
    return nt_paint_mix_cell(k->paint,(NtCellPoint){(int32_t)x,(int32_t)y},glyph,(NtTint){.color=color,.alpha=alpha},
                             (NtTint){.color={0,0,0,0},.alpha=0},&k->mix);
}

static NtResult panel(const Ink *k, NtCellRect r, NtRgba color, double alpha)
{
    const NtCellRect area = intersect(r,k->clip);
    if (!area.size.columns) return NT_RESULT_OK;
    NtResult status = nt_paint_mix_fill(k->paint,area,color,alpha,&tinted);
    for (int64_t y = area.origin.y; status == NT_RESULT_OK && y < (int64_t)area.origin.y+area.size.rows; ++y)
        for (int64_t x = area.origin.x; status == NT_RESULT_OK && x < (int64_t)area.origin.x+area.size.columns; ++x) {
            NtCellView cell;
            if (!nt_paint_peek(k->paint,(NtCellPoint){(int32_t)x,(int32_t)y},&cell)) continue;
            status = ink(k,x,y,(NtByteView){" ",1},1,cell.style.background,1);
        }
    return status;
}

static NtByteView stroke(const NtGlyph *glyph, const char *stock)
{
    return glyph->length ? (NtByteView){glyph->utf8,glyph->length} : (NtByteView){stock,strlen(stock)};
}

static NtResult box(const Ink *k, NtCellRect r, const NtBorderGlyphs *g, NtRgba color, double t)
{
    if (!r.size.columns || !r.size.rows) return NT_RESULT_OK;
    const NtByteView h = stroke(&g->horizontal,"\xe2\x94\x80"), v = stroke(&g->vertical,"\xe2\x94\x82");
    const int64_t x = r.origin.x, y = r.origin.y, right = x+r.size.columns-1, bottom = y+r.size.rows-1;
    NtResult status = NT_RESULT_OK;
    for (int64_t xx = x+1; xx < right && status == NT_RESULT_OK; ++xx) {
        status = ink(k,xx,y,h,1,color,t);
        if (status == NT_RESULT_OK && r.size.rows > 1) status = ink(k,xx,bottom,h,1,color,t);
    }
    for (int64_t yy = y+1; yy < bottom && status == NT_RESULT_OK; ++yy) {
        status = ink(k,x,yy,v,1,color,t);
        if (status == NT_RESULT_OK && r.size.columns > 1) status = ink(k,right,yy,v,1,color,t);
    }
    if (status == NT_RESULT_OK) status = ink(k,x,y,stroke(&g->top_left,"\xe2\x95\xad"),1,color,t);
    if (status == NT_RESULT_OK && r.size.columns > 1)
        status = ink(k,right,y,stroke(&g->top_right,"\xe2\x95\xae"),1,color,t);
    if (status == NT_RESULT_OK && r.size.rows > 1) {
        status = ink(k,x,bottom,stroke(&g->bottom_left,"\xe2\x95\xb0"),1,color,t);
        if (status == NT_RESULT_OK && r.size.columns > 1)
            status = ink(k,right,bottom,stroke(&g->bottom_right,"\xe2\x95\xaf"),1,color,t);
    }
    return status;
}

static NtRgba opaque(NtRgba c) { return (NtRgba){c.red,c.green,c.blue,255}; }

static NtResult remember_link(SceneView *v, NtCellRect rect, uint64_t node)
{
    if (v->link_count == v->link_capacity) {
        const size_t capacity = v->link_capacity ? v->link_capacity*2 : 16;
        LinkSpan *grown = nt_allocate(&v->allocator,capacity*sizeof(LinkSpan),NT_ALIGNMENT(LinkSpan));
        if (!grown) return NT_RESULT_ALLOCATION_FAILED;
        if (v->link_count) memcpy(grown,v->links,v->link_count*sizeof(LinkSpan));
        nt_release(&v->allocator,v->links,v->link_capacity*sizeof(LinkSpan),NT_ALIGNMENT(LinkSpan));
        v->links = grown;
        v->link_capacity = capacity;
    }
    v->links[v->link_count++] = (LinkSpan){rect,node};
    return NT_RESULT_OK;
}

static NtResult draw_card(SceneView *v, NtPaintContext *paint, NtCellRect clip, const NtGraphSceneCard *card,
                          NtCellRect r)
{
    const double fill = card->fill_opacity ? card->fill_opacity : 1, ink_t = card->ink_opacity ? card->ink_opacity : 1;
    Ink k = {paint,intersect(clip,r),tinted};
    k.mix.width = width_policy(card);
    NtResult status = NT_RESULT_OK;
    if (card->fill.alpha) status = panel(&k,r,opaque(card->fill),card->fill.alpha/255.0*fill);
    if (status == NT_RESULT_OK && card->bordered)
        status = box(&k,r,&card->border,opaque(card->border_color),card->border_color.alpha/255.0*ink_t);
    const Frame f = frame_of(card);
    const uint32_t inner = r.size.columns > (uint64_t)f.left+f.right ? r.size.columns-f.left-f.right : 1;
    /* Text stays inside the frame. */
    const NtCellRect interior = {{(int32_t)((int64_t)r.origin.x+(card->bordered ? 1 : 0)),
                                  (int32_t)((int64_t)r.origin.y+(card->bordered ? 1 : 0))},
                                 {sub_floor(r.size.columns,card->bordered ? 2 : 0,0),
                                  sub_floor(r.size.rows,card->bordered ? 2 : 0,0)}};
    k.clip = intersect(k.clip,interior);
    const NtCellRect inside = k.clip;
    int64_t row = (int64_t)r.origin.y+f.top;
    for (uint32_t i = 0; i < card->row_count && status == NT_RESULT_OK; ++i) {
        const NtGraphSceneRow *line = &card->rows[i];
        if (i == card->fixed_rows && card->fixed_rows) {
            /* Scrolled content: clipped below the fixed rows' last line. */
            const int64_t top = row-(int64_t)card->rows[i-1].gap;
            const int64_t bottom = (int64_t)inside.origin.y+inside.size.rows;
            k.clip = top < bottom ? intersect(inside,(NtCellRect){{inside.origin.x,(int32_t)top},
                                                                 {inside.size.columns,(uint32_t)(bottom-top)}}) :
                                    (NtCellRect){{0,0},{0,0}};
        }
        if (i == card->fixed_rows) row -= card->scroll;
        const uint32_t width = row_width(line,inner);
        const int64_t x0 = (int64_t)r.origin.x+f.left+line->indent;
        NtTextLayout *layout = NULL;
        status = row_layout(card,line->text,width,&layout);
        const size_t clusters = layout ? nt_text_layout_cluster_count(layout) : 0;
        for (size_t c = 0; c < clusters && status == NT_RESULT_OK; ++c) {
            NtClusterView cluster;
            status = nt_text_layout_cluster(layout,c,&cluster);
            if (status != NT_RESULT_OK || !cluster.glyph.count) continue;
            status = ink(&k,x0+cluster.position.x,row+cluster.position.y,cluster.glyph,cluster.columns,
                         opaque(line->color),line->color.alpha/255.0*ink_t);
            if (status == NT_RESULT_OK && line->link) {
                const NtCellRect span = intersect(k.clip,(NtCellRect){{(int32_t)(x0+cluster.position.x),
                    (int32_t)(row+cluster.position.y)},{cluster.columns,1}});
                if (span.size.columns) status = remember_link(v,span,line->link);
            }
        }
        const NtCellSize size = layout ? nt_text_layout_size(layout) : (NtCellSize){0,0};
        nt_text_layout_destroy(layout);
        row += (size.rows ? size.rows : 1)+(int64_t)line->gap;
    }
    return status;
}

/* ---- options and state ---- */

static size_t find(const NtGraphSceneOptions *o, uint64_t id)
{
    for (size_t i = 0; i < o->node_count; ++i) if (o->nodes[i].node.id == id) return i;
    return SIZE_MAX;
}

static bool finite3(NtVec3 v) { return isfinite(v.x) && isfinite(v.y) && isfinite(v.z); }

/* Zero means "fit the graph". Decided by the members: the record has padding
 * after its last one, and a caller's padding is whatever was on its stack. */
static bool zero_vec(NtVec3 v) { return v.x == 0 && v.y == 0 && v.z == 0; }

static bool zero_view(const NtLayerCamera *view)
{
    return zero_vec(view->position) && zero_vec(view->right) && zero_vec(view->up) && zero_vec(view->forward) &&
           view->center.x == 0 && view->center.y == 0 && view->focal == 0 && view->scale == 0 &&
           view->near_plane == 0 && view->far_plane == 0 && !view->orthographic;
}

static bool valid_options(const NtGraphSceneOptions *o)
{
    const NtGraphSceneFocus *f = &o->focus;
    if ((o->node_count && !o->nodes) || (o->edge_count && !o->edges) || (o->overlay_count && !o->overlays) ||
        o->node_count > NT_GRAPH_SPATIAL_MAX_NODES || o->edge_count > NT_GRAPH_SPATIAL_MAX_EDGES ||
        o->order < NT_GRAPH_SCENE_DEPTH || o->order > NT_GRAPH_SCENE_INPUT || o->easing < NT_LINEAR ||
        o->easing > NT_STEP_END || f->easing < NT_LINEAR || f->easing > NT_STEP_END || !finite3(f->anchor) ||
        !(f->min_depth >= 0) || !(f->max_depth >= 0) || !isfinite(f->rows) || !isfinite(f->top) ||
        !(o->tip_size >= 0 && isfinite(o->tip_size)) ||
        (o->selected && find(o,o->selected) == SIZE_MAX) || (o->hovered && find(o,o->hovered) == SIZE_MAX))
        return false;
    for (size_t i = 0; i < o->node_count; ++i) {
        const NtGraphSceneNode *n = &o->nodes[i];
        if (!n->node.id || !finite3(n->node.position) || !finite3(n->from) || !valid_card(&n->card)) return false;
        for (size_t k = 0; k < i; ++k) if (o->nodes[k].node.id == n->node.id) return false;
    }
    for (size_t i = 0; i < o->overlay_count; ++i) if (!valid_card(&o->overlays[i])) return false;
    for (size_t e = 0; e < o->edge_count; ++e) {
        const NtGraphSceneEdge *edge = &o->edges[e];
        if (find(o,edge->edge.source) == SIZE_MAX || find(o,edge->edge.target) == SIZE_MAX ||
            !valid_unit(edge->opacity) || !valid_unit(edge->selected_opacity) || !(edge->tip >= 0 && edge->tip <= 1))
            return false;
    }
    return true;
}

static void release_state(SceneView *v, size_t nodes, size_t edges)
{
    nt_release(&v->allocator,v->targets,nodes*sizeof(NtVec3),NT_ALIGNMENT(NtVec3));
    nt_release(&v->allocator,v->current,nodes*sizeof(NtVec3),NT_ALIGNMENT(NtVec3));
    nt_release(&v->allocator,v->from,nodes*sizeof(NtVec3),NT_ALIGNMENT(NtVec3));
    nt_release(&v->allocator,v->ends,edges*2*sizeof(size_t),NT_ALIGNMENT(size_t));
    nt_release(&v->allocator,v->rects,v->rect_capacity*sizeof(NtCellRect),NT_ALIGNMENT(NtCellRect));
    nt_release(&v->allocator,v->rect_nodes,v->rect_capacity*sizeof(size_t),NT_ALIGNMENT(size_t));
    v->targets = v->current = v->from = NULL;
    v->ends = v->rect_nodes = NULL;
    v->rects = NULL;
    v->rect_count = v->rect_capacity = 0;
}

static NtResult layout_targets(const SceneView *v, const NtGraphSceneOptions *o, NtVec3 *out)
{
    const size_t n = o->node_count, m = o->edge_count;
    if (o->fixed || !n) {
        for (size_t i = 0; i < n; ++i) out[i] = o->nodes[i].node.position;
        return NT_RESULT_OK;
    }
    NtGraphSpatialNode *nodes = nt_allocate(&v->allocator,n*sizeof(*nodes),NT_ALIGNMENT(NtGraphSpatialNode));
    NtGraphSpatialEdge *edges = m ? nt_allocate(&v->allocator,m*sizeof(*edges),NT_ALIGNMENT(NtGraphSpatialEdge)) : NULL;
    NtGraphSpatialPlacement *placed = nt_allocate(&v->allocator,n*sizeof(*placed),NT_ALIGNMENT(NtGraphSpatialPlacement));
    NtResult status = NT_RESULT_ALLOCATION_FAILED;
    if (nodes && (!m || edges) && placed) {
        for (size_t i = 0; i < n; ++i) nodes[i] = o->nodes[i].node;
        for (size_t e = 0; e < m; ++e) edges[e] = o->edges[e].edge;
        const NtGraphSpatialData data = {.nodes=nodes,.node_count=n,.edges=edges,.edge_count=m};
        status = nt_graph_spatial_layout(v->allocator.allocate ? &v->allocator : NULL,&data,&o->layout,placed,NULL);
        for (size_t i = 0; status == NT_RESULT_OK && i < n; ++i) out[i] = placed[i].position;
    }
    nt_release(&v->allocator,placed,n*sizeof(*placed),NT_ALIGNMENT(NtGraphSpatialPlacement));
    nt_release(&v->allocator,edges,m*sizeof(*edges),NT_ALIGNMENT(NtGraphSpatialEdge));
    nt_release(&v->allocator,nodes,n*sizeof(*nodes),NT_ALIGNMENT(NtGraphSpatialNode));
    return status;
}

static NtVec3 add(NtVec3 a, NtVec3 b) { return (NtVec3){a.x+b.x,a.y+b.y,a.z+b.z}; }
static NtVec3 scale3(NtVec3 a, double s) { return (NtVec3){a.x*s,a.y*s,a.z*s}; }
static double dot3(NtVec3 a, NtVec3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }

static NtCellRect card_area(const NtGraphSceneOptions *o, NtCellSize view)
{
    const NtCellRect whole = {{0,0},view};
    return o->card_clip.size.columns && o->card_clip.size.rows ? o->card_clip : whole;
}

/* The selection's arrangement in the view plane (see NtGraphSceneFocus). */
static NtResult focus_targets(const SceneView *v, const NtGraphSceneOptions *o, const NtLayerCamera *view,
                              NtCellSize cells, uint64_t selected, NtVec3 *out)
{
    const NtGraphSceneFocus *f = &o->focus;
    const size_t n = o->node_count;
    const size_t chosen = find(o,selected);
    uint8_t classes[NT_GRAPH_SPATIAL_MAX_NODES] = {0};
    size_t counts[5] = {0}, positions[5] = {0};
    for (size_t e = 0; e < o->edge_count; ++e) {
        if (o->edges[e].edge.target == selected) classes[v->ends[2*e]] = 1;
        if (o->edges[e].edge.source == selected) classes[v->ends[2*e+1]] = 2;
    }
    for (size_t i = 0; i < n; ++i) if (classes[i] == 1)
        for (size_t e = 0; e < o->edge_count; ++e)
            if (v->ends[2*e] == i && o->edges[e].edge.target != selected && !classes[v->ends[2*e+1]])
                classes[v->ends[2*e+1]] = 3;
    classes[chosen] = 4;
    for (size_t i = 0; i < n; ++i) counts[classes[i]]++;
    const NtVec3 toward = {f->anchor.x-view->position.x,f->anchor.y-view->position.y,f->anchor.z-view->position.z};
    double depth = dot3(toward,view->forward);
    if (depth < f->min_depth) depth = f->min_depth;
    if (f->max_depth && depth > f->max_depth) depth = f->max_depth;
    const double scale = view->orthographic ? view->scale : view->focal/depth;
    uint32_t card_w = f->min_card.columns, card_h = f->min_card.rows;
    for (size_t i = 0; i < n; ++i) {
        NtCellSize size;
        const NtResult status = card_size(&o->nodes[i].card,&size);
        if (status != NT_RESULT_OK) return status;
        if (size.columns > card_w) card_w = size.columns;
        if (size.rows > card_h) card_h = size.rows;
    }
    const NtCellRect area = card_area(o,cells);
    const uint32_t across = f->columns_width ? f->columns_width : area.size.columns;
    const uint64_t pitch_x = (uint64_t)card_w+f->gap.columns, pitch_y = (uint64_t)card_h+f->gap.rows;
    const size_t columns = pitch_x && across/pitch_x ? (size_t)(across/pitch_x) : 1;
    const size_t parent_rows = (counts[1]+columns-1)/columns, child_rows = (counts[2]+columns-1)/columns;
    const size_t sibling_rows = (counts[3]+columns-1)/columns;
    const double rows = f->rows ? f->rows : area.size.rows, top = f->top ? f->top : .5;
    for (size_t i = 0; i < n; ++i) {
        const int type = classes[i];
        size_t k = positions[type]++, cols = counts[type] < columns ? counts[type] : columns;
        double row;
        if (type == 4) { row = 0; cols = 1; k = 0; }
        else if (type == 1) row = -(double)parent_rows+(double)(k/columns);
        else if (type == 2) row = 1+(double)(k/columns);
        else if (type == 3) row = 1+(double)child_rows+(double)(k/columns);
        else row = 1+(double)child_rows+(double)sibling_rows+(double)(k/columns);
        const double sx = ((double)(k%columns)-((double)cols-1)*.5)*(double)pitch_x;
        const double sy = (rows*top-rows*.5)+row*(double)pitch_y;
        out[i] = add(view->position,add(scale3(view->forward,depth),
                     add(scale3(view->right,sx*2/scale),scale3(view->up,-sy*4/scale))));
        if (o->nodes[i].node.pinned) out[i] = o->nodes[i].node.position;
    }
    return NT_RESULT_OK;
}

static uint32_t fit_extent(uint32_t value, NtExtentRange range)
{
    if (range.bounded) return range.max;
    return value < range.min ? range.min : value;
}

static NtResult measure(const void *value, NtMeasureContext *context, NtConstraints bounds, NtCellSize *out)
{
    if (nt_measure_child_count(context)) return NT_RESULT_INVALID_ARGUMENT;
    const NtCellSize wanted = ((const SceneView *)value)->options.preferred;
    *out = (NtCellSize){fit_extent(wanted.columns ? wanted.columns : 60,bounds.columns),
                        fit_extent(wanted.rows ? wanted.rows : 20,bounds.rows)};
    return NT_RESULT_OK;
}

static NtResult layout(const void *value, NtLayoutContext *context, NtCellSize assigned)
{
    (void)value;
    (void)assigned;
    return nt_layout_child_count(context) ? NT_RESULT_INVALID_ARGUMENT : NT_RESULT_OK;
}

static NtResult update(void *value, NtUpdateInfo info, NtUpdateReply *reply)
{
    const SceneView *v = value;
    if (info.motion != NT_MOTION_FULL || !v->duration || info.now >= v->start+v->duration) return NT_RESULT_OK;
    reply->next = (NtDeadline){.scheduled=true,.at=info.now < v->start ? v->start : info.now+33000};
    reply->invalidate = NT_INVALIDATE_PAINT;
    return NT_RESULT_OK;
}

/* Positions at a time along the current motion. */
static NtResult positions_at(const SceneView *v, NtTimeUs now, NtMotionPolicy motion, NtVec3 *out)
{
    double eased = 1;
    if (v->duration && motion == NT_MOTION_FULL) {
        const double p = (double)(now >= v->start ? now-v->start : 0)/v->duration;
        if (nt_ease(v->easing,p < 0 ? 0 : p > 1 ? 1 : p,&eased) != NT_OK) return NT_RESULT_INVALID_ARGUMENT;
    }
    for (size_t i = 0; i < v->options.node_count; ++i) {
        const NtVec3 a = v->from[i], b = v->targets[i];
        out[i] = !v->duration ? b : (NtVec3){a.x+(b.x-a.x)*eased,a.y+(b.y-a.y)*eased,a.z+(b.z-a.z)*eased};
    }
    return NT_RESULT_OK;
}

/* Frame the targets from +z when no view is given. */
static NtLayerCamera fitted(const NtVec3 *points, size_t count, NtCellSize cells)
{
    NtVec3 low = {0,0,0}, high = {0,0,0};
    for (size_t i = 0; i < count; ++i) {
        if (!i) low = high = points[i];
        low = (NtVec3){fmin(low.x,points[i].x),fmin(low.y,points[i].y),fmin(low.z,points[i].z)};
        high = (NtVec3){fmax(high.x,points[i].x),fmax(high.y,points[i].y),fmax(high.z,points[i].z)};
    }
    const NtVec3 centre = {(low.x+high.x)/2,(low.y+high.y)/2,(low.z+high.z)/2};
    const double rows = cells.rows*4.0, columns = cells.columns*2.0, slope = nt_tan(.35);
    const double focal = rows/2/slope;
    const double rx = (high.x-low.x)/2+8, ry = (high.y-low.y)/2+8, rz = (high.z-low.z)/2;
    const double distance = fmax(ry*focal/(rows/2),rx*focal/(columns/2))+rz+1;
    return (NtLayerCamera){.position={centre.x,centre.y,centre.z+distance},.right={1,0,0},.up={0,1,0},.forward={0,0,-1},.center={columns/2,rows/2},.focal=focal,.scale=1,
                         .near_plane=distance*.01,.far_plane=distance*3+rz,.orthographic=false};
}

/* The view this frame: as given, or fitted to the targets. */
static NtLayerCamera frame_view(const SceneView *v, NtCellSize cells)
{
    return zero_view(&v->options.view) ? fitted(v->targets,v->options.node_count,cells) : v->options.view;
}

/* Targets, motion and storage for new options. */
static NtResult prepare(SceneView *v, const NtGraphSceneOptions *o, NtTimeUs now, NtCellSize cells,
                        bool mounted, SceneView *out)
{
    if (!valid_options(o)) return NT_RESULT_INVALID_ARGUMENT;
    SceneView next = *v;
    next.options = *o;
    const size_t n = o->node_count, m = o->edge_count;
    next.targets = n ? nt_allocate(&v->allocator,n*sizeof(NtVec3),NT_ALIGNMENT(NtVec3)) : NULL;
    next.current = n ? nt_allocate(&v->allocator,n*sizeof(NtVec3),NT_ALIGNMENT(NtVec3)) : NULL;
    next.from = n ? nt_allocate(&v->allocator,n*sizeof(NtVec3),NT_ALIGNMENT(NtVec3)) : NULL;
    next.ends = m ? nt_allocate(&v->allocator,m*2*sizeof(size_t),NT_ALIGNMENT(size_t)) : NULL;
    next.rects = NULL;
    next.rect_nodes = NULL;
    next.rect_count = next.rect_capacity = 0;
    NtResult status = (n && (!next.targets || !next.current || !next.from)) || (m && !next.ends) ?
                      NT_RESULT_ALLOCATION_FAILED : NT_RESULT_OK;
    for (size_t e = 0; status == NT_RESULT_OK && e < m; ++e) {
        next.ends[2*e] = find(o,o->edges[e].edge.source);
        next.ends[2*e+1] = find(o,o->edges[e].edge.target);
    }
    if (status == NT_RESULT_OK) status = layout_targets(v,o,next.targets);
    for (size_t i = 0; status == NT_RESULT_OK && i < n; ++i)
        if (!finite3(next.targets[i])) status = NT_RESULT_OUT_OF_RANGE;
    /* The same nodes in the same order may continue a motion. */
    bool same_nodes = mounted && v->options.node_count == n;
    for (size_t i = 0; same_nodes && i < n; ++i) same_nodes = v->options.nodes[i].node.id == o->nodes[i].node.id;
    const bool changed = mounted && v->options.selected != o->selected;
    if (status == NT_RESULT_OK && o->focus.enabled && same_nodes && (changed || v->focusing)) {
        if (changed) {
            status = positions_at(v,now,NT_MOTION_FULL,next.from);
            next.start = now;
            next.duration = o->focus.duration_us ? o->focus.duration_us : 900000;
            next.easing = o->focus.easing;
        } else memcpy(next.from,v->from,n*sizeof(NtVec3));
        next.focusing = true;
        if (status == NT_RESULT_OK && o->selected) {
            NtLayerCamera view = zero_view(&o->view) ? fitted(next.targets,n,cells) : o->view;
            status = focus_targets(&next,o,&view,cells,o->selected,next.targets);
        }
    } else if (status == NT_RESULT_OK) {
        for (size_t i = 0; i < n; ++i) next.from[i] = o->nodes[i].from;
        next.start = o->transition_start;
        next.duration = o->transition_us;
        next.easing = o->easing;
        next.focusing = false;
    }
    if (status != NT_RESULT_OK) {
        release_state(&next,n,m);
        return status;
    }
    memcpy(next.current,next.targets,n*sizeof(NtVec3));
    *out = next;
    return NT_RESULT_OK;
}

typedef struct Order { size_t index; double depth; NtPoint sample; } Order;
NT_DECLARE_ALIGNMENT(Order);

/* Where the raster puts a world point: sample coordinates and depth. */
static bool project(const NtLayerCamera *view, NtVec3 p, NtPoint *sample, double *depth)
{
    const NtVec3 d = {p.x-view->position.x,p.y-view->position.y,p.z-view->position.z};
    const double z = dot3(d,view->forward);
    if (z < view->near_plane || z > view->far_plane) return false;
    const double f = view->orthographic ? view->scale : view->focal/z;
    *sample = (NtPoint){view->center.x+dot3(d,view->right)*f,view->center.y-dot3(d,view->up)*f};
    *depth = z;
    return true;
}

static NtResult remember_rect(SceneView *v, NtCellRect rect, size_t node)
{
    if (v->rect_count == v->rect_capacity) {
        const size_t capacity = v->rect_capacity ? v->rect_capacity*2 : 16;
        NtCellRect *rects = nt_allocate(&v->allocator,capacity*sizeof(NtCellRect),NT_ALIGNMENT(NtCellRect));
        size_t *nodes = nt_allocate(&v->allocator,capacity*sizeof(size_t),NT_ALIGNMENT(size_t));
        if (!rects || !nodes) {
            nt_release(&v->allocator,rects,capacity*sizeof(NtCellRect),NT_ALIGNMENT(NtCellRect));
            nt_release(&v->allocator,nodes,capacity*sizeof(size_t),NT_ALIGNMENT(size_t));
            return NT_RESULT_ALLOCATION_FAILED;
        }
        if (v->rect_count) {
            memcpy(rects,v->rects,v->rect_count*sizeof(NtCellRect));
            memcpy(nodes,v->rect_nodes,v->rect_count*sizeof(size_t));
        }
        nt_release(&v->allocator,v->rects,v->rect_capacity*sizeof(NtCellRect),NT_ALIGNMENT(NtCellRect));
        nt_release(&v->allocator,v->rect_nodes,v->rect_capacity*sizeof(size_t),NT_ALIGNMENT(size_t));
        v->rects = rects;
        v->rect_nodes = nodes;
        v->rect_capacity = capacity;
    }
    v->rects[v->rect_count] = rect;
    v->rect_nodes[v->rect_count++] = node;
    return NT_RESULT_OK;
}

static NtResult paint_cards(SceneView *v, NtPaintContext *paint, const NtLayerCamera *view, NtTimeUs now)
{
    const NtGraphSceneOptions *o = &v->options;
    const size_t n = o->node_count;
    if (!n) return NT_RESULT_OK;
    Order *order = nt_allocate(&v->allocator,n*sizeof(Order),NT_ALIGNMENT(Order));
    if (!order) return NT_RESULT_ALLOCATION_FAILED;
    size_t count = 0;
    for (size_t i = 0; i < n; ++i) {
        NtPoint sample;
        double depth;
        if (project(view,v->current[i],&sample,&depth)) order[count++] = (Order){i,depth,sample};
    }
    if (o->order == NT_GRAPH_SCENE_DEPTH)
        for (size_t i = 1; i < count; ++i) {
            const Order item = order[i];
            size_t k = i;
            while (k && (order[k-1].depth < item.depth || (order[k-1].depth == item.depth &&
                   o->nodes[order[k-1].index].node.id > o->nodes[item.index].node.id))) {
                order[k] = order[k-1];
                k--;
            }
            order[k] = item;
        }
    NtResult status = NT_RESULT_OK;
    for (size_t k = 0; k < count && status == NT_RESULT_OK; ++k) {
        const size_t i = order[k].index;
        const NtGraphSceneNode *node = &o->nodes[i];
        NtGraphSceneCard card = node->card;
        NtCellSize size;
        status = card_size(&card,&size);
        if (status == NT_RESULT_OK && o->card) {
            const NtGraphSceneCardState state = {.node=node->node.id,.index=i,.position=v->current[i],.depth=order[k].depth,.sample=order[k].sample,.size=size,
                .selected=o->selected && o->selected == node->node.id,.hovered=o->hovered && o->hovered == node->node.id,.now=now};
            status = o->card(o->user,&state,&card);
            if (status == NT_RESULT_OK && !valid_card(&card)) status = NT_RESULT_INVALID_ARGUMENT;
            if (status == NT_RESULT_OK) status = card_size(&card,&size);
        }
        if (status != NT_RESULT_OK || card.hidden) continue;
        NtCellPoint origin = card.origin;
        if (!card.placed) {
            const double x = floor((order[k].sample.x+.5)/2-size.columns/2.0+.5);
            const double y = floor((order[k].sample.y+.5)/4-size.rows/2.0+.5);
            if (!(fabs(x) < INT32_MAX && fabs(y) < INT32_MAX)) continue;
            origin = (NtCellPoint){(int32_t)x,(int32_t)y};
        }
        const NtCellRect rect = {origin,size};
        status = draw_card(v,paint,v->clip,&card,rect);
        if (status == NT_RESULT_OK) status = remember_rect(v,intersect(rect,v->clip),i);
    }
    nt_release(&v->allocator,order,n*sizeof(Order),NT_ALIGNMENT(Order));
    return status;
}

static NtResult paint(const void *value, NtPaintContext *context, NtCellSize assigned)
{
    /* The view is never defined const; paint refreshes its hit cache. */
    SceneView *v = (SceneView *)(uintptr_t)value;
    const NtGraphSceneOptions *o = &v->options;
    nt_layer_raster_destroy(v->raster);
    v->raster = NULL;
    v->rect_count = v->link_count = 0;
    if (!assigned.columns || !assigned.rows) return NT_RESULT_OK;
    const NtTimeUs now = nt_paint_time(context);
    NtResult status = positions_at(v,now,nt_paint_motion(context),v->current);
    if (status != NT_RESULT_OK) return status;
    const NtLayerCamera view = frame_view(v,assigned);
    v->drawn = view;
    NtLayerRasterOptions rules = o->raster;
    rules.cells = assigned;
    status = nt_layer_raster_create(v->allocator.allocate ? &v->allocator : NULL,&rules,&v->raster);
    if (status == NT_RESULT_OK) status = nt_layer_raster_clear(v->raster,opaque(o->background));
    if (status == NT_RESULT_OK && o->underlay) status = o->underlay(o->user,v->raster,&view,now);
    for (size_t e = 0; status == NT_RESULT_OK && e < o->edge_count; ++e) {
        const NtGraphSceneEdge *edge = &o->edges[e];
        const NtVec3 a = v->current[v->ends[2*e]], b = v->current[v->ends[2*e+1]];
        const bool chosen = o->selected && (edge->edge.source == o->selected || edge->edge.target == o->selected);
        const double base = edge->opacity ? edge->opacity : 1;
        NtLayerInk ink = {.color=opaque(edge->color),.alpha=chosen && edge->selected_opacity ? edge->selected_opacity : base,
                          .tag=o->edge_tag};
        ink.tag.owner = o->edge_tag.owner+(uint32_t)e+1;
        status = nt_layer_raster_line(v->raster,&view,a,b,ink);
        if (status == NT_RESULT_OK && edge->tip > 0)
            status = nt_layer_raster_point(v->raster,&view,add(a,scale3((NtVec3){b.x-a.x,b.y-a.y,b.z-a.z},edge->tip)),
                                           o->tip_size,ink);
    }
    for (uint32_t y = 0; status == NT_RESULT_OK && y < assigned.rows; ++y)
        for (uint32_t x = 0; status == NT_RESULT_OK && x < assigned.columns; ++x) {
            NtSampledCell cell;
            status = nt_layer_raster_cell(v->raster,(NtCellPoint){(int32_t)x,(int32_t)y},&cell);
            if (status == NT_RESULT_OK)
                status = nt_paint_glyph(context,(NtCellPoint){(int32_t)x,(int32_t)y},
                                        (NtByteView){cell.glyph,cell.glyph_size},1,cell.style);
        }
    v->clip = card_area(o,assigned);
    if (status == NT_RESULT_OK) status = paint_cards(v,context,&view,now);
    const NtCellRect whole = {{0,0},assigned};
    for (size_t i = 0; status == NT_RESULT_OK && i < o->overlay_count; ++i) {
        const NtGraphSceneCard *card = &o->overlays[i];
        NtCellSize size;
        status = card_size(card,&size);
        if (status != NT_RESULT_OK || card->hidden) continue;
        const NtCellRect rect = {card->origin,size};
        status = draw_card(v,context,whole,card,rect);
        if (status == NT_RESULT_OK) status = remember_rect(v,intersect(rect,whole),SIZE_MAX-i);
    }
    return status;
}

static uint64_t hit_link(const SceneView *v, NtCellPoint cell)
{
    for (size_t k = v->link_count; k-- > 0;)
        if (within(v->links[k].rect,cell.x,cell.y)) return v->links[k].node;
    return 0;
}

static NtGraphSceneHit hit_at(const SceneView *v, NtCellPoint cell)
{
    for (size_t k = v->rect_count; k-- > 0;) {
        if (!within(v->rects[k],cell.x,cell.y)) continue;
        const size_t index = v->rect_nodes[k];
        if (index < v->options.node_count)
            return (NtGraphSceneHit){.kind=NT_GRAPH_SCENE_NODE,.id=v->options.nodes[index].node.id};
        const uint64_t link = hit_link(v,cell);
        return link ? (NtGraphSceneHit){.kind=NT_GRAPH_SCENE_NODE,.id=link} :
                      (NtGraphSceneHit){.kind=NT_GRAPH_SCENE_OVERLAY,.id=(uint64_t)(SIZE_MAX-index)+1};
    }
    if (!v->raster) return (NtGraphSceneHit){0};
    NtSampledCell sampled;
    if (nt_layer_raster_cell(v->raster,cell,&sampled) != NT_RESULT_OK) return (NtGraphSceneHit){0};
    const uint64_t base = v->options.edge_tag.owner;
    if (sampled.owner > base && sampled.owner-base <= v->options.edge_count)
        return (NtGraphSceneHit){.kind=NT_GRAPH_SCENE_EDGE,.id=sampled.owner-base};
    return (NtGraphSceneHit){0};
}

static NtResult select_node(SceneView *v, uint64_t selected, uint64_t hovered, NtTimeUs now)
{
    NtGraphSceneOptions next = v->options;
    next.selected = selected;
    next.hovered = hovered;
    const NtCellSize cells = v->raster ? (NtCellSize){nt_layer_raster_samples(v->raster).columns/2,
                                                      nt_layer_raster_samples(v->raster).rows/4} : next.preferred;
    SceneView prepared;
    const NtResult status = prepare(v,&next,now,cells,true,&prepared);
    if (status != NT_RESULT_OK) return status;
    release_state(v,v->options.node_count,v->options.edge_count);
    *v = prepared;
    return NT_RESULT_OK;
}

static NtResult event(void *value, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    SceneView *v = value;
    if (nt_event_phase(context) != NT_EVENT_TARGET || event->kind != NT_EVENT_POINTER_DOWN ||
        event->data.pointer.button != NT_BUTTON_PRIMARY) return NT_RESULT_OK;
    NtCellPoint local;
    if (!nt_event_local_position(context,&local)) return NT_RESULT_OK;
    const NtGraphSceneHit hit = hit_at(v,local);
    if (hit.kind != NT_GRAPH_SCENE_NODE) return NT_RESULT_OK;
    reply->consume = true;
    const NtResult status = select_node(v,hit.id,v->options.hovered,event->at);
    if (status != NT_RESULT_OK) return status;
    reply->invalidate = NT_INVALIDATE_PAINT;
    const NtIntentField fields[] = {{.id=1,.value={.kind=NT_VALUE_U64,.as.u64=hit.id}}};
    return nt_event_emit_fields(context,NT_INTENT_GRAPH_SCENE_SELECTION,fields,1);
}

static void dispose(void *value)
{
    SceneView *v = value;
    const NtAllocator allocator = v->allocator;
    nt_layer_raster_destroy(v->raster);
    release_state(v,v->options.node_count,v->options.edge_count);
    nt_release(&allocator,v->links,v->link_capacity*sizeof(LinkSpan),NT_ALIGNMENT(LinkSpan));
    nt_release(&allocator,v,sizeof(*v),NT_ALIGNMENT(SceneView));
}

static const NtComponentOps scene_ops = {.measure=measure,.layout=layout,.update=update,.paint=paint,.event=event,.dispose=dispose};

NtResult nt_graph_scene_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                              const NtGraphSceneOptions *options, NtNodeId *out)
{
    if (!tree || !out || !options) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    if (!nt_node_null(parent)) {
        const NtResult result = nt_node_validate(tree,parent);
        if (result != NT_RESULT_OK) return result;
    }
    tree->busy = true;
    SceneView *state = nt_allocate(&tree->allocator,sizeof(*state),NT_ALIGNMENT(SceneView));
    NtResult result = state ? NT_RESULT_OK : NT_RESULT_ALLOCATION_FAILED;
    if (state) {
        *state = (SceneView){.allocator = tree->allocator};
        result = prepare(state,options,tree->watermark,options->preferred,false,state);
        if (result != NT_RESULT_OK) nt_release(&tree->allocator,state,sizeof(*state),NT_ALIGNMENT(SceneView));
    }
    tree->busy = false;
    if (result != NT_RESULT_OK) return result;
    NtNodeId node;
    result = nt_tree_mount(tree,parent,&scene_ops,state,mount,&node);
    if (result == NT_RESULT_OK) {
        state->mount = node;
        *out = node;
    } else {
        tree->busy = true;
        dispose(state);
        tree->busy = false;
    }
    return result;
}

static NtResult scene_node(const NtTree *tree, NtNodeId node, NtNode **out)
{
    const NtResult result = nt_node_validate(tree,node);
    if (result != NT_RESULT_OK) return result;
    NtNode *mount = &tree->nodes[node.slot];
    if (mount->ops.paint != paint) return NT_RESULT_INVALID_ARGUMENT;
    *out = mount;
    return NT_RESULT_OK;
}

static NtCellSize drawn_cells(const SceneView *v)
{
    if (!v->raster) return v->options.preferred;
    const NtCellSize samples = nt_layer_raster_samples(v->raster);
    return (NtCellSize){samples.columns/2,samples.rows/4};
}

NtResult nt_graph_scene_set(NtTree *tree, NtNodeId node, const NtGraphSceneOptions *options)
{
    if (!tree || !options) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    NtNode *mount;
    NtResult result = scene_node(tree,node,&mount);
    if (result != NT_RESULT_OK) return result;
    SceneView *state = mount->state, next;
    tree->busy = true;
    result = prepare(state,options,tree->watermark,drawn_cells(state),true,&next);
    if (result == NT_RESULT_OK) {
        release_state(state,state->options.node_count,state->options.edge_count);
        *state = next;
    }
    tree->busy = false;
    if (result != NT_RESULT_OK) return result;
    mount->updated = false;
    nt_tree_dirty(tree,NT_INVALIDATE_PAINT);
    return NT_RESULT_OK;
}

NtResult nt_graph_scene_positions(const NtTree *tree, NtNodeId node, const NtVec3 **positions, size_t *count)
{
    if (!tree || !positions) return NT_RESULT_INVALID_ARGUMENT;
    NtNode *mount;
    const NtResult result = scene_node(tree,node,&mount);
    if (result != NT_RESULT_OK) return result;
    const SceneView *state = mount->state;
    *positions = state->current;
    if (count) *count = state->options.node_count;
    return NT_RESULT_OK;
}

NtResult nt_graph_scene_select(NtTree *tree, NtNodeId node, uint64_t selected, uint64_t hovered)
{
    if (!tree) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    NtNode *mount;
    NtResult result = scene_node(tree,node,&mount);
    if (result != NT_RESULT_OK) return result;
    SceneView *state = mount->state;
    if ((selected && find(&state->options,selected) == SIZE_MAX) ||
        (hovered && find(&state->options,hovered) == SIZE_MAX)) return NT_RESULT_INVALID_ARGUMENT;
    tree->busy = true;
    result = select_node(state,selected,hovered,tree->watermark);
    tree->busy = false;
    if (result != NT_RESULT_OK) return result;
    mount->updated = false;
    nt_tree_dirty(tree,NT_INVALIDATE_PAINT);
    return NT_RESULT_OK;
}

NtResult nt_graph_scene_selection(const NtTree *tree, NtNodeId node, uint64_t *selected)
{
    if (!tree || !selected) return NT_RESULT_INVALID_ARGUMENT;
    NtNode *mount;
    const NtResult result = scene_node(tree,node,&mount);
    if (result != NT_RESULT_OK) return result;
    *selected = ((const SceneView *)mount->state)->options.selected;
    return NT_RESULT_OK;
}

NtResult nt_graph_scene_hit(const NtTree *tree, NtNodeId node, NtCellPoint cell, NtGraphSceneHit *out)
{
    if (!tree || !out) return NT_RESULT_INVALID_ARGUMENT;
    NtNode *mount;
    const NtResult result = scene_node(tree,node,&mount);
    if (result != NT_RESULT_OK) return result;
    *out = hit_at(mount->state,cell);
    return NT_RESULT_OK;
}

NtResult nt_graph_scene_event_decode(NtEventIntentView intent, uint64_t *node)
{
    const NtIntentField *fields = intent.fields;
    if (!node || intent.intent.kind != NT_INTENT_GRAPH_SCENE_SELECTION || intent.payload_kind != NT_INTENT_FIELDS ||
        intent.field_count != 1 || !fields || fields[0].id != 1 || fields[0].value.kind != NT_VALUE_U64 ||
        !fields[0].value.as.u64) return NT_RESULT_INVALID_ARGUMENT;
    *node = fields[0].value.as.u64;
    return NT_RESULT_OK;
}
