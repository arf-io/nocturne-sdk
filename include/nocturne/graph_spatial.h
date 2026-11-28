#ifndef NOCTURNE_GRAPH_SPATIAL_H
#define NOCTURNE_GRAPH_SPATIAL_H

#include <nocturne/numeric.h>
#include <nocturne/component.h>
#include <nocturne/event_rules.h>
#include <nocturne/skin.h>
#include <nocturne/layer_raster.h>
#include <nocturne/layout.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Graphs placed in world space. Node IDs are nonzero and unique. World
 * axes are those of <nocturne/spatial.h>: +y up, +z toward a camera at
 * zero yaw. */
enum { NT_GRAPH_SPATIAL_MAX_NODES = 512, NT_GRAPH_SPATIAL_MAX_EDGES = 4096 };

typedef struct NtGraphSpatialNode {
    uint64_t id;
    bool pinned;
    NtVec3 position;             /* Where a pinned node stays. */
    double width, height;        /* World extent used for spacing. Zero selects the layout's stock extent. */
} NtGraphSpatialNode;

/* Directed. Self loops, cycles and parallel edges are valid. */
typedef struct NtGraphSpatialEdge {
    uint64_t source, target;
    double weight;               /* Spring strength factor, in [0.01,100]. Zero selects 1. */
} NtGraphSpatialEdge;

typedef struct NtGraphSpatialData {
    const NtGraphSpatialNode *nodes;
    size_t node_count;
    const NtGraphSpatialEdge *edges;
    size_t edge_count;
} NtGraphSpatialData;

/*   PACKED    nodes in one strongly connected group share a rank; ranks
 *             follow the condensed graph. Each weakly connected component
 *             is ordered by alternating barycentre sweeps, placed, and the
 *             components are packed side by side along x. Force mode
 *             starts from seeded positions and relaxes with repulsion,
 *             collision and weighted springs. Output is rounded to 1e-6.
 *   GRID      ranks by repeated removal of sources (nodes left in a cycle
 *             take rank 1), columns in input order on a fixed pitch. Force
 *             mode starts from seeded positions and relaxes with inverse
 *             square repulsion and springs.
 *   CALLBACK  the place callback writes every position. */
typedef enum NtGraphSpatialKind {
    NT_GRAPH_SPATIAL_PACKED, NT_GRAPH_SPATIAL_GRID, NT_GRAPH_SPATIAL_CALLBACK
} NtGraphSpatialKind;
typedef enum NtGraphSpatialMode {
    NT_GRAPH_SPATIAL_LAYERED, NT_GRAPH_SPATIAL_FORCE, NT_GRAPH_SPATIAL_RADIAL
} NtGraphSpatialMode;
/* DOWN stacks ranks downward along y. ACROSS turns the finished packed
 * layout a quarter turn so ranks run along +x (pinned nodes stay). */
typedef enum NtGraphSpatialAxis { NT_GRAPH_SPATIAL_DOWN, NT_GRAPH_SPATIAL_ACROSS } NtGraphSpatialAxis;

/* Numeric kernels come from an NtMath (<nocturne/numeric.h>). The stock
 * ones are the bundled fdlibm nt_sin and nt_cos (degrees converting as
 * x * (pi / 180)), the correctly rounded square root, and a scaled,
 * compensated length, so a layout gives the same bits on every platform.
 * Packed radial angles are radians and grid radial angles degrees: a
 * record's members see them converted to its unit. */

/* Packed controls. With exact false every zero field selects its stock
 * value (shown in brackets); with exact true every field is used as given.
 * Ranges are checked either way. */
typedef struct NtGraphSpatialPacked {
    uint32_t seed;               /* Any value; zero is a seed. */
    uint32_t iterations;         /* Force steps, 0..800 [180]. */
    uint32_t sweeps;             /* Barycentre passes, 0..24 [8]. */
    double node_gap;             /* Between neighbours in a rank, 0.5..80 [14]. */
    double layer_gap;            /* Between ranks, 1..80 [17]. */
    double depth_gap;            /* z step per rank in three dimensions, 0..80 [4]. */
    double repulsion;            /* 0..500 [65]. */
    double spring;               /* 0..1 [0.04]. */
    double link_length;          /* Spring rest length, 1..100 [13]. */
    double damping;              /* Velocity kept per step, 0..0.99 [0.76]. */
    double time_step;            /* 0.01..1 [0.3]. */
    double collision;            /* Overlap push, 0..1 [1]. */
    bool exact;
} NtGraphSpatialPacked;

/* Grid controls. Zero fields select stock values unless exact is set. */
typedef struct NtGraphSpatialGrid {
    double spacing;              /* 5..120 [30]. */
    double pitch_x, pitch_y;     /* Least column and rank pitch [1.5 and 0.65 spacing]. The
                                  * widest node width and tallest node height raise them. */
    double stagger;              /* z of odd ranks in three dimensions [0.2 spacing]. */
    NtVec3 origin;               /* Centre of the grid and of the radial rings. */
    uint32_t iterations;         /* Force steps, 1..512 [80]. */
    uint32_t seed;               /* Force start positions; zero is a seed. */
    bool exact;
} NtGraphSpatialGrid;

typedef struct NtGraphSpatialPlacement {
    uint64_t id;
    NtVec3 position;
    uint32_t rank, component, group; /* group: strongly connected group (packed), else the rank. */
} NtGraphSpatialPlacement;

/* The callback receives the graph and writes one placement per node, in
 * input order. Its result is returned unchanged. */
typedef NtResult (*NtGraphSpatialPlace)(void *user, const NtGraphSpatialData *data,
                                        NtGraphSpatialPlacement *out);

typedef struct NtGraphSpatialLayoutOptions {
    NtGraphSpatialKind kind;
    NtGraphSpatialMode mode;
    NtGraphSpatialAxis axis;
    bool flat;                   /* Two dimensions: z stays zero. */
    NtGraphSpatialPacked packed;
    NtGraphSpatialGrid grid;
    NtMath math;
    NtGraphSpatialPlace place;
    void *place_user;
} NtGraphSpatialLayoutOptions;

typedef struct NtGraphSpatialSummary {
    uint32_t ranks, components, groups;
    uint32_t cycle_nodes;        /* Nodes in a cycle (packed) or left unranked (grid). */
} NtGraphSpatialSummary;

/* Deterministic: the same data and options give the same bits. out holds
 * node_count records in input order. Packed ordering ties and seeds use
 * each ID's decimal string, compared bytewise. summary is optional.
 * Errors leave out untouched. */
NtResult nt_graph_spatial_layout(const NtAllocator *allocator, const NtGraphSpatialData *data,
                                 const NtGraphSpatialLayoutOptions *options, NtGraphSpatialPlacement *out,
                                 NtGraphSpatialSummary *summary);

/* ---- A mounted view of a graph in world space ----
 *
 * Edges are lines with an optional dot, drawn as layered fragments through
 * <nocturne/layer_raster.h>: each edge is one owner, its fragments merge,
 * and every cell resolves to its nearest owner over the others. Each node
 * carries a card: a bordered panel of text rows centred on the node's
 * projection, drawn far to near over the raster with the encoded-sRGB mix
 * of <nocturne/paint_mix.h> (a fill tints braille and half-block ink; a
 * glyph replaces a cell over the color it showed). Overlay cards (an
 * inspector, a legend) are drawn last. */

enum { NT_GRAPH_SCENE_MAX_ROWS = 48 };

/* One text row, laid out by <nocturne/text_layout.h> with cluster wrap:
 * wide clusters take two columns and combining marks stay with their base.
 * indent shifts the row right and narrows it; width, when nonzero, narrows
 * it further. gap adds blank lines after it. A nonzero link makes the
 * row's cells hit as that node. An empty row takes one line. */
typedef struct NtGraphSceneRow {
    NtByteView text;
    NtRgba color;                /* Alpha scales the ink's coverage. */
    uint32_t indent, width, gap;
    uint64_t link;
} NtGraphSceneRow;

/* A zero card is a borderless, unfilled card with no text. Widths count
 * the border; padding is inside it. fill_opacity and ink_opacity scale
 * coverage in (0,1]; zero selects 1. A placed card uses origin (view
 * cells) instead of centring on its node. Text never leaves the card.
 * The rows after the first fixed_rows move up by scroll lines and are
 * clipped to start on the line after the fixed rows' text, so a heading
 * stays while the content scrolls under it. */
typedef struct NtGraphSceneCard {
    NtGraphSceneRow rows[NT_GRAPH_SCENE_MAX_ROWS];
    uint32_t row_count;
    NtBoxInsets padding;
    uint32_t min_columns, max_columns; /* Zero max leaves the width open. */
    uint32_t min_rows, max_rows; /* Height bounds, the border counted; zero max is open. */
    bool bordered;
    NtBorderGlyphs border;       /* Empty strokes select the rounded ones. */
    NtRgba border_color;
    NtRgba fill;                 /* Zero alpha draws no fill. */
    double fill_opacity, ink_opacity;
    bool hidden, placed;
    NtCellPoint origin;
    NtWidthPolicy width;         /* Zero members select one column. */
    uint32_t fixed_rows, scroll;
} NtGraphSceneCard;

/* Columns and rows a card occupies. */
NtResult nt_graph_scene_card_size(const NtGraphSceneCard *card, NtCellSize *out);

typedef struct NtGraphSceneNode {
    NtGraphSpatialNode node;     /* ID, pin and layout extents. Unless the view lays out, position is the target. */
    NtVec3 from;                 /* Where a transition starts. */
    NtGraphSceneCard card;
} NtGraphSceneNode;

/* opacity scales coverage in (0,1], zero selecting 1; selected_opacity is
 * used when either end is selected and zero selects opacity. A nonzero
 * tip draws a dot that fraction of the way from source to target. */
typedef struct NtGraphSceneEdge {
    NtGraphSpatialEdge edge;
    NtRgba color;
    double opacity, selected_opacity, tip;
} NtGraphSceneEdge;

/* What a card callback knows about the frame. sample is the node's
 * projection in sample coordinates of the view's raster (two columns
 * and four rows per cell). */
typedef struct NtGraphSceneCardState {
    uint64_t node;
    size_t index;                /* In the options' node array. */
    NtVec3 position;             /* Eased position this frame. */
    double depth;
    NtPoint sample;
    NtCellSize size;             /* The card's size before the callback. */
    bool selected, hovered;
    NtTimeUs now;
} NtGraphSceneCardState;

/* Card stacking. DEPTH draws far to near, ties by ascending node ID;
 * INPUT draws in the node array's order. */
typedef enum NtGraphSceneOrder { NT_GRAPH_SCENE_DEPTH, NT_GRAPH_SCENE_INPUT } NtGraphSceneOrder;

/* Selecting a node can rearrange the graph around it in the view plane:
 * its parents on rows above it, its children below, then its parents'
 * other children, then the rest, each row centred, at the view depth of
 * anchor (clamped to [min_depth, max_depth]; zero max is open). A slot is
 * the widest and tallest card, at least min_card, plus gap; columns_width
 * cells hold the slots of a row (zero: the card clip's width). The
 * selected row sits rows * (top - 0.5) cells from the view centre, rows
 * being the card clip's height unless given. Pinned nodes stay. Clearing
 * the selection returns every node to its layout position. Either way
 * nodes travel from where they are over duration_us (zero: 900 ms). */
typedef struct NtGraphSceneFocus {
    bool enabled;
    NtTimeUs duration_us;
    NtEasing easing;
    NtVec3 anchor;
    double min_depth, max_depth;
    NtCellSize min_card, gap;
    uint32_t columns_width;
    double rows, top;
} NtGraphSceneFocus;

/* Every member is optional. Arrays are borrowed until the node is
 * removed or set again.
 *   fixed          node positions are final; otherwise layout places them.
 *   transition_*   nodes travel from `from` to their targets over
 *                  transition_us from transition_start (tree time),
 *                  shaped by easing.
 *   view           the raster view; a zero view frames the graph from +z
 *                  with a 0.7 radian vertical field.
 *   raster         the layer raster's rules; cells are the view's size.
 *   edge_tag       edges' fragment tag. Edge i is owner edge_tag.owner
 *                  + i + 1. tip_size is the dot's world radius.
 *   underlay       draws into the raster before the edges (a sky).
 *   card_clip      cells cards may touch; zero size is the whole view.
 *   card           restyles, moves or hides any card every frame.
 *   overlays       cards drawn over everything, at their origins.
 *   selected       the selected node; a change starts the focus motion. */
typedef struct NtGraphSceneOptions {
    const NtGraphSceneNode *nodes;
    size_t node_count;
    const NtGraphSceneEdge *edges;
    size_t edge_count;
    bool fixed;
    NtGraphSpatialLayoutOptions layout;
    NtTimeUs transition_start, transition_us;
    NtEasing easing;
    NtLayerCamera view;
    NtLayerRasterOptions raster;
    NtRgba background;
    NtLayerTag edge_tag;
    double tip_size;
    NtResult (*underlay)(void *user, NtLayerRaster *raster, const NtLayerCamera *view, NtTimeUs now);
    NtCellRect card_clip;
    NtGraphSceneOrder order;
    uint64_t selected, hovered;
    NtGraphSceneFocus focus;
    NtResult (*card)(void *user, const NtGraphSceneCardState *state, NtGraphSceneCard *card);
    const NtGraphSceneCard *overlays;
    size_t overlay_count;
    void *user;
    NtCellSize preferred;        /* Zero selects 60 by 20 on an unbounded axis. */
} NtGraphSceneOptions;

typedef enum NtGraphSceneHitKind {
    NT_GRAPH_SCENE_NONE, NT_GRAPH_SCENE_NODE, NT_GRAPH_SCENE_EDGE, NT_GRAPH_SCENE_OVERLAY
} NtGraphSceneHitKind;
typedef struct NtGraphSceneHit {
    NtGraphSceneHitKind kind;
    uint64_t id;                 /* Node ID, the edge's index plus one, or the overlay's index plus one. */
} NtGraphSceneHit;

enum { NT_INTENT_GRAPH_SCENE_SELECTION = 0x4e470002 };

NtResult nt_graph_scene_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                              const NtGraphSceneOptions *options, NtNodeId *out);
/* Replace the options. A changed selection starts the focus motion at the
 * tree's current time; an unchanged one keeps any motion under way. */
NtResult nt_graph_scene_set(NtTree *tree, NtNodeId node, const NtGraphSceneOptions *options);
/* Positions the view drew last, in node order. count is optional. */
NtResult nt_graph_scene_positions(const NtTree *tree, NtNodeId node, const NtVec3 **positions, size_t *count);
/* Select (zero clears) and hover a node, as set with only those changed. */
NtResult nt_graph_scene_select(NtTree *tree, NtNodeId node, uint64_t selected, uint64_t hovered);
NtResult nt_graph_scene_selection(const NtTree *tree, NtNodeId node, uint64_t *selected);
/* The topmost card or overlay under a component-local cell of the last
 * painted frame (a linked overlay row hits as its node), else the edge
 * owning the cell. A primary pointer press on a node or linked row selects
 * it and emits NT_INTENT_GRAPH_SCENE_SELECTION with the node ID in field 1. */
NtResult nt_graph_scene_hit(const NtTree *tree, NtNodeId node, NtCellPoint cell, NtGraphSceneHit *out);
/* The node a NT_INTENT_GRAPH_SCENE_SELECTION intent selected. */
NtResult nt_graph_scene_event_decode(NtEventIntentView intent, uint64_t *node);

#ifdef __cplusplus
}
#endif
#endif
