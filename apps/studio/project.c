#include "project.h"

#include "nk.h"
#include "sj.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void hex_color(NtRgba color, char out[12])
{
    snprintf(out, 12, "#%02x%02x%02x", color.red, color.green, color.blue);
}

void project_init(Project *project, const char *name, int columns, int rows, int story)
{
    memset(project, 0, sizeof *project);
    snprintf(project->name, sizeof project->name, "%s", name);
    project->columns = columns;
    project->rows = rows;
    project->story = story;
    project->seconds = 4.0;
    hex_color(nk_story(story)->ink, project->background);
    project->commands = sj_dup("[]");
}

void project_clear(Project *project)
{
    for (int i = 0; i < project->count; ++i) {
        free(project->pieces[i].fields);
        free(project->pieces[i].motion);
    }
    free(project->commands);
    memset(project, 0, sizeof *project);
}

bool project_copy(Project *to, const Project *from)
{
    project_clear(to);
    *to = *from;
    to->commands = sj_dup(from->commands ? from->commands : "[]");
    for (int i = 0; i < from->count; ++i) {
        to->pieces[i].fields = sj_dup(from->pieces[i].fields ? from->pieces[i].fields : "{}");
        to->pieces[i].motion = from->pieces[i].motion ? sj_dup(from->pieces[i].motion) : NULL;
    }
    return true;
}

int project_find(const Project *project, const char *id)
{
    for (int i = 0; i < project->count; ++i)
        if (!strcmp(project->pieces[i].id, id)) return i;
    return -1;
}

Piece *project_add(Project *project, const char *op, const char *fields, int x, int y, int w, int h)
{
    if (project->count >= PROJECT_PIECES) return NULL;
    Piece *piece = &project->pieces[project->count];
    memset(piece, 0, sizeof *piece);
    snprintf(piece->op, sizeof piece->op, "%s", op);
    /* Ids read as names: "label1", "plot2". Hyphens in an op become nothing ("texteffect1"). */
    char stem[32];
    size_t n = 0;
    for (const char *p = op; *p && n + 1 < sizeof stem; ++p)
        if (*p != '-') stem[n++] = *p;
    stem[n] = 0;
    for (int number = 1; number < 10000; ++number) {
        snprintf(piece->id, sizeof piece->id, "%s%d", stem, number);
        if (project_find(project, piece->id) < 0) break;
    }
    piece->x = x; piece->y = y; piece->w = w; piece->h = h;
    piece->fields = sj_dup(fields && *fields ? fields : "{}");
    if (!piece->fields) return NULL;
    ++project->count;
    return piece;
}

void project_remove(Project *project, int index)
{
    if (index < 0 || index >= project->count) return;
    free(project->pieces[index].fields);
    free(project->pieces[index].motion);
    memmove(&project->pieces[index], &project->pieces[index + 1], (size_t)(project->count - index - 1) * sizeof(Piece));
    --project->count;
}

int project_reorder(Project *project, int index, int direction)
{
    const int other = index + direction;
    if (index < 0 || index >= project->count || other < 0 || other >= project->count) return index;
    const Piece swap = project->pieces[index];
    project->pieces[index] = project->pieces[other];
    project->pieces[other] = swap;
    return other;
}

bool piece_set_fields(Piece *piece, const char *fields)
{
    char *copy = sj_dup(fields);
    if (!copy) return false;
    free(piece->fields);
    piece->fields = copy;
    return true;
}

bool piece_set_motion(Piece *piece, const char *motion)
{
    char *copy = motion && strcmp(motion, "{}") ? sj_dup(motion) : NULL;
    free(piece->motion);
    piece->motion = copy;
    return true;
}

/* ---- compile --------------------------------------------------------- */

/* A geometry number: fixed, or the piece's track for it, rounded to cells. */
static void geometry(SjBuffer *out, const Piece *piece, const char *name, int fixed)
{
    char *track = piece->motion ? sj_get(piece->motion, name) : NULL;
    if (track) sj_printf(out, "{\"expression\":{\"round\":%s}}", track);
    else sj_printf(out, "%d", fixed);
    free(track);
}

static void slot(SjBuffer *out, const Piece *piece)
{
    sj_printf(out, "{\"op\":\"box\",\"id\":\"%s__at\",\"parent\":\"__layers\",\"kind\":\"stack\",\"padding\":{\"left\":", piece->id);
    geometry(out, piece, "x", piece->x);
    sj_puts(out, ",\"top\":");
    geometry(out, piece, "y", piece->y);
    sj_puts(out, "},\"item\":{\"columns\":{\"min\":");
    geometry(out, piece, "width", piece->w);
    sj_puts(out, ",\"max\":");
    geometry(out, piece, "width", piece->w);
    sj_puts(out, ",\"bounded\":true},\"rows\":{\"min\":");
    geometry(out, piece, "height", piece->h);
    sj_puts(out, ",\"max\":");
    geometry(out, piece, "height", piece->h);
    sj_puts(out, ",\"bounded\":true}}}");
}

static void element(SjBuffer *out, const Piece *piece)
{
    sj_printf(out, "{\"op\":\"%s\",\"id\":\"%s\",\"parent\":\"%s__at\"", piece->op, piece->id, piece->id);
    const char *fields = piece->fields ? piece->fields : "{}";
    const char *open = strchr(fields, '{'), *close = strrchr(fields, '}');
    if (open && close && close > open + 1) {
        const char *inner = open + 1;
        while (inner < close && (*inner == ' ' || *inner == '\n')) ++inner;
        if (inner < close) {
            sj_puts(out, ",");
            sj_put(out, inner, (size_t)(close - inner));
        }
    }
    sj_puts(out, "}");
}

char *piece_slot(const Piece *piece)
{
    SjBuffer out = {0};
    slot(&out, piece);
    return sj_take(&out);
}

char *piece_steps(const Piece *piece)
{
    SjBuffer out = {0};
    sj_puts(&out, "[");
    slot(&out, piece);
    sj_puts(&out, ",");
    element(&out, piece);
    sj_puts(&out, "]");
    return sj_take(&out);
}

static void steps(SjBuffer *out, const Project *project)
{
    sj_printf(out, "[{\"op\":\"panel\",\"id\":\"__screen\",\"fill\":\"%s\"},", project->background);
    sj_printf(out, "{\"op\":\"box\",\"id\":\"__layers\",\"parent\":\"__screen\",\"kind\":\"stack\",\"item\":{\"columns\":{\"min\":%d,\"max\":%d,"
                   "\"bounded\":true},\"rows\":{\"min\":%d,\"max\":%d,\"bounded\":true}}}",
              project->columns, project->columns, project->rows, project->rows);
    /* The project's own commands, spliced in as they are. */
    const char *commands = project->commands ? project->commands : "[]";
    const char *open = strchr(commands, '['), *close = strrchr(commands, ']');
    if (open && close) {
        const char *inner = open + 1;
        while (inner < close && (*inner == ' ' || *inner == '\n')) ++inner;
        if (inner < close) { sj_puts(out, ","); sj_put(out, inner, (size_t)(close - inner)); }
    }
    for (int i = 0; i < project->count; ++i) {
        sj_puts(out, ",");
        slot(out, &project->pieces[i]);
        sj_puts(out, ",");
        element(out, &project->pieces[i]);
    }
    sj_puts(out, "]");
}

char *project_steps(const Project *project)
{
    SjBuffer out = {0};
    steps(&out, project);
    return sj_take(&out);
}

char *project_document(const Project *project)
{
    SjBuffer out = {0};
    sj_printf(&out, "{\"size\":[%d,%d],\"timeUs\":0,\"steps\":", project->columns, project->rows);
    steps(&out, project);
    sj_puts(&out, "}");
    return sj_take(&out);
}

/* ---- the project file ------------------------------------------------ */

char *project_save(const Project *project)
{
    SjBuffer out = {0};
    sj_puts(&out, "{\"schema\":\"nocturne.project.v2\",\"name\":");
    sj_put_string(&out, project->name);
    sj_printf(&out, ",\"viewport\":{\"columns\":%d,\"rows\":%d},\"background\":\"%s\",\"timeUs\":0,\"seed\":2030,"
                    "\"story\":%d,\"seconds\":%.3f,\"commands\":%s,\"elements\":[",
              project->columns, project->rows, project->background, project->story, project->seconds,
              project->commands ? project->commands : "[]");
    for (int i = 0; i < project->count; ++i) {
        const Piece *piece = &project->pieces[i];
        sj_printf(&out, "%s{\"id\":\"%s\",\"op\":\"%s\",\"name\":\"%s\",\"x\":%d,\"y\":%d,\"width\":%d,\"height\":%d,\"fields\":%s,"
                        "\"activation\":[]",
                  i ? "," : "", piece->id, piece->op, piece->id, piece->x, piece->y, piece->w, piece->h,
                  piece->fields ? piece->fields : "{}");
        if (piece->motion) sj_printf(&out, ",\"motion\":%s", piece->motion);
        sj_puts(&out, "}");
    }
    sj_puts(&out, "],\"timeline\":[]}");
    return sj_take(&out);
}

static bool read_int(const char *json, const char *path, int *out)
{
    char *text = sj_get(json, path);
    double value;
    const bool ok = sj_number(text, &value);
    if (ok) *out = (int)value;
    free(text);
    return ok;
}

static bool read_text(const char *json, const char *path, char *out, size_t capacity)
{
    char *text = sj_get(json, path);
    const bool ok = text && sj_string(text, out, capacity);
    free(text);
    return ok;
}

bool project_load(Project *project, const char *json, char *error, size_t capacity)
{
    Project loaded;
    char schema[40] = "";
    if (!read_text(json, "schema", schema, sizeof schema) || strcmp(schema, "nocturne.project.v2")) {
        snprintf(error, capacity, "not a nocturne.project.v2 file");
        return false;
    }
    project_init(&loaded, "untitled", 96, 28, 0);
    read_text(json, "name", loaded.name, sizeof loaded.name);
    read_int(json, "viewport.columns", &loaded.columns);
    read_int(json, "viewport.rows", &loaded.rows);
    read_int(json, "story", &loaded.story);
    read_text(json, "background", loaded.background, sizeof loaded.background);
    char *seconds = sj_get(json, "seconds");
    if (seconds) sj_number(seconds, &loaded.seconds);
    free(seconds);
    char *commands = sj_get(json, "commands");
    if (commands) { free(loaded.commands); loaded.commands = commands; }
    for (int i = 0; i < PROJECT_PIECES; ++i) {
        char path[64], op[32], id[48];
        snprintf(path, sizeof path, "elements.%d.op", i);
        if (!read_text(json, path, op, sizeof op)) break;
        snprintf(path, sizeof path, "elements.%d.fields", i);
        char *fields = sj_get(json, path);
        Piece *piece = project_add(&loaded, op, fields ? fields : "{}", 0, 0, 8, 1);
        free(fields);
        if (!piece) break;
        snprintf(path, sizeof path, "elements.%d.id", i);
        if (read_text(json, path, id, sizeof id)) snprintf(piece->id, sizeof piece->id, "%s", id);
        snprintf(path, sizeof path, "elements.%d.x", i); read_int(json, path, &piece->x);
        snprintf(path, sizeof path, "elements.%d.y", i); read_int(json, path, &piece->y);
        snprintf(path, sizeof path, "elements.%d.width", i); read_int(json, path, &piece->w);
        snprintf(path, sizeof path, "elements.%d.height", i); read_int(json, path, &piece->h);
        snprintf(path, sizeof path, "elements.%d.motion", i);
        piece->motion = sj_get(json, path);
    }
    if (loaded.columns < 4 || loaded.columns > 512 || loaded.rows < 2 || loaded.rows > 256) {
        snprintf(error, capacity, "viewport out of range");
        project_clear(&loaded);
        return false;
    }
    project_clear(project);
    *project = loaded;
    return true;
}

/* ---- history --------------------------------------------------------- */

void history_clear(History *history)
{
    for (int i = 0; i < history->count; ++i) free(history->states[i]);
    memset(history, 0, sizeof *history);
}

void history_push(History *history, const Project *project)
{
    char *state = project_save(project);
    if (!state) return;
    if (history->count && history->at > 0 && !strcmp(history->states[history->at - 1], state)) { free(state); return; }
    /* A new edit drops what could have been redone. */
    for (int i = history->at; i < history->count; ++i) free(history->states[i]);
    history->count = history->at;
    if (history->count == PROJECT_UNDO) {
        free(history->states[0]);
        memmove(&history->states[0], &history->states[1], (PROJECT_UNDO - 1) * sizeof(char *));
        --history->count;
    }
    history->states[history->count++] = state;
    history->at = history->count;
}

bool history_undo(History *history, Project *project)
{
    char error[64];
    if (history->at < 2) return false;
    --history->at;
    return project_load(project, history->states[history->at - 1], error, sizeof error);
}

bool history_redo(History *history, Project *project)
{
    char error[64];
    if (history->at >= history->count) return false;
    ++history->at;
    return project_load(project, history->states[history->at - 1], error, sizeof error);
}
