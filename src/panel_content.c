#include <nocturne/window.h>

#include "controls_internal.h"

typedef struct ContentState {
    NtAllocator allocator;
    NtPanelContentProvider provider;
} ContentState;
NT_DECLARE_ALIGNMENT(ContentState);

static NtResult measure_content(const void *value, NtMeasureContext *context,
                                NtConstraints bounds, NtCellSize *out)
{
    if (nt_measure_child_count(context)) return NT_RESULT_INVALID_ARGUMENT;
    const ContentState *state = value;
    *out = nt_control_fit(state->provider.preferred,bounds);
    return NT_RESULT_OK;
}

static NtResult update_content(void *value, NtUpdateInfo info, NtUpdateReply *reply)
{
    ContentState *state = value;
    return state->provider.update(state->provider.context,info,reply);
}

static NtResult paint_content(const void *value, NtPaintContext *paint, NtCellSize size)
{
    const ContentState *state = value;
    return state->provider.paint(state->provider.context,paint,size);
}

static NtResult event_content(void *value, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    ContentState *state = value;
    return state->provider.event(state->provider.context,context,event,reply);
}

static void dispose_content(void *value)
{
    ContentState *state = value;
    if (state->provider.dispose) state->provider.dispose(state->provider.context);
    const NtAllocator allocator = state->allocator;
    nt_release(&allocator,state,sizeof(*state),NT_ALIGNMENT(ContentState));
}

NtResult nt_panel_content_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                                 const NtPanelContentProvider *provider, NtNodeId *out)
{
    NtResult result = nt_control_validate_mount(tree,parent,out);
    if (result != NT_RESULT_OK) return result;
    if (!provider || !provider->paint) return NT_RESULT_INVALID_ARGUMENT;
    tree->busy = true;
    ContentState *state = nt_allocate(&tree->allocator,sizeof(*state),NT_ALIGNMENT(ContentState));
    tree->busy = false;
    if (!state) return NT_RESULT_ALLOCATION_FAILED;
    *state = (ContentState){tree->allocator,*provider};
    const NtComponentOps ops = {
        .measure=measure_content,.layout=nt_control_leaf,.update=provider->update ? update_content : NULL,.paint=paint_content,
        .event=provider->event ? event_content : NULL,.dispose=dispose_content
    };
    result = nt_tree_mount(tree,parent,&ops,state,mount,out);
    if (result != NT_RESULT_OK) {
        tree->busy = true;
        nt_release(&tree->allocator,state,sizeof(*state),NT_ALIGNMENT(ContentState));
        tree->busy = false;
    }
    return result;
}

/* The provider's shape (update and event present or not) fixes the node's
 * component ops, so a replacement must keep it. A replacement with the same
 * context keeps that context. */
NtResult nt_panel_content_set(NtTree *tree, NtNodeId node, const NtPanelContentProvider *provider)
{
    if (!tree || !provider || !provider->paint) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    NtResult result = nt_node_validate(tree,node);
    if (result != NT_RESULT_OK) return result;
    NtNode *n = &tree->nodes[node.slot];
    if (n->ops.measure != measure_content) return NT_RESULT_INVALID_ARGUMENT;
    ContentState *state = n->state;
    if (!state->provider.update != !provider->update || !state->provider.event != !provider->event)
        return NT_RESULT_INVALID_ARGUMENT;
    const NtPanelContentProvider old = state->provider;
    state->provider = *provider;
    if (old.dispose && old.context != provider->context) {
        tree->busy = true;
        old.dispose(old.context);
        tree->busy = false;
    }
    /* The new provider is updated at the next tick, whatever the old one had asked for: from the start if its context is new. */
    if (old.context != provider->context) n->updated = false;
    n->deadline = (NtDeadline){.scheduled = true, .at = tree->watermark};
    nt_tree_dirty(tree,NT_INVALIDATE_LAYOUT);
    return NT_RESULT_OK;
}
