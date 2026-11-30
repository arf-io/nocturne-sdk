/* Forms: every option of the selection as a field with an editor that fits
 * its type, generated from the vocabulary the scene describes.
 *
 * The desk shows the options that matter most for the selected piece (the
 * ones set, and the basics and data); the All options sheet shows every
 * option, the common element ones too, grouped in layers. Numbers scrub,
 * step and take typed values; toggles flip; choices, resources and named
 * formulas open a picker; colours offer the story's swatches and take an
 * exact value; groups and tuples fold; lists add, move and remove rows.
 * Nobody types JSON: what is typed is a number, a colour or text. */
#include "studio.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HIT_FORM = 100 };
enum { SUB_BODY, SUB_KEY, SUB_ADD, SUB_UP, SUB_DOWN, SUB_REMOVE, SUB_ALL, SUB_WAVE, SUB_SWATCH = 16 };

/* A number that oscillates: the scene's {"wave": ...} leaf, as fields. */
static char *wave_shapes[] = {"sine", "triangle", "saw", "square"};
static Field wave_fields[] = {
    {.name = "shape", .help = "sine starts at min; triangle, saw (rising) and square.", .kind = FIELD_CHOICE, .choices = wave_shapes, .choice_count = 4, .fallback = "\"sine\""},
    {.name = "periodUs", .help = "One cycle, in microseconds (1000000 is a second).", .kind = FIELD_INTEGER, .bounded = true, .minimum = 1000, .maximum = 3600000000.0},
    {.name = "min", .help = "The low value.", .kind = FIELD_NUMBER, .fallback = "0"},
    {.name = "max", .help = "The high value.", .kind = FIELD_NUMBER, .fallback = "1"},
    {.name = "phase", .help = "Where in the cycle it starts, in turns (0 to 1).", .kind = FIELD_NUMBER, .bounded = true, .minimum = 0, .maximum = 1, .fallback = "0"},
};
static Field wave_field = {.name = "wave", .help = "A number that oscillates over time.", .kind = FIELD_OBJECT, .fields = wave_fields, .field_count = 5};

const char *const layer_names[LAYER_COUNT] = {"Basics", "Layout", "Style", "Motion", "Data", "Interaction"};
static const char *const geometry_names[4] = {"x", "y", "width", "height"};

/* ---- what a piece does when the screen runs -------------------------- */

static char *feed_sources[] = {"walk", "series", "bars", "clock", "counter", "cycle", "log", "messages", "follow"};
static char *status_modes[] = {"fade", "static", "horizontal", "vertical", "pop", "horizontal-fade", "vertical-fade"};
static Field feed_members[] = {
    {.name = "target", .help = "The element it writes: this piece or one of its parts.", .kind = FIELD_ELEMENT},
    {.name = "field", .help = "The option it writes: value, data, text, entries, messages, label...", .kind = FIELD_STRING},
    {.name = "source", .help = "walk, series (plot data), bars, clock, counter, cycle, log (list entries), messages, follow (a list's selection or a checkbox).",
     .kind = FIELD_CHOICE, .choices = feed_sources, .choice_count = 9, .fallback = "\"walk\""},
    {.name = "min", .help = "The low end of the numbers.", .kind = FIELD_NUMBER, .fallback = "0"},
    {.name = "max", .help = "The high end of the numbers.", .kind = FIELD_NUMBER, .fallback = "100"},
    {.name = "step", .help = "How far a walk moves at most, or what a counter adds.", .kind = FIELD_NUMBER, .fallback = "1"},
    {.name = "intervalUs", .help = "How often it writes, in microseconds (1000000 is a second).", .kind = FIELD_INTEGER, .bounded = true, .minimum = 16000, .maximum = 3600000000.0, .fallback = "500000"},
    {.name = "count", .help = "Points of a series, bars, or lines of a log.", .kind = FIELD_INTEGER, .bounded = true, .minimum = 1, .maximum = 128, .fallback = "24"},
    {.name = "round", .help = "Whole numbers only.", .kind = FIELD_BOOLEAN, .fallback = "false"},
    {.name = "restart", .help = "Also write startUs, so a text effect plays its entrance again for each new value.", .kind = FIELD_BOOLEAN, .fallback = "false"},
    {.name = "lines", .help = "Text for cycle, messages and follow; templates for log, where each # becomes a number.", .kind = FIELD_STRING, .list = true, .max_items = 32},
    {.name = "colors", .help = "Colours for bars, in turn.", .kind = FIELD_COLOR, .list = true, .max_items = 32},
    {.name = "format", .help = "How a clock reads, as strftime: %H:%M:%S.", .kind = FIELD_STRING, .fallback = "\"%H:%M:%S\""},
    {.name = "member", .help = "The member of each log entry the line goes in.", .kind = FIELD_STRING, .fallback = "\"label\""},
    {.name = "mode", .help = "How a message arrives.", .kind = FIELD_CHOICE, .choices = status_modes, .choice_count = 7, .fallback = "\"fade\""},
    {.name = "from", .help = "For follow: the list whose selection picks the line. For log: the prompt or editor whose text filters it.", .kind = FIELD_ELEMENT},
    {.name = "seed", .help = "Starts the numbers somewhere else.", .kind = FIELD_INTEGER, .bounded = true, .minimum = 0, .maximum = 4294967295.0},
};
static char *rule_events[] = {"activated", "choice-changed", "checkbox-changed", "item-changed", "editor-submitted", "editor-changed", "scroll-changed"};
static char *rule_actions[] = {"set", "show", "hide", "focus"};
static Field rule_members[] = {
    {.name = "when", .help = "What the person does: press it, change a choice, check a box, submit text...", .kind = FIELD_CHOICE, .choices = rule_events, .choice_count = 7, .fallback = "\"activated\""},
    {.name = "source", .help = "Whose event: this piece, or one of its parts.", .kind = FIELD_ELEMENT},
    {.name = "do", .help = "set an option, show a hidden part, hide an element, or move focus.", .kind = FIELD_CHOICE, .choices = rule_actions, .choice_count = 4, .fallback = "\"set\""},
    {.name = "target", .help = "The element it acts on.", .kind = FIELD_ELEMENT},
    {.name = "field", .help = "For set: the option, such as text, value or checked.", .kind = FIELD_STRING},
    {.name = "value", .help = "For set: a number, true or false, or text.", .kind = FIELD_STRING},
};
static Field data_fields[] = {
    {.name = "feeds", .help = "Live data written into this piece while the screen runs, in the Studio and the exported program.",
     .kind = FIELD_OBJECT, .list = true, .max_items = 32, .fields = feed_members, .field_count = 17},
    {.name = "rules", .help = "What happens when the person uses this piece: compiled to scene triggers.",
     .kind = FIELD_OBJECT, .list = true, .max_items = 32, .fields = rule_members, .field_count = 6},
    {.name = "hidden", .help = "Parts that start hidden, for a rule to show.", .kind = FIELD_ELEMENT, .list = true, .max_items = 12},
};
static bool building_data;      /* rows being built edit the piece's data */

int form_hit(void) { return HIT_FORM; }
Form *form_of(Studio *studio, int data) { return (data >> 24) == 1 ? &studio->options : &studio->desk; }

/* ---- what a field is ------------------------------------------------- */

static bool named(const char *name, const char *const *names)
{
    for (; *names; ++names)
        if (!strcmp(name, *names)) return true;
    return false;
}

int field_layer(const Field *field)
{
    static const char *const basics[] = {"text", "label", "value", "title", "message", "kind", "face", "draw", "prefix", "glyph",
                                         "dismissLabel", "provider", "mesh", "art", "notification", "lines", NULL};
    static const char *const layout[] = {"padding", "preferred", "width", "gap", "item", "items", "horizontal", "vertical", "align",
                                         "wrap", "bounds", "columns", "rows", "layout", "position", "insets", "region", "floating",
                                         "dock", "dockExtent", "mode", "side", "inset", "top", "control", "minRows", "maxRows",
                                         "extraRows", "sizeByTextRows", "overhangRows", "visibleRows", "raster", "cardClip",
                                         "transform", "direction", "tabStop", "ellipsis", "flow", "center", "scrollColumns",
                                         "scrollRows", "requested", "size", "messageRows", "margin", "maximum", "reversed",
                                         "vertical", "offset", "unit", "show", "gutter", NULL};
    static const char *const style[] = {"foreground", "background", "fill", "border", "borderInk", "glyphs", "style", "filled",
                                        "remaining", "thumb", "track", "tint", "wire", "ink", "scrim", "mix", "fillMix", "material",
                                        "ascii", "framed", "ramp", "sample", "sampling", "composite", "light", "paint", "marks",
                                        "textInk", "prefixInk", "textScrim", "textMix", "selection", "caret", "action", "actionBorder",
                                        "actionUsed", "node", "pinned", "edge", "selected", "stroke", "shade", "subcells", "inkAlpha",
                                        "paintHook", "palette", "colors", "texture", "textureSampling", "meshSampling", "edgeTag",
                                        "frames", "sequence", "thumbGlyph", "trackGlyph", "focusedThumbGlyph", "focusedTrackGlyph",
                                        "newline", "spans", "gamut", NULL};
    static const char *const motion[] = {"effect", "pattern", "motion", "clock", "emitter", "schedule", "settle", "expiresAt",
                                         "speedX", "speedY", "easing", "azimuth", "elevation", "distance", "turnPerSecond", "camera",
                                         "projection", "view", "fieldOfView", "orthographic", "customCamera", "focus", "rig", "flight",
                                         "pose", NULL};
    static const char *const data[] = {"data", "entries", "nodes", "edges", "labels", "content", "viewport", "meshes", "layers",
                                       "points", "lines", "messages", "controls", "actions", "source", "cells", "words", "obj",
                                       "triangles", "surfaces", "thickness", "flows", "sinks", "bodies", "emitters", "backdrop",
                                       "draws", "paints", "overlays", "environment", "series", "ansi", "ansiBase64", NULL};
    static const char *const interaction[] = {"enabled", "focusable", "hitTestable", "role", "keys", "readOnly", "submitOnEnter",
                                              "scrollKeys", "dismissible", "draggable", "resizable", "followCaret", "showCaret",
                                              "dismissOnAction", "checked", "modal", "effects", "draft", "hovered", NULL};
    const char *name = field->name;
    /* "selected" is an index on a list and a colour on a graph. */
    if (!strcmp(name, "selected") || !strcmp(name, "node")) return field->kind == FIELD_COLOR ? LAYER_STYLE : LAYER_INTERACTION;
    if (named(name, basics)) return LAYER_BASICS;
    if (named(name, interaction)) return LAYER_INTERACTION;
    if (named(name, data)) return LAYER_DATA;
    if (named(name, motion)) return LAYER_MOTION;
    if (named(name, layout)) return LAYER_LAYOUT;
    if (named(name, style)) return LAYER_STYLE;
    const size_t n = strlen(name);
    if (n > 2 && !strcmp(name + n - 2, "Us")) return LAYER_MOTION;
    if (field->kind == FIELD_COLOR || field->kind == FIELD_GLYPH) return LAYER_STYLE;
    if (field->list) return LAYER_DATA;
    return LAYER_BASICS;
}

static void number_text(double value, char *out, size_t capacity) { sj_number_text(value, out, capacity); }

void field_describe(const Field *field, char *out, size_t capacity)
{
    char lo[32], hi[32];
    number_text(field->minimum, lo, sizeof lo);
    number_text(field->maximum, hi, sizeof hi);
    if (field->help[0]) snprintf(out, capacity, "%s", field->help);
    else if (field->list) snprintf(out, capacity, "A list of %s.", field->kind == FIELD_OBJECT ? "rows, each a group of options" :
                                                                  field->kind == FIELD_TUPLE ? "rows of numbers" :
                                                                  field->kind == FIELD_COLOR ? "colours" : field->kind == FIELD_GLYPH ? "glyphs" : "values");
    else switch (field->kind) {
    case FIELD_NUMBER:
        if (field->bounded) snprintf(out, capacity, "A number from %s to %s.", lo, hi);
        else snprintf(out, capacity, "A number.");
        break;
    case FIELD_INTEGER: {
        const size_t n = strlen(field->name);
        if (n > 2 && !strcmp(field->name + n - 2, "Us")) snprintf(out, capacity, "Microseconds (1000000 is a second).");
        else if (field->bounded && field->maximum < 1e9) snprintf(out, capacity, "A whole number from %s to %s.", lo, hi);
        else snprintf(out, capacity, "A whole number.");
        break;
    }
    case FIELD_BOOLEAN: snprintf(out, capacity, "On or off."); break;
    case FIELD_STRING: snprintf(out, capacity, "Text."); break;
    case FIELD_CHOICE: {
        size_t used = (size_t)snprintf(out, capacity, "One of ");
        for (int i = 0; i < field->choice_count && used + 2 < capacity; ++i)
            used += (size_t)snprintf(out + used, capacity - used, "%s%s", i ? ", " : "", field->choices[i]);
        if (used + 2 < capacity) snprintf(out + used, capacity - used, ".");
        break;
    }
    case FIELD_COLOR: snprintf(out, capacity, "A colour: a story swatch or an exact #rrggbb."); break;
    case FIELD_GLYPH: snprintf(out, capacity, "One character cell."); break;
    case FIELD_OBJECT: snprintf(out, capacity, "A group of %d options.", field->field_count); break;
    case FIELD_TUPLE: {
        size_t used = (size_t)snprintf(out, capacity, "%d values: ", field->field_count);
        for (int i = 0; i < field->field_count && used + 2 < capacity; ++i)
            used += (size_t)snprintf(out + used, capacity - used, "%s%s", i ? ", " : "", field->fields[i].name);
        break;
    }
    case FIELD_RESOURCE: snprintf(out, capacity, "A %s this piece uses.", field->choice_count ? field->choices[0] : "resource"); break;
    case FIELD_CALLBACK: snprintf(out, capacity, "A named formula of kind %s, registered by the program.", field->choice_count ? field->choices[0] : "any"); break;
    case FIELD_ELEMENT: snprintf(out, capacity, "Another piece on the screen."); break;
    case FIELD_PATH: snprintf(out, capacity, "A value path beginning with /."); break;
    default: snprintf(out, capacity, "A value."); break;
    }
    if (field->fallback[0] && strlen(out) + 16 < capacity) {
        char text[64];
        if (!sj_string(field->fallback, text, sizeof text)) snprintf(text, sizeof text, "%s", field->fallback);
        snprintf(out + strlen(out), capacity - strlen(out), " Default %s.", text);
    }
}

bool field_editable(const Field *field, char *why, size_t capacity)
{
    switch (field->kind) {
    case FIELD_NUMBER: case FIELD_INTEGER: case FIELD_BOOLEAN: case FIELD_STRING: case FIELD_COLOR: case FIELD_GLYPH:
    case FIELD_RESOURCE: case FIELD_CALLBACK: case FIELD_ELEMENT: case FIELD_PATH:
        return true;
    case FIELD_CHOICE:
        if (field->choice_count > 0) return true;
        snprintf(why, capacity, "%s: a choice with no names", field->name);
        return false;
    case FIELD_OBJECT: case FIELD_TUPLE:
        if (!field->field_count) { snprintf(why, capacity, "%s: a %s with no members", field->name, field->type); return false; }
        for (int i = 0; i < field->field_count; ++i)
            if (!field_editable(&field->fields[i], why, capacity)) {
                char inner[200];
                snprintf(inner, sizeof inner, "%s", why);
                snprintf(why, capacity, "%s.%s", field->name, inner);
                return false;
            }
        return true;
    default:
        snprintf(why, capacity, "%s: no editor for type %s", field->name, field->type);
        return false;
    }
}

/* ---- the target ------------------------------------------------------ */

char **desk_target(Studio *studio, const Op **op)
{
    Piece *piece = &studio->project.pieces[studio->selected];
    if (studio->part >= 0 && studio->part < piece->part_count) {
        char *name = sj_get(piece->parts[studio->part], "op"), text[32] = "";
        if (name) sj_string(name, text, sizeof text);
        free(name);
        if (op) *op = vocab_op(text);
        return &piece->parts[studio->part];
    }
    if (op) *op = vocab_op(piece->op);
    return &piece->fields;
}

static const char *target_text(const Studio *studio)
{
    if (studio->selected < 0 || studio->selected >= studio->project.count) return "{}";
    return *desk_target((Studio *)studio, NULL);
}

static bool is_track(const char *value)
{
    return value && strstr(value, "\"track\"") && strstr(value, "\"expression\"");
}

static bool is_expression(const char *value)
{
    return value && value[0] == '{' && strstr(value, "\"expression\"");
}

/* ---- building -------------------------------------------------------- */

static bool form_open(const Form *form, const char *path)
{
    bool listed = false;
    for (int i = 0; i < form->open_count && !listed; ++i) listed = !strcmp(form->open[i], path);
    return form->all ? !listed : listed;
}

static void toggle_open(Form *form, const char *path)
{
    for (int i = 0; i < form->open_count; ++i)
        if (!strcmp(form->open[i], path)) {
            memmove(&form->open[i], &form->open[i + 1], (size_t)(form->open_count - i - 1) * sizeof form->open[0]);
            --form->open_count;
            return;
        }
    if (form->open_count < FORM_OPEN) snprintf(form->open[form->open_count++], sizeof form->open[0], "%s", path);
}

static int page_of(const Form *form, const char *path)
{
    for (int i = 0; i < form->page_count; ++i)
        if (!strcmp(form->page_path[i], path)) return form->page_at[i];
    return 0;
}

static void set_page(Form *form, const char *path, int at)
{
    for (int i = 0; i < form->page_count; ++i)
        if (!strcmp(form->page_path[i], path)) { form->page_at[i] = at; return; }
    if (form->page_count == FORM_PAGES) form->page_count = 0;
    snprintf(form->page_path[form->page_count], sizeof form->page_path[0], "%s", path);
    form->page_at[form->page_count++] = at;
}

static Row *add_row(Form *form, RowKind kind, const char *path, const char *label, int depth)
{
    if (form->count >= ROWS_MAX) return NULL;
    Row *row = &form->rows[form->count++];
    memset(row, 0, sizeof *row);
    row->data = building_data;
    row->kind = kind;
    row->depth = depth;
    row->item = -1;
    /* The path may be one this form already holds, so it is moved, not printed. */
    size_t path_length = strlen(path);
    if (path_length >= sizeof row->path) path_length = sizeof row->path - 1;
    memmove(row->path, path, path_length);
    row->path[path_length] = 0;
    snprintf(row->label, sizeof row->label, "%s", label);
    return row;
}

static int array_length(const char *json)
{
    if (!json || json[0] != '[') return 0;
    int n = 0;
    for (;; ++n) {
        char path[16];
        snprintf(path, sizeof path, "%d", n);
        char *item = sj_get(json, path);
        if (!item) return n;
        free(item);
    }
}

static void add_field(Studio *studio, Form *form, const char *target, const Field *field, const char *path, const char *label, int depth,
                      const Field *tuple, const char *tuple_path);

/* The members of an object or the positions of a tuple, under path. */
static void add_members(Studio *studio, Form *form, const char *target, const Field *field, const char *path, int depth)
{
    for (int i = 0; i < field->field_count; ++i) {
        char member[112];
        if (field->kind == FIELD_TUPLE) snprintf(member, sizeof member, "%s.%d", path, i);
        else snprintf(member, sizeof member, "%s.%s", path, field->fields[i].name);
        add_field(studio, form, target, &field->fields[i], member, field->fields[i].name, depth,
                  field->kind == FIELD_TUPLE ? field : NULL, field->kind == FIELD_TUPLE ? path : NULL);
    }
}

/* A field as rows: a value, a folding group, or a list of rows. */
static void add_field(Studio *studio, Form *form, const char *target, const Field *field, const char *path, const char *label, int depth,
                      const Field *tuple, const char *tuple_path)
{
    char *value = sj_get(target, path);
    const bool moving = is_expression(value);
    if (field->list) {
        const int n = value && value[0] == '[' ? array_length(value) : 0;
        Row *row = add_row(form, ROW_LIST, path, label, depth);
        if (!row) { free(value); return; }
        row->field = field;
        row->set = value != NULL;
        row->items = n;
        row->open = form_open(form, path);
        if (row->open && depth < 6) {
            const int first = page_of(form, path);
            for (int k = first; k < n && k < first + LIST_PAGE; ++k) {
                char item[112], name[16];
                snprintf(item, sizeof item, "%s.%d", path, k);
                snprintf(name, sizeof name, "%d", k + 1);
                const bool scalar = field->kind != FIELD_OBJECT && field->kind != FIELD_TUPLE;
                Row *entry = add_row(form, ROW_ITEM, item, name, depth + 1);
                if (!entry) break;
                entry->field = field;
                entry->item = k;
                entry->items = n;
                entry->set = true;
                entry->value_kind = field->kind;
                entry->open = scalar || form_open(form, item);
                if (scalar) continue;
                if (entry->open) add_members(studio, form, target, field, item, depth + 2);
            }
            if (n > LIST_PAGE) {
                char note[44];
                snprintf(note, sizeof note, "%d\xe2\x80\x93%d of %d", first + 1, first + LIST_PAGE < n ? first + LIST_PAGE : n, n);
                Row *more = add_row(form, ROW_NOTE, path, note, depth + 1);
                if (more) { more->field = field; more->items = n; more->item = first; }
            }
        }
        free(value);
        return;
    }
    /* A number that is a wave: its own small group. */
    if ((field->kind == FIELD_NUMBER || field->kind == FIELD_INTEGER) && moving && strstr(value, "\"wave\"")) {
        char wave_path[112];
        snprintf(wave_path, sizeof wave_path, "%s.expression.%swave", path, strstr(value, "\"round\"") ? "round." : "");
        char *wave = sj_get(target, wave_path);
        Row *row = add_row(form, ROW_GROUP, path, label, depth);
        if (!row) { free(value); free(wave); return; }
        row->field = field;
        row->set = true;
        row->moving = true;
        row->value_kind = field->kind;
        row->open = form_open(form, path);
        if (row->open && wave) add_members(studio, form, target, &wave_field, wave_path, depth + 1);
        free(wave);
        free(value);
        return;
    }
    const bool group = (field->kind == FIELD_OBJECT || field->kind == FIELD_TUPLE) && field->field_count > 0 && !moving;
    Row *row = add_row(form, group ? ROW_GROUP : ROW_VALUE, path, label, depth);
    if (!row) { free(value); return; }
    row->field = field;
    row->set = value != NULL;
    row->keyed = is_track(value);
    row->moving = moving && !row->keyed;
    row->value_kind = field->kind;
    if (tuple) {
        row->tuple = tuple;
        snprintf(row->tuple_path, sizeof row->tuple_path, "%s", tuple_path);
    }
    if (group) {
        row->open = form_open(form, path);
        if (row->open && depth < 6) add_members(studio, form, target, field, path, depth + 1);
    } else if (row->value_kind == FIELD_COLOR && form->focus == form->count - 1)
        add_row(form, ROW_SWATCHES, path, "", depth);
    free(value);
}

/* The screen itself, shown when no piece is selected. A screen may be any
 * size up to 65535 cells a side: the scene places a piece with a box's
 * padding, and that is the padding's range. */
enum { SCREEN_LIMIT = 65535 };
static Field screen_fields[] = {
    {.name = "name", .help = "What the screen is called: the title of the exported program.", .kind = FIELD_STRING},
    {.name = "columns", .help = "Width of the screen in cells, 4 to 65535, whatever the window.", .kind = FIELD_INTEGER, .bounded = true, .minimum = 4, .maximum = SCREEN_LIMIT},
    {.name = "rows", .help = "Height of the screen in cells, 2 to 65535.", .kind = FIELD_INTEGER, .bounded = true, .minimum = 2, .maximum = SCREEN_LIMIT},
    {.name = "background", .help = "The colour behind every piece.", .kind = FIELD_COLOR},
    {.name = "note", .help = "What the screen is for and what to look at; shown here when nothing is selected.", .kind = FIELD_STRING},
};

/* The note, as lines of the desk. */
static void note_rows(Studio *studio, Form *form)
{
    const char *note = studio->project.note;
    if (!note || !note[0]) return;
    const int width = studio->desk_w > 12 ? studio->desk_w - 5 : 20;
    add_row(form, ROW_SECTION, "", "ABOUT", 0);
    const char *p = note;
    while (*p && form->count < ROWS_MAX - 8) {
        /* Break at a space within the width (counted in bytes, close enough for a note). */
        int n = 0, last = -1;
        while (p[n] && n < width) { if (p[n] == ' ') last = n; ++n; }
        if (p[n] && last > 0) n = last;
        char line[44];
        const int take = n < (int)sizeof line - 1 ? n : (int)sizeof line - 1;
        memcpy(line, p, (size_t)take);
        line[take] = 0;
        Row *row = add_row(form, ROW_NOTE, "", line, 0);
        if (row) row->items = -1;
        p += n;
        while (*p == ' ') ++p;
    }
}

static void screen_rows(Form *form)
{
    add_row(form, ROW_SECTION, "", "SCREEN", 0);

    for (size_t i = 0; i < sizeof screen_fields / sizeof screen_fields[0]; ++i) {
        Row *row = add_row(form, ROW_VALUE, screen_fields[i].name, screen_fields[i].name, 0);
        if (!row) return;
        row->screen = true;
        row->set = true;
        row->field = &screen_fields[i];
        row->value_kind = screen_fields[i].kind;
        if (row->value_kind == FIELD_COLOR && form->focus == form->count - 1) add_row(form, ROW_SWATCHES, row->path, "", 0);
    }
}

void form_build(Studio *studio, Form *form)
{
    form->count = 0;
    if (studio->selected < 0 || studio->selected >= studio->project.count) {
        if (!form->all) { note_rows(studio, form); screen_rows(form); }
        return;
    }
    const Piece *piece = &studio->project.pieces[studio->selected];
    if (studio->part >= piece->part_count) studio->part = -1;
    if (!form->all && piece->part_count) {
        /* The piece and what it brings, each edited on its own. */
        add_row(form, ROW_SECTION, "", "PARTS", 0);
        for (int k = -1; k < piece->part_count; ++k) {
            char id[48] = "", op[32] = "";
            if (k < 0) { snprintf(id, sizeof id, "%s", piece->id); snprintf(op, sizeof op, "%s", piece->op); }
            else {
                char *text = sj_get(piece->parts[k], "id");
                if (text) sj_string(text, id, sizeof id);
                free(text);
                text = sj_get(piece->parts[k], "op");
                if (text) sj_string(text, op, sizeof op);
                free(text);
            }
            Row *row = add_row(form, ROW_PART, op, id, k < 0 ? 0 : 1);
            if (!row) return;
            row->part = k;
            row->set = k == studio->part;
        }
    }
    if (!form->all && studio->part < 0) {
        add_row(form, ROW_SECTION, "", "PLACE", 0);
        for (int i = 0; i < 4; ++i) {
            Row *row = add_row(form, ROW_VALUE, geometry_names[i], geometry_names[i], 0);
            if (!row) return;
            row->geometry = true;
            row->set = true;
            row->value_kind = FIELD_INTEGER;
            char *track = piece->motion ? sj_get(piece->motion, geometry_names[i]) : NULL;
            row->keyed = track != NULL;
            free(track);
        }
    }
    const Op *op;
    char **target = desk_target(studio, &op);
    if (!op) return;
    int common_count = 0;
    const Field *common = op->element ? vocab_common(&common_count) : NULL;
    if (form->all) {
        /* Every option of one layer, the common element ones included. */
        for (int pass = 0; pass < 2; ++pass) {
            const Field *fields = pass ? common : op->fields;
            const int count = pass ? common_count : op->field_count;
            for (int i = 0; i < count; ++i)
                if (field_layer(&fields[i]) == form->layer) add_field(studio, form, *target, &fields[i], fields[i].name, fields[i].name, 0, NULL, NULL);
        }
        if (!form->count) add_row(form, ROW_NOTE, "", "Nothing of this kind.", 0);
        return;
    }
    /* The desk: what is set, and the basics and data; everything else in All options. */
    add_row(form, ROW_SECTION, "", studio->part >= 0 ? "PART" : "MATERIAL", 0);
    int hidden = 0;
    for (int pass = 0; pass < 2; ++pass) {
        const Field *fields = pass ? common : op->fields;
        const int count = pass ? common_count : op->field_count;
        for (int i = 0; i < count; ++i) {
            char *value = sj_get(*target, fields[i].name);
            const int layer = field_layer(&fields[i]);
            const bool shown = value || (!pass && (layer == LAYER_BASICS || layer == LAYER_DATA));
            free(value);
            if (shown) add_field(studio, form, *target, &fields[i], fields[i].name, fields[i].name, 0, NULL, NULL);
            else ++hidden;
        }
    }
    Row *all = add_row(form, ROW_ACTION, "", "", 0);
    if (all) { snprintf(all->label, sizeof all->label, "All options (%d more)", hidden); all->items = hidden; }
    if (studio->part >= 0) return;
    /* What the piece does when the screen runs. */
    building_data = true;
    const char *data = piece->data ? piece->data : "{}";
    add_row(form, ROW_SECTION, "", "LIVE DATA", 0);
    add_field(studio, form, data, &data_fields[0], "feeds", "feeds", 0, NULL, NULL);
    add_row(form, ROW_SECTION, "", "WHEN USED", 0);
    add_field(studio, form, data, &data_fields[1], "rules", "rules", 0, NULL, NULL);
    add_field(studio, form, data, &data_fields[2], "hidden", "starts hidden", 0, NULL, NULL);
    building_data = false;
}

/* ---- values ---------------------------------------------------------- */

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

char *form_value(const Studio *studio, const Row *row)
{
    char text[64];
    if (row->screen) {
        const Project *project = &studio->project;
        if (!strcmp(row->path, "name")) return sj_quote(project->name);
        if (!strcmp(row->path, "background")) return sj_quote(project->background);
        if (!strcmp(row->path, "note")) return project->note ? sj_quote(project->note) : NULL;
        snprintf(text, sizeof text, "%d", !strcmp(row->path, "columns") ? project->columns : project->rows);
        return sj_dup(text);
    }
    if (studio->selected < 0 || studio->selected >= studio->project.count) return NULL;
    const Piece *piece = &studio->project.pieces[studio->selected];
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
    const Piece *owner = &studio->project.pieces[studio->selected];
    char *value = sj_get(row->data ? (owner->data ? owner->data : "{}") : target_text(studio), row->path);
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

/* A value for a field nobody has set yet: its default, or the zero of its type. */
static char *zero_of(const Field *field)
{
    if (field->list) return sj_dup("[]");
    if (field->fallback[0]) return sj_dup(field->fallback);
    char text[64];
    switch (field->kind) {
    case FIELD_NUMBER: case FIELD_INTEGER:
        sj_number_text(field->bounded && field->minimum > 0 ? field->minimum : 0.0, text, sizeof text);
        return sj_dup(text);
    case FIELD_BOOLEAN: return sj_dup("false");
    case FIELD_CHOICE: return sj_quote(field->choice_count ? field->choices[0] : "");
    case FIELD_COLOR: return sj_dup("\"#ffffff\"");
    case FIELD_GLYPH: return sj_dup("\" \"");
    case FIELD_TUPLE: {
        SjBuffer out = {0};
        sj_puts(&out, "[");
        for (int i = 0; i < field->field_count; ++i) {
            char *item = zero_of(&field->fields[i]);
            sj_printf(&out, "%s%s", i ? "," : "", item ? item : "0");
            free(item);
        }
        sj_puts(&out, "]");
        return sj_take(&out);
    }
    case FIELD_OBJECT: {
        /* Required members only. */
        SjBuffer out = {0};
        sj_puts(&out, "{");
        bool first = true;
        for (int i = 0; i < field->field_count; ++i) {
            if (!field->fields[i].required) continue;
            char *member = zero_of(&field->fields[i]);
            sj_printf(&out, "%s\"%s\":%s", first ? "" : ",", field->fields[i].name, member ? member : "0");
            first = false;
            free(member);
        }
        sj_puts(&out, "}");
        return sj_take(&out);
    }
    default: return sj_dup("\"\"");
    }
}

typedef struct Change { const Row *row; const char *value; } Change;

static void apply_change(Studio *studio, void *context)
{
    const Change *change = context;
    if (change->row->screen) {
        Project *project = &studio->project;
        double number;
        char text[64];
        if (!strcmp(change->row->path, "name") && change->value && sj_string(change->value, text, sizeof text) && text[0])
            snprintf(project->name, sizeof project->name, "%s", text);
        else if (!strcmp(change->row->path, "background") && change->value && sj_string(change->value, text, sizeof text) && text[0] == '#')
            snprintf(project->background, sizeof project->background, "%.7s", text);
        else if (!strcmp(change->row->path, "note")) {
            char note[2048] = "";
            if (change->value) sj_string(change->value, note, sizeof note);
            free(project->note);
            project->note = note[0] ? sj_dup(note) : NULL;
        }
        else if (change->value && sj_number(change->value, &number)) {
            const Field *field = change->row->field;
            const int cells = (int)nk_clamp(floor(number + 0.5), field->minimum, field->maximum);
            if (!strcmp(change->row->path, "columns")) project->columns = cells;
            else project->rows = cells;
        }
        return;
    }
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
    if (change->row->data && !piece->data) piece->data = sj_dup("{}");
    char **target = change->row->data ? &piece->data : desk_target(studio, NULL);
    /* A position of an absent tuple: the whole tuple first. */
    if (change->row->tuple && change->value) {
        char *whole = sj_get(*target, change->row->tuple_path);
        if (!whole || whole[0] != '[') {
            char *zero = zero_of(change->row->tuple);
            char *filled = zero ? sj_set(*target, change->row->tuple_path, zero) : NULL;
            if (filled) { free(*target); *target = filled; }
            free(zero);
        }
        free(whole);
    }
    char *fields = sj_set(*target, change->row->path, change->value);
    if (fields) { free(*target); *target = fields; }
}

void form_set(Studio *studio, const Row *row, const char *value)
{
    if ((studio->selected < 0 || studio->selected >= studio->project.count) && !row->screen) return;
    if (row->keyed && value) {
        double number;
        if (sj_number(value, &number)) { key_set(studio, row, number); return; }
    }
    Change change = {row, value};
    char what[160];
    snprintf(what, sizeof what, "%s", row->label);
    stage_try(studio, apply_change, &change, what);
}

/* ---- list rows ------------------------------------------------------- */

typedef struct ListChange { const Row *row; int op, item; } ListChange;

/* The items of the list at path, rebuilt: with one added, moved or removed. */
static void apply_list(Studio *studio, void *context)
{
    const ListChange *change = context;
    Piece *owner = &studio->project.pieces[studio->selected];
    if (change->row->data && !owner->data) owner->data = sj_dup("{}");
    char **target = change->row->data ? &owner->data : desk_target(studio, NULL);
    const char *path = change->row->path;
    char list_path[112];
    snprintf(list_path, sizeof list_path, "%s", path);
    if (change->row->kind == ROW_ITEM) {
        char *dot = strrchr(list_path, '.');
        if (dot) *dot = 0;
    }
    char *list = sj_get(*target, list_path);
    const int n = array_length(list);
    char **items = calloc((size_t)n + 1, sizeof *items);
    if (!items) { free(list); return; }
    for (int k = 0; k < n; ++k) {
        char at[16];
        snprintf(at, sizeof at, "%d", k);
        items[k] = sj_get(list, at);
    }
    int count = n;
    if (change->op == SUB_ADD) {
        /* A new row copies the last one, with a fresh "id" when the rows are numbered. */
        char *row = n ? sj_dup(items[n - 1]) : zero_of(&(Field){.kind = change->row->field->kind, .fields = change->row->field->fields,
                                                                 .field_count = change->row->field->field_count,
                                                                 .choices = change->row->field->choices,
                                                                 .choice_count = change->row->field->choice_count});
        char *id = row && row[0] == '{' ? sj_get(row, "id") : NULL;
        double number;
        if (id && sj_number(id, &number)) {
            double top = number;
            for (int k = 0; k < n; ++k) {
                char *other = sj_get(items[k], "id");
                double v;
                if (other && sj_number(other, &v) && v > top) top = v;
                free(other);
            }
            char text[32];
            sj_number_text(top + 1, text, sizeof text);
            char *renumbered = sj_set(row, "id", text);
            if (renumbered) { free(row); row = renumbered; }
        }
        free(id);
        items[count++] = row;
    } else if (change->op == SUB_REMOVE && change->item >= 0 && change->item < n) {
        free(items[change->item]);
        memmove(&items[change->item], &items[change->item + 1], (size_t)(n - change->item - 1) * sizeof *items);
        --count;
    } else if ((change->op == SUB_UP || change->op == SUB_DOWN) && change->item >= 0 && change->item < n) {
        const int other = change->item + (change->op == SUB_UP ? -1 : 1);
        if (other >= 0 && other < n) { char *swap = items[other]; items[other] = items[change->item]; items[change->item] = swap; }
    }
    SjBuffer out = {0};
    sj_puts(&out, "[");
    for (int k = 0; k < count; ++k) {
        if (k) sj_puts(&out, ",");
        sj_puts(&out, items[k] ? items[k] : "null");
        free(items[k]);
    }
    sj_puts(&out, "]");
    free(items);
    free(list);
    char *array = sj_take(&out);
    char *fields = array ? sj_set(*target, list_path, array) : NULL;
    if (fields) { free(*target); *target = fields; }
    free(array);
}

static void list_change(Studio *studio, Form *form, const Row *row, int op)
{
    const int n = row->items;
    if (op == SUB_ADD && n >= row->field->max_items) { studio_status(studio, true, "%s holds at most %d rows.", row->label, row->field->max_items); return; }
    if (op == SUB_REMOVE && n <= row->field->min_items) { studio_status(studio, true, "%s needs at least %d rows.", row->field->name, row->field->min_items); return; }
    ListChange change = {row, op, row->item};
    const Row copy = *row;
    if (stage_try(studio, apply_list, &change, copy.field->name)) {
        if (op == SUB_ADD && copy.kind == ROW_LIST && !form_open(form, copy.path)) toggle_open(form, copy.path);
        if (op == SUB_ADD && n + 1 > LIST_PAGE) set_page(form, copy.path, (n / LIST_PAGE) * LIST_PAGE);
    }
}

/* A line saying what a list item holds. */
static void item_summary(const Studio *studio, const Row *row, char *out, size_t capacity)
{
    out[0] = 0;
    const Piece *owner = &studio->project.pieces[studio->selected];
    char *item = sj_get(row->data ? (owner->data ? owner->data : "{}") : target_text(studio), row->path);
    if (!item) return;
    static const char *const names[] = {"label", "text", "title", "name", "id", "action", "kind", "node", "source", NULL};
    if (item[0] == '{') {
        for (const char *const *name = names; *name && !out[0]; ++name) {
            char *v = sj_get(item, *name);
            if (v && !sj_string(v, out, capacity)) snprintf(out, capacity, "%s %s", *name, v);
            free(v);
        }
        if (!out[0]) {
            /* The first value in it. */
            for (int i = 0; i < row->field->field_count && !out[0]; ++i) {
                char *v = sj_get(item, row->field->fields[i].name);
                if (v && v[0] != '{' && v[0] != '[') {
                    char text[80];
                    if (!sj_string(v, text, sizeof text)) snprintf(text, sizeof text, "%s", v);
                    snprintf(out, capacity, "%s %s", row->field->fields[i].name, text);
                }
                free(v);
            }
        }
    } else if (item[0] == '[') {
        size_t used = 0;
        for (int k = 0; k < 4 && used + 8 < capacity; ++k) {
            char at[8], text[48];
            snprintf(at, sizeof at, "%d", k);
            char *v = sj_get(item, at);
            if (!v) break;
            if (!sj_string(v, text, sizeof text)) snprintf(text, sizeof text, "%s", v[0] == '{' ? "\xe2\x88\xbf" : v);
            used += (size_t)snprintf(out + used, capacity - used, "%s%s", k ? ", " : "", text);
            free(v);
        }
    } else if (!sj_string(item, out, capacity)) snprintf(out, capacity, "%s", item);
    free(item);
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

static int swatches(const NkStory *s, NtRgba out[16])
{
    const NtRgba all[16] = {s->ink, s->deep, s->raised, s->line, s->faint, s->dim, s->text, s->bright,
                            s->a, s->b, s->c, s->d, s->e, s->good, s->warn, s->bad};
    memcpy(out, all, sizeof all);
    return 16;
}

static bool picks(const Row *row)
{
    return row->value_kind == FIELD_CHOICE || row->value_kind == FIELD_RESOURCE || row->value_kind == FIELD_CALLBACK ||
           row->value_kind == FIELD_ELEMENT || row->value_kind == FIELD_PATH;
}

static int hit_data(const Form *form, int row, int sub) { return form->index << 24 | row << 8 | sub; }

static void value_paint(Studio *studio, const Form *form, const Row *row, int index, const NkInk *ink, int vx, int ry, int room)
{
    const NkStory *s = nk_now();
    const NtRgba none = {0, 0, 0, 0};
    const bool focus = index == form->focus;
    if (focus && studio->editing && studio->edit_form == form) {
        nk_fill(ink, vx - 1, ry, room + 2, 1, s->ink);
        const NkType edit = {.fg = s->bright, .max = room};
        const int n = nk_type(ink, vx, ry, studio->edit, &edit);
        if (((int)(ink->t * 2.0)) % 2 == 0) nk_glyph(ink, vx + (n < room ? n : room), ry, "\xe2\x96\x8f", s->c, none);
        return;
    }
    char *value = form_value(studio, row);
    if (row->moving) {
        const NkType moving = {.fg = s->d, .max = room};
        nk_type(ink, vx, ry, "\xe2\x88\xbf moves with time", &moving);
    } else if (!value) {
        /* Absent: the default the SDK applies, quietly. */
        char text[64] = "";
        if (row->field && row->field->fallback[0] && !sj_string(row->field->fallback, text, sizeof text))
            snprintf(text, sizeof text, "%s", row->field->fallback);
        if (text[0]) {
            const NkType quiet = {.fg = s->faint, .max = room};
            nk_type(ink, vx, ry, text, &quiet);
        } else nk_glyph(ink, vx, ry, "\xe2\x80\x94", s->faint, none);
        if (picks(row)) nk_glyph(ink, vx + room, ry, "\xe2\x96\xbe", s->faint, none);
    } else if (row->value_kind == FIELD_BOOLEAN) {
        const bool on = !strcmp(value, "true");
        nk_glyph(ink, vx, ry, on ? "\xe2\x97\x8f" : "\xe2\x97\x8b", on ? s->c : s->dim, none);
        nk_text(ink, vx + 2, ry, on ? "on" : "off", on ? s->text : s->dim);
    } else if (row->value_kind == FIELD_COLOR) {
        NtRgba color;
        char text[32] = "";
        if (parse_hex(value, &color)) {
            nk_fill(ink, vx, ry, 2, 1, color);
            sj_string(value, text, sizeof text);
            nk_text(ink, vx + 3, ry, text, s->text);
        } else {
            const NkType quiet = {.fg = s->dim, .max = room};
            nk_type(ink, vx, ry, "a colour in another space", &quiet);
        }
    } else if (picks(row)) {
        char text[64] = "";
        if (!sj_string(value, text, sizeof text)) snprintf(text, sizeof text, "%s", value[0] == '{' ? "with parameters" : value);
        const NkType choice = {.fg = s->text, .max = room - 2};
        nk_type(ink, vx, ry, text, &choice);
        nk_glyph(ink, vx + room, ry, "\xe2\x96\xbe", s->dim, none);
    } else if (row->value_kind == FIELD_STRING || row->value_kind == FIELD_GLYPH) {
        char text[400] = "";
        const NkType string = {.fg = s->text, .max = room};
        if (sj_string(value, text, sizeof text)) {
            for (char *p = text; *p; ++p) if (*p == '\n') *p = ' ';
            nk_type(ink, vx, ry, text[0] ? text : "\xc2\xb7", &string);
        }
    } else if (row->value_kind == FIELD_NUMBER || row->value_kind == FIELD_INTEGER) {
        const NkType number = {.fg = row->keyed ? s->d : s->text, .max = room};
        nk_type(ink, vx, ry, value, &number);
    } else {
        const NkType quiet = {.fg = s->dim, .max = room};
        nk_type(ink, vx, ry, "set", &quiet);
    }
    free(value);
}

void form_paint(Studio *studio, Form *form, const NkInk *ink, int x, int y, int w, int h, NkHits *hits, bool describe)
{
    const NkStory *s = nk_now();
    const NtRgba none = {0, 0, 0, 0};
    form->visible = h;
    form->paint_x = x + ink->ox;
    form->paint_y = y + ink->oy;
    form->paint_w = w;
    if (form->focus >= 0 && form->focus < form->count) {
        if (form->focus < form->scroll) form->scroll = form->focus;
        if (form->focus >= form->scroll + h) form->scroll = form->focus - h + 1;
    }
    if (form->scroll > form->count - h) form->scroll = form->count - h;
    if (form->scroll < 0) form->scroll = 0;
    const int label_w = describe ? (w * 3 / 10 > 30 ? 30 : w * 3 / 10) : w * 9 / 20 - 2;
    const int value_x = x + 2 + label_w;
    const int value_w = describe ? (w * 3 / 10 > 34 ? 34 : w * 3 / 10) : x + w - 5 - value_x;
    const int help_x = value_x + value_w + 4;
    for (int i = form->scroll; i < form->count && i - form->scroll < h; ++i) {
        const Row *row = &form->rows[i];
        const int ry = y + i - form->scroll, lx = x + 2 + row->depth * 2;
        const bool focus = i == form->focus;
        switch (row->kind) {
        case ROW_SECTION: nk_spaced(ink, x + 2, ry, row->label, s->faint); continue;
        case ROW_NOTE: {
            const NkType quiet = {.fg = row->items < 0 ? s->text : s->faint, .max = w - (lx - x) - 2};
            if (row->items > LIST_PAGE) {
                nk_type(ink, lx, ry, row->label, &quiet);
                nk_text(ink, x + w - 12, ry, "\xe2\x80\xb9 prev", s->dim);
                nk_text(ink, x + w - 6, ry, "next \xe2\x80\xba", s->dim);
                nk_hits_add(hits, ink, x + w - 12, ry, 6, 1, HIT_FORM, hit_data(form, i, SUB_UP));
                nk_hits_add(hits, ink, x + w - 6, ry, 6, 1, HIT_FORM, hit_data(form, i, SUB_DOWN));
            } else nk_type(ink, lx, ry, row->label, &quiet);
            continue;
        }
        case ROW_SWATCHES: {
            NtRgba colors[16];
            const int count = swatches(s, colors);
            for (int k = 0; k < count && lx + 1 + k * 2 + 1 < x + w - 1; ++k) {
                nk_fill(ink, lx + 1 + k * 2, ry, 2, 1, colors[k]);
                nk_hits_add(hits, ink, lx + 1 + k * 2, ry, 2, 1, HIT_FORM, hit_data(form, i, SUB_SWATCH + k));
            }
            continue;
        }
        default: break;
        }
        if (focus) nk_fill(ink, x + 1, ry, w - 2, 1, nk_alpha(s->raised, 0.9));
        nk_hits_add(hits, ink, x + 1, ry, w - 2, 1, HIT_FORM, hit_data(form, i, SUB_BODY));
        if (row->kind == ROW_ACTION) {
            nk_fill(ink, lx, ry, nk_measure(row->label, 0) + 4, 1, nk_alpha(s->raised, 0.95));
            nk_textf(ink, lx + 1, ry, s->c, "%s \xe2\x80\xba", row->label);
            nk_hits_add(hits, ink, lx, ry, nk_measure(row->label, 0) + 4, 1, HIT_FORM, hit_data(form, i, SUB_ALL));
            continue;
        }
        if (row->kind == ROW_PART) {
            if (row->set) nk_fill(ink, x + 1, ry, w - 2, 1, nk_alpha(s->raised, 0.95));
            nk_glyph(ink, lx, ry, row->set ? "\xe2\x96\xb8" : " ", s->c, none);
            const NkType label = {.fg = row->set ? s->bright : s->text, .max = value_x - lx - 3};
            nk_type(ink, lx + 2, ry, row->label, &label);
            const NkType op = {.fg = s->c, .max = x + w - 2 - value_x};
            nk_type(ink, value_x, ry, row->path, &op);
            continue;
        }
        if (row->kind == ROW_GROUP || row->kind == ROW_LIST || (row->kind == ROW_ITEM && !(row->value_kind != FIELD_OBJECT && row->value_kind != FIELD_TUPLE))) {
            nk_glyph(ink, lx, ry, row->open ? "\xe2\x96\xbe" : "\xe2\x96\xb8", s->dim, none);
            const NkType label = {.fg = row->set ? s->text : s->dim, .max = value_x - lx - 3};
            nk_type(ink, lx + 2, ry, row->label, &label);
            if (row->kind == ROW_LIST) {
                char count[32];
                snprintf(count, sizeof count, row->items == 1 ? "1 row" : "%d rows", row->items);
                nk_text(ink, value_x, ry, count, row->items ? s->text : s->faint);
                nk_fill(ink, value_x + nk_measure(count, 0) + 2, ry, 7, 1, nk_alpha(s->raised, 0.95));
                nk_text(ink, value_x + nk_measure(count, 0) + 3, ry, "+ add", s->c);
                nk_hits_add(hits, ink, value_x + nk_measure(count, 0) + 2, ry, 7, 1, HIT_FORM, hit_data(form, i, SUB_ADD));
            } else if (row->kind == ROW_ITEM) {
                char summary[80];
                item_summary(studio, row, summary, sizeof summary);
                const NkType quiet = {.fg = s->dim, .max = x + w - 11 - value_x};
                nk_type(ink, value_x, ry, summary, &quiet);
            } else if (row->moving) {
                const NkType wave = {.fg = s->d, .max = value_w};
                nk_type(ink, value_x, ry, "\xe2\x88\xbf wave", &wave);
                if (!describe) {
                    nk_glyph(ink, x + w - 5, ry, "\xe2\x88\xbf", s->d, none);
                    nk_hits_add(hits, ink, x + w - 6, ry, 2, 1, HIT_FORM, hit_data(form, i, SUB_WAVE));
                }
            } else if (row->set && !row->open) {
                if (row->value_kind == FIELD_TUPLE) {
                    char summary[80];
                    Row as_item = *row;
                    item_summary(studio, &as_item, summary, sizeof summary);
                    const NkType quiet = {.fg = s->dim, .max = x + w - 5 - value_x};
                    nk_type(ink, value_x, ry, summary, &quiet);
                } else nk_glyph(ink, x + w - 3, ry, "\xc2\xb7", s->c, none);
            }
        } else if (row->kind == ROW_ITEM) {
            /* A list of plain values: the value on its own row. */
            const NkType label = {.fg = s->dim, .max = value_x - lx - 1};
            nk_type(ink, lx, ry, row->label, &label);
            value_paint(studio, form, row, i, ink, value_x, ry, x + w - 11 - value_x);
        } else {
            const NkType label = {.fg = row->set ? s->text : s->dim, .max = value_x - lx - 1};
            nk_type(ink, lx, ry, row->label, &label);
            value_paint(studio, form, row, i, ink, value_x, ry, value_w);
            /* Key and wave act on a value; inside a wave they would nest one motion in another. */
            if ((row->value_kind == FIELD_NUMBER || row->value_kind == FIELD_INTEGER) && !row->screen && !describe && !strstr(row->path, ".expression.")) {
                nk_glyph(ink, x + w - 3, ry, row->keyed ? "\xe2\x97\x86" : "\xe2\x97\x87", row->keyed ? s->d : s->faint, none);
                nk_hits_add(hits, ink, x + w - 4, ry, 2, 1, HIT_FORM, hit_data(form, i, SUB_KEY));
                if (!row->geometry && !row->keyed) {
                    nk_glyph(ink, x + w - 5, ry, "\xe2\x88\xbf", s->faint, none);
                    nk_hits_add(hits, ink, x + w - 6, ry, 2, 1, HIT_FORM, hit_data(form, i, SUB_WAVE));
                }
            }
        }
        if (row->kind == ROW_ITEM) {
            /* Move up, move down, remove. */
            const int ax = x + w - 9;
            nk_glyph(ink, ax, ry, "\xe2\x86\x91", row->item > 0 ? s->dim : s->line, none);
            nk_glyph(ink, ax + 2, ry, "\xe2\x86\x93", row->item + 1 < row->items ? s->dim : s->line, none);
            nk_glyph(ink, ax + 5, ry, "\xc3\x97", s->bad, none);
            nk_hits_add(hits, ink, ax, ry, 2, 1, HIT_FORM, hit_data(form, i, SUB_UP));
            nk_hits_add(hits, ink, ax + 2, ry, 2, 1, HIT_FORM, hit_data(form, i, SUB_DOWN));
            nk_hits_add(hits, ink, ax + 4, ry, 3, 1, HIT_FORM, hit_data(form, i, SUB_REMOVE));
        }
        if (describe && row->field && help_x + 12 < x + w && row->kind != ROW_ITEM) {
            char line[240];
            field_describe(row->field, line, sizeof line);
            const NkType quiet = {.fg = s->faint, .max = x + w - 2 - help_x};
            nk_type(ink, help_x, ry, line, &quiet);
        }
    }
    if (form->count > h) {
        /* Where the visible rows sit in the whole. */
        const int len = h * h / form->count > 1 ? h * h / form->count : 1;
        const int at = (int)((double)form->scroll / (double)(form->count - h) * (h - len) + 0.5);
        for (int j = 0; j < h; ++j) nk_glyph(ink, x + w - 1, y + j, j >= at && j < at + len ? "\xe2\x94\x83" : "\xe2\x94\x82", j >= at && j < at + len ? s->dim : s->line, none);
    }
}

void desk_paint(Studio *studio, const NkInk *ink, int x, int y, int w, int h)
{
    const NkStory *s = nk_now();
    nk_glass(ink, x, y, w, h, s->deep, 0.80);
    nk_spaced(ink, x + 2, y + 1, w >= 30 ? "MATERIAL DESK" : "DESK", s->dim);
    const NkType name = {.fg = s->bright, .max = w - 4};
    const NkType help = {.fg = s->dim, .max = w - 4};
    if (studio->selected < 0 || studio->selected >= studio->project.count) {
        nk_type(ink, x + 2, y + 3, "The screen", &name);
        nk_type(ink, x + 2, y + 4, "Click a material on the shelf to place it.", &help);
    } else {
        const Piece *piece = &studio->project.pieces[studio->selected];
        const Op *op;
        desk_target(studio, &op);
        nk_type(ink, x + 2, y + 3, piece->id, &name);
        nk_text(ink, x + 2 + nk_measure(piece->id, 0) + 2, y + 3, op ? op->name : piece->op, s->c);
        if (op) nk_type(ink, x + 2, y + 4, op->help, &help);
    }
    Form *form = &studio->desk;
    form_paint(studio, form, ink, x, y + 6, w, h - 8, &studio->hits, false);
    /* What the focused option is, under the rows. */
    if (form->focus >= 0 && form->focus < form->count && form->rows[form->focus].field) {
        char line[240];
        field_describe(form->rows[form->focus].field, line, sizeof line);
        nk_type(ink, x + 2, y + h - 1, line, &help);
    }
}

/* ---- input ----------------------------------------------------------- */

static void begin_edit(Studio *studio, Form *form, const Row *row)
{
    char *value = form_value(studio, row);
    studio->edit[0] = 0;
    if (value && !row->moving) {
        if (value[0] == '"') { if (!sj_string(value, studio->edit, sizeof studio->edit)) studio->edit[0] = 0; }
        else if (value[0] != '{' && value[0] != '[') snprintf(studio->edit, sizeof studio->edit, "%s", value);
    }
    free(value);
    studio->editing = true;
    studio->edit_form = form;
}

/* What was typed, as the value of the row's type; never JSON. */
static void commit_edit(Studio *studio)
{
    Form *form = studio->edit_form ? studio->edit_form : &studio->desk;
    studio->editing = false;
    if (form->focus < 0 || form->focus >= form->count) return;
    const Row row = form->rows[form->focus];
    const char *typed = studio->edit;
    if (!typed[0] && row.value_kind != FIELD_STRING) { form_set(studio, &row, NULL); return; }
    char *value = NULL;
    switch (row.value_kind) {
    case FIELD_NUMBER: case FIELD_INTEGER: {
        double number;
        if (!sj_number(typed, &number)) { studio_status(studio, true, "%s takes a number.", row.label); return; }
        if (row.field && row.field->bounded) number = nk_clamp(number, row.field->minimum, row.field->maximum);
        if (row.value_kind == FIELD_INTEGER) number = floor(number + 0.5);
        char text[64];
        sj_number_text(number, text, sizeof text);
        value = sj_dup(text);
        break;
    }
    case FIELD_COLOR: {
        char hex[16];
        snprintf(hex, sizeof hex, "%s%s", typed[0] == '#' ? "" : "#", typed);
        bool ok = strlen(hex) == 7 || strlen(hex) == 9;
        for (const char *p = hex + 1; *p && ok; ++p) ok = (*p >= '0' && *p <= '9') || ((*p | 0x20) >= 'a' && (*p | 0x20) <= 'f');
        if (!ok) { studio_status(studio, true, "%s takes a colour as #rrggbb or #rrggbbaa.", row.label); return; }
        value = sj_quote(hex);
        break;
    }
    default: value = sj_quote(typed); break;
    }
    if (value) form_set(studio, &row, value);
    free(value);
}

static double step_of(const Row *row)
{
    if (row->value_kind == FIELD_INTEGER) return 1.0;
    if (row->field && row->field->bounded && row->field->maximum > row->field->minimum &&
        row->field->maximum - row->field->minimum <= 1000.0)
        return (row->field->maximum - row->field->minimum) / 50.0;
    return 0.1;
}

static void step(Studio *studio, const Row *row, double delta)
{
    char *value = form_value(studio, row);
    double number = 0.0;
    if (value) sj_number(value, &number);
    else if (row->field && row->field->fallback[0]) sj_number(row->field->fallback, &number);
    free(value);
    number += delta;
    if (row->field && row->field->bounded) number = nk_clamp(number, row->field->minimum, row->field->maximum);
    char text[64];
    sj_number_text(number, text, sizeof text);
    form_set(studio, row, text);
}

static void toggle(Studio *studio, const Row *row)
{
    char *value = form_value(studio, row);
    bool on = value && !strcmp(value, "true");
    if (!value && row->field && !strcmp(row->field->fallback, "true")) on = true;
    form_set(studio, row, on ? "false" : "true");
    free(value);
}

void form_press(Studio *studio, Form *form, int data, int x, bool secondary)
{
    const int index = (data >> 8) & 0xffff, sub = data & 0xff;
    if (index < 0 || index >= form->count) return;
    if (studio->editing && (index != form->focus || studio->edit_form != form)) commit_edit(studio);
    const Row row = form->rows[index];
    if (sub >= SUB_SWATCH) {
        NtRgba colors[16];
        swatches(nk_now(), colors);
        const int which = sub - SUB_SWATCH;
        if (index < 1 || which >= 16 || form->rows[index - 1].kind != ROW_VALUE) return;
        char value[16];
        snprintf(value, sizeof value, "\"#%02x%02x%02x\"", colors[which].red, colors[which].green, colors[which].blue);
        const Row target = form->rows[index - 1];
        form_set(studio, &target, value);
        return;
    }
    form->focus = index;
    switch (sub) {
    case SUB_KEY: key_toggle(studio, &row); return;
    case SUB_WAVE: form_wave(studio, form); return;
    case SUB_ALL: options_open(studio); return;
    case SUB_ADD: list_change(studio, form, &row, SUB_ADD); return;
    case SUB_UP: case SUB_DOWN:
        if (row.kind == ROW_NOTE) {
            const int at = row.item + (sub == SUB_UP ? -LIST_PAGE : LIST_PAGE);
            if (at >= 0 && at < row.items) set_page(form, row.path, at);
        } else list_change(studio, form, &row, sub);
        return;
    case SUB_REMOVE: list_change(studio, form, &row, SUB_REMOVE); return;
    default: break;
    }
    switch (row.kind) {
    case ROW_PART:
        studio->part = row.part;
        form->focus = -1;
        studio->key_lane = studio->key_index = -1;
        return;
    case ROW_ACTION: options_open(studio); return;
    case ROW_GROUP: case ROW_LIST: toggle_open(form, row.path); return;
    case ROW_ITEM:
        if (row.value_kind == FIELD_OBJECT || row.value_kind == FIELD_TUPLE) { toggle_open(form, row.path); return; }
        break;
    case ROW_VALUE: break;
    default: return;
    }
    if (row.moving) { studio_status(studio, false, "%s moves with time; type a number to hold it still.", row.label); begin_edit(studio, form, &row); return; }
    switch (row.value_kind) {
    case FIELD_BOOLEAN: toggle(studio, &row); break;
    case FIELD_CHOICE: case FIELD_RESOURCE: case FIELD_CALLBACK: case FIELD_ELEMENT: case FIELD_PATH:
        if (secondary && row.value_kind == FIELD_CHOICE) {
            /* The previous choice, without the list. */
            char *value = form_value(studio, &row), current[64] = "";
            if (value) sj_string(value, current, sizeof current);
            free(value);
            int at = 0;
            for (int i = 0; i < row.field->choice_count; ++i) if (!strcmp(row.field->choices[i], current)) at = i;
            char *quoted = sj_quote(row.field->choices[(at + row.field->choice_count - 1) % row.field->choice_count]);
            if (quoted) form_set(studio, &row, quoted);
            free(quoted);
        } else picker_open(studio, form, &form->rows[index], x, 0);
        break;
    case FIELD_NUMBER: case FIELD_INTEGER: {
        char *value = form_value(studio, &row);
        studio->scrub_from = 0.0;
        if (value) sj_number(value, &studio->scrub_from);
        else if (row.field && row.field->fallback[0]) sj_number(row.field->fallback, &studio->scrub_from);
        free(value);
        studio->scrub_x = x;
        studio->scrub_form = form;
        studio->drag = DRAG_SCRUB;
        break;
    }
    case FIELD_COLOR: break;      /* the swatches open under it; Enter takes an exact colour */
    default: begin_edit(studio, form, &row); break;
    }
}

void form_scrub(Studio *studio, int x)
{
    Form *form = studio->scrub_form ? studio->scrub_form : &studio->desk;
    if (form->focus < 0 || form->focus >= form->count) return;
    const Row row = form->rows[form->focus];
    double number = studio->scrub_from + (double)(x - studio->scrub_x) * step_of(&row);
    if (row.field && row.field->bounded) number = nk_clamp(number, row.field->minimum, row.field->maximum);
    if (row.value_kind == FIELD_INTEGER) number = floor(number + 0.5);
    char text[64];
    sj_number_text(number, text, sizeof text);
    char *current = form_value(studio, &row);
    if (!current || strcmp(current, text)) form_set(studio, &row, text);
    free(current);
}

void form_release(Studio *studio, int x)
{
    /* A second click on the same number edits it as text; the first only focuses it. */
    Form *form = studio->scrub_form ? studio->scrub_form : &studio->desk;
    static int last_row = -1;
    static Form *last_form;
    static NtTimeUs last_at;
    if (x != studio->scrub_x || form->focus < 0) return;
    if (last_row == form->focus && last_form == form && studio->now - last_at < 450000) {
        begin_edit(studio, form, &form->rows[form->focus]);
        last_row = -1;
    } else {
        last_row = form->focus;
        last_form = form;
        last_at = studio->now;
    }
}

void form_wheel(Studio *studio, Form *form, int index, int dy)
{
    if (index < 0 || index >= form->count) { form->scroll += dy * 2; return; }
    const Row row = form->rows[index];
    if (index == form->focus && row.kind == ROW_VALUE && !row.moving &&
        (row.value_kind == FIELD_NUMBER || row.value_kind == FIELD_INTEGER))
        step(studio, &row, -dy * step_of(&row));
    else form->scroll += dy * 2;
}

void form_text(Studio *studio, const char *text)
{
    if (!studio->editing) return;
    const size_t n = strlen(studio->edit), add = strlen(text);
    if (n + add + 1 < sizeof studio->edit) memcpy(studio->edit + n, text, add + 1);
}

/* Keys a form takes. True when it used the key. */
bool form_key(Studio *studio, Form *form, const NtEvent *event)
{
    const uint32_t code = event->data.key.key;
    if (studio->editing && studio->edit_form == form) {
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
    if (code == NT_KEY_UP || code == NT_KEY_DOWN) {
        int next = form->focus;
        do next += code == NT_KEY_UP ? -1 : 1;
        while (next >= 0 && next < form->count &&
               (form->rows[next].kind == ROW_SECTION || form->rows[next].kind == ROW_SWATCHES || form->rows[next].kind == ROW_NOTE));
        if (next >= 0 && next < form->count) form->focus = next;
        return true;
    }
    if (form->focus < 0 || form->focus >= form->count) return false;
    const Row row = form->rows[form->focus];
    const bool numeric = (row.value_kind == FIELD_NUMBER || row.value_kind == FIELD_INTEGER) && row.kind == ROW_VALUE;
    if ((code == NT_KEY_LEFT || code == NT_KEY_RIGHT) && numeric && !row.moving) { step(studio, &row, code == NT_KEY_LEFT ? -step_of(&row) : step_of(&row)); return true; }
    if ((code == NT_KEY_LEFT || code == NT_KEY_RIGHT) && row.kind == ROW_VALUE && row.value_kind == FIELD_CHOICE) {
        char *value = form_value(studio, &row), current[64] = "";
        if (value) sj_string(value, current, sizeof current);
        free(value);
        int at = -1;
        for (int i = 0; i < row.field->choice_count; ++i) if (!strcmp(row.field->choices[i], current)) at = i;
        const int n = row.field->choice_count;
        at = ((at < 0 ? 0 : at) + (code == NT_KEY_LEFT ? n - 1 : 1)) % n;
        char *quoted = sj_quote(row.field->choices[at]);
        if (quoted) form_set(studio, &row, quoted);
        free(quoted);
        return true;
    }
    if (code == NT_KEY_ENTER || code == ' ') {
        if (row.kind == ROW_VALUE && row.value_kind == FIELD_BOOLEAN) { toggle(studio, &row); return true; }
        if (code == ' ') return false;
        if (row.kind == ROW_VALUE && picks(&row)) { picker_open(studio, form, &form->rows[form->focus], -1, -1); return true; }
        if (row.kind == ROW_VALUE || (row.kind == ROW_ITEM && row.value_kind != FIELD_OBJECT && row.value_kind != FIELD_TUPLE)) {
            begin_edit(studio, form, &row);
            return true;
        }
        if (row.kind == ROW_GROUP || row.kind == ROW_LIST || row.kind == ROW_ITEM) { toggle_open(form, row.path); return true; }
        if (row.kind == ROW_ACTION) { options_open(studio); return true; }
        if (row.kind == ROW_PART) { studio->part = row.part; form->focus = -1; return true; }
        return false;
    }
    if (code == '+' && (row.kind == ROW_LIST || row.kind == ROW_ITEM)) {
        Row list = row;
        if (row.kind == ROW_ITEM) { char *dot = strrchr(list.path, '.'); if (dot) *dot = 0; list.kind = ROW_LIST; }
        list_change(studio, form, &list, SUB_ADD);
        return true;
    }
    if (code == NT_KEY_BACKSPACE || code == NT_KEY_DELETE) {
        if (row.kind == ROW_ITEM) { list_change(studio, form, &row, SUB_REMOVE); return true; }
        if ((row.kind == ROW_VALUE || row.kind == ROW_GROUP || row.kind == ROW_LIST) && !row.geometry && !row.screen) {
            form_set(studio, &row, NULL);
            studio_status(studio, false, "%s is back to its default.", row.label);
            return true;
        }
    }
    /* Typing over a focused value replaces it: digits for a number, anything for text or a colour. */
    if (nk_key_types(event) && (row.kind == ROW_VALUE || row.kind == ROW_ITEM) && code != ' ') {
        const bool digit = (code >= '0' && code <= '9') || code == '-';
        const FieldKind kind = row.value_kind;
        if ((numeric && digit) || kind == FIELD_STRING || kind == FIELD_GLYPH || kind == FIELD_COLOR) {
            studio->editing = true;
            studio->edit_form = form;
            studio->edit[0] = 0;
            return true;
        }
    }
    return false;
}

void form_wave(Studio *studio, Form *form)
{
    if (form->focus < 0 || form->focus >= form->count) return;
    const Row row = form->rows[form->focus];
    if (!row.field || (row.value_kind != FIELD_NUMBER && row.value_kind != FIELD_INTEGER) || row.geometry || row.screen) {
        studio_status(studio, false, "Focus a number of the piece first; W makes it a wave.");
        return;
    }
    if (row.keyed) { studio_status(studio, true, "%s is keyed; remove its keys before making it a wave.", row.label); return; }
    if (row.moving) {
        form_set(studio, &row, NULL);
        studio_status(studio, false, "%s holds still again.", row.label);
        return;
    }
    /* From the value it has, swinging to half of it, every 4 seconds. */
    char *value = form_value(studio, &row);
    double v = 1.0;
    if (!value || !sj_number(value, &v)) { if (row.field->fallback[0]) sj_number(row.field->fallback, &v); }
    free(value);
    double low = v * 0.5, high = v;
    if (row.field->bounded) { low = nk_clamp(low, row.field->minimum, row.field->maximum); high = nk_clamp(high, row.field->minimum, row.field->maximum); }
    if (low == high) high = low + 1.0;
    char a[32], b[32], wave[200];
    sj_number_text(low, a, sizeof a);
    sj_number_text(high, b, sizeof b);
    snprintf(wave, sizeof wave, row.value_kind == FIELD_INTEGER ? "{\"expression\":{\"round\":{\"wave\":{\"shape\":\"sine\",\"periodUs\":4000000,\"min\":%s,\"max\":%s}}}}"
                                                                 : "{\"expression\":{\"wave\":{\"shape\":\"sine\",\"periodUs\":4000000,\"min\":%s,\"max\":%s}}}", a, b);
    Row plain = row;
    plain.keyed = false;
    form_set(studio, &plain, wave);
    if (!form_open(form, row.path)) toggle_open(form, row.path);
    studio_status(studio, false, "%s is a wave between %s and %s every 4 s. Its period, shape and range are under it.", row.label, a, b);
}

/* ---- pickers --------------------------------------------------------- */

/* The resources of the project an op may name: parts of every piece, and the project's own commands. */
static int resource_ids(const Studio *studio, const Field *field, char ids[][48], int capacity)
{
    int n = 0;
    for (int i = 0; i < studio->project.count && n < capacity; ++i) {
        const Piece *piece = &studio->project.pieces[i];
        for (int k = 0; k < piece->part_count && n < capacity; ++k) {
            char *op = sj_get(piece->parts[k], "op"), *id = sj_get(piece->parts[k], "id"), name[32] = "";
            if (op) sj_string(op, name, sizeof name);
            bool wanted = false;
            for (int c = 0; c < field->choice_count; ++c) wanted = wanted || !strcmp(field->choices[c], name);
            if (wanted && id && sj_string(id, ids[n], 48)) ++n;
            free(op);
            free(id);
        }
    }
    for (int k = 0; k < 512 && n < capacity && studio->project.commands; ++k) {
        char at[16];
        snprintf(at, sizeof at, "%d", k);
        char *command = sj_get(studio->project.commands, at);
        if (!command) break;
        char *op = sj_get(command, "op"), *id = sj_get(command, "id"), name[32] = "";
        if (op) sj_string(op, name, sizeof name);
        bool wanted = false;
        for (int c = 0; c < field->choice_count; ++c) wanted = wanted || !strcmp(field->choices[c], name);
        if (wanted && id && sj_string(id, ids[n], 48)) ++n;
        free(op); free(id); free(command);
    }
    return n;
}

static bool callback_fits(const Field *field, const Callback *callback)
{
    if (!field->choice_count) return true;
    return !strcmp(field->choices[0], callback->kind) || !strcmp(field->choices[0], callback->signature);
}

int picker_count(Studio *studio, const Row *row)
{
    const Field *field = row->field;
    if (!field) return 0;
    switch (row->value_kind) {
    case FIELD_CHOICE: return field->choice_count;
    case FIELD_RESOURCE: { static char ids[64][48]; return resource_ids(studio, field, ids, 64); }
    case FIELD_CALLBACK: {
        int n = 0;
        for (int i = 0; i < vocab_callback_count(); ++i) n += callback_fits(field, vocab_callback_at(i));
        return n + 1;             /* and "none" */
    }
    case FIELD_PATH: return studio->project.count;
    case FIELD_ELEMENT: {
        int n = studio->project.count;
        for (int i = 0; i < studio->project.count; ++i)
            for (int k = 0; k < studio->project.pieces[i].part_count; ++k) {
                char *parent = sj_get(studio->project.pieces[i].parts[k], "parent");
                n += parent != NULL;
                free(parent);
            }
        return n;
    }
    default: return 0;
    }
}

bool picker_option(Studio *studio, const Row *row, int index, char *label, size_t label_size, char *json, size_t json_size)
{
    const Field *field = row->field;
    char text[64] = "";
    switch (row->value_kind) {
    case FIELD_CHOICE:
        if (index < 0 || index >= field->choice_count) return false;
        snprintf(text, sizeof text, "%s", field->choices[index]);
        break;
    case FIELD_RESOURCE: {
        static char ids[64][48];
        const int n = resource_ids(studio, field, ids, 64);
        if (index < 0 || index >= n) return false;
        snprintf(text, sizeof text, "%s", ids[index]);
        break;
    }
    case FIELD_CALLBACK: {
        if (index == 0) { snprintf(label, label_size, "none"); snprintf(json, json_size, "null"); return true; }
        int n = 0;
        for (int i = 0; i < vocab_callback_count(); ++i) {
            const Callback *callback = vocab_callback_at(i);
            if (!callback_fits(field, callback)) continue;
            if (++n == index) { snprintf(text, sizeof text, "%s", callback->name); break; }
        }
        if (!text[0]) return false;
        break;
    }
    case FIELD_PATH:
        if (index < 0 || index >= studio->project.count) return false;
        snprintf(text, sizeof text, "/%s", studio->project.pieces[index].id);
        break;
    case FIELD_ELEMENT: {
        /* The pieces, each followed by its element parts. */
        int n = 0;
        for (int i = 0; i < studio->project.count && !text[0]; ++i) {
            const Piece *piece = &studio->project.pieces[i];
            if (n++ == index) { snprintf(text, sizeof text, "%s", piece->id); break; }
            for (int k = 0; k < piece->part_count && !text[0]; ++k) {
                char *parent = sj_get(piece->parts[k], "parent"), *id = sj_get(piece->parts[k], "id");
                if (parent && n++ == index && id) sj_string(id, text, sizeof text);
                free(parent);
                free(id);
            }
        }
        if (!text[0]) return false;
        break;
    }
    default: return false;
    }
    snprintf(label, label_size, "%s", text);
    char *quoted = sj_quote(text);
    snprintf(json, json_size, "%s", quoted ? quoted : "\"\"");
    free(quoted);
    return true;
}
