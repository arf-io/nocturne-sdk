#ifndef NOCTURNE_INTERNAL_RENDER_LIST_H
#define NOCTURNE_INTERNAL_RENDER_LIST_H

#include <nocturne/base.h>

enum { NT_RENDER_LIST_VERSION = 1, NT_LIST_HEADER = 40, NT_LIST_PAINT_NODE = 0x8001,
       NT_LIST_NODE_BYTES = 16 };

/* Header flags. A list without NT_LIST_SOME names every placed node, in paint order. With it, the list names
 * some of them, still in paint order: the nodes a publish paints again in the frame the tree already shows. */
enum { NT_LIST_SOME = 1 };

/* Only the candidate snapshot owns this storage. The CPU node command refers
 * to a live placement in that snapshot and expires when publication ends. */
typedef struct NtRenderList {
    unsigned char *bytes;
    size_t capacity;
    size_t length;
} NtRenderList;

/* Why a publish painted every placed node. NT_DAMAGE_NONE: it did not, and painted the invalidated nodes alone. */
typedef enum NtDamageReason {
    NT_DAMAGE_NONE,
    NT_DAMAGE_FIRST,            /* No frame was shown yet. */
    NT_DAMAGE_RESIZE,           /* The frame size changed. */
    NT_DAMAGE_LAYOUT,           /* A layout invalidation: mount, removal, move, options, or a component's request. */
    NT_DAMAGE_UNNAMED,          /* A paint invalidation that named no node. */
    NT_DAMAGE_EXPLICIT,         /* Nothing was invalidated: the caller asked for the tree to be painted. */
    NT_DAMAGE_POST_PROCESS,     /* A frame post-process is installed; it may rewrite any cell. */
    NT_DAMAGE_MOTION,           /* The motion policy changed. */
    NT_DAMAGE_HOOK,             /* An invalidated node has a paint hook. */
    NT_DAMAGE_OVERLAP,          /* A node painted later lies over an invalidated node, or reads the frame. */
    NT_DAMAGE_BENEATH,          /* What lies beneath an invalidated node is not in the frame any more. */
    NT_DAMAGE_MANY,             /* More nodes were invalidated than a damage record holds. */
    NT_DAMAGE_REPLAN,           /* A node painted alone did what cannot be followed; the tree was painted instead. */
    NT_DAMAGE_REASONS
} NtDamageReason;

/* What a publish changed. With a reason, any cell may differ from the generation before. Without one, the cells
 * outside the rectangles (disjoint, in frame coordinates) are the generation before's, cell for cell. */
enum { NT_DAMAGE_RECTS = 8 };
typedef struct NtTreeDamage {
    uint64_t generation;
    NtDamageReason reason;
    NtCellRect rects[NT_DAMAGE_RECTS];
    size_t count;
} NtTreeDamage;

typedef struct NtRenderCounters {
    uint64_t publishes, nodes_painted, full_frame_copies, cells_copied;
    uint64_t partial;                       /* Publishes that painted invalidated nodes alone. */
    uint64_t full[NT_DAMAGE_REASONS];       /* Publishes that painted every node, by reason. */
    uint64_t leaves_measured;               /* Measure callbacks of nodes without children. */
    uint64_t cells_saved;                   /* Cells set aside for those nodes, so a failed paint can be undone. */
} NtRenderCounters;

/* What a node's paint did to the frame, kept with its placement. It decides whether the node can later be painted
 * again alone, with what lies beneath it still in the frame. */
enum {
    NT_PAINT_READ_TIME = 1,     /* Read the time: a later time paints it again. */
    NT_PAINT_READ_FRAME = 2,    /* Read cells of the frame, copied it, or changed cells beyond its clip: what it paints,
                                 * or what it does to them, may follow any node painted before it. */
    NT_PAINT_ENTANGLED = 4      /* Did what cannot be undone or repeated without what lay beneath: replaced, removed
                                 * or recoloured a glyph that was not its own; wrote a background that mixes with
                                 * the one beneath, or resets it; read the frame; wrote through a copy of the
                                 * frame; wrote for another owner, or outside its own clip. */
};

/* Set on a frame for the length of one node's paint. */
typedef struct NtPaintWatch {
    uint64_t owner;             /* The painting node's owner token. */
    NtCellRect clip;            /* Its clip, cut to the frame. */
    bool alone;                 /* Painted alone in the shown frame: only the cells of the clip can be put back. */
    unsigned marks;
} NtPaintWatch;

#endif
