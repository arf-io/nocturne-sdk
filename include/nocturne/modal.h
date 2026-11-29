#ifndef NOCTURNE_MODAL_H
#define NOCTURNE_MODAL_H

#include <nocturne/component.h>
#include <nocturne/shade.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { NT_MODAL_MAX_LAYERS = 8 };
/* Emitted by the top layer when Escape asks a dismissible layer to close.
 * The host answers with nt_modal_dismiss. */
enum { NT_INTENT_MODAL_DISMISS = 0x4e4d0001 };

typedef struct NtModalLayerOptions {
    NtCellRect bounds;             /* Stack-local content rectangle; zero size fills the stack. */
    bool dismissible;
    NtCellShade backdrop;          /* Drawn over everything beneath the layer, e.g. a dim; NULL leaves it. */
    void *backdrop_context;        /* Borrowed while the layer is mounted. */
} NtModalLayerOptions;

/* A modal stack. Children mounted directly on it are the base content and
 * fill it. Each pushed layer covers the whole stack above everything
 * beneath it: it paints its backdrop there, captures every pointer event
 * outside its content, and turns Escape into NT_INTENT_MODAL_DISMISS when
 * dismissible. Content is mounted as children of the returned layer and
 * placed at the layer's bounds. The top layer is a focus scope: Tab
 * traversal stays inside it, focus moves into it when the tree publishes,
 * and removing it, by dismissal or nt_tree_remove, restores the focus held
 * when it was pushed. */
NtResult nt_modal_stack_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount, NtNodeId *out);
/* Push a layer, remembering the focus held now. At most NT_MODAL_MAX_LAYERS. */
NtResult nt_modal_push(NtTree *tree, NtNodeId stack, const NtModalLayerOptions *layer, NtNodeId *out);
/* Replace a pushed layer's bounds, dismissibility and backdrop in place. */
NtResult nt_modal_layer_set(NtTree *tree, NtNodeId layer, const NtModalLayerOptions *options);
/* Remove the top layer if it is dismissible, or regardless when forced,
 * and restore the focus remembered at its push when that node is still
 * mounted. *removed reports whether a layer was removed. */
NtResult nt_modal_dismiss(NtTree *tree, NtNodeId stack, bool force, bool *removed);
NtResult nt_modal_clear(NtTree *tree, NtNodeId stack);
NtResult nt_modal_depth(const NtTree *tree, NtNodeId stack, size_t *out);
/* The top layer, or a zero id when the stack is empty. */
NtResult nt_modal_top(const NtTree *tree, NtNodeId stack, NtNodeId *out);
/* Move focus into the top layer now, when it is outside it. The tree does
 * this itself on every publish; this is for a host that cannot wait. */
NtResult nt_modal_settle(NtTree *tree, NtNodeId stack);

#ifdef __cplusplus
}
#endif
#endif
