/* A publish paints only the nodes whose cells changed, and says what it changed.
 *
 * When every invalidation since the last publish was a paint invalidation that named its node, and nothing lies over
 * those nodes, a publish paints them alone in the frame the tree shows: one changed cell is one node painted, with no
 * frame allocated, copied or emptied. Every other publish paints every node into a new snapshot and counts why. After
 * each step here the frame is compared, field by field of every cell, with the frame of a new tree in the same state
 * painted from nothing; a paint that fails leaves the shown frame as it was; and malformed lists are refused before
 * any paint. */
#include "../src/component_internal.h"
#include "../src/frame_internal.h"
#include <nocturne/paint.h>
#include <nocturne/panel_mesh.h>
#include <nocturne/panel_transform.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "line %d: %s\n", __LINE__, #condition); exit(EXIT_FAILURE); \
} } while (0)
#define OK(expr) CHECK((expr) == NT_RESULT_OK)
#define RECT(x,y,w,h) ((NtCellRect){{(x),(y)},{(w),(h)}})
#define POINT(x,y) ((NtCellPoint){(x),(y)})

enum { LEAVES = 12 };
static const NtCellSize screen = {24, 8};

typedef struct Heap { size_t calls, live, fail_in; } Heap;

static void *allocate(void *context, size_t bytes, size_t alignment)
{
    Heap *heap = context;
    if (heap->fail_in && !--heap->fail_in) return NULL;
    void *memory = malloc(bytes);
    CHECK(memory && (uintptr_t)memory % alignment == 0);
    ++heap->calls;
    ++heap->live;
    return memory;
}

static void release(void *context, void *address, size_t bytes, size_t alignment)
{
    Heap *heap = context;
    (void)bytes;
    (void)alignment;
    CHECK(address && heap->live);
    --heap->live;
    free(address);
}

static unsigned attached, disposed;

static void dispose_note(void *note)
{
    ++disposed;
    free(note);
}

/* How a leaf shows, one cell to the right, what the tree showed of it before this paint. The last two draw it into a
 * frame of the leaf's own first, which no tree watches. */
typedef enum Trail { NO_TRAIL, TRAIL_PROJECTED, TRAIL_COMPOSED, TRAIL_MESHED, TRAIL_SPLATTED, TRAILS } Trail;

/* What a leaf does to cells outside its clip: sets one and clears two straight in the frame, writes through a view of
 * the whole frame, composes into that view, or recolours everything. */
typedef enum Reach { STAYS, REACHES_CELLS, REACHES_VIEW, REACHES_LAYER, RECOLOURS, REACHES } Reach;

/* A leaf writes one glyph at its origin, over a fill when it has one. The switches make its paint do each thing a
 * publish has to notice. */
typedef struct Leaf {
    NtNodeId id;
    char glyph[16];
    uint8_t columns;            /* Of the glyph; 0 is 1. */
    NtRgba fill;                /* No fill when its alpha is 0. */
    uint32_t fill_columns;      /* 0: the leaf's whole width. */
    NtCellSize want;
    bool reads_time, reads_frame, other_owner, erases, sets_cell, notes, masked, faint;
    Trail trail;
    bool resizes;               /* Resizes the frame it paints into. */
    bool insists;               /* Fails when the frame the tree shows has no glyph of its own. */
    Reach reach;
    NtResult fail;
    unsigned paints;
} Leaf;

typedef struct Box {
    NtNodeId id;
    Leaf *leaves;
    NtCellRect at[LEAVES];
    size_t count;
    unsigned paints;
} Box;

static NtResult leaf_measure(const void *state, NtMeasureContext *context, NtConstraints limits, NtCellSize *out)
{
    const Leaf *leaf = state;
    (void)context;
    (void)limits;
    *out = leaf->want;
    return NT_RESULT_OK;
}

static NtResult leaf_layout(const void *state, NtLayoutContext *context, NtCellSize assigned)
{
    (void)state;
    (void)context;
    (void)assigned;
    return NT_RESULT_OK;
}

static NtResult swap_channels(void *user, const NtFrameColor *color, NtRgba *out)
{
    (void)user;
    *out = (NtRgba){color->color.blue, color->color.green, color->color.red, color->color.alpha};
    return NT_RESULT_OK;
}

static NtResult mesh_flat(void *context, NtPoint uv, NtMeshVertex *out, bool *visible)
{
    const NtCellSize *size = context;
    *out = (NtMeshVertex){.position = {uv.x * size->columns, uv.y * size->rows}, .depth = 1, .opacity = 1};
    *visible = true;
    return NT_RESULT_OK;
}

static NtResult splat_flat(void *context, NtPoint texel, bool neighbour, NtSplatPoint *out, bool *visible)
{
    (void)context;
    (void)neighbour;
    *out = (NtSplatPoint){.position = texel, .depth = 1, .opacity = 1};
    *visible = true;
    return NT_RESULT_OK;
}

static NtResult paint_trail(NtPaintContext *paint, const NtFrame *before, Trail trail, NtCellSize part)
{
    const NtCellRect from = {paint->surface->bounds.origin, part};
    if (trail == TRAIL_PROJECTED) {
        const NtPanelLayer layer = {.source = before, .region = from, .viewport = {{1, 0}, part},
                                    .pose = {.scale = {1, 1}, .opacity = 1}};
        return nt_paint_project_panels(paint, &layer, 1);
    }
    NtSurfaceLayer layer = {.source = before, .region = from, .position = {1, 0}, .opacity = 1,
                            .owners = NT_SURFACE_OWNERS_SHARED};
    if (trail == TRAIL_COMPOSED) return nt_surface_compose(paint->surface, &layer, 1);

    NtFrame *own;
    NtResult result = nt_frame_create(NULL, part, &own);
    if (result != NT_RESULT_OK) return result;
    const NtCellRect all = {{0, 0}, part};
    const NtSurfaceView view = {.frame = own, .bounds = all, .clip = all};
    const NtPanelMesh mesh = {.source = before, .region = from, .viewport = all, .columns = 1, .rows = 1,
                              .place = mesh_flat, .place_context = &part, .owner = paint->owner};
    const NtPanelSplat splat = {.source = before, .region = from, .viewport = all, .place = splat_flat, .owner = paint->owner};
    result = trail == TRAIL_MESHED ? nt_surface_project_meshes(&view, &mesh, 1, NULL)
                                   : nt_surface_splat_panels(&view, &splat, 1, NULL);
    layer.source = own;
    layer.region = all;
    if (result == NT_RESULT_OK) result = nt_surface_compose(paint->surface, &layer, 1);
    nt_frame_destroy(own);
    return result;
}

static NtResult reach_out(NtPaintContext *paint, Reach reach, NtRgba ink)
{
    NtFrame *frame = paint->surface->frame;
    if (reach == RECOLOURS) return nt_frame_map_colors(frame, swap_channels, NULL);
    const NtByteView mark = {"!", 1};
    if (reach == REACHES_CELLS) {
        NtResult result = nt_frame_set_glyph(frame, POINT(9, 6), mark, 1, (NtCellStyle){.foreground = ink}, paint->owner);
        if (result == NT_RESULT_OK) result = nt_frame_clear_glyph(frame, POINT(1, 7));     /* The box's. */
        return result == NT_RESULT_OK ? nt_frame_clear_glyph(frame, POINT(2, 1)) : result; /* The first leaf's. */
    }
    NtSurfaceView all;
    NtResult result = nt_surface_root(frame, &all);
    if (result == NT_RESULT_OK && reach == REACHES_VIEW) {
        result = nt_surface_fill(&all, RECT(8, 6, 3, 1), (NtRgba){90, 10, 10, 255}, paint->owner);
        if (result == NT_RESULT_OK) result = nt_surface_glyph(&all, POINT(9, 6), mark, 1, (NtCellStyle){.foreground = ink}, paint->owner);
        if (result == NT_RESULT_OK) result = nt_surface_erase_glyph(&all, POINT(1, 7));
        return result == NT_RESULT_OK ? nt_surface_erase_glyph(&all, POINT(2, 1)) : result;
    }
    if (result != NT_RESULT_OK) return result;
    /* A layer with a fill of its own over the first leaf's cell, and one glyph. */
    NtFrame *own;
    result = nt_frame_create(NULL, (NtCellSize){1, 1}, &own);
    if (result != NT_RESULT_OK) return result;
    result = nt_frame_set_glyph(own, POINT(0, 0), (NtByteView){" ", 1}, 1, (NtCellStyle){.foreground = ink, .background = {90, 10, 10, 255}}, paint->owner);
    const NtSurfaceLayer layer = {.source = own, .region = RECT(0, 0, 1, 1), .position = {2, 1}, .opacity = 1, .owners = NT_SURFACE_OWNERS_SHARED};
    if (result == NT_RESULT_OK) result = nt_surface_compose(&all, &layer, 1);
    nt_frame_destroy(own);
    return result;
}

static NtResult leaf_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    Leaf *leaf = (Leaf *)state;
    ++leaf->paints;
    if (leaf->fail != NT_RESULT_OK) return leaf->fail;
    NtResult result = NT_RESULT_OK;
    NtRgba ink = {240, 230, 200, 255};
    if (leaf->reads_time) ink.blue = (uint8_t)(nt_paint_time(paint) / 1000);
    if (leaf->faint) ink.alpha = 128;
    if (leaf->reads_frame) {
        NtCellView beneath;
        result = nt_frame_cell(paint->surface->frame, POINT(0, 7), &beneath);
        if (result == NT_RESULT_OK && beneath.glyph.count) ink.red = (uint8_t)beneath.glyph.data[0];
    }
    if (leaf->notes) {
        ++attached;
        nt_component_attach_paint_data(paint, malloc(1), dispose_note);
    }
    const NtFrame *before = nt_tree_frame(leaf->id.tree);
    if (leaf->insists) {
        NtCellView own;
        result = nt_frame_cell(before, paint->surface->bounds.origin, &own);
        if (result == NT_RESULT_OK && !own.glyph.count) result = NT_RESULT_CALLBACK_FAILED;
        if (result != NT_RESULT_OK) return result;
    }
    if (leaf->trail && before) result = paint_trail(paint, before, leaf->trail, (NtCellSize){assigned.columns - 1, assigned.rows});
    const uint32_t width = leaf->fill_columns ? leaf->fill_columns : assigned.columns;
    if (result == NT_RESULT_OK && leaf->fill.alpha) {
        if (leaf->other_owner) result = nt_surface_fill(paint->surface, RECT(0, 0, width, assigned.rows), leaf->fill, 77);
        else result = nt_paint_fill(paint, RECT(0, 0, width, assigned.rows), leaf->fill);
    }
    const NtByteView glyph = {leaf->glyph, strlen(leaf->glyph)};
    if (result == NT_RESULT_OK && glyph.count)
        result = nt_paint_glyph(paint, POINT(0, 0), glyph, leaf->columns ? leaf->columns : 1, (NtCellStyle){.foreground = ink});
    if (result == NT_RESULT_OK && leaf->erases) result = nt_paint_erase_glyph(paint, POINT(1, 0));
    if (result == NT_RESULT_OK && leaf->sets_cell) {
        const NtCellPoint origin = paint->surface->bounds.origin;
        result = nt_frame_set_glyph(paint->surface->frame, POINT(origin.x + 2, origin.y), (NtByteView){"s", 1}, 1,
                                    (NtCellStyle){.foreground = ink, .background = {9, 9, 9, 255}}, paint->owner);
    }
    if (result == NT_RESULT_OK && leaf->reach) result = reach_out(paint, leaf->reach, ink);
    if (result == NT_RESULT_OK && leaf->resizes) result = nt_frame_resize(paint->surface->frame, (NtCellSize){4, 4});
    return result;
}

static NtResult box_measure(const void *state, NtMeasureContext *context, NtConstraints limits, NtCellSize *out)
{
    const Box *box = state;
    const NtConstraints loose = {.columns = {0, limits.columns.max, true}, .rows = {0, limits.rows.max, true}};
    for (size_t i = 0; i < box->count; ++i) {
        NtCellSize child;
        const NtResult result = nt_measure_child(context, box->leaves[i].id, loose, &child);
        if (result != NT_RESULT_OK) return result;
    }
    *out = (NtCellSize){limits.columns.max, limits.rows.max};
    return NT_RESULT_OK;
}

static NtResult box_layout(const void *state, NtLayoutContext *context, NtCellSize assigned)
{
    const Box *box = state;
    static const NtRowSpan spans[] = {{{0, 0}, 2}};
    static const NtClipMask mask = {spans, 1};
    (void)assigned;
    for (size_t i = 0; i < box->count; ++i) {
        const NtResult result = nt_layout_place(context, box->leaves[i].id, box->at[i], 0,
                                                box->leaves[i].masked ? &mask : NULL);
        if (result != NT_RESULT_OK) return result;
    }
    return NT_RESULT_OK;
}

static NtResult box_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    Box *box = (Box *)state;
    ++box->paints;
    NtResult result = nt_paint_fill(paint, RECT(0, 0, assigned.columns, assigned.rows), (NtRgba){10, 20, 30, 255});
    /* Glyphs of the box's own along the bottom row: what a leaf placed there paints over. */
    for (int32_t x = 0; x < 4 && result == NT_RESULT_OK; ++x)
        result = nt_paint_glyph(paint, POINT(x, (int32_t)assigned.rows - 1), (NtByteView){"R", 1}, 1,
                                (NtCellStyle){.foreground = {200, 200, 200, 255}});
    return result;
}

static const NtComponentOps leaf_ops = {.measure = leaf_measure, .layout = leaf_layout, .paint = leaf_paint};
static const NtComponentOps box_ops = {.measure = box_measure, .layout = box_layout, .paint = box_paint};
static const NtMountOptions shown = {.enabled = true};

/* A tree and the state its nodes paint from. */
typedef struct Stage {
    Heap heap;
    NtTree *tree;
    Box box;
    Leaf leaves[LEAVES];
    NtTimeUs now;
    NtMotionPolicy motion;
} Stage;

static void mount(Stage *stage)
{
    const NtAllocator allocator = {.context = &stage->heap, .allocate = allocate, .release = release};
    OK(nt_tree_create(&allocator, &stage->tree));
    stage->box.leaves = stage->leaves;
    OK(nt_tree_mount(stage->tree, (NtNodeId){0}, &box_ops, &stage->box, shown, &stage->box.id));
    for (size_t i = 0; i < LEAVES; ++i)
        OK(nt_tree_mount(stage->tree, stage->box.id, &leaf_ops, &stage->leaves[i], shown, &stage->leaves[i].id));
    OK(nt_tree_tick(stage->tree, stage->now, stage->motion));
}

static void start(Stage *stage)
{
    *stage = (Stage){.box = {.count = 3, .at = {RECT(2, 1, 6, 1), RECT(2, 3, 6, 1), RECT(12, 1, 6, 2)}}};
    for (size_t i = 0; i < LEAVES; ++i) {
        stage->leaves[i].glyph[0] = (char)('a' + i);
        stage->leaves[i].want = (NtCellSize){1, 1};
        if (i >= 3) stage->box.at[i] = RECT((int32_t)(2 * i - 4), 5, 1, 1);
    }
    mount(stage);
}

static void finish(Stage *stage)
{
    nt_tree_destroy(stage->tree);
    CHECK(!stage->heap.live);
}

static bool same_cells(const NtFrame *a, const NtFrame *b)
{
    if (a->size.columns != b->size.columns || a->size.rows != b->size.rows) return false;
    const size_t count = (size_t)a->size.columns * a->size.rows;
    for (size_t i = 0; i < count; ++i) {
        const FrameCell *p = &a->cells[i], *q = &b->cells[i];
        const NtByteView g = nt_frame_glyph_view(p), h = nt_frame_glyph_view(q);
        if (g.count != h.count || (g.count && memcmp(g.data, h.data, g.count)) ||
            memcmp(&p->foreground, &q->foreground, sizeof p->foreground) || p->glyph_owner != q->glyph_owner ||
            memcmp(&p->background.color, &q->background.color, sizeof p->background.color) ||
            p->background.owner != q->background.owner || p->columns != q->columns ||
            p->continuation != q->continuation || p->attached_background != q->attached_background) {
            fprintf(stderr, "cell %zu,%zu differs\n", i % a->size.columns, i / a->size.columns);
            return false;
        }
    }
    return true;
}

/* The shown frame is what a new tree in the same state paints from nothing. */
static void check_fresh(const Stage *stage)
{
    Stage *fresh = malloc(sizeof *fresh);
    CHECK(fresh);
    *fresh = *stage;
    fresh->heap = (Heap){0};
    const unsigned was_attached = attached, was_disposed = disposed;
    mount(fresh);
    for (size_t i = 0; i < LEAVES; ++i) CHECK(fresh->leaves[i].id.slot == stage->leaves[i].id.slot);
    OK(nt_tree_publish(fresh->tree, nt_frame_size(nt_tree_frame(stage->tree))));
    CHECK(same_cells(nt_tree_frame(stage->tree), nt_tree_frame(fresh->tree)));
    finish(fresh);
    CHECK(attached - was_attached == disposed - was_disposed);
    attached = was_attached;
    disposed = was_disposed;
    free(fresh);
}

static void touch(Stage *stage, size_t leaf)
{
    OK(nt_tree_invalidate(stage->tree, stage->leaves[leaf].id, NT_INVALIDATE_PAINT));
}

/* Publish, and check how: `painted` nodes, alone (NT_DAMAGE_NONE) or every node for `reason`. */
#define publish(stage, reason, painted) publish_at(stage, reason, painted, __LINE__)
static void publish_at(Stage *stage, NtDamageReason reason, uint64_t painted, int line)
{
    const NtRenderCounters before = stage->tree->render;
    const NtFrame *frame = nt_tree_frame(stage->tree);
    OK(nt_tree_publish(stage->tree, screen));
    const NtRenderCounters *after = &stage->tree->render;
    const NtTreeDamage *damage = nt_tree_damage_record(stage->tree);
    if (damage->reason != reason || after->nodes_painted - before.nodes_painted != painted)
        fprintf(stderr, "line %d: reason %d, %llu painted\n", line, (int)damage->reason,
                (unsigned long long)(after->nodes_painted - before.nodes_painted));
    CHECK(damage->reason == reason && damage->generation == after->publishes && after->publishes == before.publishes + 1);
    CHECK(after->nodes_painted - before.nodes_painted == painted);
    if (reason == NT_DAMAGE_NONE) {
        CHECK(after->partial == before.partial + 1 && nt_tree_frame(stage->tree) == frame);
        CHECK(after->full_frame_copies == before.full_frame_copies && after->cells_copied == before.cells_copied);
    } else {
        CHECK(after->full[reason] == before.full[reason] + 1 && after->partial == before.partial && !damage->count);
    }
    CHECK(nt_tree_pending(stage->tree) == NT_INVALIDATE_NONE && !stage->tree->dirty_nodes && !stage->tree->dirty_whole);
    check_fresh(stage);
}

static void one_changed_cell_paints_one_node(void)
{
    Stage stage;
    start(&stage);
    publish(&stage, NT_DAMAGE_FIRST, 4);
    /* An explicit publish with nothing invalidated still paints the tree: that is what the call has always meant. */
    publish(&stage, NT_DAMAGE_EXPLICIT, 4);
    CHECK(nt_tree_current(stage.tree, screen));

    stage.leaves[0].glyph[0] = 'x';
    touch(&stage, 0);
    CHECK(nt_tree_pending(stage.tree) == NT_INVALIDATE_PAINT && !nt_tree_current(stage.tree, screen));
    const unsigned box_paints = stage.box.paints, other_paints = stage.leaves[1].paints;
    publish(&stage, NT_DAMAGE_NONE, 1);
    const NtTreeDamage *damage = nt_tree_damage_record(stage.tree);
    CHECK(damage->count == 1 && damage->rects[0].origin.x == 2 && damage->rects[0].origin.y == 1 &&
          damage->rects[0].size.columns == 6 && damage->rects[0].size.rows == 1);
    CHECK(stage.box.paints == box_paints && stage.leaves[1].paints == other_paints);
    NtCellView cell;
    OK(nt_frame_cell(nt_tree_frame(stage.tree), POINT(2, 1), &cell));
    CHECK(cell.glyph.count == 1 && cell.glyph.data[0] == 'x');

    /* Once the cells set aside have their room, a changed frame allocates nothing; and a frame in which nothing
     * changed is not published at all: the tree says it is current. */
    for (char letter = 'A'; letter <= 'Z'; ++letter) {
        const size_t calls = stage.heap.calls;
        const uint64_t saved = stage.tree->render.cells_saved;
        stage.leaves[0].glyph[0] = letter;
        touch(&stage, 0);
        const NtRenderCounters before = stage.tree->render;
        OK(nt_tree_publish(stage.tree, screen));
        CHECK(stage.heap.calls == calls && stage.tree->render.nodes_painted == before.nodes_painted + 1);
        CHECK(stage.tree->render.cells_saved == saved + 8 && stage.tree->render.cells_copied == before.cells_copied);
        CHECK(nt_tree_current(stage.tree, screen) && nt_tree_pending(stage.tree) == NT_INVALIDATE_NONE);
    }
    check_fresh(&stage);

    /* Two nodes at once, each alone. A node the tree does not place has nothing to paint. */
    stage.leaves[1].glyph[0] = 'y';
    stage.leaves[2].glyph[0] = 'z';
    touch(&stage, 1);
    touch(&stage, 2);
    touch(&stage, 2);
    publish(&stage, NT_DAMAGE_NONE, 2);
    CHECK(nt_tree_damage_record(stage.tree)->count == 2);
    touch(&stage, 5);
    publish(&stage, NT_DAMAGE_NONE, 0);
    CHECK(!nt_tree_damage_record(stage.tree)->count);
    CHECK(!nt_tree_damage_record(NULL));
    finish(&stage);
}

static void what_a_node_paints_decides(void)
{
    Stage stage;
    start(&stage);
    publish(&stage, NT_DAMAGE_FIRST, 4);
    publish(&stage, NT_DAMAGE_EXPLICIT, 4);
    Leaf *first = &stage.leaves[0], *second = &stage.leaves[1], *third = &stage.leaves[2];

    /* An opaque fill of the node's own is written again whole: alone. */
    second->fill = (NtRgba){90, 40, 40, 255};
    touch(&stage, 1);
    publish(&stage, NT_DAMAGE_NONE, 1);
    second->fill.green = 200;
    touch(&stage, 1);
    publish(&stage, NT_DAMAGE_NONE, 1);
    /* A fill that no longer covers what it covered leaves cells whose background beneath is gone: the node is
     * painted (1), put back, and the tree painted instead (4). The same when the fill goes away. */
    second->fill_columns = 3;
    touch(&stage, 1);
    publish(&stage, NT_DAMAGE_REPLAN, 5);
    second->fill.alpha = 0;
    touch(&stage, 1);
    publish(&stage, NT_DAMAGE_REPLAN, 5);
    second->fill_columns = 0;
    touch(&stage, 1);
    publish(&stage, NT_DAMAGE_NONE, 1);

    /* Wide glyphs, and a glyph too long to be held in its cell, are taken out and put back like any other. */
    strcpy(third->glyph, "\xe4\xb8\x96");
    third->columns = 2;
    touch(&stage, 2);
    publish(&stage, NT_DAMAGE_NONE, 1);
    strcpy(third->glyph, "e\xcc\x81\xcc\x82\xcc\x83\xcc\x84");
    third->columns = 1;
    touch(&stage, 2);
    publish(&stage, NT_DAMAGE_NONE, 1);
    touch(&stage, 2);
    publish(&stage, NT_DAMAGE_NONE, 1);
    strcpy(third->glyph, "q");
    touch(&stage, 2);
    publish(&stage, NT_DAMAGE_NONE, 1);
    /* Ink that is not opaque mixes with the ink of a glyph already in its cell, and a node that writes no glyph
     * this time leaves none: its glyph of the last paint is taken out before it paints. */
    third->faint = true;
    touch(&stage, 2);
    publish(&stage, NT_DAMAGE_NONE, 1);
    touch(&stage, 2);
    publish(&stage, NT_DAMAGE_NONE, 1);
    third->glyph[0] = 0;
    touch(&stage, 2);
    publish(&stage, NT_DAMAGE_NONE, 1);
    third->faint = false;
    strcpy(third->glyph, "q");
    touch(&stage, 2);
    publish(&stage, NT_DAMAGE_NONE, 1);

    /* A fill that mixes with what is beneath it cannot be repeated over itself: found while painting alone, then
     * known from the last paint. Once the node has painted without it, it is painted alone again. */
    first->fill = (NtRgba){0, 200, 0, 128};
    touch(&stage, 0);
    publish(&stage, NT_DAMAGE_REPLAN, 5);
    touch(&stage, 0);
    publish(&stage, NT_DAMAGE_BENEATH, 4);
    first->fill.alpha = 0;
    touch(&stage, 0);
    publish(&stage, NT_DAMAGE_BENEATH, 4);
    touch(&stage, 0);
    publish(&stage, NT_DAMAGE_NONE, 1);

    /* Writing for another owner, removing a glyph with its background, and removing another node's glyph. */
    second->fill = (NtRgba){1, 2, 3, 255};
    second->other_owner = true;
    touch(&stage, 1);
    publish(&stage, NT_DAMAGE_REPLAN, 5);
    second->other_owner = false;
    second->fill.alpha = 0;
    second->sets_cell = true;
    touch(&stage, 1);
    publish(&stage, NT_DAMAGE_BENEATH, 4);
    second->sets_cell = false;
    touch(&stage, 1);
    publish(&stage, NT_DAMAGE_BENEATH, 4);
    stage.box.at[1] = RECT(0, 7, 6, 1);
    OK(nt_tree_invalidate(stage.tree, second->id, NT_INVALIDATE_LAYOUT));
    publish(&stage, NT_DAMAGE_LAYOUT, 4);
    touch(&stage, 1);
    publish(&stage, NT_DAMAGE_BENEATH, 4);
    strcpy(second->glyph, "R");
    second->erases = true;
    touch(&stage, 1);
    publish(&stage, NT_DAMAGE_BENEATH, 4);
    stage.box.at[1] = RECT(2, 3, 6, 1);
    second->erases = false;
    OK(nt_tree_invalidate(stage.tree, second->id, NT_INVALIDATE_LAYOUT));
    publish(&stage, NT_DAMAGE_LAYOUT, 4);

    /* A node that reads the time is painted again when the time has moved and any node is: the frame is of one
     * time. The tree still knows that a node reads the time after a publish that did not paint it. */
    third->reads_time = true;
    touch(&stage, 2);
    publish(&stage, NT_DAMAGE_NONE, 1);
    touch(&stage, 0);
    publish(&stage, NT_DAMAGE_NONE, 1);
    stage.now = 5000;
    OK(nt_tree_tick(stage.tree, stage.now, stage.motion));
    CHECK(!nt_tree_current(stage.tree, screen));
    touch(&stage, 0);
    publish(&stage, NT_DAMAGE_NONE, 2);
    stage.now = 9000;
    OK(nt_tree_tick(stage.tree, stage.now, stage.motion));
    CHECK(!nt_tree_current(stage.tree, screen));
    touch(&stage, 2);
    publish(&stage, NT_DAMAGE_NONE, 1);
    third->reads_time = false;

    /* A node that reads the frame: found while it paints alone; and after that no node painted before it is
     * painted alone, because what it paints may follow from theirs. */
    third->reads_frame = true;
    touch(&stage, 2);
    publish(&stage, NT_DAMAGE_REPLAN, 5);
    touch(&stage, 0);
    publish(&stage, NT_DAMAGE_OVERLAP, 4);
    third->reads_frame = false;
    touch(&stage, 2);
    publish(&stage, NT_DAMAGE_BENEATH, 4);

    /* What a node attaches while it paints replaces what it attached before, once. */
    first->notes = true;
    touch(&stage, 0);
    publish(&stage, NT_DAMAGE_NONE, 1);
    touch(&stage, 0);
    publish(&stage, NT_DAMAGE_NONE, 1);
    CHECK(attached == 2 && disposed == 1);
    finish(&stage);
    CHECK(attached == 2 && disposed == 2);
    attached = disposed = 0;
}

/* A node may draw from the frame the tree shows: the one before, as it was. Painted alone, the node writes into that
 * same frame, with its own cells taken out of it, so it cannot be painted alone; and that is known from its last
 * paint, so it is not tried again. A second tree that is given the same changes and paints every node each time
 * shows what is right. */
static void the_frame_before_is_read_as_it_was(Trail trail)
{
    Stage named, whole;
    start(&named);
    start(&whole);
    named.leaves[0].trail = whole.leaves[0].trail = trail;
    /* Its own fill under its own glyph: every cell it reads is one that is taken out while it paints alone. */
    named.leaves[0].fill = whole.leaves[0].fill = (NtRgba){60, 70, 80, 255};
    OK(nt_tree_publish(named.tree, screen));
    OK(nt_tree_publish(whole.tree, screen));
    for (char letter = 'b'; letter <= 'f'; ++letter) {
        named.leaves[0].glyph[0] = whole.leaves[0].glyph[0] = letter;
        touch(&named, 0);
        nt_tree_dirty(whole.tree, NT_INVALIDATE_PAINT);
        const uint64_t painted = named.tree->render.nodes_painted;
        OK(nt_tree_publish(named.tree, screen));
        OK(nt_tree_publish(whole.tree, screen));
        CHECK(same_cells(nt_tree_frame(named.tree), nt_tree_frame(whole.tree)));
        NtCellView cell;
        OK(nt_frame_cell(nt_tree_frame(named.tree), POINT(3, 1), &cell));
        CHECK(cell.glyph.count == 1 && cell.glyph.data[0] == letter - 1);
        /* The first time it is found out while the node paints alone (1), and the tree is painted instead (4). */
        CHECK(named.tree->render.nodes_painted - painted == (letter == 'b' ? 5 : 4));
        CHECK(nt_tree_damage_record(named.tree)->reason == (letter == 'b' ? NT_DAMAGE_REPLAN : NT_DAMAGE_BENEATH));
    }
    /* Another node, over which nothing lies and which does not read the frame, is still painted alone. */
    touch(&named, 1);
    OK(nt_tree_publish(named.tree, screen));
    CHECK(nt_tree_damage_record(named.tree)->reason == NT_DAMAGE_NONE);
    finish(&named);
    finish(&whole);
}

static NtResult keep_frame(void *user, NtFrame *frame, NtTimeUs now, NtMotionPolicy motion)
{
    (void)frame;
    (void)now;
    (void)motion;
    ++*(unsigned *)user;
    return NT_RESULT_OK;
}

static NtResult after_paint(void *user, NtPaintContext *paint, NtCellSize assigned)
{
    (void)paint;
    (void)assigned;
    ++*(unsigned *)user;
    return NT_RESULT_OK;
}

static void every_reason_is_counted(void)
{
    Stage stage;
    start(&stage);
    publish(&stage, NT_DAMAGE_FIRST, 4);
    publish(&stage, NT_DAMAGE_EXPLICIT, 4);

    /* An invalidation that names no node; one that asks for layout; a paint invalidation of a node that moved or
     * changed its size all the same. */
    nt_tree_dirty(stage.tree, NT_INVALIDATE_PAINT);
    touch(&stage, 0);
    publish(&stage, NT_DAMAGE_UNNAMED, 4);
    OK(nt_tree_invalidate(stage.tree, stage.leaves[0].id, NT_INVALIDATE_LAYOUT));
    touch(&stage, 0);
    publish(&stage, NT_DAMAGE_LAYOUT, 4);
    OK(nt_tree_invalidate(stage.tree, stage.leaves[0].id, NT_INVALIDATE_NONE));
    CHECK(nt_tree_pending(stage.tree) == NT_INVALIDATE_NONE);
    stage.box.at[0] = RECT(3, 1, 6, 1);
    touch(&stage, 0);
    publish(&stage, NT_DAMAGE_LAYOUT, 4);
    stage.leaves[0].want = (NtCellSize){2, 1};
    touch(&stage, 0);
    publish(&stage, NT_DAMAGE_LAYOUT, 4);
    touch(&stage, 0);
    publish(&stage, NT_DAMAGE_NONE, 1);

    /* A node with nodes over it: the box under its leaves, and a leaf under the next leaf. The one on top is
     * painted alone. */
    OK(nt_tree_invalidate(stage.tree, stage.box.id, NT_INVALIDATE_PAINT));
    publish(&stage, NT_DAMAGE_OVERLAP, 4);
    stage.box.at[1] = RECT(6, 1, 6, 1);
    OK(nt_tree_invalidate(stage.tree, stage.box.id, NT_INVALIDATE_LAYOUT));
    publish(&stage, NT_DAMAGE_LAYOUT, 4);
    touch(&stage, 0);
    publish(&stage, NT_DAMAGE_OVERLAP, 4);
    stage.leaves[1].glyph[0] = 'T';
    touch(&stage, 1);
    publish(&stage, NT_DAMAGE_NONE, 1);
    stage.box.at[1] = RECT(2, 3, 6, 1);
    OK(nt_tree_invalidate(stage.tree, stage.box.id, NT_INVALIDATE_LAYOUT));
    publish(&stage, NT_DAMAGE_LAYOUT, 4);

    /* A new size; a post-process, which may rewrite any cell; another motion policy. */
    touch(&stage, 0);
    OK(nt_tree_publish(stage.tree, (NtCellSize){30, 9}));
    CHECK(nt_tree_damage_record(stage.tree)->reason == NT_DAMAGE_RESIZE && stage.tree->render.full[NT_DAMAGE_RESIZE] == 1);
    check_fresh(&stage);
    publish(&stage, NT_DAMAGE_RESIZE, 4);
    publish(&stage, NT_DAMAGE_EXPLICIT, 4);
    unsigned processed = 0;
    OK(nt_tree_set_post_process(stage.tree, keep_frame, &processed));
    publish(&stage, NT_DAMAGE_POST_PROCESS, 4);
    touch(&stage, 0);
    publish(&stage, NT_DAMAGE_POST_PROCESS, 4);
    CHECK(processed == 2);
    OK(nt_tree_set_post_process(stage.tree, NULL, NULL));
    publish(&stage, NT_DAMAGE_UNNAMED, 4);
    stage.motion = NT_MOTION_REDUCED;
    OK(nt_tree_tick(stage.tree, stage.now, stage.motion));
    touch(&stage, 0);
    publish(&stage, NT_DAMAGE_MOTION, 4);
    touch(&stage, 0);
    publish(&stage, NT_DAMAGE_NONE, 1);

    /* A paint hook sees and may change what its node writes. */
    unsigned hooked = 0;
    const NtPaintHook hook = {.after = after_paint, .user = &hooked};
    OK(nt_tree_set_paint_hook(stage.tree, stage.leaves[0].id, &hook));
    publish(&stage, NT_DAMAGE_UNNAMED, 4);
    touch(&stage, 0);
    publish(&stage, NT_DAMAGE_HOOK, 4);
    CHECK(hooked == 2);
    OK(nt_tree_set_paint_hook(stage.tree, stage.leaves[0].id, NULL));
    publish(&stage, NT_DAMAGE_UNNAMED, 4);

    /* A node placed under a mask, whose edge cells mix with what is beneath. That it now has one is found on
     * arranging; while it keeps the same one, another node is painted alone. */
    stage.leaves[2].masked = true;
    touch(&stage, 2);
    publish(&stage, NT_DAMAGE_LAYOUT, 4);
    touch(&stage, 2);
    publish(&stage, NT_DAMAGE_BENEATH, 4);
    touch(&stage, 0);
    publish(&stage, NT_DAMAGE_NONE, 1);
    stage.leaves[2].masked = false;
    touch(&stage, 0);
    publish(&stage, NT_DAMAGE_LAYOUT, 4);

    /* A node that, painted alone, does what cannot be followed: it is put back and the tree is painted. */
    stage.leaves[0].fill = (NtRgba){0, 200, 0, 128};
    touch(&stage, 0);
    publish(&stage, NT_DAMAGE_REPLAN, 5);
    stage.leaves[0].fill.alpha = 0;
    touch(&stage, 0);
    publish(&stage, NT_DAMAGE_BENEATH, 4);

    /* As many nodes as a damage record holds are painted alone; one more and the tree is painted. */
    stage.box.count = LEAVES;
    OK(nt_tree_invalidate(stage.tree, stage.box.id, NT_INVALIDATE_LAYOUT));
    publish(&stage, NT_DAMAGE_LAYOUT, 1 + LEAVES);
    for (size_t i = 3; i < 3 + NT_DAMAGE_RECTS; ++i) touch(&stage, i);
    publish(&stage, NT_DAMAGE_NONE, NT_DAMAGE_RECTS);
    CHECK(nt_tree_damage_record(stage.tree)->count == NT_DAMAGE_RECTS);
    for (size_t i = 3; i < 4 + NT_DAMAGE_RECTS; ++i) touch(&stage, i);
    publish(&stage, NT_DAMAGE_MANY, 1 + LEAVES);
    const NtRenderCounters *counters = &stage.tree->render;
    uint64_t full = 0;
    for (size_t i = 1; i < NT_DAMAGE_REASONS; ++i) {
        CHECK(counters->full[i]);
        full += counters->full[i];
    }
    CHECK(!counters->full[NT_DAMAGE_NONE] && full + counters->partial == counters->publishes);
    finish(&stage);
}

/* Every field of every cell, to compare a frame with itself later. */
static FrameCell *copy_cells(const NtFrame *frame, char (**glyphs)[16])
{
    const size_t count = (size_t)frame->size.columns * frame->size.rows;
    FrameCell *cells = malloc(count * sizeof *cells);
    *glyphs = calloc(count, sizeof **glyphs);
    CHECK(cells && *glyphs);
    memcpy(cells, frame->cells, count * sizeof *cells);
    for (size_t i = 0; i < count; ++i) {
        const NtByteView glyph = nt_frame_glyph_view(&frame->cells[i]);
        CHECK(glyph.count < sizeof **glyphs);
        if (glyph.count) memcpy((*glyphs)[i], glyph.data, glyph.count);
    }
    return cells;
}

static bool cells_unchanged(const NtFrame *frame, const FrameCell *cells, char (*glyphs)[16])
{
    const size_t count = (size_t)frame->size.columns * frame->size.rows;
    for (size_t i = 0; i < count; ++i) {
        const FrameCell *now = &frame->cells[i], *then = &cells[i];
        const NtByteView glyph = nt_frame_glyph_view(now);
        if (now->bytes != then->bytes || (glyph.count && memcmp(glyph.data, glyphs[i], glyph.count)) ||
            memcmp(&now->foreground, &then->foreground, sizeof now->foreground) || now->glyph_owner != then->glyph_owner ||
            memcmp(&now->background, &then->background, sizeof now->background) || now->columns != then->columns ||
            now->continuation != then->continuation || now->attached_background != then->attached_background)
            return false;
    }
    return true;
}

static void a_failed_paint_changes_nothing(void)
{
    Stage stage;
    start(&stage);
    Leaf *first = &stage.leaves[0], *third = &stage.leaves[2];
    first->fill = (NtRgba){50, 60, 70, 255};
    first->notes = true;
    strcpy(third->glyph, "e\xcc\x81\xcc\x82\xcc\x83\xcc\x84");
    publish(&stage, NT_DAMAGE_FIRST, 4);
    publish(&stage, NT_DAMAGE_EXPLICIT, 4);
    touch(&stage, 0);
    publish(&stage, NT_DAMAGE_NONE, 1);
    CHECK(attached == 3 && disposed == 2);

    const NtFrame *frame = nt_tree_frame(stage.tree);
    char (*glyphs)[16];
    FrameCell *cells = copy_cells(frame, &glyphs);
    const uint8_t marks = stage.tree->committed.placements[first->id.slot].marks;
    void *note = stage.tree->committed.placements[first->id.slot].paint_data;

    /* No room for the cells to set aside, then none for the copy of a long glyph among them: nothing is painted.
     * The room for the cells, once made, is kept. */
    first->glyph[0] = 'N';
    first->fill.red = 250;
    strcpy(third->glyph, "w");
    touch(&stage, 0);
    touch(&stage, 2);
    NtRenderCounters before = stage.tree->render;
    size_t live = stage.heap.live;
    stage.heap.fail_in = 1;
    CHECK(nt_tree_publish(stage.tree, screen) == NT_RESULT_ALLOCATION_FAILED);
    CHECK(cells_unchanged(frame, cells, glyphs) && stage.heap.live == live && !stage.heap.fail_in);
    CHECK(stage.tree->saved_capacity == 8);
    stage.heap.fail_in = 2;
    CHECK(nt_tree_publish(stage.tree, screen) == NT_RESULT_ALLOCATION_FAILED);
    CHECK(cells_unchanged(frame, cells, glyphs) && stage.heap.live == live && !stage.heap.fail_in);
    CHECK(stage.tree->saved_capacity == 24);
    CHECK(stage.tree->render.nodes_painted == before.nodes_painted && stage.tree->render.publishes == before.publishes);

    /* The second of two nodes fails: the first, painted already, is put back with it, and what it attached this
     * time is let go. The invalidations stay, so the next publish paints both. */
    third->fail = NT_RESULT_UNSUPPORTED_CAPABILITY;
    CHECK(nt_tree_publish(stage.tree, screen) == NT_RESULT_UNSUPPORTED_CAPABILITY);
    CHECK(nt_tree_frame(stage.tree) == frame && cells_unchanged(frame, cells, glyphs) && stage.heap.live == live);
    CHECK(stage.tree->render.publishes == before.publishes && stage.tree->render.partial == before.partial);
    CHECK(stage.tree->render.nodes_painted == before.nodes_painted + 2 && attached == 4 && disposed == 3);
    CHECK(stage.tree->committed.placements[first->id.slot].paint_data == note);
    CHECK(stage.tree->committed.placements[first->id.slot].marks == marks);
    CHECK(nt_tree_pending(stage.tree) == NT_INVALIDATE_PAINT && stage.tree->dirty_nodes == 2);
    CHECK(nt_tree_damage_record(stage.tree)->generation == before.publishes);

    third->fail = NT_RESULT_OK;
    publish(&stage, NT_DAMAGE_NONE, 2);
    CHECK(!cells_unchanged(frame, cells, glyphs) && attached == 5 && disposed == 4);
    free(cells);
    free(glyphs);

    /* A wide glyph of another node whose first half is the last cell of a node's clip: a write straight to the
     * frame there clears its other half too, which is outside the clip. Both halves are put back, as a publish
     * that then fails shows. (A write through the surface is not made at all where it would cut a wide glyph.) */
    stage.box.count = 4;
    stage.box.at[3] = RECT(3, 5, 3, 1);
    stage.box.at[1] = RECT(5, 5, 2, 1);
    strcpy(stage.leaves[1].glyph, "\xe4\xb8\x96");
    stage.leaves[1].columns = 2;
    stage.leaves[3].glyph[0] = 0;
    OK(nt_tree_invalidate(stage.tree, stage.box.id, NT_INVALIDATE_LAYOUT));
    publish(&stage, NT_DAMAGE_LAYOUT, 5);
    cells = copy_cells(frame = nt_tree_frame(stage.tree), &glyphs);
    stage.leaves[3].glyph[0] = 'k';
    stage.leaves[3].sets_cell = true;
    third->fail = NT_RESULT_OUT_OF_RANGE;
    touch(&stage, 3);
    before = stage.tree->render;
    CHECK(nt_tree_publish(stage.tree, screen) == NT_RESULT_OUT_OF_RANGE);
    CHECK(nt_tree_frame(stage.tree) == frame && cells_unchanged(frame, cells, glyphs));
    CHECK(stage.tree->render.nodes_painted > before.nodes_painted + 1 && stage.tree->render.publishes == before.publishes);
    third->fail = NT_RESULT_OK;
    publish(&stage, NT_DAMAGE_REPLAN, 6);
    free(cells);
    free(glyphs);
    finish(&stage);
    CHECK(attached == disposed);
    attached = disposed = 0;
}

/* A paint has the whole frame in its hands and may recolour what it holds so far, or set and clear cells anywhere, as
 * it could when every publish painted the tree. That reaches cells of other nodes, so the node is not painted alone;
 * a node painted before it is not either, and one painted after it still is. publish() compares every frame with a
 * new tree's. */
static void a_paint_may_reach_beyond_its_node(Reach reach)
{
    Stage stage;
    start(&stage);
    publish(&stage, NT_DAMAGE_FIRST, 4);
    NtCellView plain, cell;
    OK(nt_frame_cell(nt_tree_frame(stage.tree), POINT(2, 1), &plain));
    const NtRgba ink = plain.style.foreground;
    stage.leaves[1].reach = reach;
    touch(&stage, 1);
    /* Found out while the node is painted alone; the tree's paint then fails, and the shown frame is as it was. */
    const NtFrame *frame = nt_tree_frame(stage.tree);
    char (*glyphs)[16];
    FrameCell *cells = copy_cells(frame, &glyphs);
    stage.leaves[2].fail = NT_RESULT_CALLBACK_FAILED;
    CHECK(nt_tree_publish(stage.tree, screen) == NT_RESULT_CALLBACK_FAILED);
    CHECK(nt_tree_frame(stage.tree) == frame && cells_unchanged(frame, cells, glyphs));
    free(cells);
    free(glyphs);
    stage.leaves[2].fail = NT_RESULT_OK;
    publish(&stage, NT_DAMAGE_REPLAN, 5);
    for (int again = 0; again < 2; ++again) {
        OK(nt_frame_cell(nt_tree_frame(stage.tree), POINT(2, 1), &cell));
        if (reach != RECOLOURS) CHECK(!cell.glyph.count || cell.glyph.data[0] == ' ');
        else CHECK(cell.style.foreground.red == ink.blue && cell.style.foreground.blue == ink.red && ink.red != ink.blue);
        touch(&stage, 1);
        publish(&stage, NT_DAMAGE_BENEATH, 4);
        stage.leaves[0].glyph[0] = (char)('p' + again);
        touch(&stage, 0);
        publish(&stage, NT_DAMAGE_OVERLAP, 4);
        stage.leaves[2].glyph[0] = (char)('p' + again);
        touch(&stage, 2);
        publish(&stage, NT_DAMAGE_NONE, 1);
    }
    finish(&stage);
}

/* A paint that fails over what it read while it was painted alone, where its own cells are missing, has not failed:
 * the tree is painted and decides. */
static void a_failure_alone_is_not_the_last_word(void)
{
    Stage stage;
    start(&stage);
    OK(nt_tree_publish(stage.tree, screen));
    stage.leaves[0].insists = true;
    for (int again = 0; again < 2; ++again) {
        stage.leaves[0].glyph[0] = (char)('p' + again);
        touch(&stage, 0);
        OK(nt_tree_publish(stage.tree, screen));
        CHECK(nt_tree_damage_record(stage.tree)->reason == (again ? NT_DAMAGE_BENEATH : NT_DAMAGE_REPLAN));
        NtCellView cell;
        OK(nt_frame_cell(nt_tree_frame(stage.tree), POINT(2, 1), &cell));
        CHECK(cell.glyph.count == 1 && cell.glyph.data[0] == 'p' + again);
    }
    finish(&stage);
}

/* A paint cannot resize the frame it paints into: every node was placed for its size. Refused while a node is painted
 * alone and while the tree is painted, and the shown frame is as it was. */
static void a_paint_cannot_resize_the_frame(void)
{
    Stage stage;
    start(&stage);
    publish(&stage, NT_DAMAGE_FIRST, 4);
    publish(&stage, NT_DAMAGE_EXPLICIT, 4);
    for (int whole = 0; whole < 2; ++whole) {
        const NtFrame *frame = nt_tree_frame(stage.tree);
        char (*glyphs)[16];
        FrameCell *cells = copy_cells(frame, &glyphs);
        stage.leaves[0].resizes = true;
        touch(&stage, 0);
        if (whole) nt_tree_dirty(stage.tree, NT_INVALIDATE_PAINT);
        CHECK(nt_tree_publish(stage.tree, screen) == NT_RESULT_WRONG_PHASE);
        CHECK(nt_tree_frame(stage.tree) == frame && cells_unchanged(frame, cells, glyphs));
        CHECK(frame->size.columns == screen.columns && frame->size.rows == screen.rows && !frame->watch);
        stage.leaves[0].resizes = false;
        publish(&stage, whole ? NT_DAMAGE_UNNAMED : NT_DAMAGE_NONE, whole ? 4 : 1);
        free(cells);
        free(glyphs);
    }
    finish(&stage);

    NtFrame *own;
    OK(nt_frame_create(NULL, (NtCellSize){2, 1}, &own));
    OK(nt_frame_set_glyph(own, POINT(0, 0), (NtByteView){"m", 1}, 1, (NtCellStyle){.foreground = {1, 2, 3, 255}}, 0));
    OK(nt_frame_map_colors(own, swap_channels, NULL));
    OK(nt_frame_resize(own, (NtCellSize){3, 2}));
    NtCellView cell;
    OK(nt_frame_cell(own, POINT(0, 0), &cell));
    CHECK(cell.glyph.count == 1 && cell.style.foreground.red == 3 && nt_frame_size(own).rows == 2);
    nt_frame_destroy(own);
}

static void malformed_lists_are_refused(void)
{
    Stage stage;
    start(&stage);
    publish(&stage, NT_DAMAGE_FIRST, 4);
    publish(&stage, NT_DAMAGE_EXPLICIT, 4);
    NtTree *tree = stage.tree;
    NtSnapshot *shown = &tree->committed;
    const uint32_t two[] = {stage.leaves[0].id.slot, stage.leaves[2].id.slot};
    OK(nt_render_record_cpu(tree, shown, screen, two, 2));
    unsigned char *list = shown->list.bytes;
    const size_t length = shown->list.length;
    CHECK(length == NT_LIST_HEADER + 2 * NT_LIST_NODE_BYTES && list[26] == NT_LIST_SOME && list[28] == 2);
    const NtRenderCounters before = tree->render;
    bool replan = false;
    /* Every byte, every shorter length, and a list given to the wrong snapshot or without a place for the answer. */
    for (size_t i = 0; i < length; ++i) {
        list[i] ^= 0x80;
        CHECK(nt_render_execute_cpu(tree, shown, list, length, &replan) != NT_RESULT_OK);
        list[i] ^= 0x80;
    }
    for (size_t n = 0; n < length; ++n)
        CHECK(nt_render_execute_cpu(tree, shown, list, n, &replan) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_render_execute_cpu(tree, shown, list, length, NULL) == NT_RESULT_INVALID_ARGUMENT);
    NtSnapshot other = *shown;
    CHECK(nt_render_execute_cpu(tree, &other, list, length, &replan) == NT_RESULT_INVALID_ARGUMENT);
    /* Out of paint order; the same node twice; a node the snapshot did not paint; a list of every node for a
     * snapshot that is painted already; more nodes than a damage record holds. */
    unsigned char swapped[NT_LIST_HEADER + 2 * NT_LIST_NODE_BYTES];
    memcpy(swapped, list, length);
    memcpy(swapped + NT_LIST_HEADER, list + NT_LIST_HEADER + NT_LIST_NODE_BYTES, NT_LIST_NODE_BYTES);
    memcpy(swapped + NT_LIST_HEADER + NT_LIST_NODE_BYTES, list + NT_LIST_HEADER, NT_LIST_NODE_BYTES);
    CHECK(nt_render_execute_cpu(tree, shown, swapped, length, &replan) == NT_RESULT_INVALID_ARGUMENT);
    memcpy(swapped + NT_LIST_HEADER, list + NT_LIST_HEADER + NT_LIST_NODE_BYTES, NT_LIST_NODE_BYTES);
    CHECK(nt_render_execute_cpu(tree, shown, swapped, length, &replan) == NT_RESULT_INVALID_ARGUMENT);
    const uint32_t unplaced[] = {stage.leaves[5].id.slot};
    OK(nt_render_record_cpu(tree, shown, screen, unplaced, 1));
    CHECK(nt_render_execute_cpu(tree, shown, shown->list.bytes, shown->list.length, &replan) == NT_RESULT_INVALID_ARGUMENT);
    OK(nt_render_record_cpu(tree, shown, screen, NULL, 0));
    CHECK(shown->list.bytes[26] == 0 && shown->list.bytes[28] == 4);
    CHECK(nt_render_execute_cpu(tree, shown, shown->list.bytes, shown->list.length, NULL) == NT_RESULT_INVALID_ARGUMENT);
    stage.box.count = LEAVES;
    OK(nt_tree_invalidate(tree, stage.box.id, NT_INVALIDATE_LAYOUT));
    publish(&stage, NT_DAMAGE_LAYOUT, 1 + LEAVES);
    uint32_t nine[NT_DAMAGE_RECTS + 1];
    for (size_t i = 0; i <= NT_DAMAGE_RECTS; ++i) nine[i] = stage.leaves[3 + i].id.slot;
    const uint64_t painted = tree->render.nodes_painted;
    OK(nt_render_record_cpu(tree, shown, screen, nine, NT_DAMAGE_RECTS + 1));
    CHECK(nt_render_execute_cpu(tree, shown, shown->list.bytes, shown->list.length, &replan) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(tree->render.nodes_painted == painted && before.partial == tree->render.partial && !replan);
    /* A well-formed list of some nodes is run; and one that names a node whose last paint cannot be repeated asks
     * for the tree to be painted instead, without painting. */
    OK(nt_render_record_cpu(tree, shown, screen, nine, NT_DAMAGE_RECTS));
    OK(nt_render_execute_cpu(tree, shown, shown->list.bytes, shown->list.length, &replan));
    CHECK(tree->render.nodes_painted == painted + NT_DAMAGE_RECTS && !replan);
    shown->placements[nine[0]].marks |= NT_PAINT_ENTANGLED;
    OK(nt_render_execute_cpu(tree, shown, shown->list.bytes, shown->list.length, &replan));
    CHECK(tree->render.nodes_painted == painted + NT_DAMAGE_RECTS && replan);
    check_fresh(&stage);
    finish(&stage);
}

int main(void)
{
    one_changed_cell_paints_one_node();
    what_a_node_paints_decides();
    for (Trail trail = TRAIL_PROJECTED; trail < TRAILS; ++trail) the_frame_before_is_read_as_it_was(trail);
    every_reason_is_counted();
    a_failed_paint_changes_nothing();
    for (Reach reach = REACHES_CELLS; reach < REACHES; ++reach) a_paint_may_reach_beyond_its_node(reach);
    a_failure_alone_is_not_the_last_word();
    a_paint_cannot_resize_the_frame();
    malformed_lists_are_refused();
    puts("One changed cell paints one node in the shown frame; every other publish says why it painted the tree.");
    return 0;
}
