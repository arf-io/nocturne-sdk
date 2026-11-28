#include <nocturne/notification.h>

#include "controls_internal.h"

#include <math.h>
#include <string.h>

enum { MAX_MESSAGES = 48, KEY_BYTES = 63 };

typedef struct Action { uint64_t id; char *label; size_t bytes; double value; bool dismiss, used; } Action;
typedef struct Message {
    uint64_t id, sequence;
    char *text;
    size_t bytes, clusters;
    char key[KEY_BYTES + 1];
    NtStatusMode mode;
    uint32_t priority, occurrences, replacements;
    NtTimeUs ready_us, start_us, duration_us;
    NtCellPoint position;
    NtStatusCoalesce coalesce;
    NtStatusState state;
    bool important, acknowledged;
    Action actions[NT_STATUS_MAX_ACTIONS];
    size_t action_count;
} Message;

typedef struct Area {
    NtAllocator allocator;
    NtNodeId node;
    NtStatusAreaOptions options;
    Message messages[MAX_MESSAGES];
    size_t count;
    uint64_t next_id, next_sequence;
    NtTimeUs available_us, now;
} Area;

NT_DECLARE_ALIGNMENT(Area);

static double smoothstep(double p)
{
    p = p < 0 ? 0 : p > 1 ? 1 : p;
    return p * p * (3 - 2 * p);
}

static size_t cluster_count(NtByteView text)
{
    NtGraphemeIterator it;
    if (nt_grapheme_iterator_init(&it,text) != NT_RESULT_OK) return 0;
    size_t n = 0;
    NtByteSpan span;
    bool more;
    while (nt_grapheme_iterator_next(&it,&span,&more) == NT_RESULT_OK && more) ++n;
    return n;
}

static void free_message(Area *a, Message *m)
{
    if (m->text) nt_release(&a->allocator,m->text,m->bytes ? m->bytes : 1,1);
    for (size_t i = 0; i < m->action_count; ++i)
        if (m->actions[i].label) nt_release(&a->allocator,m->actions[i].label,m->actions[i].bytes ? m->actions[i].bytes : 1,1);
    memset(m,0,sizeof(*m));
}

/* Activation and expiry at time now; queue activation starts a message at
 * the later of its readiness and the area's availability. */
static bool tick(Area *a, NtTimeUs now)
{
    bool changed = false;
    if (a->options.layout != NT_STATUS_QUEUE) {
        for (size_t i = 0; i < a->count; ++i) {
            Message *m = &a->messages[i];
            if (m->state == NT_STATUS_QUEUED && m->ready_us <= now) {
                m->state = NT_STATUS_SHOWN;
                m->start_us = m->ready_us;
                changed = true;
            }
            if (m->state == NT_STATUS_SHOWN && m->duration_us && now - m->start_us >= m->duration_us) {
                m->state = NT_STATUS_EXPIRED;
                changed = true;
            }
        }
        return changed;
    }
    for (size_t pass = 0; pass <= a->count; ++pass) {
        Message *active = NULL;
        for (size_t i = 0; i < a->count && !active; ++i)
            if (a->messages[i].state == NT_STATUS_SHOWN) active = &a->messages[i];
        if (active) {
            if (!active->duration_us || now < active->start_us + active->duration_us) break;
            a->available_us = active->start_us + active->duration_us + a->options.gap_us;
            active->state = NT_STATUS_EXPIRED;
            changed = true;
        }
        NtTimeUs earliest = UINT64_MAX;
        for (size_t i = 0; i < a->count; ++i)
            if (a->messages[i].state == NT_STATUS_QUEUED && a->messages[i].ready_us < earliest)
                earliest = a->messages[i].ready_us;
        if (earliest == UINT64_MAX) break;
        const NtTimeUs start = earliest > a->available_us ? earliest : a->available_us;
        if (start > now) break;
        Message *chosen = NULL;
        for (size_t i = 0; i < a->count; ++i) {
            Message *m = &a->messages[i];
            if (m->state != NT_STATUS_QUEUED || m->ready_us > start) continue;
            if (!chosen || m->priority > chosen->priority ||
                (m->priority == chosen->priority && m->sequence < chosen->sequence)) chosen = m;
        }
        if (!chosen) break;
        chosen->state = NT_STATUS_SHOWN;
        chosen->start_us = start;
        changed = true;
    }
    return changed;
}

static NtResult measure_area(const void *value, NtMeasureContext *context, NtConstraints bounds, NtCellSize *out)
{
    (void)value;
    const size_t children = nt_measure_child_count(context);
    if (children > 1) return NT_RESULT_INVALID_ARGUMENT;
    *out = (NtCellSize){bounds.columns.bounded ? bounds.columns.max : 0,bounds.rows.bounded ? bounds.rows.max : 0};
    if (!children) return NT_RESULT_OK;
    NtNodeId child;
    NtCellSize ignored;
    NtResult r = nt_measure_child_at(context,0,&child);
    const NtConstraints exact = {.columns={.min=out->columns,.max=out->columns,.bounded=true},.rows={.min=out->rows,.max=out->rows,.bounded=true}};
    return r == NT_RESULT_OK ? nt_measure_child(context,child,exact,&ignored) : r;
}

static NtResult layout_area(const void *value, NtLayoutContext *context, NtCellSize assigned)
{
    (void)value;
    NtNodeId child;
    if (nt_layout_child_count(context) &&
        nt_layout_child_at(context,0,&child) == NT_RESULT_OK)
        return nt_layout_place(context,child,(NtCellRect){{0,0},assigned},0,NULL);
    return NT_RESULT_OK;
}

static NtResult update_area(void *value, NtUpdateInfo info, NtUpdateReply *reply)
{
    Area *a = value;
    a->now = info.now;
    if (tick(a,info.now)) reply->invalidate = NT_INVALIDATE_PAINT;
    bool animated = false;
    for (size_t i = 0; i < a->count; ++i) animated |= a->messages[i].state <= NT_STATUS_SHOWN;
    if (animated) {
        reply->invalidate = NT_INVALIDATE_PAINT;
        reply->next = (NtDeadline){.scheduled=true,.at=info.now + 16000};
    }
    return NT_RESULT_OK;
}

static NtResult frame(NtPaintContext *paint, const NtBorderGlyphs *glyphs, NtCellRect r, NtTint ink)
{
    if (ink.alpha <= 0 || !r.size.columns || !r.size.rows) return NT_RESULT_OK;
    const NtBorderGlyphs stock = nt_border_glyphs(NT_BORDER_ROUNDED);
    #define PICK(m) (glyphs->m.length ? (NtByteView){glyphs->m.utf8,glyphs->m.length} : \
                     (NtByteView){stock.m.utf8,stock.m.length})
    const NtByteView h = PICK(horizontal), v = PICK(vertical), tl = PICK(top_left), tr = PICK(top_right),
                     bl = PICK(bottom_left), br = PICK(bottom_right);
    #undef PICK
    const int32_t x = r.origin.x, y = r.origin.y, right = x + (int32_t)r.size.columns - 1,
                  bottom = y + (int32_t)r.size.rows - 1;
    NtResult s = NT_RESULT_OK;
    for (int32_t xx = x + 1; xx < right && s == NT_RESULT_OK; ++xx) {
        s = nt_paint_mix_glyph(paint,(NtCellPoint){xx,y},h,ink.color,ink.alpha,NULL);
        if (s == NT_RESULT_OK && r.size.rows > 1) s = nt_paint_mix_glyph(paint,(NtCellPoint){xx,bottom},h,ink.color,ink.alpha,NULL);
    }
    for (int32_t yy = y + 1; yy < bottom && s == NT_RESULT_OK; ++yy) {
        s = nt_paint_mix_glyph(paint,(NtCellPoint){x,yy},v,ink.color,ink.alpha,NULL);
        if (s == NT_RESULT_OK && r.size.columns > 1) s = nt_paint_mix_glyph(paint,(NtCellPoint){right,yy},v,ink.color,ink.alpha,NULL);
    }
    if (s == NT_RESULT_OK) s = nt_paint_mix_glyph(paint,(NtCellPoint){x,y},tl,ink.color,ink.alpha,NULL);
    if (s == NT_RESULT_OK && r.size.columns > 1) s = nt_paint_mix_glyph(paint,(NtCellPoint){right,y},tr,ink.color,ink.alpha,NULL);
    if (s == NT_RESULT_OK && r.size.rows > 1) {
        s = nt_paint_mix_glyph(paint,(NtCellPoint){x,bottom},bl,ink.color,ink.alpha,NULL);
        if (s == NT_RESULT_OK && r.size.columns > 1)
            s = nt_paint_mix_glyph(paint,(NtCellPoint){right,bottom},br,ink.color,ink.alpha,NULL);
    }
    return s;
}

/* Clusters wrap at width and at hard breaks. Rows counted as the old status
 * text: one row plus a row per break or wrap. */
static uint32_t text_rows(NtByteView text, uint32_t width)
{
    if (width < 1) return 1;
    NtGraphemeIterator it;
    if (nt_grapheme_iterator_init(&it,text) != NT_RESULT_OK) return 1;
    uint32_t rows = 1, col = 0;
    NtByteSpan span;
    bool more;
    while (nt_grapheme_iterator_next(&it,&span,&more) == NT_RESULT_OK && more) {
        if (text.data[span.begin] == '\n') { ++rows; col = 0; continue; }
        if (col >= width) { ++rows; col = 0; }
        ++col;
    }
    return rows;
}

typedef struct Box { int64_t x, y, right, bottom; } Box;

static NtResult run_text(NtPaintContext *paint, NtByteView text, int64_t x, int64_t y, uint32_t width, NtTint ink, Box clip)
{
    if (ink.alpha <= 0 || width < 1) return NT_RESULT_OK;
    NtGraphemeIterator it;
    NtResult r = nt_grapheme_iterator_init(&it,text);
    int64_t cx = x, cy = y;
    NtByteSpan span;
    bool more;
    while (r == NT_RESULT_OK && (r = nt_grapheme_iterator_next(&it,&span,&more)) == NT_RESULT_OK && more) {
        if (text.data[span.begin] == '\n') { cx = x; ++cy; continue; }
        if (cx - x >= width) { cx = x; ++cy; }
        if (cx >= clip.x && cx < clip.right && cy >= clip.y && cy < clip.bottom) {
            const NtByteView g = text.data[span.begin] == '\t' ? (NtByteView){" ",1} :
                (NtByteView){text.data + span.begin,span.end - span.begin};
            r = nt_paint_mix_glyph(paint,(NtCellPoint){(int32_t)cx,(int32_t)cy},g,ink.color,ink.alpha,NULL);
        }
        ++cx;
    }
    return r;
}

static NtTint scaled(NtTint t, double by) { t.alpha *= by; return t; }

static NtResult paint_area(const void *value, NtPaintContext *paint, NtCellSize size)
{
    const NtTimeUs now = nt_paint_time(paint);
    /* The message timeline is a pure function of time: settle it for the
     * painted instant even if no update ran since the last post. */
    Area *a = (Area *)value;
    a->now = now;
    tick(a,now);
    const NtStatusAreaOptions *o = &a->options;
    const bool full = nt_paint_motion(paint) == NT_MOTION_FULL;
    size_t shown = 0;
    for (size_t i = 0; i < a->count; ++i) shown += a->messages[i].state == NT_STATUS_SHOWN;
    if (!shown && o->hide_empty) return NT_RESULT_OK;
    NtResult r = NT_RESULT_OK;
    if (o->fill.alpha > 0) r = nt_paint_mix_fill(paint,(NtCellRect){{0,0},size},o->fill.color,o->fill.alpha,&o->fill_mix);
    if (r == NT_RESULT_OK && o->framed) r = frame(paint,&o->border,(NtCellRect){{0,0},size},o->border_ink);
    const int64_t pad = (int64_t)o->padding + (o->framed ? 1 : 0);
    const int64_t iw = (int64_t)size.columns - 2 * pad, ih = (int64_t)size.rows - 2 * pad;
    if (r != NT_RESULT_OK || iw < 1 || ih < 1) return r;
    const Box inner = {pad,pad,pad + iw,pad + ih};
    int64_t order = 0;
    for (size_t k = 0; k < a->count && r == NT_RESULT_OK; ++k) {
        const Message *m = &a->messages[k];
        if (m->state != NT_STATUS_SHOWN) continue;
        const double age = (double)(now - m->start_us) / 1e6;
        double alpha = o->text.alpha;
        if (m->mode == NT_STATUS_FADE || m->mode == NT_STATUS_HORIZONTAL_FADE || m->mode == NT_STATUS_VERTICAL_FADE) {
            const double fade = (double)o->fade_us / 1e6 + .000001;
            alpha *= smoothstep(age / fade);
            if (m->duration_us) alpha *= smoothstep(((double)m->duration_us / 1e6 - age) / fade);
        }
        if (!full) alpha = o->text.alpha;
        const NtByteView text = {m->text,m->bytes};
        const uint32_t lines = text_rows(text,(uint32_t)iw);
        double scroll_x = 0, scroll_y = 0;
        if (m->mode == NT_STATUS_HORIZONTAL || m->mode == NT_STATUS_HORIZONTAL_FADE) {
            const double period = (double)m->clusters + iw + 4;
            scroll_x = age * o->speed_x;
            scroll_x -= period * floor(scroll_x / period);
            if ((int64_t)m->clusters <= iw) scroll_x = 0;
        }
        if (m->mode == NT_STATUS_VERTICAL || m->mode == NT_STATUS_VERTICAL_FADE) {
            const double period = (double)lines + ih + 1;
            scroll_y = age * o->speed_y;
            scroll_y -= period * floor(scroll_y / period);
        }
        if (!full) scroll_x = scroll_y = 0;
        const bool marquee = m->mode == NT_STATUS_HORIZONTAL || m->mode == NT_STATUS_HORIZONTAL_FADE;
        const int64_t row0 = o->layout == NT_STATUS_DIRECT ? m->position.y : order;
        int64_t col = o->layout == NT_STATUS_DIRECT ? m->position.x : 0, row = row0;
        NtGraphemeIterator it;
        r = nt_grapheme_iterator_init(&it,text);
        size_t index = 0;
        NtByteSpan span;
        bool more;
        while (r == NT_RESULT_OK && (r = nt_grapheme_iterator_next(&it,&span,&more)) == NT_RESULT_OK && more) {
            if (text.data[span.begin] == '\n') { ++row; col = 0; ++index; continue; }
            if (!marquee && col >= iw) { ++row; col = 0; }
            const int64_t x = pad + col - (int64_t)scroll_x, y = pad + row - (int64_t)scroll_y;
            if (x >= inner.x && x < inner.right && y >= inner.y && y < inner.bottom) {
                NtTint ink = {.color=o->text.color,.alpha=alpha};
                if (o->ink) {
                    ink.alpha = 1;
                    r = o->ink(o->ink_user,m->id,index,(NtCellPoint){(int32_t)x,(int32_t)y},now,&ink);
                    ink.alpha *= o->text.alpha > 0 ? alpha / o->text.alpha : 0;
                }
                if (r == NT_RESULT_OK)
                    r = nt_paint_mix_glyph(paint,(NtCellPoint){(int32_t)x,(int32_t)y},
                                           (NtByteView){text.data + span.begin,span.end - span.begin},
                                           ink.color,ink.alpha,NULL);
            }
            ++col;
            ++index;
        }
        int64_t action_row = row0 + lines, action_col = 0, action_height = 0;
        for (size_t b = 0; b < m->action_count && r == NT_RESULT_OK; ++b) {
            const Action *act = &m->actions[b];
            const NtByteView label = {act->label,act->bytes};
            const int64_t count = (int64_t)cluster_count(label);
            int64_t width = count + 4;
            if (width > iw) width = iw;
            if (width < 3) continue;
            const int64_t height = 2 + (count + width - 3) / (width - 2);
            if (action_col && action_col + width > iw) { action_row += action_height; action_col = 0; action_height = 0; }
            if (action_row + height > ih) continue;
            const int64_t bx = pad + action_col, by = pad + action_row;
            if (alpha > .01 && by < (int64_t)size.rows && by + height > 0) {
                const NtStatusActionStyle *style = act->used ? &o->action_used : &o->action;
                const NtCellRect rect = {{(int32_t)bx,(int32_t)by},{(uint32_t)width,(uint32_t)height}};
                if (style->fill.alpha > 0)
                    r = nt_paint_mix_fill(paint,rect,style->fill.color,style->fill.alpha * alpha,&o->fill_mix);
                if (r == NT_RESULT_OK) r = frame(paint,&o->action_border,rect,scaled(style->border,alpha));
                if (r == NT_RESULT_OK)
                    r = run_text(paint,label,bx + 1,by + 1,(uint32_t)(width - 2),scaled(style->label,alpha),
                                 (Box){0,0,(int64_t)size.columns,(int64_t)size.rows});
            }
            action_col += width + 1;
            if (height > action_height) action_height = height;
        }
        order += (m->action_count ? action_row + action_height - row0 : (int64_t)lines) + o->margin;
    }
    return r;
}

static Message *find_action(Area *a, NtLocalPosition p, size_t *which, NtCellSize size)
{
    const NtStatusAreaOptions *o = &a->options;
    const int64_t pad = (int64_t)o->padding + (o->framed ? 1 : 0);
    const int64_t iw = (int64_t)size.columns - 2 * pad, ih = (int64_t)size.rows - 2 * pad;
    int64_t order = 0;
    for (size_t k = 0; k < a->count; ++k) {
        Message *m = &a->messages[k];
        if (m->state != NT_STATUS_SHOWN) continue;
        const int64_t row0 = o->layout == NT_STATUS_DIRECT ? m->position.y : order;
        const uint32_t lines = text_rows((NtByteView){m->text,m->bytes},(uint32_t)(iw > 0 ? iw : 1));
        int64_t action_row = row0 + lines, action_col = 0, action_height = 0;
        for (size_t b = 0; b < m->action_count; ++b) {
            const int64_t count = (int64_t)cluster_count((NtByteView){m->actions[b].label,m->actions[b].bytes});
            int64_t width = count + 4 > iw ? iw : count + 4;
            if (width < 3) continue;
            const int64_t height = 2 + (count + width - 3) / (width - 2);
            if (action_col && action_col + width > iw) { action_row += action_height; action_col = 0; action_height = 0; }
            if (action_row + height > ih) continue;
            const int64_t bx = pad + action_col, by = pad + action_row;
            if (p.x >= bx && p.x < bx + width && p.y >= by && p.y < by + height) { *which = b; return m; }
            action_col += width + 1;
            if (height > action_height) action_height = height;
        }
        order += (m->action_count ? action_row + action_height - row0 : (int64_t)lines) + o->margin;
    }
    return NULL;
}

static NtResult event_area(void *value, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    Area *a = value;
    if (nt_event_phase(context) != NT_EVENT_TARGET || event->kind != NT_EVENT_POINTER_DOWN) return NT_RESULT_OK;
    NtLocalPosition p;
    NtNodeGeometry geometry;
    if (!nt_component_local_position(context,&p) || nt_tree_geometry(a->node.tree,a->node,&geometry) != NT_RESULT_OK)
        return NT_RESULT_OK;
    size_t which;
    Message *m = find_action(a,p,&which,geometry.bounds.size);
    if (!m) return NT_RESULT_OK;
    reply->consume = true;
    Action *act = &m->actions[which];
    if (act->used) return NT_RESULT_OK;
    const NtIntentField fields[] = {
        {.id=1,.value={.kind=NT_VALUE_U64,.as.u64=m->id}},
        {.id=2,.value={.kind=NT_VALUE_U64,.as.u64=act->id}},
        {.id=3,.value={.kind=NT_VALUE_REAL,.as.real=act->value}}
    };
    const NtResult r = nt_event_emit_fields(context,NT_INTENT_STATUS,fields,3);
    if (r != NT_RESULT_OK) return r;
    act->used = true;
    if (act->dismiss) {
        m->state = NT_STATUS_DISMISSED;
        a->available_us = a->now + a->options.gap_us;
        tick(a,a->now);
    }
    reply->invalidate = NT_INVALIDATE_PAINT;
    return NT_RESULT_OK;
}

static void dispose_area(void *value)
{
    Area *a = value;
    const NtAllocator allocator = a->allocator;
    for (size_t i = 0; i < a->count; ++i) free_message(a,&a->messages[i]);
    nt_release(&allocator,a,sizeof(*a),NT_ALIGNMENT(Area));
}

static const NtComponentOps area_ops = {.measure=measure_area,.layout=layout_area,.update=update_area,.paint=paint_area,.event=event_area,.dispose=dispose_area};

static bool tint_ok(NtTint t) { return isfinite(t.alpha) && t.alpha >= 0 && t.alpha <= 1; }

static NtResult validate(const NtStatusAreaOptions *o)
{
    if (!o || !tint_ok(o->fill) || !tint_ok(o->border_ink) || !tint_ok(o->text) || o->layout > NT_STATUS_DIRECT ||
        !isfinite(o->speed_x) || !isfinite(o->speed_y) || o->fill_mix.ink > NT_MIX_INK_ALL ||
        o->fill_mix.erase > NT_MIX_ERASE_ALL)
        return NT_RESULT_INVALID_ARGUMENT;
    const NtStatusActionStyle *styles[2] = {&o->action,&o->action_used};
    for (int i = 0; i < 2; ++i)
        if (!tint_ok(styles[i]->fill) || !tint_ok(styles[i]->border) || !tint_ok(styles[i]->label))
            return NT_RESULT_INVALID_ARGUMENT;
    return NT_RESULT_OK;
}

NtResult nt_status_area_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                              const NtStatusAreaOptions *options, NtNodeId *out)
{
    NtResult r = nt_control_validate_mount(tree,parent,out);
    if (r == NT_RESULT_OK) r = validate(options);
    if (r != NT_RESULT_OK) return r;
    tree->busy = true;
    Area *a = nt_allocate(&tree->allocator,sizeof(*a),NT_ALIGNMENT(Area));
    tree->busy = false;
    if (!a) return NT_RESULT_ALLOCATION_FAILED;
    memset(a,0,sizeof(*a));
    a->allocator = tree->allocator;
    a->options = *options;
    a->next_id = 1;
    a->now = tree->watermark;
    r = nt_tree_mount(tree,parent,&area_ops,a,mount,&a->node);
    if (r == NT_RESULT_OK) *out = a->node;
    else dispose_area(a);
    return r;
}

static NtResult lookup(const NtTree *tree, NtNodeId node, Area **out)
{
    if (!tree) return NT_RESULT_INVALID_ARGUMENT;
    void *state;
    const NtResult r = nt_control_lookup(tree,node,&area_ops,&state);
    if (r == NT_RESULT_OK) *out = state;
    return r;
}

NtResult nt_status_area_set(NtTree *tree, NtNodeId node, const NtStatusAreaOptions *options)
{
    Area *a;
    NtResult r = lookup(tree,node,&a);
    if (r == NT_RESULT_OK && tree->busy) r = NT_RESULT_WRONG_PHASE;
    if (r == NT_RESULT_OK) r = validate(options);
    if (r != NT_RESULT_OK) return r;
    a->options = *options;
    tree->nodes[node.slot].updated = false;
    nt_tree_dirty(tree,NT_INVALIDATE_PAINT);
    return NT_RESULT_OK;
}

static char *copy(Area *a, NtByteView text)
{
    char *out = nt_allocate(&a->allocator,text.count ? text.count : 1,1);
    if (out && text.count) memcpy(out,text.data,text.count);
    return out;
}

static bool same_content(const Message *m, const NtStatusMessage *n, NtTimeUs duration)
{
    if (m->bytes != n->text.count || (n->text.count && memcmp(m->text,n->text.data,n->text.count)) ||
        m->mode != n->mode || m->priority != n->priority || m->important != n->important ||
        m->duration_us != duration || m->position.x != n->position.x || m->position.y != n->position.y ||
        m->action_count != n->action_count) return false;
    for (size_t i = 0; i < n->action_count; ++i) {
        const Action *x = &m->actions[i];
        const NtStatusAction *y = &n->actions[i];
        if (x->id != y->id || x->bytes != y->label.count || (y->label.count && memcmp(x->label,y->label.data,x->bytes)) ||
            x->value != y->value || x->dismiss != y->dismiss) return false;
    }
    return true;
}

NtResult nt_status_post(NtTree *tree, NtNodeId node, const NtStatusMessage *message, uint64_t *id)
{
    Area *a;
    NtResult r = lookup(tree,node,&a);
    if (r != NT_RESULT_OK) return r;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    const NtStatusMessage *n = message;
    if (!n || (n->text.count && !n->text.data) || nt_utf8_validate(n->text,NULL) != NT_RESULT_OK ||
        n->mode > NT_STATUS_VERTICAL_FADE || n->priority > 100 || n->coalesce > NT_STATUS_COALESCE_REPLACE_QUEUED ||
        n->action_count > NT_STATUS_MAX_ACTIONS || (n->action_count && !n->actions) || n->key.count > KEY_BYTES ||
        (n->key.count && !n->key.data) || (n->coalesce && (!n->key.count || n->important)) ||
        (n->dwell_per_cluster_us && n->duration_us) || n->min_duration_us > n->max_duration_us)
        return NT_RESULT_INVALID_ARGUMENT;
    for (size_t i = 0; i < n->action_count; ++i) {
        if (!n->actions[i].id || !n->actions[i].label.count || !n->actions[i].label.data ||
            nt_utf8_validate(n->actions[i].label,NULL) != NT_RESULT_OK || !isfinite(n->actions[i].value))
            return NT_RESULT_INVALID_ARGUMENT;
        for (size_t k = 0; k < i; ++k) if (n->actions[k].id == n->actions[i].id) return NT_RESULT_INVALID_ARGUMENT;
    }
    const NtTimeUs now = tree->watermark;
    const size_t clusters = cluster_count(n->text);
    NtTimeUs duration = n->duration_us;
    if (n->dwell_per_cluster_us) {
        const NtTimeUs high = n->max_duration_us ? n->max_duration_us : 60000000;
        const NtTimeUs low = n->min_duration_us ? n->min_duration_us : 1000000;
        duration = n->dwell_per_cluster_us * clusters;
        duration = duration < low ? low : duration > high ? high : duration;
    }
    Message *replace = NULL;
    if (n->coalesce) {
        for (size_t i = 0; i < a->count; ++i) {
            Message *m = &a->messages[i];
            if (m->state >= NT_STATUS_EXPIRED || strlen(m->key) != n->key.count || memcmp(m->key,n->key.data,n->key.count) ||
                (n->coalesce == NT_STATUS_COALESCE_REPLACE_QUEUED && m->state != NT_STATUS_QUEUED)) continue;
            if (!replace || m->sequence < replace->sequence) replace = m;
        }
        if (replace && (replace->important || replace->coalesce != n->coalesce)) return NT_RESULT_INVALID_ARGUMENT;
        if (replace && n->coalesce == NT_STATUS_COALESCE_COUNT) {
            if (!same_content(replace,n,duration)) return NT_RESULT_INVALID_ARGUMENT;
            ++replace->occurrences;
            if (id) *id = replace->id;
            return NT_RESULT_OK;
        }
    }
    uint64_t ident = replace ? replace->id : n->id;
    Message *slot = replace;
    if (!slot) {
        if (!ident) {
            for (bool taken = true; taken; ++a->next_id) {
                ident = a->next_id;
                taken = false;
                for (size_t i = 0; i < a->count; ++i) taken |= a->messages[i].id == ident;
            }
        }
        for (size_t i = 0; i < a->count && !slot; ++i) if (a->messages[i].id == ident) slot = &a->messages[i];
        if (slot && slot->important && !slot->acknowledged) return NT_RESULT_INVALID_ARGUMENT;
        if (!slot) {
            if (a->count == MAX_MESSAGES) return NT_RESULT_OUT_OF_RANGE;
            slot = &a->messages[a->count++];
            memset(slot,0,sizeof(*slot));
            slot->sequence = 0;
        }
    }
    Message fresh = {0};
    fresh.text = copy(a,n->text);
    bool failed = !fresh.text;
    for (size_t i = 0; i < n->action_count && !failed; ++i) {
        fresh.actions[i] = (Action){n->actions[i].id,copy(a,n->actions[i].label),n->actions[i].label.count,
                                    n->actions[i].value,n->actions[i].dismiss,false};
        failed = !fresh.actions[i].label;
        fresh.action_count = i + 1;
    }
    if (failed) {
        free_message(a,&fresh);
        if (!slot->text && slot == &a->messages[a->count - 1]) --a->count;
        return NT_RESULT_ALLOCATION_FAILED;
    }
    fresh.id = ident;
    fresh.bytes = n->text.count;
    fresh.clusters = clusters;
    memcpy(fresh.key,n->key.data ? n->key.data : "",n->key.count);
    fresh.mode = n->mode;
    fresh.priority = n->priority;
    fresh.ready_us = fresh.start_us = n->ready_us ? n->ready_us : now;
    fresh.duration_us = duration;
    fresh.position = n->position;
    fresh.coalesce = n->coalesce;
    fresh.important = n->important;
    fresh.occurrences = 1;
    fresh.state = NT_STATUS_QUEUED;
    if (replace) {
        fresh.sequence = replace->sequence;
        fresh.replacements = replace->replacements + 1;
    } else fresh.sequence = ++a->next_sequence;
    free_message(a,slot);
    *slot = fresh;
    tick(a,now);
    if (id) *id = ident;
    tree->nodes[node.slot].updated = false; /* The new message schedules its own updates. */
    nt_tree_dirty(tree,NT_INVALIDATE_PAINT);
    return NT_RESULT_OK;
}

static Message *message(Area *a, uint64_t id)
{
    for (size_t i = 0; i < a->count; ++i) if (a->messages[i].id == id) return &a->messages[i];
    return NULL;
}

NtResult nt_status_record(const NtTree *tree, NtNodeId node, uint64_t id, NtStatusRecord *out)
{
    Area *a;
    NtResult r = lookup(tree,node,&a);
    if (r != NT_RESULT_OK) return r;
    const Message *m = out ? message(a,id) : NULL;
    if (!m) return out ? NT_RESULT_OUT_OF_RANGE : NT_RESULT_INVALID_ARGUMENT;
    *out = (NtStatusRecord){.id=m->id,.state=m->state,.shown_at=m->start_us,.duration_us=m->duration_us,.occurrences=m->occurrences,.replacements=m->replacements,.important=m->important,
                            .acknowledged=m->acknowledged};
    return NT_RESULT_OK;
}

NtResult nt_status_acknowledge(NtTree *tree, NtNodeId node, uint64_t id)
{
    Area *a;
    NtResult r = lookup(tree,node,&a);
    if (r != NT_RESULT_OK) return r;
    Message *m = message(a,id);
    if (!m) return NT_RESULT_OUT_OF_RANGE;
    m->acknowledged = true;
    return NT_RESULT_OK;
}

NtResult nt_status_dismiss(NtTree *tree, NtNodeId node, uint64_t id)
{
    Area *a;
    NtResult r = lookup(tree,node,&a);
    if (r != NT_RESULT_OK) return r;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    Message *m = message(a,id);
    if (!m) return NT_RESULT_OUT_OF_RANGE;
    m->state = NT_STATUS_DISMISSED;
    a->available_us = tree->watermark + a->options.gap_us;
    tick(a,tree->watermark);
    tree->nodes[node.slot].updated = false;
    nt_tree_dirty(tree,NT_INVALIDATE_PAINT);
    return NT_RESULT_OK;
}

NtResult nt_status_event_decode(NtEventIntentView intent, NtStatusEvent *out)
{
    if (!out || intent.intent.kind != NT_INTENT_STATUS || intent.payload_kind != NT_INTENT_FIELDS ||
        intent.field_count != 3 || !intent.fields || intent.fields[0].value.kind != NT_VALUE_U64 ||
        intent.fields[1].value.kind != NT_VALUE_U64 || intent.fields[2].value.kind != NT_VALUE_REAL)
        return NT_RESULT_INVALID_ARGUMENT;
    *out = (NtStatusEvent){.message=intent.fields[0].value.as.u64,.action=intent.fields[1].value.as.u64,.value=intent.fields[2].value.as.real};
    return NT_RESULT_OK;
}
