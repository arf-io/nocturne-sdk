/* Nocturne Studio: where the work is made.
 *
 * One component draws the whole desk: a shelf of materials, the stage (the
 * project as a live scene), the material desk, the timeline and the code
 * sheet. Everything on the stage is the SDK's own output; the Studio only
 * edits the document it is compiled from. */
#include "studio.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HIT_SHELF = 1, HIT_LAYER, HIT_STAGE, HIT_HANDLE, HIT_MODE, HIT_LANG, HIT_SHEET, HIT_DESK, HIT_SHELF_AREA, HIT_BUTTON,
       HIT_SHELF_GROUP, HIT_SHELF_FILTER, HIT_BAR_TAB, HIT_SHELF_PACK };
enum { AREA_STAGE, AREA_DESK, AREA_TIME };

int timeline_hit_time(void);
int timeline_hit_key(void);
int timeline_hit_play(void);
int timeline_hit_loop(void);
void key_move(Studio *studio, int lane, int key, double seconds);
void key_ease(Studio *studio, int lane, int key);

static int area;

/* ---- geometry -------------------------------------------------------- */

void piece_box(const Studio *studio, const Piece *piece, int box[4])
{
    static const char *const names[4] = {"x", "y", "width", "height"};
    box[0] = piece->x; box[1] = piece->y; box[2] = piece->w; box[3] = piece->h;
    if (!piece->motion) return;
    for (int k = 0; k < 4; ++k) {
        char *track = sj_get(piece->motion, names[k]);
        Lane lane;
        if (track && lane_read(track, &lane)) box[k] = (int)floor(lane_sample(&lane, studio->playhead) + 0.5);
        free(track);
    }
    if (box[2] < 1) box[2] = 1;
    if (box[3] < 1) box[3] = 1;
}

static bool box_has(const int box[4], int cx, int cy)
{
    return cx >= box[0] && cx < box[0] + box[2] && cy >= box[1] && cy < box[1] + box[3];
}

/* The topmost piece drawn at a design cell, or the next one beneath `below` (wrapping). */
static int piece_under(const Studio *studio, int cx, int cy, int below)
{
    int first = -1, after = -1;
    bool passed = below < 0;
    for (int i = studio->project.count - 1; i >= 0; --i) {
        int box[4];
        piece_box(studio, &studio->project.pieces[i], box);
        if (!box_has(box, cx, cy)) { if (i == below) passed = true; continue; }
        if (first < 0) first = i;
        if (passed && after < 0 && i != below) after = i;
        if (i == below) passed = true;
    }
    return after >= 0 ? after : first;
}

static int piece_at(const Studio *studio, int cx, int cy) { return piece_under(studio, cx, cy, -1); }

static void select_piece(Studio *studio, int index)
{
    if (studio->resource >= 0 || studio->pending_op[0]) {
        studio->resource = -1;
        studio->pending_op[0] = 0;
        studio->desk.focus = -1;
        studio->editing = false;
    }
    studio->bar_shelf = index < 0;
    if (studio->selected != index) {
        studio->part = -1;
        studio->desk.focus = -1;
        studio->desk.scroll = 0;
        studio->editing = false;
        studio->key_lane = studio->key_index = -1;
    }
    studio->selected = index;
}

/* Pull a moving edge onto anything it nearly lines up with. */
static bool snap(int *start, int size, const int *lines, int count, int *guide)
{
    for (int i = 0; i < count; ++i) {
        const int line = lines[i];
        const int offsets[3] = {0, size, size / 2};
        for (int k = 0; k < 3; ++k) {
            const int delta = line - (*start + offsets[k]);
            if (delta >= -1 && delta <= 1) { *start += delta; *guide = line; return true; }
        }
    }
    return false;
}

static void snap_piece(Studio *studio, Piece *piece)
{
    int xs[3 + PROJECT_PIECES * 2], ys[3 + PROJECT_PIECES * 2], nx = 0, ny = 0;
    xs[nx++] = 0; xs[nx++] = studio->project.columns / 2; xs[nx++] = studio->project.columns;
    ys[ny++] = 0; ys[ny++] = studio->project.rows / 2; ys[ny++] = studio->project.rows;
    for (int i = 0; i < studio->project.count; ++i) {
        const Piece *other = &studio->project.pieces[i];
        if (other == piece) continue;
        xs[nx++] = other->x; xs[nx++] = other->x + other->w;
        ys[ny++] = other->y; ys[ny++] = other->y + other->h;
    }
    studio->guide_x_on = snap(&piece->x, piece->w, xs, nx, &studio->guide_x);
    studio->guide_y_on = snap(&piece->y, piece->h, ys, ny, &studio->guide_y);
}

/* ---- edits ----------------------------------------------------------- */

typedef struct Placement { const Starter *starter; int x, y; bool under; } Placement;

static void apply_place(Studio *studio, void *context)
{
    const Placement *placement = context;
    const Starter *starter = placement->starter;
    /* A piece larger than the screen is cut to it. */
    const int w = starter->w < studio->project.columns ? starter->w : studio->project.columns;
    const int h = starter->h < studio->project.rows ? starter->h : studio->project.rows;
    Piece *piece = project_add(&studio->project, starter->op, "{}", placement->x - w / 2, placement->y - h / 2, w, h);
    if (!piece) return;
    if (piece->x + piece->w > studio->project.columns) piece->x = studio->project.columns - piece->w;
    if (piece->y + piece->h > studio->project.rows) piece->y = studio->project.rows - piece->h;
    if (piece->x < 0) piece->x = 0;
    if (piece->y < 0) piece->y = 0;
    char *fields = starter_resolve(starter->fields, studio->project.story, piece->id);
    if (fields) piece_set_fields(piece, fields);
    free(fields);
    if (starter->commands) {
        /* What the piece brings with it: resources it names and elements inside it. */
        char *parts = starter_resolve(starter->commands, studio->project.story, piece->id);
        piece_set_parts(piece, parts);
        free(parts);
    }
    studio->selected = studio->project.count - 1;
    /* Atmosphere goes beneath everything already placed, so it never covers the work. */
    if (placement->under)
        while (studio->selected > 0) studio->selected = project_reorder(&studio->project, studio->selected, -1);
}

/* Place a starter at the centre of what the stage shows, selected. */
static void place(Studio *studio, int starter_index)
{
    const Starter *starter = starter_at(starter_index);
    if (!starter) return;
    const int view_cols = studio->view_cols > 0 ? studio->view_cols : studio->project.columns;
    const int view_rows = studio->view_rows > 0 ? studio->view_rows : studio->project.rows;
    Placement placement = {starter, studio->pan_x + view_cols / 2, studio->pan_y + view_rows / 2, !strcmp(starter->group, "ATMOSPHERE")};
    const int before = studio->selected;
    if (stage_try(studio, apply_place, &placement, starter->label)) {
        studio->desk.focus = -1;
        studio->desk.scroll = 0;
        studio->bar_shelf = false;
        studio_status(studio, false, placement.under ? "%s placed beneath the other pieces. Drag it, pull its handles, or change it on the desk."
                                                     : "%s placed. Drag it, pull its handles, or change it on the desk.", starter->label);
    } else studio->selected = before;
}

/* ---- a model from a file --------------------------------------------- */

bool looks_like_obj_path(const char *text, size_t length)
{
    char path[1024];
    const char *newline = length ? memchr(text, '\n', length) : NULL;
    if (!length || length >= sizeof path || (newline && newline != text + length - 1)) return false;
    memcpy(path, text, length);
    path[length] = 0;
    char full[1024];
    file_path_clean(path, full, sizeof full);
    const size_t n = strlen(full);
    return n > 4 && full[n - 4] == '.' && (full[n - 3] | 0x20) == 'o' && (full[n - 2] | 0x20) == 'b' && (full[n - 1] | 0x20) == 'j';
}

typedef struct ModelLoad { int piece; const char *base64; bool colored; } ModelLoad;

/* The Model's mesh becomes the file, wherever the Model names it from: one of
 * its parts, or one of the screen's resources. The camera fits it. */
static void apply_model(Studio *studio, void *context)
{
    const ModelLoad *load = context;
    Piece *piece = &studio->project.pieces[load->piece];
    char id[64] = "";
    char *named = sj_get(piece->fields, "mesh");
    if (!named || !sj_string(named, id, sizeof id) || !id[0]) snprintf(id, sizeof id, "%s-mesh", piece->id);
    free(named);
    SjBuffer out = {0};
    sj_puts(&out, "{\"op\":\"mesh\",\"id\":");
    sj_put_string(&out, id);
    sj_puts(&out, ",\"objBase64\":");
    sj_put_string(&out, load->base64);
    sj_puts(&out, "}");
    char *mesh = sj_take(&out);
    if (!mesh) return;
    bool placed = false;
    for (int k = 0; k < piece->part_count && !placed; ++k) {
        char part[64];
        command_op_id(piece->parts[k], NULL, 0, part, sizeof part);
        if (strcmp(part, id)) continue;
        free(piece->parts[k]);
        piece->parts[k] = sj_dup(mesh);
        placed = true;
    }
    const int command = placed ? -1 : project_command_find(&studio->project, id);
    if (command >= 0) placed = project_command_put(&studio->project, command, mesh);
    if (!placed) {
        /* A Model with no mesh of its own yet: the file becomes its part. */
        char *parts = piece_parts_json(piece);
        SjBuffer list = {0};
        sj_puts(&list, "[");
        if (parts && strcmp(parts, "[]")) { sj_put(&list, parts + 1, strlen(parts) - 2); sj_puts(&list, ","); }
        sj_puts(&list, mesh);
        sj_puts(&list, "]");
        char *joined = sj_take(&list);
        if (joined) piece_set_parts(piece, joined);
        free(joined); free(parts);
    }
    char *quoted = sj_quote(id);
    char *fields = quoted ? sj_set(piece->fields, "mesh", quoted) : NULL;
    char *fitted = fields ? sj_set(fields, "distance", "0") : NULL;
    /* A real model is drawn as its faces (its edges would cover them); its own colours, when it has them, untinted. */
    char *drawn = fitted ? sj_set(fitted, "draw", "\"faces\"") : NULL;
    char *tinted = drawn && load->colored ? sj_set(drawn, "tint", "\"#ffffff\"") : NULL;
    if (tinted) piece_set_fields(piece, tinted);
    else if (drawn) piece_set_fields(piece, drawn);
    free(quoted); free(fields); free(fitted); free(drawn); free(tinted); free(mesh);
}

bool model_load_obj(Studio *studio, const char *path)
{
    char why[600], full[1024];
    size_t count = 0;
    unsigned char *data = file_bytes(path, why, sizeof why, &count, full, sizeof full);
    if (!data) { studio_status(studio, true, "%s", why); return false; }
    const char *name = strrchr(full, '/') ? strrchr(full, '/') + 1 : full;
    if (memchr(data, 0, count)) {
        free(data);
        studio_status(studio, true, "%s holds a NUL byte: it is not an OBJ text file.", name);
        return false;
    }
    /* What it holds, for the status line; a file with no faces would draw nothing. */
    long vertices = 0, faces = 0;
    bool colored = false;
    for (size_t i = 0; i < count;) {
        size_t j = i;
        while (j < count && (data[j] == ' ' || data[j] == '\t')) ++j;
        if (j + 1 < count && (data[j + 1] == ' ' || data[j + 1] == '\t')) {
            vertices += data[j] == 'v';
            faces += data[j] == 'f';
            if (data[j] == 'v' && !colored) {
                /* "v x y z r g b": six numbers. */
                int words = 0;
                for (size_t k = j + 1; k < count && data[k] != '\n' && data[k] != '#'; ++k)
                    words += (data[k] != ' ' && data[k] != '\t' && data[k] != '\r') && (data[k - 1] == ' ' || data[k - 1] == '\t');
                colored = words == 6;
            }
        }
        while (i < count && data[i] != '\n') ++i;
        ++i;
    }
    if (!faces) {
        free(data);
        studio_status(studio, true, "%s has no faces (no f lines): there is nothing to draw.", name);
        return false;
    }
    char *base64 = base64_of(data, count);
    free(data);
    if (!base64) { studio_status(studio, true, "Out of memory."); return false; }
    /* Into the selected Model, or a new one from the shelf, which goes again if the file is refused. */
    const bool selected = studio->selected >= 0 && studio->selected < studio->project.count &&
                          !strcmp(studio->project.pieces[studio->selected].op, "model-view");
    Project before = {0};
    const int was_selected = studio->selected;
    if (!selected) project_copy(&before, &studio->project);
    if (!selected) {
        int starter = -1;
        for (int k = 0; k < starter_count() && starter < 0; ++k)
            if (!strcmp(starter_at(k)->op, "model-view")) starter = k;
        const int count = studio->project.count;
        if (starter >= 0) place(studio, starter);
        if (studio->project.count == count) { free(base64); project_clear(&before); return false; }
    }
    studio->part = -1;
    ModelLoad load = {studio->selected, base64, colored};
    const bool ok = stage_try(studio, apply_model, &load, name);
    free(base64);
    /* The scene's refusal names the command; the file's own fault reads better alone. */
    const char *fault = ok ? NULL : strstr(studio->status, "OBJ ");
    if (fault) {
        char reason[300];
        snprintf(reason, sizeof reason, "%s", fault);
        studio_status(studio, true, "%s: %s", name, reason);
    }
    if (!ok && !selected) {
        /* The Model placed for it goes too: what is left is the screen as it was. */
        project_clear(&studio->project);
        studio->project = before;
        studio->selected = was_selected;
        stage_rebuild(studio);
        history_push(&studio->history, &studio->project);
    } else if (!selected) project_clear(&before);
    if (ok) studio_status(studio, false, "%s: %ld vertices, %ld faces, %zu KiB, in %s; the camera fits it.", name, vertices, faces,
                          (count + 1023) / 1024, studio->project.pieces[studio->selected].id);
    return ok;
}

static void apply_remove(Studio *studio, void *context)
{
    (void)context;
    /* Its resources leave with it: commands whose id begins "<id>-". */
    const Piece *piece = &studio->project.pieces[studio->selected];
    char prefix[64];
    snprintf(prefix, sizeof prefix, "%s-", piece->id);
    for (int k = studio->project.command_count - 1; k >= 0; --k) {
        char *name = sj_get(studio->project.commands[k], "id"), id[64] = "";
        if (name) sj_string(name, id, sizeof id);
        free(name);
        if (!strncmp(id, prefix, strlen(prefix))) project_command_put(&studio->project, k, NULL);
    }
    project_remove(&studio->project, studio->selected);
    studio->selected = -1;
}

static void apply_duplicate(Studio *studio, void *context)
{
    (void)context;
    const Piece source = studio->project.pieces[studio->selected];
    Piece *copy = project_add(&studio->project, source.op, source.fields, source.x + 2, source.y + 1, source.w, source.h);
    if (!copy) return;
    if (source.motion) piece_set_motion(copy, source.motion);
    copy->data = source.data ? sj_dup(source.data) : NULL;
    /* Its parts come too, under the copy's own ids. */
    char id[48];
    snprintf(id, sizeof id, "%s", copy->id);
    snprintf(copy->id, sizeof copy->id, "%s", source.id);
    char *parts = piece_parts_json(&source);
    piece_set_parts(copy, parts);
    free(parts);
    piece_rename(copy, id);
    studio->selected = studio->project.count - 1;
}

static void apply_nothing(Studio *studio, void *context) { (void)studio; (void)context; }

static void commit(Studio *studio)
{
    timeline_settle(studio);
    history_push(&studio->history, &studio->project);
    studio->unsaved = studio->edited = true;
    studio->code_stale = true;
}

static void slot_update(Studio *studio, const Piece *piece)
{
    char *json = piece_slot(piece);
    if (json && !stage_command(studio, json)) studio->rebuild = true;
    free(json);
}

static void undo(Studio *studio, bool redo)
{
    const bool ok = redo ? history_redo(&studio->history, &studio->project) : history_undo(&studio->history, &studio->project);
    if (!ok) { studio_status(studio, false, redo ? "Nothing to redo." : "Nothing to undo."); return; }
    if (studio->selected >= studio->project.count) studio->selected = -1;
    studio->rebuild = true;
    studio->unsaved = studio->edited = true;
    studio->code_stale = true;
    studio_status(studio, false, redo ? "Redone." : "Undone.");
}

bool studio_save(Studio *studio)
{
    if (!studio->file_given) return library_save(studio);
    char *text = project_save(&studio->project);
    char *pretty = text ? sj_pretty(text, 1) : NULL;
    FILE *file = pretty ? fopen(studio->file, "w") : NULL;
    const bool ok = file && fputs(pretty, file) >= 0;
    if (file) fclose(file);
    free(text);
    free(pretty);
    if (ok) { studio->unsaved = studio->edited = false; studio_status(studio, false, "Saved %s", studio->file); }
    else studio_status(studio, true, "Could not write %s", studio->file);
    return ok;
}

bool studio_open(Studio *studio, const char *path)
{
    studio->natural = 0.0;
    FILE *file = fopen(path, "r");
    if (!file) return false;
    SjBuffer text = {0};
    char chunk[4096];
    size_t n;
    while ((n = fread(chunk, 1, sizeof chunk, file)) > 0) sj_put(&text, chunk, n);
    fclose(file);
    char *json = sj_take(&text), error[120] = "";
    const bool ok = json && project_load(&studio->project, json, error, sizeof error);
    free(json);
    if (!ok) { studio_status(studio, true, "%s: %s", path, error); return false; }
    /* Whether the public Gallery may show it is the person's answer, kept with their screens in the library: a
     * file from anywhere else does not answer it for them. */
    if (!library_holds(path)) studio->project.share[0] = studio->project.share_date[0] = 0;
    /* Another project: what an import read belonged to the one before. */
    free(studio->import_report);
    studio->import_report = NULL;
    snprintf(studio->file, sizeof studio->file, "%s", path);
    history_clear(&studio->history);
    history_push(&studio->history, &studio->project);
    studio->selected = -1;
    studio->rebuild = true;
    studio->code_stale = true;
    studio->unsaved = studio->edited = false;
    nk_story_set(studio->project.story, studio->now);
    timeline_settle(studio);
    return true;
}

/* ---- the samples ------------------------------------------------------ */

extern const char embedded_samples_json[];

/* The samples of samples.json, then every Gallery screen (apps/exhibits/ORDER). */
static int json_sample_count(void)
{
    static int count = -1;
    if (count < 0) {
        count = 0;
        for (;; ++count) {
            char path[16];
            snprintf(path, sizeof path, "%d.sample", count);
            char *slug = sj_get(embedded_samples_json, path);
            if (!slug) break;
            free(slug);
        }
    }
    return count;
}

int sample_count(void) { return json_sample_count() + example_count(); }

bool sample_info(int index, char *slug, size_t slug_size, char *name, size_t name_size, char *note, size_t note_size)
{
    if (index >= json_sample_count()) {
        char line[400];
        if (!example_info(index - json_sample_count(), slug, slug_size, name, name_size, line, sizeof line)) return false;
        snprintf(note, note_size, "From the Gallery: %s Its feed runs on the stage, as it does in the Gallery.", line);
        return true;
    }
    char path[24];
    snprintf(path, sizeof path, "%d.sample", index);
    char *text = sj_get(embedded_samples_json, path);
    const bool ok = text && sj_string(text, slug, slug_size);
    free(text);
    if (!ok) return false;
    snprintf(path, sizeof path, "%d.name", index);
    text = sj_get(embedded_samples_json, path);
    if (!text || !sj_string(text, name, name_size)) name[0] = 0;
    free(text);
    snprintf(path, sizeof path, "%d.note", index);
    text = sj_get(embedded_samples_json, path);
    if (!text || !sj_string(text, note, note_size)) note[0] = 0;
    free(text);
    return true;
}

int sample_find(const char *slug)
{
    for (int i = 0; i < sample_count(); ++i) {
        char name[48], title[64], note[16];
        if (sample_info(i, name, sizeof name, title, sizeof title, note, sizeof note) && !strcmp(name, slug)) return i;
    }
    return -1;
}

bool studio_open_sample(Studio *studio, int index)
{
    char path[16], slug[48], error[240] = "";
    bool ok;
    if (index >= json_sample_count()) {
        /* A Gallery screen: one piece holding the whole document, with its feed. */
        char title[96], line[400];
        if (!example_info(index - json_sample_count(), slug, sizeof slug, title, sizeof title, line, sizeof line)) return false;
        Project made;
        ok = example_project(index - json_sample_count(), &made, error, sizeof error);
        if (ok) { project_clear(&studio->project); studio->project = made; }
        else project_clear(&made);
    } else {
        snprintf(path, sizeof path, "%d", index);
        char *json = sj_get(embedded_samples_json, path);
        char *text = json ? sj_get(json, "sample") : NULL;
        if (!text || !sj_string(text, slug, sizeof slug)) slug[0] = 0;
        free(text);
        ok = json && project_load(&studio->project, json, error, sizeof error);
        free(json);
    }
    if (!ok) { studio_status(studio, true, "sample %s: %s", slug, error); return false; }
    free(studio->import_report);
    studio->import_report = NULL;
    snprintf(studio->file, sizeof studio->file, "%s.nocturne.json", slug);
    studio->file_given = false;
    studio->library_file[0] = 0;
    studio->share_asked = false;
    history_clear(&studio->history);
    history_push(&studio->history, &studio->project);
    studio->selected = -1;
    studio->part = -1;
    studio->rebuild = true;
    studio->code_stale = true;
    studio->unsaved = studio->edited = false;
    studio->pan_x = studio->pan_y = 0;
    studio->playhead = studio->play_from = 0.0;
    studio->play_from_wall = studio->now;
    studio->desk.focus = -1;
    studio->desk.scroll = 0;
    timeline_settle(studio);
    nk_story_set(studio->project.story, studio->now);
    studio_status(studio, false, "%s: what it shows and how is on the desk. Tab uses it; F2 comes back.", studio->project.name);
    return true;
}

static void export_project(Studio *studio)
{
    char directory[700], message[900];
    char base[600];
    snprintf(base, sizeof base, "%s", studio->file_given ? studio->file : studio->project.name);
    if (!studio->file_given)
        for (char *p = base; *p; ++p) *p = (char)((*p >= 'A' && *p <= 'Z') ? *p - 'A' + 'a' : (*p == ' ' || *p == '/') ? '-' : *p);
    char *dot = strstr(base, ".nocturne.json");
    if (dot) *dot = 0;
    snprintf(directory, sizeof directory, "%s-export", base);
    codegen_export(&studio->project, directory, message, sizeof message);
#ifdef NK_WEB_PAGE
    /* The page hands the directory over as one zip of its name (site/src/js/downloads.mjs). */
    char made[720];
    const int n = snprintf(made, sizeof made, "exported to %s", directory);
    if (!strncmp(message, made, (size_t)n)) {
        studio_status(studio, false, "Exported %s.zip to your downloads%s", directory, message[n] ? message + n : ".");
        return;
    }
#endif
    studio_status(studio, strncmp(message, "exported", 8) != 0, "%s", message);
}

static void set_playing(Studio *studio, bool playing)
{
    studio->playing = playing;
    studio->play_from = studio->playhead;
    studio->play_from_wall = studio->now;
}

static void seek(Studio *studio, double seconds)
{
    studio->playhead = nk_clamp(seconds, 0.0, studio->project.seconds);
    studio->play_from = studio->playhead;
    studio->play_from_wall = studio->now;
}

/* ---- painting -------------------------------------------------------- */

static int button(Studio *studio, const NkInk *ink, int x, int y, const char *label, int id, int data, bool on)
{
    const NkStory *s = nk_now();
    const int n = nk_measure(label, 0) + 2;
    nk_fill(ink, x, y, n, 1, on ? nk_alpha(s->c, 0.92) : nk_alpha(s->raised, 0.9));
    nk_text(ink, x + 1, y, label, on ? s->ink : s->text);
    nk_hits_add(&studio->hits, ink, x, y, n, 1, id, data);
    return n + 1;
}

/* Whether a starter answers the shelf's filter: its label, op, group or hint, ignoring case. */
static bool shelf_matches(const Studio *studio, const Starter *starter)
{
    if (!studio->shelf_filter[0]) return true;
    const char *fields[4] = {starter->label, starter->op, starter->group, starter->hint};
    for (int f = 0; f < 4; ++f) {
        const char *hay = fields[f] ? fields[f] : "";
        for (const char *p = hay; *p; ++p) {
            size_t k = 0;
            while (studio->shelf_filter[k] && p[k] &&
                   (p[k] | 0x20) == (studio->shelf_filter[k] | 0x20)) ++k;
            if (!studio->shelf_filter[k]) return true;
        }
    }
    return false;
}

static bool shelf_shows(const Studio *studio, const Starter *starter, int group_index)
{
    if (!shelf_matches(studio, starter)) return false;
    return studio->shelf_filter[0] || !(studio->shelf_folded >> group_index & 1u);
}

/* The first starter the filter shows, or -1. */
static int shelf_first(const Studio *studio)
{
    for (int i = 0; i < starter_count(); ++i)
        if (shelf_matches(studio, starter_at(i))) return i;
    return -1;
}

static void paint_shelf(Studio *studio, const NkInk *ink, int x, int y, int w, int h)
{
    const NkStory *s = nk_now();
    const NtRgba none = {0, 0, 0, 0};
    nk_hits_add(&studio->hits, ink, x, y + 2, w, h - 2, HIT_SHELF_AREA, 0);   /* below the tabs */
    /* The filter line. */
    const bool filtering = studio->shelf_filter[0] != 0;
    if (studio->shelf_typing || filtering) nk_fill(ink, x + 1, y + 2, w - 2, 1, nk_alpha(studio->shelf_typing ? s->ink : s->raised, 0.9));
    nk_glyph(ink, x + 2, y + 2, "/", studio->shelf_typing ? s->c : s->faint, none);
    if (filtering || studio->shelf_typing) {
        const NkType typed = {.fg = s->bright, .max = w - 6};
        const int n = nk_type(ink, x + 4, y + 2, studio->shelf_filter, &typed);
        if (studio->shelf_typing && ((int)(ink->t * 2.0)) % 2 == 0) nk_glyph(ink, x + 4 + n, y + 2, "\xe2\x96\x8f", s->c, none);
    } else {
        const NkType hint = {.fg = s->faint, .max = w - 6};
        nk_type(ink, x + 4, y + 2, "type to filter", &hint);
    }
    nk_hits_add(&studio->hits, ink, x + 1, y + 2, w - 2, 1, HIT_SHELF_FILTER, 0);
    const int layers_h = studio->project.count ? (studio->project.count + 3 < h / 3 ? studio->project.count + 3 : h / 3) : 0;
    const int list_y = y + 4, list_h = h - 4 - layers_h;
    /* Keep the scroll within the list. */
    int total = 0, group_index = -1;
    const char *group = "";
    for (int i = 0; i < starter_count(); ++i) {
        const Starter *starter = starter_at(i);
        if (strcmp(group, starter->group)) { group = starter->group; ++group_index; total += 2; }
        if (shelf_shows(studio, starter, group_index)) ++total;
    }
    /* The packs come last: a heading and a row for each (or, while filtering, one row for the components that match). */
    int pack_matches = 0;
    if (filtering)
        for (int i = 0; i < pack_item_count(); ++i) {
            const PackItem *item = pack_item(i);
            const char *f = studio->shelf_filter;
            bool hit = false;
            for (const char *p = item->title; *p && !hit; ++p) {
                size_t k = 0;
                while (f[k] && p[k] && (p[k] | 32) == (f[k] | 32)) ++k;
                hit = !f[k];
            }
            pack_matches += hit;
        }
    total += filtering ? (pack_matches ? 3 : 0) : 2 + pack_group_count();
    if (studio->shelf_scroll > total - list_h) studio->shelf_scroll = total - list_h;
    if (studio->shelf_scroll < 0) studio->shelf_scroll = 0;
    int row = list_y - studio->shelf_scroll, shown = 0;
    group = "";
    group_index = -1;
    for (int i = 0; i < starter_count(); ++i) {
        const Starter *starter = starter_at(i);
        if (strcmp(group, starter->group)) {
            group = starter->group;
            ++group_index;
            /* A group header, unless the filter leaves it empty. */
            int matches = 0;
            for (int k = i; k < starter_count() && !strcmp(starter_at(k)->group, group); ++k)
                if (shelf_matches(studio, starter_at(k))) ++matches;
            if (!matches) continue;
            if (shown) ++row;
            const bool folded = !filtering && (studio->shelf_folded >> group_index & 1u);
            if (row >= list_y && row < list_y + list_h) {
                nk_glyph(ink, x + 2, row, folded ? "\xe2\x96\xb8" : "\xe2\x96\xbe", s->faint, none);
                nk_spaced(ink, x + 4, row, group, s->faint);
                if (folded) nk_textf(ink, x + w - 4, row, s->faint, "%d", matches);
                nk_hits_add(&studio->hits, ink, x + 1, row, w - 2, 1, HIT_SHELF_GROUP, group_index);
            }
            ++row;
            ++shown;
        }
        if (!shelf_shows(studio, starter, group_index)) continue;
        if (row >= list_y && row < list_y + list_h) {
            const NkType mark = {.fg = s->c, .max = 3};
            nk_type(ink, x + 2, row, starter->mark, &mark);
            const NkType label = {.fg = s->text, .max = w - 8};
            nk_type(ink, x + 6, row, starter->label, &label);
            nk_hits_add(&studio->hits, ink, x + 1, row, w - 2, 1, HIT_SHELF, i);
        }
        ++row;
    }
    if (!filtering || pack_matches) {
        if (shown) ++row;
        if (row >= list_y && row < list_y + list_h) nk_spaced(ink, x + 4, row, "PACKS", s->faint);
        ++row;
        for (int g = 0; g < (filtering ? 1 : pack_group_count()); ++g) {
            int components = 0;
            const PackItem *first = filtering ? NULL : pack_group(g, &components);
            char label[120];
            if (filtering) snprintf(label, sizeof label, "%d ready component%s", pack_matches, pack_matches == 1 ? "" : "s");
            else if (first) snprintf(label, sizeof label, "%s", first->pack_title);
            else continue;
            if (row >= list_y && row < list_y + list_h) {
                nk_glyph(ink, x + 2, row, "\xe2\x96\xa6", s->c, none);
                const NkType name = {.fg = s->text, .max = w - 12};
                nk_type(ink, x + 6, row, label, &name);
                if (!filtering) nk_textf(ink, x + w - 5, row, s->faint, "%3d", components);
                nk_hits_add(&studio->hits, ink, x + 1, row, w - 2, 1, HIT_SHELF_PACK, filtering ? -1 : g);
            }
            ++row;
            ++shown;
        }
    }
    if (filtering && !shown) {
        const NkType quiet = {.fg = s->faint, .max = w - 4};
        nk_type(ink, x + 2, list_y, "Nothing by that name.", &quiet);
    }
    if (!layers_h) return;
    const int ly = y + h - layers_h;
    for (int i = 0; i < w - 4; ++i) nk_glyph(ink, x + 2 + i, ly, "\xe2\x94\x80", s->line, none);
    nk_spaced(ink, x + 2, ly + 1, "LAYERS", s->dim);
    for (int k = 0; k < layers_h - 3 && k < studio->project.count; ++k) {
        const int index = studio->project.count - 1 - k;
        const Piece *piece = &studio->project.pieces[index];
        const bool chosen = index == studio->selected;
        if (chosen) nk_fill(ink, x + 1, ly + 3 + k, w - 2, 1, nk_alpha(s->raised, 0.95));
        const NkType label = {.fg = chosen ? s->bright : s->text, .max = w - 5};
        nk_type(ink, x + 2, ly + 3 + k, piece->id, &label);
        if (piece->motion || strstr(piece->fields, "\"track\"")) nk_glyph(ink, x + w - 3, ly + 3 + k, "\xe2\x97\x86", s->d, none);
        nk_hits_add(&studio->hits, ink, x + 1, ly + 3 + k, w - 2, 1, HIT_LAYER, index);
    }
}

/* The bar: tabs (the shelf, and the screen or the selection), then the shelf or the configurator. */
static void paint_bar(Studio *studio, const NkInk *ink, int x, int y, int w, int h)
{
    const NkStory *s = nk_now();
    nk_glass(ink, x, y, w, h, s->deep, 0.80);
    const bool shelf = studio->bar_shelf || studio->shelf_typing;
    char second[80];
    if (studio->pending_op[0]) snprintf(second, sizeof second, "new %s", studio->pending_op);
    else if (studio->resource >= 0 && studio->resource < studio->project.command_count)
        command_op_id(studio->project.commands[studio->resource], NULL, 0, second, sizeof second);
    else if (studio->selected >= 0 && studio->selected < studio->project.count) snprintf(second, sizeof second, "%s", studio->project.pieces[studio->selected].id);
    else snprintf(second, sizeof second, "SCREEN");
    const char *tabs[2] = {"SHELF", second};
    int tx = x + 1;
    for (int i = 0; i < 2; ++i) {
        char tab[96];
        snprintf(tab, sizeof tab, " %s ", tabs[i]);
        const bool on = (i == 0) == shelf;
        const int room = x + w - 1 - tx, n = nk_measure(tab, 0) < room ? nk_measure(tab, 0) : room;
        if (n < 3) break;
        nk_fill(ink, tx, y + 1, n, 1, on ? nk_alpha(s->c, 0.92) : nk_alpha(s->raised, 0.9));
        const NkType words = {.fg = on ? s->ink : s->text, .max = n};
        nk_type(ink, tx, y + 1, tab, &words);
        nk_hits_add(&studio->hits, ink, tx, y + 1, n, 1, HIT_BAR_TAB, i);
        tx += n + 1;
    }
    if (shelf) { paint_shelf(studio, ink, x, y, w, h); return; }
    nk_hits_add(&studio->hits, ink, x, y + 2, w, h - 2, HIT_DESK, 0);
    desk_paint(studio, ink, x, y + 3, w, h - 3);
}

static NtRgba parse_color(const char *text, NtRgba fallback)
{
    unsigned r, g, b;
    if (text[0] == '#' && sscanf(text + 1, "%2x%2x%2x", &r, &g, &b) == 3) return (NtRgba){(uint8_t)r, (uint8_t)g, (uint8_t)b, 255};
    return fallback;
}

/* The design is drawn at one cell per cell. When it is larger than the stage
 * the stage shows part of it, from (pan_x, pan_y), with scroll bars on the
 * canvas edges and the visible ranges written under it. */
static void paint_stage(Studio *studio, const NkInk *ink, int x, int y, int w, int h)
{
    const NkStory *s = nk_now();
    const NtRgba none = {0, 0, 0, 0};
    const Project *project = &studio->project;
    studio->stage_x = x; studio->stage_y = y; studio->stage_w = w; studio->stage_h = h;
    const NkInk clip = nk_sub(ink, x, y, w, h);
    nk_hits_add(&studio->hits, &clip, 0, 0, w, h, HIT_STAGE, 0);

    /* Room for the canvas: rulers above and to the left, a line of ranges below. */
    const int room_w = w - 6 > 4 ? w - 6 : 4, room_h = h - 4 > 2 ? h - 4 : 2;
    const int vc = project->columns < room_w ? project->columns : room_w, vr = project->rows < room_h ? project->rows : room_h;
    if (studio->pan_x > project->columns - vc) studio->pan_x = project->columns - vc;
    if (studio->pan_y > project->rows - vr) studio->pan_y = project->rows - vr;
    if (studio->pan_x < 0) studio->pan_x = 0;
    if (studio->pan_y < 0) studio->pan_y = 0;
    const int lx = 4 + (room_w - vc) / 2, ly = 2 + (room_h - vr) / 2;     /* the view, stage-local */
    studio->view_cols = vc; studio->view_rows = vr;
    studio->view_x = x + lx; studio->view_y = y + ly;
    studio->canvas_x = x + lx - studio->pan_x;
    studio->canvas_y = y + ly - studio->pan_y;
    const int ox = lx - studio->pan_x, oy = ly - studio->pan_y;          /* design (0, 0), stage-local */
    const bool wide = project->columns > vc, tall = project->rows > vr;

    /* The mat the canvas rests on, with rulers in design cells. */
    nk_glass(&clip, lx - 4, ly - 2, vc + 7, vr + 4, s->deep, 0.55);
    for (int i = (studio->pan_x / 10 + 1) * 10; i < studio->pan_x + vc; i += 10)
        if (i - studio->pan_x + 1 + nk_measure("0000", 0) <= vc) nk_textf(&clip, ox + i + 1, ly - 2, s->faint, "%d", i);
    for (int j = studio->pan_y; j < studio->pan_y + vr; ++j)
        if (j % 5 == 0) nk_textf(&clip, lx - 4, oy + j, s->faint, "%3d", j);
    const NkFrame edge = {.line = s->line};
    nk_frame(&clip, lx - 1, ly - 1, vc + 2, vr + 2, &edge);
    for (int i = studio->pan_x + (studio->pan_x & 1); i <= studio->pan_x + vc; i += 2)
        nk_glyph(&clip, ox + i, ly - 1, i % 10 == 0 ? "\xe2\x94\xac" : "\xe2\x94\x80", i % 10 == 0 ? s->dim : s->line, none);

    const NkInk view = nk_sub(&clip, lx, ly, vc, vr);
    nk_clear(&view, 0, 0, vc, vr, parse_color(project->background, s->ink));
    if (studio->frame) nk_blit(&view, -studio->pan_x, -studio->pan_y, project->columns, project->rows, studio->frame, 1.0);

    /* Scroll bars on the canvas edges, when there is more than the view. */
    if (wide) {
        const int len = vc * vc / project->columns > 1 ? vc * vc / project->columns : 1;
        const int at = (int)((double)studio->pan_x / (double)(project->columns - vc) * (vc - len) + 0.5);
        for (int i = 0; i < vc; ++i)
            nk_glyph(&clip, lx + i, ly + vr, i >= at && i < at + len ? "\xe2\x94\x81" : "\xe2\x94\x80", i >= at && i < at + len ? s->c : s->line, none);
    }
    if (tall) {
        const int len = vr * vr / project->rows > 1 ? vr * vr / project->rows : 1;
        const int at = (int)((double)studio->pan_y / (double)(project->rows - vr) * (vr - len) + 0.5);
        for (int j = 0; j < vr; ++j)
            nk_glyph(&clip, lx + vc, ly + j, j >= at && j < at + len ? "\xe2\x94\x83" : "\xe2\x94\x82", j >= at && j < at + len ? s->c : s->line, none);
    }
    if (wide || tall) {
        char shown[160];
        snprintf(shown, sizeof shown, "showing columns %d\xe2\x80\x93%d of %d, rows %d\xe2\x80\x93%d of %d \xc2\xb7 wheel, shift+wheel or right-drag to pan",
                 studio->pan_x, studio->pan_x + vc - 1, project->columns, studio->pan_y, studio->pan_y + vr - 1, project->rows);
        const NkType quiet = {.fg = s->dim, .max = w - lx};
        nk_type(&clip, lx - 1, ly + vr + 1, shown, &quiet);
    }

    if (studio->interact) {
        const NkFrame live = {.line = s->c, .line_to = s->b, .sheen = nk_alpha(s->bright, 0.9), .sheen_at = ink->t * 0.12};
        nk_frame(&clip, lx - 1, ly - 1, vc + 2, vr + 2, &live);
        return;
    }

    /* Marks over the design: clipped to the view and the cell round it (frames sit outside a piece). */
    const NkInk marks = nk_sub(&clip, lx - 1, ly - 2, vc + 2, vr + 3);
    const int mx = ox - (lx - 1), my = oy - (ly - 2);       /* design (0, 0) in marks */

    /* Guides appear while an edge is being pulled onto something. */
    if (studio->drag == DRAG_MOVE || studio->drag == DRAG_RESIZE) {
        if (studio->guide_x_on)
            for (int j = 0; j < project->rows; ++j) nk_glyph(&marks, mx + studio->guide_x - (studio->guide_x == project->columns), my + j, "\xe2\x94\x8a", nk_alpha(s->b, 0.9), none);
        if (studio->guide_y_on)
            for (int i = 0; i < project->columns; ++i) nk_glyph(&marks, mx + i, my + studio->guide_y - (studio->guide_y == project->rows), "\xe2\x94\x84", nk_alpha(s->b, 0.9), none);
    }

    if (studio->hover >= 0 && studio->hover != studio->selected && studio->hover < project->count && studio->drag == DRAG_NONE) {
        int box[4];
        piece_box(studio, &project->pieces[studio->hover], box);
        const NkFrame hover = {.line = nk_alpha(s->dim, 0.9)};
        nk_frame(&marks, mx + box[0] - 1, my + box[1] - 1, box[2] + 2, box[3] + 2, &hover);
    }

    if (studio->selected >= 0 && studio->selected < project->count) {
        const Piece *piece = &project->pieces[studio->selected];
        int at[4];
        piece_box(studio, piece, at);
        const double target[4] = {mx + at[0] - 1, my + at[1] - 1, at[2] + 2, at[3] + 2};
        int box[4];
        for (int k = 0; k < 4; ++k) {
            if (studio->drag == DRAG_MOVE || studio->drag == DRAG_RESIZE || studio->drag == DRAG_PAN) nk_spring_set(&studio->sel[k], target[k], 0.06, ink->now);
            else nk_spring_to(&studio->sel[k], target[k], ink->now);
            box[k] = (int)floor(nk_spring_at(&studio->sel[k], ink->now) + 0.5);
        }
        const NkFrame chosen = {.line = s->c, .line_to = s->b, .sheen = nk_alpha(s->bright, 0.95), .sheen_at = ink->t * 0.25, .sheen_width = 0.16};
        nk_frame(&marks, box[0], box[1], box[2], box[3], &chosen);
        /* Eight handles: corners and edge midpoints. They are drawn where the
         * frame is gliding, and hit where it is going, so a press never lands
         * on a handle that is still on its way. */
        const int hx[3] = {box[0], box[0] + box[2] / 2, box[0] + box[2] - 1}, hy[3] = {box[1], box[1] + box[3] / 2, box[1] + box[3] - 1};
        const int tb[4] = {(int)target[0], (int)target[1], (int)target[2], (int)target[3]};
        const int tx[3] = {tb[0], tb[0] + tb[2] / 2, tb[0] + tb[2] - 1}, ty[3] = {tb[1], tb[1] + tb[3] / 2, tb[1] + tb[3] - 1};
        int handle = 0;
        for (int j = 0; j < 3; ++j)
            for (int i = 0; i < 3; ++i) {
                if (i == 1 && j == 1) continue;
                if ((i == 1 && tb[2] < 7) || (j == 1 && tb[3] < 4)) { ++handle; continue; }
                nk_glyph(&marks, hx[i], hy[j], "\xe2\x97\x86", s->bright, none);
                const bool shown = tx[i] >= 0 && tx[i] < vc + 2 && ty[j] >= 0 && ty[j] < vr + 3;
                if (shown) nk_hits_add(&studio->hits, &marks, tx[i], ty[j], 1, 1, HIT_HANDLE, handle);
                ++handle;
            }
        char tag[96];
        snprintf(tag, sizeof tag, " %s  %d\xc3\x97%d  at %d,%d ", piece->id, at[2], at[3], at[0], at[1]);
        const int tag_y = box[1] > 0 ? box[1] - 1 : box[1] + box[3];
        nk_fill(&marks, box[0] + 1, tag_y, nk_measure(tag, 0), 1, nk_alpha(s->c, 0.94));
        nk_text(&marks, box[0] + 1, tag_y, tag, s->ink);
    }
}

static void paint_sheet(Studio *studio, const NkInk *ink, int w, int h, double open)
{
    const NkStory *s = nk_now();
    const int sw = w * 11 / 20, sx = w - (int)(sw * nk_smooth(open) + 0.5), sy = 3, sh = h - 5;
    if (sx >= w) return;
    nk_glass(ink, sx, sy, sw, sh, s->deep, 0.95);
    nk_hits_add(&studio->hits, ink, sx, sy, sw, sh, HIT_SHEET, 0);
    const NkFrame frame = {.line = s->line, .line_to = nk_mix(s->line, s->c, 0.5), .sheen = nk_alpha(s->bright, 0.7), .sheen_at = ink->t * 0.05};
    nk_frame(ink, sx, sy, sw + 1, sh, &frame);
    int x = sx + 3;
    x += nk_spaced(ink, x, sy + 1, "CODE", s->dim) + 3;
    for (int i = 0; i < LANG_COUNT; ++i) x += button(studio, ink, x, sy + 1, language_labels[i], HIT_LANG, i, i == studio->language);
    if (studio->code_stale || !studio->code) {
        free(studio->code);
        studio->code = codegen(&studio->project, studio->language);
        studio->code_stale = false;
    }
    if (!studio->code) {
        const NkType quiet = {.fg = s->dim, .max = sw - 8};
        nk_type(ink, sx + 4, sy + 4, "The program could not be written: the screen does not compile.", &quiet);
        return;
    }
    int number = 0, row = sy + 3;
    for (const char *p = studio->code; *p && row < sy + sh - 1;) {
        const char *end = strchr(p, '\n');
        const size_t n = end ? (size_t)(end - p) : strlen(p);
        if (number >= studio->code_scroll) {
            nk_textf(ink, sx + 2, row, s->faint, "%4d", number + 1);
            nk_code(ink, sx + 8, row, p, n, sw - 10);
            ++row;
        }
        ++number;
        p += n + (end ? 1 : 0);
    }
}

/* What the help says: what a person does, and what it does. The descriptions are plain ASCII: they are wrapped by
 * the byte. */
static const char *const help_lines[][2] = {
    {"click a material", "place it at the centre of the stage, selected"},
    {"/  then type", "filter the shelf; enter places the first match"},
    {"drag a piece", "move it; edges snap to their neighbours"},
    {"click a piece again", "select the one beneath it"},
    {"wheel  shift+wheel", "pan a screen larger than the stage"},
    {"right-drag  ctrl+drag", "pan; ctrl+arrows and page up/down too"},
    {"drag a \xe2\x97\x86 handle", "resize it"},
    {"arrows / shift+arrows", "nudge / resize by a cell"},
    {"desk", "click a value to edit; drag a number to scrub it"},
    {"enter  backspace", "on a desk row: edit its value; clear it or put it back to its default"},
    {"o  or  All options", "every option of the piece, in layers"},
    {"k", "key the focused number at the playhead"},
    {"w", "make the focused number a wave (again: hold it still)"},
    {"click the length", "type the timeline's length; arrows step it"},
    {"space  , .  home", "play or pause; step the playhead; rewind"},
    {"[  ]", "send the piece back or forward"},
    {"ctrl+d  delete", "duplicate; remove the selected piece"},
    {"escape", "select nothing; close what is open"},
    {"tab  f2", "use the screen (keys, tab, pointer go to it); f2 comes back"},
    {"c", "the code sheet: the program this screen is"},
    {"ctrl+s  ctrl+e", "save to the library; export applications"},
    {"ctrl+z  ctrl+y", "undo; redo"},
    {"1 2 3 4", "colour story for new pieces"},
    {"ctrl+o", "the sample screens: open one to see how it is made"},
    {"i", "import a program in C, Rust, Go, Python or TypeScript; a source file dropped on the terminal is imported too"},
    {"p  or  packs", "ready components: preview, place, apply a flight"},
    {"ctrl+l", "the library: saved screens, their history, share"},
    {"m  or  menu", "the menu: every function of the top bar"},
    {"ctrl+q  ctrl+c", "leave; asks first when changes are not saved"},
};
enum { HELP_LINES = (int)(sizeof help_lines / sizeof help_lines[0]) };

/* How many bytes of text go on a line of width cells, broken at a space; *next is where the line after it starts. */
static int help_piece(const char *text, int width, const char **next)
{
    const int n = (int)strlen(text);
    if (width < 1) width = 1;
    if (n <= width) { *next = text + n; return n; }
    int cut = width;
    while (cut > 0 && text[cut] != ' ') --cut;
    if (cut == 0) cut = width;            /* one word longer than the line: broken where the line ends */
    const char *after = text + cut;
    while (*after == ' ') ++after;
    *next = after;
    return cut;
}

/* The help: every entry whole, its description wrapped inside the box, on a ground nothing shows through. In a
 * window too short for all of it the arrows, the page keys and the wheel move through it, and its last row says how
 * much is left. */
static void paint_help(Studio *studio, const NkInk *ink, int w, int h)
{
    const NkStory *s = nk_now();
    /* The keys take a column as wide as the longest of them (21 cells). A box too narrow for that column and a
       readable one beside it puts each key on a row of its own, with what it does under it. */
    const int bw = w - 4 < 96 ? w - 4 : 96;
    const bool stacked = bw < 48;
    const int second = stacked ? 5 : bw >= 70 ? 28 : 26, text_w = bw - second - 3;
    int total = 0;
    for (int i = 0; i < HELP_LINES; ++i) {
        if (stacked) ++total;
        for (const char *p = help_lines[i][1]; *p; ++total) (void)help_piece(p, text_w, &p);
    }
    /* The title and a row under it above the lines; a row, the last row's words and the frame below them. */
    const int bh = total + 6 < h ? total + 6 : h, bx = (w - bw) / 2, by = (h - bh) / 2, rows = bh - 6 > 1 ? bh - 6 : 1;
    const int beyond = total > rows ? total - rows : 0;
    if (studio->help_scroll > beyond) studio->help_scroll = beyond;
    if (studio->help_scroll < 0) studio->help_scroll = 0;
    studio->help_beyond = beyond;
    nk_clear(ink, bx, by, bw, bh, s->deep);
    const NkFrame frame = {.line = s->line, .line_to = nk_mix(s->line, s->b, 0.6), .sheen = nk_alpha(s->bright, 0.8), .sheen_at = ink->t * 0.06};
    nk_frame(ink, bx, by, bw, bh, &frame);
    /* Spaced, the title is 39 cells: a box that cannot hold that has it plain. */
    if (bw >= 46) nk_spaced(ink, bx + 3, by + 1, "HOW THE STUDIO WORKS", s->bright);
    else nk_text(ink, bx + 3, by + 1, "HOW THE STUDIO WORKS", s->bright);
    int line = 0;
    for (int i = 0; i < HELP_LINES; ++i) {
        bool first = !stacked;
        if (stacked) {
            const int row = line++ - studio->help_scroll;
            const NkType key = {.fg = s->c, .max = bw - 6};
            if (row >= 0 && row < rows) nk_type(ink, bx + 3, by + 3 + row, help_lines[i][0], &key);
        }
        for (const char *p = help_lines[i][1]; *p; ++line, first = false) {
            const char *next;
            const int n = help_piece(p, text_w, &next);
            const int row = line - studio->help_scroll;
            if (row >= 0 && row < rows) {
                char piece[160];
                snprintf(piece, sizeof piece, "%.*s", n, p);
                if (first) {
                    const NkType key = {.fg = s->c, .max = second - 4};
                    nk_type(ink, bx + 3, by + 3 + row, help_lines[i][0], &key);
                }
                nk_text(ink, bx + second, by + 3 + row, piece, s->text);
            }
            p = next;
        }
    }
    char last[120];
    const int left = beyond - studio->help_scroll;
    /* A box too narrow for the whole sentence says the part that matters. */
    const bool narrow = bw - 6 < 58;
    if (!beyond) snprintf(last, sizeof last, "any key or a click closes this");
    else if (left > 0) snprintf(last, sizeof last, narrow ? "%d more below: arrows move" : "%d more below: arrows, page down, wheel \xc2\xb7 other keys close", left);
    else snprintf(last, sizeof last, narrow ? "the end: arrows go back" : "the end: arrows, page up, wheel \xc2\xb7 other keys close");
    const NkType quiet = {.fg = s->dim, .max = bw - 6};
    nk_type(ink, bx + 3, by + bh - 2, last, &quiet);
}

static NtResult studio_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    Studio *studio = (Studio *)state;
    const NkStory *s = nk_now();
    NkInk ink = nk_ink(paint, assigned);
    const int w = nk_w(&ink), h = nk_h(&ink);
    nk_hits_clear(&studio->hits);
    form_build(studio, &studio->desk);
    lanes_build(studio);

    if (studio->pointer_in)
        nk_glow(&ink, nk_spring_at(&studio->light_x, ink.now), nk_spring_at(&studio->light_y, ink.now), 26.0, nk_mix(s->b, s->bright, 0.3), 0.14);

    /* Top bar: the buttons on the right first, so the title gives way to them. */
    int rx = w - 3;
    static const char *const labels[] = {"library", "samples", "save", "export", "code", "?", "packs", "import"};
    /* Import sits at the left end, so the buttons already there keep their places. */
    static const int order[] = {BUTTON_IMPORT, BUTTON_PACKS, BUTTON_LIBRARY, BUTTON_SAMPLES, BUTTON_SAVE, BUTTON_EXPORT, BUTTON_CODE, BUTTON_HELP};
    /* Under 140 columns there is no room for all eight, so a menu button stands at their left end and its
     * menu lists every one. The thresholds leave the screen's name its nine columns beside that button. */
    const bool menu = w < 140;
    for (int k = 7; k >= 0; --k) {
        const int i = order[k];
        if ((i == BUTTON_SAMPLES || i == BUTTON_LIBRARY || i == BUTTON_PACKS) && w < 108) continue;
        if (i == BUTTON_IMPORT && menu) continue;
        rx -= nk_measure(labels[i], 0) + 3;
        button(studio, &ink, rx, 1, labels[i], HIT_BUTTON, i, i == BUTTON_CODE && studio->sheet_open);
    }
    if (menu) {
        rx -= nk_measure("menu", 0) + 3;
        button(studio, &ink, rx, 1, "menu", HIT_BUTTON, BUTTON_MENU, false);
    }
    rx -= w >= 110 ? 12 : 9;
    button(studio, &ink, rx, 1, studio->interact ? "using" : "design", HIT_MODE, 0, studio->interact);
    {
        const NkInk bar = nk_sub(&ink, 0, 0, rx - 3, 3);
        const NkType mark = {.fg = s->c, .fg_to = s->b, .gradient = true, .spacing = 1};
        int x = 3 + nk_type(&bar, 3, 1, "NOCTURNE", &mark);
        if (w >= 128) {
            x += nk_text(&bar, x + 2, 1, "/", s->faint) + 4;
            const NkType sub = {.fg = s->text, .spacing = 1};
            x += nk_type(&bar, x, 1, "STUDIO", &sub) + 4;
        } else x += 3;
        x += nk_text(&bar, x, 1, studio->project.name, s->bright);
        if (studio->unsaved) x += nk_text(&bar, x + 1, 1, "\xe2\x97\x8f", s->d) + 1;
        if (w >= 100) x += nk_textf(&bar, x + 2, 1, s->dim, "%d\xc3\x97%d  \xc2\xb7  %s", studio->project.columns, studio->project.rows, s->name) + 2;
    }

    /* Panels. The stage takes what the shelf and the desk leave, at any window from 80 by 24. */
    /* One bar on the left: the shelf, or the configurator of what is selected. */
    studio->shelf_w = w >= 200 ? 66 : w >= 150 ? 54 : w >= 120 ? 46 : w >= 100 ? 40 : 36;
    studio->desk_w = studio->shelf_w;
    const int lanes = studio->lane_count > 2 ? studio->lane_count : 2;
    studio->timeline_h = 3 + (h >= 40 ? lanes : h >= 30 ? (lanes < 3 ? lanes : 3) : 1);
    const int top = 3, bottom = h - 2, mid_x = 1 + studio->shelf_w + 1, mid_w = w - mid_x - 1;
    paint_bar(studio, &ink, 1, top, studio->shelf_w, bottom - top);
    const int tl_y = bottom - studio->timeline_h;
    paint_stage(studio, &ink, mid_x, top, mid_w, tl_y - top - 1);
    studio->timeline_x = mid_x; studio->timeline_y = tl_y; studio->timeline_w = mid_w;
    timeline_paint(studio, &ink, mid_x, tl_y, mid_w, studio->timeline_h);

    /* The line at the bottom: what just happened, or what can happen. */
    const bool fresh = studio->status[0] && ink.now - studio->status_at < 6000000;
    if (studio->scene_error[0]) nk_textf(&ink, 3, h - 1, s->bad, "the scene refused: %s", studio->scene_error);
    else if (fresh) nk_text(&ink, 3, h - 1, studio->status, studio->status_bad ? s->bad : s->text);
    else if (studio->interact) nk_text(&ink, 3, h - 1, "Using the screen: keys, Tab and the pointer go to it. F2 (or the mode button) returns to design.", s->text);
    else nk_text(&ink, 3, h - 1, "click a material to place it \xc2\xb7 drag to move \xc2\xb7 click again to reach beneath \xc2\xb7 k keys a number \xc2\xb7 space plays \xc2\xb7 ? help", s->dim);

    const double sheet = nk_spring_at(&studio->sheet, ink.now);
    if (sheet > 0.01) paint_sheet(studio, &ink, w, h, sheet);
    if (studio->help_open) paint_help(studio, &ink, w, h);
    return NT_RESULT_OK;
}

/* ---- input ----------------------------------------------------------- */

/* True when the screen consumed the event. */
static bool forward(Studio *studio, const NtEvent *event, const NtCellPoint *at)
{
    if (!studio->scene) return false;
    NtEvent copy = *event;
    if (at) {
        const NtCellPoint local = {at->x - studio->canvas_x, at->y - studio->canvas_y};
        if (event->kind == NT_EVENT_WHEEL) copy.data.wheel.position = local;
        else if (event->kind == NT_EVENT_POINTER_DOWN || event->kind == NT_EVENT_POINTER_MOVE || event->kind == NT_EVENT_POINTER_UP)
            copy.data.pointer.position = local;
    }
    NtDispatchResult result = {0};
    /* Tab moves between the screen's fields while it is being used. */
    const NtDispatchPolicy policy = {.traverse_focus = event->kind == NT_EVENT_KEY && event->data.key.key == NT_KEY_TAB};
    const bool used = nt_scene_dispatch(studio->scene, &copy, (NtByteView){0}, &policy, &result) == NT_RESULT_OK && result.consumed;
    /* A press focuses what it lands on, when that takes focus (a prompt, an editor). */
    if (event->kind == NT_EVENT_POINTER_DOWN && at) {
        NtNodeId hit;
        if (nt_tree_hit(nt_scene_tree(studio->scene), copy.data.pointer.position, &hit) == NT_RESULT_OK && hit.tree)
            (void)nt_tree_set_focus(nt_scene_tree(studio->scene), hit);
    }
    return used;
}

static void pan(Studio *studio, int dx, int dy)
{
    /* Clamped when the stage is painted, against the view it then has. */
    studio->pan_x += dx;
    studio->pan_y += dy;
    if (studio->pan_x < 0) studio->pan_x = 0;
    if (studio->pan_y < 0) studio->pan_y = 0;
    if (studio->pan_x > studio->project.columns - studio->view_cols) studio->pan_x = studio->project.columns - studio->view_cols;
    if (studio->pan_y > studio->project.rows - studio->view_rows) studio->pan_y = studio->project.rows - studio->view_rows;
}

static const Row *geometry_row(const Studio *studio, const char *name)
{
    for (int i = 0; i < studio->desk.count; ++i)
        if (studio->desk.rows[i].geometry && !strcmp(studio->desk.rows[i].path, name)) return &studio->desk.rows[i];
    return NULL;
}

/* Put the selected piece's cells at box: a keyed number gets a key at the
 * playhead, a fixed one is set. Returns true when anything was keyed (the
 * edit has then been recorded already). */
static bool settle_box(Studio *studio, const int box[4])
{
    static const char *const names[4] = {"x", "y", "width", "height"};
    Piece *piece = &studio->project.pieces[studio->selected];
    int was[4];
    piece_box(studio, piece, was);
    bool keyed = false;
    for (int k = 0; k < 4; ++k) {
        if (box[k] == was[k]) continue;
        const Row *row = geometry_row(studio, names[k]);
        if (row && row->keyed) {
            const Row copy = *row;
            key_set(studio, &copy, box[k]);
            keyed = true;
            piece = &studio->project.pieces[studio->selected];
        } else *(k == 0 ? &piece->x : k == 1 ? &piece->y : k == 2 ? &piece->w : &piece->h) = box[k];
    }
    return keyed;
}

static void nudge(Studio *studio, int dx, int dy, bool resize)
{
    int box[4];
    piece_box(studio, &studio->project.pieces[studio->selected], box);
    if (resize) {
        if (box[2] + dx >= 1) box[2] += dx;
        if (box[3] + dy >= 1) box[3] += dy;
    } else {
        box[0] = box[0] + dx < 0 ? 0 : box[0] + dx;
        box[1] = box[1] + dy < 0 ? 0 : box[1] + dy;
    }
    if (settle_box(studio, box)) { studio->rebuild = true; return; }
    slot_update(studio, &studio->project.pieces[studio->selected]);
    commit(studio);
}

/* While a piece is dragged its slot is placed at box, keyed or not; the
 * edit itself is made when the drag ends. */
static void drag_slot(Studio *studio, const int box[4])
{
    Piece shown = studio->project.pieces[studio->selected];
    shown.motion = NULL;
    shown.x = box[0]; shown.y = box[1]; shown.w = box[2]; shown.h = box[3];
    slot_update(studio, &shown);
}

static void on_key(Studio *studio, const NtEvent *event)
{
    const NtKeyInput in = event->data.key;
    const uint32_t code = in.key;
    const bool control = (in.modifiers & NT_MOD_CONTROL) != 0, shift = (in.modifiers & NT_MOD_SHIFT) != 0;
    if (control && (code == 'q' || code == 'c')) { (void)studio_leave(studio, LEAVE_QUIT, 0, NULL, NULL, false); return; }
    if (studio->interact) {
        if (code == NT_KEY_F2) { studio->interact = false; return; }
        studio->key_used = forward(studio, event, NULL);
        return;
    }
    if (studio->editing) { form_key(studio, studio->edit_form ? studio->edit_form : &studio->desk, event); return; }
    if (studio->help_open) {
        /* The keys that move through it; any other closes it. */
        const int page = studio->help_beyond > 6 ? 6 : studio->help_beyond;
        if (studio->help_beyond && (code == NT_KEY_DOWN || code == NT_KEY_UP)) studio->help_scroll += code == NT_KEY_DOWN ? 1 : -1;
        else if (studio->help_beyond && (code == NT_KEY_PAGE_DOWN || code == NT_KEY_PAGE_UP)) studio->help_scroll += code == NT_KEY_PAGE_DOWN ? page : -page;
        else if (studio->help_beyond && code == NT_KEY_HOME) studio->help_scroll = 0;
        else if (studio->help_beyond && code == NT_KEY_END) studio->help_scroll = studio->help_beyond;
        else studio->help_open = false;
        if (studio->help_scroll < 0) studio->help_scroll = 0;
        if (studio->help_scroll > studio->help_beyond) studio->help_scroll = studio->help_beyond;
        return;
    }
    if (timeline_key(studio, event)) return;
    if (studio->shelf_typing) {
        /* Typed characters arrive as text; these keys steer the filter. */
        size_t n = strlen(studio->shelf_filter);
        if (code == NT_KEY_BACKSPACE) {
            while (n > 0 && ((unsigned char)studio->shelf_filter[n - 1] & 0xc0) == 0x80) --n;
            if (n > 0) studio->shelf_filter[n - 1] = 0;
        } else if (code == NT_KEY_ESCAPE) {
            studio->shelf_typing = false;
            studio->shelf_filter[0] = 0;
        } else if (code == NT_KEY_ENTER) {
            const int first = shelf_first(studio);
            studio->shelf_typing = false;
            studio->shelf_filter[0] = 0;
            if (first >= 0) place(studio, first);
        }
        return;
    }
    if (code == '/' && !control) { studio->shelf_typing = true; studio->shelf_filter[0] = 0; studio->shelf_scroll = 0; return; }
    if (control && (code == NT_KEY_LEFT || code == NT_KEY_RIGHT || code == NT_KEY_UP || code == NT_KEY_DOWN)) {
        pan(studio, code == NT_KEY_LEFT ? -4 : code == NT_KEY_RIGHT ? 4 : 0, code == NT_KEY_UP ? -2 : code == NT_KEY_DOWN ? 2 : 0);
        return;
    }
    if (control) {
        if (code == 's') studio_save(studio);
        else if (code == 'o') samples_open(studio);
        else if (code == 'l') library_sheet_open(studio);
        else if (code == 'e') export_project(studio);
        else if (code == 'z') undo(studio, shift);
        else if (code == 'y') undo(studio, true);
        else if (code == 'd' && studio->selected >= 0) stage_try(studio, apply_duplicate, NULL, "duplicate");
        return;
    }
    if (studio->sheet_open) {
        if (code == NT_KEY_LEFT) { studio->language = (studio->language + LANG_COUNT - 1) % LANG_COUNT; studio->code_stale = true; studio->code_scroll = 0; return; }
        if (code == NT_KEY_RIGHT) { studio->language = (studio->language + 1) % LANG_COUNT; studio->code_stale = true; studio->code_scroll = 0; return; }
        if (code == NT_KEY_DOWN) { studio->code_scroll += 3; return; }
        if (code == NT_KEY_UP) { studio->code_scroll = studio->code_scroll > 3 ? studio->code_scroll - 3 : 0; return; }
        if (code == NT_KEY_ESCAPE) { studio->sheet_open = false; nk_spring_to(&studio->sheet, 0.0, studio->now); return; }
    }
    if (area == AREA_DESK && studio->desk.count > 0 && !control && form_key(studio, &studio->desk, event)) return;
    const bool chosen = studio->selected >= 0 && studio->selected < studio->project.count;
    /* Arrows pan when nothing is chosen, or with Ctrl; Page Up and Down pan by a view. */
    const int pan_dx = code == NT_KEY_LEFT ? -4 : code == NT_KEY_RIGHT ? 4 : 0, pan_dy = code == NT_KEY_UP ? -2 : code == NT_KEY_DOWN ? 2 : 0;
    if ((pan_dx || pan_dy) && (!chosen || control)) { pan(studio, pan_dx, pan_dy); return; }
    if (code == NT_KEY_PAGE_UP || code == NT_KEY_PAGE_DOWN) {
        pan(studio, 0, (code == NT_KEY_PAGE_UP ? -1 : 1) * (studio->view_rows > 2 ? studio->view_rows - 2 : 1));
        return;
    }
    switch (code) {
    case NT_KEY_ESCAPE:
        if (studio->desk.focus >= 0) { studio->desk.focus = -1; area = AREA_STAGE; }
        else select_piece(studio, -1);
        break;
    case NT_KEY_TAB: case NT_KEY_F2: studio->interact = true; break;
    case ' ': set_playing(studio, !studio->playing); break;
    case ',': set_playing(studio, false); seek(studio, studio->playhead - 0.05); break;
    case '.': set_playing(studio, false); seek(studio, studio->playhead + 0.05); break;
    case NT_KEY_HOME: seek(studio, 0.0); studio->rebuild = true; break;
    case 'c': studio_function(studio, BUTTON_CODE); break;
    case '?': studio->help_open = true; studio->help_scroll = 0; break;
    case 'o': options_open(studio); break;
    case 'p': packs_open(studio); break;
    case 'i': import_sheet_open(studio); break;
    case 'm': menu_open(studio); break;
    case 'w': form_wave(studio, &studio->desk); break;
    case 'k':
        if (chosen && studio->desk.focus >= 0 && studio->desk.focus < studio->desk.count) key_toggle(studio, &studio->desk.rows[studio->desk.focus]);
        else studio_status(studio, false, "Focus a number on the desk first, then K keys it at the playhead.");
        break;
    case '1': case '2': case '3': case '4':
        studio->project.story = (int)code - '1';
        nk_story_set(studio->project.story, studio->now);
        studio_status(studio, false, "New pieces take the colours of %s.", nk_story(studio->project.story)->name);
        break;
    case NT_KEY_LEFT: if (chosen) nudge(studio, -1, 0, shift); break;
    case NT_KEY_RIGHT: if (chosen) nudge(studio, 1, 0, shift); break;
    case NT_KEY_UP: if (chosen) nudge(studio, 0, -1, shift); break;
    case NT_KEY_DOWN: if (chosen) nudge(studio, 0, 1, shift); break;
    case NT_KEY_DELETE: case NT_KEY_BACKSPACE: if (chosen) stage_try(studio, apply_remove, NULL, "remove"); break;
    case '[': case ']':
        if (chosen) {
            const int moved = project_reorder(&studio->project, studio->selected, code == ']' ? 1 : -1);
            if (moved != studio->selected) { studio->selected = moved; stage_try(studio, apply_nothing, NULL, "reorder"); }
        }
        break;
    default: break;
    }
}

/* What a button of the top bar does, and its row of the menu. */
void studio_function(Studio *studio, int function)
{
    if (function == BUTTON_LIBRARY) library_sheet_open(studio);
    else if (function == BUTTON_SAMPLES) samples_open(studio);
    else if (function == BUTTON_PACKS) packs_open(studio);
    else if (function == BUTTON_IMPORT) import_sheet_open(studio);
    else if (function == BUTTON_SAVE) studio_save(studio);
    else if (function == BUTTON_EXPORT) export_project(studio);
    else if (function == BUTTON_HELP) { studio->help_open = true; studio->help_scroll = 0; }
    else if (function == BUTTON_MENU) menu_open(studio);
    else if (function == BUTTON_CODE) {
        studio->sheet_open = !studio->sheet_open;
        studio->code_stale = true;
        nk_spring_to(&studio->sheet, studio->sheet_open ? 1.0 : 0.0, studio->now);
    }
}

static void begin_pan(Studio *studio, NtCellPoint at)
{
    studio->drag = DRAG_PAN;
    studio->pan_grab_x = at.x;
    studio->pan_grab_y = at.y;
    studio->pan_from_x = studio->pan_x;
    studio->pan_from_y = studio->pan_y;
}

static void on_down(Studio *studio, NtCellPoint at, uint32_t button, uint32_t modifiers)
{
    const bool secondary = (button & NT_BUTTON_SECONDARY) != 0;
    const NkHit *hit = nk_hits_at(&studio->hits, at.x, at.y);
    if (studio->help_open) { studio->help_open = false; return; }
    if (!hit) return;
    if (studio->editing && hit->id != form_hit()) studio->editing = false;
    if (hit->id != timeline_hit_loop()) studio->length_focus = studio->length_typing = false;
    if (hit->id != HIT_SHELF_FILTER && hit->id != HIT_SHELF) studio->shelf_typing = false;
    if (hit->id == HIT_SHELF) { place(studio, hit->data); area = AREA_STAGE; studio->shelf_typing = false; }
    else if (hit->id == HIT_SHELF_FILTER) { studio->shelf_typing = true; studio->shelf_scroll = 0; }
    else if (hit->id == HIT_SHELF_GROUP) studio->shelf_folded ^= 1u << (hit->data & 31);
    else if (hit->id == HIT_SHELF_PACK) {
        /* A pack's components, or the ones the shelf's filter names, in the packs sheet. */
        int components = 0;
        const PackItem *first = hit->data >= 0 ? pack_group(hit->data, &components) : NULL;
        packs_open_filtered(studio, first ? first->pack_title : studio->shelf_filter);
        studio->shelf_typing = false;
    }
    else if (hit->id == HIT_BAR_TAB) { studio->bar_shelf = hit->data == 0; studio->shelf_typing = false; }
    else if (hit->id == HIT_LAYER) { select_piece(studio, hit->data); area = AREA_STAGE; }
    else if (hit->id == HIT_MODE) studio->interact = !studio->interact;
    else if (hit->id == HIT_LANG) { studio->language = hit->data; studio->code_stale = true; studio->code_scroll = 0; }
    else if (hit->id == HIT_BUTTON) studio_function(studio, hit->data);
    else if ((hit->id == HIT_HANDLE || hit->id == HIT_STAGE) &&
               (secondary || (button & NT_BUTTON_MIDDLE) || (modifiers & (NT_MOD_CONTROL | NT_MOD_ALT)))) {
        area = AREA_STAGE;
        begin_pan(studio, at);
    } else if (hit->id == HIT_HANDLE && studio->selected >= 0) {
        studio->drag = DRAG_RESIZE;
        studio->handle = hit->data;
        studio->before = studio->project.pieces[studio->selected];
        piece_box(studio, &studio->before, studio->before_box);
        studio->grab_x = at.x;
        studio->grab_y = at.y;
        area = AREA_STAGE;
    } else if (hit->id == HIT_STAGE) {
        area = AREA_STAGE;
        studio->desk.focus = -1;
        const int cx = at.x - studio->canvas_x, cy = at.y - studio->canvas_y;
        const bool on_view = at.x >= studio->view_x && at.x < studio->view_x + studio->view_cols &&
                             at.y >= studio->view_y && at.y < studio->view_y + studio->view_rows;
        /* A press on the selected piece keeps it, so it can be dragged even
         * where something lies over it; a click without a drag then reaches
         * the piece beneath (see on_up). Otherwise the topmost piece. */
        int index = -1;
        studio->down_selected = studio->selected;
        studio->down_moved = false;
        if (on_view) {
            int box[4];
            if (studio->selected >= 0 && studio->selected < studio->project.count &&
                (piece_box(studio, &studio->project.pieces[studio->selected], box), box_has(box, cx, cy)))
                index = studio->selected;
            else index = piece_at(studio, cx, cy);
        }
        select_piece(studio, index);
        if (index >= 0) {
            studio->drag = DRAG_MOVE;
            studio->before = studio->project.pieces[index];
            piece_box(studio, &studio->before, studio->before_box);
            studio->grab_x = at.x;
            studio->grab_y = at.y;
        }
    } else if (hit->id == form_hit()) { area = AREA_DESK; form_press(studio, &studio->desk, hit->data, at.x, secondary); }
    else if (hit->id == timeline_hit_play()) set_playing(studio, !studio->playing);
    else if (hit->id == timeline_hit_loop()) {
        /* A click focuses the length; a second click types it. */
        if (studio->length_focus) { studio->length_typing = true; studio->length_text[0] = 0; }
        studio->length_focus = true;
        area = AREA_TIME;
    } else if (hit->id == timeline_hit_natural()) timeline_length(studio, studio->natural);
    else if (hit->id == timeline_hit_key()) {
        area = AREA_TIME;
        studio->key_lane = hit->data / 100;
        studio->key_index = hit->data % 100;
        studio->drag = DRAG_KEY;
        studio->grab_x = at.x;
        set_playing(studio, false);
        if (studio->key_lane < studio->lane_count) seek(studio, (double)studio->lanes[studio->key_lane].keys[studio->key_index].at_us / 1e6);
    } else if (hit->id == timeline_hit_time()) {
        area = AREA_TIME;
        studio->drag = DRAG_TIME;
        set_playing(studio, false);
        seek(studio, (double)(at.x - studio->lane_x) / (double)(studio->lane_w > 0 ? studio->lane_w : 1) * studio->project.seconds);
    }
}

static void on_move(Studio *studio, NtCellPoint at)
{
    if (studio->drag == DRAG_PAN) {
        studio->pan_x = studio->pan_from_x - (at.x - studio->pan_grab_x);
        studio->pan_y = studio->pan_from_y - (at.y - studio->pan_grab_y);
        pan(studio, 0, 0);
    } else if (studio->drag == DRAG_MOVE && studio->selected >= 0) {
        if (at.x != studio->grab_x || at.y != studio->grab_y) studio->down_moved = true;
        Piece *piece = &studio->project.pieces[studio->selected];
        Piece moved = *piece;
        moved.x = studio->before_box[0] + at.x - studio->grab_x;
        moved.y = studio->before_box[1] + at.y - studio->grab_y;
        moved.w = studio->before_box[2];
        moved.h = studio->before_box[3];
        snap_piece(studio, &moved);
        /* A piece stays on the canvas: at least one cell of it. */
        if (moved.x < 0) moved.x = 0;
        if (moved.y < 0) moved.y = 0;
        if (moved.x > studio->project.columns - 1) moved.x = studio->project.columns - 1;
        if (moved.y > studio->project.rows - 1) moved.y = studio->project.rows - 1;
        const int box[4] = {moved.x, moved.y, moved.w, moved.h};
        if (piece->motion) drag_slot(studio, box);
        else if (piece->x != moved.x || piece->y != moved.y) { piece->x = moved.x; piece->y = moved.y; slot_update(studio, piece); }
        studio->before.x = moved.x;     /* where the drag stands, for the end of it */
        studio->before.y = moved.y;
    } else if (studio->drag == DRAG_RESIZE && studio->selected >= 0) {
        Piece *piece = &studio->project.pieces[studio->selected];
        const int dx = at.x - studio->grab_x, dy = at.y - studio->grab_y;
        /* Handles run row by row: 0 1 2 / 3 . 4 / 5 6 7. */
        const int col = studio->handle < 3 ? studio->handle : studio->handle < 5 ? (studio->handle == 3 ? 0 : 2) : studio->handle - 5;
        const int row = studio->handle < 3 ? 0 : studio->handle < 5 ? 1 : 2;
        int x0 = studio->before_box[0], y0 = studio->before_box[1], x1 = x0 + studio->before_box[2], y1 = y0 + studio->before_box[3];
        if (col == 0) x0 += dx;
        if (col == 2) x1 += dx;
        if (row == 0) y0 += dy;
        if (row == 2) y1 += dy;
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 - x0 < 1) { if (col == 0) x0 = x1 - 1; else x1 = x0 + 1; }
        if (y1 - y0 < 1) { if (row == 0) y0 = y1 - 1; else y1 = y0 + 1; }
        const int box[4] = {x0, y0, x1 - x0, y1 - y0};
        if (piece->motion) drag_slot(studio, box);
        else if (piece->x != x0 || piece->y != y0 || piece->w != x1 - x0 || piece->h != y1 - y0) {
            piece->x = x0; piece->y = y0; piece->w = x1 - x0; piece->h = y1 - y0;
            slot_update(studio, piece);
        }
        studio->before.x = box[0]; studio->before.y = box[1]; studio->before.w = box[2]; studio->before.h = box[3];
    } else if (studio->drag == DRAG_SCRUB) form_scrub(studio, at.x);
    else if (studio->drag == DRAG_TIME)
        seek(studio, (double)(at.x - studio->lane_x) / (double)(studio->lane_w > 0 ? studio->lane_w : 1) * studio->project.seconds);
    else if (studio->drag == DRAG_KEY) {
        const double seconds = (double)(at.x - studio->lane_x) / (double)(studio->lane_w > 0 ? studio->lane_w : 1) * studio->project.seconds;
        key_move(studio, studio->key_lane, studio->key_index, seconds);
        seek(studio, floor(nk_clamp(seconds, 0.0, studio->project.seconds) * 20.0 + 0.5) / 20.0);
    } else {
        const int cx = at.x - studio->canvas_x, cy = at.y - studio->canvas_y;
        const NkHit *hit = nk_hits_at(&studio->hits, at.x, at.y);
        const bool on_view = at.x >= studio->view_x && at.x < studio->view_x + studio->view_cols &&
                             at.y >= studio->view_y && at.y < studio->view_y + studio->view_rows;
        studio->hover = on_view && hit && (hit->id == HIT_STAGE || hit->id == HIT_HANDLE) ? piece_at(studio, cx, cy) : -1;
    }
}

static void on_up(Studio *studio, NtCellPoint at)
{
    const Drag drag = studio->drag;
    studio->drag = DRAG_NONE;
    studio->guide_x_on = studio->guide_y_on = false;
    if ((drag == DRAG_MOVE || drag == DRAG_RESIZE) && studio->selected >= 0) {
        if (drag == DRAG_MOVE && !studio->down_moved) {
            /* A click without a drag on the piece that was already selected reaches the one beneath. */
            if (studio->down_selected == studio->selected) {
                const int beneath = piece_under(studio, at.x - studio->canvas_x, at.y - studio->canvas_y, studio->selected);
                if (beneath >= 0 && beneath != studio->selected) {
                    select_piece(studio, beneath);
                    studio_status(studio, false, "%s, beneath. Click again to go deeper.", studio->project.pieces[beneath].id);
                }
            }
            return;
        }
        const int box[4] = {studio->before.x, studio->before.y, drag == DRAG_RESIZE ? studio->before.w : studio->before_box[2],
                            drag == DRAG_RESIZE ? studio->before.h : studio->before_box[3]};
        const Piece *piece = &studio->project.pieces[studio->selected];
        if (piece->motion) {
            if (settle_box(studio, box)) { studio->rebuild = true; return; }
            studio->rebuild = true;
            commit(studio);
            return;
        }
        if (box[0] != studio->before_box[0] || box[1] != studio->before_box[1] || box[2] != studio->before_box[2] || box[3] != studio->before_box[3])
            commit(studio);
    } else if (drag == DRAG_SCRUB) form_release(studio, at.x);
    else if (drag == DRAG_KEY && at.x == studio->grab_x) key_ease(studio, studio->key_lane, studio->key_index);
}

static NtResult studio_event(void *state, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    Studio *studio = state;
    if (nt_event_phase(context) != NT_EVENT_TARGET) return NT_RESULT_OK;
    reply->invalidate = NT_INVALIDATE_PAINT;
    reply->consume = true;
    NtCellPoint at = {0, 0};
    const bool positioned = nt_event_local_position(context, &at);
    if (positioned && (event->kind == NT_EVENT_POINTER_MOVE || event->kind == NT_EVENT_POINTER_DOWN)) {
        if (!studio->pointer_in) {
            nk_spring_set(&studio->light_x, at.x + 0.5, 0.09, studio->now);
            nk_spring_set(&studio->light_y, at.y + 0.5, 0.09, studio->now);
        }
        studio->pointer_in = true;
        studio->pointer_x = at.x;
        studio->pointer_y = at.y;
        nk_spring_to(&studio->light_x, at.x + 0.5, studio->now);
        nk_spring_to(&studio->light_y, at.y + 0.5, studio->now);
        const double w = studio->size.columns ? (double)studio->size.columns : 1.0, h = studio->size.rows ? (double)studio->size.rows : 1.0;
        nk_sky_turn(studio->sky, (at.x / w - 0.5) * 6.0, (at.y / h - 0.5) * -3.0, studio->now);
    }
    const bool on_canvas = positioned && at.x >= studio->view_x && at.x < studio->view_x + studio->view_cols &&
                           at.y >= studio->view_y && at.y < studio->view_y + studio->view_rows;
    switch (event->kind) {
    case NT_EVENT_KEY:
    {
        /* The "/" that opens the filter is not typed into it. */
        const bool was_typing = studio->shelf_typing;
        studio->key_used = false;
        if (event->data.key.state != NT_KEY_RELEASE) on_key(studio, event);
        /* The character arrives as text, and only for a key left unconsumed:
         * the screen being tried out may have used the key itself. */
        if (((studio->interact && !studio->key_used) || studio->editing || (studio->shelf_typing && was_typing)) && nk_key_types(event)) reply->consume = false;
    }
        break;
    case NT_EVENT_TEXT:
        if (studio->interact) forward(studio, event, NULL);
        else if (studio->shelf_typing) {
            const size_t n = strlen(studio->shelf_filter), add = event->data.text.count;
            if (n + add + 1 < sizeof studio->shelf_filter) {
                memcpy(studio->shelf_filter + n, event->data.text.data, add);
                studio->shelf_filter[n + add] = 0;
            }
        } else if (studio->editing) {
            char text[64];
            const size_t n = event->data.text.count < sizeof text - 1 ? event->data.text.count : sizeof text - 1;
            memcpy(text, event->data.text.data, n);
            text[n] = 0;
            form_text(studio, text);
        }
        break;
    case NT_EVENT_PASTE:
        /* A file dragged onto the terminal arrives as its path: an OBJ file becomes a Model, whatever was being edited. */
        if (!studio->interact && looks_like_obj_path(event->data.text.data, event->data.text.count)) {
            char path[1024];
            const size_t n = event->data.text.count < sizeof path - 1 ? event->data.text.count : sizeof path - 1;
            memcpy(path, event->data.text.data, n);
            path[n] = 0;
            studio->editing = false;
            studio->shelf_typing = false;
            model_load_obj(studio, path);
        } else if (!studio->interact && looks_like_tdf_path(event->data.text.data, event->data.text.count)) {
            /* A TheDraw font, dragged or pasted back by the page's fetch: into the selected font, or a new one. */
            char path[1024], op[32] = "";
            const size_t n = event->data.text.count < sizeof path - 1 ? event->data.text.count : sizeof path - 1;
            memcpy(path, event->data.text.data, n);
            path[n] = 0;
            studio->editing = false;
            studio->shelf_typing = false;
            if (studio->resource >= 0 && studio->resource < studio->project.command_count)
                command_op_id(studio->project.commands[studio->resource], op, sizeof op, NULL, 0);
            tdf_load(studio, path, !strcmp(op, "tdf-font"), NULL);
        } else if (!studio->interact && looks_like_source_path(event->data.text.data, event->data.text.count)) {
            /* A program's source, dragged onto the terminal: opened as the project, or refused with the open one left as it is. */
            char path[1024], full[1024];
            const size_t n = event->data.text.count < sizeof path - 1 ? event->data.text.count : sizeof path - 1;
            memcpy(path, event->data.text.data, n);
            path[n] = 0;
            file_path_clean(path, full, sizeof full);
            studio->editing = false;
            studio->shelf_typing = false;
            (void)studio_leave(studio, LEAVE_IMPORT, 0, full, NULL, false);
        } else if (studio->interact) forward(studio, event, NULL);
        break;
    case NT_EVENT_POINTER_DOWN:
        if (!positioned) break;
        reply->capture = NT_CAPTURE_TAKE;
        if (studio->interact && on_canvas) forward(studio, event, &at);
        else on_down(studio, at, event->data.pointer.button, event->data.pointer.modifiers);
        break;
    case NT_EVENT_POINTER_MOVE:
        if (!positioned) break;
        if (studio->interact && studio->drag == DRAG_NONE) { if (on_canvas) forward(studio, event, &at); }
        else on_move(studio, at);
        break;
    case NT_EVENT_POINTER_UP:
        reply->capture = NT_CAPTURE_RELEASE;
        if (studio->interact && studio->drag == DRAG_NONE) forward(studio, event, positioned ? &at : NULL);
        else on_up(studio, at);
        break;
    case NT_EVENT_WHEEL: {
        if (!positioned) break;
        const NkHit *hit = nk_hits_at(&studio->hits, at.x, at.y);
        const int dy = event->data.wheel.dy;
        if (studio->help_open) {
            studio->help_scroll += dy * 2;
            if (studio->help_scroll < 0) studio->help_scroll = 0;
            if (studio->help_scroll > studio->help_beyond) studio->help_scroll = studio->help_beyond;
            break;
        }
        if (studio->interact && on_canvas) forward(studio, event, &at);
        else if (hit && hit->id == HIT_SHEET) { studio->code_scroll += dy * 3; if (studio->code_scroll < 0) studio->code_scroll = 0; }
        else if (hit && hit->id == form_hit()) form_wheel(studio, &studio->desk, (hit->data >> 8) & 0xffff, dy);
        else if (hit && hit->id == HIT_DESK) form_wheel(studio, &studio->desk, -1, dy);
        else if (hit && (hit->id == HIT_SHELF || hit->id == HIT_SHELF_AREA || hit->id == HIT_SHELF_GROUP || hit->id == HIT_SHELF_FILTER || hit->id == HIT_SHELF_PACK)) {
            studio->shelf_scroll += dy * 2;
            if (studio->shelf_scroll < 0) studio->shelf_scroll = 0;
        }
        else if (hit && (hit->id == timeline_hit_time() || hit->id == timeline_hit_key())) { set_playing(studio, false); seek(studio, studio->playhead + dy * 0.05); }
        else if (hit && hit->id == timeline_hit_loop()) timeline_length(studio, studio->project.seconds - dy);
        else if (hit && (hit->id == HIT_STAGE || hit->id == HIT_HANDLE)) {
            /* The wheel pans: down the rows, or across with Shift (or a sideways wheel). */
            const bool across = (event->data.wheel.modifiers & NT_MOD_SHIFT) != 0;
            if (event->data.wheel.dx) pan(studio, event->data.wheel.dx * 4, 0);
            if (dy) pan(studio, across ? dy * 6 : 0, across ? 0 : dy * 3);
        }
        break;
    }
    default: break;
    }
    return NT_RESULT_OK;
}

static NtResult studio_measure(const void *state, NtMeasureContext *context, NtConstraints constraints, NtCellSize *preferred)
{
    (void)state; (void)context;
    *preferred = (NtCellSize){constraints.columns.bounded ? constraints.columns.max : 160,
                              constraints.rows.bounded ? constraints.rows.max : 48};
    return NT_RESULT_OK;
}

static NtResult studio_layout(const void *state, NtLayoutContext *context, NtCellSize assigned)
{
    (void)state; (void)context; (void)assigned;
    return NT_RESULT_OK;
}

static const NtComponentOps studio_ops = {.measure = studio_measure, .layout = studio_layout, .paint = studio_paint, .event = studio_event};

bool studio_mount(Studio *studio, NtNodeId parent)
{
    studio->selected = studio->hover = studio->part = studio->resource = -1;
    studio->bar_shelf = true;
    studio->key_lane = studio->key_index = -1;
    studio->playing = true;
    studio->language = LANG_C;
    for (int k = 0; k < 4; ++k) nk_spring_set(&studio->sel[k], 0.0, 0.06, 0);
    nk_spring_set(&studio->sheet, 0.0, 0.10, 0);
    /* The Studio is the base of a modal stack; the options sheet and the pickers go on top. */
    NtNodeId base;
    if (!layers_mount(studio, parent, &base)) return false;
    return nt_tree_mount(studio->tree, base, &studio_ops, studio, (NtMountOptions){true, true, true}, &studio->node) == NT_RESULT_OK;
}

void studio_frame(Studio *studio, NtTimeUs now, NtCellSize size)
{
    studio->now = now;
    studio->size = size;
    nk_story_tick(now);
    nk_sky_update(studio->sky, now);
    stage_update(studio, now);
    layers_frame(studio);
    if (!nt_tree_focus(studio->tree).tree) (void)nt_tree_set_focus(studio->tree, studio->node);
    (void)nt_tree_invalidate(studio->tree, studio->node, NT_INVALIDATE_PAINT);
    if (studio->options_node.tree) (void)nt_tree_invalidate(studio->tree, studio->options_node, NT_INVALIDATE_PAINT);
    if (studio->picker_node.tree) (void)nt_tree_invalidate(studio->tree, studio->picker_node, NT_INVALIDATE_PAINT);
    if (studio->samples_node.tree) (void)nt_tree_invalidate(studio->tree, studio->samples_node, NT_INVALIDATE_PAINT);
    if (studio->library_node.tree) (void)nt_tree_invalidate(studio->tree, studio->library_node, NT_INVALIDATE_PAINT);
    if (studio->question_node.tree) (void)nt_tree_invalidate(studio->tree, studio->question_node, NT_INVALIDATE_PAINT);
}
