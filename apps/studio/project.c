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
    project->seconds = 60.0;
    project->seconds_chosen = false;
    hex_color(nk_story(story)->ink, project->background);
}

static void free_parts(Piece *piece)
{
    for (int k = 0; k < piece->part_count; ++k) free(piece->parts[k]);
    free(piece->parts);
    piece->parts = NULL;
    piece->part_count = piece->part_capacity = 0;
}

/* Room for one more part; false when the piece is full or memory is not there. */
static bool part_room(Piece *piece)
{
    if (piece->part_count < piece->part_capacity) return true;
    if (piece->part_capacity >= PIECE_PARTS) return false;
    const int next = piece->part_capacity ? piece->part_capacity * 2 : 8;
    char **grown = realloc(piece->parts, (size_t)next * sizeof *grown);
    if (!grown) return false;
    piece->parts = grown;
    piece->part_capacity = next;
    return true;
}

void project_clear(Project *project)
{
    for (int i = 0; i < project->count; ++i) {
        free(project->pieces[i].fields);
        free(project->pieces[i].motion);
        free(project->pieces[i].data);
        free_parts(&project->pieces[i]);
    }
    for (int k = 0; k < project->command_count; ++k) free(project->commands[k]);
    free(project->commands);
    free(project->note);
    memset(project, 0, sizeof *project);
}

bool project_command_put(Project *project, int at, const char *command)
{
    if (at < 0 || at > project->command_count) return false;
    if (!command) {
        if (at == project->command_count) return false;
        free(project->commands[at]);
        memmove(&project->commands[at], &project->commands[at + 1], (size_t)(project->command_count - at - 1) * sizeof(char *));
        --project->command_count;
        return true;
    }
    char *copy = sj_dup(command);
    if (!copy) return false;
    if (at < project->command_count) { free(project->commands[at]); project->commands[at] = copy; return true; }
    char **grown = realloc(project->commands, (size_t)(project->command_count + 1) * sizeof(char *));
    if (!grown) { free(copy); return false; }
    project->commands = grown;
    project->commands[project->command_count++] = copy;
    return true;
}

bool project_commands_set(Project *project, const char *array)
{
    for (int k = 0; k < project->command_count; ++k) free(project->commands[k]);
    project->command_count = 0;
    for (int k = 0; array; ++k) {
        char path[16];
        snprintf(path, sizeof path, "%d", k);
        char *command = sj_get(array, path);
        if (!command) break;
        const bool ok = project_command_put(project, project->command_count, command);
        free(command);
        if (!ok) return false;
    }
    return true;
}

char *project_commands_json(const Project *project)
{
    SjBuffer out = {0};
    sj_puts(&out, "[");
    for (int k = 0; k < project->command_count; ++k) {
        if (k) sj_puts(&out, ",");
        sj_puts(&out, project->commands[k]);
    }
    sj_puts(&out, "]");
    return sj_take(&out);
}

int project_command_find(const Project *project, const char *id)
{
    for (int k = 0; k < project->command_count; ++k) {
        char *text = sj_get(project->commands[k], "id"), name[64] = "";
        if (text) sj_string(text, name, sizeof name);
        free(text);
        if (name[0] && !strcmp(name, id)) return k;
    }
    return -1;
}

bool project_copy(Project *to, const Project *from)
{
    project_clear(to);
    *to = *from;
    to->commands = NULL;
    to->command_count = 0;
    for (int k = 0; k < from->command_count; ++k) project_command_put(to, k, from->commands[k]);
    to->note = from->note ? sj_dup(from->note) : NULL;
    for (int i = 0; i < from->count; ++i) {
        to->pieces[i].fields = sj_dup(from->pieces[i].fields ? from->pieces[i].fields : "{}");
        to->pieces[i].motion = from->pieces[i].motion ? sj_dup(from->pieces[i].motion) : NULL;
        to->pieces[i].parts = NULL;
        to->pieces[i].part_count = to->pieces[i].part_capacity = 0;
        for (int k = 0; k < from->pieces[i].part_count && part_room(&to->pieces[i]); ++k)
            to->pieces[i].parts[to->pieces[i].part_count++] = sj_dup(from->pieces[i].parts[k]);
        to->pieces[i].data = from->pieces[i].data ? sj_dup(from->pieces[i].data) : NULL;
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
    free(project->pieces[index].data);
    free_parts(&project->pieces[index]);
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

bool piece_set_parts(Piece *piece, const char *array)
{
    free_parts(piece);
    for (int k = 0; array; ++k) {
        char path[16];
        snprintf(path, sizeof path, "%d", k);
        char *part = sj_get(array, path);
        if (!part) break;
        if (!part_room(piece)) { free(part); return false; }
        piece->parts[piece->part_count++] = part;
    }
    return true;
}

char *piece_parts_json(const Piece *piece)
{
    SjBuffer out = {0};
    sj_puts(&out, "[");
    for (int k = 0; k < piece->part_count; ++k) {
        if (k) sj_puts(&out, ",");
        sj_puts(&out, piece->parts[k]);
    }
    sj_puts(&out, "]");
    return sj_take(&out);
}

/* Replace "old" and "old-..." string literals with the new id. */
static char *renamed(const char *text, const char *from, const char *to)
{
    SjBuffer out = {0};
    const size_t n = strlen(from);
    for (const char *p = text; *p;) {
        if (*p == '"' && !strncmp(p + 1, from, n) && (p[1 + n] == '"' || p[1 + n] == '-')) {
            sj_printf(&out, "\"%s", to);
            p += 1 + n;
            continue;
        }
        sj_put(&out, p++, 1);
    }
    return sj_take(&out);
}

void piece_rename(Piece *piece, const char *id)
{
    char from[48];
    snprintf(from, sizeof from, "%s", piece->id);
    for (int k = 0; k < piece->part_count; ++k) {
        char *next = renamed(piece->parts[k], from, id);
        if (next) { free(piece->parts[k]); piece->parts[k] = next; }
    }
    char *fields = renamed(piece->fields, from, id);
    if (fields) { free(piece->fields); piece->fields = fields; }
    if (piece->data) {
        char *data = renamed(piece->data, from, id);
        if (data) { free(piece->data); piece->data = data; }
    }
    snprintf(piece->id, sizeof piece->id, "%s", id);
}

bool piece_set_motion(Piece *piece, const char *motion)
{
    char *copy = motion && strcmp(motion, "{}") ? sj_dup(motion) : NULL;
    free(piece->motion);
    piece->motion = copy;
    return true;
}

/* ---- loops ----------------------------------------------------------- */

static uint64_t gcd(uint64_t a, uint64_t b)
{
    while (b) { const uint64_t t = a % b; a = b; b = t; }
    return a;
}

typedef struct Periods { uint64_t lcm_ms; bool any, too_long; } Periods;

static void add_period(Periods *periods, double us)
{
    const uint64_t ms = (uint64_t)(us / 1000.0 + 0.5);
    if (!ms) return;
    periods->any = true;
    if (periods->too_long) return;
    const uint64_t lcm = periods->lcm_ms ? periods->lcm_ms / gcd(periods->lcm_ms, ms) * ms : ms;
    if (lcm > 3600000) periods->too_long = true;
    else periods->lcm_ms = lcm;
}

static int kind_at(const NtJson *json, uint32_t at) { return (int)nt_json_token(json, at)->type; }
static double number_at(const NtJson *json, uint32_t at) { return nt_json_token(json, at)->number; }

static double number_of(const NtJson *json, uint32_t at, const char *name, double fallback)
{
    const uint32_t member = nt_json_field(json, at, name);
    if (member == NT_JSON_NONE || kind_at(json, member) != NT_JSON_NUMBER) return fallback;
    return number_at(json, member);
}

/* Waves and repeating tracks anywhere in a JSON value. */
static void find_periods(const NtJson *json, uint32_t at, Periods *periods, int depth)
{
    if (depth > 40) return;
    const int kind = kind_at(json, at);
    if (kind != NT_JSON_OBJECT && kind != NT_JSON_ARRAY) return;
    if (kind == NT_JSON_OBJECT) {
        const uint32_t wave = nt_json_field(json, at, "wave");
        if (wave != NT_JSON_NONE && kind_at(json, wave) == NT_JSON_OBJECT) add_period(periods, number_of(json, wave, "periodUs", 0.0));
        const uint32_t track = nt_json_field(json, at, "track");
        if (track != NT_JSON_NONE && kind_at(json, track) == NT_JSON_OBJECT) {
            const uint32_t repeat = nt_json_field(json, track, "repeat"), keys = nt_json_field(json, track, "keys");
            const bool loop = repeat != NT_JSON_NONE && nt_json_string_equal(json, repeat, "loop");
            const bool ping = repeat != NT_JSON_NONE && nt_json_string_equal(json, repeat, "ping-pong");
            if ((loop || ping) && keys != NT_JSON_NONE && kind_at(json, keys) == NT_JSON_ARRAY) {
                double first = -1.0, last = 0.0;
                for (uint32_t key = nt_json_first(json, keys); key != NT_JSON_NONE; key = nt_json_after(json, keys, key)) {
                    const double t = number_of(json, key, "atUs", 0.0);
                    if (first < 0.0) first = t;
                    last = t;
                }
                if (first >= 0.0 && last > first) add_period(periods, (last - first) * (ping ? 2.0 : 1.0));
            }
        }
    }
    for (uint32_t child = nt_json_first(json, at); child != NT_JSON_NONE; child = nt_json_after(json, at, child))
        find_periods(json, kind == NT_JSON_OBJECT ? child + 1 : child, periods, depth + 1);
}

static void periods_in(const char *text, Periods *periods)
{
    if (!text) return;
    NtJson *json = NULL;
    const NtJsonLimits limits = {.bytes = 64u << 20, .tokens = 1u << 22, .depth = 64};
    if (nt_json_parse(NULL, (NtByteView){text, strlen(text)}, &limits, &json, NULL) != NT_RESULT_OK) return;
    find_periods(json, 0, periods, 0);
    nt_json_destroy(json);
}

double project_natural_loop(const Project *project)
{
    Periods periods = {0};
    for (int k = 0; k < project->command_count; ++k) periods_in(project->commands[k], &periods);
    for (int i = 0; i < project->count; ++i) {
        const Piece *piece = &project->pieces[i];
        periods_in(piece->fields, &periods);
        periods_in(piece->motion, &periods);
        for (int k = 0; k < piece->part_count; ++k) periods_in(piece->parts[k], &periods);
    }
    if (!periods.any || periods.too_long) return 0.0;
    return (double)periods.lcm_ms / 1000.0;
}

/* ---- compile --------------------------------------------------------- */

/* The length of the screen being compiled, in microseconds. A track the
 * Studio keyed (it has no "repeat") plays over the timeline and starts
 * again at its end, as the preview does: compiled, it gets a key at 0 and
 * one at the end holding its values, repeats as a loop, and keys past the
 * end (kept in the project, shown out of range) are left out. */
static double loop_us = 60e6;

static void looped(SjBuffer *out, const NtJson *json, uint32_t at, int depth);

static void looped_track(SjBuffer *out, const NtJson *json, uint32_t track)
{
    const uint32_t keys = nt_json_field(json, track, "keys");
    uint32_t kept[64];
    int count = 0;
    double first = 0.0, last = 0.0;
    for (uint32_t key = keys == NT_JSON_NONE ? NT_JSON_NONE : nt_json_first(json, keys); key != NT_JSON_NONE && count < 62;
         key = nt_json_after(json, keys, key)) {
        const uint32_t t = nt_json_field(json, key, "atUs");
        const double at = t == NT_JSON_NONE ? 0.0 : nt_json_token(json, t)->number;
        if (at > loop_us) continue;
        if (!count) first = at;
        last = at;
        kept[count++] = key;
    }
    if (!count) { const NtByteView span = nt_json_span(json, track); sj_put(out, span.data, span.count); return; }
    const uint32_t v0 = nt_json_field(json, kept[0], "value"), vn = nt_json_field(json, kept[count - 1], "value");
    const NtByteView first_value = nt_json_span(json, v0), last_value = nt_json_span(json, vn);
    sj_puts(out, "{\"keys\":[");
    bool comma = false;
    if (first > 0.0) { sj_printf(out, "{\"atUs\":0,\"value\":%.*s}", (int)first_value.count, first_value.data); comma = true; }
    for (int k = 0; k < count; ++k) {
        const NtByteView span = nt_json_span(json, kept[k]);
        if (comma) sj_puts(out, ",");
        sj_put(out, span.data, span.count);
        comma = true;
    }
    const bool closing = last < loop_us;
    if (closing) sj_printf(out, ",{\"atUs\":%.0f,\"value\":%.*s}", loop_us, (int)last_value.count, last_value.data);
    const int total = count + (first > 0.0) + closing;
    sj_puts(out, total > 1 ? "],\"repeat\":\"loop\"" : "]");
    for (uint32_t name = nt_json_first(json, track); name != NT_JSON_NONE; name = nt_json_after(json, track, name)) {
        if (nt_json_string_equal(json, name, "keys")) continue;
        const NtByteView key = nt_json_span(json, name), value = nt_json_span(json, name + 1);
        sj_printf(out, ",%.*s:%.*s", (int)key.count, key.data, (int)value.count, value.data);
    }
    sj_puts(out, "}");
}

static void looped(SjBuffer *out, const NtJson *json, uint32_t at, int depth)
{
    const NtJsonToken *token = nt_json_token(json, at);
    if (depth > 60 || (token->type != NT_JSON_OBJECT && token->type != NT_JSON_ARRAY)) {
        const NtByteView span = nt_json_span(json, at);
        sj_put(out, span.data, span.count);
        return;
    }
    const bool object = token->type == NT_JSON_OBJECT;
    sj_puts(out, object ? "{" : "[");
    bool comma = false;
    for (uint32_t child = nt_json_first(json, at); child != NT_JSON_NONE; child = nt_json_after(json, at, child)) {
        if (comma) sj_puts(out, ",");
        comma = true;
        if (!object) { looped(out, json, child, depth + 1); continue; }
        const NtByteView key = nt_json_span(json, child);
        sj_put(out, key.data, key.count);
        sj_puts(out, ":");
        const uint32_t value = child + 1;
        if (nt_json_string_equal(json, child, "track") && nt_json_token(json, value)->type == NT_JSON_OBJECT &&
            nt_json_field(json, value, "repeat") == NT_JSON_NONE)
            looped_track(out, json, value);
        else looped(out, json, value, depth + 1);
    }
    sj_puts(out, object ? "}" : "]");
}

/* text with the Studio's tracks looped; malloc'd, or a copy when there are none. */
static char *with_loops(const char *text)
{
    if (!text || !strstr(text, "\"track\"")) return sj_dup(text ? text : "{}");
    NtJson *json = NULL;
    const NtJsonLimits limits = {.bytes = 64u << 20, .tokens = 1u << 22, .depth = 64};
    if (nt_json_parse(NULL, (NtByteView){text, strlen(text)}, &limits, &json, NULL) != NT_RESULT_OK) return sj_dup(text);
    SjBuffer out = {0};
    looped(&out, json, 0, 0);
    nt_json_destroy(json);
    return sj_take(&out);
}

/* A geometry number: fixed, or the piece's track for it, rounded to cells. */
static void geometry(SjBuffer *out, const Piece *piece, const char *name, int fixed)
{
    char *track = piece->motion ? sj_get(piece->motion, name) : NULL;
    char *loops = track ? with_loops(track) : NULL;
    if (track) sj_printf(out, "{\"expression\":{\"round\":%s}}", loops ? loops : track);
    else sj_printf(out, "%d", fixed);
    free(loops);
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
    char *compiled = with_loops(piece->fields);
    const char *fields = compiled ? compiled : "{}";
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
    free(compiled);
}

char *piece_slot(const Piece *piece)
{
    SjBuffer out = {0};
    slot(&out, piece);
    return sj_take(&out);
}

static bool part_is_element(const char *part)
{
    char *parent = sj_get(part, "parent");
    free(parent);
    return parent != NULL;
}

static bool text_member(const char *json, const char *name, char *out, size_t capacity)
{
    char *value = sj_get(json, name);
    const bool ok = value && sj_string(value, out, capacity);
    free(value);
    if (!ok) out[0] = 0;
    return ok;
}

/* Whether a part starts hidden: it, or the part it is inside, is listed. */
static bool part_hidden(const Piece *piece, int k, int depth)
{
    if (!piece->data || depth > 64) return false;
    char id[64], parent[64];
    text_member(piece->parts[k], "id", id, sizeof id);
    for (int i = 0; i < 64; ++i) {
        char path[24], hidden[64];
        snprintf(path, sizeof path, "hidden.%d", i);
        if (!text_member(piece->data, path, hidden, sizeof hidden)) {
            char *more = sj_get(piece->data, path);
            if (!more) break;
            free(more);
            continue;
        }
        if (!strcmp(hidden, id)) return true;
    }
    if (!text_member(piece->parts[k], "parent", parent, sizeof parent)) return false;
    for (int j = 0; j < piece->part_count; ++j) {
        char other[64];
        text_member(piece->parts[j], "id", other, sizeof other);
        if (j != k && !strcmp(other, parent)) return part_hidden(piece, j, depth + 1);
    }
    return false;
}

/* A piece's commands: its resources, its slot, itself, then its child elements. */
static void piece_commands(SjBuffer *out, const Piece *piece, bool comma)
{
    for (int k = 0; k < piece->part_count; ++k)
        if (!part_is_element(piece->parts[k])) { if (comma) sj_puts(out, ","); sj_puts(out, piece->parts[k]); comma = true; }
    if (comma) sj_puts(out, ",");
    slot(out, piece);
    sj_puts(out, ",");
    element(out, piece);
    for (int k = 0; k < piece->part_count; ++k)
        if (part_is_element(piece->parts[k]) && !part_hidden(piece, k, 0)) { sj_puts(out, ","); sj_puts(out, piece->parts[k]); }
}

/* The fields of an element of the project by id (a piece's fields, or a part command); borrowed. */
static const char *fields_of(const Project *project, const char *id)
{
    for (int i = 0; i < project->count; ++i) {
        const Piece *piece = &project->pieces[i];
        if (!strcmp(piece->id, id)) return piece->fields;
        for (int k = 0; k < piece->part_count; ++k) {
            char part[64];
            text_member(piece->parts[k], "id", part, sizeof part);
            if (!strcmp(part, id)) return piece->parts[k];
        }
    }
    return NULL;
}

/* The op of an element of the project by id: a piece or a part. */
static bool op_of(const Project *project, const char *id, char *out, size_t capacity)
{
    for (int i = 0; i < project->count; ++i) {
        const Piece *piece = &project->pieces[i];
        if (!strcmp(piece->id, id)) { snprintf(out, capacity, "%s", piece->op); return true; }
        for (int k = 0; k < piece->part_count; ++k) {
            char part[64];
            text_member(piece->parts[k], "id", part, sizeof part);
            if (!strcmp(part, id)) return text_member(piece->parts[k], "op", out, capacity);
        }
    }
    return false;
}

/* The commands that bring back a hidden part: it and the parts inside it, in order. */
static void show_commands(SjBuffer *out, const Project *project, const char *id, bool *comma)
{
    for (int i = 0; i < project->count; ++i) {
        const Piece *piece = &project->pieces[i];
        for (int k = 0; k < piece->part_count; ++k) {
            char part[64], parent[64];
            text_member(piece->parts[k], "id", part, sizeof part);
            if (strcmp(part, id)) continue;
            if (*comma) sj_puts(out, ",");
            sj_puts(out, piece->parts[k]);
            *comma = true;
            for (int j = 0; j < piece->part_count; ++j) {
                text_member(piece->parts[j], "parent", parent, sizeof parent);
                char child[64];
                text_member(piece->parts[j], "id", child, sizeof child);
                if (!strcmp(parent, id)) show_commands(out, project, child, comma);
            }
            return;
        }
    }
}

/* A typed value as JSON: a number, true or false, or text. */
static void typed_value(SjBuffer *out, const char *text)
{
    double number;
    if (sj_number(text, &number)) { char n[48]; sj_number_text(number, n, sizeof n); sj_puts(out, n); }
    else if (!strcmp(text, "true") || !strcmp(text, "false")) sj_puts(out, text);
    else sj_put_string(out, text);
}

/* Every rule of every piece, as a scene trigger on the event it waits for. */
static void rules(SjBuffer *out, const Project *project)
{
    int trigger = 1;
    for (int i = 0; i < project->count; ++i) {
        const Piece *piece = &project->pieces[i];
        for (int r = 0; piece->data && r < 64; ++r) {
            char path[24];
            snprintf(path, sizeof path, "rules.%d", r);
            char *rule = sj_get(piece->data, path);
            if (!rule) break;
            char when[40], action[16], target[64], field[112], value[400], source[64], op[32], from[16], extra[64] = "";
            text_member(rule, "when", when, sizeof when);
            text_member(rule, "from", from, sizeof from);
            text_member(rule, "do", action, sizeof action);
            text_member(rule, "target", target, sizeof target);
            text_member(rule, "field", field, sizeof field);
            text_member(rule, "value", value, sizeof value);
            if (!text_member(rule, "source", source, sizeof source) || !source[0]) snprintf(source, sizeof source, "%s", piece->id);
            if (!when[0]) snprintf(when, sizeof when, "activated");
            if (!target[0]) snprintf(target, sizeof target, "%s", piece->id);
            SjBuffer commands = {0};
            bool comma = false;
            if (!strcmp(action, "hide")) sj_printf(&commands, "{\"op\":\"remove\",\"id\":\"%s\"}", target), comma = true;
            else if (!strcmp(action, "show")) show_commands(&commands, project, target, &comma);
            else if (!strcmp(action, "focus")) sj_printf(&commands, "{\"op\":\"focus\",\"id\":\"%s\"}", target), comma = true;
            else if (field[0] && op_of(project, target, op, sizeof op)) {
                /* The value: typed, or read from the value the trigger writes (the event's value or its time). */
                const bool live = !strcmp(from, "event-value") || !strcmp(from, "event-time");
                SjBuffer set = {0};
                if (live) sj_printf(&set, "{\"expression\":{\"path\":\"/studio/rule/%d\"}}", trigger);
                else typed_value(&set, value);
                char *json = sj_take(&set);
                /* A nested option (emitter.startUs) sets its whole top-level option, the rest as authored. */
                char top[112];
                snprintf(top, sizeof top, "%s", field);
                char *dot = strchr(top, '.');
                char *member = NULL;
                if (dot) {
                    *dot = 0;
                    const char *fields = fields_of(project, target);
                    char *base = fields ? sj_get(fields, top) : NULL;
                    member = json ? sj_set(base && base[0] == '{' ? base : "{}", dot + 1, json) : NULL;
                    free(base);
                }
                sj_printf(&commands, "{\"op\":\"%s\",\"id\":\"%s\",", op, target);
                sj_put_string(&commands, top);
                sj_puts(&commands, ":");
                sj_puts(&commands, member ? member : json ? json : "null");
                sj_puts(&commands, "}");
                free(member);
                free(json);
                comma = true;
                if (live) {
                    /* Written by the trigger before its commands run. */
                    sj_printf(out, ",{\"op\":\"define\",\"path\":\"/studio/rule/%d\",\"value\":0}", trigger);
                    snprintf(extra, sizeof extra, "%s", !strcmp(from, "event-value") ? ",\"valueFrom\":\"intentValue\"" : ",\"expression\":{\"time\":\"us\"}");
                }
            }
            char *list = sj_take(&commands);
            if (comma && list) {
                /* An event rule rides on a scalar that always holds: the value /studio/rules, 1. */
                if (trigger == 1) sj_puts(out, ",{\"op\":\"define\",\"path\":\"/studio/rules\",\"value\":1,\"readonly\":true}");
                if (extra[0]) sj_printf(out, ",{\"op\":\"trigger\",\"id\":%d,\"source\":\"/studio/rules\",\"threshold\":0,\"event\":\"/element/%s/%s\","
                                            "\"target\":\"/studio/rule/%d\"%s,\"commands\":[%s]}", trigger, source, when, trigger, extra, list);
                else sj_printf(out, ",{\"op\":\"trigger\",\"id\":%d,\"source\":\"/studio/rules\",\"threshold\":0,\"event\":\"/element/%s/%s\",\"commands\":[%s]}",
                               trigger, source, when, list);
                ++trigger;
            }
            free(list);
            free(rule);
        }
    }
}

char *project_feeds(const Project *project)
{
    SjBuffer out = {0};
    sj_puts(&out, "[");
    bool comma = false;
    for (int i = 0; i < project->count; ++i) {
        const Piece *piece = &project->pieces[i];
        for (int f = 0; piece->data && f < 64; ++f) {
            char path[24];
            snprintf(path, sizeof path, "feeds.%d", f);
            char *feed = sj_get(piece->data, path);
            if (!feed) break;
            char target[64], op[32];
            if (!text_member(feed, "target", target, sizeof target) || !target[0]) snprintf(target, sizeof target, "%s", piece->id);
            if (op_of(project, target, op, sizeof op)) {
                char *with_op = sj_set(feed, "op", NULL), *quoted_op = sj_quote(op), *quoted_id = sj_quote(target);
                char *a = with_op && quoted_op ? sj_set(with_op, "op", quoted_op) : NULL;
                char *b = a && quoted_id ? sj_set(a, "id", quoted_id) : NULL;
                char *c = b ? sj_set(b, "target", NULL) : NULL;
                if (c) { if (comma) sj_puts(&out, ","); sj_puts(&out, c); comma = true; }
                free(with_op); free(quoted_op); free(quoted_id); free(a); free(b); free(c);
            }
            free(feed);
        }
    }
    sj_puts(&out, "]");
    return sj_take(&out);
}

char *piece_steps(const Piece *piece)
{
    SjBuffer out = {0};
    sj_puts(&out, "[");
    piece_commands(&out, piece, false);
    sj_puts(&out, "]");
    return sj_take(&out);
}

static bool text_member_of(const char *json, const char *name, char *out, size_t capacity)
{
    char *value = sj_get(json, name);
    const bool ok = value && sj_string(value, out, capacity);
    free(value);
    if (!ok) out[0] = 0;
    return ok;
}

static void steps(SjBuffer *out, const Project *project)
{
    loop_us = (project->seconds > 0.0 ? project->seconds : 60.0) * 1e6;
    sj_printf(out, "[{\"op\":\"panel\",\"id\":\"__screen\",\"fill\":\"%s\"},", project->background);
    sj_printf(out, "{\"op\":\"box\",\"id\":\"__layers\",\"parent\":\"__screen\",\"kind\":\"stack\",\"item\":{\"columns\":{\"min\":%d,\"max\":%d,"
                   "\"bounded\":true},\"rows\":{\"min\":%d,\"max\":%d,\"bounded\":true}}}",
              project->columns, project->columns, project->rows, project->rows);
    /* The screen's own commands, each after the ones it names: a material
     * after its paints, lettering after its font. */
    const int n = project->command_count;
    char (*ids)[64] = calloc((size_t)(n ? n : 1), sizeof *ids);
    bool *done = calloc((size_t)(n ? n : 1), sizeof *done);
    for (int k = 0; ids && k < n; ++k) {
        char *text = sj_get(project->commands[k], "id");
        if (!text || !sj_string(text, ids[k], sizeof ids[k])) ids[k][0] = 0;
        free(text);
    }
    for (int emitted = 0, pass = 0; ids && done && emitted < n && pass <= n; ++pass)
        for (int k = 0; k < n; ++k) {
            if (done[k]) continue;
            /* Waiting on another command it names that is not out yet (a cycle goes out as it stands). */
            bool waiting = false;
            for (int other = 0; other < n && !waiting && pass < n; ++other) {
                if (other == k || done[other] || !ids[other][0]) continue;
                char quoted[70];
                snprintf(quoted, sizeof quoted, "\"%s\"", ids[other]);
                const char *found = strstr(project->commands[k], quoted);
                waiting = found != NULL;
            }
            if (waiting) continue;
            sj_puts(out, ",");
            sj_puts(out, project->commands[k]);
            done[k] = true;
            ++emitted;
        }
    free(ids);
    free(done);
    for (int i = 0; i < project->count; ++i) piece_commands(out, &project->pieces[i], true);
    rules(out, project);
    /* The element a piece gives the focus to when the screen opens (a Gallery screen's prompt). */
    for (int i = 0; i < project->count; ++i) {
        char focus[64];
        if (project->pieces[i].data && text_member_of(project->pieces[i].data, "focus", focus, sizeof focus) && focus[0])
            sj_printf(out, ",{\"op\":\"focus\",\"id\":\"%s\"}", focus);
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
    char *commands = project_commands_json(project);
    sj_printf(&out, ",\"viewport\":{\"columns\":%d,\"rows\":%d},\"background\":\"%s\",\"timeUs\":0,\"seed\":2030,"
                    "\"story\":%d,\"seconds\":%.3f,\"secondsChosen\":%s,\"commands\":%s,\"elements\":[",
              project->columns, project->rows, project->background, project->story, project->seconds,
              project->seconds_chosen ? "true" : "false", commands ? commands : "[]");
    free(commands);
    if (project->note || project->share[0] || project->feed[0]) {
        /* Before the elements, where a reader of the file meets them. */
        out.count -= strlen(",\"elements\":[");
        out.text[out.count] = 0;
        if (project->note) { sj_puts(&out, ",\"note\":"); sj_put_string(&out, project->note); }
        if (project->share[0]) sj_printf(&out, ",\"gallery\":{\"share\":\"%s\",\"answered\":\"%s\"}", project->share, project->share_date);
        if (project->feed[0]) sj_printf(&out, ",\"feed\":\"%s\"", project->feed);
        sj_puts(&out, ",\"elements\":[");
    }
    for (int i = 0; i < project->count; ++i) {
        const Piece *piece = &project->pieces[i];
        sj_printf(&out, "%s{\"id\":\"%s\",\"op\":\"%s\",\"name\":\"%s\",\"x\":%d,\"y\":%d,\"width\":%d,\"height\":%d,\"fields\":%s,"
                        "\"activation\":[]",
                  i ? "," : "", piece->id, piece->op, piece->id, piece->x, piece->y, piece->w, piece->h,
                  piece->fields ? piece->fields : "{}");
        if (piece->motion) sj_printf(&out, ",\"motion\":%s", piece->motion);
        if (piece->part_count) {
            char *parts = piece_parts_json(piece);
            sj_printf(&out, ",\"parts\":%s", parts ? parts : "[]");
            free(parts);
        }
        if (piece->data) sj_printf(&out, ",\"data\":%s", piece->data);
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
    /* A file keeps the length it was saved with. */
    char *seconds = sj_get(json, "seconds");
    if (seconds && sj_number(seconds, &loaded.seconds)) loaded.seconds_chosen = true;
    free(seconds);
    char *chosen = sj_get(json, "secondsChosen");
    if (chosen) sj_bool(chosen, &loaded.seconds_chosen);
    free(chosen);
    if (!(loaded.seconds > 0.0)) loaded.seconds = 60.0;
    char *commands = sj_get(json, "commands");
    if (commands) project_commands_set(&loaded, commands);
    free(commands);
    read_text(json, "gallery.share", loaded.share, sizeof loaded.share);
    read_text(json, "gallery.answered", loaded.share_date, sizeof loaded.share_date);
    read_text(json, "feed", loaded.feed, sizeof loaded.feed);
    char *note = sj_get(json, "note");
    if (note) {
        char text[2048];
        if (sj_string(note, text, sizeof text) && text[0]) loaded.note = sj_dup(text);
        free(note);
    }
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
        snprintf(path, sizeof path, "elements.%d.parts", i);
        char *parts = sj_get(json, path);
        if (parts) piece_set_parts(piece, parts);
        free(parts);
        snprintf(path, sizeof path, "elements.%d.data", i);
        piece->data = sj_get(json, path);
    }
    if (loaded.columns < 4 || loaded.columns > 65535 || loaded.rows < 2 || loaded.rows > 65535) {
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
