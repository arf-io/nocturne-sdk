/* The material desk: every field of the selected piece, generated from the
 * registry's field tables, edited in place. */
#include "studio.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HIT_ROW = 100, HIT_ROW_KEY, HIT_SWATCH };

static const char *const geometry_names[4] = {"x", "y", "width", "height"};

static bool is_open(const Studio *studio, const char *path)
{
    for (int i = 0; i < studio->open_count; ++i)
        if (!strcmp(studio->open[i], path)) return true;
    return false;
}

static void toggle_open(Studio *studio, const char *path)
{
    for (int i = 0; i < studio->open_count; ++i)
        if (!strcmp(studio->open[i], path)) {
            memmove(&studio->open[i], &studio->open[i + 1], (size_t)(studio->open_count - i - 1) * sizeof studio->open[0]);
            --studio->open_count;
            return;
        }
    if (studio->open_count < 48) snprintf(studio->open[studio->open_count++], sizeof studio->open[0], "%s", path);
}

static bool is_keyed(const char *value)
{
    return value && strstr(value, "\"track\"") != NULL && strstr(value, "\"expression\"") != NULL;
}

static Row *add_row(Studio *studio, RowKind kind, const char *path, const char *label, int depth)
{
    if (studio->row_count >= ROWS_MAX) return NULL;
    Row *row = &studio->rows[studio->row_count++];
    memset(row, 0, sizeof *row);
    row->kind = kind;
    row->depth = depth;
    snprintf(row->path, sizeof row->path, "%s", path);
    snprintf(row->label, sizeof row->label, "%s", label);
    return row;
}

static void add_fields(Studio *studio, const Piece *piece, const Field *fields, int count, const char *prefix, int depth)
{
    for (int i = 0; i < count; ++i) {
        const Field *field = &fields[i];
        char path[112];
        snprintf(path, sizeof path, "%s%s%s", prefix, *prefix ? "." : "", field->name);
        char *value = sj_get(piece->fields, path);
        const bool group = field->kind == FIELD_OBJECT && !field->list && field->field_count > 0 && !is_keyed(value) &&
                           !(value && strstr(value, "\"expression\""));
        Row *row = add_row(studio, group ? ROW_GROUP : ROW_VALUE, path, field->name, depth);
        if (!row) { free(value); return; }
        row->field = field;
        row->set = value != NULL;
        row->keyed = is_keyed(value);
        row->value_kind = field->list ? FIELD_OTHER : field->kind;
        if (group) {
            row->open = is_open(studio, path);
            if (row->open && depth < 4) add_fields(studio, piece, field->fields, field->field_count, path, depth + 1);
        } else if (row->value_kind == FIELD_COLOR && studio->row_focus == studio->row_count - 1)
            add_row(studio, ROW_SWATCHES, path, "", depth);
        free(value);
    }
}

void desk_build(Studio *studio)
{
    studio->row_count = 0;
    if (studio->selected < 0 || studio->selected >= studio->project.count) return;
    const Piece *piece = &studio->project.pieces[studio->selected];
    add_row(studio, ROW_SECTION, "", "PLACE", 0);
    for (int i = 0; i < 4; ++i) {
        Row *row = add_row(studio, ROW_VALUE, geometry_names[i], geometry_names[i], 0);
        if (!row) return;
        row->geometry = true;
        row->set = true;
        row->value_kind = FIELD_INTEGER;
        char *track = piece->motion ? sj_get(piece->motion, geometry_names[i]) : NULL;
        row->keyed = track != NULL;
        free(track);
    }
    add_row(studio, ROW_SECTION, "", "MATERIAL", 0);
    const Op *op = vocab_op(piece->op);
    if (op) add_fields(studio, piece, op->fields, op->field_count, "", 0);
}

static int geometry_index(const char *name)
{
    for (int i = 0; i < 4; ++i)
        if (!strcmp(name, geometry_names[i])) return i;
    return -1;
}

static int *geometry_slot(Piece *piece, int index)
{
    return index == 0 ? &piece->x : index == 1 ? &piece->y : index == 2 ? &piece->w : &piece->h;
}

char *desk_value(const Studio *studio, const Row *row)
{
    if (studio->selected < 0) return NULL;
    const Piece *piece = &studio->project.pieces[studio->selected];
    char text[64];
    if (row->geometry) {
        const int index = geometry_index(row->path);
        double value = (double)*geometry_slot((Piece *)piece, index);
        if (row->keyed) {
            char *track = sj_get(piece->motion, row->path);
            Lane lane;
            if (track && lane_read(track, &lane)) value = floor(lane_sample(&lane, studio->playhead) + 0.5);
            free(track);
        }
        sj_number_text(value, text, sizeof text);
        return sj_dup(text);
    }
    char *value = sj_get(piece->fields, row->path);
    if (value && row->keyed) {
        Lane lane;
        if (lane_read(value, &lane)) {
            double sampled = lane_sample(&lane, studio->playhead);
            if (row->value_kind == FIELD_INTEGER) sampled = floor(sampled + 0.5);
            sj_number_text(sampled, text, sizeof text);
            free(value);
            return sj_dup(text);
        }
    }
    return value;
}

/* ---- applying -------------------------------------------------------- */

typedef struct Change { const Row *row; const char *value; } Change;

static void apply_change(Studio *studio, void *context)
{
    const Change *change = context;
    Piece *piece = &studio->project.pieces[studio->selected];
    if (change->row->geometry) {
        double value;
        if (!sj_number(change->value, &value)) return;
        int *slot = geometry_slot(piece, geometry_index(change->row->path));
        const bool extent = slot == &piece->w || slot == &piece->h;
        *slot = (int)floor(value + 0.5);
        if (*slot < (extent ? 1 : 0)) *slot = extent ? 1 : 0;
        return;
    }
    char *fields = sj_set(piece->fields, change->row->path, change->value);
    if (fields) { free(piece->fields); piece->fields = fields; }
}

void desk_set(Studio *studio, const Row *row, const char *value)
{
    if (studio->selected < 0) return;
    if (row->keyed && value) {
        double number;
        if (sj_number(value, &number)) { key_set(studio, row, number); return; }
    }
    Change change = {row, value};
    char what[160];
    snprintf(what, sizeof what, "%s", row->label);
    stage_try(studio, apply_change, &change, what);
}

/* ---- painting -------------------------------------------------------- */

static bool parse_hex(const char *value, NtRgba *out)
{
    char text[32];
    if (!sj_string(value, text, sizeof text) || text[0] != '#' || strlen(text) < 7) return false;
    unsigned r, g, b, a = 255;
    if (sscanf(text + 1, "%2x%2x%2x%2x", &r, &g, &b, &a) < 3) return false;
    *out = (NtRgba){(uint8_t)r, (uint8_t)g, (uint8_t)b, (uint8_t)a};
    return true;
}

static const NtRgba *swatches(const NkStory *s, int *count)
{
    static NtRgba list[18];
    const NtRgba all[] = {s->ink, s->deep, s->raised, s->line, s->faint, s->dim, s->text, s->bright,
                          s->a, s->b, s->c, s->d, s->e, s->good, s->warn, s->bad};
    memcpy(list, all, sizeof all);
    *count = (int)(sizeof all / sizeof all[0]);
    return list;
}

void desk_paint(Studio *studio, const NkInk *ink, int x, int y, int w, int h)
{
    const NkStory *s = nk_now();
    const NtRgba none = {0, 0, 0, 0};
    nk_glass(ink, x, y, w, h, s->deep, 0.80);
    nk_spaced(ink, x + 2, y + 1, "MATERIAL DESK", s->dim);
    if (studio->selected < 0 || studio->selected >= studio->project.count) {
        const NkType quiet = {.fg = s->faint, .max = w - 4};
        nk_type(ink, x + 2, y + 4, "Nothing selected.", &quiet);
        nk_type(ink, x + 2, y + 6, "Pick a material from the shelf", &quiet);
        nk_type(ink, x + 2, y + 7, "and click the stage to place it.", &quiet);
        return;
    }
    const Piece *piece = &studio->project.pieces[studio->selected];
    const Op *op = vocab_op(piece->op);
    const NkType name = {.fg = s->bright, .max = w - 4};
    nk_type(ink, x + 2, y + 3, piece->id, &name);
    nk_text(ink, x + 2 + nk_measure(piece->id, 0) + 2, y + 3, piece->op, s->c);
    if (op) {
        const NkType help = {.fg = s->dim, .max = w - 4};
        nk_type(ink, x + 2, y + 4, op->help, &help);
    }
    const int top = y + 6, visible = h - 7, value_x = x + w * 9 / 20;
    if (studio->desk_scroll > studio->row_count - visible) studio->desk_scroll = studio->row_count - visible;
    if (studio->desk_scroll < 0) studio->desk_scroll = 0;
    for (int i = studio->desk_scroll; i < studio->row_count && i - studio->desk_scroll < visible; ++i) {
        const Row *row = &studio->rows[i];
        const int ry = top + i - studio->desk_scroll, lx = x + 2 + row->depth * 2;
        const bool focus = i == studio->row_focus;
        if (row->kind == ROW_SECTION) {
            nk_spaced(ink, x + 2, ry, row->label, s->faint);
            continue;
        }
        if (row->kind == ROW_SWATCHES) {
            int count;
            const NtRgba *colors = swatches(s, &count);
            for (int k = 0; k < count && value_x - 4 + k * 2 + 1 < x + w - 1; ++k) {
                nk_fill(ink, x + 3 + k * 2, ry, 2, 1, colors[k]);
                nk_hits_add(&studio->hits, ink, x + 3 + k * 2, ry, 2, 1, HIT_SWATCH, i * 100 + k);
            }
            continue;
        }
        if (focus) nk_fill(ink, x + 1, ry, w - 2, 1, nk_alpha(s->raised, 0.9));
        nk_hits_add(&studio->hits, ink, x + 1, ry, w - 2, 1, HIT_ROW, i);
        if (row->kind == ROW_GROUP) {
            nk_glyph(ink, lx, ry, row->open ? "\xe2\x96\xbe" : "\xe2\x96\xb8", s->dim, none);
            nk_text(ink, lx + 2, ry, row->label, row->set ? s->text : s->dim);
            if (row->set && !row->open) nk_glyph(ink, x + w - 3, ry, "\xc2\xb7", s->c, none);
            continue;
        }
        const NkType label = {.fg = row->set ? s->text : s->dim, .max = value_x - lx - 1};
        nk_type(ink, lx, ry, row->label, &label);
        const int room = x + w - 5 - value_x;
        if (focus && studio->editing) {
            nk_fill(ink, value_x - 1, ry, room + 2, 1, s->ink);
            const NkType edit = {.fg = s->bright, .max = room};
            const int n = nk_type(ink, value_x, ry, studio->edit, &edit);
            if (((int)(ink->t * 2.0)) % 2 == 0) nk_glyph(ink, value_x + (n < room ? n : room), ry, "\xe2\x96\x8f", s->c, none);
            continue;
        }
        char *value = desk_value(studio, row);
        if (!value) {
            nk_glyph(ink, value_x, ry, "\xe2\x80\x94", s->faint, none);
        } else if (row->value_kind == FIELD_BOOLEAN) {
            const bool on = !strcmp(value, "true");
            nk_glyph(ink, value_x, ry, on ? "\xe2\x97\x8f" : "\xe2\x97\x8b", on ? s->c : s->dim, none);
            nk_text(ink, value_x + 2, ry, on ? "on" : "off", on ? s->text : s->dim);
        } else if (row->value_kind == FIELD_COLOR) {
            NtRgba color;
            char text[32] = "";
            if (parse_hex(value, &color)) {
                nk_fill(ink, value_x, ry, 2, 1, color);
                sj_string(value, text, sizeof text);
                nk_text(ink, value_x + 3, ry, text, s->text);
            } else {
                const NkType raw = {.fg = s->dim, .max = room};
                nk_type(ink, value_x, ry, value, &raw);
            }
        } else if (row->value_kind == FIELD_CHOICE) {
            char text[64] = "";
            sj_string(value, text, sizeof text);
            nk_glyph(ink, value_x, ry, "\xe2\x80\xb9", s->faint, none);
            const NkType choice = {.fg = s->text, .max = room - 4};
            const int n = nk_type(ink, value_x + 2, ry, text, &choice);
            nk_glyph(ink, value_x + 3 + n, ry, "\xe2\x80\xba", s->faint, none);
        } else if (row->value_kind == FIELD_STRING || row->value_kind == FIELD_GLYPH) {
            char text[400] = "";
            const NkType string = {.fg = s->text, .max = room};
            if (sj_string(value, text, sizeof text)) nk_type(ink, value_x, ry, text, &string);
            else nk_type(ink, value_x, ry, value, &string);
        } else if (row->value_kind == FIELD_NUMBER || row->value_kind == FIELD_INTEGER) {
            const NkType number = {.fg = row->keyed ? s->d : s->text, .max = room};
            nk_type(ink, value_x, ry, value, &number);
        } else {
            const NkType raw = {.fg = s->dim, .max = room};
            nk_type(ink, value_x, ry, value, &raw);
        }
        free(value);
        if (row->value_kind == FIELD_NUMBER || row->value_kind == FIELD_INTEGER) {
            nk_glyph(ink, x + w - 3, ry, row->keyed ? "\xe2\x97\x86" : "\xe2\x97\x87", row->keyed ? s->d : s->faint, none);
            nk_hits_add(&studio->hits, ink, x + w - 4, ry, 3, 1, HIT_ROW_KEY, i);
        }
    }
    if (studio->row_focus >= 0 && studio->row_focus < studio->row_count && studio->rows[studio->row_focus].field) {
        const NkType help = {.fg = s->dim, .max = w - 4};
        nk_type(ink, x + 2, y + h - 1, studio->rows[studio->row_focus].field->help, &help);
    }
}

/* ---- input ----------------------------------------------------------- */

static void begin_edit(Studio *studio, const Row *row)
{
    char *value = desk_value(studio, row);
    studio->edit[0] = 0;
    if (value) {
        if (row->value_kind == FIELD_STRING || row->value_kind == FIELD_GLYPH || row->value_kind == FIELD_COLOR ||
            row->value_kind == FIELD_CHOICE) {
            if (!sj_string(value, studio->edit, sizeof studio->edit)) snprintf(studio->edit, sizeof studio->edit, "%s", value);
        } else snprintf(studio->edit, sizeof studio->edit, "%s", value);
    }
    free(value);
    studio->editing = true;
}

static void commit_edit(Studio *studio)
{
    const Row row = studio->rows[studio->row_focus];
    studio->editing = false;
    if (!studio->edit[0]) { desk_set(studio, &row, NULL); return; }
    const bool text = row.value_kind == FIELD_STRING || row.value_kind == FIELD_GLYPH || row.value_kind == FIELD_COLOR ||
                      row.value_kind == FIELD_CHOICE;
    if (text && studio->edit[0] != '{') {
        char *quoted = sj_quote(studio->edit);
        if (quoted) desk_set(studio, &row, quoted);
        free(quoted);
    } else if (sj_valid(studio->edit)) desk_set(studio, &row, studio->edit);
    else studio_status(studio, true, "%s: not a JSON value", row.label);
}

static void cycle_choice(Studio *studio, const Row *row, int direction)
{
    if (!row->field || !row->field->choice_count) return;
    char *value = desk_value(studio, row);
    char current[64] = "";
    if (value) sj_string(value, current, sizeof current);
    free(value);
    int index = direction > 0 ? -1 : 0;
    for (int i = 0; i < row->field->choice_count; ++i)
        if (!strcmp(row->field->choices[i], current)) index = i;
    index = (index + direction + row->field->choice_count) % row->field->choice_count;
    char *quoted = sj_quote(row->field->choices[index]);
    if (quoted) desk_set(studio, row, quoted);
    free(quoted);
}

static double step_of(const Row *row)
{
    if (row->value_kind == FIELD_INTEGER) return 1.0;
    if (row->field && row->field->bounded && row->field->maximum > row->field->minimum &&
        row->field->maximum - row->field->minimum <= 1000.0)
        return (row->field->maximum - row->field->minimum) / 50.0;
    return 0.1;
}

static void nudge(Studio *studio, const Row *row, double delta)
{
    char *value = desk_value(studio, row);
    double number = 0.0;
    if (value) sj_number(value, &number);
    free(value);
    number += delta;
    if (row->field && row->field->bounded) number = nk_clamp(number, row->field->minimum, row->field->maximum);
    char text[64];
    sj_number_text(number, text, sizeof text);
    desk_set(studio, row, text);
}

void desk_click(Studio *studio, int index, int x, bool secondary)
{
    if (index < 0 || index >= studio->row_count) return;
    if (studio->editing && index != studio->row_focus) commit_edit(studio);
    studio->row_focus = index;
    const Row row = studio->rows[index];
    if (row.kind == ROW_GROUP) { toggle_open(studio, row.path); return; }
    if (row.kind != ROW_VALUE) return;
    switch (row.value_kind) {
    case FIELD_BOOLEAN: {
        char *value = desk_value(studio, &row);
        desk_set(studio, &row, value && !strcmp(value, "true") ? "false" : "true");
        free(value);
        break;
    }
    case FIELD_CHOICE: cycle_choice(studio, &row, secondary ? -1 : 1); break;
    case FIELD_NUMBER:
    case FIELD_INTEGER: {
        char *value = desk_value(studio, &row);
        studio->scrub_from = 0.0;
        if (value) sj_number(value, &studio->scrub_from);
        free(value);
        studio->scrub_x = x;
        studio->drag = DRAG_SCRUB;
        break;
    }
    case FIELD_COLOR: break;      /* the swatches opened under it */
    default: begin_edit(studio, &row); break;
    }
}

void desk_scrub(Studio *studio, int x)
{
    if (studio->row_focus < 0 || studio->row_focus >= studio->row_count) return;
    const Row row = studio->rows[studio->row_focus];
    double number = studio->scrub_from + (double)(x - studio->scrub_x) * step_of(&row);
    if (row.field && row.field->bounded) number = nk_clamp(number, row.field->minimum, row.field->maximum);
    if (row.value_kind == FIELD_INTEGER) number = floor(number + 0.5);
    char text[64];
    sj_number_text(number, text, sizeof text);
    char *current = desk_value(studio, &row);
    if (!current || strcmp(current, text)) desk_set(studio, &row, text);
    free(current);
}

void desk_wheel(Studio *studio, int index, int dy)
{
    if (index < 0 || index >= studio->row_count) { studio->desk_scroll += dy * 2; return; }
    const Row row = studio->rows[index];
    if (index == studio->row_focus && row.kind == ROW_VALUE &&
        (row.value_kind == FIELD_NUMBER || row.value_kind == FIELD_INTEGER))
        nudge(studio, &row, -dy * step_of(&row));
    else studio->desk_scroll += dy * 2;
}

void desk_text(Studio *studio, const char *text)
{
    if (!studio->editing) return;
    const size_t n = strlen(studio->edit), add = strlen(text);
    if (n + add + 1 < sizeof studio->edit) memcpy(studio->edit + n, text, add + 1);
}

/* Keys the desk takes while a row is focused. True when it used the key. */
bool desk_key(Studio *studio, const NtEvent *event)
{
    const uint32_t code = event->data.key.key;
    if (studio->editing) {
        if (code == NT_KEY_ENTER) commit_edit(studio);
        else if (code == NT_KEY_ESCAPE) studio->editing = false;
        else if (code == NT_KEY_BACKSPACE) {
            size_t n = strlen(studio->edit);
            while (n > 0 && ((unsigned char)studio->edit[n - 1] & 0xc0) == 0x80) --n;
            if (n > 0) --n;
            studio->edit[n] = 0;
        }
        return true;
    }
    if (studio->row_focus < 0 || studio->row_focus >= studio->row_count) return false;
    const Row row = studio->rows[studio->row_focus];
    if (code == NT_KEY_ENTER && row.kind == ROW_VALUE) { begin_edit(studio, &row); return true; }
    if (code == NT_KEY_ENTER && row.kind == ROW_GROUP) { toggle_open(studio, row.path); return true; }
    if ((code == NT_KEY_BACKSPACE || code == NT_KEY_DELETE) && row.kind != ROW_SECTION && !row.geometry) {
        desk_set(studio, &row, NULL);
        return true;
    }
    return false;
}

/* The desk's own hit ids, for the studio's pointer handling. */
int desk_hit_row(void) { return HIT_ROW; }
int desk_hit_key(void) { return HIT_ROW_KEY; }
int desk_hit_swatch(void) { return HIT_SWATCH; }

void desk_swatch(Studio *studio, int data)
{
    const int index = data / 100, which = data % 100;
    if (index < 1 || index >= studio->row_count) return;
    int count;
    const NtRgba *colors = swatches(nk_now(), &count);
    if (which >= count) return;
    char value[16];
    snprintf(value, sizeof value, "\"#%02x%02x%02x\"", colors[which].red, colors[which].green, colors[which].blue);
    const Row row = studio->rows[index - 1];
    desk_set(studio, &row, value);
}
