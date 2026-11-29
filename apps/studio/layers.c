/* What opens over the Studio: the All options sheet and the pickers.
 *
 * Both are layers pushed on the SDK's modal stack (nt_modal_push), with a
 * component of the Studio's own drawing as their content. The stack makes
 * each one a focus scope and gives the input to the top layer; a picker
 * opened from the sheet goes on top of it. Layers are pushed and removed
 * between frames, because the tree is busy while it delivers input. */
#include "studio.h"

#include <nocturne/modal.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HIT_TAB = 300, HIT_OPTION, HIT_CLOSE, HIT_INSIDE };

/* ---- measure and layout shared by both layers ------------------------ */

static NtResult fill_measure(const void *state, NtMeasureContext *context, NtConstraints constraints, NtCellSize *preferred)
{
    (void)state; (void)context;
    *preferred = (NtCellSize){constraints.columns.bounded ? constraints.columns.max : 120, constraints.rows.bounded ? constraints.rows.max : 40};
    return NT_RESULT_OK;
}

static NtResult no_layout(const void *state, NtLayoutContext *context, NtCellSize assigned)
{
    (void)state; (void)context; (void)assigned;
    return NT_RESULT_OK;
}

/* ---- the All options sheet ------------------------------------------- */

static int layer_counts(Studio *studio, int counts[LAYER_COUNT])
{
    memset(counts, 0, sizeof(int) * LAYER_COUNT);
    if (studio->selected < 0 || studio->selected >= studio->project.count) return 0;
    const Op *op;
    desk_target(studio, &op);
    if (!op) return 0;
    int common_count = 0, total = 0;
    const Field *common = op->element ? vocab_common(&common_count) : NULL;
    for (int i = 0; i < op->field_count; ++i) ++counts[field_layer(&op->fields[i])], ++total;
    for (int i = 0; i < common_count; ++i) ++counts[field_layer(&common[i])], ++total;
    return total;
}

static void sheet_rect(int w, int h, int *sx, int *sy, int *sw, int *sh)
{
    *sw = w - 6 < 150 ? w - 6 : 150;
    *sh = h - 4;
    *sx = (w - *sw) / 2;
    *sy = 2;
}

static NtResult options_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    Studio *studio = (Studio *)state;
    const NkStory *s = nk_now();
    NkInk ink = nk_ink(paint, assigned);
    const int w = nk_w(&ink), h = nk_h(&ink);
    nk_hits_clear(&studio->options_hits);
    /* What is beneath stays in view, quietly. */
    nk_glass(&ink, 0, 0, w, h, s->ink, 0.55);
    if (studio->selected < 0 || studio->selected >= studio->project.count) return NT_RESULT_OK;
    int sx, sy, sw, sh;
    sheet_rect(w, h, &sx, &sy, &sw, &sh);
    nk_clear(&ink, sx, sy, sw, sh, s->deep);
    nk_hits_add(&studio->options_hits, &ink, sx, sy, sw, sh, HIT_INSIDE, 0);
    const NkFrame frame = {.line = s->line, .line_to = nk_mix(s->line, s->c, 0.5), .sheen = nk_alpha(s->bright, 0.7), .sheen_at = ink.t * 0.05};
    nk_frame(&ink, sx, sy, sw, sh, &frame);
    const Piece *piece = &studio->project.pieces[studio->selected];
    const Op *op;
    char **target = desk_target(studio, &op);
    char id[48] = "";
    char *text = sj_get(*target, "id");
    if (!text || !sj_string(text, id, sizeof id)) snprintf(id, sizeof id, "%s", piece->id);
    free(text);
    int x = sx + 3;
    x += nk_spaced(&ink, x, sy + 1, "ALL OPTIONS", s->dim) + 3;
    x += nk_text(&ink, x, sy + 1, id, s->bright) + 2;
    if (op) {
        x += nk_text(&ink, x, sy + 1, op->name, s->c) + 2;
        const NkType help = {.fg = s->dim, .max = sx + sw - 12 - x};
        nk_type(&ink, x, sy + 1, op->help, &help);
    }
    nk_text(&ink, sx + sw - 8, sy + 1, "esc \xc3\x97", s->dim);
    nk_hits_add(&studio->options_hits, &ink, sx + sw - 8, sy + 1, 5, 1, HIT_CLOSE, 0);
    /* The layers, as tabs. */
    int counts[LAYER_COUNT];
    layer_counts(studio, counts);
    x = sx + 3;
    for (int i = 0; i < LAYER_COUNT; ++i) {
        char tab[32];
        snprintf(tab, sizeof tab, " %s %d ", layer_names[i], counts[i]);
        const bool on = studio->options.layer == i;
        const int n = nk_measure(tab, 0);
        nk_fill(&ink, x, sy + 3, n, 1, on ? nk_alpha(s->c, 0.92) : nk_alpha(s->raised, counts[i] ? 0.9 : 0.4));
        nk_text(&ink, x, sy + 3, tab, on ? s->ink : counts[i] ? s->text : s->faint);
        nk_hits_add(&studio->options_hits, &ink, x, sy + 3, n, 1, HIT_TAB, i);
        x += n + 1;
    }
    Form *form = &studio->options;
    form_build(studio, form);
    form_paint(studio, form, &ink, sx + 1, sy + 5, sw - 2, sh - 8, &studio->options_hits, sw >= 100);
    const NkType hint = {.fg = s->faint, .max = sw - 6};
    nk_type(&ink, sx + 3, sy + sh - 2,
            sw >= 100 ? "tab: next layer \xc2\xb7 enter: edit or open \xc2\xb7 drag or arrows: change a number \xc2\xb7 + adds a row \xc2\xb7 delete: back to default \xc2\xb7 esc: close"
                      : "tab: next layer \xc2\xb7 enter: edit \xc2\xb7 delete: default \xc2\xb7 esc: close", &hint);
    if (sw < 100 && form->focus >= 0 && form->focus < form->count && form->rows[form->focus].field) {
        char line[240];
        field_describe(form->rows[form->focus].field, line, sizeof line);
        const NkType help = {.fg = s->dim, .max = sw - 6};
        nk_type(&ink, sx + 3, sy + sh - 3, line, &help);
    }
    return NT_RESULT_OK;
}

static void next_layer(Studio *studio, int direction)
{
    int counts[LAYER_COUNT];
    layer_counts(studio, counts);
    for (int k = 1; k <= LAYER_COUNT; ++k) {
        const int layer = (studio->options.layer + direction * k + LAYER_COUNT * 2) % LAYER_COUNT;
        if (counts[layer]) { studio->options.layer = layer; break; }
    }
    studio->options.focus = -1;
    studio->options.scroll = 0;
}

static NtResult options_event(void *state, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    Studio *studio = state;
    if (nt_event_phase(context) != NT_EVENT_TARGET) return NT_RESULT_OK;
    reply->invalidate = NT_INVALIDATE_PAINT;
    reply->consume = true;
    NtCellPoint at = {0, 0};
    const bool positioned = nt_event_local_position(context, &at);
    Form *form = &studio->options;
    switch (event->kind) {
    case NT_EVENT_KEY: {
        if (event->data.key.state == NT_KEY_RELEASE) break;
        const uint32_t code = event->data.key.key;
        const bool editing = studio->editing && studio->edit_form == form;
        if ((event->data.key.modifiers & NT_MOD_CONTROL) && (code == 'q' || code == 'c')) { nk_app_quit(); break; }
        if ((event->data.key.modifiers & NT_MOD_CONTROL) && code == 's') { studio_save(studio); break; }
        if (code == NT_KEY_ESCAPE && !editing) { studio->close_options = true; break; }
        if (code == NT_KEY_TAB && !editing) { next_layer(studio, (event->data.key.modifiers & NT_MOD_SHIFT) ? -1 : 1); break; }
        form_key(studio, form, event);
        /* While editing, and for the key that starts an edit, the character comes as text. */
        if ((editing || (studio->editing && studio->edit_form == form)) && nk_key_types(event)) reply->consume = false;
        break;
    }
    case NT_EVENT_TEXT:
        if (studio->editing && studio->edit_form == form) {
            char text[64];
            const size_t n = event->data.text.count < sizeof text - 1 ? event->data.text.count : sizeof text - 1;
            memcpy(text, event->data.text.data, n);
            text[n] = 0;
            form_text(studio, text);
        }
        break;
    case NT_EVENT_POINTER_DOWN: {
        if (!positioned) break;
        reply->capture = NT_CAPTURE_TAKE;
        const NkHit *hit = nk_hits_at(&studio->options_hits, at.x, at.y);
        if (studio->editing && studio->edit_form == form && (!hit || hit->id != form_hit())) studio->editing = false;
        if (!hit || hit->id == HIT_CLOSE) { studio->close_options = true; break; }
        if (hit->id == HIT_TAB) { form->layer = hit->data; form->focus = -1; form->scroll = 0; }
        else if (hit->id == form_hit()) form_press(studio, form, hit->data, at.x, (event->data.pointer.button & NT_BUTTON_SECONDARY) != 0);
        break;
    }
    case NT_EVENT_POINTER_MOVE:
        if (studio->drag == DRAG_SCRUB && studio->scrub_form == form && positioned) form_scrub(studio, at.x);
        break;
    case NT_EVENT_POINTER_UP:
        reply->capture = NT_CAPTURE_RELEASE;
        if (studio->drag == DRAG_SCRUB && studio->scrub_form == form) { studio->drag = DRAG_NONE; form_release(studio, at.x); }
        break;
    case NT_EVENT_WHEEL: {
        if (!positioned) break;
        const NkHit *hit = nk_hits_at(&studio->options_hits, at.x, at.y);
        form_wheel(studio, form, hit && hit->id == form_hit() ? (hit->data >> 8) & 0xffff : -1, event->data.wheel.dy);
        break;
    }
    default: break;
    }
    return NT_RESULT_OK;
}

static const NtComponentOps options_ops = {.measure = fill_measure, .layout = no_layout, .paint = options_paint, .event = options_event};

/* ---- the picker ------------------------------------------------------ */

static int picker_matches(Studio *studio, int *indexes, int capacity)
{
    const int n = picker_count(studio, &studio->picker_row);
    int count = 0;
    for (int i = 0; i < n && count < capacity; ++i) {
        char label[64], json[128];
        if (!picker_option(studio, &studio->picker_row, i, label, sizeof label, json, sizeof json)) continue;
        bool match = true;
        if (studio->picker_filter[0]) {
            match = false;
            for (const char *p = label; *p && !match; ++p) {
                size_t k = 0;
                while (studio->picker_filter[k] && p[k] && (p[k] | 0x20) == (studio->picker_filter[k] | 0x20)) ++k;
                match = !studio->picker_filter[k];
            }
        }
        if (match) indexes[count++] = i;
    }
    return count;
}

static NtResult picker_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    Studio *studio = (Studio *)state;
    const NkStory *s = nk_now();
    const NtRgba none = {0, 0, 0, 0};
    NkInk ink = nk_ink(paint, assigned);
    const int w = nk_w(&ink), h = nk_h(&ink);
    nk_hits_clear(&studio->picker_hits);
    static int indexes[256];
    const int n = picker_matches(studio, indexes, 256);
    int bw = 22;
    for (int k = 0; k < n; ++k) {
        char label[64], json[128];
        picker_option(studio, &studio->picker_row, indexes[k], label, sizeof label, json, sizeof json);
        if (nk_measure(label, 0) + 6 > bw) bw = nk_measure(label, 0) + 6;
    }
    if (bw > w - 4) bw = w - 4;
    const int rows = n < 1 ? 1 : n, list_h = rows + 1 < h - 6 ? rows : h - 7;
    const int bh = list_h + 4;
    int bx = studio->picker_x, by = studio->picker_y + 1;
    if (bx + bw > w - 1) bx = w - 1 - bw;
    if (by + bh > h - 1) by = studio->picker_y - bh;
    if (by < 1) by = 1;
    if (bx < 1) bx = 1;
    nk_clear(&ink, bx, by, bw, bh, s->raised);
    nk_hits_add(&studio->picker_hits, &ink, bx, by, bw, bh, HIT_INSIDE, 0);
    const NkFrame frame = {.line = s->c, .line_to = s->b};
    nk_frame(&ink, bx, by, bw, bh, &frame);
    /* The filter. */
    nk_glyph(&ink, bx + 2, by + 1, "/", s->faint, none);
    const NkType typed = {.fg = studio->picker_filter[0] ? s->bright : s->faint, .max = bw - 6};
    nk_type(&ink, bx + 4, by + 1, studio->picker_filter[0] ? studio->picker_filter : studio->picker_row.label, &typed);
    if (studio->picker_focus >= n) studio->picker_focus = n - 1;
    if (studio->picker_focus < 0) studio->picker_focus = 0;
    if (studio->picker_focus < studio->picker_scroll) studio->picker_scroll = studio->picker_focus;
    if (studio->picker_focus >= studio->picker_scroll + list_h) studio->picker_scroll = studio->picker_focus - list_h + 1;
    char *current = form_value(studio, &studio->picker_row);
    for (int k = studio->picker_scroll; k < n && k - studio->picker_scroll < list_h; ++k) {
        char label[64], json[128];
        picker_option(studio, &studio->picker_row, indexes[k], label, sizeof label, json, sizeof json);
        const int ry = by + 3 + k - studio->picker_scroll;
        const bool focus = k == studio->picker_focus, chosen = current && !strcmp(current, json);
        if (focus) nk_fill(&ink, bx + 1, ry, bw - 2, 1, nk_alpha(s->c, 0.9));
        nk_glyph(&ink, bx + 2, ry, chosen ? "\xe2\x97\x8f" : " ", focus ? s->ink : s->c, none);
        const NkType label_type = {.fg = focus ? s->ink : s->text, .max = bw - 6};
        nk_type(&ink, bx + 4, ry, label, &label_type);
        nk_hits_add(&studio->picker_hits, &ink, bx + 1, ry, bw - 2, 1, HIT_OPTION, k);
    }
    if (!n) {
        const NkType quiet = {.fg = s->dim, .max = bw - 4};
        nk_type(&ink, bx + 2, by + 3, studio->picker_row.value_kind == FIELD_RESOURCE ? "No resource of that kind on this screen." : "Nothing to pick.", &quiet);
    }
    free(current);
    return NT_RESULT_OK;
}

static void pick(Studio *studio, int k)
{
    static int indexes[256];
    const int n = picker_matches(studio, indexes, 256);
    if (k < 0 || k >= n) return;
    char label[64], json[128];
    if (!picker_option(studio, &studio->picker_row, indexes[k], label, sizeof label, json, sizeof json)) return;
    const Row row = studio->picker_row;
    form_set(studio, &row, !strcmp(json, "null") ? NULL : json);
    studio->close_picker = true;
}

static NtResult picker_event(void *state, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    Studio *studio = state;
    if (nt_event_phase(context) != NT_EVENT_TARGET) return NT_RESULT_OK;
    reply->invalidate = NT_INVALIDATE_PAINT;
    reply->consume = true;
    NtCellPoint at = {0, 0};
    const bool positioned = nt_event_local_position(context, &at);
    switch (event->kind) {
    case NT_EVENT_KEY: {
        if (event->data.key.state == NT_KEY_RELEASE) break;
        const uint32_t code = event->data.key.key;
        if (code == NT_KEY_ESCAPE) studio->close_picker = true;
        else if (code == NT_KEY_UP) --studio->picker_focus;
        else if (code == NT_KEY_DOWN) ++studio->picker_focus;
        else if (code == NT_KEY_ENTER) pick(studio, studio->picker_focus);
        else if (code == NT_KEY_BACKSPACE) {
            size_t n = strlen(studio->picker_filter);
            if (n) studio->picker_filter[n - 1] = 0;
        } else if (nk_key_types(event)) reply->consume = false;   /* its text filters */
        break;
    }
    case NT_EVENT_TEXT: {
        const size_t n = strlen(studio->picker_filter), add = event->data.text.count;
        if (n + add + 1 < sizeof studio->picker_filter) {
            memcpy(studio->picker_filter + n, event->data.text.data, add);
            studio->picker_filter[n + add] = 0;
            studio->picker_focus = 0;
        }
        break;
    }
    case NT_EVENT_POINTER_DOWN: {
        if (!positioned) break;
        const NkHit *hit = nk_hits_at(&studio->picker_hits, at.x, at.y);
        if (!hit) studio->close_picker = true;
        else if (hit->id == HIT_OPTION) pick(studio, hit->data);
        break;
    }
    case NT_EVENT_POINTER_MOVE: {
        if (!positioned) break;
        const NkHit *hit = nk_hits_at(&studio->picker_hits, at.x, at.y);
        if (hit && hit->id == HIT_OPTION) studio->picker_focus = hit->data;
        break;
    }
    case NT_EVENT_WHEEL: studio->picker_focus += event->data.wheel.dy; break;
    default: break;
    }
    return NT_RESULT_OK;
}

static const NtComponentOps picker_ops = {.measure = fill_measure, .layout = no_layout, .paint = picker_paint, .event = picker_event};

/* ---- the samples ----------------------------------------------------- */

static NtResult samples_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    Studio *studio = (Studio *)state;
    const NkStory *s = nk_now();
    NkInk ink = nk_ink(paint, assigned);
    const int w = nk_w(&ink), h = nk_h(&ink);
    nk_hits_clear(&studio->picker_hits);
    nk_glass(&ink, 0, 0, w, h, s->ink, 0.6);
    const int n = sample_count();
    const int sw = w - 6 < 100 ? w - 6 : 100, sh = n * 2 + 8 < h - 2 ? n * 2 + 8 : h - 2, sx = (w - sw) / 2, sy = (h - sh) / 2;
    nk_clear(&ink, sx, sy, sw, sh, s->deep);
    nk_hits_add(&studio->picker_hits, &ink, sx, sy, sw, sh, HIT_INSIDE, 0);
    const NkFrame frame = {.line = s->line, .line_to = nk_mix(s->line, s->c, 0.5), .sheen = nk_alpha(s->bright, 0.7), .sheen_at = ink.t * 0.05};
    nk_frame(&ink, sx, sy, sw, sh, &frame);
    const int title = nk_spaced(&ink, sx + 3, sy + 1, "SAMPLES", s->dim);
    const NkType sub = {.fg = s->faint, .max = sw - title - 9};
    nk_type(&ink, sx + 6 + title, sy + 1, "complete screens, made only of what the Studio edits", &sub);
    if (studio->samples_focus < 0) studio->samples_focus = 0;
    if (studio->samples_focus >= n) studio->samples_focus = n - 1;
    const int list_w = 24;
    for (int i = 0; i < n; ++i) {
        char slug[48], name[64], note[1024];
        if (!sample_info(i, slug, sizeof slug, name, sizeof name, note, sizeof note)) continue;
        const int ry = sy + 3 + i * 2;
        if (ry >= sy + sh - 1) break;
        const bool focus = i == studio->samples_focus;
        if (focus) nk_fill(&ink, sx + 1, ry, list_w, 1, nk_alpha(s->c, 0.9));
        nk_text(&ink, sx + 3, ry, name, focus ? s->ink : s->text);
        nk_hits_add(&studio->picker_hits, &ink, sx + 1, ry, list_w, 1, HIT_OPTION, i);
        if (!focus) continue;
        /* The focused sample's note, wrapped beside the list. */
        const int nx = sx + list_w + 4, nw = sx + sw - 3 - nx;
        int line = 0;
        for (const char *p = note; *p && sy + 3 + line < sy + sh - 2 && nw > 10; ++line) {
            int k = 0, last = -1;
            while (p[k] && k < nw) { if (p[k] == ' ') last = k; ++k; }
            if (p[k] && last > 0) k = last;
            char text[160];
            snprintf(text, sizeof text, "%.*s", k < 159 ? k : 159, p);
            nk_text(&ink, nx, sy + 3 + line, text, s->text);
            p += k;
            while (*p == ' ') ++p;
        }
        nk_textf(&ink, nx, sy + sh - 2, s->dim, "enter opens it \xc2\xb7 --sample %s", slug);
    }
    return NT_RESULT_OK;
}

static NtResult samples_event(void *state, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    Studio *studio = state;
    if (nt_event_phase(context) != NT_EVENT_TARGET) return NT_RESULT_OK;
    reply->invalidate = NT_INVALIDATE_PAINT;
    reply->consume = true;
    NtCellPoint at = {0, 0};
    const bool positioned = nt_event_local_position(context, &at);
    if (event->kind == NT_EVENT_KEY && event->data.key.state != NT_KEY_RELEASE) {
        const uint32_t code = event->data.key.key;
        if (code == NT_KEY_ESCAPE) studio->close_samples = true;
        else if (code == NT_KEY_UP) --studio->samples_focus;
        else if (code == NT_KEY_DOWN) ++studio->samples_focus;
        else if (code == NT_KEY_ENTER) { studio_open_sample(studio, studio->samples_focus); studio->close_samples = true; }
    } else if (event->kind == NT_EVENT_POINTER_DOWN && positioned) {
        const NkHit *hit = nk_hits_at(&studio->picker_hits, at.x, at.y);
        if (!hit) studio->close_samples = true;
        else if (hit->id == HIT_OPTION) {
            if (studio->samples_focus == hit->data) { studio_open_sample(studio, hit->data); studio->close_samples = true; }
            else studio->samples_focus = hit->data;
        }
    }
    return NT_RESULT_OK;
}

static const NtComponentOps samples_ops = {.measure = fill_measure, .layout = no_layout, .paint = samples_paint, .event = samples_event};

void samples_open(Studio *studio) { studio->want_samples = true; }

/* ---- the library ----------------------------------------------------- */

static LibraryEntry entries[128];
static int entry_count;
static LibraryVersion versions[40];
static int version_count, versions_for = -1;

static void library_refresh(Studio *studio)
{
    entry_count = library_list(entries, 128);
    if (studio->library_focus >= entry_count) studio->library_focus = entry_count - 1;
    if (studio->library_focus < 0) studio->library_focus = 0;
    versions_for = -1;
}

static void library_versions(Studio *studio)
{
    if (versions_for == studio->library_focus) return;
    versions_for = studio->library_focus;
    version_count = studio->library_focus < entry_count ? library_history(entries[studio->library_focus].file, versions, 40) : 0;
    studio->library_version = 0;
}

static NtResult library_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    Studio *studio = (Studio *)state;
    const NkStory *s = nk_now();
    NkInk ink = nk_ink(paint, assigned);
    const int w = nk_w(&ink), h = nk_h(&ink);
    nk_hits_clear(&studio->picker_hits);
    nk_glass(&ink, 0, 0, w, h, s->ink, 0.6);
    const int sw = w - 6 < 120 ? w - 6 : 120, sh = h - 6, sx = (w - sw) / 2, sy = 3;
    nk_clear(&ink, sx, sy, sw, sh, s->deep);
    nk_hits_add(&studio->picker_hits, &ink, sx, sy, sw, sh, HIT_INSIDE, 0);
    const NkFrame frame = {.line = s->line, .line_to = nk_mix(s->line, s->c, 0.5), .sheen = nk_alpha(s->bright, 0.7), .sheen_at = ink.t * 0.05};
    nk_frame(&ink, sx, sy, sw, sh, &frame);
    const int title = nk_spaced(&ink, sx + 3, sy + 1, "LIBRARY", s->dim);
    const NkType where = {.fg = s->faint, .max = sw - title - 9};
    nk_type(&ink, sx + 6 + title, sy + 1, library_path(), &where);
    library_versions(studio);
    const int list_w = sw * 2 / 5, hx = sx + list_w + 3, hw = sx + sw - 2 - hx;
    nk_text(&ink, sx + 3, sy + 3, "SCREENS", !studio->library_in_history ? s->c : s->faint);
    nk_text(&ink, hx, sy + 3, "HISTORY", studio->library_in_history ? s->c : s->faint);
    if (!entry_count) {
        const NkType quiet = {.fg = s->dim, .max = list_w - 2};
        nk_type(&ink, sx + 3, sy + 5, "Nothing saved yet. Ctrl+S saves the screen here.", &quiet);
    }
    for (int i = 0; i < entry_count && sy + 5 + i * 2 < sy + sh - 3; ++i) {
        const int ry = sy + 5 + i * 2;
        const bool focus = i == studio->library_focus;
        if (focus) nk_fill(&ink, sx + 1, ry, list_w, 2, nk_alpha(!studio->library_in_history ? s->c : s->raised, 0.9));
        const NtRgba fg = focus && !studio->library_in_history ? s->ink : s->text;
        const NkType name = {.fg = fg, .max = list_w - 20};
        nk_type(&ink, sx + 3, ry, entries[i].name, &name);
        nk_text(&ink, sx + list_w - 17, ry, entries[i].saved, focus && !studio->library_in_history ? s->ink : s->dim);
        const NkType message = {.fg = focus && !studio->library_in_history ? s->ink : s->faint, .max = list_w - 4};
        nk_type(&ink, sx + 3, ry + 1, entries[i].message[0] ? entries[i].message : entries[i].file, &message);
        nk_hits_add(&studio->picker_hits, &ink, sx + 1, ry, list_w, 2, HIT_OPTION, i);
    }
    if (version_count < 0) {
        const NkType quiet = {.fg = s->dim, .max = hw};
        nk_type(&ink, hx, sy + 5, "Earlier versions need Git, which a page does not have.", &quiet);
    }
    for (int k = 0; k < version_count && sy + 5 + k < sy + sh - 3; ++k) {
        const int ry = sy + 5 + k;
        const bool focus = studio->library_in_history && k == studio->library_version;
        if (focus) nk_fill(&ink, hx - 1, ry, hw + 1, 1, nk_alpha(s->c, 0.9));
        const NkType line = {.fg = focus ? s->ink : s->text, .max = hw - 28};
        nk_text(&ink, hx, ry, versions[k].hash, focus ? s->ink : s->c);
        nk_text(&ink, hx + 9, ry, versions[k].date, focus ? s->ink : s->dim);
        nk_type(&ink, hx + 27, ry, versions[k].message, &line);
        nk_hits_add(&studio->picker_hits, &ink, hx - 1, ry, hw + 1, 1, HIT_TAB, k);
    }
    char hint[300];
    snprintf(hint, sizeof hint, "enter: %s \xc2\xb7 tab: %s \xc2\xb7 s: share%s \xc2\xb7 esc: close",
             studio->library_in_history ? "restore this version" : "open", studio->library_in_history ? "screens" : "history",
             library_has_remote() ? " \xc2\xb7 p: push" : "");
    const NkType quiet = {.fg = s->faint, .max = sw - 6};
    nk_type(&ink, sx + 3, sy + sh - 2, hint, &quiet);
    return NT_RESULT_OK;
}

static void library_enter(Studio *studio)
{
    if (studio->library_focus >= entry_count) return;
    const LibraryEntry entry = entries[studio->library_focus];
    if (studio->library_in_history) {
        if (studio->library_version < version_count) library_restore(studio, entry.file, versions[studio->library_version].hash);
    } else library_open(studio, entry.file);
    studio->close_library = true;
}

static NtResult library_event(void *state, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    Studio *studio = state;
    if (nt_event_phase(context) != NT_EVENT_TARGET) return NT_RESULT_OK;
    reply->invalidate = NT_INVALIDATE_PAINT;
    reply->consume = true;
    NtCellPoint at = {0, 0};
    const bool positioned = nt_event_local_position(context, &at);
    if (event->kind == NT_EVENT_KEY && event->data.key.state != NT_KEY_RELEASE) {
        const uint32_t code = event->data.key.key;
        if (code == NT_KEY_ESCAPE) studio->close_library = true;
        else if (code == NT_KEY_TAB) studio->library_in_history = !studio->library_in_history && version_count > 0;
        else if (code == NT_KEY_UP || code == NT_KEY_DOWN) {
            const int d = code == NT_KEY_UP ? -1 : 1;
            if (studio->library_in_history) {
                studio->library_version += d;
                if (studio->library_version < 0) studio->library_version = 0;
                if (studio->library_version >= version_count) studio->library_version = version_count - 1;
            } else {
                studio->library_focus += d;
                if (studio->library_focus < 0) studio->library_focus = 0;
                if (studio->library_focus >= entry_count) studio->library_focus = entry_count - 1;
            }
        } else if (code == NT_KEY_ENTER) library_enter(studio);
        else if (code == 'p') library_push(studio);
        else if (code == 's') {
            if (studio->library_focus < entry_count && strcmp(studio->library_file, entries[studio->library_focus].file))
                library_open(studio, entries[studio->library_focus].file);
            library_share(studio);
            library_refresh(studio);
        }
    } else if (event->kind == NT_EVENT_POINTER_DOWN && positioned) {
        const NkHit *hit = nk_hits_at(&studio->picker_hits, at.x, at.y);
        if (!hit) studio->close_library = true;
        else if (hit->id == HIT_OPTION) {
            if (!studio->library_in_history && studio->library_focus == hit->data) library_enter(studio);
            else { studio->library_focus = hit->data; studio->library_in_history = false; }
        } else if (hit->id == HIT_TAB) {
            if (studio->library_in_history && studio->library_version == hit->data) library_enter(studio);
            else { studio->library_version = hit->data; studio->library_in_history = true; }
        }
    }
    return NT_RESULT_OK;
}

static const NtComponentOps library_ops = {.measure = fill_measure, .layout = no_layout, .paint = library_paint, .event = library_event};

void library_sheet_open(Studio *studio) { studio->want_library = true; }

/* ---- the Gallery question -------------------------------------------- */

static const char *const answers[3] = {"yes", "no", "later"};

static NtResult question_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    Studio *studio = (Studio *)state;
    const NkStory *s = nk_now();
    NkInk ink = nk_ink(paint, assigned);
    const int w = nk_w(&ink), h = nk_h(&ink);
    nk_hits_clear(&studio->picker_hits);
    nk_glass(&ink, 0, 0, w, h, s->ink, 0.5);
    const int bw = w - 6 < 64 ? w - 6 : 64, bh = 9, bx = (w - bw) / 2, by = (h - bh) / 2;
    nk_clear(&ink, bx, by, bw, bh, s->raised);
    nk_hits_add(&studio->picker_hits, &ink, bx, by, bw, bh, HIT_INSIDE, 0);
    const NkFrame frame = {.line = s->c, .line_to = s->b};
    nk_frame(&ink, bx, by, bw, bh, &frame);
    const NkType ask = {.fg = s->bright, .max = bw - 6};
    nk_type(&ink, bx + 3, by + 2, "May this screen be shown in the public Gallery?", &ask);
    const NkType quiet = {.fg = s->dim, .max = bw - 6};
    nk_type(&ink, bx + 3, by + 3, "Your answer is kept with the screen. Nothing is sent.", &quiet);
    static const char *const labels[3] = {" Yes ", " No ", " Ask later "};
    int x = bx + 3;
    for (int i = 0; i < 3; ++i) {
        const bool focus = i == studio->question_focus;
        const int n = nk_measure(labels[i], 0);
        nk_fill(&ink, x, by + 6, n, 1, focus ? nk_alpha(s->c, 0.92) : s->deep);
        nk_text(&ink, x, by + 6, labels[i], focus ? s->ink : s->text);
        nk_hits_add(&studio->picker_hits, &ink, x, by + 6, n, 1, HIT_OPTION, i);
        x += n + 2;
    }
    return NT_RESULT_OK;
}

static NtResult question_event(void *state, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    Studio *studio = state;
    if (nt_event_phase(context) != NT_EVENT_TARGET) return NT_RESULT_OK;
    reply->invalidate = NT_INVALIDATE_PAINT;
    reply->consume = true;
    NtCellPoint at = {0, 0};
    const bool positioned = nt_event_local_position(context, &at);
    int answer = -1;
    if (event->kind == NT_EVENT_KEY && event->data.key.state != NT_KEY_RELEASE) {
        const uint32_t code = event->data.key.key;
        if (code == NT_KEY_ESCAPE) answer = 2;
        else if (code == NT_KEY_LEFT && studio->question_focus > 0) --studio->question_focus;
        else if ((code == NT_KEY_RIGHT || code == NT_KEY_TAB) && studio->question_focus < 2) ++studio->question_focus;
        else if (code == NT_KEY_ENTER || code == ' ') answer = studio->question_focus;
        else if (code == 'y') answer = 0;
        else if (code == 'n') answer = 1;
        else if (code == 'l') answer = 2;
    } else if (event->kind == NT_EVENT_POINTER_DOWN && positioned) {
        const NkHit *hit = nk_hits_at(&studio->picker_hits, at.x, at.y);
        if (hit && hit->id == HIT_OPTION) answer = hit->data;
    }
    if (answer >= 0) {
        studio->close_question = true;
        library_answer(studio, answers[answer]);
    }
    return NT_RESULT_OK;
}

static const NtComponentOps question_ops = {.measure = fill_measure, .layout = no_layout, .paint = question_paint, .event = question_event};

/* ---- opening and closing --------------------------------------------- */

void options_open(Studio *studio)
{
    if (studio->selected < 0 || studio->selected >= studio->project.count) {
        studio_status(studio, false, "Select a piece to see all of its options.");
        return;
    }
    studio->want_options = true;
}

void picker_open(Studio *studio, Form *form, const Row *row, int x, int y)
{
    studio->picker_row = *row;
    studio->picker_form = form;
    const int index = (int)(row - form->rows);
    const bool inside = index >= 0 && index < form->count;
    studio->picker_x = x >= 0 ? x : form->paint_x + form->paint_w * 9 / 20;
    studio->picker_y = y > 0 ? y : form->paint_y + (inside ? index - form->scroll : 0);
    studio->picker_filter[0] = 0;
    studio->picker_scroll = 0;
    /* Start on the value it has. */
    studio->picker_focus = 0;
    char *current = form_value(studio, row);
    const int n = picker_count(studio, row);
    for (int i = 0; current && i < n; ++i) {
        char label[64], json[128];
        if (picker_option(studio, row, i, label, sizeof label, json, sizeof json) && !strcmp(json, current)) studio->picker_focus = i;
    }
    free(current);
    studio->want_picker = true;
}

static bool push(Studio *studio, const NtComponentOps *ops, NtNodeId *layer, NtNodeId *node)
{
    const NtModalLayerOptions options = {.bounds = {{0, 0}, {0, 0}}, .dismissible = false};
    if (nt_modal_push(studio->tree, studio->stack, &options, layer) != NT_RESULT_OK) return false;
    if (nt_tree_mount(studio->tree, *layer, ops, studio, (NtMountOptions){true, true, true}, node) != NT_RESULT_OK) {
        bool removed;
        (void)nt_modal_dismiss(studio->tree, studio->stack, true, &removed);
        return false;
    }
    (void)nt_tree_set_focus(studio->tree, *node);
    return true;
}

static void pop(Studio *studio, NtNodeId *layer, NtNodeId *node)
{
    bool removed;
    (void)nt_modal_dismiss(studio->tree, studio->stack, true, &removed);
    *layer = *node = (NtNodeId){0};
}

void layers_frame(Studio *studio)
{
    if (studio->close_picker || (studio->close_options && studio->picker_node.tree)) {
        if (studio->picker_node.tree) pop(studio, &studio->picker_layer, &studio->picker_node);
        studio->close_picker = false;
    }
    if (studio->close_options) {
        if (studio->options_node.tree) pop(studio, &studio->options_layer, &studio->options_node);
        studio->close_options = false;
        if (studio->editing && studio->edit_form == &studio->options) studio->editing = false;
    }
    if (studio->close_question) {
        if (studio->question_node.tree) pop(studio, &studio->question_layer, &studio->question_node);
        studio->close_question = false;
    }
    if (studio->close_library) {
        if (studio->library_node.tree) pop(studio, &studio->library_layer, &studio->library_node);
        studio->close_library = false;
    }
    if (studio->want_question) {
        studio->want_question = false;
        studio->question_focus = 2;
        if (!studio->question_node.tree) push(studio, &question_ops, &studio->question_layer, &studio->question_node);
    }
    if (studio->want_library) {
        studio->want_library = false;
        if (!studio->library_node.tree && !studio->options_node.tree) {
            library_refresh(studio);
            studio->library_in_history = false;
            push(studio, &library_ops, &studio->library_layer, &studio->library_node);
        }
    }
    if (studio->close_samples) {
        if (studio->samples_node.tree) pop(studio, &studio->samples_layer, &studio->samples_node);
        studio->close_samples = false;
    }
    if (studio->want_samples) {
        studio->want_samples = false;
        if (!studio->samples_node.tree && !studio->options_node.tree) push(studio, &samples_ops, &studio->samples_layer, &studio->samples_node);
    }
    if (studio->want_options) {
        studio->want_options = false;
        if (!studio->options_node.tree) {
            studio->options.focus = -1;
            studio->options.scroll = 0;
            int counts[LAYER_COUNT];
            layer_counts(studio, counts);
            if (!counts[studio->options.layer]) studio->options.layer = LAYER_BASICS;
            push(studio, &options_ops, &studio->options_layer, &studio->options_node);
        }
    }
    if (studio->want_picker) {
        studio->want_picker = false;
        if (!studio->picker_node.tree) push(studio, &picker_ops, &studio->picker_layer, &studio->picker_node);
    }
}

bool layers_mount(Studio *studio, NtNodeId parent, NtNodeId *studio_parent)
{
    studio->desk.index = 0;
    studio->options.index = 1;
    studio->options.all = true;
    studio->desk.focus = studio->options.focus = -1;
    if (nt_modal_stack_mount(studio->tree, parent, (NtMountOptions){true, false, true}, &studio->stack) != NT_RESULT_OK) return false;
    *studio_parent = studio->stack;
    return true;
}
