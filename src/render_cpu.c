#include "component_internal.h"
#include "frame_internal.h"
#include "render_wire.h"

#include <string.h>

NT_DECLARE_ALIGNMENT(FrameCell);

/* The background owner put, while a node is painted again alone, on the cells that held its background. The node
 * has to write each of them again: one that is left over has lost the background that lay beneath it. */
#define REPAINT_PENDING UINT64_MAX

static uint32_t next_paint(const NtSnapshot *snapshot, uint32_t slot)
{
    const NtPlacement *placements = snapshot->placements;
    if (placements[slot].paint_first != NT_NO_SLOT) return placements[slot].paint_first;
    while (placements[slot].parent.tree && placements[slot].paint_next == NT_NO_SLOT)
        slot = placements[slot].parent.slot;
    return placements[slot].paint_next;
}

static bool empty(NtCellRect rect)
{
    return !rect.size.columns || !rect.size.rows;
}

/* The part of a clip the frame holds. */
static NtCellRect within(NtCellRect clip, NtCellSize size)
{
    const int64_t left = clip.origin.x < 0 ? 0 : clip.origin.x, top = clip.origin.y < 0 ? 0 : clip.origin.y;
    int64_t right = (int64_t)clip.origin.x + clip.size.columns, bottom = (int64_t)clip.origin.y + clip.size.rows;
    if (right > size.columns) right = size.columns;
    if (bottom > size.rows) bottom = size.rows;
    if (right <= left || bottom <= top) return (NtCellRect){0};
    return (NtCellRect){{(int32_t)left, (int32_t)top}, {(uint32_t)(right - left), (uint32_t)(bottom - top)}};
}

NtCellRect nt_render_clip(const NtPlacement *place, NtCellSize size)
{
    return within(place->surface.clip, size);
}

static bool overlap(NtCellRect a, NtCellRect b)
{
    return !empty(a) && !empty(b) && a.origin.x < b.origin.x + (int64_t)b.size.columns &&
           b.origin.x < a.origin.x + (int64_t)a.size.columns && a.origin.y < b.origin.y + (int64_t)b.size.rows &&
           b.origin.y < a.origin.y + (int64_t)a.size.rows;
}

/* A node's clip and one column to each side: removing a wide glyph at the clip's edge clears its other half. */
static NtCellRect kept(NtCellRect clip, NtCellSize size)
{
    if (empty(clip)) return clip;
    if (clip.origin.x > 0) { --clip.origin.x; ++clip.size.columns; }
    if ((uint32_t)clip.origin.x + clip.size.columns < size.columns) ++clip.size.columns;
    return clip;
}

NtDamageReason nt_render_plan(const NtTree *tree, NtCellSize size, uint32_t slots[NT_DAMAGE_RECTS], size_t *count)
{
    const NtSnapshot *shown = &tree->committed;
    *count = 0;
    if (!shown->frame) return NT_DAMAGE_FIRST;
    if (shown->frame->size.columns != size.columns || shown->frame->size.rows != size.rows) return NT_DAMAGE_RESIZE;
    if (tree->dirty == NT_INVALIDATE_LAYOUT) return NT_DAMAGE_LAYOUT;
    if (tree->post_process) return NT_DAMAGE_POST_PROCESS;
    if (tree->motion != tree->published_motion) return NT_DAMAGE_MOTION;
    if (tree->dirty == NT_INVALIDATE_NONE) return NT_DAMAGE_EXPLICIT;
    if (tree->dirty_whole) return NT_DAMAGE_UNNAMED;
    if (!shown->placements || shown->slots != tree->slots) return NT_DAMAGE_LAYOUT;
    /* In paint order: the invalidated nodes; those that read a time that has since moved; and, where a stock component
     * named itself, those that may draw from what changed with it. */
    const bool later = tree->watermark != tree->published_at;
    NtDamageReason reason = NT_DAMAGE_NONE;
    for (size_t i = 0; i < shown->count; ++i) {
        const uint32_t slot = shown->order[i].slot;
        const NtPlacement *place = &shown->placements[slot];
        const NtCellRect clip = within(place->surface.clip, size);
        /* A node painted after an invalidated one, and over it or from what the frame held, would differ too. */
        if (*count && place->marks & NT_PAINT_READ_FRAME) reason = NT_DAMAGE_OVERLAP;
        for (size_t k = 0; k < *count; ++k)
            if (overlap(clip, within(shown->placements[slots[k]].surface.clip, size))) reason = NT_DAMAGE_OVERLAP;
        const NtNode *node = &tree->nodes[slot];
        if (!node->dirty && !(later && place->marks & NT_PAINT_READ_TIME) &&
            !(tree->dirty_stock && (!node->closed || node->hooked))) continue;
        if (node->hooked) return NT_DAMAGE_HOOK;
        if (place->marks & NT_PAINT_ENTANGLED || place->surface.masked) return NT_DAMAGE_BENEATH;
        if (*count == NT_DAMAGE_RECTS) return NT_DAMAGE_MANY;
        slots[(*count)++] = slot;
    }
    return reason;
}

NtResult nt_render_record_cpu(const NtTree *tree, NtSnapshot *candidate, NtCellSize size,
                              const uint32_t *slots, size_t count)
{
    if (candidate->slots > (UINT32_MAX - NT_LIST_HEADER) / NT_LIST_NODE_BYTES)
        return NT_RESULT_OUT_OF_RANGE;
    const size_t capacity = NT_LIST_HEADER + candidate->slots * NT_LIST_NODE_BYTES;
    NtRenderList *list = &candidate->list;
    if (capacity > list->capacity) {
        unsigned char *buffer = nt_allocate(&tree->allocator, capacity, 8);
        if (!buffer) return NT_RESULT_ALLOCATION_FAILED;
        nt_release(&tree->allocator, list->bytes, list->capacity, 8);
        list->capacity = capacity;
        list->bytes = buffer;
    }
    unsigned char *header = list->bytes;
    const uint64_t generation = tree->render.publishes + 1;
    uint32_t written = 0, slot = slots ? NT_NO_SLOT : tree->root;
    for (;;) {
        if (slots && written < count) slot = slots[written];
        if (slot == NT_NO_SLOT || (slots && written == count)) break;
        unsigned char *cmd = header + NT_LIST_HEADER + (size_t)written * NT_LIST_NODE_BYTES;
        nt_wire_put32(cmd, NT_LIST_PAINT_NODE | NT_LIST_NODE_BYTES << 16);
        nt_wire_put32(cmd + 4, slot);
        nt_wire_put32(cmd + 8, candidate->placements[slot].id.generation);
        nt_wire_put32(cmd + 12, 0);
        ++written;
        if (!slots) slot = next_paint(candidate, slot);
    }
    list->length = NT_LIST_HEADER + (size_t)written * NT_LIST_NODE_BYTES;
    nt_wire_header(header, generation, size, written, (uint32_t)list->length, 0);
    if (slots) nt_wire_put32(header + 24, nt_wire_get32(header + 24) | (uint32_t)NT_LIST_SOME << 16);
    return NT_RESULT_OK;
}

/* One node's paint with the frame watching what it does. The placement's marks are the result. The frame the tree
 * shows is watched with it: a node may draw from that one too, and then cannot be painted alone in it. */
static NtResult paint_watched(NtTree *tree, NtSnapshot *snapshot, NtPlacement *place)
{
    NtFrame *frame = snapshot->frame;
    NtPaintWatch watch = {.owner = nt_node_owner(place->id), .clip = within(place->surface.clip, frame->size),
                          .alone = snapshot == &tree->committed};
    const bool read = tree->painting_read_time;
    tree->painting_read_time = false;
    NtFrame *shown = tree->committed.frame;
    frame->watch = &watch;
    if (shown) shown->watch = &watch;
    ++tree->render.nodes_painted;
    const NtResult result = nt_render_paint_node(tree, place);
    frame->watch = NULL;
    if (shown) shown->watch = NULL;
    place->marks = (uint8_t)(watch.marks | (tree->painting_read_time ? NT_PAINT_READ_TIME : 0));
    tree->painting_read_time = tree->painting_read_time || read;
    return result;
}

typedef struct Repaint {
    uint32_t slot;
    NtCellRect clip, kept;      /* The node's clip in the frame, and the cells set aside for it. */
    NtPlacement painted;        /* The placement the node painted into: the shown one, with what this paint made. */
    bool done;
} Repaint;

static size_t area(NtCellRect rect)
{
    return (size_t)rect.size.columns * rect.size.rows;
}

/* Put the cells of every listed node back as they were, and release what their new paints made. */
static void undo(NtTree *tree, NtFrame *frame, Repaint *nodes, uint32_t count)
{
    const FrameCell *saved = tree->saved;
    for (uint32_t k = 0; k < count; ++k) {
        const NtCellRect rect = nodes[k].kept;
        for (uint32_t y = 0; y < rect.size.rows; ++y)
            for (uint32_t x = 0; x < rect.size.columns; ++x)
                nt_frame_restore_cell(frame, nt_frame_index(frame, (NtCellPoint){rect.origin.x + (int32_t)x,
                                      rect.origin.y + (int32_t)y}), saved++);
        if (nodes[k].done && nodes[k].painted.dispose_paint_data)
            nodes[k].painted.dispose_paint_data(nodes[k].painted.paint_data);
    }
}

/* Paint the listed nodes again in the frame the tree shows. Each is painted alone: its own glyphs are taken out,
 * its own backgrounds are marked to be written again, and it paints over what lies beneath it, which is still in
 * the frame. Its cells are set aside first, so that a paint that fails, or does what cannot be followed, leaves
 * the frame as it was. */
static NtResult repaint(NtTree *tree, NtSnapshot *shown, const unsigned char *cmd, uint32_t count, bool *replan)
{
    NtFrame *frame = shown->frame;
    Repaint nodes[NT_DAMAGE_RECTS];
    size_t cells = 0;
    for (uint32_t k = 0; k < count; ++k) {
        const uint32_t slot = nt_wire_get32(cmd + (size_t)k * NT_LIST_NODE_BYTES + 4);
        const NtPlacement *place = &shown->placements[slot];
        nodes[k] = (Repaint){.slot = slot, .clip = within(place->surface.clip, frame->size)};
        nodes[k].kept = kept(nodes[k].clip, frame->size);
        cells += area(nodes[k].kept);
        /* What the node did when it was last painted decides whether it can be painted alone at all. */
        if (tree->nodes[slot].hooked || place->marks & NT_PAINT_ENTANGLED || place->surface.masked) {
            *replan = true;
            return NT_RESULT_OK;
        }
    }
    if (cells > tree->saved_capacity) {
        if (cells > SIZE_MAX / sizeof(FrameCell)) return NT_RESULT_OUT_OF_RANGE;
        FrameCell *buffer = nt_allocate(&tree->allocator, cells * sizeof(FrameCell), NT_ALIGNMENT(FrameCell));
        if (!buffer) return NT_RESULT_ALLOCATION_FAILED;
        nt_release(&tree->allocator, tree->saved, tree->saved_capacity * sizeof(FrameCell), NT_ALIGNMENT(FrameCell));
        tree->saved = buffer;
        tree->saved_capacity = cells;
    }
    FrameCell *saved = tree->saved;
    NtResult result = NT_RESULT_OK;
    for (uint32_t k = 0; k < count && result == NT_RESULT_OK; ++k) {
        const NtCellRect rect = nodes[k].kept;
        for (uint32_t y = 0; y < rect.size.rows && result == NT_RESULT_OK; ++y)
            for (uint32_t x = 0; x < rect.size.columns && result == NT_RESULT_OK; ++x) {
                result = nt_frame_save_cell(frame, nt_frame_index(frame, (NtCellPoint){rect.origin.x + (int32_t)x,
                                            rect.origin.y + (int32_t)y}), saved);
                if (result == NT_RESULT_OK) ++saved;
            }
    }
    if (result != NT_RESULT_OK) {
        while (saved != tree->saved) nt_frame_drop_cell(frame, --saved);
        return result;
    }
    tree->render.cells_saved += cells;

    for (uint32_t k = 0; k < count && result == NT_RESULT_OK && !*replan; ++k) {
        Repaint *node = &nodes[k];
        const NtPlacement *place = &shown->placements[node->slot];
        const NtOwnerToken owner = nt_node_owner(place->id);
        const NtCellRect clip = node->clip;
        for (uint32_t y = 0; y < clip.size.rows; ++y)
            for (uint32_t x = 0; x < clip.size.columns; ++x) {
                const size_t index = nt_frame_index(frame, (NtCellPoint){clip.origin.x + (int32_t)x,
                                                                         clip.origin.y + (int32_t)y});
                FrameCell *cell = &frame->cells[index];
                if (cell->columns && cell->glyph_owner == owner) nt_frame_remove_glyph(frame, index, true);
                if (cell->background.owner == owner) cell->background = (NtCellBackground){.owner = REPAINT_PENDING};
            }
        /* The node paints into a copy of its placement, so that what it attached to the shown one stays readable
         * while it paints, as it does when the whole tree is painted into a new snapshot. */
        node->painted = *place;
        node->painted.paint_data = NULL;
        node->painted.dispose_paint_data = NULL;
        node->done = true;
        result = paint_watched(tree, shown, &node->painted);
        if (node->painted.marks & NT_PAINT_ENTANGLED) {
            /* Also when it failed: it may have read a frame without its own cells, so the tree's paint decides. */
            *replan = true;
            result = NT_RESULT_OK;
        }
        if (result != NT_RESULT_OK) break;
        for (uint32_t y = 0; y < clip.size.rows && !*replan; ++y)
            for (uint32_t x = 0; x < clip.size.columns && !*replan; ++x)
                *replan = frame->cells[nt_frame_index(frame, (NtCellPoint){clip.origin.x + (int32_t)x,
                                       clip.origin.y + (int32_t)y})].background.owner == REPAINT_PENDING;
    }
    if (result != NT_RESULT_OK || *replan) {
        undo(tree, frame, nodes, count);
        return result;
    }
    for (saved = tree->saved; cells; --cells) nt_frame_drop_cell(frame, saved++);
    for (uint32_t k = 0; k < count; ++k) {
        NtPlacement *place = &shown->placements[nodes[k].slot];
        if (place->dispose_paint_data) place->dispose_paint_data(place->paint_data);
        *place = nodes[k].painted;
    }
    return NT_RESULT_OK;
}

void nt_render_discard(NtTree *tree)
{
    nt_release(&tree->allocator, tree->saved, tree->saved_capacity * sizeof(FrameCell), NT_ALIGNMENT(FrameCell));
    tree->saved = NULL;
    tree->saved_capacity = 0;
}

NtResult nt_render_execute_cpu(NtTree *tree, NtSnapshot *candidate,
                               const unsigned char *bytes, size_t length, bool *replan)
{
    if (!tree || !candidate || !bytes || length < NT_LIST_HEADER || memcmp(bytes, "NTRL", 4))
        return NT_RESULT_INVALID_ARGUMENT;
    if (nt_wire_get32(bytes + 4) != NT_RENDER_LIST_VERSION) return NT_RESULT_UNSUPPORTED_CAPABILITY;
    const uint32_t count = nt_wire_get32(bytes + 28);
    const uint64_t generation = (uint64_t)nt_wire_get32(bytes + 12) << 32 | nt_wire_get32(bytes + 8);
    const NtCellSize size = nt_frame_size(candidate->frame);
    const uint32_t words = nt_wire_get32(bytes + 24), flags = words >> 16;
    if (generation != tree->render.publishes + 1 || nt_wire_get32(bytes + 16) != size.columns ||
        nt_wire_get32(bytes + 20) != size.rows || (words & 0xffff) != (4u | 8u << 8) || flags > NT_LIST_SOME ||
        nt_wire_get32(bytes + 32) != length || nt_wire_get32(bytes + 36) || count > candidate->slots ||
        (uint64_t)count * NT_LIST_NODE_BYTES != length - NT_LIST_HEADER)
        return NT_RESULT_INVALID_ARGUMENT;
    /* A list of every node paints into a snapshot nothing has painted yet. A list of some paints into the
     * snapshot the tree shows, and names no more nodes than a damage record holds. */
    const bool some = flags == NT_LIST_SOME;
    if (some ? candidate != &tree->committed || count > NT_DAMAGE_RECTS || !replan : candidate->count != 0)
        return NT_RESULT_INVALID_ARGUMENT;

    /* Validate the complete list before invoking any application callback. */
    uint32_t expected = tree->root;
    size_t at = 0;
    const unsigned char *cmd = bytes + NT_LIST_HEADER;
    for (uint32_t i = 0; i < count; ++i, cmd += NT_LIST_NODE_BYTES) {
        const uint32_t tag = nt_wire_get32(cmd), slot = nt_wire_get32(cmd + 4);
        if ((tag & 0xffff) != NT_LIST_PAINT_NODE) return NT_RESULT_UNSUPPORTED_CAPABILITY;
        if (tag >> 16 != NT_LIST_NODE_BYTES || nt_wire_get32(cmd + 12)) return NT_RESULT_INVALID_ARGUMENT;
        if (some) {
            /* Each named node is one the snapshot painted, later in its paint order than the one before. */
            while (at < candidate->count && candidate->order[at].slot != slot) ++at;
            if (at++ >= candidate->count) return NT_RESULT_INVALID_ARGUMENT;
        } else {
            if (expected == NT_NO_SLOT || slot != expected) return NT_RESULT_INVALID_ARGUMENT;
            expected = next_paint(candidate, expected);
        }
        if (nt_wire_get32(cmd + 8) != candidate->placements[slot].id.generation) return NT_RESULT_INVALID_ARGUMENT;
    }
    cmd = bytes + NT_LIST_HEADER;
    if (some) return repaint(tree, candidate, cmd, count, replan);
    if (expected != NT_NO_SLOT) return NT_RESULT_INVALID_ARGUMENT;
    for (uint32_t i = 0; i < count; ++i, cmd += NT_LIST_NODE_BYTES) {
        const uint32_t slot = nt_wire_get32(cmd + 4);
        const NtResult result = paint_watched(tree, candidate, &candidate->placements[slot]);
        if (result != NT_RESULT_OK) return result;
        candidate->order[candidate->count++].slot = slot;
    }
    return NT_RESULT_OK;
}
