#include <nocturne/cell_layer.h>
#include <nocturne/shade.h>
#include <nocturne/text.h>

#include "allocator.h"

#include <math.h>
#include <string.h>

struct NtCellLayer {
    NtAllocator allocator;
    NtCellSize size;
    NtLayerCell *cells;
};
NT_DECLARE_ALIGNMENT(NtCellLayer);
NT_DECLARE_ALIGNMENT(NtLayerCell);

static const NtLayerCell empty_cell = {.scalar=32,.foreground={0,0,0,255},.background={0,0,0,255}};

static bool valid_scalar(uint32_t scalar)
{
    return scalar <= 0x10ffff && (scalar < 0xd800 || scalar > 0xdfff);
}

NtResult nt_cell_layer_create(const NtAllocator *provided, NtCellSize size, NtCellLayer **out)
{
    NtAllocator allocator;
    if (!out || !nt_allocator_get(provided,&allocator)) return NT_RESULT_INVALID_ARGUMENT;
    if (size.columns > INT32_MAX || size.rows > INT32_MAX ||
        (size.rows && size.columns > SIZE_MAX/sizeof(NtLayerCell)/size.rows))
        return NT_RESULT_OUT_OF_RANGE;
    const size_t count = (size_t)size.columns*size.rows;
    NtCellLayer *layer = nt_allocate(&allocator,sizeof(*layer),NT_ALIGNMENT(NtCellLayer));
    if (!layer) return NT_RESULT_ALLOCATION_FAILED;
    NtLayerCell *cells = NULL;
    if (count) {
        cells = nt_allocate(&allocator,count*sizeof(*cells),NT_ALIGNMENT(NtLayerCell));
        if (!cells) {
            nt_release(&allocator,layer,sizeof(*layer),NT_ALIGNMENT(NtCellLayer));
            return NT_RESULT_ALLOCATION_FAILED;
        }
        for (size_t i = 0; i < count; ++i) cells[i] = empty_cell;
    }
    *layer = (NtCellLayer){allocator,size,cells};
    *out = layer;
    return NT_RESULT_OK;
}

void nt_cell_layer_destroy(NtCellLayer *layer)
{
    if (!layer) return;
    const NtAllocator allocator = layer->allocator;
    if (layer->cells)
        nt_release(&allocator,layer->cells,(size_t)layer->size.columns*layer->size.rows*sizeof(NtLayerCell),
                   NT_ALIGNMENT(NtLayerCell));
    nt_release(&allocator,layer,sizeof(*layer),NT_ALIGNMENT(NtCellLayer));
}

NtCellSize nt_cell_layer_size(const NtCellLayer *layer)
{
    return layer ? layer->size : (NtCellSize){0,0};
}

static NtRgba opaque(NtRgba color)
{
    color.alpha = 255;
    return color;
}

static NtLayerCell normalized(NtLayerCell cell)
{
    cell.foreground = opaque(cell.foreground);
    cell.background = opaque(cell.background);
    return cell;
}

NtResult nt_cell_layer_fill(NtCellLayer *layer, NtLayerCell cell)
{
    if (!layer || !valid_scalar(cell.scalar)) return NT_RESULT_INVALID_ARGUMENT;
    const size_t count = (size_t)layer->size.columns*layer->size.rows;
    for (size_t i = 0; i < count; ++i) layer->cells[i] = normalized(cell);
    return NT_RESULT_OK;
}

static NtLayerCell *at(const NtCellLayer *layer, int64_t x, int64_t y)
{
    if (x < 0 || y < 0 || x >= layer->size.columns || y >= layer->size.rows) return NULL;
    return &layer->cells[(size_t)y*layer->size.columns+(size_t)x];
}

NtResult nt_cell_layer_get(const NtCellLayer *layer, NtCellPoint point, NtLayerCell *out)
{
    if (!layer || !out) return NT_RESULT_INVALID_ARGUMENT;
    const NtLayerCell *cell = at(layer,point.x,point.y);
    if (!cell) return NT_RESULT_OUT_OF_RANGE;
    *out = *cell;
    return NT_RESULT_OK;
}

NtResult nt_cell_layer_set(NtCellLayer *layer, NtCellPoint point, NtLayerCell value)
{
    if (!layer || !valid_scalar(value.scalar)) return NT_RESULT_INVALID_ARGUMENT;
    NtLayerCell *cell = at(layer,point.x,point.y);
    if (!cell) return NT_RESULT_OUT_OF_RANGE;
    *cell = normalized(value);
    return NT_RESULT_OK;
}

static size_t encode(uint32_t scalar, char out[4])
{
    if (scalar < 0x80) { out[0] = (char)scalar; return 1; }
    if (scalar < 0x800) {
        out[0] = (char)(0xc0|(scalar >> 6)); out[1] = (char)(0x80|(scalar & 63));
        return 2;
    }
    if (scalar < 0x10000) {
        out[0] = (char)(0xe0|(scalar >> 12)); out[1] = (char)(0x80|((scalar >> 6) & 63));
        out[2] = (char)(0x80|(scalar & 63));
        return 3;
    }
    out[0] = (char)(0xf0|(scalar >> 18)); out[1] = (char)(0x80|((scalar >> 12) & 63));
    out[2] = (char)(0x80|((scalar >> 6) & 63)); out[3] = (char)(0x80|(scalar & 63));
    return 4;
}

static uint32_t decode(NtByteView glyph)
{
    const unsigned char *b = (const unsigned char *)glyph.data;
    if (!glyph.count) return 32;
    if (b[0] < 0x80) return b[0];
    if (glyph.count >= 2 && (b[0] & 0xe0) == 0xc0) return ((b[0] & 31u) << 6)|(b[1] & 63u);
    if (glyph.count >= 3 && (b[0] & 0xf0) == 0xe0)
        return ((b[0] & 15u) << 12)|((b[1] & 63u) << 6)|(b[2] & 63u);
    if (glyph.count >= 4)
        return ((b[0] & 7u) << 18)|((b[1] & 63u) << 12)|((b[2] & 63u) << 6)|(b[3] & 63u);
    return 0xfffd;
}

/* The layer's stock rules. */
static NtMixRules stocked(NtMixRules rules)
{
    if (rules.rounding == NT_MIX_ROUND_STOCK) rules.rounding = NT_MIX_ROUND_WEIGHTED;
    if (rules.flatten == NT_FLATTEN_STOCK) rules.flatten = NT_FLATTEN_HALF_BLOCKS;
    return rules;
}

static NtRgba mix(NtRgba a, NtRgba b, double t, const NtMixRules *rules)
{
    return opaque(nt_rgba_mix(a,b,t,rules));
}

static NtRgba flatten_cell(const NtLayerCell *cell, const NtMixRules *rules)
{
    char bytes[4];
    return nt_glyph_flatten((NtByteView){bytes,encode(cell->scalar,bytes)},
                            (NtCellStyle){.foreground=cell->foreground,.background=cell->background},rules);
}

NtResult nt_cell_layer_read_frame(NtCellLayer *layer, const NtFrame *frame)
{
    if (!layer || !frame) return NT_RESULT_INVALID_ARGUMENT;
    const NtCellSize size = nt_frame_size(frame);
    if (size.columns != layer->size.columns || size.rows != layer->size.rows) return NT_RESULT_INVALID_ARGUMENT;
    for (uint32_t y = 0; y < size.rows; ++y)
        for (uint32_t x = 0; x < size.columns; ++x) {
            NtCellView view;
            const NtResult status = nt_frame_cell(frame,(NtCellPoint){(int32_t)x,(int32_t)y},&view);
            if (status != NT_RESULT_OK) return status;
            const bool lead = view.lead.x == (int32_t)x && view.lead.y == (int32_t)y;
            layer->cells[(size_t)y*size.columns+x] = normalized((NtLayerCell){
                .scalar=lead ? decode(view.glyph) : 32,.foreground=view.style.foreground,.background=view.style.background});
        }
    return NT_RESULT_OK;
}

NtResult nt_cell_layer_write_frame(const NtCellLayer *layer, NtFrame *frame)
{
    if (!layer || !frame) return NT_RESULT_INVALID_ARGUMENT;
    const NtCellSize size = nt_frame_size(frame);
    if (size.columns != layer->size.columns || size.rows != layer->size.rows) return NT_RESULT_INVALID_ARGUMENT;
    for (uint32_t y = 0; y < size.rows; ++y)
        for (uint32_t x = 0; x < size.columns; ++x) {
            const NtLayerCell *cell = &layer->cells[(size_t)y*size.columns+x];
            char bytes[4];
            const NtByteView glyph = {bytes,encode(cell->scalar,bytes)};
            const NtResult status = nt_frame_set_glyph(frame,(NtCellPoint){(int32_t)x,(int32_t)y},glyph,1,
                                                       (NtCellStyle){.foreground=cell->foreground,.background=cell->background},0);
            if (status != NT_RESULT_OK) return status;
        }
    return NT_RESULT_OK;
}

static bool valid_unit(double alpha)
{
    return alpha == alpha;
}

static void stamp(NtLayerCell *cell, uint32_t scalar, NtRgba color, double alpha, const NtMixRules *rules)
{
    const NtRgba under = flatten_cell(cell,rules);
    cell->scalar = scalar;
    cell->foreground = mix(under,color,alpha,rules);
    cell->background = under;
}

NtResult nt_cell_layer_glyph(NtCellLayer *layer, NtCellPoint point, uint32_t scalar, NtRgba color,
                             double alpha, NtMixRules rules)
{
    if (!layer || !valid_scalar(scalar) || !nt_mix_rules_valid(&rules) || !valid_unit(alpha))
        return NT_RESULT_INVALID_ARGUMENT;
    rules = stocked(rules);
    NtLayerCell *cell = at(layer,point.x,point.y);
    if (cell) stamp(cell,scalar,color,alpha,&rules);
    return NT_RESULT_OK;
}

NtResult nt_cell_layer_tint(NtCellLayer *layer, NtCellPoint point, NtRgba color, double alpha,
                            bool flatten, NtMixRules rules)
{
    if (!layer || !nt_mix_rules_valid(&rules) || !valid_unit(alpha)) return NT_RESULT_INVALID_ARGUMENT;
    rules = stocked(rules);
    NtLayerCell *cell = at(layer,point.x,point.y);
    if (cell) cell->background = mix(flatten ? flatten_cell(cell,&rules) : cell->background,color,alpha,&rules);
    return NT_RESULT_OK;
}

static void dot(NtCellLayer *layer, int64_t x, int64_t y, NtRgba color, double alpha, const NtMixRules *rules)
{
    static const uint32_t bits[8] = {1,8,2,16,4,32,64,128};
    if (x < 0 || y < 0) return;
    NtLayerCell *cell = at(layer,x/2,y/4);
    if (!cell) return;
    if (cell->scalar < 0x2800 || cell->scalar > 0x28ff) {
        cell->background = flatten_cell(cell,rules);
        cell->scalar = 0x2800;
    }
    cell->scalar |= bits[(y%4)*2+x%2];
    cell->foreground = mix(cell->background,color,alpha,rules);
}

NtResult nt_cell_layer_dot(NtCellLayer *layer, NtCellPoint sample, NtRgba color, double alpha,
                           NtMixRules rules)
{
    if (!layer || !nt_mix_rules_valid(&rules) || !valid_unit(alpha)) return NT_RESULT_INVALID_ARGUMENT;
    rules = stocked(rules);
    dot(layer,sample.x,sample.y,color,alpha,&rules);
    return NT_RESULT_OK;
}

static void rounded_dot(NtCellLayer *layer, double x, double y, NtRgba color, double alpha,
                        const NtMixRules *rules)
{
    x = floor(x+.5);
    y = floor(y+.5);
    if (x < 0 || y < 0 || x >= layer->size.columns*2.0 || y >= layer->size.rows*4.0) return;
    dot(layer,(int64_t)x,(int64_t)y,color,alpha,rules);
}

NtResult nt_cell_layer_line(NtCellLayer *layer, double x0, double y0, double x1, double y1,
                            NtRgba color, double alpha, NtMixRules rules)
{
    if (!layer || !nt_mix_rules_valid(&rules) || !valid_unit(alpha) || !isfinite(x0) || !isfinite(y0) ||
        !isfinite(x1) || !isfinite(y1))
        return NT_RESULT_INVALID_ARGUMENT;
    rules = stocked(rules);
    x0 *= 2; x1 *= 2; y0 *= 4; y1 *= 4;
    const double dx = x1-x0, dy = y1-y0;
    double lo = 0, hi = 1;
    const double ps[4] = {-dx,dx,-dy,dy};
    const double qs[4] = {x0,layer->size.columns*2.0-1-x0,y0,layer->size.rows*4.0-1-y0};
    for (int i = 0; i < 4; ++i) {
        const double p = ps[i], q = qs[i];
        if (!p && q < 0) return NT_RESULT_OK;
        if (!p) continue;
        const double v = q/p;
        if (p < 0) { if (v > lo) lo = v; }
        else if (v < hi) hi = v;
        if (lo > hi) return NT_RESULT_OK;
    }
    const double ax = floor(x0+lo*dx+.5), ay = floor(y0+lo*dy+.5);
    const double bx = floor(x0+hi*dx+.5), by = floor(y0+hi*dy+.5);
    double n = fabs(bx-ax);
    if (n < fabs(by-ay)) n = fabs(by-ay);
    if (n < 1) n = 1;
    for (uint64_t j = 0; j <= (uint64_t)n; ++j)
        rounded_dot(layer,ax+(bx-ax)*j/n,ay+(by-ay)*j/n,color,alpha,&rules);
    return NT_RESULT_OK;
}

NtCellCompositeOptions nt_cell_composite_options_default(void)
{
    return (NtCellCompositeOptions){.foreground_weight=1,.background_weight=1,.key={0,0,0,255}};
}

static bool same_rgb(NtRgba a, NtRgba b)
{
    return a.red == b.red && a.green == b.green && a.blue == b.blue;
}

NtResult nt_cell_layer_composite(NtCellLayer *host, const NtCellLayer *source,
                                 const NtCellCompositeOptions *options)
{
    if (!host || !source || !options || !nt_mix_rules_valid(&options->rules) ||
        !isfinite(options->origin_x) || !isfinite(options->origin_y) ||
        !valid_unit(options->foreground_weight) || !valid_unit(options->background_weight))
        return NT_RESULT_INVALID_ARGUMENT;
    const NtMixRules rules = stocked(options->rules);
    for (uint32_t y = 0; y < source->size.rows; ++y)
        for (uint32_t x = 0; x < source->size.columns; ++x) {
            const NtLayerCell *cell = &source->cells[(size_t)y*source->size.columns+x];
            const bool background = !same_rgb(cell->background,options->key);
            const bool glyph = cell->scalar != 32 && !same_rgb(cell->foreground,options->key);
            if (!background && !glyph) continue;
            int64_t tx, ty;
            if (options->placement.place) {
                NtCellPoint to;
                if (!options->placement.place(options->placement.context,(NtCellPoint){(int32_t)x,(int32_t)y},&to))
                    continue;
                tx = to.x;
                ty = to.y;
            } else {
                const double fx = floor(options->origin_x+x-options->pivot.x+.5);
                const double fy = floor(options->origin_y+y-options->pivot.y+.5);
                if (fx < 0 || fy < 0 || fx >= host->size.columns || fy >= host->size.rows) continue;
                tx = (int64_t)fx;
                ty = (int64_t)fy;
            }
            NtLayerCell *target = at(host,tx,ty);
            if (!target) continue;
            if (background)
                target->background = mix(flatten_cell(target,&rules),cell->background,options->background_weight,&rules);
            if (glyph) stamp(target,cell->scalar,cell->foreground,options->foreground_weight,&rules);
        }
    return NT_RESULT_OK;
}

NtResult nt_cell_layer_shade(NtCellLayer *layer, NtCellRect bounds, NtTimeUs now, NtMotionPolicy motion,
                             NtMixRules rules, NtCellShade shade, void *context)
{
    if (!layer || !shade || !nt_mix_rules_valid(&rules) || (motion != NT_MOTION_FULL && motion != NT_MOTION_REDUCED))
        return NT_RESULT_INVALID_ARGUMENT;
    const NtMixRules stock = stocked(rules);
    int64_t x0 = bounds.origin.x, y0 = bounds.origin.y;
    int64_t x1 = x0+bounds.size.columns, y1 = y0+bounds.size.rows;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > layer->size.columns) x1 = layer->size.columns;
    if (y1 > layer->size.rows) y1 = layer->size.rows;
    for (int64_t y = y0; y < y1; ++y)
        for (int64_t x = x0; x < x1; ++x) {
            NtLayerCell *cell = at(layer,x,y);
            char bytes[4];
            const NtShadeSample sample = {
                .position={(int32_t)(x-bounds.origin.x),(int32_t)(y-bounds.origin.y)},.size=bounds.size,.now=now,.motion=motion,
                .below={.glyph={bytes,encode(cell->scalar,bytes)},.columns=1,
                        .style={.foreground=cell->foreground,.background=cell->background}},
                .cell={(int32_t)x,(int32_t)y},.rules=&stock};
            NtShadeCell out = sample.below;
            bool keep = true;
            const NtResult status = shade(context,&sample,&out,&keep);
            if (status != NT_RESULT_OK) return status;
            if (!keep) continue;
            uint32_t scalar = 32;
            if (out.glyph.count) {
                size_t offset = 0;
                if (!out.glyph.data || nt_utf8_decode(out.glyph,&offset,&scalar) != NT_RESULT_OK || offset != out.glyph.count)
                    return NT_RESULT_INVALID_ARGUMENT;
            }
            *cell = normalized((NtLayerCell){.scalar=scalar,.foreground=out.style.foreground,.background=out.style.background});
        }
    return NT_RESULT_OK;
}
