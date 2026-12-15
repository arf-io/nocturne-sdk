#include <nocturne/paint_mix.h>
#include <nocturne/text.h>

#include "controls_internal.h"
#include "surface_internal.h"

#include <math.h>
#include <string.h>

static const NtMixRules *rules_of(const NtMixOptions *options)
{
    return options ? &options->rules : NULL;
}

static NtRgba mix_with(const NtMixOptions *options, NtRgba from, NtRgba to, double alpha)
{
    return nt_rgba_mix(from,to,alpha,rules_of(options));
}

static NtGlyphInk classify(const NtMixOptions *options, NtByteView glyph)
{
    return options && options->rules.classify ? options->rules.classify(options->rules.user,glyph) : nt_glyph_ink(glyph);
}

static NtRgba opaque(NtRgba color)
{
    color.alpha = 255;
    return color;
}

bool nt_paint_peek(const NtPaintContext *paint, NtCellPoint local, NtCellView *out)
{
    if (!paint || !out) return false;
    double weight;
    if (nt_surface_coverage(paint->surface,local,&weight) != NT_RESULT_OK || !(weight > 0)) return false;
    const NtCellPoint origin = paint->surface->bounds.origin;
    const int64_t x = (int64_t)origin.x + local.x, y = (int64_t)origin.y + local.y;
    if (x < 0 || y < 0 || x > INT32_MAX || y > INT32_MAX) return false;
    return nt_frame_cell(paint->surface->frame,(NtCellPoint){(int32_t)x,(int32_t)y},out) == NT_RESULT_OK;
}


/* Rewrite the existing single-column glyph at a cell with new colors,
 * keeping its owner. Wide glyphs and long clusters keep their ink. */
static NtResult restyle(NtPaintContext *paint, NtCellPoint local, const NtCellView *cell, NtCellStyle style)
{
    char copy[64];
    if (cell->glyph_columns != 1 || cell->glyph.count > sizeof(copy)) return NT_RESULT_OK;
    memcpy(copy,cell->glyph.data,cell->glyph.count);
    return nt_surface_glyph(paint->surface,local,(NtByteView){copy,cell->glyph.count},1,style,cell->owner);
}

NtResult nt_paint_mix_fill(NtPaintContext *paint, NtCellRect bounds, NtRgba color, double alpha,
                           const NtMixOptions *options)
{
    if (!paint || !isfinite(alpha) || (options && (options->ink > NT_MIX_INK_ALL ||
        options->erase > NT_MIX_ERASE_ALL || !nt_mix_rules_valid(&options->rules))))
        return NT_RESULT_INVALID_ARGUMENT;
    const NtMixInk ink = options ? options->ink : NT_MIX_INK_KEEP;
    const NtMixErase erase = options ? options->erase : NT_MIX_ERASE_NONE;
    const int64_t right = (int64_t)bounds.origin.x + bounds.size.columns;
    const int64_t bottom = (int64_t)bounds.origin.y + bounds.size.rows;
    const NtCellRect clip = nt_paint_clip(paint);
    const int64_t x0 = bounds.origin.x > clip.origin.x ? bounds.origin.x : clip.origin.x;
    const int64_t y0 = bounds.origin.y > clip.origin.y ? bounds.origin.y : clip.origin.y;
    const int64_t x1 = right < (int64_t)clip.origin.x + clip.size.columns ? right :
        (int64_t)clip.origin.x + clip.size.columns;
    const int64_t y1 = bottom < (int64_t)clip.origin.y + clip.size.rows ? bottom :
        (int64_t)clip.origin.y + clip.size.rows;
    for (int64_t y = y0; y < y1; ++y) {
        for (int64_t x = x0; x < x1; ++x) {
            const NtCellPoint local = {(int32_t)x,(int32_t)y};
            NtCellView cell;
            if (!nt_paint_peek(paint,local,&cell)) continue;
            const NtRgba background = opaque(mix_with(options,cell.style.background,color,alpha));
            NtResult result = nt_surface_ground(paint->surface,(NtCellRect){local,{1,1}},background,paint->owner);
            if (result != NT_RESULT_OK) return result;
            if (!cell.glyph.count || cell.lead.x != paint->surface->bounds.origin.x + local.x) continue;
            const NtGlyphInk kind = classify(options,cell.glyph);
            if (erase == NT_MIX_ERASE_ALL || (erase == NT_MIX_ERASE_TEXT && !kind.decorative)) {
                result = nt_surface_erase_glyph(paint->surface,local);
            } else if (ink == NT_MIX_INK_ALL || (ink == NT_MIX_INK_TINTED && kind.tint)) {
                const NtCellStyle style = {.foreground=opaque(mix_with(options,cell.style.foreground,color,alpha)),.background=background};
                result = restyle(paint,local,&cell,style);
            }
            if (result != NT_RESULT_OK) return result;
        }
    }
    return NT_RESULT_OK;
}

NtResult nt_paint_mix_cell(NtPaintContext *paint, NtCellPoint lead, NtByteView glyph, NtTint ink, NtTint scrim,
                           const NtMixOptions *options)
{
    if (!paint || !isfinite(ink.alpha) || !isfinite(scrim.alpha) || !glyph.count || !glyph.data ||
        (options && !nt_mix_rules_valid(&options->rules)))
        return NT_RESULT_INVALID_ARGUMENT;
    if (!(ink.alpha > 0)) return NT_RESULT_OK;
    /* Under a width policy a wide cluster takes two columns, both in the
     * lead cell's colors; without one every glyph takes one. */
    uint8_t columns = 1;
    NtGlyphMetrics metrics;
    if (options && options->width.ambiguous && options->width.emoji &&
        nt_glyph_measure(glyph,options->width,&metrics) == NT_RESULT_OK && metrics.columns > 1) columns = 2;
    NtCellView cell;
    if (!nt_paint_peek(paint,lead,&cell)) return NT_RESULT_OK;
    NtRgba background = nt_glyph_flatten(cell.glyph,cell.style,rules_of(options));
    if (scrim.alpha > 0) background = opaque(mix_with(options,background,scrim.color,scrim.alpha));
    /* The node's paint hook listens on the surface and sees this glyph there. */
    const NtCellStyle style = {.foreground=opaque(mix_with(options,background,ink.color,ink.alpha)),.background=background};
    return nt_surface_glyph(paint->surface,lead,glyph,columns,style,paint->owner);
}

NtResult nt_paint_mix_glyph(NtPaintContext *paint, NtCellPoint lead, NtByteView glyph, NtRgba color,
                            double alpha, const NtMixOptions *options)
{
    return nt_paint_mix_cell(paint,lead,glyph,(NtTint){.color=color,.alpha=alpha},(NtTint){.color={0},.alpha=0},options);
}

/* ---- Layers ---------------------------------------------------------- */

typedef enum LayerKind { TEXT_LAYER, FRAME_LAYER } LayerKind;
typedef struct Layer {
    NtAllocator allocator;
    LayerKind kind;
    NtMixTextOptions text;
    NtMixFrameOptions frame;
    char *bytes;
    size_t count;
} Layer;
NT_DECLARE_ALIGNMENT(Layer);

static NtResult measure_layer(const void *value, NtMeasureContext *context, NtConstraints bounds, NtCellSize *out)
{
    (void)value;
    if (nt_measure_child_count(context)) return NT_RESULT_INVALID_ARGUMENT;
    *out = (NtCellSize){bounds.columns.bounded ? bounds.columns.max : 0,bounds.rows.bounded ? bounds.rows.max : 0};
    return NT_RESULT_OK;
}

static NtTimeUs layer_cadence(const Layer *l)
{
    return l->kind == TEXT_LAYER ? l->text.repaint_us : l->frame.repaint_us;
}

static NtResult update_layer(void *value, NtUpdateInfo info, NtUpdateReply *reply)
{
    const NtTimeUs step = layer_cadence(value);
    if (!step || info.motion != NT_MOTION_FULL) return NT_RESULT_OK;
    reply->invalidate = NT_INVALIDATE_PAINT;
    const NtTimeUs wait = step - info.now % step;
    if (wait <= UINT64_MAX - info.now) reply->next = (NtDeadline){.scheduled=true,.at=info.now + wait};
    return NT_RESULT_OK;
}

static NtResult layer_cell(NtPaintContext *paint, NtCellPoint at, NtByteView glyph, NtTint ink, NtTint scrim,
                           NtMixInkAt ink_at, void *user, size_t index, const NtMixOptions *mix)
{
    if (ink_at) {
        const NtResult r = ink_at(user,at,index,nt_paint_time(paint),&ink);
        if (r != NT_RESULT_OK) return r;
    }
    return nt_paint_mix_cell(paint,at,glyph,ink,scrim,mix);
}

static NtResult paint_text_layer(const Layer *l, NtPaintContext *paint, NtCellSize size)
{
    const NtMixTextOptions *o = &l->text;
    const NtByteView text = {l->bytes,l->count};
    NtGraphemeIterator it;
    NtResult r = nt_grapheme_iterator_init(&it,text);
    int64_t x = 0, y = 0;
    size_t index = 0;
    NtByteSpan span;
    bool more;
    while (r == NT_RESULT_OK && (r = nt_grapheme_iterator_next(&it,&span,&more)) == NT_RESULT_OK && more) {
        const NtByteView glyph = {text.data + span.begin,span.end - span.begin};
        if (glyph.data[0] == '\n' || (glyph.count == 2 && glyph.data[0] == '\r')) { x = 0; ++y; ++index; continue; }
        if (x < size.columns && y < size.rows)
            r = layer_cell(paint,(NtCellPoint){(int32_t)x,(int32_t)y},glyph.data[0] == '\t' ? (NtByteView){" ",1} : glyph,
                           o->ink,o->scrim,o->ink_at,o->user,index,&o->mix);
        ++x;
        ++index;
    }
    return r;
}

static NtResult paint_frame_layer(const Layer *l, NtPaintContext *paint, NtCellSize size)
{
    const NtMixFrameOptions *o = &l->frame;
    if (size.columns < 2 || size.rows < 2) return NT_RESULT_OK;
    const NtBorderGlyphs stock = nt_border_glyphs(NT_BORDER_SQUARE);
    #define STROKE(m) (o->glyphs.m.length ? (NtByteView){o->glyphs.m.utf8,o->glyphs.m.length} : \
                       (NtByteView){stock.m.utf8,stock.m.length})
    const NtByteView h = STROKE(horizontal), v = STROKE(vertical), tl = STROKE(top_left), tr = STROKE(top_right),
                     bl = STROKE(bottom_left), br = STROKE(bottom_right);
    #undef STROKE
    const uint32_t w = size.columns, ht = size.rows;
    NtResult r = NT_RESULT_OK;
    for (uint32_t i = 0; i < w && r == NT_RESULT_OK; ++i) {
        r = layer_cell(paint,(NtCellPoint){(int32_t)i,0},i == 0 ? tl : i == w - 1 ? tr : h,o->ink,o->scrim,o->ink_at,
                       o->user,i,&o->mix);
        if (r == NT_RESULT_OK)
            r = layer_cell(paint,(NtCellPoint){(int32_t)i,(int32_t)ht - 1},i == 0 ? bl : i == w - 1 ? br : h,o->ink,
                           o->scrim,o->ink_at,o->user,(size_t)w + ht + i,&o->mix);
    }
    for (uint32_t i = 1; i + 1 < ht && r == NT_RESULT_OK; ++i) {
        r = layer_cell(paint,(NtCellPoint){0,(int32_t)i},v,o->ink,o->scrim,o->ink_at,o->user,i,&o->mix);
        if (r == NT_RESULT_OK)
            r = layer_cell(paint,(NtCellPoint){(int32_t)w - 1,(int32_t)i},v,o->ink,o->scrim,o->ink_at,o->user,
                           (size_t)w + i,&o->mix);
    }
    return r;
}

static NtResult paint_layer(const void *value, NtPaintContext *paint, NtCellSize size)
{
    const Layer *l = value;
    if (!size.columns || !size.rows) return NT_RESULT_OK;
    return l->kind == TEXT_LAYER ? paint_text_layer(l,paint,size) : paint_frame_layer(l,paint,size);
}

static void dispose_layer(void *value)
{
    Layer *l = value;
    const NtAllocator allocator = l->allocator;
    if (l->bytes) nt_release(&allocator,l->bytes,l->count ? l->count : 1,1);
    nt_release(&allocator,l,sizeof(*l),NT_ALIGNMENT(Layer));
}

static const NtComponentOps layer_ops = {.measure=measure_layer,.layout=nt_control_leaf,.update=update_layer,.paint=paint_layer,.event=NULL,.dispose=dispose_layer};

static bool tint_ok(NtTint t) { return isfinite(t.alpha) && t.alpha >= 0 && t.alpha <= 1; }
static bool mix_ok(const NtMixOptions *m)
{
    return m->ink <= NT_MIX_INK_ALL && m->erase <= NT_MIX_ERASE_ALL && nt_mix_rules_valid(&m->rules);
}

/* Validate and adopt options into l; text is copied. */
static NtResult adopt_layer(Layer *l, LayerKind kind, const void *options)
{
    if (!options) return NT_RESULT_INVALID_ARGUMENT;
    char *bytes = NULL;
    size_t count = 0;
    if (kind == TEXT_LAYER) {
        const NtMixTextOptions *o = options;
        if (!tint_ok(o->ink) || !tint_ok(o->scrim) || !mix_ok(&o->mix) || (o->text.count && !o->text.data) ||
            nt_utf8_validate(o->text,NULL) != NT_RESULT_OK)
            return NT_RESULT_INVALID_ARGUMENT;
        count = o->text.count;
        bytes = nt_allocate(&l->allocator,count ? count : 1,1);
        if (!bytes) return NT_RESULT_ALLOCATION_FAILED;
        if (count) memcpy(bytes,o->text.data,count);
        l->text = *o;
    } else {
        const NtMixFrameOptions *o = options;
        if (!tint_ok(o->ink) || !tint_ok(o->scrim) || !mix_ok(&o->mix)) return NT_RESULT_INVALID_ARGUMENT;
        l->frame = *o;
    }
    if (l->bytes) nt_release(&l->allocator,l->bytes,l->count ? l->count : 1,1);
    l->bytes = bytes;
    l->count = count;
    if (kind == TEXT_LAYER) l->text.text = (NtByteView){bytes,count};
    l->kind = kind;
    return NT_RESULT_OK;
}

static NtResult mount_layer(NtTree *tree, NtNodeId parent, NtMountOptions mount, LayerKind kind, const void *options,
                            NtNodeId *out)
{
    NtResult r = nt_control_validate_mount(tree,parent,out);
    if (r != NT_RESULT_OK) return r;
    tree->busy = true;
    Layer *l = nt_allocate(&tree->allocator,sizeof(*l),NT_ALIGNMENT(Layer));
    tree->busy = false;
    if (!l) return NT_RESULT_ALLOCATION_FAILED;
    *l = (Layer){.allocator = tree->allocator};
    r = adopt_layer(l,kind,options);
    if (r == NT_RESULT_OK) r = nt_tree_mount(tree,parent,&layer_ops,l,mount,out);
    if (r != NT_RESULT_OK) dispose_layer(l);
    return r;
}

static NtResult set_layer(NtTree *tree, NtNodeId node, LayerKind kind, const void *options)
{
    if (!tree) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    void *state;
    NtResult r = nt_control_lookup(tree,node,&layer_ops,&state);
    if (r != NT_RESULT_OK) return r;
    Layer *l = state;
    if (l->kind != kind) return NT_RESULT_INVALID_ARGUMENT;
    r = adopt_layer(l,kind,options);
    if (r == NT_RESULT_OK) nt_tree_dirty(tree,NT_INVALIDATE_PAINT);
    return r;
}

NtResult nt_mix_text_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount, const NtMixTextOptions *options,
                           NtNodeId *out)
{
    return mount_layer(tree,parent,mount,TEXT_LAYER,options,out);
}
NtResult nt_mix_text_set(NtTree *tree, NtNodeId node, const NtMixTextOptions *options)
{
    return set_layer(tree,node,TEXT_LAYER,options);
}
NtResult nt_mix_frame_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount, const NtMixFrameOptions *options,
                            NtNodeId *out)
{
    return mount_layer(tree,parent,mount,FRAME_LAYER,options,out);
}
NtResult nt_mix_frame_set(NtTree *tree, NtNodeId node, const NtMixFrameOptions *options)
{
    return set_layer(tree,node,FRAME_LAYER,options);
}
