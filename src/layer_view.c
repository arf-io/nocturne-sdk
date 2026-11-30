/* Layer and backdrop views: spatial pictures as tree leaves. */
#include <nocturne/layer_view.h>

#include "controls_internal.h"
#include "heap_internal.h"

#include <string.h>

static NtResult measure_leaf(NtCellSize preferred, NtMeasureContext *context, NtConstraints bounds, NtCellSize *out)
{
    if (nt_measure_child_count(context)) return NT_RESULT_INVALID_ARGUMENT;
    *out = nt_control_fit(preferred, bounds);
    if (bounds.columns.bounded) out->columns = bounds.columns.max;
    if (bounds.rows.bounded) out->rows = bounds.rows.max;
    return NT_RESULT_OK;
}

static void cadence(NtUpdateInfo info, NtTimeUs every, NtUpdateReply *reply)
{
    if (!every || info.motion != NT_MOTION_FULL) return;
    reply->invalidate = NT_INVALIDATE_PAINT;
    const NtTimeUs wait = every - info.now % every;
    if (wait <= UINT64_MAX - info.now) reply->next = (NtDeadline){.scheduled = true, .at = info.now + wait};
}

static size_t utf8(uint32_t s, char out[4])
{
    if (s < 0x80) { out[0] = (char)s; return 1; }
    if (s < 0x800) { out[0] = (char)(0xc0 | s >> 6); out[1] = (char)(0x80 | (s & 63)); return 2; }
    if (s < 0x10000) {
        out[0] = (char)(0xe0 | s >> 12); out[1] = (char)(0x80 | ((s >> 6) & 63)); out[2] = (char)(0x80 | (s & 63));
        return 3;
    }
    out[0] = (char)(0xf0 | s >> 18); out[1] = (char)(0x80 | ((s >> 12) & 63));
    out[2] = (char)(0x80 | ((s >> 6) & 63)); out[3] = (char)(0x80 | (s & 63));
    return 4;
}

static void *copy_array(const NtAllocator *allocator, const void *from, size_t count, size_t size, NtResult *r)
{
    if (!count || *r) return NULL;
    void *to = nt_heap_alloc(allocator, count * size);
    if (!to) { *r = NT_RESULT_ALLOCATION_FAILED; return NULL; }
    memcpy(to, from, count * size);
    return to;
}

/* ---- layer view ---- */

typedef struct LayerView {
    NtAllocator allocator;
    NtLayerViewOptions options;
    NtBackdropLayer *backdrop;
    NtLayerViewDraw *draws;
    NtLayerViewPaint *paints;
} LayerView;

static void layer_release(LayerView *v)
{
    nt_heap_free(&v->allocator, v->backdrop);
    nt_heap_free(&v->allocator, v->draws);
    nt_heap_free(&v->allocator, v->paints);
}

static void dispose_layer(void *value)
{
    LayerView *v = value;
    const NtAllocator a = v->allocator;
    layer_release(v);
    nt_heap_free(&a, v);
}

static NtResult layer_copy(const NtAllocator *allocator, const NtLayerViewOptions *o, LayerView *v)
{
    if (!o || (o->backdrop_count && !o->backdrop) || (o->draw_count && !o->draws) || (o->paint_count && !o->paints))
        return NT_RESULT_INVALID_ARGUMENT;
    for (size_t i = 0; i < o->draw_count; i++) if (!o->draws[i].draw) return NT_RESULT_INVALID_ARGUMENT;
    for (size_t i = 0; i < o->paint_count; i++) if (!o->paints[i].paint) return NT_RESULT_INVALID_ARGUMENT;
    NtResult r = NT_RESULT_OK;
    *v = (LayerView){*allocator, *o, NULL, NULL, NULL};
    v->backdrop = copy_array(allocator, o->backdrop, o->backdrop_count, sizeof *o->backdrop, &r);
    v->draws = copy_array(allocator, o->draws, o->draw_count, sizeof *o->draws, &r);
    v->paints = copy_array(allocator, o->paints, o->paint_count, sizeof *o->paints, &r);
    if (r) { layer_release(v); return r; }
    v->options.backdrop = v->backdrop;
    v->options.draws = v->draws;
    v->options.paints = v->paints;
    return NT_RESULT_OK;
}

static NtResult measure_layer(const void *value, NtMeasureContext *context, NtConstraints bounds, NtCellSize *out)
{
    return measure_leaf(((const LayerView *)value)->options.preferred, context, bounds, out);
}

static NtResult update_layer(void *value, NtUpdateInfo info, NtUpdateReply *reply)
{
    const NtLayerViewOptions *o = &((const LayerView *)value)->options;
    cadence(info, o->frame_us ? o->frame_us : nt_backdrop_animates(o->backdrop, o->backdrop_count, &o->backdrop_view) ? 33333 : 0, reply);
    return NT_RESULT_OK;
}

static NtResult write_cells(NtPaintContext *paint, const NtCellLayer *cells, bool skip_spaces)
{
    const NtCellSize size = nt_cell_layer_size(cells);
    for (int32_t y = 0; y < (int32_t)size.rows; ++y)
        for (int32_t x = 0; x < (int32_t)size.columns; ++x) {
            NtLayerCell cell;
            NtResult r = nt_cell_layer_get(cells, (NtCellPoint){x, y}, &cell);
            if (!r) r = nt_paint_fill(paint, (NtCellRect){{x, y}, {1, 1}}, cell.background);
            if (!r && !(skip_spaces && cell.scalar == 32)) {
                char bytes[4];
                r = nt_paint_glyph(paint, (NtCellPoint){x, y}, (NtByteView){bytes, utf8(cell.scalar, bytes)}, 1,
                                   (NtCellStyle){.foreground = cell.foreground, .background = cell.background});
            }
            if (r) return r;
        }
    return NT_RESULT_OK;
}

static uint32_t first_scalar(const char *g, size_t n)
{
    const unsigned char *b = (const unsigned char *)g;
    if (!n) return 32;
    if (n == 1) return b[0];
    if (n == 2) return ((b[0] & 31u) << 6) | (b[1] & 63u);
    if (n == 3) return ((b[0] & 15u) << 12) | ((b[1] & 63u) << 6) | (b[2] & 63u);
    return ((b[0] & 7u) << 18) | ((b[1] & 63u) << 12) | ((b[2] & 63u) << 6) | (b[3] & 63u);
}

static NtResult paint_layer(const void *value, NtPaintContext *paint, NtCellSize assigned)
{
    const LayerView *v = value;
    const NtLayerRasterOptions *o = &v->options.raster;
    if (!assigned.columns || !assigned.rows) return NT_RESULT_OK;
    const NtLayerViewFrame frame = {.cells = assigned, .now = nt_paint_time(paint), .motion = nt_paint_motion(paint)};
    const NtLayerRasterOptions ro = {.cells = assigned, .layers = o->layers, .kept_layers = o->kept_layers, .depth_scale = o->depth_scale, .merge_depth = o->merge_depth, .sampling = o->sampling};
    const NtAllocator *allocator = nt_allocator_arg(&v->allocator);
    NtLayerRaster *raster = NULL;
    NtCellLayer *cells = NULL;
    NtResult r = nt_layer_raster_create(allocator, &ro, &raster);
    if (!r) r = nt_layer_raster_clear(raster, v->options.background);
    if (!r && v->options.backdrop_count) {
        NtBackdropView view = v->options.backdrop_view;
        view.size = assigned;
        view.time = frame.now;
        view.target = raster;
        r = nt_backdrop_render(v->options.backdrop, v->options.backdrop_count, &view, NULL);
    }
    for (size_t i = 0; !r && i < v->options.draw_count; i++) r = v->options.draws[i].draw(v->options.draws[i].user, raster, &frame);
    if (!r) r = nt_cell_layer_create(allocator, assigned, &cells);
    for (int32_t y = 0; !r && y < (int32_t)assigned.rows; ++y)
        for (int32_t x = 0; !r && x < (int32_t)assigned.columns; ++x) {
            NtSampledCell cell;
            r = nt_layer_raster_cell_with(raster, (NtCellPoint){x, y}, v->options.resolve, v->options.resolve_user, &cell);
            if (!r) r = nt_cell_layer_set(cells, (NtCellPoint){x, y},
                                          (NtLayerCell){.scalar = first_scalar(cell.glyph, cell.glyph_size), .foreground = cell.style.foreground,
                                                        .background = cell.style.background});
        }
    for (size_t i = 0; !r && i < v->options.paint_count; i++) r = v->options.paints[i].paint(v->options.paints[i].user, cells, &frame);
    if (!r) r = write_cells(paint, cells, v->options.skip_spaces);
    nt_cell_layer_destroy(cells);
    nt_layer_raster_destroy(raster);
    return r;
}

static const NtComponentOps layer_ops = {.measure = measure_layer, .layout = nt_control_leaf, .update = update_layer, .paint = paint_layer, .event = NULL, .dispose = dispose_layer};

NtResult nt_layer_view_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount, const NtLayerViewOptions *options,
                             NtNodeId *out)
{
    NtResult r = nt_control_validate_mount(tree, parent, out);
    if (r != NT_RESULT_OK) return r;
    tree->busy = true;
    LayerView *v = nt_heap_alloc(&tree->allocator, sizeof *v);
    r = v ? layer_copy(&tree->allocator, options, v) : NT_RESULT_ALLOCATION_FAILED;
    tree->busy = false;
    if (r) { nt_heap_free(&tree->allocator, v); return r; }
    r = nt_tree_mount(tree, parent, &layer_ops, v, mount, out);
    if (r) dispose_layer(v);
    return r;
}

NtResult nt_layer_view_set(NtTree *tree, NtNodeId node, const NtLayerViewOptions *options)
{
    if (!tree) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    void *state;
    NtResult r = nt_control_lookup(tree, node, &layer_ops, &state);
    if (r) return r;
    LayerView *v = state, next;
    tree->busy = true;
    r = layer_copy(&v->allocator, options, &next);
    tree->busy = false;
    if (r) return r;
    layer_release(v);
    *v = next;
    nt_tree_dirty(tree, NT_INVALIDATE_LAYOUT);
    return NT_RESULT_OK;
}
