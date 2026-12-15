/* Paint views: leaves that run one paint capability over their cells. */
#include <nocturne/paint_view.h>
#include <nocturne/text_transition.h>
#include <nocturne/text_layout.h>

#include "controls_internal.h"
#include "heap_internal.h"
#include "text_effect_internal.h"

#include <math.h>
#include <string.h>

/* ---- shared leaf plumbing ---- */

static NtResult measure_leaf(NtCellSize preferred, NtMeasureContext *context, NtConstraints bounds, NtCellSize *out)
{
    if (nt_measure_child_count(context)) return NT_RESULT_INVALID_ARGUMENT;
    *out = nt_control_fit(preferred, bounds);
    if (bounds.columns.bounded) out->columns = bounds.columns.max;
    if (bounds.rows.bounded) out->rows = bounds.rows.max;
    return NT_RESULT_OK;
}

static void cadence(NtUpdateInfo info, NtTimeUs every, NtUpdateReply *reply)
{
    if (!every || info.motion != NT_MOTION_FULL) return;
    reply->invalidate = NT_INVALIDATE_PAINT;
    const NtTimeUs wait = every - info.now % every;
    if (wait <= UINT64_MAX - info.now) reply->next = (NtDeadline){.scheduled = true, .at = info.now + wait};
}

static NtResult mount_leaf(NtTree *tree, NtNodeId parent, NtMountOptions mount, const NtComponentOps *ops, void *state,
                           void (*dispose)(void *), NtNodeId *out)
{
    const NtResult result = nt_tree_mount(tree, parent, ops, state, mount, out);
    if (result != NT_RESULT_OK) dispose(state);
    return result;
}

/* ---- text effect ---- */

typedef struct TextView {
    NtAllocator allocator;
    NtTextEffectViewOptions options;
    char *text;
    NtTextPaintSpan *spans;
    NtByteView *alphabet;
    char *alphabet_bytes;
    bool over_known;            /* When nothing in it moves any more is known: over after its start. */
    NtTimeUs over;
} TextView;

static void text_release(TextView *v)
{
    nt_heap_free(&v->allocator, v->text);
    nt_heap_free(&v->allocator, v->spans);
    nt_heap_free(&v->allocator, v->alphabet);
    nt_heap_free(&v->allocator, v->alphabet_bytes);
}

static void dispose_text(void *value)
{
    TextView *v = value;
    const NtAllocator a = v->allocator;
    text_release(v);
    nt_heap_free(&a, v);
}

/* How long after its start the last cluster settles, trails and all. */
static NtResult text_over(const TextView *v, NtTimeUs *out)
{
    const NtAllocator *allocator = &v->allocator;
    const NtTextTrails trails = v->options.effect.trails;
    NtTextLayout *layout;
    NtResult r = nt_text_layout_create_borrowed(nt_allocator_arg(allocator), v->options.text, &v->options.layout, &layout);
    if (r) return r;
    EffectWork work;
    r = nt_text_effect_prepare(allocator, layout, &v->options.effect, &work);
    NtTimeUs last = work.last_end;
    nt_text_effect_release(allocator, &work);
    nt_text_layout_destroy(layout);
    if (r) return r;
    if (last && trails.mode == NT_TEXT_TRAIL_HISTORY && trails.count && trails.decay > 0) {
        if (trails.spacing_us > (UINT64_MAX - last) / trails.count) return NT_RESULT_OUT_OF_RANGE;
        last += trails.count * trails.spacing_us;
    }
    *out = last;
    return NT_RESULT_OK;
}

/* Copy everything the options borrow except callbacks and contexts. */
static NtResult text_copy(const NtAllocator *allocator, const NtTextEffectViewOptions *o, TextView *v)
{
    if ((!o->text.data && o->text.count) || (o->paint.count && !o->paint.spans) ||
        (o->effect.glyphs.count && !o->effect.glyphs.alphabet)) return NT_RESULT_INVALID_ARGUMENT;
    *v = (TextView){.allocator = *allocator, .options = *o};
    size_t bytes = 0;
    for (size_t i = 0; i < o->effect.glyphs.count; i++) {
        if (!o->effect.glyphs.alphabet[i].data && o->effect.glyphs.alphabet[i].count) return NT_RESULT_INVALID_ARGUMENT;
        bytes += o->effect.glyphs.alphabet[i].count;
    }
    v->text = nt_heap_alloc(allocator, o->text.count + 1);
    if (o->paint.count) v->spans = nt_heap_alloc(allocator, o->paint.count * sizeof *v->spans);
    if (o->effect.glyphs.count) {
        v->alphabet = nt_heap_alloc(allocator, o->effect.glyphs.count * sizeof *v->alphabet);
        v->alphabet_bytes = nt_heap_alloc(allocator, bytes + 1);
    }
    if (!v->text || (o->paint.count && !v->spans) || (o->effect.glyphs.count && (!v->alphabet || !v->alphabet_bytes))) {
        text_release(v);
        return NT_RESULT_ALLOCATION_FAILED;
    }
    if (o->text.count) memcpy(v->text, o->text.data, o->text.count);
    v->options.text = (NtByteView){v->text, o->text.count};
    if (o->paint.count) memcpy(v->spans, o->paint.spans, o->paint.count * sizeof *v->spans);
    v->options.paint.spans = v->spans;
    size_t at = 0;
    for (size_t i = 0; i < o->effect.glyphs.count; i++) {
        const NtByteView g = o->effect.glyphs.alphabet[i];
        if (g.count) memcpy(v->alphabet_bytes + at, g.data, g.count);
        v->alphabet[i] = (NtByteView){v->alphabet_bytes + at, g.count};
        at += g.count;
    }
    v->options.effect.glyphs.alphabet = v->alphabet;
    if (!v->options.layout.tab_stop) v->options.layout.tab_stop = 4;
    if (v->options.done_us) return NT_RESULT_OK;
    /* Text that is given no end is drawn until its last cluster has settled, which for text without an effect is at once.
     * A transform of settled clusters can go on for ever; the stock transitions' leaves them as they are. What cannot be
     * prepared is refused when it is drawn. */
    const NtTextEffect *e = &v->options.effect;
    const bool endless = e->transform && e->transform_all &&
                         !(e->transform == nt_text_transition_transform && e->schedule_hook == nt_text_transition_schedule);
    const NtResult r = text_over(v, &v->over);
    if (r == NT_RESULT_ALLOCATION_FAILED) text_release(v);
    v->over_known = r == NT_RESULT_OK && !endless;
    return r == NT_RESULT_ALLOCATION_FAILED ? r : NT_RESULT_OK;
}

static NtResult measure_text(const void *value, NtMeasureContext *context, NtConstraints bounds, NtCellSize *out)
{
    return measure_leaf(((const TextView *)value)->options.preferred, context, bounds, out);
}

static NtResult update_text(void *value, NtUpdateInfo info, NtUpdateReply *reply)
{
    const TextView *v = value;
    const NtTimeUs done = v->options.done_us, start = v->options.start_us;
    const NtTimeUs since = info.now > start ? info.now - start : 0;
    if (v->over_known && info.now < start) {
        /* It stands as it begins until then. */
        reply->invalidate = NT_INVALIDATE_PAINT;
        if (v->over && info.motion == NT_MOTION_FULL) reply->next = (NtDeadline){.scheduled = true, .at = start};
        return NT_RESULT_OK;
    }
    const bool moves = v->over_known ? since < v->over : !done || since <= done;
    if (moves) cadence(info, v->options.frame_us ? v->options.frame_us : 16000, reply);
    else reply->invalidate = NT_INVALIDATE_PAINT;
    return NT_RESULT_OK;
}

static NtResult paint_text(const void *value, NtPaintContext *paint, NtCellSize assigned)
{
    (void)assigned;
    const TextView *v = value;
    NtTextLayout *layout;
    NtResult r = nt_text_layout_create_borrowed(nt_allocator_arg(&v->allocator), v->options.text, &v->options.layout, &layout);
    if (r) return r;
    const NtTimeUs now = nt_paint_time(paint);
    NtTextPaintOptions options = v->options.paint;
    options.elapsed_us = now > v->options.start_us ? now - v->options.start_us : 0;
    options.motion = nt_paint_motion(paint);
    r = nt_paint_text_effect(paint, v->options.position, layout, &options, &v->options.effect);
    nt_text_layout_destroy(layout);
    return r;
}

static const NtComponentOps text_ops = {.measure = measure_text, .layout = nt_control_leaf, .update = update_text, .paint = paint_text, .event = NULL, .dispose = dispose_text};

NtResult nt_text_effect_view_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                                   const NtTextEffectViewOptions *options, NtNodeId *out)
{
    NtResult r = nt_control_validate_mount(tree, parent, out);
    if (r != NT_RESULT_OK) return r;
    if (!options) return NT_RESULT_INVALID_ARGUMENT;
    tree->busy = true;
    TextView *v = nt_heap_alloc(&tree->allocator, sizeof *v);
    r = v ? text_copy(&tree->allocator, options, v) : NT_RESULT_ALLOCATION_FAILED;
    tree->busy = false;
    if (r) { nt_heap_free(&tree->allocator, v); return r; }
    return mount_leaf(tree, parent, mount, &text_ops, v, dispose_text, out);
}

NtResult nt_text_effect_view_ends_(const NtTree *tree, NtNodeId node, NtTimeUs *out)
{
    void *state;
    NtResult r = nt_control_lookup(tree, node, &text_ops, &state);
    if (r) return r;
    const TextView *v = state;
    NtTimeUs last;
    if ((r = text_over(v, &last))) return r;
    if (last > UINT64_MAX - v->options.start_us) return NT_RESULT_OUT_OF_RANGE;
    *out = v->options.start_us + last;
    return NT_RESULT_OK;
}

NtResult nt_text_effect_view_set(NtTree *tree, NtNodeId node, const NtTextEffectViewOptions *options)
{
    if (!tree || !options) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    void *state;
    NtResult r = nt_control_lookup(tree, node, &text_ops, &state);
    if (r) return r;
    TextView *v = state, next;
    tree->busy = true;
    r = text_copy(&v->allocator, options, &next);
    tree->busy = false;
    if (r) return r;
    text_release(v);
    *v = next;
    nt_tree_dirty(tree, NT_INVALIDATE_LAYOUT);
    return NT_RESULT_OK;
}

/* ---- shade ---- */

typedef struct ShadeView { NtAllocator allocator; NtShadeViewOptions options; } ShadeView;

static void dispose_shade(void *value)
{
    ShadeView *v = value;
    const NtAllocator a = v->allocator;
    nt_heap_free(&a, v);
}

static NtResult measure_shade(const void *value, NtMeasureContext *context, NtConstraints bounds, NtCellSize *out)
{
    return measure_leaf(((const ShadeView *)value)->options.preferred, context, bounds, out);
}

static NtResult update_shade(void *value, NtUpdateInfo info, NtUpdateReply *reply)
{
    cadence(info, ((const ShadeView *)value)->options.repaint_us, reply);
    return NT_RESULT_OK;
}

static NtResult paint_shade(const void *value, NtPaintContext *paint, NtCellSize assigned)
{
    const ShadeView *v = value;
    const NtCellRect region = v->options.region.size.columns && v->options.region.size.rows ? v->options.region :
                              (NtCellRect){{0, 0}, assigned};
    if (v->options.shade) return nt_paint_shade(paint, region, v->options.shade, v->options.context);
    return nt_paint_shade(paint, region, nt_shade_subcells, (void *)&v->options.subcells);
}

static const NtComponentOps shade_ops = {.measure = measure_shade, .layout = nt_control_leaf, .update = update_shade, .paint = paint_shade, .event = NULL, .dispose = dispose_shade};

static bool shade_valid(const NtShadeViewOptions *o) { return o && (o->shade || o->subcells.sample); }

NtResult nt_shade_view_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount, const NtShadeViewOptions *options,
                             NtNodeId *out)
{
    NtResult r = nt_control_validate_mount(tree, parent, out);
    if (r != NT_RESULT_OK) return r;
    if (!shade_valid(options)) return NT_RESULT_INVALID_ARGUMENT;
    tree->busy = true;
    ShadeView *v = nt_heap_alloc(&tree->allocator, sizeof *v);
    tree->busy = false;
    if (!v) return NT_RESULT_ALLOCATION_FAILED;
    *v = (ShadeView){tree->allocator, *options};
    return mount_leaf(tree, parent, mount, &shade_ops, v, dispose_shade, out);
}

NtResult nt_shade_view_set(NtTree *tree, NtNodeId node, const NtShadeViewOptions *options)
{
    if (!tree || !shade_valid(options)) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    void *state;
    const NtResult r = nt_control_lookup(tree, node, &shade_ops, &state);
    if (r) return r;
    ((ShadeView *)state)->options = *options;
    nt_tree_dirty(tree, NT_INVALIDATE_LAYOUT);
    return NT_RESULT_OK;
}

/* ---- panel meshes ---- */

typedef struct MeshView { NtAllocator allocator; NtMeshViewOptions options; NtPanelMesh *meshes; } MeshView;

static void dispose_mesh(void *value)
{
    MeshView *v = value;
    const NtAllocator a = v->allocator;
    nt_heap_free(&a, v->meshes);
    nt_heap_free(&a, v);
}

static NtResult measure_mesh(const void *value, NtMeasureContext *context, NtConstraints bounds, NtCellSize *out)
{
    return measure_leaf(((const MeshView *)value)->options.preferred, context, bounds, out);
}

static NtResult update_mesh(void *value, NtUpdateInfo info, NtUpdateReply *reply)
{
    cadence(info, ((const MeshView *)value)->options.repaint_us, reply);
    return NT_RESULT_OK;
}

static NtResult paint_mesh(const void *value, NtPaintContext *paint, NtCellSize assigned)
{
    const MeshView *v = value;
    if (!v->options.count) return NT_RESULT_OK;
    if (!v->options.depth) return nt_paint_project_meshes(paint, v->meshes, v->options.count, NULL);
    const size_t cells = (size_t)assigned.columns * assigned.rows;
    double *values = cells ? nt_heap_alloc(&v->allocator, cells * sizeof *values) : NULL;
    if (cells && !values) return NT_RESULT_ALLOCATION_FAILED;
    for (size_t i = 0; i < cells; i++) values[i] = INFINITY;
    NtMeshDepth depth = {.values = values, .count = cells, .tolerance = v->options.depth_tolerance};
    const NtResult r = nt_paint_project_meshes(paint, v->meshes, v->options.count, &depth);
    nt_heap_free(&v->allocator, values);
    return r;
}

static const NtComponentOps mesh_ops = {.measure = measure_mesh, .layout = nt_control_leaf, .update = update_mesh, .paint = paint_mesh, .event = NULL, .dispose = dispose_mesh};

static NtResult mesh_copy(const NtAllocator *allocator, const NtMeshViewOptions *o, MeshView *v)
{
    if (!o || (o->count && !o->meshes)) return NT_RESULT_INVALID_ARGUMENT;
    *v = (MeshView){*allocator, *o, NULL};
    if (o->count && !(v->meshes = nt_heap_alloc(allocator, o->count * sizeof *v->meshes))) return NT_RESULT_ALLOCATION_FAILED;
    if (o->count) memcpy(v->meshes, o->meshes, o->count * sizeof *v->meshes);
    v->options.meshes = v->meshes;
    return NT_RESULT_OK;
}

NtResult nt_mesh_view_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount, const NtMeshViewOptions *options,
                            NtNodeId *out)
{
    NtResult r = nt_control_validate_mount(tree, parent, out);
    if (r != NT_RESULT_OK) return r;
    tree->busy = true;
    MeshView *v = nt_heap_alloc(&tree->allocator, sizeof *v);
    r = v ? mesh_copy(&tree->allocator, options, v) : NT_RESULT_ALLOCATION_FAILED;
    tree->busy = false;
    if (r) { nt_heap_free(&tree->allocator, v); return r; }
    return mount_leaf(tree, parent, mount, &mesh_ops, v, dispose_mesh, out);
}

NtResult nt_mesh_view_set(NtTree *tree, NtNodeId node, const NtMeshViewOptions *options)
{
    if (!tree) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    void *state;
    NtResult r = nt_control_lookup(tree, node, &mesh_ops, &state);
    if (r) return r;
    MeshView *v = state, next;
    tree->busy = true;
    r = mesh_copy(&v->allocator, options, &next);
    tree->busy = false;
    if (r) return r;
    nt_heap_free(&v->allocator, v->meshes);
    *v = next;
    nt_tree_dirty(tree, NT_INVALIDATE_LAYOUT);
    return NT_RESULT_OK;
}
