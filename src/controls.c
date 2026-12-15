#include "controls_internal.h"
#include "property_internal.h"
#include "skin_internal.h"

#include <string.h>

static const NtControlMarks stock_marks = {
    .button_open = {.utf8="[",.length=1}, .button_close = {.utf8="]",.length=1},
    .item_off = {.utf8="[ ] ",.length=4}, .item_on = {.utf8="[*] ",.length=4},
    .checkbox_off = {.utf8="[ ] ",.length=4}, .checkbox_on = {.utf8="[x] ",.length=4},
    .radio_off = {.utf8="( ) ",.length=4}, .radio_on = {.utf8="(*) ",.length=4},
    .list_off = {.utf8="    ",.length=4}, .list_on = {.utf8=" >  ",.length=4},
    .choice_disabled = {.utf8=" -  ",.length=4},
    .select_closed = {.utf8="v ",.length=2}, .select_open = {.utf8="^ ",.length=2},
};

NtControlMarks nt_control_marks_default(void)
{
    return stock_marks;
}

NtControlStyle nt_control_style_default(void)
{
    return (NtControlStyle){
        .normal = {.foreground={230,234,241,255},.background={31,37,48,255}},
        .focused = {.foreground={250,251,255,255},.background={55,70,102,255}},
        .engaged = {.foreground={19,26,35,255},.background={147,214,255,255}},
        .width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO},
        .marks = stock_marks,
    };
}

/* Count the scalars of a mark, or return UINT32_MAX when one is malformed
 * or does not occupy exactly one column. */
static uint32_t mark_scan(const char *utf8, size_t length)
{
    const NtByteView text = {utf8,length};
    size_t offset = 0;
    uint32_t columns = 0;
    while (offset < length) {
        const size_t first = offset;
        uint32_t scalar;
        if (nt_utf8_decode(text,&offset,&scalar) != NT_RESULT_OK ||
            !nt_glyph_utf8((NtByteView){utf8 + first,offset - first}).length) return UINT32_MAX;
        ++columns;
    }
    return columns;
}

NtMark nt_mark_text(const char *utf8)
{
    NtMark mark = {0};
    const size_t length = utf8 ? strlen(utf8) : 0;
    if (!length || length > NT_MARK_BYTES || mark_scan(utf8,length) == UINT32_MAX) return mark;
    memcpy(mark.utf8,utf8,length);
    mark.length = (uint8_t)length;
    return mark;
}

static bool mark_valid(const NtMark *mark)
{
    return mark->length <= NT_MARK_BYTES && mark_scan(mark->utf8,mark->length) != UINT32_MAX;
}

uint32_t nt_mark_columns(const NtMark *mark)
{
    return mark_scan(mark->utf8,mark->length);
}

const NtControlMarks *nt_control_marks(const NtControlStyle *style)
{
    return style->custom_marks ? &style->marks : &stock_marks;
}

NtResult nt_mark_paint(NtPaintContext *paint, const NtMark *mark, uint32_t x, uint32_t y,
                       uint32_t limit, NtCellStyle colors)
{
    const NtByteView text = {mark->utf8,mark->length};
    size_t offset = 0;
    for (uint32_t column = 0; offset < mark->length && column < limit; ++column) {
        const size_t first = offset;
        uint32_t scalar;
        NtResult result = nt_utf8_decode(text,&offset,&scalar);
        if (result == NT_RESULT_OK)
            result = nt_paint_glyph(paint,(NtCellPoint){(int32_t)(x + column),(int32_t)y},
                                    (NtByteView){mark->utf8 + first,offset - first},1,colors);
        if (result != NT_RESULT_OK) return result;
    }
    return NT_RESULT_OK;
}

bool nt_control_style_valid(NtControlStyle style)
{
    if (style.custom_marks) {
        const NtMark *marks = &style.marks.button_open;
        for (size_t i = 0; i < sizeof(style.marks) / sizeof(NtMark); ++i)
            if (!mark_valid(&marks[i])) return false;
    }
    return (style.width.ambiguous == NT_WIDTH_ONE || style.width.ambiguous == NT_WIDTH_TWO) &&
           (style.width.emoji == NT_WIDTH_ONE || style.width.emoji == NT_WIDTH_TWO) &&
           style.wrap >= NT_WRAP_NONE && style.wrap <= NT_WRAP_CLUSTER;
}

const NtAllocator *nt_control_allocator(const NtAllocator *allocator)
{
    return allocator->allocate ? allocator : NULL;
}

NtResult nt_control_validate_mount(const NtTree *tree, NtNodeId parent, const NtNodeId *out)
{
    if (!tree || !out) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    if (nt_node_null(parent)) return tree->root == NT_NO_SLOT ? NT_RESULT_OK : NT_RESULT_INVALID_ARGUMENT;
    return nt_node_validate(tree, parent);
}

NtResult nt_control_lookup(const NtTree *tree, NtNodeId node, const NtComponentOps *ops, void **out)
{
    if (!tree) return NT_RESULT_INVALID_ARGUMENT;
    const NtResult result = nt_node_validate(tree, node);
    if (result != NT_RESULT_OK) return result;
    if (tree->nodes[node.slot].ops.measure != ops->measure) return NT_RESULT_INVALID_ARGUMENT;
    *out = tree->nodes[node.slot].state;
    return NT_RESULT_OK;
}

NtResult nt_control_leaf(const void *state, NtLayoutContext *context, NtCellSize assigned)
{
    (void)state;
    (void)assigned;
    return nt_layout_child_count(context) ? NT_RESULT_INVALID_ARGUMENT : NT_RESULT_OK;
}

static uint32_t fit(uint32_t extent, NtExtentRange bounds)
{
    if (extent < bounds.min) return bounds.min;
    return bounds.bounded && extent > bounds.max ? bounds.max : extent;
}

NtCellSize nt_control_fit(NtCellSize size, NtConstraints constraints)
{
    return (NtCellSize){fit(size.columns, constraints.columns), fit(size.rows, constraints.rows)};
}

NtCellStyle nt_control_colors(NtNodeId node, NtControlStyle style, bool engaged)
{
    if (nt_node_same(nt_tree_focus(node.tree), node)) return style.focused;
    return engaged ? style.engaged : style.normal;
}

NtResult nt_control_text_layout(const NtAllocator *allocator, const NtText *text, NtWidthPolicy width,
                                NtWrapMode wrap, NtConstraints bounds, bool owned, NtTextLayout **out)
{
    if (bounds.columns.min > INT32_MAX) bounds.columns.min = INT32_MAX;
    if (bounds.columns.max > INT32_MAX) bounds.columns.max = INT32_MAX;
    if (bounds.rows.min > INT32_MAX) bounds.rows.min = INT32_MAX;
    if (bounds.rows.max > INT32_MAX) bounds.rows.max = INT32_MAX;
    const NtTextLayoutOptions options = {.width=width,.bounds=bounds,.wrap=wrap,
                                         .base_direction=NT_DIRECTION_AUTO,.tab_stop=4};
    return owned ? nt_text_layout_create(nt_control_allocator(allocator), text, &options, out) :
        nt_text_layout_create_borrowed(nt_control_allocator(allocator), nt_text_bytes(text), &options, out);
}

NtResult nt_control_draw_label(const NtAllocator *allocator, const NtText *text, NtWidthPolicy width,
                                NtPaintContext *paint, uint32_t x, uint32_t y, uint32_t columns,
                                NtCellStyle colors)
{
    return nt_control_draw_wrapped(allocator,text,width,NT_WRAP_NONE,paint,x,y,(NtCellSize){columns,1},colors);
}

NtResult nt_control_draw_wrapped(const NtAllocator *allocator, const NtText *text, NtWidthPolicy width,
                                 NtWrapMode wrap, NtPaintContext *paint, uint32_t x, uint32_t y,
                                 NtCellSize box, NtCellStyle colors)
{
    if (!box.columns || !box.rows || !nt_text_bytes(text).count) return NT_RESULT_OK;
    if (x > INT32_MAX || y > INT32_MAX) return NT_RESULT_OUT_OF_RANGE;
    NtTextLayout *layout;
    const NtConstraints bounds = {.columns={.min=0,.max=box.columns,.bounded=true},.rows={.min=0,.max=wrap == NT_WRAP_NONE ? 1 : box.rows,.bounded=true}};
    NtResult result = nt_control_text_layout(allocator,text,width,wrap,bounds,false,&layout);
    if (result != NT_RESULT_OK) return result;
    const NtTextPaintOptions options = {.base={.color=colors}};
    result = nt_component_paint_text(paint,(NtCellPoint){(int32_t)x,(int32_t)y},layout,&options);
    nt_text_layout_destroy(layout);
    return result;
}

NtResult nt_control_emit(NtEventContext *context, NtControlEventKind kind, uint64_t value)
{
    char bytes[9] = {(char)kind};
    for (unsigned i = 0; i < 8; ++i) bytes[i + 1] = (char)(uint8_t)(value >> (i * 8));
    return nt_event_emit(context, NT_INTENT_CONTROL, (NtByteView){bytes,sizeof(bytes)});
}

NtResult nt_control_event_decode(NtIntentView intent, NtControlEvent *out)
{
    if (!out || intent.kind != NT_INTENT_CONTROL || intent.payload.count != 9 || !intent.payload.data)
        return NT_RESULT_INVALID_ARGUMENT;
    const unsigned char *bytes = (const unsigned char *)intent.payload.data;
    if (bytes[0] > NT_CONTROL_EDITOR_SUBMITTED) return NT_RESULT_INVALID_ARGUMENT;
    const NtControlEventKind kind = (NtControlEventKind)bytes[0];
    uint64_t value = 0;
    for (unsigned i = 0; i < 8; ++i) value |= (uint64_t)bytes[i + 1] << (i * 8);
    if ((kind == NT_CONTROL_CHECKBOX_CHANGED || kind == NT_CONTROL_ITEM_CHANGED) && value > 1)
        return NT_RESULT_INVALID_ARGUMENT;
    if (kind == NT_CONTROL_SCROLL_CHANGED && value > UINT32_MAX) return NT_RESULT_INVALID_ARGUMENT;
    if ((kind == NT_CONTROL_ACTIVATED || kind == NT_CONTROL_EDITOR_CHANGED ||
         kind == NT_CONTROL_EDITOR_SUBMITTED) && value) return NT_RESULT_INVALID_ARGUMENT;
    *out = (NtControlEvent){.kind=kind,.value=value};
    return NT_RESULT_OK;
}

bool nt_control_pointer_inside(NtNodeId node, const NtPointerInput *pointer)
{
    NtNodeId found;
    return pointer->has_position && nt_tree_hit(node.tree,pointer->position,&found) == NT_RESULT_OK &&
           nt_node_same(found,node);
}

bool nt_control_pressed(NtNodeId node, NtControlPress press)
{
    return press.tracking && press.inside && nt_node_same(nt_tree_capture(node.tree,press.pointer), node);
}

uint32_t nt_control_key(const NtEvent *event, bool repeat)
{
    if (event->kind != NT_EVENT_KEY) return 0;
    const NtKeyInput key = event->data.key;
    if (key.modifiers & ~(NT_MOD_NUM_LOCK | NT_MOD_CAPS_LOCK)) return 0;
    return key.state == NT_KEY_PRESS || (repeat && key.state == NT_KEY_REPEAT) ? key.key : 0;
}

bool nt_control_press(NtNodeId node, NtControlPress *press, const NtEvent *event, NtEventReply *reply)
{
    if (event->kind == NT_EVENT_FOCUS_GAIN || event->kind == NT_EVENT_FOCUS_LOSS) {
        if (event->kind == NT_EVENT_FOCUS_LOSS) press->tracking = false;
        reply->invalidate = NT_INVALIDATE_PAINT;
        return false;
    }
    if (event->kind == NT_EVENT_POINTER_CANCEL) {
        if (press->tracking && press->pointer == event->data.pointer_cancel.id) {
            press->tracking = false;
            reply->invalidate = NT_INVALIDATE_PAINT;
        }
        return false;
    }
    if (event->kind != NT_EVENT_POINTER_DOWN && event->kind != NT_EVENT_POINTER_MOVE &&
        event->kind != NT_EVENT_POINTER_UP) return false;
    const NtPointerInput *pointer = &event->data.pointer;
    const bool owns = press->tracking && nt_node_same(nt_tree_capture(node.tree,press->pointer),node);
    if (event->kind == NT_EVENT_POINTER_DOWN && pointer->button == NT_BUTTON_PRIMARY && !owns &&
        nt_control_pointer_inside(node,pointer)) {
        *press = (NtControlPress){pointer->id,true,true};
        reply->capture = NT_CAPTURE_TAKE;
        reply->focus = node.tree->nodes[node.slot].options.focusable;
        reply->consume = true;
        reply->invalidate = NT_INVALIDATE_PAINT;
    } else if (owns && press->pointer == pointer->id) {
        const bool inside = nt_control_pointer_inside(node,pointer);
        if (event->kind == NT_EVENT_POINTER_MOVE) {
            if (inside != press->inside) reply->invalidate = NT_INVALIDATE_PAINT;
            press->inside = inside;
            reply->consume = true;
        } else if (event->kind == NT_EVENT_POINTER_UP && pointer->button == NT_BUTTON_PRIMARY) {
            press->tracking = false;
            reply->capture = NT_CAPTURE_RELEASE;
            reply->consume = true;
            reply->invalidate = NT_INVALIDATE_PAINT;
            return inside;
        }
    }
    return false;
}

typedef enum PressKind { BUTTON, ITEM, CHECKBOX } PressKind;
typedef struct PressControl {
    NtAllocator allocator;
    NtNodeId node;
    NtControlStyle style;
    NtText *label;
    NtControlPress press;
    PressKind kind;
    bool value;
} PressControl;

NT_DECLARE_ALIGNMENT(PressControl);

/* The marks before and after the label, and the columns they reserve. A
 * two-state control reserves the wider state so its label stays put. */
typedef struct PressMarks { const NtMark *before, *after; uint32_t lead, trail; } PressMarks;

static PressMarks press_marks(const PressControl *state)
{
    const NtControlMarks *marks = nt_control_marks(&state->style);
    if (state->kind == BUTTON)
        return (PressMarks){&marks->button_open,&marks->button_close,
                            nt_mark_columns(&marks->button_open),nt_mark_columns(&marks->button_close)};
    const NtMark *off = state->kind == ITEM ? &marks->item_off : &marks->checkbox_off;
    const NtMark *on = state->kind == ITEM ? &marks->item_on : &marks->checkbox_on;
    const uint32_t a = nt_mark_columns(off), b = nt_mark_columns(on);
    return (PressMarks){state->value ? on : off,NULL,a > b ? a : b,0};
}

static NtResult measure_press(const void *value, NtMeasureContext *context,
                              NtConstraints bounds, NtCellSize *out)
{
    if (nt_measure_child_count(context)) return NT_RESULT_INVALID_ARGUMENT;
    const PressControl *state = value;
    NtTextLayout *layout;
    const PressMarks marks = press_marks(state);
    const uint32_t chrome = marks.lead + marks.trail;
    const bool wrap = state->style.wrap != NT_WRAP_NONE;
    /* A wrapping label measures at the widest columns it may take. */
    const NtConstraints text = wrap && bounds.columns.bounded ?
        (NtConstraints){.columns={.min=0,.max=bounds.columns.max > chrome ? bounds.columns.max - chrome : 0,.bounded=true},.rows={.min=0,.max=0,.bounded=false}} :
        (NtConstraints){.rows={.min=0,.max=1,.bounded=true}};
    const NtResult result = nt_control_text_layout(&state->allocator,state->label,state->style.width,
        wrap ? state->style.wrap : NT_WRAP_NONE,text,false,&layout);
    if (result != NT_RESULT_OK) return result;
    const NtCellSize label = nt_text_layout_size(layout);
    nt_text_layout_destroy(layout);
    /* Saturate so that a very long label cannot wrap the preferred width. */
    *out = nt_control_fit((NtCellSize){label.columns > UINT32_MAX - chrome ? UINT32_MAX : label.columns + chrome,
                                       wrap && label.rows > 1 ? label.rows : 1},bounds);
    return NT_RESULT_OK;
}

static NtResult paint_press(const void *value, NtPaintContext *paint, NtCellSize size)
{
    if (!size.columns || !size.rows) return NT_RESULT_OK;
    const PressControl *state = value;
    const NtCellStyle colors = nt_control_pressed(state->node,state->press) ? state->style.engaged :
        nt_control_colors(state->node,state->style,state->value);
    NtResult result = nt_paint_fill(paint,(NtCellRect){{0,0},size},colors.background);
    if (result != NT_RESULT_OK) return result;
    const PressMarks marks = press_marks(state);
    result = nt_mark_paint(paint,marks.before,0,0,size.columns,colors);
    /* The closing mark keeps the far edge and yields to the opening one. */
    if (result == NT_RESULT_OK && marks.after && size.columns > marks.lead) {
        const uint32_t room = size.columns - marks.lead;
        const uint32_t shown = marks.trail < room ? marks.trail : room;
        result = nt_mark_paint(paint,marks.after,size.columns - shown,0,shown,colors);
    }
    if (result != NT_RESULT_OK || size.columns <= marks.lead + marks.trail) return result;
    return nt_control_draw_wrapped(&state->allocator,state->label,state->style.width,state->style.wrap,paint,
                                   marks.lead,0,(NtCellSize){size.columns - marks.lead - marks.trail,size.rows},colors);
}

static NtResult event_press(void *value, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    if (nt_event_phase(context) != NT_EVENT_TARGET) return NT_RESULT_OK;
    PressControl *state = value;
    const uint32_t key = nt_control_key(event,false);
    if (!nt_control_press(state->node,&state->press,event,reply) && key != NT_KEY_ENTER && key != ' ')
        return NT_RESULT_OK;
    const bool next = state->kind != BUTTON && !state->value;
    const NtControlEventKind kind = state->kind == BUTTON ? NT_CONTROL_ACTIVATED :
        state->kind == ITEM ? NT_CONTROL_ITEM_CHANGED : NT_CONTROL_CHECKBOX_CHANGED;
    const NtResult result = nt_control_emit(context,kind,next);
    if (result != NT_RESULT_OK) {
        /* A failed release still retires the pressed visual. */
        if (event->kind == NT_EVENT_POINTER_UP) nt_tree_dirty_stock((NtTree *)state->node.tree,state->node.slot,NT_INVALIDATE_PAINT);
        return result;
    }
    state->value = next;
    reply->consume = true;
    reply->invalidate = NT_INVALIDATE_PAINT;
    return NT_RESULT_OK;
}

static void dispose_press(void *value)
{
    PressControl *state = value;
    const NtAllocator allocator = state->allocator;
    nt_text_destroy(state->label);
    nt_release(&allocator,state,sizeof(*state),NT_ALIGNMENT(PressControl));
}

static const NtComponentOps press_ops = {.measure=measure_press,.layout=nt_control_leaf,.update=NULL,.paint=paint_press,.event=event_press,.dispose=dispose_press};

static NtResult read_press_flag(const void *value, NtValue *out)
{
    const PressControl *state = value;
    *out = (NtValue){.kind = NT_VALUE_BOOL, .as.flag = state->value};
    return NT_RESULT_OK;
}

static void finish_press_flag(void *value, NtValue flag, void *prepared, bool commit)
{
    (void)prepared;
    PressControl *state = value;
    if (commit) state->value = flag.as.flag;
}

static const NtPropertyDescriptor item_property = {
    .id = NT_PROPERTY_SELECTED, .kind = NT_VALUE_BOOL, .invalidation = NT_INVALIDATE_PAINT, .read = read_press_flag, .prepare = NULL, .finish = finish_press_flag
};
static const NtPropertyDescriptor checkbox_property = {
    .id = NT_PROPERTY_CHECKED, .kind = NT_VALUE_BOOL, .invalidation = NT_INVALIDATE_PAINT, .read = read_press_flag, .prepare = NULL, .finish = finish_press_flag
};

static NtResult mount_press(NtTree *tree, NtNodeId parent, NtMountOptions mount, NtByteView label,
                            const NtControlStyle *style, PressKind kind, bool value, NtNodeId *out)
{
    NtResult result = nt_control_validate_mount(tree,parent,out);
    if (result != NT_RESULT_OK) return result;
    const NtControlStyle colors = style ? *style : nt_control_style_default();
    if (!nt_control_style_valid(colors)) return NT_RESULT_INVALID_ARGUMENT;
    tree->busy = true;
    PressControl *state = nt_allocate(&tree->allocator,sizeof(*state),NT_ALIGNMENT(PressControl));
    if (!state) {
        tree->busy = false;
        return NT_RESULT_ALLOCATION_FAILED;
    }
    *state = (PressControl){.allocator=tree->allocator,.style=colors,.kind=kind,.value=value};
    result = nt_text_create(nt_control_allocator(&state->allocator),label,&state->label);
    tree->busy = false;
    if (result == NT_RESULT_OK) result = nt_tree_mount(tree,parent,&press_ops,state,mount,&state->node);
    if (result != NT_RESULT_OK) {
        tree->busy = true;
        dispose_press(state);
        tree->busy = false;
        return result;
    }
    tree->nodes[state->node.slot].closed = true;
    if (kind != BUTTON)
        nt_property_stock_table(tree, state->node,
                                    kind == ITEM ? &item_property : &checkbox_property, 1);
    *out = state->node;
    return NT_RESULT_OK;
}

static NtResult press_state(const NtTree *tree, NtNodeId node, PressKind kind, PressControl **out)
{
    void *state;
    const NtResult result = nt_control_lookup(tree,node,&press_ops,&state);
    if (result != NT_RESULT_OK) return result;
    PressControl *control = state;
    if (control->kind != kind) return NT_RESULT_INVALID_ARGUMENT;
    *out = control;
    return NT_RESULT_OK;
}

static NtResult get_press(const NtTree *tree, NtNodeId node, PressKind kind, bool *out)
{
    if (!out) return NT_RESULT_INVALID_ARGUMENT;
    PressControl *state;
    const NtResult result = press_state(tree,node,kind,&state);
    if (result == NT_RESULT_OK)
        *out = kind == BUTTON ? nt_control_pressed(node,state->press) : state->value;
    return result;
}

static NtResult set_press(NtTree *tree, NtNodeId node, PressKind kind, bool value)
{
    if (!tree) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    PressControl *state;
    const NtResult result = press_state(tree,node,kind,&state);
    if (result == NT_RESULT_OK && state->value != value) {
        state->value = value;
        nt_tree_dirty_stock(tree,node.slot,NT_INVALIDATE_PAINT);
    }
    return result;
}

NtResult nt_button_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                         NtByteView label, const NtControlStyle *style, NtNodeId *out)
{
    return mount_press(tree,parent,mount,label,style,BUTTON,false,out);
}

NtResult nt_item_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                       NtByteView label, const NtControlStyle *style, bool selected, NtNodeId *out)
{
    return mount_press(tree,parent,mount,label,style,ITEM,selected,out);
}

NtResult nt_checkbox_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                           NtByteView label, const NtControlStyle *style, bool checked, NtNodeId *out)
{
    return mount_press(tree,parent,mount,label,style,CHECKBOX,checked,out);
}

bool nt_control_style_same(const NtControlStyle *a, const NtControlStyle *b)
{
    return nt_cell_style_same(a->normal,b->normal) && nt_cell_style_same(a->focused,b->focused) &&
        nt_cell_style_same(a->engaged,b->engaged) && a->width.ambiguous == b->width.ambiguous &&
        a->width.emoji == b->width.emoji && a->custom_marks == b->custom_marks && a->wrap == b->wrap &&
        !memcmp(&a->marks,&b->marks,sizeof(a->marks));
}

/* Replace label and style in place: the node, its focus, its value and a
 * press in progress are kept. */
static NtResult configure_press(NtTree *tree, NtNodeId node, PressKind kind, NtByteView label,
                                const NtControlStyle *style)
{
    if (!tree || (!label.data && label.count)) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    PressControl *state;
    NtResult result = press_state(tree,node,kind,&state);
    if (result != NT_RESULT_OK) return result;
    const NtControlStyle colors = style ? *style : nt_control_style_default();
    if (!nt_control_style_valid(colors)) return NT_RESULT_INVALID_ARGUMENT;
    if (nt_bytes_same(nt_text_bytes(state->label),label) && nt_control_style_same(&state->style,&colors)) return NT_RESULT_OK;
    NtText *text;
    tree->busy = true;
    result = nt_text_create(nt_control_allocator(&state->allocator),label,&text);
    if (result == NT_RESULT_OK) {
        nt_text_destroy(state->label);
        state->label = text;
        state->style = colors;
        nt_tree_dirty_stock(tree,node.slot,NT_INVALIDATE_LAYOUT);
    }
    tree->busy = false;
    return result;
}

NtResult nt_button_configure(NtTree *tree, NtNodeId node, NtByteView label, const NtControlStyle *style)
{
    return configure_press(tree,node,BUTTON,label,style);
}
NtResult nt_item_configure(NtTree *tree, NtNodeId node, NtByteView label, const NtControlStyle *style)
{
    return configure_press(tree,node,ITEM,label,style);
}
NtResult nt_checkbox_configure(NtTree *tree, NtNodeId node, NtByteView label, const NtControlStyle *style)
{
    return configure_press(tree,node,CHECKBOX,label,style);
}

NtResult nt_button_pressed(const NtTree *tree, NtNodeId node, bool *out) { return get_press(tree,node,BUTTON,out); }
NtResult nt_item_get(const NtTree *tree, NtNodeId node, bool *out) { return get_press(tree,node,ITEM,out); }
NtResult nt_item_set(NtTree *tree, NtNodeId node, bool selected) { return set_press(tree,node,ITEM,selected); }
NtResult nt_checkbox_get(const NtTree *tree, NtNodeId node, bool *out) { return get_press(tree,node,CHECKBOX,out); }
NtResult nt_checkbox_set(NtTree *tree, NtNodeId node, bool checked) { return set_press(tree,node,CHECKBOX,checked); }
