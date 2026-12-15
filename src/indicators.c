#include <nocturne/paint_mix.h>

#include <string.h>

#include "controls_internal.h"
#include "property_internal.h"
#include "skin_internal.h"

typedef enum IndicatorKind { CURSOR, WAIT, PROGRESS, SCROLLBAR } IndicatorKind;
typedef union IndicatorOptions {
    NtCursorOptions cursor;
    NtWaitOptions wait;
    NtProgressOptions progress;
    NtScrollBarOptions scrollbar;
} IndicatorOptions;

typedef struct Indicator {
    NtAllocator allocator;
    NtNodeId node;
    IndicatorKind kind;
    IndicatorOptions options;
    NtControlPress press;
    unsigned phase;
    char *sequence;            /* Owned copy of options.wait.sequence. */
    size_t sequence_bytes;
    unsigned sequence_frames;
} Indicator;

typedef struct ScrollbarPaint {
    NtAllocator allocator;
    uint32_t limit;
    bool vertical;
} ScrollbarPaint;

NT_DECLARE_ALIGNMENT(Indicator);
NT_DECLARE_ALIGNMENT(ScrollbarPaint);

static uint32_t scroll_limit(NtScrollBarOptions options)
{
    return options.content > options.viewport ? options.content - options.viewport : 0;
}

static unsigned count_clusters(NtByteView text)
{
    NtGraphemeIterator it;
    if (nt_grapheme_iterator_init(&it,text) != NT_RESULT_OK) return 0;
    unsigned n = 0;
    NtByteSpan span;
    bool more;
    while (nt_grapheme_iterator_next(&it,&span,&more) == NT_RESULT_OK && more) ++n;
    return n;
}

static unsigned wait_frames(const NtWaitOptions *wait)
{
    if (wait->sequence.count) return count_clusters(wait->sequence);
    return wait->frames.count ? wait->frames.count : 4u;
}

static NtByteView sequence_frame(NtByteView text, unsigned index)
{
    NtGraphemeIterator it;
    NtByteSpan span = {0,0};
    bool more = false;
    if (nt_grapheme_iterator_init(&it,text) != NT_RESULT_OK) return (NtByteView){" ",1};
    for (unsigned i = 0; i <= index; ++i)
        if (nt_grapheme_iterator_next(&it,&span,&more) != NT_RESULT_OK || !more) return (NtByteView){" ",1};
    return (NtByteView){text.data + span.begin,span.end - span.begin};
}

static NtResult normalize(IndicatorKind kind, IndicatorOptions *options)
{
    if (kind == PROGRESS && (!options->progress.maximum || options->progress.value > options->progress.maximum))
        return NT_RESULT_OUT_OF_RANGE;
    if (kind == PROGRESS && !nt_glyph_ramp_valid(&options->progress.ramp)) return NT_RESULT_INVALID_ARGUMENT;
    if (kind == CURSOR && !nt_glyph_valid(options->cursor.glyph)) return NT_RESULT_INVALID_ARGUMENT;
    if (kind == WAIT && !nt_glyph_pattern_valid(&options->wait.frames)) return NT_RESULT_INVALID_ARGUMENT;
    if (kind == WAIT && ((options->wait.sequence.count && !options->wait.sequence.data) ||
                         nt_utf8_validate(options->wait.sequence,NULL) != NT_RESULT_OK ||
                         !(options->wait.ink_alpha >= 0 && options->wait.ink_alpha <= 1)))
        return NT_RESULT_INVALID_ARGUMENT;
    if (kind == WAIT && options->wait.sequence.count) {
        const NtByteView text = options->wait.sequence;
        NtGraphemeIterator it;
        NtByteSpan span;
        bool more;
        NtGlyphMetrics metrics;
        nt_grapheme_iterator_init(&it,text);
        while (nt_grapheme_iterator_next(&it,&span,&more) == NT_RESULT_OK && more)
            if (nt_glyph_measure((NtByteView){text.data + span.begin,span.end - span.begin},
                                 (NtWidthPolicy){.ambiguous=NT_WIDTH_ONE,.emoji=NT_WIDTH_TWO},&metrics) != NT_RESULT_OK ||
                metrics.columns != 1)
                return NT_RESULT_INVALID_ARGUMENT;
    }
    if (kind == SCROLLBAR) {
        const NtScrollBarOptions *bar = &options->scrollbar;
        if (!nt_glyph_valid(bar->thumb_glyph) || !nt_glyph_valid(bar->track_glyph) ||
            !nt_glyph_valid(bar->focused_thumb_glyph) || !nt_glyph_valid(bar->focused_track_glyph))
            return NT_RESULT_INVALID_ARGUMENT;
        const uint32_t limit = scroll_limit(options->scrollbar);
        if (options->scrollbar.offset > limit) options->scrollbar.offset = limit;
    }
    return NT_RESULT_OK;
}

static NtResult measure_indicator(const void *value, NtMeasureContext *context, NtConstraints bounds,
                                  NtCellSize *out)
{
    if (nt_measure_child_count(context)) return NT_RESULT_INVALID_ARGUMENT;
    const Indicator *state = value;
    NtCellSize preferred = {1,1};
    if (state->kind == PROGRESS || state->kind == SCROLLBAR) {
        const bool vertical = state->kind == PROGRESS ? state->options.progress.vertical :
            state->options.scrollbar.vertical;
        preferred = vertical ? (NtCellSize){1,8} : (NtCellSize){8,1};
    }
    *out = nt_control_fit(preferred,bounds);
    return NT_RESULT_OK;
}

static NtResult update_indicator(void *value, NtUpdateInfo info, NtUpdateReply *reply)
{
    Indicator *state = value;
    const NtTimeUs interval = state->kind == CURSOR ? state->options.cursor.phase_us :
        state->options.wait.phase_us;
    unsigned phase = 0;
    if (interval && (state->kind != CURSOR || state->options.cursor.visible)) {
        if (info.motion == NT_MOTION_FULL)
            phase = (unsigned)((info.now / interval) %
                (state->kind == CURSOR ? 2u : wait_frames(&state->options.wait)));
        const NtTimeUs until_next = interval - info.now % interval;
        if (until_next <= UINT64_MAX - info.now) reply->next = (NtDeadline){.scheduled=true,.at=info.now + until_next};
    }
    if (state->phase != phase) {
        state->phase = phase;
        reply->invalidate = NT_INVALIDATE_PAINT;
    }
    return NT_RESULT_OK;
}

static uint32_t ratio(uint32_t length, uint32_t value, uint32_t total)
{
    return (uint32_t)(((uint64_t)length * value) / total);
}

static void dispose_scrollbar_paint(void *value)
{
    ScrollbarPaint *snapshot = value;
    const NtAllocator allocator = snapshot->allocator;
    nt_release(&allocator,snapshot,sizeof(*snapshot),NT_ALIGNMENT(ScrollbarPaint));
}

static NtGlyphRamp progress_ramp(const NtProgressOptions *progress)
{
    if (progress->ramp.count) return progress->ramp;
    if (progress->ascii) return nt_glyph_ramp(NT_RAMP_ASCII);
    if (!progress->vertical && !progress->reversed) return nt_glyph_ramp(NT_RAMP_EIGHTHS_RIGHT);
    if (progress->vertical && progress->reversed) return nt_glyph_ramp(NT_RAMP_EIGHTHS_UP);
    return nt_glyph_ramp(NT_RAMP_SOLID);
}

static NtResult paint_progress(const NtProgressOptions *progress, NtPaintContext *paint, NtCellSize size)
{
    const NtGlyphRamp ramp = progress_ramp(progress);
    const uint32_t length = progress->vertical ? size.rows : size.columns;
    const uint64_t steps = ramp.count - 1u;
    /* Whole ramp steps covered along the bar, rounded down so that only a
     * finished bar draws its last cell full. */
    const uint64_t covered = (uint64_t)length * steps * progress->value / progress->maximum;
    const NtCellRect clip = nt_paint_clip(paint);
    const int64_t right = (int64_t)clip.origin.x + clip.size.columns;
    const int64_t bottom = (int64_t)clip.origin.y + clip.size.rows;
    for (int64_t y = clip.origin.y; y < bottom; ++y) {
        for (int64_t x = clip.origin.x; x < right; ++x) {
            const uint64_t along = (uint64_t)(progress->vertical ? y : x);
            const uint64_t cell = progress->reversed ? length - 1u - along : along;
            const uint64_t before = cell * steps;
            const uint64_t step = covered <= before ? 0 : covered - before >= steps ? steps : covered - before;
            const NtCellStyle colors = !step ? progress->remaining : step == steps ? progress->filled :
                (NtCellStyle){.foreground=progress->filled.foreground,.background=progress->remaining.background};
            const NtGlyph *glyph = &ramp.steps[step];
            const NtResult result = nt_paint_glyph(paint,(NtCellPoint){(int32_t)x,(int32_t)y},
                                                   (NtByteView){glyph->utf8,glyph->length},1,colors);
            if (result != NT_RESULT_OK) return result;
        }
    }
    return NT_RESULT_OK;
}

static NtResult paint_bar(const Indicator *state, NtPaintContext *paint, NtCellSize size)
{
    if (state->kind == PROGRESS) return paint_progress(&state->options.progress,paint,size);
    const NtScrollBarOptions bar = state->options.scrollbar;
    const bool vertical = bar.vertical;
    const uint32_t length = vertical ? size.rows : size.columns;
    uint32_t start = 0, count = length;
    const uint32_t limit = scroll_limit(bar);
    ScrollbarPaint *snapshot = nt_allocate(&state->allocator,sizeof(*snapshot),NT_ALIGNMENT(ScrollbarPaint));
    if (!snapshot) return NT_RESULT_ALLOCATION_FAILED;
    *snapshot = (ScrollbarPaint){state->allocator,limit,vertical};
    nt_component_attach_paint_data(paint,snapshot,dispose_scrollbar_paint);
    if (limit) {
        count = ratio(length,bar.viewport,bar.content);
        if (!count) count = 1;
        start = ratio(length-count,bar.offset,limit);
    }
    const bool focused = nt_node_same(nt_tree_focus(state->node.tree),state->node);
    const NtGlyph *thumb = focused && bar.focused_thumb_glyph.length ? &bar.focused_thumb_glyph : &bar.thumb_glyph;
    const NtGlyph *track = focused && bar.focused_track_glyph.length ? &bar.focused_track_glyph : &bar.track_glyph;
    const char *stock_thumb = bar.ascii ? (focused ? "@" : "#") : "█";
    const char *stock_track = bar.ascii ? "." : vertical ? (focused ? "┃" : "│") : (focused ? "━" : "─");
    const NtCellRect clip = nt_paint_clip(paint);
    const int64_t right = (int64_t)clip.origin.x + clip.size.columns;
    const int64_t bottom = (int64_t)clip.origin.y + clip.size.rows;
    for (int64_t y = clip.origin.y; y < bottom; ++y) {
        for (int64_t x = clip.origin.x; x < right; ++x) {
            const uint32_t cell = (uint32_t)(vertical ? y : x);
            const bool fill = cell >= start && cell - start < count;
            const NtResult result = nt_paint_glyph(paint,(NtCellPoint){(int32_t)x,(int32_t)y},
                fill ? nt_glyph_view(thumb,stock_thumb) : nt_glyph_view(track,stock_track),1,
                fill ? bar.thumb : bar.track);
            if (result != NT_RESULT_OK) return result;
        }
    }
    return NT_RESULT_OK;
}

static NtResult paint_indicator(const void *value, NtPaintContext *paint, NtCellSize size)
{
    if (!size.columns || !size.rows) return NT_RESULT_OK;
    const Indicator *state = value;
    if (state->kind == PROGRESS || state->kind == SCROLLBAR) return paint_bar(state,paint,size);
    if (state->kind == CURSOR) {
        if (!state->options.cursor.visible || state->phase) return NT_RESULT_OK;
        return nt_paint_glyph(paint,(NtCellPoint){0,0},nt_glyph_view(&state->options.cursor.glyph,"█"),1,
                              state->options.cursor.style);
    }
    const NtWaitOptions *wait = &state->options.wait;
    const char *ascii = "|/-\\";
    static const char *const unicode[] = {"⠋","⠙","⠹","⠸"};
    if (wait->sequence.count) {
        const NtByteView frame = sequence_frame(wait->sequence,state->phase);
        if (wait->ink_alpha > 0) return nt_paint_mix_glyph(paint,(NtCellPoint){0,0},frame,wait->ink,wait->ink_alpha,NULL);
        return nt_paint_glyph(paint,(NtCellPoint){0,0},frame,1,wait->style);
    }
    const NtByteView glyph = wait->frames.count ?
        nt_glyph_view(&wait->frames.glyphs[state->phase % wait->frames.count]," ") :
        wait->ascii ? (NtByteView){ascii+state->phase,1} : (NtByteView){unicode[state->phase],3};
    if (wait->ink_alpha > 0) return nt_paint_mix_glyph(paint,(NtCellPoint){0,0},glyph,wait->ink,wait->ink_alpha,NULL);
    return nt_paint_glyph(paint,(NtCellPoint){0,0},glyph,1,wait->style);
}

static NtResult change_offset(Indicator *state, NtEventContext *context, NtEventReply *reply, int64_t next)
{
    NtScrollBarOptions *bar = &state->options.scrollbar;
    const uint32_t limit = scroll_limit(*bar);
    const uint32_t offset = next <= 0 ? 0 : next >= limit ? limit : (uint32_t)next;
    if (offset != bar->offset) {
        const NtResult result = nt_control_emit(context,NT_CONTROL_SCROLL_CHANGED,offset);
        if (result != NT_RESULT_OK) return result;
        bar->offset = offset;
        reply->invalidate = NT_INVALIDATE_PAINT;
    }
    reply->consume = true;
    return NT_RESULT_OK;
}

static NtResult event_scroll(void *value, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    if (nt_event_phase(context) != NT_EVENT_TARGET) return NT_RESULT_OK;
    Indicator *state = value;
    const NtScrollBarOptions bar = state->options.scrollbar;
    (void)nt_control_press(state->node,&state->press,event,reply);
    const bool down = event->kind == NT_EVENT_POINTER_DOWN && reply->capture == NT_CAPTURE_TAKE;
    if (down || (event->kind == NT_EVENT_POINTER_MOVE && reply->consume)) {
        const NtPlacement *placement = nt_tree_placement(state->node.tree,state->node);
        const ScrollbarPaint *snapshot = placement ? placement->paint_data : NULL;
        const uint32_t limit = scroll_limit(bar);
        if (!snapshot || snapshot->vertical != bar.vertical || snapshot->limit != limit) {
            if (down) {
                reply->capture = NT_CAPTURE_KEEP;
                state->press.tracking = false;
            }
            return NT_RESULT_OK;
        }
        NtLocalPosition point;
        if (!nt_component_local_position(context,&point)) return NT_RESULT_OK;
        const NtCellSize size = placement->surface.bounds.size;
        const uint32_t length = bar.vertical ? size.rows : size.columns;
        const int64_t cell = bar.vertical ? point.y : point.x;
        if (length > 1) {
            const uint32_t bounded = cell <= 0 ? 0 : cell >= length ? length-1 : (uint32_t)cell;
            return change_offset(state,context,reply,ratio(limit,bounded,length-1));
        }
        return NT_RESULT_OK;
    }
    int64_t next = bar.offset;
    if (event->kind == NT_EVENT_WHEEL) {
        const int32_t delta = bar.vertical || !event->data.wheel.dx ?
            event->data.wheel.dy : event->data.wheel.dx;
        if (!delta) return NT_RESULT_OK;
        next += delta;
    } else {
        const uint32_t key = nt_control_key(event,true);
        if (key == (bar.vertical ? NT_KEY_UP : NT_KEY_LEFT)) --next;
        else if (key == (bar.vertical ? NT_KEY_DOWN : NT_KEY_RIGHT)) ++next;
        else if (key == NT_KEY_PAGE_UP) next -= bar.viewport;
        else if (key == NT_KEY_PAGE_DOWN) next += bar.viewport;
        else if (key == NT_KEY_HOME) next = 0;
        else if (key == NT_KEY_END) next = scroll_limit(bar);
        else return NT_RESULT_OK;
    }
    return change_offset(state,context,reply,next);
}

static void dispose_indicator(void *value)
{
    Indicator *state = value;
    const NtAllocator allocator = state->allocator;
    if (state->sequence) nt_release(&allocator,state->sequence,state->sequence_bytes,1);
    nt_release(&allocator,state,sizeof(*state),NT_ALIGNMENT(Indicator));
}

static const NtComponentOps animated_ops = {
    .measure=measure_indicator,.layout=nt_control_leaf,.update=update_indicator,.paint=paint_indicator,.event=NULL,.dispose=dispose_indicator
};
static const NtComponentOps progress_ops = {
    .measure=measure_indicator,.layout=nt_control_leaf,.update=NULL,.paint=paint_indicator,.event=NULL,.dispose=dispose_indicator
};
static const NtComponentOps scrollbar_ops = {
    .measure=measure_indicator,.layout=nt_control_leaf,.update=NULL,.paint=paint_indicator,.event=event_scroll,.dispose=dispose_indicator
};

static NtResult read_indicator_value(const void *value, NtValue *out)
{
    const Indicator *state = value;
    *out = (NtValue){.kind = NT_VALUE_U64,
        .as.u64 = state->kind == PROGRESS ? state->options.progress.value : state->options.scrollbar.offset};
    return NT_RESULT_OK;
}

static NtResult prepare_indicator_value(const void *value, NtValue number, void **prepared)
{
    (void)prepared;
    const Indicator *state = value;
    const uint32_t limit = state->kind == PROGRESS ? state->options.progress.maximum :
        scroll_limit(state->options.scrollbar);
    return number.as.u64 <= limit ? NT_RESULT_OK : NT_RESULT_OUT_OF_RANGE;
}

static void finish_indicator_value(void *value, NtValue number, void *prepared, bool commit)
{
    (void)prepared;
    Indicator *state = value;
    if (commit) {
        if (state->kind == PROGRESS) state->options.progress.value = (uint32_t)number.as.u64;
        else state->options.scrollbar.offset = (uint32_t)number.as.u64;
    }
}

static const NtPropertyDescriptor progress_property = {
    .id = NT_PROPERTY_VALUE, .kind = NT_VALUE_U64, .invalidation = NT_INVALIDATE_PAINT,
    .read = read_indicator_value, .prepare = prepare_indicator_value, .finish = finish_indicator_value
};
static const NtPropertyDescriptor scrollbar_property = {
    .id = NT_PROPERTY_OFFSET, .kind = NT_VALUE_U64, .invalidation = NT_INVALIDATE_PAINT,
    .read = read_indicator_value, .prepare = prepare_indicator_value, .finish = finish_indicator_value
};

/* Give the state an owned copy of a wait sequence and point its options at it. */
static NtResult own_sequence(Indicator *state, IndicatorKind kind, IndicatorOptions *options)
{
    if (kind != WAIT || !options->wait.sequence.count) return NT_RESULT_OK;
    const NtByteView text = options->wait.sequence;
    char *copy = nt_allocate(&state->allocator,text.count,1);
    if (!copy) return NT_RESULT_ALLOCATION_FAILED;
    memcpy(copy,text.data,text.count);
    if (state->sequence) nt_release(&state->allocator,state->sequence,state->sequence_bytes,1);
    state->sequence = copy;
    state->sequence_bytes = text.count;
    options->wait.sequence = (NtByteView){copy,text.count};
    return NT_RESULT_OK;
}

static NtResult mount_indicator(NtTree *tree, NtNodeId parent, NtMountOptions mount, IndicatorKind kind,
                                IndicatorOptions options, NtNodeId *out)
{
    NtResult result = nt_control_validate_mount(tree,parent,out);
    if (result != NT_RESULT_OK) return result;
    result = normalize(kind,&options);
    if (result != NT_RESULT_OK) return result;
    tree->busy = true;
    Indicator *state = nt_allocate(&tree->allocator,sizeof(*state),NT_ALIGNMENT(Indicator));
    tree->busy = false;
    if (!state) return NT_RESULT_ALLOCATION_FAILED;
    *state = (Indicator){.allocator=tree->allocator,.kind=kind};
    result = own_sequence(state,kind,&options);
    if (result != NT_RESULT_OK) {
        dispose_indicator(state);
        return result;
    }
    state->options = options;
    const NtComponentOps *ops = kind == SCROLLBAR ? &scrollbar_ops :
        kind == PROGRESS ? &progress_ops : &animated_ops;
    result = nt_tree_mount(tree,parent,ops,state,mount,&state->node);
    if (result == NT_RESULT_OK) {
        tree->nodes[state->node.slot].closed = kind == PROGRESS || kind == SCROLLBAR;
        if (kind == PROGRESS || kind == SCROLLBAR)
            nt_property_stock_table(tree, state->node,
                                        kind == PROGRESS ? &progress_property : &scrollbar_property, 1);
        *out = state->node;
    } else {
        tree->busy = true;
        dispose_indicator(state);
        tree->busy = false;
    }
    return result;
}

static NtResult get_indicator(const NtTree *tree, NtNodeId node, IndicatorKind kind, Indicator **out)
{
    void *value;
    const NtResult result = nt_control_lookup(tree,node,&progress_ops,&value);
    if (result != NT_RESULT_OK) return result;
    Indicator *state = value;
    if (state->kind != kind) return NT_RESULT_INVALID_ARGUMENT;
    *out = state;
    return NT_RESULT_OK;
}

/* Bars only: giving a cursor or a wait mark its options starts its phase again. */
static bool same_bar(IndicatorKind kind, const IndicatorOptions *now, const IndicatorOptions *next)
{
    if (kind == PROGRESS) {
        const NtProgressOptions *a = &now->progress, *b = &next->progress;
        return a->value == b->value && a->maximum == b->maximum && nt_cell_style_same(a->filled,b->filled) &&
            nt_cell_style_same(a->remaining,b->remaining) && a->vertical == b->vertical && a->reversed == b->reversed &&
            a->ascii == b->ascii && !memcmp(&a->ramp,&b->ramp,sizeof(a->ramp));
    }
    if (kind != SCROLLBAR) return false;
    const NtScrollBarOptions *a = &now->scrollbar, *b = &next->scrollbar;
    return a->content == b->content && a->viewport == b->viewport && a->offset == b->offset &&
        nt_cell_style_same(a->thumb,b->thumb) && nt_cell_style_same(a->track,b->track) && a->vertical == b->vertical &&
        a->ascii == b->ascii && !memcmp(&a->thumb_glyph,&b->thumb_glyph,sizeof(a->thumb_glyph)) &&
        !memcmp(&a->track_glyph,&b->track_glyph,sizeof(a->track_glyph)) &&
        !memcmp(&a->focused_thumb_glyph,&b->focused_thumb_glyph,sizeof(a->focused_thumb_glyph)) &&
        !memcmp(&a->focused_track_glyph,&b->focused_track_glyph,sizeof(a->focused_track_glyph));
}

static NtResult set_indicator(NtTree *tree, NtNodeId node, IndicatorKind kind, IndicatorOptions options)
{
    if (!tree) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    Indicator *state;
    NtResult result = get_indicator(tree,node,kind,&state);
    if (result != NT_RESULT_OK) return result;
    result = normalize(kind,&options);
    if (result != NT_RESULT_OK) return result;
    if (same_bar(kind,&state->options,&options)) return NT_RESULT_OK;
    const bool rotates = kind == PROGRESS ? state->options.progress.vertical != options.progress.vertical :
        kind == SCROLLBAR && state->options.scrollbar.vertical != options.scrollbar.vertical;
    result = own_sequence(state,kind,&options);
    if (result != NT_RESULT_OK) return result;
    if (kind == WAIT && !options.wait.sequence.count && state->sequence) {
        nt_release(&state->allocator,state->sequence,state->sequence_bytes,1);
        state->sequence = NULL;
    }
    if (kind == CURSOR || kind == WAIT) {
        tree->nodes[node.slot].updated = false;
        state->phase = 0;
    }
    state->options = options;
    nt_tree_dirty_stock(tree,node.slot,rotates ? NT_INVALIDATE_LAYOUT : NT_INVALIDATE_PAINT);
    return NT_RESULT_OK;
}

NtResult nt_cursor_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                         NtCursorOptions options, NtNodeId *out)
{
    return mount_indicator(tree,parent,mount,CURSOR,(IndicatorOptions){.cursor=options},out);
}

NtResult nt_cursor_set(NtTree *tree, NtNodeId node, NtCursorOptions options)
{
    return set_indicator(tree,node,CURSOR,(IndicatorOptions){.cursor=options});
}

NtResult nt_wait_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount, NtWaitOptions options, NtNodeId *out)
{
    return mount_indicator(tree,parent,mount,WAIT,(IndicatorOptions){.wait=options},out);
}

NtResult nt_wait_set(NtTree *tree, NtNodeId node, NtWaitOptions options)
{
    return set_indicator(tree,node,WAIT,(IndicatorOptions){.wait=options});
}

NtResult nt_progress_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount, NtProgressOptions options,
                           NtNodeId *out)
{
    return mount_indicator(tree,parent,mount,PROGRESS,(IndicatorOptions){.progress=options},out);
}

NtResult nt_progress_set(NtTree *tree, NtNodeId node, NtProgressOptions options)
{
    return set_indicator(tree,node,PROGRESS,(IndicatorOptions){.progress=options});
}

NtResult nt_progress_get(const NtTree *tree, NtNodeId node, NtProgressOptions *out)
{
    if (!out) return NT_RESULT_INVALID_ARGUMENT;
    Indicator *state;
    const NtResult result = get_indicator(tree,node,PROGRESS,&state);
    if (result == NT_RESULT_OK) *out = state->options.progress;
    return result;
}

NtResult nt_scrollbar_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount, NtScrollBarOptions options,
                            NtNodeId *out)
{
    return mount_indicator(tree,parent,mount,SCROLLBAR,(IndicatorOptions){.scrollbar=options},out);
}

NtResult nt_scrollbar_set(NtTree *tree, NtNodeId node, NtScrollBarOptions options)
{
    return set_indicator(tree,node,SCROLLBAR,(IndicatorOptions){.scrollbar=options});
}

NtResult nt_scrollbar_get(const NtTree *tree, NtNodeId node, NtScrollBarOptions *out)
{
    if (!out) return NT_RESULT_INVALID_ARGUMENT;
    Indicator *state;
    const NtResult result = get_indicator(tree,node,SCROLLBAR,&state);
    if (result == NT_RESULT_OK) *out = state->options.scrollbar;
    return result;
}
