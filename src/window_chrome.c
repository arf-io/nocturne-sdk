#include <nocturne/window_chrome.h>
#include <nocturne/text_paint.h>

#include "allocator.h"
#include "controls_internal.h"
#include "skin_internal.h"

#include <string.h>

typedef struct ChromeState {
    NtAllocator allocator;
    NtWindowChrome chrome;
    char *labels;               /* All label bytes, owned. */
    size_t bytes;
    size_t pressed;             /* Index pressed, or count. */
    NtNodeId mount;
    NtPointerId pointer;
} ChromeState;

NT_DECLARE_ALIGNMENT(ChromeState);

static const NtComponentOps chrome_ops;

static bool valid_chrome(const NtWindowChrome *chrome)
{
    if (!chrome || chrome->count > NT_WINDOW_CHROME_MAX_CONTROLS || !chrome->control.columns ||
        !chrome->control.rows || chrome->control.columns > INT32_MAX || chrome->control.rows > INT32_MAX ||
        chrome->inset > INT32_MAX || chrome->gap > INT32_MAX || chrome->top > INT32_MAX ||
        (chrome->side != NT_WINDOW_CHROME_RIGHT && chrome->side != NT_WINDOW_CHROME_LEFT) ||
        chrome->placement < NT_WINDOW_CHROME_TEXT_FRAMED || chrome->placement > NT_WINDOW_CHROME_TEXT_MIDDLE)
        return false;
    for (size_t i = 0; i < chrome->count; ++i) {
        const NtWindowControl *c = &chrome->controls[i];
        if (c->action < NT_WINDOW_ACTION_CLOSE || c->action > NT_WINDOW_ACTION_CUSTOM ||
            !nt_glyph_valid(c->glyph) || (c->label.count && !c->label.data) ||
            !nt_border_glyphs_valid(&c->border)) return false;
    }
    return true;
}

NtResult nt_window_chrome_layout(const NtWindowChrome *chrome, uint32_t width,
                                 NtCellRect out[NT_WINDOW_CHROME_MAX_CONTROLS])
{
    if (!out || !valid_chrome(chrome)) return NT_RESULT_INVALID_ARGUMENT;
    const int64_t w = chrome->control.columns, n = (int64_t)chrome->count;
    const int64_t total = n ? n * w + (n - 1) * (int64_t)chrome->gap : 0;
    int64_t start = chrome->side == NT_WINDOW_CHROME_LEFT ? (int64_t)chrome->inset
                                                          : (int64_t)width - chrome->inset - total;
    if (start < 0) start = 0;
    if (start + total > INT32_MAX) return NT_RESULT_OUT_OF_RANGE;
    for (size_t i = 0; i < chrome->count; ++i)
        out[i] = (NtCellRect){{(int32_t)(start + (int64_t)i * (w + chrome->gap)),(int32_t)chrome->top},chrome->control};
    return NT_RESULT_OK;
}

NtResult nt_window_chrome_hit(const NtWindowChrome *chrome, uint32_t width, NtCellPoint point, size_t *index)
{
    if (!index) return NT_RESULT_INVALID_ARGUMENT;
    NtCellRect rects[NT_WINDOW_CHROME_MAX_CONTROLS];
    const NtResult result = nt_window_chrome_layout(chrome,width,rects);
    if (result != NT_RESULT_OK) return result;
    *index = chrome->count;
    for (size_t i = 0; i < chrome->count; ++i) {
        const NtCellRect r = rects[i];
        if (point.x >= r.origin.x && point.y >= r.origin.y &&
            (int64_t)point.x < (int64_t)r.origin.x + r.size.columns &&
            (int64_t)point.y < (int64_t)r.origin.y + r.size.rows) {
            *index = i;
            break;
        }
    }
    return NT_RESULT_OK;
}

static NtResult measure_chrome(const void *value, NtMeasureContext *context, NtConstraints bounds, NtCellSize *out)
{
    const ChromeState *state = value;
    (void)context;
    const NtWindowChrome *c = &state->chrome;
    const uint64_t n = c->count;
    const uint64_t columns = (uint64_t)c->inset + n * c->control.columns + (n ? (n - 1) * c->gap : 0);
    const uint64_t rows = (uint64_t)c->top + c->control.rows;
    *out = nt_control_fit((NtCellSize){columns > UINT32_MAX ? UINT32_MAX : (uint32_t)columns,
                                       rows > UINT32_MAX ? UINT32_MAX : (uint32_t)rows}, bounds);
    return NT_RESULT_OK;
}

static NtResult paint_stroke(NtPaintContext *paint, NtCellRect r, int32_t x, int32_t y, NtGlyph glyph,
                             const char *stock, NtRgba ink)
{
    const NtByteView bytes = glyph.length ? (NtByteView){glyph.utf8,glyph.length} : (NtByteView){stock,strlen(stock)};
    return nt_paint_glyph(paint,(NtCellPoint){r.origin.x+x,r.origin.y+y},bytes,1,(NtCellStyle){.foreground=ink,.background={0}});
}

static NtResult paint_frame(NtPaintContext *paint, NtCellRect r, const NtWindowControl *c)
{
    const int32_t w = (int32_t)r.size.columns, h = (int32_t)r.size.rows;
    const NtBorderGlyphs *g = &c->border;
    const NtRgba ink = c->ink.foreground;
    if (w < 2 || h < 2) return NT_RESULT_OK;
    NtResult result = NT_RESULT_OK;
    for (int32_t x = 1; x < w - 1 && result == NT_RESULT_OK; ++x) {
        result = paint_stroke(paint,r,x,0,g->horizontal,"\xe2\x94\x80",ink);
        if (result == NT_RESULT_OK) result = paint_stroke(paint,r,x,h-1,g->horizontal,"\xe2\x94\x80",ink);
    }
    for (int32_t y = 1; y < h - 1 && result == NT_RESULT_OK; ++y) {
        result = paint_stroke(paint,r,0,y,g->vertical,"\xe2\x94\x82",ink);
        if (result == NT_RESULT_OK) result = paint_stroke(paint,r,w-1,y,g->vertical,"\xe2\x94\x82",ink);
    }
    if (result == NT_RESULT_OK) result = paint_stroke(paint,r,0,0,g->top_left,"\xe2\x94\x8c",ink);
    if (result == NT_RESULT_OK) result = paint_stroke(paint,r,w-1,0,g->top_right,"\xe2\x94\x90",ink);
    if (result == NT_RESULT_OK) result = paint_stroke(paint,r,0,h-1,g->bottom_left,"\xe2\x94\x94",ink);
    if (result == NT_RESULT_OK) result = paint_stroke(paint,r,w-1,h-1,g->bottom_right,"\xe2\x94\x98",ink);
    return result;
}

static NtResult paint_text(const ChromeState *state, NtPaintContext *paint, NtCellRect r, const NtWindowControl *c)
{
    char text[NT_GLYPH_BYTES + 1 + 512];
    size_t n = 0;
    if (c->glyph.length) {
        memcpy(text,c->glyph.utf8,c->glyph.length);
        n = c->glyph.length;
        if (c->label.count) text[n++] = ' ';
    }
    NtByteView source = {text,n};
    char *joined = NULL;
    const size_t total = n + c->label.count;
    if (total > sizeof(text)) {
        joined = nt_allocate(&state->allocator,total,1);
        if (!joined) return NT_RESULT_ALLOCATION_FAILED;
        memcpy(joined,text,n);
        source.data = joined;
    }
    if (c->label.count) memcpy((char *)source.data + n,c->label.data,c->label.count);
    source.count = total;
    NtResult result = NT_RESULT_OK;
    if (total) {
        const NtWidthPolicy width = {.ambiguous=NT_WIDTH_ONE,.emoji=NT_WIDTH_TWO};
        NtTextLayout *line;
        const NtTextLayoutOptions measure = {.width=width,.bounds={.columns={.min=0,.max=INT32_MAX,.bounded=false},.rows={.min=0,.max=1,.bounded=true}},
                                             .wrap=NT_WRAP_NONE,.tab_stop=4};
        result = nt_text_layout_create_borrowed(nt_control_allocator(&state->allocator),source,&measure,&line);
        if (result == NT_RESULT_OK) {
            const uint32_t columns = nt_text_layout_size(line).columns;
            nt_text_layout_destroy(line);
            const uint32_t w = r.size.columns, h = r.size.rows;
            const uint32_t x = state->chrome.placement == NT_WINDOW_CHROME_TEXT_MIDDLE ? w / 2 :
                state->chrome.placement == NT_WINDOW_CHROME_TEXT_CENTERED ?
                (columns < w ? (w - columns) / 2 : 0) : columns + 2 < w ? (w - columns) / 2 : (w > 2 ? 2 : 0);
            const uint32_t y = h / 2;
            const NtTextLayoutOptions wrapped = {.width=width,.bounds={.columns={.min=0,.max=w-x,.bounded=true},.rows={.min=0,.max=h-y,.bounded=true}},
                                                 .wrap=NT_WRAP_CLUSTER,.tab_stop=4};
            NtTextLayout *layout;
            result = nt_text_layout_create_borrowed(nt_control_allocator(&state->allocator),source,&wrapped,&layout);
            if (result == NT_RESULT_OK) {
                const NtTextPaintOptions options = {.base={.color={.foreground=c->ink.foreground,.background={0}}}};
                result = nt_component_paint_text(paint,(NtCellPoint){r.origin.x+(int32_t)x,r.origin.y+(int32_t)y},
                                                 layout,&options);
                nt_text_layout_destroy(layout);
            }
        }
    }
    if (joined) nt_release(&state->allocator,joined,total,1);
    return result;
}

static NtResult paint_chrome(const void *value, NtPaintContext *paint, NtCellSize assigned)
{
    const ChromeState *state = value;
    NtCellRect rects[NT_WINDOW_CHROME_MAX_CONTROLS];
    NtResult result = nt_window_chrome_layout(&state->chrome,assigned.columns,rects);
    for (size_t i = 0; i < state->chrome.count && result == NT_RESULT_OK; ++i) {
        const NtWindowControl *c = &state->chrome.controls[i];
        if (c->ink.background.alpha) result = nt_paint_fill(paint,rects[i],c->ink.background);
        if (result == NT_RESULT_OK && c->framed) result = paint_frame(paint,rects[i],c);
        if (result == NT_RESULT_OK) result = paint_text(state,paint,rects[i],c);
    }
    return result;
}

static NtResult event_chrome(void *value, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    ChromeState *state = value;
    if (nt_event_phase(context) != NT_EVENT_TARGET) return NT_RESULT_OK;
    if (event->kind != NT_EVENT_POINTER_DOWN && event->kind != NT_EVENT_POINTER_UP) return NT_RESULT_OK;
    NtCellPoint local;
    if (!nt_event_local_position(context,&local)) return NT_RESULT_OK;
    NtNodeGeometry geometry;
    size_t index = state->chrome.count;
    if (nt_tree_geometry(state->mount.tree,state->mount,&geometry) != NT_RESULT_OK ||
        nt_window_chrome_hit(&state->chrome,geometry.bounds.size.columns,local,&index) != NT_RESULT_OK)
        return NT_RESULT_OK;
    if (event->kind == NT_EVENT_POINTER_DOWN) {
        state->pressed = index;
        state->pointer = event->data.pointer.id;
        if (index < state->chrome.count) {
            reply->consume = true;
            reply->capture = NT_CAPTURE_TAKE;
        }
        return NT_RESULT_OK;
    }
    const size_t pressed = state->pressed;
    state->pressed = state->chrome.count;
    if (pressed >= state->chrome.count || pressed != index || event->data.pointer.id != state->pointer)
        return NT_RESULT_OK;
    reply->consume = true;
    reply->capture = NT_CAPTURE_RELEASE;
    const char byte = (char)(uint8_t)index;
    return nt_event_emit(context,NT_INTENT_WINDOW_CHROME,(NtByteView){&byte,1});
}

static void release_labels(ChromeState *state)
{
    if (state->labels) nt_release(&state->allocator,state->labels,state->bytes,1);
    state->labels = NULL;
    state->bytes = 0;
}

static void dispose_chrome(void *value)
{
    ChromeState *state = value;
    const NtAllocator allocator = state->allocator;
    release_labels(state);
    nt_release(&allocator,state,sizeof(*state),NT_ALIGNMENT(ChromeState));
}

static const NtComponentOps chrome_ops = {.measure=measure_chrome,.layout=nt_control_leaf,.update=NULL,.paint=paint_chrome,.event=event_chrome,.dispose=dispose_chrome};

/* Copy the chrome with labels moved into one owned buffer. */
static NtResult adopt(ChromeState *state, const NtWindowChrome *chrome)
{
    size_t bytes = 0;
    for (size_t i = 0; i < chrome->count; ++i) {
        if (chrome->controls[i].label.count > SIZE_MAX - bytes) return NT_RESULT_OUT_OF_RANGE;
        bytes += chrome->controls[i].label.count;
    }
    char *labels = bytes ? nt_allocate(&state->allocator,bytes,1) : NULL;
    if (bytes && !labels) return NT_RESULT_ALLOCATION_FAILED;
    release_labels(state);
    state->chrome = *chrome;
    state->labels = labels;
    state->bytes = bytes;
    size_t at = 0;
    for (size_t i = 0; i < chrome->count; ++i) {
        const NtByteView label = chrome->controls[i].label;
        if (label.count) memcpy(labels + at,label.data,label.count);
        state->chrome.controls[i].label = (NtByteView){label.count ? labels + at : NULL,label.count};
        at += label.count;
    }
    state->pressed = chrome->count;
    return NT_RESULT_OK;
}

NtResult nt_window_chrome_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                                const NtWindowChrome *chrome, NtNodeId *out)
{
    if (!valid_chrome(chrome)) return NT_RESULT_INVALID_ARGUMENT;
    NtResult result = nt_control_validate_mount(tree,parent,out);
    if (result != NT_RESULT_OK) return result;
    tree->busy = true;
    ChromeState *state = nt_allocate(&tree->allocator,sizeof(*state),NT_ALIGNMENT(ChromeState));
    if (state) {
        *state = (ChromeState){.allocator=tree->allocator};
        result = adopt(state,chrome);
    } else result = NT_RESULT_ALLOCATION_FAILED;
    tree->busy = false;
    if (result == NT_RESULT_OK) result = nt_tree_mount(tree,parent,&chrome_ops,state,mount,out);
    if (result == NT_RESULT_OK) state->mount = *out;
    if (result != NT_RESULT_OK && state) {
        tree->busy = true;
        dispose_chrome(state);
        tree->busy = false;
    }
    return result;
}

NtResult nt_window_chrome_set(NtTree *tree, NtNodeId node, const NtWindowChrome *chrome)
{
    if (!valid_chrome(chrome)) return NT_RESULT_INVALID_ARGUMENT;
    void *value;
    NtResult result = nt_control_lookup(tree,node,&chrome_ops,&value);
    if (result != NT_RESULT_OK) return result;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    tree->busy = true;
    result = adopt(value,chrome);
    tree->busy = false;
    if (result == NT_RESULT_OK) result = nt_tree_invalidate(tree,node,NT_INVALIDATE_LAYOUT);
    return result;
}
