#include "exhibit.h"

#include <nocturne/content.h>
#include <nocturne/json.h>
#include <nocturne/page_palette.h>
#include <nocturne/scene_graph.h>
#include <nocturne/scene_simulation.h>
#include <nocturne/scene_spatial.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double spent[3];
static unsigned long calls;
static double clock_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6;
}
void exhibit_profile(void)
{
    if (calls) fprintf(stderr, "exhibits: %lu advances; feed %.3f ms, advance %.3f ms, render %.3f ms each\n", calls,
                       spent[0] / calls, spent[1] / calls, spent[2] / calls);
}

const char *const language_names[LANG_COUNT] = {"C", "Rust", "Go", "Python", "TypeScript", "WASM"};

/* The array a document keeps under "steps", as a view into its text. */
static NtByteView document_steps(const char *document)
{
    const char *at = strstr(document, "\"steps\"");
    if (!at) return (NtByteView){0};
    at = strchr(at, '[');
    if (!at) return (NtByteView){0};
    int depth = 0;
    bool string = false;
    for (const char *p = at; *p; ++p) {
        if (string) {
            if (*p == '\\' && p[1]) ++p;
            else if (*p == '"') string = false;
        } else if (*p == '"') string = true;
        else if (*p == '[' || *p == '{') ++depth;
        else if ((*p == ']' || *p == '}') && --depth == 0) return (NtByteView){at, (size_t)(p - at) + 1};
    }
    return (NtByteView){0};
}

static void fail(Exhibit *exhibit, const char *what)
{
    exhibit->failed = true;
    snprintf(exhibit->error, sizeof exhibit->error, "%s: %s", what, exhibit->scene ? nt_scene_error(exhibit->scene) : "no scene");
    if (getenv("NK_TRACE")) fprintf(stderr, "exhibit %s: %s\n", exhibit->spec->id, exhibit->error);
}

bool exhibit_open(Exhibit *exhibit, const ExhibitSpec *spec)
{
    memset(exhibit, 0, sizeof *exhibit);
    exhibit->spec = spec;
    exhibit->palette = spec->story;
    if (nt_scene_create(NULL, NULL, &exhibit->scene) != NT_RESULT_OK) { fail(exhibit, "create"); return false; }
    nt_scene_register_stock(exhibit->scene);
    nt_scene_register_graph(exhibit->scene);
    nt_scene_register_spatial(exhibit->scene);
    nt_scene_register_simulation(exhibit->scene);
    if (spec->open) spec->open(exhibit);
    const NtByteView steps = document_steps(spec->document);
    if (!steps.count || nt_scene_command(exhibit->scene, steps) != NT_RESULT_OK) { fail(exhibit, "document"); return false; }
    return true;
}

void exhibit_close(Exhibit *exhibit)
{
    if (exhibit->spec && exhibit->spec->close) exhibit->spec->close(exhibit);
    if (exhibit->scene) nt_scene_destroy(exhibit->scene);
    nt_frame_destroy(exhibit->still);
    free(exhibit->words);
    for (int i = 0; i < 3; ++i) spent[i] += exhibit->spent[i];
    calls += exhibit->advances;
    memset(exhibit, 0, sizeof *exhibit);
}

bool exhibit_command(Exhibit *exhibit, const char *format, ...)
{
    enum { ROOM = 65536 };
    if (!exhibit->words) exhibit->words = malloc(2 * ROOM);
    if (!exhibit->words) return false;
    char *const buffer = exhibit->words, *const recolored = buffer + ROOM;
    va_list args;
    va_start(args, format);
    const int count = vsnprintf(buffer, ROOM, format, args);
    va_end(args);
    if (count < 0 || count >= ROOM || !exhibit->scene) return false;
    NtByteView command = {buffer, (size_t)count};
    NtPagePalette own, now;
    size_t written = 0;
    if (exhibit->palette != exhibit->spec->story && nt_page_palette_get((size_t)exhibit->spec->story, &own) == NT_RESULT_OK &&
        nt_page_palette_get((size_t)exhibit->palette, &now) == NT_RESULT_OK &&
        nt_page_palette_recolor(&own, &now, command, recolored, ROOM, &written) == NT_RESULT_OK)
        command = (NtByteView){recolored, written};
    if (nt_scene_command(exhibit->scene, command) == NT_RESULT_OK) return true;
    snprintf(exhibit->error, sizeof exhibit->error, "%s", nt_scene_error(exhibit->scene));
    if (getenv("NK_TRACE")) fprintf(stderr, "exhibit %s: %s\n  %.200s\n", exhibit->spec->id, exhibit->error, buffer);
    return false;
}

bool exhibit_recolor(Exhibit *exhibit, int palette)
{
    NtPagePalette from, to;
    if (!exhibit->scene || exhibit->failed || palette == exhibit->palette) return false;
    if (nt_page_palette_get((size_t)exhibit->palette, &from) != NT_RESULT_OK || nt_page_palette_get((size_t)palette, &to) != NT_RESULT_OK)
        return false;
    NtJsonWriter *writer = NULL;
    if (nt_json_writer_create(NULL, (size_t)1 << 24, &writer) != NT_RESULT_OK) return false;
    bool ok = nt_scene_snapshot(exhibit->scene, writer) == NT_RESULT_OK;
    const NtByteView snapshot = nt_json_writer_view(writer);
    size_t written = 0;
    char *text = ok ? malloc(snapshot.count + snapshot.count / 8 + 64) : NULL;
    ok = text && nt_page_palette_recolor(&from, &to, snapshot, text, snapshot.count + snapshot.count / 8 + 64, &written) == NT_RESULT_OK;
    if (ok) {
        /* A restore rebuilds the scene's tree, and the frame the exhibit
         * last rendered belongs to the old one: nothing may read it again.
         * The next advance renders a new frame. */
        exhibit->frame = NULL;
        exhibit->still_fresh = false;
        ok = nt_scene_restore(exhibit->scene, (NtByteView){text, written}) == NT_RESULT_OK;
    }
    if (ok) exhibit->palette = palette;
    else if (getenv("NK_TRACE")) fprintf(stderr, "exhibit %s: recolor failed: %s\n", exhibit->spec->id, nt_scene_error(exhibit->scene));
    free(text);
    nt_json_writer_destroy(writer);
    return ok;
}

const NtFrame *exhibit_shown(const Exhibit *exhibit) { return exhibit->away ? exhibit->still : exhibit->frame; }

NtFrame *exhibit_picture(const Exhibit *exhibit)
{
    if (!exhibit->frame || exhibit->failed) return NULL;
    const NtCellSize size = nt_frame_size(exhibit->frame);
    NtContentCell *cells = malloc(((size_t)size.columns * size.rows + 1) * sizeof *cells);
    NtFrame *picture = NULL;
    size_t count = 0;
    bool ok = cells != NULL;
    for (int32_t y = 0; ok && y < (int32_t)size.rows; ++y)
        for (int32_t x = 0; ok && x < (int32_t)size.columns; ++x) {
            NtCellView cell;
            ok = nt_frame_cell(exhibit->frame, (NtCellPoint){x, y}, &cell) == NT_RESULT_OK;
            if (!ok || (cell.glyph_columns && (cell.lead.x != x || cell.lead.y != y))) continue;
            cells[count++] = (NtContentCell){.position = {x, y}, .glyph = cell.glyph, .columns = cell.glyph_columns,
                                             .style = cell.style, .owner = cell.owner};
        }
    if (ok && nt_frame_from_cells(NULL, size, cells, count, &picture) != NT_RESULT_OK) picture = NULL;
    free(cells);
    return picture;
}

void exhibit_advance(Exhibit *exhibit, NtTimeUs now, NtCellSize size)
{
    if (!exhibit->scene || exhibit->failed) return;
    exhibit->still_fresh = false;
    if (!exhibit->started) { exhibit->born = now; exhibit->started = true; }
    const NtTimeUs local = now - exhibit->born;
    const double t0 = clock_ms();
    if (exhibit->spec->feed) exhibit->spec->feed(exhibit, local);
    const double t1 = clock_ms();
    if (nt_scene_advance(exhibit->scene, local, nk_app_reduced() ? NT_MOTION_REDUCED : NT_MOTION_FULL) != NT_RESULT_OK) {
        fail(exhibit, "advance");
        return;
    }
    const double t2 = clock_ms();
    if (size.columns < 8) size.columns = 8;
    if (size.rows < 4) size.rows = 4;
    if (nk_scene_render(exhibit->scene, size, &exhibit->frame) != NT_RESULT_OK) { fail(exhibit, "render"); return; }
    exhibit->spent[0] += t1 - t0; exhibit->spent[1] += t2 - t1; exhibit->spent[2] += clock_ms() - t2;
    ++exhibit->advances;
    exhibit->size = size;
}

bool exhibit_dispatch(Exhibit *exhibit, const NtEvent *event)
{
    if (!exhibit->scene || exhibit->failed) return false;
    if (exhibit->spec->input && exhibit->spec->input(exhibit, event)) return true;
    NtDispatchResult result = {0};
    const NtDispatchPolicy policy = {.traverse_focus = true};
    if (nt_scene_dispatch(exhibit->scene, event, (NtByteView){0}, &policy, &result) != NT_RESULT_OK) return false;
    return result.consumed;
}
