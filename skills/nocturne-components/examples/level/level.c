/* A custom component: a vertical level gauge.
 *
 * It measures, paints a half-block fill coloured by height from its state,
 * takes keys and a press, emits a typed intent for a user action, eases a
 * change on caller time with explicit deadlines, settles under reduced
 * motion, exposes its state as typed properties and frees what it owns in
 * dispose. Every SDK call it makes is public. */
#include "level.h"

#include <nocturne/canvas.h>
#include <nocturne/color.h>
#include <nocturne/text_layout.h>
#include <nocturne/animation.h>

#include <stdlib.h>
#include <string.h>

enum { LEVEL_FRAME_US = 16000, LEVEL_IDLE_US = 100000, LEVEL_EASE_US = 300000 };
static const NtRgba stock_ink = {0x69, 0xa9, 0xa5, 255}, stock_empty = {0x19, 0x1a, 0x2a, 255};

typedef struct Caption { char *bytes; size_t size; NtTextLayout *layout; } Caption;

typedef struct Level {
    double shown, to, aim, from;   /* drawn value, target, target of the running ease, its start value */
    NtTimeUs start, ease_us;
    bool running, focused;
    NtMotionPolicy motion;         /* as of the last update */
    NtRgba ink, empty;
    Caption caption;
    NtTree *tree;
    NtNodeId node;
} Level;

/* ---- the caption: laid out once, outside paint, by the SDK's text layout ---- */

static void caption_free(Caption *caption)
{
    if (caption->layout) nt_text_layout_destroy(caption->layout);
    free(caption->bytes);
    *caption = (Caption){NULL, 0, NULL};
}

static NtResult caption_make(NtByteView text, Caption *out)
{
    Caption caption = {NULL, 0, NULL};
    if (text.count) {
        const NtTextLayoutOptions options = {.width = {NT_WIDTH_ONE, NT_WIDTH_TWO}, .wrap = NT_WRAP_NONE, .tab_stop = 4};
        if (!text.data) return NT_RESULT_INVALID_ARGUMENT;
        if (!(caption.bytes = malloc(text.count))) return NT_RESULT_ALLOCATION_FAILED;
        memcpy(caption.bytes, text.data, text.count);
        caption.size = text.count;
        const NtResult result = nt_text_layout_create_borrowed(NULL, (NtByteView){caption.bytes, caption.size},
                                                               &options, &caption.layout);
        if (result != NT_RESULT_OK) { caption_free(&caption); return result; }
    }
    *out = caption;
    return NT_RESULT_OK;
}

static uint32_t caption_rows(const Level *level, uint32_t rows) { return level->caption.layout && rows > 1 ? 1 : 0; }

/* ---- the five callbacks and update ---- */

static uint32_t fit(uint32_t want, NtExtentRange range)
{
    if (range.bounded && want > range.max) want = range.max;
    return want < range.min ? range.min : want;
}

static NtResult level_measure(const void *state, NtMeasureContext *context, NtConstraints limits, NtCellSize *out)
{
    const Level *level = state;
    if (nt_measure_child_count(context)) return NT_RESULT_INVALID_ARGUMENT;   /* a leaf */
    const NtCellSize text = level->caption.layout ? nt_text_layout_size(level->caption.layout) : (NtCellSize){0, 0};
    *out = (NtCellSize){fit(text.columns > 4 ? text.columns : 4, limits.columns), fit(text.rows ? 9 : 8, limits.rows)};
    return NT_RESULT_OK;
}

static NtResult level_layout(const void *state, NtLayoutContext *context, NtCellSize assigned)
{
    (void)state;
    (void)assigned;
    return nt_layout_child_count(context) ? NT_RESULT_INVALID_ARGUMENT : NT_RESULT_OK;
}

/* Time comes from the caller. The drawn value is a function of the time an
 * ease started and the time now, so it is the same however often the host
 * ticks. A user action starts its ease at the event's time; a programmatic
 * write starts at the first update that sees it. While easing the gauge asks
 * for a tick every frame. */
static NtResult level_update(void *state, NtUpdateInfo info, NtUpdateReply *reply)
{
    Level *level = state;
    level->motion = info.motion;
    if (info.motion == NT_MOTION_REDUCED) {           /* settle and stop asking for ticks */
        if (level->shown != level->to) reply->invalidate = NT_INVALIDATE_PAINT;
        level->shown = level->aim = level->to;
        level->running = false;
        return NT_RESULT_OK;
    }
    if (level->to != level->aim) {
        level->from = level->shown;
        level->aim = level->to;
        level->start = info.now;
        level->running = true;
    }
    if (level->running) {
        const NtTimeUs elapsed = info.now > level->start ? info.now - level->start : 0;
        const double progress = (double)elapsed / (double)level->ease_us;
        double eased = 1.0;
        if (progress < 1.0 && nt_ease(NT_EASE_OUT, progress, &eased) != NT_OK) return NT_RESULT_OUT_OF_RANGE;
        level->shown = progress < 1.0 ? level->from + (level->to - level->from) * eased : level->to;
        level->running = progress < 1.0;
        reply->invalidate = NT_INVALIDATE_PAINT;
    }
    /* At this commit nothing outside update can re-arm a deadline once it is
     * cleared, so at rest the gauge keeps a slow one to notice a new target. */
    const NtTimeUs wait = level->running ? LEVEL_FRAME_US : LEVEL_IDLE_US;
    if (wait <= UINT64_MAX - info.now) reply->next = (NtDeadline){true, info.now + wait};
    return NT_RESULT_OK;
}

static NtRgba fill_colour(NtRgba empty, NtRgba ink, double height)
{
    const NtColorInterpolation oklab = {NT_COLOR_OKLAB, NT_GAMUT_CLIP, NT_HUE_SHORTER, NT_ALPHA_STRAIGHT};
    NtColor mixed;
    NtRgba out = ink;
    if (nt_color_mix(nt_color_from_rgba(empty), nt_color_from_rgba(ink), 0.45 + 0.55 * height, oklab, &mixed) == NT_RESULT_OK)
        (void)nt_color_to_rgba(mixed, NT_GAMUT_CLIP, &out);
    return out;
}

/* Paint reads state and draws; it changes nothing. Each cell is a 2 x 4
 * tile of samples reduced to a half block by the SDK. */
static NtResult level_paint(const void *state, NtPaintContext *paint, NtCellSize size)
{
    const Level *level = state;
    const NtRgba ink = level->ink.alpha ? level->ink : stock_ink, empty = level->empty.alpha ? level->empty : stock_empty;
    const uint32_t rows = size.rows - caption_rows(level, size.rows);
    const double samples = (double)rows * 4.0;
    const uint32_t filled = (uint32_t)(level->shown * samples + 0.5);
    const NtSampleOptions sampling = {NT_SAMPLE_HALF_BLOCK, NT_AVERAGE_LINEAR};
    for (uint32_t y = 0; y < rows; ++y)
        for (uint32_t x = 0; x < size.columns; ++x) {
            NtCellSamples tile;
            for (unsigned i = 0; i < 8; ++i) {
                const uint32_t height = (rows - 1 - y) * 4 + (3 - i / 2);   /* sample rows from the bottom */
                const bool lit = height < filled;
                tile.pixels[i] = (NtCanvasPixel){lit ? fill_colour(empty, ink, (height + 0.5) / samples) : empty, 0, lit, 0};
                tile.background[i] = empty;
            }
            NtSampledCell cell;
            const NtCellPoint at = {(int32_t)x, (int32_t)y};
            NtResult result = nt_cell_sample_with(&tile, sampling, &cell);
            if (result == NT_RESULT_OK)
                result = cell.glyph_size ? nt_paint_glyph(paint, at, (NtByteView){cell.glyph, cell.glyph_size}, 1, cell.style)
                                         : nt_paint_fill(paint, (NtCellRect){at, {1, 1}}, cell.style.background);
            if (result != NT_RESULT_OK) return result;
        }
    if (!caption_rows(level, size.rows)) return NT_RESULT_OK;
    /* Clusters and their column counts come from the layout: wide glyphs and
     * combining marks are the SDK's business, not this loop's. */
    const NtTextLayout *layout = level->caption.layout;
    const NtCellSize text = nt_text_layout_size(layout);
    const int32_t left = text.columns < size.columns ? (int32_t)((size.columns - text.columns) / 2) : 0;
    const NtCellStyle style = {level->focused ? ink : fill_colour(empty, ink, 0.1), {0, 0, 0, 0}};
    for (size_t i = 0; i < nt_text_layout_cluster_count(layout); ++i) {
        NtClusterView cluster;
        NtResult result = nt_text_layout_cluster(layout, i, &cluster);
        if (result == NT_RESULT_OK && cluster.position.y == 0)
            result = nt_paint_glyph(paint, (NtCellPoint){left + cluster.position.x, (int32_t)rows}, cluster.glyph,
                                    (uint8_t)cluster.columns, style);
        if (result != NT_RESULT_OK) return result;
    }
    return NT_RESULT_OK;
}

static NtResult level_event(void *state, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    Level *level = state;
    double next = level->to;
    if (nt_event_phase(context) != NT_EVENT_TARGET) return NT_RESULT_OK;
    if (event->kind == NT_EVENT_FOCUS_GAIN || event->kind == NT_EVENT_FOCUS_LOSS) {
        level->focused = event->kind == NT_EVENT_FOCUS_GAIN;
        reply->invalidate = NT_INVALIDATE_PAINT;
        return NT_RESULT_OK;
    }
    if (event->kind == NT_EVENT_KEY && event->data.key.state != NT_KEY_RELEASE) {
        switch (event->data.key.key) {
        case NT_KEY_UP: case NT_KEY_RIGHT: next += 0.1; break;
        case NT_KEY_DOWN: case NT_KEY_LEFT: next -= 0.1; break;
        case NT_KEY_HOME: next = 0.0; break;
        case NT_KEY_END: next = 1.0; break;
        default: return NT_RESULT_OK;                 /* not ours: it bubbles on */
        }
    } else if (event->kind == NT_EVENT_POINTER_DOWN) {
        NtCellPoint at;
        NtNodeGeometry geometry;                       /* the committed size, from the tree */
        if (!nt_event_local_position(context, &at) || nt_tree_geometry(level->tree, level->node, &geometry) != NT_RESULT_OK)
            return NT_RESULT_OK;
        const uint32_t rows = geometry.bounds.size.rows - caption_rows(level, geometry.bounds.size.rows);
        if (at.y < 0 || (uint32_t)at.y >= rows) return NT_RESULT_OK;
        next = (double)(rows - (uint32_t)at.y) / (double)rows;
        reply->focus = true;
    } else {
        return NT_RESULT_OK;
    }
    next = next < 0.0 ? 0.0 : next > 1.0 ? 1.0 : (double)(long)(next * 1000.0 + 0.5) / 1000.0;
    reply->consume = true;
    if (next == level->to) return NT_RESULT_OK;
    /* Stage the intent before changing anything: if it cannot be reserved
     * the callback fails and the gauge is as it was. */
    const NtIntentField field = {LEVEL_FIELD_VALUE, {.kind = NT_VALUE_REAL, .as.real = next}};
    const NtResult result = nt_event_emit_fields(context, LEVEL_INTENT, &field, 1);
    if (result != NT_RESULT_OK) return result;
    level->to = level->aim = next;
    if (level->motion == NT_MOTION_REDUCED) {
        level->shown = next;
    } else {                                           /* the ease starts when the user acted */
        level->from = level->shown;
        level->start = event->at;
        level->running = true;
    }
    reply->invalidate = NT_INVALIDATE_PAINT;
    return NT_RESULT_OK;
}

static void level_dispose(void *state)
{
    Level *level = state;
    caption_free(&level->caption);
    free(level);
}

/* ---- typed properties: how bindings, styles, scenes and snapshots reach the state ---- */

static NtResult read_value(const void *state, NtValue *out)
{
    *out = (NtValue){.kind = NT_VALUE_REAL, .as.real = ((const Level *)state)->to};
    return NT_RESULT_OK;
}

static NtResult check_value(const void *state, NtValue value, void **prepared)
{
    (void)state;
    *prepared = NULL;
    return value.as.real >= 0.0 && value.as.real <= 1.0 ? NT_RESULT_OK : NT_RESULT_OUT_OF_RANGE;
}

static void write_value(void *state, NtValue value, void *prepared, bool commit)
{
    Level *level = state;
    (void)prepared;
    if (!commit) return;
    level->to = value.as.real;                        /* programmatic: no intent */
    if (level->motion == NT_MOTION_REDUCED) level->shown = level->to;
}

static NtResult read_ink(const void *state, NtValue *out)
{
    *out = (NtValue){.kind = NT_VALUE_RGBA, .as.rgba = ((const Level *)state)->ink};
    return NT_RESULT_OK;
}

static void write_ink(void *state, NtValue value, void *prepared, bool commit)
{
    (void)prepared;
    if (commit) ((Level *)state)->ink = value.as.rgba;
}

static NtResult read_empty(const void *state, NtValue *out)
{
    *out = (NtValue){.kind = NT_VALUE_RGBA, .as.rgba = ((const Level *)state)->empty};
    return NT_RESULT_OK;
}

static void write_empty(void *state, NtValue value, void *prepared, bool commit)
{
    (void)prepared;
    if (commit) ((Level *)state)->empty = value.as.rgba;
}

static NtResult read_caption(const void *state, NtValue *out)
{
    const Level *level = state;
    *out = (NtValue){.kind = NT_VALUE_TEXT, .as.text = {level->caption.bytes, level->caption.size}};
    return NT_RESULT_OK;
}

/* Fallible work (copying, laying out) happens in prepare and leaves the
 * gauge untouched; finish only swaps or discards. */
static NtResult prepare_caption(const void *state, NtValue value, void **prepared)
{
    (void)state;
    Caption *caption = malloc(sizeof *caption);
    if (!caption) return NT_RESULT_ALLOCATION_FAILED;
    const NtResult result = caption_make(value.as.text, caption);
    if (result != NT_RESULT_OK) { free(caption); return result; }
    *prepared = caption;
    return NT_RESULT_OK;
}

static void finish_caption(void *state, NtValue value, void *prepared, bool commit)
{
    Level *level = state;
    Caption *caption = prepared;
    (void)value;
    if (commit) {
        caption_free(&level->caption);
        level->caption = *caption;
    } else {
        caption_free(caption);
    }
    free(caption);
}

static const NtPropertyDescriptor level_properties[] = {
    {NT_PROPERTY_TEXT, NT_VALUE_TEXT, NT_INVALIDATE_LAYOUT, read_caption, prepare_caption, finish_caption},
    {NT_PROPERTY_VALUE, NT_VALUE_REAL, NT_INVALIDATE_PAINT, read_value, check_value, write_value},
    {NT_PROPERTY_FOREGROUND, NT_VALUE_RGBA, NT_INVALIDATE_PAINT, read_ink, NULL, write_ink},
    {NT_PROPERTY_BACKGROUND, NT_VALUE_RGBA, NT_INVALIDATE_PAINT, read_empty, NULL, write_empty},
};

NtResult level_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount, const LevelOptions *options, NtNodeId *out)
{
    static const NtComponentOps ops = {.measure = level_measure, .layout = level_layout, .update = level_update,
                                       .paint = level_paint, .event = level_event, .dispose = level_dispose};
    const LevelOptions stock = {0};
    if (!options) options = &stock;
    if (!tree || !out || !(options->value >= 0.0 && options->value <= 1.0)) return NT_RESULT_INVALID_ARGUMENT;
    Level *level = calloc(1, sizeof *level);
    if (!level) return NT_RESULT_ALLOCATION_FAILED;
    NtResult result = caption_make(options->caption, &level->caption);
    if (result != NT_RESULT_OK) { free(level); return result; }
    level->shown = level->to = level->aim = options->value;
    level->ink = options->ink;
    level->empty = options->empty;
    level->ease_us = options->ease_us ? options->ease_us : LEVEL_EASE_US;
    level->motion = NT_MOTION_FULL;
    level->tree = tree;
    NtNodeId node;
    result = nt_tree_mount(tree, parent, &ops, level, mount, &node);
    if (result != NT_RESULT_OK) {                     /* a failed mount leaves the state with us */
        level_dispose(level);
        return result;
    }
    level->node = node;
    /* The tree owns the state now; undoing the mount means removing the node, which disposes it. */
    result = nt_tree_define_properties(tree, node, level_properties, sizeof level_properties / sizeof *level_properties);
    if (result != NT_RESULT_OK) {
        (void)nt_tree_remove(tree, node);
        return result;
    }
    *out = node;
    return NT_RESULT_OK;
}
