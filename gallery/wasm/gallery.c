/* The Gallery's WASM surface: NtScene behind a handle, with the scene-json
 * runner's vocabulary (stock, spatial, graph, every stream's named
 * callbacks and the runner's own "rule-hue" and "segment-hue").
 *
 * The runner's source is compiled here with its entry point renamed, as the
 * stream glue does with the examples' mains, so the callbacks and the cell
 * rule of its --dump are the runner's own. Every family of stream sources is
 * linked in (see CMakeLists.txt for how their shared helper names are kept
 * apart), so one scene accepts every document of examples/scene-json/.
 *
 * Calls return 0 for success or an NtResult; gw_error has the scene's
 * explanation. Text results (info, help, snapshot, a cell's glyph) stay
 * valid until the next call that produces text; gw_length is their size. */
#define main scene_json_main
#include "../../examples/scene-json/main.c"
#undef main

#include "catalog.h"

#define GW_EXPORT(name) __attribute__((export_name(#name)))

typedef struct Gallery {
    NtScene *scene;
    NtCellSize size;
    NtJsonWriter *out;
    const char *text;
    size_t length;
    uint32_t *cells;
    size_t capacity;
    bool consumed;
} Gallery;

GW_EXPORT(gw_alloc) void *gw_alloc(size_t bytes) { return malloc(bytes ? bytes : 1); }
GW_EXPORT(gw_free) void gw_free(void *memory) { free(memory); }

/* The runner's scene: the same options, vocabulary and callbacks. */
GW_EXPORT(gw_create) Gallery *gw_create(uint32_t columns, uint32_t rows)
{
    Gallery *g = calloc(1, sizeof *g);
    if (!g) return NULL;
    const NtSceneOptions options = {.json = {0, 1u << 20, 0}};
    const NtSceneCallback hue = {.name = "rule-hue", .kind = NT_SCENE_CALLBACK_PAINT_HOOK,
                                 .paint = {.glyph = rule_hue, .repaint_us = 20000},
                                 .help = "OKLCH hue advancing 7 degrees per column and one per 20 ms."};
    const NtSceneCallback ink = {.name = "segment-hue", .kind = NT_SCENE_CALLBACK_DIGITS_INK,
                                 .ink = {segment_hue, NULL, 20000},
                                 .help = "OKLCH hue per segment and digit slot, turning with time."};
    if (nt_scene_create(NULL, &options, &g->scene) || nt_scene_register_stock(g->scene) || register_streams(g->scene) ||
        nt_scene_register_callback(g->scene, &hue) || nt_scene_register_callback(g->scene, &ink) ||
        nt_json_writer_create(NULL, 0, &g->out)) {
        if (g->scene) nt_scene_destroy(g->scene);
        free(g);
        return NULL;
    }
    g->size = (NtCellSize){columns, rows};
    return g;
}

/* A scene of the catalog vocabulary (catalog/): the catalog
 * clock's options, the catalog's default world from the seed, and catalog commands
 * through gw_catalog_command; its size is the one the catalog resize op set. */
GW_EXPORT(gw_create_catalog) Gallery *gw_create_catalog(double seed)
{
    Gallery *g = calloc(1, sizeof *g);
    if (!g) return NULL;
    const NtSceneOptions options = catalog_scene_options();
    if (nt_scene_create(NULL, &options, &g->scene) || nt_scene_register_stock(g->scene) || register_streams(g->scene) ||
        catalog_register_vocabulary(g->scene) || catalog_start(g->scene, seed) || nt_json_writer_create(NULL, 0, &g->out) ||
        catalog_scene_size(g->scene, &g->size)) {
        if (g->scene) nt_scene_destroy(g->scene);
        free(g);
        return NULL;
    }
    return g;
}

GW_EXPORT(gw_catalog_command) int gw_catalog_command(Gallery *g, const char *json, size_t length)
{
    const NtResult r = catalog_command(g->scene, (NtByteView){json, length});
    return r ? (int)r : (int)catalog_scene_size(g->scene, &g->size);
}

GW_EXPORT(gw_destroy) void gw_destroy(Gallery *g)
{
    if (!g) return;
    nt_json_writer_destroy(g->out);
    nt_scene_destroy(g->scene);
    free(g->cells);
    free(g);
}

GW_EXPORT(gw_command) int gw_command(Gallery *g, const char *json, size_t length)
{
    return (int)nt_scene_command(g->scene, (NtByteView){json, length});
}

GW_EXPORT(gw_error) const char *gw_error(Gallery *g) { return nt_scene_error(g->scene); }

GW_EXPORT(gw_advance) int gw_advance(Gallery *g, double time_us, int reduced)
{
    if (!(time_us >= 0) || time_us > 9007199254740992.0) return NT_RESULT_INVALID_ARGUMENT;
    return (int)nt_scene_advance(g->scene, (NtTimeUs)time_us, reduced ? NT_MOTION_REDUCED : NT_MOTION_FULL);
}

GW_EXPORT(gw_time) double gw_time(Gallery *g) { return (double)nt_scene_time(g->scene); }

GW_EXPORT(gw_resize) int gw_resize(Gallery *g, uint32_t columns, uint32_t rows)
{
    if (!columns || !rows || columns > 1024 || rows > 512) return NT_RESULT_INVALID_ARGUMENT;
    g->size = (NtCellSize){columns, rows};
    return 0;
}

GW_EXPORT(gw_columns) uint32_t gw_columns(Gallery *g) { return g->size.columns; }
GW_EXPORT(gw_rows) uint32_t gw_rows(Gallery *g) { return g->size.rows; }

static size_t scalar_bytes(unsigned char lead)
{
    return lead < 0x80 ? 1 : lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
}

/* Publish a frame. Four words per cell, row-major: the scalar the runner's
 * raw dump writes (32 for a cell without a glyph), the foreground and the
 * background as 0xRRGGBB, and flags: bit 0 the cell holds a glyph, bit 1 it
 * is not its glyph's lead column (the runner's "lead" dump writes such a
 * cell, and a glyphless one, as a space in its background), bit 2 the glyph
 * is more than one scalar (gw_glyph has its text), bits 8..15 the glyph's
 * columns, bits 16..23 the foreground alpha. */
GW_EXPORT(gw_render) int gw_render(Gallery *g)
{
    const NtFrame *frame = NULL;
    NtResult r = nt_scene_render(g->scene, g->size, &frame);
    if (r) return (int)r;
    const size_t need = (size_t)g->size.columns * g->size.rows * 4;
    if (need > g->capacity) {
        uint32_t *grown = realloc(g->cells, need * sizeof *grown);
        if (!grown) return NT_RESULT_ALLOCATION_FAILED;
        g->cells = grown;
        g->capacity = need;
    }
    uint32_t *c = g->cells;
    for (int32_t y = 0; y < (int32_t)g->size.rows; ++y)
        for (int32_t x = 0; x < (int32_t)g->size.columns; ++x, c += 4) {
            NtCellView cell;
            if ((r = nt_frame_cell(frame, (NtCellPoint){x, y}, &cell))) return (int)r;
            const NtRgba f = cell.style.foreground, b = cell.style.background;
            const bool glyph = cell.glyph.count > 0;
            c[0] = glyph ? decode(cell.glyph) : 32;
            c[1] = ((uint32_t)f.red << 16) | ((uint32_t)f.green << 8) | f.blue;
            c[2] = ((uint32_t)b.red << 16) | ((uint32_t)b.green << 8) | b.blue;
            c[3] = (glyph ? 1u : 0u) | (cell.lead.x != x ? 2u : 0u) |
                   (glyph && cell.glyph.count > scalar_bytes(*(const unsigned char *)cell.glyph.data) ? 4u : 0u) |
                   ((uint32_t)cell.glyph_columns << 8) | ((uint32_t)f.alpha << 16);
        }
    return 0;
}

GW_EXPORT(gw_cells) const uint32_t *gw_cells(Gallery *g) { return g->cells; }

GW_EXPORT(gw_glyph) const char *gw_glyph(Gallery *g, int32_t x, int32_t y)
{
    const NtFrame *frame = NULL;
    NtCellView cell;
    g->text = "";
    g->length = 0;
    if (nt_scene_render(g->scene, g->size, &frame) || nt_frame_cell(frame, (NtCellPoint){x, y}, &cell)) return g->text;
    g->text = cell.glyph.data;
    g->length = cell.glyph.count;
    return g->text;
}

GW_EXPORT(gw_length) size_t gw_length(Gallery *g) { return g->length; }

/* Input at the scene's time, routed through the frame as the runner routes
 * its input steps: render at the current size, then dispatch. */
static int dispatch(Gallery *g, const NtEvent *event)
{
    const NtFrame *ignored;
    NtDispatchResult routed = {0};
    NtResult r = nt_scene_render(g->scene, g->size, &ignored);
    if (!r) r = nt_scene_dispatch(g->scene, event, (NtByteView){0}, NULL, &routed);
    g->consumed = !r && routed.consumed;
    return (int)r;
}

GW_EXPORT(gw_consumed) int gw_consumed(Gallery *g) { return g->consumed; }

GW_EXPORT(gw_key) int gw_key(Gallery *g, uint32_t key, uint32_t modifiers, uint32_t state)
{
    if (state > NT_KEY_RELEASE) return NT_RESULT_INVALID_ARGUMENT;
    const NtEvent event = {NT_EVENT_KEY, nt_scene_time(g->scene), {.key = {key, modifiers, (NtKeyState)state}}};
    return dispatch(g, &event);
}

GW_EXPORT(gw_text) int gw_text(Gallery *g, const char *text, size_t length, int paste)
{
    const NtEvent event = {paste ? NT_EVENT_PASTE : NT_EVENT_TEXT, nt_scene_time(g->scene),
                           {.text = {text, length}}};
    return dispatch(g, &event);
}

/* kind: 0 move, 1 down, 2 up, 3 cancel (the host withdrew the gesture). */
GW_EXPORT(gw_pointer) int gw_pointer(Gallery *g, int kind, int32_t x, int32_t y, uint32_t button, uint32_t pressed,
                                     uint32_t modifiers)
{
    static const NtEventKind kinds[] = {NT_EVENT_POINTER_MOVE, NT_EVENT_POINTER_DOWN, NT_EVENT_POINTER_UP};
    NtEvent event = {NT_EVENT_POINTER_CANCEL, nt_scene_time(g->scene), {.pointer_cancel = {1, NT_CANCEL_HOST}}};
    if (kind < 0 || kind > 3) return NT_RESULT_INVALID_ARGUMENT;
    if (kind < 3) {
        event.kind = kinds[kind];
        event.data.pointer = (NtPointerInput){1, {x, y}, button, pressed, true, modifiers};
    }
    return dispatch(g, &event);
}

GW_EXPORT(gw_wheel) int gw_wheel(Gallery *g, int32_t x, int32_t y, int32_t dx, int32_t dy, uint32_t modifiers)
{
    const NtEvent event = {NT_EVENT_WHEEL, nt_scene_time(g->scene), {.wheel = {{x, y}, dx, dy, modifiers}}};
    return dispatch(g, &event);
}

GW_EXPORT(gw_focus) int gw_focus(Gallery *g, int gained)
{
    const NtEvent event = {gained ? NT_EVENT_FOCUS_GAIN : NT_EVENT_FOCUS_LOSS, nt_scene_time(g->scene), {.reason = 0}};
    return dispatch(g, &event);
}

static const char *written(Gallery *g, NtResult r)
{
    const NtByteView v = nt_json_writer_view(g->out);
    g->text = r ? "" : v.data;
    g->length = r ? 0 : v.count;
    return g->text;
}

GW_EXPORT(gw_info) const char *gw_info(Gallery *g) { return written(g, nt_scene_info(g->scene, g->out)); }
GW_EXPORT(gw_help) const char *gw_help(Gallery *g) { return written(g, nt_scene_help(g->scene, g->out)); }
GW_EXPORT(gw_snapshot) const char *gw_snapshot(Gallery *g) { return written(g, nt_scene_snapshot(g->scene, g->out)); }

GW_EXPORT(gw_restore) int gw_restore(Gallery *g, const char *json, size_t length)
{
    return (int)nt_scene_restore(g->scene, (NtByteView){json, length});
}
