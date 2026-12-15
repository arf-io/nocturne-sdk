#ifndef NOCTURNE_INTERNAL_COMPONENT_H
#define NOCTURNE_INTERNAL_COMPONENT_H

#include <nocturne/component.h>
#include <nocturne/surface.h>
#include <nocturne/text_paint.h>

#include "allocator.h"
#include "render_list.h"

#define NT_NO_SLOT UINT32_MAX

/* A size a leaf answered, and the limits it answered for. */
typedef struct NtMeasured { NtConstraints limits; NtCellSize size; } NtMeasured;

typedef struct NtNode {
    NtComponentOps ops;
    NtMountOptions options;
    void *state;
    uint32_t generation, parent, first, last, previous, next;
    size_t children;
    NtDeadline deadline;
    NtTimeUs updated_at;
    bool live, updated;
    const struct NtPropertyDescriptor *properties;
    struct NtPropertyProviderTable *property_provider;
    size_t property_count;
    bool owns_properties;
    NtPaintHook hook;
    NtDeadline hook_deadline;
    bool hooked;
    bool focus_scope;           /* Focus and traversal stay inside while this is the top scope. */
    NtNodeId focus_restore;     /* Focus to restore when the scope is removed. */
    bool dirty;                 /* A paint invalidation named this node since the last successful publish. */
    bool closed;                /* What it paints comes from what its own calls were given and from the focus, and
                                 * from nothing else. Stock components that were read for it, with no callback of the
                                 * application's, say so; see nt_tree_dirty_stock. What it measures comes only from
                                 * there too, so a closed leaf's last answers are kept until it asks for a layout. */
    uint8_t measures;           /* How many answers are kept, the newest first. */
    NtMeasured measured[2];
} NtNode;

typedef struct NtPlacement {
    NtNodeId id, parent;
    NtSurfaceView surface;
    NtCellSize preferred;
    void *paint_data;
    void (*dispose_paint_data)(void *);
    size_t measured_by, measurement;
    uint32_t paint_first, paint_next, traversal_next;
    int32_t z;
    bool placed, enabled;
    uint8_t marks;              /* NT_PAINT_*: what the node's paint into this snapshot did. */
} NtPlacement;

struct NtPaintContext {
    const NtSurfaceView *surface;
    NtOwnerToken owner;
    NtPlacement *placement;
    NtCellSize assigned;
    NtTimeUs now;
    NtMotionPolicy motion;
    bool *read_time;   /* Set when this paint reads the time, so a later time must paint again. */
};

typedef struct NtPaintOrder {
    uint32_t slot, parent;
    int32_t z;
    size_t insertion;
} NtPaintOrder;

typedef struct NtSnapshot {
    NtFrame *frame;
    NtPlacement *placements;
    NtPaintOrder *order;
    size_t slots, count;
    NtRenderList list;
} NtSnapshot;

typedef struct NtIntent NtIntent;
typedef struct NtGesture NtGesture;
typedef struct NtSchedule NtSchedule;
typedef struct NtLocalPosition { int64_t x, y; } NtLocalPosition;
typedef struct NtTreeAttachment {
    NtTree *tree;
    struct NtTreeAttachment *next;
} NtTreeAttachment;

struct NtTree {
    NtAllocator allocator;
    NtNode *nodes;
    size_t slots, capacity;
    uint32_t root, vacancy;
    NtRenderCounters render;
    NtSnapshot committed;
    NtSnapshot spare;              /* The snapshot before the committed one, kept for the next publish to reuse. */
    NtTimeUs watermark;
    NtMotionPolicy motion;
    NtMotionPolicy published_motion;   /* The motion policy the committed snapshot was painted under. */
    NtTimeUs published_at;             /* The time the committed snapshot was painted at. */
    bool painting_read_time;           /* The paint under way read the time (nt_paint_time, a shade, a hook). */
    bool published_read_time;          /* The committed snapshot's paint read the time. */
    NtFramePostProcess post_process;
    void *post_user;
    NtInvalidation dirty;
    size_t dirty_nodes;            /* Nodes a paint invalidation has named since the last successful publish. */
    bool dirty_whole;              /* An invalidation since then named no node, or asked for layout. */
    bool dirty_stock;              /* A stock component named itself since then. */
    NtTreeDamage damage;           /* What the last successful publish changed. */
    struct FrameCell *saved;       /* Cells set aside while invalidated nodes are painted alone; kept to reuse. */
    size_t saved_capacity;
    bool busy;
    uint64_t parts;                /* Nodes mounted and paint hooks set so far. A scene counts the ones its own
                                    * operations made, and so sees a part an application added to its tree. */
    NtNodeId focus;
    NtNodeId hover, pressed;       /* Latest positioned pointer hit; target of a held press. */
    NtGesture *gestures;
    NtIntent *intent_first, *intent_last;
    NtTreeAttachment *attachments;
    NtSchedule *schedule;
};

static inline bool nt_node_same(NtNodeId a, NtNodeId b)
{
    return a.tree == b.tree && a.slot == b.slot && a.generation == b.generation;
}

static inline bool nt_node_null(NtNodeId id)
{
    return !id.tree && !id.slot && !id.generation;
}

static inline NtNodeId nt_node_ref(const NtTree *tree, uint32_t slot)
{
    return slot == NT_NO_SLOT ? (NtNodeId){0} :
           (NtNodeId){.tree = tree, .slot = slot, .generation = tree->nodes[slot].generation};
}

static inline bool nt_node_live(const NtTree *tree, NtNodeId id)
{
    return id.tree == tree && id.slot < tree->slots && id.generation &&
           tree->nodes[id.slot].live && id.generation == tree->nodes[id.slot].generation;
}

static inline NtResult nt_node_validate(const NtTree *tree, NtNodeId id)
{
    if (id.tree != tree || !id.generation) return NT_RESULT_INVALID_ARGUMENT;
    return nt_node_live(tree, id) ? NT_RESULT_OK : NT_RESULT_STALE_REFERENCE;
}

/* An invalidation that names no node: any node may have to be painted again. */
static inline void nt_tree_dirty(NtTree *tree, NtInvalidation flags)
{
    if (flags > tree->dirty) tree->dirty = flags;
    if (flags != NT_INVALIDATE_NONE) tree->dirty_whole = true;
}

/* An invalidation that names its node. While every invalidation since the last publish is a paint invalidation of
 * a named node, the next publish paints those nodes alone where that gives the same frame (nt_tree_publish). */
static inline void nt_tree_dirty_node(NtTree *tree, uint32_t slot, NtInvalidation flags)
{
    if (flags != NT_INVALIDATE_PAINT) {
        if (flags == NT_INVALIDATE_LAYOUT) tree->nodes[slot].measures = 0;
        nt_tree_dirty(tree, flags);
        return;
    }
    if (flags > tree->dirty) tree->dirty = flags;
    if (!tree->nodes[slot].dirty) {
        tree->nodes[slot].dirty = true;
        ++tree->dirty_nodes;
    }
}

/* A component's own invalidation, from a setter, a property or an event reply. A closed one names its node. Before it did, every node
 * was painted, and a component or a callback of the application's could draw from the value the program had just set
 * without a word to the tree. So those are still painted with it: every node that is not closed, and every hooked one. */
static inline void nt_tree_dirty_stock(NtTree *tree, uint32_t slot, NtInvalidation flags)
{
    if (flags == NT_INVALIDATE_PAINT && !tree->nodes[slot].closed) {
        nt_tree_dirty(tree, flags);
        return;
    }
    nt_tree_dirty_node(tree, slot, flags);
    if (flags == NT_INVALIDATE_PAINT) tree->dirty_stock = true;
}

/* Make a node a focus scope that restores the given focus on removal.
 * The topmost eligible scope in paint order confines Tab traversal, and
 * focus outside it moves to its first focusable descendant (or itself)
 * whenever input is pruned. */
void nt_tree_set_focus_scope(NtTree *tree, NtNodeId node, NtNodeId restore);
/* Prune input after a change; when focus was lost, give it to restore if
 * that is focusable and inside the active scope, before the scope settles.
 * Focus changes are notified and the prior holder's captures cancelled. */
void nt_tree_prune_input_restoring(NtTree *tree, NtNodeId restore);

/* Preorder successor within the given subtree. */
uint32_t nt_tree_preorder(const NtTree *tree, uint32_t root, uint32_t slot, bool descend);
/* The list of every placed node of the candidate, in paint order; or, given slots (in paint order), of those. */
NtResult nt_render_record_cpu(const NtTree *tree, NtSnapshot *candidate, NtCellSize size,
                              const uint32_t *slots, size_t count);
/* Check the whole list, then paint its nodes. A list of every node paints into the candidate, which is a new
 * snapshot. A list of some nodes (NT_LIST_SOME) paints them again in the snapshot the tree shows, which the
 * candidate then is: each is painted alone over what lies beneath it, and all of them are put back as they were
 * when one fails. *replan is set, with everything put back, when a node did what cannot be followed and the tree
 * has to be painted instead. */
NtResult nt_render_execute_cpu(NtTree *tree, NtSnapshot *candidate,
                               const unsigned char *bytes, size_t length, bool *replan);
/* Call one node's paint, with its hook, into the placement given. */
NtResult nt_render_paint_node(NtTree *tree, NtPlacement *place);
/* The part of a placement's clip that a frame of this size holds. */
NtCellRect nt_render_clip(const NtPlacement *place, NtCellSize size);
/* What the last successful publish changed (render_list.h). */
const NtTreeDamage *nt_tree_damage_record(const NtTree *tree);
/* Whether a publish at size can paint the invalidated nodes alone: NT_DAMAGE_NONE and their slots in paint order,
 * or the reason every node has to be painted. */
NtDamageReason nt_render_plan(const NtTree *tree, NtCellSize size, uint32_t slots[NT_DAMAGE_RECTS], size_t *count);
void nt_render_discard(NtTree *tree);
void nt_snapshot_destroy(const NtTree *tree, NtSnapshot *snapshot);
/* Whether the committed frame is what publishing at size now would paint: nothing invalidated since, the same size
 * and motion, no post-process (which may change a frame without an invalidation), and the same time unless the
 * paint that made it read no time. */
bool nt_tree_current(const NtTree *tree, NtCellSize size);
NtResult nt_component_paint_text(NtPaintContext *paint, NtCellPoint position,
                                  const NtTextLayout *layout, const NtTextPaintOptions *options);
/* A stock leaf can attach one owned value to the frame it is painting. */
void nt_component_attach_paint_data(NtPaintContext *paint, void *data, void (*dispose)(void *));

/* Input-state seam. Both entry points run while the mutation guard is held.
 * A retiring node keeps its descriptor until pruning and notifications finish. */
const NtPlacement *nt_tree_placement(const NtTree *tree, NtNodeId node);
void nt_tree_prune_input(NtTree *tree);
void nt_tree_release_intents(NtTree *tree);
void nt_tree_drop_intent(NtTree *tree);
void nt_tree_prune_schedule(NtTree *tree);
void nt_tree_release_schedule(NtTree *tree);
void nt_tree_release_gestures(NtTree *tree);
bool nt_component_local_position(const NtEventContext *context, NtLocalPosition *out);
void nt_component_discard_pending_intents(NtEventContext *context);

#endif
