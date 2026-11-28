#include <nocturne/modal.h>

#include "allocator.h"
#include "controls_internal.h"

typedef struct ModalStack {
    NtAllocator allocator;
    NtNodeId layers[NT_MODAL_MAX_LAYERS];
    NtNodeId restore[NT_MODAL_MAX_LAYERS];
    size_t count;
} ModalStack;

typedef struct ModalLayer {
    NtAllocator allocator;
    NtModalLayerOptions options;
    NtNodeId stack, mount;
} ModalLayer;

NT_DECLARE_ALIGNMENT(ModalStack);
NT_DECLARE_ALIGNMENT(ModalLayer);

static const NtComponentOps stack_ops, layer_ops;

static bool is_layer(const NtTree *tree, NtNodeId node)
{
    return tree->nodes[node.slot].ops.measure == layer_ops.measure;
}

static NtCellSize fit(NtConstraints bounds)
{
    return (NtCellSize){bounds.columns.bounded ? bounds.columns.max : bounds.columns.min,
                        bounds.rows.bounded ? bounds.rows.max : bounds.rows.min};
}

static NtResult measure_all(NtMeasureContext *context, NtConstraints bounds, NtCellSize *out)
{
    NtNodeId child = {0};
    for (;;) {
        NtResult result = nt_measure_child_after(context,child,&child);
        if (result != NT_RESULT_OK) return result;
        if (!child.tree) break;
        NtCellSize ignored;
        result = nt_measure_child(context,child,(NtConstraints){0},&ignored);
        if (result != NT_RESULT_OK) return result;
    }
    *out = fit(bounds);
    return NT_RESULT_OK;
}

static NtResult measure_stack(const void *value, NtMeasureContext *context, NtConstraints bounds, NtCellSize *out)
{
    (void)value;
    return measure_all(context,bounds,out);
}

static int32_t layer_index(const ModalStack *stack, NtNodeId node)
{
    for (size_t i = 0; i < stack->count; ++i)
        if (nt_node_same(stack->layers[i],node)) return (int32_t)i;
    return -1;
}

static NtResult arrange_stack(const void *value, NtLayoutContext *context, NtCellSize size)
{
    const ModalStack *stack = value;
    NtNodeId child = {0};
    for (;;) {
        NtResult result = nt_layout_child_after(context,child,&child);
        if (result != NT_RESULT_OK) return result;
        if (!child.tree) break;
        const int32_t index = is_layer(child.tree,child) ? layer_index(stack,child) : -1;
        result = nt_layout_place(context,child,(NtCellRect){{0,0},size},index+1,NULL);
        if (result != NT_RESULT_OK) return result;
    }
    return NT_RESULT_OK;
}

static NtResult paint_nothing(const void *value, NtPaintContext *paint, NtCellSize assigned)
{
    (void)value; (void)paint; (void)assigned;
    return NT_RESULT_OK;
}

static void dispose_stack(void *value)
{
    ModalStack *stack = value;
    const NtAllocator allocator = stack->allocator;
    nt_release(&allocator,stack,sizeof(*stack),NT_ALIGNMENT(ModalStack));
}

static const NtComponentOps stack_ops = {.measure=measure_stack,.layout=arrange_stack,.update=NULL,.paint=paint_nothing,.event=NULL,.dispose=dispose_stack};

static NtResult measure_layer(const void *value, NtMeasureContext *context, NtConstraints bounds, NtCellSize *out)
{
    (void)value;
    return measure_all(context,bounds,out);
}

static NtResult arrange_layer(const void *value, NtLayoutContext *context, NtCellSize size)
{
    const ModalLayer *layer = value;
    const NtCellRect bounds = layer->options.bounds.size.columns && layer->options.bounds.size.rows ?
        layer->options.bounds : (NtCellRect){{0,0},size};
    NtNodeId child = {0};
    for (;;) {
        NtResult result = nt_layout_child_after(context,child,&child);
        if (result != NT_RESULT_OK) return result;
        if (!child.tree) break;
        result = nt_layout_place(context,child,bounds,0,NULL);
        if (result != NT_RESULT_OK) return result;
    }
    return NT_RESULT_OK;
}

static NtResult paint_layer(const void *value, NtPaintContext *paint, NtCellSize assigned)
{
    const ModalLayer *layer = value;
    if (!layer->options.backdrop) return NT_RESULT_OK;
    return nt_paint_shade(paint,(NtCellRect){{0,0},assigned},layer->options.backdrop,layer->options.backdrop_context);
}

static bool top_layer(const ModalLayer *layer)
{
    const NtTree *tree = layer->mount.tree;
    if (!nt_node_live(tree,layer->stack)) return false;
    const ModalStack *stack = tree->nodes[layer->stack.slot].state;
    return stack->count && nt_node_same(stack->layers[stack->count-1],layer->mount);
}

static NtResult event_layer(void *value, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    const ModalLayer *layer = value;
    switch (event->kind) {
    case NT_EVENT_POINTER_DOWN: case NT_EVENT_POINTER_MOVE: case NT_EVENT_POINTER_UP: case NT_EVENT_WHEEL:
        /* Reached only outside the content: the layer covers everything beneath. */
        if (nt_event_phase(context) == NT_EVENT_TARGET) reply->consume = true;
        return NT_RESULT_OK;
    case NT_EVENT_KEY:
        if (event->data.key.state == NT_KEY_RELEASE || !top_layer(layer)) return NT_RESULT_OK;
        if (event->data.key.key == NT_KEY_ESCAPE && event->data.key.state == NT_KEY_PRESS &&
            layer->options.dismissible && nt_event_phase(context) != NT_EVENT_PREVIEW) {
            reply->consume = true;
            return nt_event_emit(context,NT_INTENT_MODAL_DISMISS,(NtByteView){0});
        }
        return NT_RESULT_OK;
    default:
        return NT_RESULT_OK;
    }
}

static void dispose_layer(void *value)
{
    ModalLayer *layer = value;
    const NtAllocator allocator = layer->allocator;
    nt_release(&allocator,layer,sizeof(*layer),NT_ALIGNMENT(ModalLayer));
}

static const NtComponentOps layer_ops = {.measure=measure_layer,.layout=arrange_layer,.update=NULL,.paint=paint_layer,.event=event_layer,.dispose=dispose_layer};

NtResult nt_modal_stack_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount, NtNodeId *out)
{
    NtResult result = nt_control_validate_mount(tree,parent,out);
    if (result != NT_RESULT_OK) return result;
    tree->busy = true;
    ModalStack *stack = nt_allocate(&tree->allocator,sizeof(*stack),NT_ALIGNMENT(ModalStack));
    tree->busy = false;
    if (!stack) return NT_RESULT_ALLOCATION_FAILED;
    *stack = (ModalStack){.allocator=tree->allocator};
    result = nt_tree_mount(tree,parent,&stack_ops,stack,mount,out);
    if (result != NT_RESULT_OK) {
        tree->busy = true;
        dispose_stack(stack);
        tree->busy = false;
    }
    return result;
}

static NtResult get_stack(const NtTree *tree, NtNodeId node, ModalStack **out)
{
    void *state;
    const NtResult result = nt_control_lookup(tree,node,&stack_ops,&state);
    if (result == NT_RESULT_OK) *out = state;
    return result;
}

/* Drop layers removed by the caller from the record. */
static void prune(const NtTree *tree, ModalStack *stack)
{
    size_t kept = 0;
    for (size_t i = 0; i < stack->count; ++i) {
        if (!nt_node_live(tree,stack->layers[i])) continue;
        stack->layers[kept] = stack->layers[i];
        stack->restore[kept++] = stack->restore[i];
    }
    for (size_t i = kept; i < stack->count; ++i) stack->layers[i] = stack->restore[i] = (NtNodeId){0};
    stack->count = kept;
}

static bool valid_layer(const NtModalLayerOptions *layer)
{
    const NtCellSize size = layer->bounds.size;
    return (!size.columns) == (!size.rows);
}

NtResult nt_modal_push(NtTree *tree, NtNodeId node, const NtModalLayerOptions *options, NtNodeId *out)
{
    if (!tree || !options || !out || !valid_layer(options)) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    ModalStack *stack;
    NtResult result = get_stack(tree,node,&stack);
    if (result != NT_RESULT_OK) return result;
    prune(tree,stack);
    if (stack->count == NT_MODAL_MAX_LAYERS) return NT_RESULT_OUT_OF_RANGE;
    tree->busy = true;
    ModalLayer *layer = nt_allocate(&tree->allocator,sizeof(*layer),NT_ALIGNMENT(ModalLayer));
    tree->busy = false;
    if (!layer) return NT_RESULT_ALLOCATION_FAILED;
    *layer = (ModalLayer){.allocator=tree->allocator,.options=*options,.stack=node};
    result = nt_tree_mount(tree,node,&layer_ops,layer,(NtMountOptions){.enabled=true,.focusable=true,.hit_testable=true},out);
    if (result != NT_RESULT_OK) {
        tree->busy = true;
        dispose_layer(layer);
        tree->busy = false;
        return result;
    }
    layer->mount = *out;
    stack->layers[stack->count] = *out;
    stack->restore[stack->count++] = tree->focus;
    nt_tree_set_focus_scope(tree,*out,tree->focus);
    nt_tree_dirty(tree,NT_INVALIDATE_LAYOUT);
    return NT_RESULT_OK;
}

NtResult nt_modal_layer_set(NtTree *tree, NtNodeId layer, const NtModalLayerOptions *options)
{
    if (!tree || !options || !valid_layer(options)) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    void *state;
    const NtResult result = nt_control_lookup(tree,layer,&layer_ops,&state);
    if (result != NT_RESULT_OK) return result;
    ((ModalLayer *)state)->options = *options;
    nt_tree_dirty(tree,NT_INVALIDATE_LAYOUT);
    return NT_RESULT_OK;
}

static bool inside(const NtTree *tree, NtNodeId node, NtNodeId root)
{
    if (!nt_node_live(tree,node)) return false;
    for (uint32_t slot = node.slot; slot != NT_NO_SLOT; slot = tree->nodes[slot].parent)
        if (slot == root.slot) return true;
    return false;
}

NtResult nt_modal_dismiss(NtTree *tree, NtNodeId node, bool force, bool *removed)
{
    if (!tree || !removed) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    ModalStack *stack;
    NtResult result = get_stack(tree,node,&stack);
    if (result != NT_RESULT_OK) return result;
    prune(tree,stack);
    *removed = false;
    if (!stack->count) return NT_RESULT_OK;
    const NtNodeId top = stack->layers[stack->count-1];
    const ModalLayer *layer = tree->nodes[top.slot].state;
    if (!force && !layer->options.dismissible) return NT_RESULT_OK;
    const NtNodeId restore = stack->restore[stack->count-1];
    result = nt_tree_remove(tree,top);
    if (result != NT_RESULT_OK) return result;
    stack->layers[stack->count-1] = stack->restore[stack->count-1] = (NtNodeId){0};
    --stack->count;
    *removed = true;
    /* A restore target that is no longer eligible leaves focus to the host. */
    if (nt_node_live(tree,restore)) (void)nt_tree_set_focus(tree,restore);
    return NT_RESULT_OK;
}

NtResult nt_modal_clear(NtTree *tree, NtNodeId node)
{
    bool removed = true;
    NtResult result = NT_RESULT_OK;
    while (result == NT_RESULT_OK && removed) result = nt_modal_dismiss(tree,node,true,&removed);
    return result;
}

NtResult nt_modal_depth(const NtTree *tree, NtNodeId node, size_t *out)
{
    if (!tree || !out) return NT_RESULT_INVALID_ARGUMENT;
    ModalStack *stack;
    const NtResult result = get_stack(tree,node,&stack);
    if (result != NT_RESULT_OK) return result;
    size_t live = 0;
    for (size_t i = 0; i < stack->count; ++i) live += nt_node_live(tree,stack->layers[i]);
    *out = live;
    return NT_RESULT_OK;
}

NtResult nt_modal_top(const NtTree *tree, NtNodeId node, NtNodeId *out)
{
    if (!tree || !out) return NT_RESULT_INVALID_ARGUMENT;
    ModalStack *stack;
    const NtResult result = get_stack(tree,node,&stack);
    if (result != NT_RESULT_OK) return result;
    NtNodeId top = {0};
    for (size_t i = stack->count; i-- > 0;)
        if (nt_node_live(tree,stack->layers[i])) { top = stack->layers[i]; break; }
    *out = top;
    return NT_RESULT_OK;
}

NtResult nt_modal_settle(NtTree *tree, NtNodeId node)
{
    NtNodeId top;
    NtResult result = nt_modal_top(tree,node,&top);
    if (result != NT_RESULT_OK || nt_node_null(top) || inside(tree,tree->focus,top)) return result;
    return nt_tree_set_focus(tree,top);
}
