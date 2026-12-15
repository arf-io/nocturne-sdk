/* The kit's run loop for a web page: the same applications, compiled for
 * wasm32-wasi, with the page as the host.
 *
 * nk_app_run keeps the application's options and parks: it calls the page's
 * "park" import, which unwinds to the page and leaves main's frame (and
 * everything the application built in it) in place. From then on the page
 * calls nw_frame once per animation frame and reads the cells, and sends
 * input through nw_key, nw_text, nw_pointer and nw_wheel. Nothing else in
 * an application knows which host is running it. */
#include "nk.h"

#include <nocturne/text.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NW_EXPORT(name) __attribute__((export_name(#name)))
#define NW_IMPORT(name) __attribute__((import_module("nocturne"), import_name(#name)))

NW_IMPORT(park) void nw_host_park(void);
NW_IMPORT(open) void nw_host_open(const char *url, size_t length);
NW_IMPORT(copy) int nw_host_copy(const char *text, size_t length);

static struct {
    NkAppOptions options;
    bool running, quit, reduced, published, published_reduced, every, clear;
    NtTimeUs now;
    uint32_t *cells;
    size_t capacity;
    int32_t *changed;           /* two to a row: the first changed column, and the one after the last */
    size_t changed_rows;
    NtCellSize size;
    const char *text;
    size_t length;
} web;

/* The parts the page draws itself: their numbers as last handed over, and how often they have changed. */
static struct { float *numbers; size_t count, capacity; uint32_t version; } parts[NK_PART_COUNT];
static const char *const *part_names;
static size_t part_name_count;

/* The page says which parts it draws in the program's environment, before main runs: NK_DRAWS="sky word screens". */
bool nk_app_draws(NkPart part)
{
    static const char *const names[NK_PART_COUNT] = {"sky", "sky", "sky", "word", "word", "word", "screens"};
    const char *said = getenv("NK_DRAWS");
    return said && part >= 0 && part < NK_PART_COUNT && strstr(said, names[part]);
}

void nk_app_part(NkPart part, const float *numbers, size_t count)
{
    if (part < 0 || part >= NK_PART_COUNT || (!numbers && count)) return;
    if (parts[part].version && parts[part].count == count && (!count || !memcmp(parts[part].numbers, numbers, count * sizeof *numbers))) return;
    if (count > parts[part].capacity) {
        float *grown = realloc(parts[part].numbers, count * sizeof *grown);
        if (!grown) return;     /* the page goes on showing the last numbers */
        parts[part].numbers = grown;
        parts[part].capacity = count;
    }
    if (count) memcpy(parts[part].numbers, numbers, count * sizeof *numbers);
    parts[part].count = count;
    ++parts[part].version;
}

void nk_app_names(const char *const *names, size_t count) { part_names = names; part_name_count = count; }

NW_EXPORT(nw_part) const float *nw_part(int part) { return part >= 0 && part < NK_PART_COUNT ? parts[part].numbers : NULL; }
NW_EXPORT(nw_part_count) size_t nw_part_count(int part) { return part >= 0 && part < NK_PART_COUNT ? parts[part].count : 0; }
/* Counts the part's changes; 0 while nothing was handed over. */
NW_EXPORT(nw_part_version) uint32_t nw_part_version(int part) { return part >= 0 && part < NK_PART_COUNT ? parts[part].version : 0; }
NW_EXPORT(nw_name) const char *nw_name(size_t index) { return index < part_name_count ? part_names[index] : ""; }
NW_EXPORT(nw_name_length) size_t nw_name_length(size_t index) { return index < part_name_count ? strlen(part_names[index]) : 0; }

void nk_app_quit(void) { web.quit = true; }
bool nk_app_reduced(void) { return web.reduced; }
bool nk_app_every_frame(void) { return web.every; }
bool nk_app_headless(void) { return false; }
bool nk_app_truecolor(void) { return true; }
NtTimeUs nk_app_step(NtTimeUs usual)
{
    const char *pace = getenv("NK_PACE");
    return pace && !strcmp(pace, "display") ? 1 : usual;
}
void nk_app_open(const char *url) { nw_host_open(url, strlen(url)); }
bool nk_app_copy(const char *text, size_t bytes) { return nw_host_copy(text, bytes) != 0; }
bool nk_dump_frame(const NtFrame *frame, NtRgba matte, const char *path)
{
    (void)frame; (void)matte; (void)path;
    return false;
}

/* A page has no command line. */
int nk_app_options(const char *program, const char *usage, const char *const *own, int argc, char **argv)
{
    (void)program; (void)usage; (void)own; (void)argc; (void)argv;
    return -1;
}

int nk_app_run(const NkAppOptions *options, int *argc, char **argv)
{
    for (int i = 1; i < *argc; ++i)
        if (!strcmp(argv[i], "--reduced")) web.reduced = true;
    web.options = *options;
    web.running = true;
    nw_host_park();
    return 0;
}

NW_EXPORT(nw_alloc) void *nw_alloc(size_t size) { return malloc(size ? size : 1); }
NW_EXPORT(nw_free) void nw_free(void *pointer) { free(pointer); }
NW_EXPORT(nw_running) int nw_running(void) { return web.running && !web.quit; }
NW_EXPORT(nw_reduced) void nw_reduced(int reduced) { web.reduced = reduced != 0; }
/* Publish every frame, changed or not: for tests that the unchanged-frame skip shows the same frames. */
NW_EXPORT(nw_every_frame) void nw_every_frame(int every) { web.every = every != 0; }
/* Scene renders so far, or those that kept the scene's last frame: for the speed measurement. */
NW_EXPORT(nw_scene_renders) uint32_t nw_scene_renders(int kept) { return (uint32_t)nk_scene_renders(kept != 0); }

static uint32_t rgb(NtRgba c) { return (uint32_t)c.red << 16 | (uint32_t)c.green << 8 | c.blue; }

static size_t scalar_bytes(unsigned char lead)
{
    return lead < 0x80 ? 1 : lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : 4;
}

/* A page that shows the cells over something else keeps their alpha: see nw_frame. */
NW_EXPORT(nw_clear) void nw_clear(int clear) { web.clear = clear != 0; web.published = false; }

static bool room_for(uint32_t columns, uint32_t rows)
{
    const size_t need = (size_t)columns * rows * 4;
    if (need > web.capacity) {
        uint32_t *grown = realloc(web.cells, need * sizeof *grown);
        if (!grown) return false;
        web.cells = grown;
        web.capacity = need;
    }
    if (rows > web.changed_rows) {
        int32_t *grown = realloc(web.changed, (size_t)rows * 2 * sizeof *grown);
        if (!grown) return false;
        web.changed = grown;
        web.changed_rows = rows;
    }
    return true;
}

/* One frame at now (microseconds, as a double so the page needs no 64-bit
 * integers) and size. When nothing has asked to be drawn again since the last
 * frame, at the same size and motion, it returns NW_UNCHANGED (-1): the cells
 * are those of that frame and the page keeps what it showed. Otherwise the
 * cells are four words each: the first scalar, the
 * foreground and the background as 0xRRGGBB flattened over the matte, and
 * flags: bit 0 the cell holds a glyph, bit 1 it is not the glyph's lead
 * column, bit 2 the glyph is more than one scalar (nw_glyph has its text),
 * bits 8..15 the glyph's columns.
 * Only the cells that differ from the last frame's are written, and
 * nw_changed says where they are. A glyph of more than one scalar counts as
 * changed whenever its cell is painted, since its text is not in the cell.
 * After nw_clear(1) nothing is flattened over the matte: the colours are the
 * cell's own, with the background's alpha in bits 16..23 of the flags and the
 * foreground's in bits 24..31. */
#define NW_UNCHANGED (-1)

NW_EXPORT(nw_frame) int nw_frame(double now_us, uint32_t columns, uint32_t rows)
{
    if (!web.running) return NT_RESULT_WRONG_PHASE;
    if (columns < 8) columns = 8;
    if (rows < 4) rows = 4;
    web.now = (NtTimeUs)(now_us < 0 ? 0 : now_us);
    const bool sized = web.published && web.size.columns == columns && web.size.rows == rows;
    const bool same = sized && web.published_reduced == web.reduced;
    web.size = (NtCellSize){columns, rows};
    if (!sized) web.published = false;      /* until the cells are of this size */
    if (web.options.frame) web.options.frame(web.options.user, web.now, web.size);
    NtResult r = nt_tree_tick(web.options.tree, web.now, web.reduced ? NT_MOTION_REDUCED : NT_MOTION_FULL);
    if (r != NT_RESULT_OK) return (int)r;
    /* Nothing changed: no component asked to be laid out or painted again. */
    if (same && !web.every && nt_tree_pending(web.options.tree) == NT_INVALIDATE_NONE) return NW_UNCHANGED;
    if ((r = nt_tree_publish(web.options.tree, web.size)) != NT_RESULT_OK) return (int)r;
    if (!room_for(columns, rows)) { web.published = false; return NT_RESULT_ALLOCATION_FAILED; }
    const NtFrame *frame = nt_tree_frame(web.options.tree);
    NtRgba matte = web.options.matte;
    matte.alpha = 255;
    uint32_t *c = web.cells;
    for (int32_t y = 0; y < (int32_t)rows; ++y) {
        int32_t first = (int32_t)columns, last = 0;
        for (int32_t x = 0; x < (int32_t)columns; ++x, c += 4) {
            NtCellView cell;
            uint32_t scalar = 32, ink = rgb(matte), paper = rgb(matte), flags = 0;
            if (nt_frame_cell(frame, (NtCellPoint){x, y}, &cell) == NT_RESULT_OK) {
                NtCellBackground background = {0};
                (void)nt_frame_background(frame, (NtCellPoint){x, y}, &background);
                const bool glyph = cell.glyph.count > 0 && cell.style.foreground.alpha > 0;
                if (glyph) {
                    size_t offset = 0;
                    (void)nt_utf8_decode(cell.glyph, &offset, &scalar);
                }
                flags = (glyph ? 1u : 0u) | (cell.lead.x != x ? 2u : 0u) |
                        (glyph && cell.glyph.count > scalar_bytes(*(const unsigned char *)cell.glyph.data) ? 4u : 0u) |
                        ((uint32_t)cell.glyph_columns << 8);
                if (web.clear) {
                    ink = rgb(cell.style.foreground);
                    paper = rgb(background.color);
                    flags |= (uint32_t)background.color.alpha << 16 | (uint32_t)cell.style.foreground.alpha << 24;
                } else {
                    const NtRgba below = nk_flatten(matte, background.color);
                    ink = rgb(nk_flatten(below, cell.style.foreground));
                    paper = rgb(below);
                }
            }
            if (sized && c[0] == scalar && c[1] == ink && c[2] == paper && c[3] == flags && !(flags & 4u)) continue;
            c[0] = scalar; c[1] = ink; c[2] = paper; c[3] = flags;
            if (x < first) first = x;
            last = x + 1;
        }
        web.changed[y * 2] = last ? first : 0;
        web.changed[y * 2 + 1] = last;
    }
    web.published = true;
    web.published_reduced = web.reduced;
    return 0;
}

/* For each row of the frame that nw_frame last returned 0 for: the first column whose cell differs from the frame
 * before, and the column after the last; equal where the row is as it was. */
NW_EXPORT(nw_changed) const int32_t *nw_changed(void) { return web.changed; }
NW_EXPORT(nw_cells) const uint32_t *nw_cells(void) { return web.cells; }

NW_EXPORT(nw_glyph) const char *nw_glyph(int32_t x, int32_t y)
{
    NtCellView cell;
    web.text = "";
    web.length = 0;
    if (!web.running || nt_frame_cell(nt_tree_frame(web.options.tree), (NtCellPoint){x, y}, &cell) != NT_RESULT_OK) return web.text;
    web.text = cell.glyph.data;
    web.length = cell.glyph.count;
    return web.text;
}

NW_EXPORT(nw_length) size_t nw_length(void) { return web.length; }

static int dispatch(const NtEvent *event, NtByteView text)
{
    if (!web.running) return NT_RESULT_WRONG_PHASE;
    NtDispatchResult result;
    const NtDispatchPolicy policy = {.traverse_focus = false};
    return (int)nt_tree_dispatch(web.options.tree, event, text, &policy, &result);
}

/* A key and, for a key that types, the text it types. */
NW_EXPORT(nw_key) int nw_key(uint32_t key, uint32_t modifiers, uint32_t state, const char *text, size_t length)
{
    if (state > NT_KEY_RELEASE) return NT_RESULT_INVALID_ARGUMENT;
    const NtEvent event = {NT_EVENT_KEY, web.now, {.key = {key, modifiers, (NtKeyState)state}}};
    return dispatch(&event, (NtByteView){text, length});
}

NW_EXPORT(nw_text) int nw_text(const char *text, size_t length, int paste)
{
    const NtEvent event = {paste ? NT_EVENT_PASTE : NT_EVENT_TEXT, web.now, {.text = {text, length}}};
    return dispatch(&event, (NtByteView){0});
}

/* kind: 0 move, 1 down, 2 up, 3 cancel. */
NW_EXPORT(nw_pointer) int nw_pointer(int kind, int32_t x, int32_t y, uint32_t button, uint32_t pressed, uint32_t modifiers)
{
    static const NtEventKind kinds[] = {NT_EVENT_POINTER_MOVE, NT_EVENT_POINTER_DOWN, NT_EVENT_POINTER_UP};
    NtEvent event = {NT_EVENT_POINTER_CANCEL, web.now, {.pointer_cancel = {1, NT_CANCEL_HOST}}};
    if (kind < 0 || kind > 3) return NT_RESULT_INVALID_ARGUMENT;
    if (kind < 3) {
        event.kind = kinds[kind];
        event.data.pointer = (NtPointerInput){1, {x, y}, button, pressed, true, modifiers};
    }
    return dispatch(&event, (NtByteView){0});
}

NW_EXPORT(nw_wheel) int nw_wheel(int32_t x, int32_t y, int32_t dx, int32_t dy, uint32_t modifiers)
{
    const NtEvent event = {NT_EVENT_WHEEL, web.now, {.wheel = {{x, y}, dx, dy, modifiers}}};
    return dispatch(&event, (NtByteView){0});
}
