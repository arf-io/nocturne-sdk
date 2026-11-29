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

enum { HIT_SHELF = 1, HIT_LAYER, HIT_STAGE, HIT_HANDLE, HIT_MODE, HIT_LANG, HIT_SHEET, HIT_DESK, HIT_SHELF_AREA, HIT_BUTTON };
enum { BUTTON_SAVE, BUTTON_EXPORT, BUTTON_CODE, BUTTON_HELP };
enum { AREA_STAGE, AREA_DESK, AREA_TIME };

int desk_hit_row(void);
int desk_hit_key(void);
int desk_hit_swatch(void);
void desk_swatch(Studio *studio, int data);
int timeline_hit_time(void);
int timeline_hit_key(void);
int timeline_hit_play(void);
int timeline_hit_loop(void);
void key_move(Studio *studio, int lane, int key, double seconds);
void key_ease(Studio *studio, int lane, int key);

static int area;

/* ---- geometry -------------------------------------------------------- */

static int piece_at(const Studio *studio, int cx, int cy)
{
    for (int i = studio->project.count - 1; i >= 0; --i) {
        const Piece *piece = &studio->project.pieces[i];
        if (cx >= piece->x && cx < piece->x + piece->w && cy >= piece->y && cy < piece->y + piece->h) return i;
    }
    return -1;
}

static void select_piece(Studio *studio, int index)
{
    if (studio->selected != index) {
        studio->row_focus = -1;
        studio->desk_scroll = 0;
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

typedef struct Placement { const Starter *starter; int x, y; } Placement;

static void apply_place(Studio *studio, void *context)
{
    const Placement *placement = context;
    const Starter *starter = placement->starter;
    Piece *piece = project_add(&studio->project, starter->op, "{}", placement->x, placement->y, starter->w, starter->h);
    if (!piece) return;
    if (piece->x + piece->w > studio->project.columns) piece->x = studio->project.columns - piece->w;
    if (piece->y + piece->h > studio->project.rows) piece->y = studio->project.rows - piece->h;
    if (piece->x < 0) piece->x = 0;
    if (piece->y < 0) piece->y = 0;
    char *fields = starter_resolve(starter->fields, studio->project.story, piece->id);
    if (fields) piece_set_fields(piece, fields);
    free(fields);
    if (starter->commands) {
        /* The resources a piece brings join the project's commands. */
        char *commands = starter_resolve(starter->commands, studio->project.story, piece->id);
        const char *existing = studio->project.commands;
        const char *close = existing ? strrchr(existing, ']') : NULL, *open = commands ? strchr(commands, '[') : NULL;
        if (close && open) {
            SjBuffer out = {0};
            sj_put(&out, existing, (size_t)(close - existing));
            if (strspn(existing + 1, " \n") != (size_t)(close - existing - 1)) sj_puts(&out, ",");
            sj_puts(&out, open + 1);
            char *joined = sj_take(&out);
            if (joined) { free(studio->project.commands); studio->project.commands = joined; }
        }
        free(commands);
    }
    studio->selected = studio->project.count - 1;
}

static void place(Studio *studio, int starter_index, int cx, int cy)
{
    const Starter *starter = starter_at(starter_index);
    if (!starter) return;
    Placement placement = {starter, cx - starter->w / 2, cy - starter->h / 2};
    const int before = studio->selected;
    if (stage_try(studio, apply_place, &placement, starter->label)) {
        studio->row_focus = -1;
        studio_status(studio, false, "%s placed. Drag it, pull its corners, or change it on the desk.", starter->label);
    } else studio->selected = before;
}

static void apply_remove(Studio *studio, void *context)
{
    (void)context;
    /* Its resources leave with it: commands whose id begins "<id>-". */
    const Piece *piece = &studio->project.pieces[studio->selected];
    char prefix[64];
    snprintf(prefix, sizeof prefix, "%s-", piece->id);
    SjBuffer out = {0};
    sj_puts(&out, "[");
    bool first = true;
    for (int i = 0; i < 512; ++i) {
        char path[24], id[64] = "";
        snprintf(path, sizeof path, "%d", i);
        char *command = sj_get(studio->project.commands, path);
        if (!command) break;
        char *name = sj_get(command, "id");
        if (name) sj_string(name, id, sizeof id);
        free(name);
        if (strncmp(id, prefix, strlen(prefix))) {
            if (!first) sj_puts(&out, ",");
            sj_puts(&out, command);
            first = false;
        }
        free(command);
    }
    sj_puts(&out, "]");
    char *commands = sj_take(&out);
    if (commands) { free(studio->project.commands); studio->project.commands = commands; }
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
    studio->selected = studio->project.count - 1;
}

static void apply_nothing(Studio *studio, void *context) { (void)studio; (void)context; }

static void commit(Studio *studio)
{
    history_push(&studio->history, &studio->project);
    studio->unsaved = true;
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
    studio->unsaved = true;
    studio->code_stale = true;
    studio_status(studio, false, redo ? "Redone." : "Undone.");
}

bool studio_save(Studio *studio)
{
    char *text = project_save(&studio->project);
    char *pretty = text ? sj_pretty(text, 1) : NULL;
    FILE *file = pretty ? fopen(studio->file, "w") : NULL;
    const bool ok = file && fputs(pretty, file) >= 0;
    if (file) fclose(file);
    free(text);
    free(pretty);
    if (ok) { studio->unsaved = false; studio_status(studio, false, "Saved %s", studio->file); }
    else studio_status(studio, true, "Could not write %s", studio->file);
    return ok;
}

bool studio_open(Studio *studio, const char *path)
{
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
    snprintf(studio->file, sizeof studio->file, "%s", path);
    history_clear(&studio->history);
    history_push(&studio->history, &studio->project);
    studio->selected = -1;
    studio->rebuild = true;
    studio->code_stale = true;
    studio->unsaved = false;
    nk_story_set(studio->project.story, studio->now);
    return true;
}

static void export_project(Studio *studio)
{
    char directory[700], message[900];
    char base[600];
    snprintf(base, sizeof base, "%s", studio->file);
    char *dot = strstr(base, ".nocturne.json");
    if (dot) *dot = 0;
    snprintf(directory, sizeof directory, "%s-export", base);
    codegen_export(&studio->project, directory, message, sizeof message);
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

static void paint_shelf(Studio *studio, const NkInk *ink, int x, int y, int w, int h)
{
    const NkStory *s = nk_now();
    const NtRgba none = {0, 0, 0, 0};
    nk_glass(ink, x, y, w, h, s->deep, 0.80);
    nk_hits_add(&studio->hits, ink, x, y, w, h, HIT_SHELF_AREA, 0);
    nk_spaced(ink, x + 2, y + 1, "SHELF", s->dim);
    const int layers_h = studio->project.count ? (studio->project.count + 3 < h / 3 ? studio->project.count + 3 : h / 3) : 0;
    const int list_h = h - 3 - layers_h;
    int row = y + 3 - studio->shelf_scroll;
    const char *group = "";
    for (int i = 0; i < starter_count(); ++i) {
        const Starter *starter = starter_at(i);
        if (strcmp(group, starter->group)) {
            group = starter->group;
            if (i) ++row;
            if (row >= y + 3 && row < y + 3 + list_h) nk_spaced(ink, x + 2, row, group, s->faint);
            ++row;
        }
        if (row >= y + 3 && row < y + 3 + list_h) {
            const bool armed = studio->armed == i;
            if (armed) nk_fill(ink, x + 1, row, w - 2, 1, nk_alpha(s->c, 0.9));
            const NkType mark = {.fg = armed ? s->ink : s->c, .max = 3};
            nk_type(ink, x + 2, row, starter->mark, &mark);
            const NkType label = {.fg = armed ? s->ink : s->text, .max = w - 8};
            nk_type(ink, x + 6, row, starter->label, &label);
            nk_hits_add(&studio->hits, ink, x + 1, row, w - 2, 1, HIT_SHELF, i);
        }
        ++row;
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

static NtRgba parse_color(const char *text, NtRgba fallback)
{
    unsigned r, g, b;
    if (text[0] == '#' && sscanf(text + 1, "%2x%2x%2x", &r, &g, &b) == 3) return (NtRgba){(uint8_t)r, (uint8_t)g, (uint8_t)b, 255};
    return fallback;
}

static void paint_stage(Studio *studio, const NkInk *ink, int x, int y, int w, int h)
{
    const NkStory *s = nk_now();
    const NtRgba none = {0, 0, 0, 0};
    const Project *project = &studio->project;
    studio->stage_x = x; studio->stage_y = y; studio->stage_w = w; studio->stage_h = h;
    const int cx = x + (w - project->columns) / 2, cy = y + 1 + (h - 1 - project->rows) / 2;
    studio->canvas_x = cx;
    studio->canvas_y = cy;
    const NkInk clip = nk_sub(ink, x, y, w, h);
    const int lx = cx - x, ly = cy - y;

    /* The mat the canvas rests on, with rulers. */
    nk_glass(&clip, lx - 3, ly - 2, project->columns + 6, project->rows + 4, s->deep, 0.55);
    for (int i = 10; i < project->columns; i += 10) nk_textf(&clip, lx + i + 1, ly - 2, s->faint, "%d", i);
    for (int j = 0; j < project->rows; ++j)
        if (j % 5 == 0) nk_textf(&clip, lx - 3, ly + j, s->faint, "%2d", j);
    nk_hits_add(&studio->hits, &clip, 0, 0, w, h, HIT_STAGE, 0);

    const NkFrame edge = {.line = s->line};
    nk_frame(&clip, lx - 1, ly - 1 + (ly > 0 ? 0 : 1), project->columns + 2, project->rows + 2, &edge);
    for (int i = 0; i <= project->columns; i += 2)
        nk_glyph(&clip, lx + i, ly - 1, i % 10 == 0 ? "\xe2\x94\xac" : "\xe2\x94\x80", i % 10 == 0 ? s->dim : s->line, none);
    nk_clear(&clip, lx, ly, project->columns, project->rows, parse_color(project->background, s->ink));
    if (studio->frame) nk_blit(&clip, lx, ly, project->columns, project->rows, studio->frame, 1.0);

    if (studio->interact) {
        const NkFrame live = {.line = s->c, .line_to = s->b, .sheen = nk_alpha(s->bright, 0.9), .sheen_at = ink->t * 0.12};
        nk_frame(&clip, lx - 1, ly - 1, project->columns + 2, project->rows + 2, &live);
        return;
    }

    /* Guides appear while an edge is being pulled onto something. */
    if (studio->drag == DRAG_MOVE || studio->drag == DRAG_RESIZE) {
        if (studio->guide_x_on)
            for (int j = 0; j < project->rows; ++j) nk_glyph(&clip, lx + studio->guide_x - (studio->guide_x == project->columns), ly + j, "\xe2\x94\x8a", nk_alpha(s->b, 0.9), none);
        if (studio->guide_y_on)
            for (int i = 0; i < project->columns; ++i) nk_glyph(&clip, lx + i, ly + studio->guide_y - (studio->guide_y == project->rows), "\xe2\x94\x84", nk_alpha(s->b, 0.9), none);
    }

    if (studio->hover >= 0 && studio->hover != studio->selected && studio->hover < project->count && studio->drag == DRAG_NONE && studio->armed < 0) {
        const Piece *piece = &project->pieces[studio->hover];
        const NkFrame hover = {.line = nk_alpha(s->dim, 0.9)};
        nk_frame(&clip, lx + piece->x - 1, ly + piece->y - 1, piece->w + 2, piece->h + 2, &hover);
    }

    if (studio->selected >= 0 && studio->selected < project->count) {
        const Piece *piece = &project->pieces[studio->selected];
        const double target[4] = {lx + piece->x - 1, ly + piece->y - 1, piece->w + 2, piece->h + 2};
        int box[4];
        for (int k = 0; k < 4; ++k) {
            if (studio->drag == DRAG_MOVE || studio->drag == DRAG_RESIZE) nk_spring_set(&studio->sel[k], target[k], 0.06, ink->now);
            else nk_spring_to(&studio->sel[k], target[k], ink->now);
            box[k] = (int)floor(nk_spring_at(&studio->sel[k], ink->now) + 0.5);
        }
        const NkFrame chosen = {.line = s->c, .line_to = s->b, .sheen = nk_alpha(s->bright, 0.95), .sheen_at = ink->t * 0.25, .sheen_width = 0.16};
        nk_frame(&clip, box[0], box[1], box[2], box[3], &chosen);
        /* Eight handles: corners and edge midpoints. */
        const int hx[3] = {box[0], box[0] + box[2] / 2, box[0] + box[2] - 1}, hy[3] = {box[1], box[1] + box[3] / 2, box[1] + box[3] - 1};
        int handle = 0;
        for (int j = 0; j < 3; ++j)
            for (int i = 0; i < 3; ++i) {
                if (i == 1 && j == 1) continue;
                if ((i == 1 && box[2] < 7) || (j == 1 && box[3] < 4)) { ++handle; continue; }
                nk_glyph(&clip, hx[i], hy[j], "\xe2\x97\x86", s->bright, none);
                nk_hits_add(&studio->hits, &clip, hx[i], hy[j], 1, 1, HIT_HANDLE, handle++);
            }
        char tag[96];
        snprintf(tag, sizeof tag, " %s  %d\xc3\x97%d  at %d,%d ", piece->id, piece->w, piece->h, piece->x, piece->y);
        const int tag_y = box[1] > 0 ? box[1] - 1 : box[1] + box[3];
        nk_fill(&clip, box[0] + 1, tag_y, nk_measure(tag, 0), 1, nk_alpha(s->c, 0.94));
        nk_text(&clip, box[0] + 1, tag_y, tag, s->ink);
    }

    /* The piece about to be placed follows the pointer. */
    if (studio->armed >= 0 && studio->pointer_in) {
        const Starter *starter = starter_at(studio->armed);
        const int gx = studio->pointer_x - x - starter->w / 2, gy = studio->pointer_y - y - starter->h / 2;
        nk_glass(&clip, gx, gy, starter->w, starter->h, s->c, 0.18);
        const NkFrame ghost = {.line = s->c, .line_to = s->b, .sheen = nk_alpha(s->bright, 0.8), .sheen_at = ink->t * 0.4};
        nk_frame(&clip, gx - 1, gy - 1, starter->w + 2, starter->h + 2, &ghost);
        nk_text(&clip, gx, gy - 2 >= 0 ? gy - 2 : gy + starter->h + 1, starter->label, s->bright);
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
        nk_type(ink, sx + 4, sy + 4, "This language's runtime is not in this build yet.", &quiet);
        nk_type(ink, sx + 4, sy + 5, "The document (JSON) plays in every binding today.", &quiet);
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

static void paint_help(const NkInk *ink, int w, int h)
{
    const NkStory *s = nk_now();
    static const char *const lines[][2] = {
        {"click a material", "arm it, then click the stage to place it"},
        {"drag a piece", "move it; edges snap to their neighbours"},
        {"drag a \xe2\x97\x86 handle", "resize it"},
        {"arrows / shift+arrows", "nudge / resize by a cell"},
        {"desk", "click a value to edit; drag a number to scrub it"},
        {"k", "key the focused number at the playhead"},
        {"space  , .  home", "play or pause; step the playhead; rewind"},
        {"[  ]", "send the piece back or forward"},
        {"ctrl+d  delete", "duplicate; remove"},
        {"tab", "use the piece: keys and pointer go to the scene"},
        {"c", "the code sheet: the program this screen is"},
        {"ctrl+s  ctrl+e", "save the project; export applications"},
        {"ctrl+z  ctrl+y", "undo; redo"},
        {"1 2 3 4", "colour story for new pieces"},
        {"ctrl+q", "leave"},
    };
    const int n = (int)(sizeof lines / sizeof lines[0]), bw = 74, bh = n + 5, bx = (w - bw) / 2, by = (h - bh) / 2;
    nk_glass(ink, bx, by, bw, bh, s->deep, 0.96);
    const NkFrame frame = {.line = s->line, .line_to = nk_mix(s->line, s->b, 0.6), .sheen = nk_alpha(s->bright, 0.8), .sheen_at = ink->t * 0.06};
    nk_frame(ink, bx, by, bw, bh, &frame);
    nk_spaced(ink, bx + 3, by + 1, "HOW THE STUDIO WORKS", s->bright);
    for (int i = 0; i < n; ++i) {
        nk_text(ink, bx + 3, by + 3 + i, lines[i][0], s->c);
        nk_text(ink, bx + 28, by + 3 + i, lines[i][1], s->text);
    }
}

static NtResult studio_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    Studio *studio = (Studio *)state;
    const NkStory *s = nk_now();
    NkInk ink = nk_ink(paint, assigned);
    const int w = nk_w(&ink), h = nk_h(&ink);
    nk_hits_clear(&studio->hits);
    desk_build(studio);
    lanes_build(studio);

    if (studio->pointer_in)
        nk_glow(&ink, nk_spring_at(&studio->light_x, ink.now), nk_spring_at(&studio->light_y, ink.now), 26.0, nk_mix(s->b, s->bright, 0.3), 0.14);

    /* Top bar. */
    const NkType mark = {.fg = s->c, .fg_to = s->b, .gradient = true, .spacing = 1};
    int x = 3 + nk_type(&ink, 3, 1, "NOCTURNE", &mark);
    x += nk_text(&ink, x + 2, 1, "/", s->faint) + 4;
    const NkType sub = {.fg = s->text, .spacing = 1};
    x += nk_type(&ink, x, 1, "STUDIO", &sub) + 4;
    x += nk_text(&ink, x, 1, studio->project.name, s->bright);
    if (studio->unsaved) x += nk_text(&ink, x + 1, 1, "\xe2\x97\x8f", s->d) + 1;
    x += nk_textf(&ink, x + 2, 1, s->dim, "%d\xc3\x97%d  \xc2\xb7  %s", studio->project.columns, studio->project.rows, s->name) + 2;
    int rx = w - 3;
    static const char *const labels[] = {"save", "export", "code", "?"};
    for (int i = 3; i >= 0; --i) {
        rx -= nk_measure(labels[i], 0) + 3;
        button(studio, &ink, rx, 1, labels[i], HIT_BUTTON, i, i == BUTTON_CODE && studio->sheet_open);
    }
    rx -= 12;
    button(studio, &ink, rx, 1, studio->interact ? "using" : "design", HIT_MODE, 0, studio->interact);

    /* Panels. */
    studio->shelf_w = w >= 150 ? 24 : 20;
    studio->desk_w = w >= 170 ? 40 : w >= 140 ? 34 : 30;
    studio->timeline_h = 3 + (studio->lane_count > 2 ? studio->lane_count : 2);
    const int top = 3, bottom = h - 2, mid_x = 1 + studio->shelf_w + 1, mid_w = w - mid_x - studio->desk_w - 2;
    paint_shelf(studio, &ink, 1, top, studio->shelf_w, bottom - top);
    const int tl_y = bottom - studio->timeline_h;
    paint_stage(studio, &ink, mid_x, top, mid_w, tl_y - top - 1);
    studio->timeline_x = mid_x; studio->timeline_y = tl_y; studio->timeline_w = mid_w;
    timeline_paint(studio, &ink, mid_x, tl_y, mid_w, studio->timeline_h);
    nk_hits_add(&studio->hits, &ink, w - studio->desk_w - 1, top, studio->desk_w, bottom - top, HIT_DESK, 0);
    desk_paint(studio, &ink, w - studio->desk_w - 1, top, studio->desk_w, bottom - top);

    /* The line at the bottom: what just happened, or what can happen. */
    const bool fresh = studio->status[0] && ink.now - studio->status_at < 6000000;
    if (studio->scene_error[0]) nk_textf(&ink, 3, h - 1, s->bad, "the scene refused: %s", studio->scene_error);
    else if (fresh) nk_text(&ink, 3, h - 1, studio->status, studio->status_bad ? s->bad : s->text);
    else if (studio->armed >= 0) nk_textf(&ink, 3, h - 1, s->text, "%s \xc2\xb7 click the stage to place it \xc2\xb7 esc to put it back", starter_at(studio->armed)->hint);
    else if (studio->interact) nk_text(&ink, 3, h - 1, "Using the piece: keys and the pointer go to the scene. Tab returns to design.", s->text);
    else nk_text(&ink, 3, h - 1, "click a material, then the stage \xc2\xb7 drag to move \xc2\xb7 k keys a number \xc2\xb7 space plays \xc2\xb7 c code \xc2\xb7 ? help", s->dim);

    const double sheet = nk_spring_at(&studio->sheet, ink.now);
    if (sheet > 0.01) paint_sheet(studio, &ink, w, h, sheet);
    if (studio->help_open) paint_help(&ink, w, h);
    return NT_RESULT_OK;
}

/* ---- input ----------------------------------------------------------- */

static void forward(Studio *studio, const NtEvent *event, const NtCellPoint *at)
{
    if (!studio->scene) return;
    NtEvent copy = *event;
    if (at) {
        const NtCellPoint local = {at->x - studio->canvas_x, at->y - studio->canvas_y};
        if (event->kind == NT_EVENT_WHEEL) copy.data.wheel.position = local;
        else if (event->kind == NT_EVENT_POINTER_DOWN || event->kind == NT_EVENT_POINTER_MOVE || event->kind == NT_EVENT_POINTER_UP)
            copy.data.pointer.position = local;
    }
    NtDispatchResult result;
    const NtDispatchPolicy policy = {.traverse_focus = false};
    (void)nt_scene_dispatch(studio->scene, &copy, (NtByteView){0}, &policy, &result);
}

static void nudge(Studio *studio, int dx, int dy, bool resize)
{
    Piece *piece = &studio->project.pieces[studio->selected];
    if (resize) {
        if (piece->w + dx >= 1) piece->w += dx;
        if (piece->h + dy >= 1) piece->h += dy;
    } else { piece->x += dx; piece->y += dy; }
    slot_update(studio, piece);
    commit(studio);
}

static void on_key(Studio *studio, const NtEvent *event)
{
    const NtKeyInput in = event->data.key;
    const uint32_t code = in.key;
    const bool control = (in.modifiers & NT_MOD_CONTROL) != 0, shift = (in.modifiers & NT_MOD_SHIFT) != 0;
    if (control && (code == 'q' || code == 'c')) { nk_app_quit(); return; }
    if (studio->interact) {
        if (code == NT_KEY_TAB || code == NT_KEY_F2) { studio->interact = false; return; }
        forward(studio, event, NULL);
        return;
    }
    if (studio->editing) { desk_key(studio, event); return; }
    if (studio->help_open) { studio->help_open = false; return; }
    if (control) {
        if (code == 's') studio_save(studio);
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
    if (area == AREA_DESK && studio->selected >= 0) {
        if (code == NT_KEY_UP || code == NT_KEY_DOWN) {
            int next = studio->row_focus;
            do next += code == NT_KEY_UP ? -1 : 1;
            while (next >= 0 && next < studio->row_count && (studio->rows[next].kind == ROW_SECTION || studio->rows[next].kind == ROW_SWATCHES));
            if (next >= 0 && next < studio->row_count) studio->row_focus = next;
            return;
        }
        if (studio->row_focus >= 0 && (code == NT_KEY_LEFT || code == NT_KEY_RIGHT)) {
            desk_wheel(studio, studio->row_focus, code == NT_KEY_LEFT ? 1 : -1);
            return;
        }
        if (desk_key(studio, event)) return;
        /* Typing over a focused value replaces it: digits for a number, anything for text. */
        if (studio->row_focus >= 0 && studio->rows[studio->row_focus].kind == ROW_VALUE && !control && code >= 0x20 && code < 0x110000) {
            const FieldKind kind = studio->rows[studio->row_focus].value_kind;
            const bool numeric = kind == FIELD_NUMBER || kind == FIELD_INTEGER;
            const bool digit = (code >= '0' && code <= '9') || code == '-';
            if ((numeric && digit) || (!numeric && kind != FIELD_BOOLEAN && kind != FIELD_CHOICE && code != ' ')) {
                studio->editing = true;
                studio->edit[0] = 0;
                return;
            }
        }
    }
    const bool chosen = studio->selected >= 0 && studio->selected < studio->project.count;
    switch (code) {
    case NT_KEY_ESCAPE:
        if (studio->armed >= 0) studio->armed = -1;
        else if (studio->row_focus >= 0) { studio->row_focus = -1; area = AREA_STAGE; }
        else select_piece(studio, -1);
        break;
    case NT_KEY_TAB: case NT_KEY_F2: studio->interact = true; studio->armed = -1; break;
    case ' ': set_playing(studio, !studio->playing); break;
    case ',': set_playing(studio, false); seek(studio, studio->playhead - 0.05); break;
    case '.': set_playing(studio, false); seek(studio, studio->playhead + 0.05); break;
    case NT_KEY_HOME: seek(studio, 0.0); studio->rebuild = true; break;
    case 'c': studio->sheet_open = !studio->sheet_open; studio->code_stale = true; nk_spring_to(&studio->sheet, studio->sheet_open ? 1.0 : 0.0, studio->now); break;
    case '?': studio->help_open = true; break;
    case 'k':
        if (chosen && studio->row_focus >= 0 && studio->row_focus < studio->row_count) key_toggle(studio, &studio->rows[studio->row_focus]);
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

static void on_down(Studio *studio, NtCellPoint at, bool secondary)
{
    const NkHit *hit = nk_hits_at(&studio->hits, at.x, at.y);
    if (studio->help_open) { studio->help_open = false; return; }
    if (!hit) return;
    if (studio->editing && hit->id != desk_hit_row()) studio->editing = false;
    if (hit->id == HIT_SHELF) { studio->armed = studio->armed == hit->data ? -1 : hit->data; area = AREA_STAGE; }
    else if (hit->id == HIT_LAYER) { select_piece(studio, hit->data); area = AREA_STAGE; }
    else if (hit->id == HIT_MODE) { studio->interact = !studio->interact; studio->armed = -1; }
    else if (hit->id == HIT_LANG) { studio->language = hit->data; studio->code_stale = true; studio->code_scroll = 0; }
    else if (hit->id == HIT_BUTTON) {
        if (hit->data == BUTTON_SAVE) studio_save(studio);
        else if (hit->data == BUTTON_EXPORT) export_project(studio);
        else if (hit->data == BUTTON_HELP) studio->help_open = true;
        else { studio->sheet_open = !studio->sheet_open; studio->code_stale = true; nk_spring_to(&studio->sheet, studio->sheet_open ? 1.0 : 0.0, studio->now); }
    } else if (hit->id == HIT_HANDLE && studio->selected >= 0) {
        studio->drag = DRAG_RESIZE;
        studio->handle = hit->data;
        studio->before = studio->project.pieces[studio->selected];
        studio->grab_x = at.x;
        studio->grab_y = at.y;
        area = AREA_STAGE;
    } else if (hit->id == HIT_STAGE) {
        area = AREA_STAGE;
        studio->row_focus = -1;
        const int cx = at.x - studio->canvas_x, cy = at.y - studio->canvas_y;
        if (studio->armed >= 0) {
            place(studio, studio->armed, cx, cy);
            studio->armed = -1;
            return;
        }
        const int index = piece_at(studio, cx, cy);
        select_piece(studio, index);
        if (index >= 0) {
            studio->drag = DRAG_MOVE;
            studio->before = studio->project.pieces[index];
            studio->grab_x = at.x;
            studio->grab_y = at.y;
        }
    } else if (hit->id == desk_hit_row()) { area = AREA_DESK; desk_click(studio, hit->data, at.x, secondary); }
    else if (hit->id == desk_hit_key()) {
        area = AREA_DESK;
        studio->row_focus = hit->data;
        key_toggle(studio, &studio->rows[hit->data]);
    } else if (hit->id == desk_hit_swatch()) desk_swatch(studio, hit->data);
    else if (hit->id == timeline_hit_play()) set_playing(studio, !studio->playing);
    else if (hit->id == timeline_hit_loop()) {
        static const double loops[] = {2, 4, 6, 8, 12, 20};
        int next = 0;
        for (int i = 0; i < 6; ++i)
            if (studio->project.seconds >= loops[i]) next = (i + 1) % 6;
        studio->project.seconds = loops[next];
        if (studio->playhead > studio->project.seconds) seek(studio, 0.0);
        commit(studio);
    } else if (hit->id == timeline_hit_key()) {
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
    if (studio->drag == DRAG_MOVE && studio->selected >= 0) {
        Piece *piece = &studio->project.pieces[studio->selected];
        const int x = studio->before.x + at.x - studio->grab_x, y = studio->before.y + at.y - studio->grab_y;
        Piece moved = *piece;
        moved.x = x;
        moved.y = y;
        const Piece keep = *piece;
        *piece = moved;
        snap_piece(studio, piece);
        /* A piece stays on the canvas: at least one cell of it. */
        if (piece->x < 0) piece->x = 0;
        if (piece->y < 0) piece->y = 0;
        if (piece->x > studio->project.columns - 1) piece->x = studio->project.columns - 1;
        if (piece->y > studio->project.rows - 1) piece->y = studio->project.rows - 1;
        if (piece->x != keep.x || piece->y != keep.y) slot_update(studio, piece);
    } else if (studio->drag == DRAG_RESIZE && studio->selected >= 0) {
        Piece *piece = &studio->project.pieces[studio->selected];
        const int dx = at.x - studio->grab_x, dy = at.y - studio->grab_y;
        /* Handles run row by row: 0 1 2 / 3 . 4 / 5 6 7. */
        const int col = studio->handle < 3 ? studio->handle : studio->handle < 5 ? (studio->handle == 3 ? 0 : 2) : studio->handle - 5;
        const int row = studio->handle < 3 ? 0 : studio->handle < 5 ? 1 : 2;
        int x0 = studio->before.x, y0 = studio->before.y, x1 = x0 + studio->before.w, y1 = y0 + studio->before.h;
        if (col == 0) x0 += dx;
        if (col == 2) x1 += dx;
        if (row == 0) y0 += dy;
        if (row == 2) y1 += dy;
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 - x0 < 1) { if (col == 0) x0 = x1 - 1; else x1 = x0 + 1; }
        if (y1 - y0 < 1) { if (row == 0) y0 = y1 - 1; else y1 = y0 + 1; }
        if (piece->x != x0 || piece->y != y0 || piece->w != x1 - x0 || piece->h != y1 - y0) {
            piece->x = x0; piece->y = y0; piece->w = x1 - x0; piece->h = y1 - y0;
            slot_update(studio, piece);
        }
    } else if (studio->drag == DRAG_SCRUB) desk_scrub(studio, at.x);
    else if (studio->drag == DRAG_TIME)
        seek(studio, (double)(at.x - studio->lane_x) / (double)(studio->lane_w > 0 ? studio->lane_w : 1) * studio->project.seconds);
    else if (studio->drag == DRAG_KEY) {
        const double seconds = (double)(at.x - studio->lane_x) / (double)(studio->lane_w > 0 ? studio->lane_w : 1) * studio->project.seconds;
        key_move(studio, studio->key_lane, studio->key_index, seconds);
        seek(studio, floor(nk_clamp(seconds, 0.0, studio->project.seconds) * 20.0 + 0.5) / 20.0);
    } else {
        const int cx = at.x - studio->canvas_x, cy = at.y - studio->canvas_y;
        const NkHit *hit = nk_hits_at(&studio->hits, at.x, at.y);
        studio->hover = hit && (hit->id == HIT_STAGE || hit->id == HIT_HANDLE) ? piece_at(studio, cx, cy) : -1;
    }
}

static void on_up(Studio *studio, NtCellPoint at)
{
    const Drag drag = studio->drag;
    studio->drag = DRAG_NONE;
    studio->guide_x_on = studio->guide_y_on = false;
    if ((drag == DRAG_MOVE || drag == DRAG_RESIZE) && studio->selected >= 0) {
        const Piece *piece = &studio->project.pieces[studio->selected];
        if (piece->x != studio->before.x || piece->y != studio->before.y || piece->w != studio->before.w || piece->h != studio->before.h)
            commit(studio);
    } else if (drag == DRAG_SCRUB && at.x == studio->scrub_x && studio->row_focus >= 0) {
        /* A second click on the same number edits it as text; the first only focuses it. */
        static int last_row = -1;
        static NtTimeUs last_at;
        if (last_row == studio->row_focus && studio->now - last_at < 450000) {
            NtEvent enter = {.kind = NT_EVENT_KEY};
            enter.data.key = (NtKeyInput){NT_KEY_ENTER, 0, NT_KEY_PRESS};
            desk_key(studio, &enter);
            last_row = -1;
        } else {
            last_row = studio->row_focus;
            last_at = studio->now;
        }
    } else if (drag == DRAG_KEY && at.x == studio->grab_x) key_ease(studio, studio->key_lane, studio->key_index);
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
    const bool on_canvas = positioned && at.x >= studio->canvas_x && at.x < studio->canvas_x + studio->project.columns &&
                           at.y >= studio->canvas_y && at.y < studio->canvas_y + studio->project.rows;
    switch (event->kind) {
    case NT_EVENT_KEY:
        if (event->data.key.state != NT_KEY_RELEASE) on_key(studio, event);
        /* The character arrives as text, and only for a key left unconsumed. */
        if ((studio->interact || studio->editing) && nk_key_types(event)) reply->consume = false;
        break;
    case NT_EVENT_TEXT:
        if (studio->interact) forward(studio, event, NULL);
        else if (studio->editing) {
            char text[64];
            const size_t n = event->data.text.count < sizeof text - 1 ? event->data.text.count : sizeof text - 1;
            memcpy(text, event->data.text.data, n);
            text[n] = 0;
            desk_text(studio, text);
        }
        break;
    case NT_EVENT_PASTE:
        if (studio->interact) forward(studio, event, NULL);
        break;
    case NT_EVENT_POINTER_DOWN:
        if (!positioned) break;
        reply->capture = NT_CAPTURE_TAKE;
        if (studio->interact && on_canvas) forward(studio, event, &at);
        else on_down(studio, at, (event->data.pointer.button & NT_BUTTON_SECONDARY) != 0);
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
        if (studio->interact && on_canvas) forward(studio, event, &at);
        else if (hit && hit->id == HIT_SHEET) { studio->code_scroll += dy * 3; if (studio->code_scroll < 0) studio->code_scroll = 0; }
        else if (hit && hit->id == desk_hit_row()) desk_wheel(studio, hit->data, dy);
        else if (hit && hit->id == HIT_DESK) desk_wheel(studio, -1, dy);
        else if (hit && (hit->id == HIT_SHELF || hit->id == HIT_SHELF_AREA)) { studio->shelf_scroll += dy * 2; if (studio->shelf_scroll < 0) studio->shelf_scroll = 0; }
        else if (hit && (hit->id == timeline_hit_time() || hit->id == timeline_hit_key())) { set_playing(studio, false); seek(studio, studio->playhead + dy * 0.05); }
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
    studio->selected = studio->hover = studio->armed = studio->row_focus = -1;
    studio->key_lane = studio->key_index = -1;
    studio->playing = true;
    studio->language = LANG_C;
    for (int k = 0; k < 4; ++k) nk_spring_set(&studio->sel[k], 0.0, 0.06, 0);
    nk_spring_set(&studio->sheet, 0.0, 0.10, 0);
    return nt_tree_mount(studio->tree, parent, &studio_ops, studio, (NtMountOptions){true, true, true}, &studio->node) == NT_RESULT_OK;
}

void studio_frame(Studio *studio, NtTimeUs now, NtCellSize size)
{
    studio->now = now;
    studio->size = size;
    nk_story_tick(now);
    nk_sky_update(studio->sky, now);
    stage_update(studio, now);
    if (!nt_tree_focus(studio->tree).tree) (void)nt_tree_set_focus(studio->tree, studio->node);
    (void)nt_tree_invalidate(studio->tree, studio->node, NT_INVALIDATE_PAINT);
}
