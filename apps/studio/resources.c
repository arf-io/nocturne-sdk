/* The screen's own resources: paints, materials, palettes, fonts, images,
 * cell art, frames, meshes and lettering, made from nothing on the desk
 * (or from a file), named by any element that takes them, renamed with
 * every reference, and removed once nothing names them. They are commands
 * of the project, compiled before the pieces in an order where each comes
 * after what it names. */
#include "studio.h"

#include <errno.h>
#include <sys/stat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void command_op_id(const char *command, char *op, size_t op_size, char *id, size_t id_size)
{
    char *text = sj_get(command, "op");
    if (op && (!text || !sj_string(text, op, op_size))) op[0] = 0;
    free(text);
    text = sj_get(command, "id");
    if (id && (!text || !sj_string(text, id, id_size))) id[0] = 0;
    free(text);
}

bool command_is_resource(const char *command)
{
    char op[32];
    command_op_id(command, op, sizeof op, NULL, 0);
    const Op *found = vocab_op(op);
    return found && found->resource;
}

const char *resource_file_field(const Op *op)
{
    for (int i = 0; op && i < op->field_count; ++i) {
        const size_t n = strlen(op->fields[i].name);
        if (op->fields[i].kind == FIELD_STRING && n >= 6 && !strcmp(op->fields[i].name + n - 5, "ase64")) return op->fields[i].name;
    }
    return NULL;
}

bool resource_needs_file(const char *op)
{
    const Op *found = vocab_op(op);
    const char *field = resource_file_field(found);
    if (!field) return false;
    for (int i = 0; i < found->field_count; ++i)
        if (!strcmp(found->fields[i].name, field)) return found->fields[i].required;
    return false;
}

/* Any piece, part or command already called this. */
static bool id_taken(const Project *project, const char *id)
{
    if (project_find(project, id) >= 0 || project_command_find(project, id) >= 0) return true;
    for (int i = 0; i < project->count; ++i)
        for (int k = 0; k < project->pieces[i].part_count; ++k) {
            char part[64];
            command_op_id(project->pieces[i].parts[k], NULL, 0, part, sizeof part);
            if (!strcmp(part, id)) return true;
        }
    return false;
}

void resource_new_id(const Project *project, const char *op, char *out, size_t capacity)
{
    char stem[32];
    size_t n = 0;
    for (const char *p = op; *p && n + 1 < sizeof stem; ++p)
        if (*p != '-') stem[n++] = *p;
    stem[n] = 0;
    for (int number = 1; number < 100000; ++number) {
        snprintf(out, capacity, "%s%d", stem, number);
        if (!id_taken(project, out)) return;
    }
}

/* The first of the screen's resources of an op, or "". */
static void first_of(const Project *project, const char *op, char *out, size_t capacity)
{
    out[0] = 0;
    for (int k = 0; k < project->command_count && !out[0]; ++k) {
        char kind[32];
        command_op_id(project->commands[k], kind, sizeof kind, out, capacity);
        if (strcmp(kind, op)) out[0] = 0;
    }
}

char *resource_seed(const Project *project, const char *op, const char *id, const char *base64, char *why, size_t capacity)
{
    why[0] = 0;
    const Op *found = vocab_op(op);
    if (!found || !found->resource) { snprintf(why, capacity, "%s is not a kind of resource", op); return NULL; }
    SjBuffer out = {0};
    sj_printf(&out, "{\"op\":\"%s\",\"id\":", op);
    sj_put_string(&out, id);
    char other[64];
    if (!strcmp(op, "paint")) sj_puts(&out, ",\"kind\":\"solid\",\"solid\":{\"space\":\"oklch\",\"channels\":[0.72,0.14,250],\"alpha\":1}");
    else if (!strcmp(op, "material")) {
        /* Inked with the screen's first paint, or one of the stock materials until it has one. */
        first_of(project, "paint", other, sizeof other);
        if (other[0]) { sj_puts(&out, ",\"ink\":"); sj_put_string(&out, other); }
        else sj_puts(&out, ",\"stock\":\"oklch-hue\"");
    } else if (!strcmp(op, "palette-set"))
        sj_puts(&out, ",\"json\":[{\"id\":\"night\",\"name\":\"Night\",\"colors\":[\"#0b1528\",\"#2d4a7a\",\"#6fa8dc\",\"#e3e1cb\"]}]");
    else if (!strcmp(op, "image"))
        sj_puts(&out, ",\"size\":{\"columns\":2,\"rows\":2},\"pixels\":[\"#6fa8dc\",\"#e3e1cb\",\"#2d4a7a\",\"#b9a6ff\"]");
    else if (!strcmp(op, "art")) sj_puts(&out, ",\"ansi\":\"Nocturne\"");
    else if (!strcmp(op, "frame"))
        sj_puts(&out, ",\"size\":{\"columns\":2,\"rows\":1},\"cells\":[[9670,\"#e3e1cb\",\"#0b1528\"],[9671,\"#6fa8dc\",\"#0b1528\"]]");
    else if (!strcmp(op, "mesh")) sj_puts(&out, ",\"obj\":\"v 0 0 0\\nv 1 0 0\\nv 0 1 0\\nf 1 2 3\\n\"");
    else if (!strcmp(op, "tdf-text") || !strcmp(op, "outline-text")) {
        const char *font = !strcmp(op, "tdf-text") ? "tdf-font" : "outline-font";
        first_of(project, font, other, sizeof other);
        if (!other[0]) {
            snprintf(why, capacity, "Make a %s font first: + new resource, %s.", !strcmp(op, "tdf-text") ? "TheDraw" : "outline", font);
            free(sj_take(&out));
            return NULL;
        }
        sj_puts(&out, ",\"font\":");
        sj_put_string(&out, other);
        sj_puts(&out, !strcmp(op, "tdf-text") ? ",\"text\":\"Nocturne\"" : ",\"text\":\"Nocturne\",\"size\":8,\"canvas\":{\"columns\":48,\"rows\":8}");
    }
    const char *file = resource_file_field(found);
    if (base64 && file) {
        sj_printf(&out, ",\"%s\":", file);
        sj_put_string(&out, base64);
    } else if (resource_needs_file(op)) {
        snprintf(why, capacity, "A %s is made from a file: give its path.", op);
        free(sj_take(&out));
        return NULL;
    }
    sj_puts(&out, "}");
    return sj_take(&out);
}

/* ---- references ------------------------------------------------------ */

enum { REFS_MAX = 32 };
typedef struct Refs { char paths[REFS_MAX][112]; int count; } Refs;

static void ref_add(Refs *refs, const char *path)
{
    if (refs->count < REFS_MAX) snprintf(refs->paths[refs->count++], sizeof refs->paths[0], "%s", path);
}

static bool names(const char *value, const char *id)
{
    char text[80];
    return value && value[0] == '"' && sj_string(value, text, sizeof text) && !strcmp(text, id);
}

/* The paths under prefix in json whose resource fields name id. */
static void refs_in(const char *json, const Field *fields, int count, const char *prefix, const char *id, Refs *refs, int depth)
{
    if (depth > 8) return;
    for (int i = 0; i < count; ++i) {
        const Field *field = &fields[i];
        char path[112];
        snprintf(path, sizeof path, "%s%s%s", prefix, *prefix ? "." : "", field->name);
        char *value = sj_get(json, path);
        if (!value) continue;
        if (field->kind == FIELD_RESOURCE && !field->list) {
            if (names(value, id)) ref_add(refs, path);
        } else if (field->list && value[0] == '[') {
            for (int k = 0; k < 4096; ++k) {
                char item[112], at[16];
                snprintf(at, sizeof at, "%d", k);
                char *entry = sj_get(value, at);
                if (!entry) break;
                snprintf(item, sizeof item, "%s.%d", path, k);
                if (field->kind == FIELD_RESOURCE && names(entry, id)) ref_add(refs, item);
                else if (field->kind == FIELD_OBJECT) refs_in(json, field->fields, field->field_count, item, id, refs, depth + 1);
                free(entry);
            }
        } else if (field->kind == FIELD_OBJECT && value[0] == '{')
            refs_in(json, field->fields, field->field_count, path, id, refs, depth + 1);
        free(value);
    }
}

/* The references to id in one command or a piece's fields (op is its op). */
static void refs_of(const char *json, const char *op_name, bool element, const char *id, Refs *refs)
{
    const Op *op = vocab_op(op_name);
    if (!op) return;
    refs_in(json, op->fields, op->field_count, "", id, refs, 0);
    int common_count = 0;
    const Field *common = element || op->element ? vocab_common(&common_count) : NULL;
    if (common) refs_in(json, common, common_count, "", id, refs, 0);
}

int resource_consumers(const Project *project, const char *id, char *out, size_t capacity)
{
    int total = 0;
    size_t used = 0;
    out[0] = 0;
    for (int i = 0; i < project->count; ++i) {
        const Piece *piece = &project->pieces[i];
        for (int k = -1; k < piece->part_count; ++k) {
            Refs refs = {0};
            char op[32], name[64];
            if (k < 0) { refs_of(piece->fields, piece->op, true, id, &refs); snprintf(name, sizeof name, "%s", piece->id); }
            else { command_op_id(piece->parts[k], op, sizeof op, name, sizeof name); refs_of(piece->parts[k], op, false, id, &refs); }
            for (int r = 0; r < refs.count; ++r, ++total)
                if (used + 4 < capacity) used += (size_t)snprintf(out + used, capacity - used, "%s%s.%s", used ? ", " : "", name, refs.paths[r]);
        }
    }
    for (int k = 0; k < project->command_count; ++k) {
        Refs refs = {0};
        char op[32], name[64];
        command_op_id(project->commands[k], op, sizeof op, name, sizeof name);
        refs_of(project->commands[k], op, false, id, &refs);
        for (int r = 0; r < refs.count; ++r, ++total)
            if (used + 4 < capacity) used += (size_t)snprintf(out + used, capacity - used, "%s%s.%s", used ? ", " : "", name, refs.paths[r]);
    }
    return total;
}

static void rewrite(char **json, const char *op, bool element, const char *from, const char *to)
{
    Refs refs = {0};
    refs_of(*json, op, element, from, &refs);
    char *quoted = sj_quote(to);
    for (int r = 0; r < refs.count && quoted; ++r) {
        char *next = sj_set(*json, refs.paths[r], quoted);
        if (next) { free(*json); *json = next; }
    }
    free(quoted);
}

void resource_rename_in(Project *project, const char *from, const char *to)
{
    project_source_rename(project, from, to);
    for (int i = 0; i < project->count; ++i) {
        Piece *piece = &project->pieces[i];
        rewrite(&piece->fields, piece->op, true, from, to);
        for (int k = 0; k < piece->part_count; ++k) {
            char op[32];
            command_op_id(piece->parts[k], op, sizeof op, NULL, 0);
            rewrite(&piece->parts[k], op, false, from, to);
        }
    }
    for (int k = 0; k < project->command_count; ++k) {
        char op[32], id[64];
        command_op_id(project->commands[k], op, sizeof op, id, sizeof id);
        rewrite(&project->commands[k], op, false, from, to);
        if (!strcmp(id, from)) {
            char *quoted = sj_quote(to), *next = quoted ? sj_set(project->commands[k], "id", quoted) : NULL;
            if (next) { free(project->commands[k]); project->commands[k] = next; }
            free(quoted);
        }
    }
}

/* ---- files ----------------------------------------------------------- */

/* A file of at most 6 MiB: its base64 (8 MiB) fits the scene's 16 MiB
 * command with room for the rest of the screen, and a project carrying it
 * still saves and loads in well under a second. */
enum { FILE_LIMIT = 6 << 20 };

/* A path as typed, or as a terminal pastes a dragged file: ~ expanded,
 * surrounding quotes and escaped spaces undone, trailing blanks dropped. */
void file_path_clean(const char *path, char *full, size_t capacity)
{
    const char *home = getenv("HOME");
    while (*path == ' ' || *path == '\t') ++path;
    if (path[0] == '~' && path[1] == '/' && home) snprintf(full, capacity, "%s%s", home, path + 1);
    else snprintf(full, capacity, "%s", path);
    size_t n = strlen(full);
    while (n && (full[n - 1] == ' ' || full[n - 1] == '\n' || full[n - 1] == '\r' || full[n - 1] == '\t')) full[--n] = 0;
    if (n >= 2 && (full[0] == '\'' || full[0] == '"') && full[n - 1] == full[0]) { memmove(full, full + 1, n - 2); full[n - 2] = 0; }
    for (char *p = full; *p; ++p) if (p[0] == '\\' && p[1] == ' ') memmove(p, p + 1, strlen(p));
}

unsigned char *file_bytes(const char *path, char *why, size_t capacity, size_t *count, char *full, size_t full_capacity)
{
    file_path_clean(path, full, full_capacity);
    struct stat info;
    if (stat(full, &info)) { snprintf(why, capacity, "Cannot read %s: %s.", full, strerror(errno)); return NULL; }
    if (S_ISDIR(info.st_mode)) { snprintf(why, capacity, "%s is a folder, not a file.", full); return NULL; }
    if (!S_ISREG(info.st_mode)) { snprintf(why, capacity, "%s is not a regular file.", full); return NULL; }
    if (info.st_size > FILE_LIMIT) {
        snprintf(why, capacity, "%s is %.1f MiB; files up to %d MiB are taken, because the screen keeps the file in its scene document.",
                 full, (double)info.st_size / (1 << 20), FILE_LIMIT >> 20);
        return NULL;
    }
    FILE *file = fopen(full, "rb");
    if (!file) { snprintf(why, capacity, "Cannot read %s: %s.", full, strerror(errno)); return NULL; }
    unsigned char *data = malloc(FILE_LIMIT + 1);
    const size_t n = data ? fread(data, 1, FILE_LIMIT + 1, file) : 0;
    const bool failed = data && ferror(file);
    fclose(file);
    if (!data || failed) { free(data); snprintf(why, capacity, "Cannot read %s.", full); return NULL; }
    if (n > FILE_LIMIT) { free(data); snprintf(why, capacity, "%s is larger than %d MiB.", full, FILE_LIMIT >> 20); return NULL; }
    if (!n) { free(data); snprintf(why, capacity, "%s is empty.", full); return NULL; }
    *count = n;
    return data;
}

char *base64_of(const unsigned char *data, size_t count)
{
    static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char *out = malloc((count + 2) / 3 * 4 + 1);
    if (!out) return NULL;
    size_t o = 0;
    for (size_t i = 0; i < count; i += 3) {
        const uint32_t v = (uint32_t)data[i] << 16 | (i + 1 < count ? (uint32_t)data[i + 1] << 8 : 0) | (i + 2 < count ? data[i + 2] : 0);
        out[o++] = alphabet[v >> 18 & 63];
        out[o++] = alphabet[v >> 12 & 63];
        out[o++] = i + 1 < count ? alphabet[v >> 6 & 63] : '=';
        out[o++] = i + 2 < count ? alphabet[v & 63] : '=';
    }
    out[o] = 0;
    return out;
}

char *file_base64(const char *path, char *why, size_t capacity, size_t *bytes)
{
    char full[1024];
    size_t count = 0;
    unsigned char *data = file_bytes(path, why, capacity, &count, full, sizeof full);
    if (!data) return NULL;
    char *out = base64_of(data, count);
    free(data);
    if (!out) { snprintf(why, capacity, "Out of memory."); return NULL; }
    if (bytes) *bytes = count;
    return out;
}

/* ---- the Studio's actions -------------------------------------------- */

void resource_select(Studio *studio, int index)
{
    studio->selected = -1;
    studio->part = -1;
    studio->resource = index;
    studio->desk.focus = -1;
    studio->desk.scroll = 0;
    studio->editing = false;
    studio->key_lane = studio->key_index = -1;
    studio->bar_shelf = false;
}

typedef struct Creation { const char *command; const Row *assign; const char *id; } Creation;

static void apply_create(Studio *studio, void *context)
{
    const Creation *creation = context;
    project_command_put(&studio->project, studio->project.command_count, creation->command);
    if (!creation->assign) return;
    /* The value it was made for names it. */
    char **target = creation->assign->resource && studio->resource >= 0 ? &studio->project.commands[studio->resource] : desk_target(studio, NULL);
    char *quoted = sj_quote(creation->id), *next = quoted ? sj_set(*target, creation->assign->path, quoted) : NULL;
    if (next) { free(*target); *target = next; }
    free(quoted);
}

bool resource_create(Studio *studio, const char *op, const char *path, const Row *assign)
{
    char why[600], id[64];
    size_t bytes = 0;
    char *base64 = NULL;
    if (path && path[0]) {
        base64 = file_base64(path, why, sizeof why, &bytes);
        if (!base64) { studio_status(studio, true, "%s", why); return false; }
    }
    resource_new_id(&studio->project, op, id, sizeof id);
    char *command = resource_seed(&studio->project, op, id, base64, why, sizeof why);
    free(base64);
    if (!command) { studio_status(studio, true, "%s", why); return false; }
    const Row copy = assign ? *assign : (Row){0};
    Creation creation = {command, assign ? &copy : NULL, id};
    char what[80];
    snprintf(what, sizeof what, "new %s", op);
    const bool ok = stage_try(studio, apply_create, &creation, what);
    free(command);
    if (!ok) return false;
    if (assign) studio_status(studio, false, "%s made and named by %s. Edit it under RESOURCES (press Escape for the screen).", id, copy.label);
    else {
        resource_select(studio, studio->project.command_count - 1);
        if (bytes) studio_status(studio, false, "%s made from %zu bytes. Any element that takes a %s can name it.", id, bytes, op);
        else studio_status(studio, false, "%s made. Any element that takes a %s can name it.", id, op);
    }
    return true;
}

/* The screen's own material that is one stock material and nothing more:
 * its id. `skip` is a command that is not looked at (a resource cannot
 * name itself). */
static bool plain_stock(const Project *project, const char *stock, int skip, char *out, size_t capacity)
{
    const Op *op = vocab_op("material");
    for (int k = 0; op && k < project->command_count; ++k) {
        char kind[32], id[64], held[64] = "";
        if (k == skip) continue;
        command_op_id(project->commands[k], kind, sizeof kind, id, sizeof id);
        if (strcmp(kind, "material") || !id[0]) continue;
        char *value = sj_get(project->commands[k], "stock");
        bool same = value && sj_string(value, held, sizeof held) && !strcmp(held, stock);
        free(value);
        for (int f = 0; same && f < op->field_count; ++f) {
            const char *name = op->fields[f].name;
            if (!strcmp(name, "id") || !strcmp(name, "stock") || strchr(name, '.')) continue;
            char *other = sj_get(project->commands[k], name);
            if (other) same = false;
            free(other);
        }
        if (same) { snprintf(out, capacity, "%s", id); return true; }
    }
    return false;
}

/* A stock material picked by name for a value: the screen's own material
 * that is exactly that stock when it holds one, a new one under the
 * stock's name otherwise. The value then names it. */
bool resource_stock_material(Studio *studio, const char *stock, const Row *assign)
{
    char id[64];
    const Row copy = *assign;
    if (plain_stock(&studio->project, stock, copy.resource ? studio->resource : -1, id, sizeof id)) {
        char *quoted = sj_quote(id);
        const bool set = quoted && form_set(studio, &copy, quoted);
        free(quoted);
        if (set) studio_status(studio, false, "%s names %s, the screen's own %s material.", copy.label, id, stock);
        return set;
    }
    snprintf(id, sizeof id, "%s", stock);
    for (int number = 2; id_taken(&studio->project, id) && number < 100000; ++number) snprintf(id, sizeof id, "%s%d", stock, number);
    SjBuffer out = {0};
    sj_puts(&out, "{\"op\":\"material\",\"id\":");
    sj_put_string(&out, id);
    sj_puts(&out, ",\"stock\":");
    sj_put_string(&out, stock);
    sj_puts(&out, "}");
    char *command = sj_take(&out);
    if (!command) return false;
    Creation creation = {command, &copy, id};
    char what[80];
    snprintf(what, sizeof what, "material %s", stock);
    const bool ok = stage_try(studio, apply_create, &creation, what);
    free(command);
    if (ok) studio_status(studio, false, "%s made, one of the screen's own materials, and named by %s. Edit it under RESOURCES.", id, copy.label);
    return ok;
}

static void apply_delete(Studio *studio, void *context)
{
    (void)context;
    project_command_put(&studio->project, studio->resource, NULL);
    studio->resource = -1;
}

void resource_delete(Studio *studio)
{
    if (studio->resource < 0 || studio->resource >= studio->project.command_count) return;
    char id[64], users[400];
    command_op_id(studio->project.commands[studio->resource], NULL, 0, id, sizeof id);
    const int n = resource_consumers(&studio->project, id, users, sizeof users);
    if (n) { studio_status(studio, true, "%s is named by %s: change %s first.", id, users, n == 1 ? "that" : "those"); return; }
    const int was = studio->resource;
    if (stage_try(studio, apply_delete, NULL, "remove")) studio_status(studio, false, "%s removed.", id);
    else studio->resource = was;
}

typedef struct Renaming { char from[64], to[64]; } Renaming;

static void apply_rename(Studio *studio, void *context)
{
    const Renaming *renaming = context;
    resource_rename_in(&studio->project, renaming->from, renaming->to);
}

void resource_rename(Studio *studio, const char *to)
{
    if (studio->resource < 0 || studio->resource >= studio->project.command_count) return;
    Renaming renaming;
    command_op_id(studio->project.commands[studio->resource], NULL, 0, renaming.from, sizeof renaming.from);
    const size_t n = strlen(to);
    bool ok = n >= 1 && n <= 63;
    for (const char *p = to; *p && ok; ++p)
        ok = (*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '_' || *p == '-' || *p == '.';
    if (!ok) { studio_status(studio, true, "An id is 1 to 63 of A-Z a-z 0-9 _ - ."); return; }
    if (!strcmp(to, renaming.from)) return;
    if (id_taken(&studio->project, to)) { studio_status(studio, true, "%s is taken.", to); return; }
    snprintf(renaming.to, sizeof renaming.to, "%s", to);
    if (stage_try(studio, apply_rename, &renaming, "rename")) studio_status(studio, false, "%s is now %s, wherever it is named.", renaming.from, to);
}

void resource_load_file(Studio *studio, const char *path)
{
    if (studio->resource < 0 || studio->resource >= studio->project.command_count) return;
    char op[32], why[600];
    command_op_id(studio->project.commands[studio->resource], op, sizeof op, NULL, 0);
    const char *field = resource_file_field(vocab_op(op));
    if (!field) return;
    size_t bytes = 0;
    char *base64 = file_base64(path, why, sizeof why, &bytes);
    if (!base64) { studio_status(studio, true, "%s", why); return; }
    char *quoted = sj_quote(base64);
    free(base64);
    Row row = {.kind = ROW_VALUE, .resource = true, .value_kind = FIELD_STRING};
    snprintf(row.path, sizeof row.path, "%s", field);
    snprintf(row.label, sizeof row.label, "%s", field);
    const bool ok = quoted && form_set(studio, &row, quoted);
    free(quoted);
    if (ok) studio_status(studio, false, "%zu bytes read into %s.", bytes, field);
}
