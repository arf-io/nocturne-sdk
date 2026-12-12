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
        if ((event->data.key.modifiers & NT_MOD_CONTROL) && (code == 'q' || code == 'c')) { (void)studio_leave(studio, LEAVE_QUIT, 0, NULL, NULL, false); break; }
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
        char label[64], json[160];
        if (!picker_option(studio, &studio->picker_row, i, label, sizeof label, json, sizeof json)) continue;
        /* What the component would refuse as it stands is not offered. */
        if (i < 320 && studio->picker_refused[i]) continue;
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

/* Help in whole lines of at most room columns (at spaces); the lines used. */
static int help_lines(const char *text, int room, char lines[][240], int capacity)
{
    int n = 0;
    for (const char *p = text; *p && n < capacity;) {
        int k = 0, last = -1;
        while (p[k] && k < room) { if (p[k] == ' ') last = k; ++k; }
        if (p[k] && last > 0) k = last;
        snprintf(lines[n++], 240, "%.*s", k, p);
        p += k;
        while (*p == ' ') ++p;
    }
    return n;
}

static NtResult picker_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    Studio *studio = (Studio *)state;
    const NkStory *s = nk_now();
    const NtRgba none = {0, 0, 0, 0};
    NkInk ink = nk_ink(paint, assigned);
    const int w = nk_w(&ink), h = nk_h(&ink);
    nk_hits_clear(&studio->picker_hits);
    static int indexes[320];
    const int n = picker_matches(studio, indexes, 320), total = picker_count(studio, &studio->picker_row);
    int bw = 22;
    bool helped = false;
    for (int k = 0; k < n; ++k) {
        char label[64], json[160], help[240];
        picker_option(studio, &studio->picker_row, indexes[k], label, sizeof label, json, sizeof json);
        if (nk_measure(label, 0) + 6 > bw) bw = nk_measure(label, 0) + 6;
        helped = helped || picker_help(studio, &studio->picker_row, indexes[k], help, sizeof help);
    }
    /* Room for the count of values the element does not take as it stands. */
    int withheld = 0;
    for (int i = 0; i < total && i < 320; ++i) withheld += studio->picker_refused[i];
    char note[80] = "";
    if (withheld) snprintf(note, sizeof note, " %d not taken with these options ", withheld);
    if (withheld && bw < nk_measure(note, 0) + 4) bw = nk_measure(note, 0) + 4;
    /* Room for a line of help under the list, and for the search hint of a long list. */
    if (helped && bw < 56) bw = 56;
    if (total > 12 && bw < 40) bw = 40;
    if (bw > w - 4) bw = w - 4;
    /* As many lines as the longest help takes. */
    int extra = 0;
    for (int k = 0; helped && k < n; ++k) {
        char help[240], lines[8][240];
        if (picker_help(studio, &studio->picker_row, indexes[k], help, sizeof help)) {
            const int used = help_lines(help, (bw > w - 4 ? w - 4 : bw) - 4, lines, 8) + 1;
            if (used > extra) extra = used;
        }
    }
    const int rows = n < 1 ? 1 : n, list_h = rows + 1 + extra < h - 6 ? rows : h - 7 - extra;
    const int bh = list_h + 4 + extra;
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
    nk_type(&ink, bx + 4, by + 1, studio->picker_filter[0] ? studio->picker_filter : total > 12 ? "type to search" : studio->picker_row.label, &typed);
    if (total > 12) nk_textf(&ink, bx + bw - 12, by + 1, s->faint, "%3d of %d", n, total);
    if (studio->picker_focus >= n) studio->picker_focus = n - 1;
    if (studio->picker_focus < 0) studio->picker_focus = 0;
    if (studio->picker_focus < studio->picker_scroll) studio->picker_scroll = studio->picker_focus;
    if (studio->picker_focus >= studio->picker_scroll + list_h) studio->picker_scroll = studio->picker_focus - list_h + 1;
    char *current = form_value(studio, &studio->picker_row);
    for (int k = studio->picker_scroll; k < n && k - studio->picker_scroll < list_h; ++k) {
        char label[64], json[160];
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
        nk_type(&ink, bx + 2, by + 3, "Nothing by that name.", &quiet);
    }
    /* What the focused option is, in two lines. */
    char help[240];
    if (helped && n && picker_help(studio, &studio->picker_row, indexes[studio->picker_focus], help, sizeof help)) {
        const int hy = by + bh - extra, room = bw - 4;
        for (int x = bx + 1; x < bx + bw - 1; ++x) nk_glyph(&ink, x, hy - 1, "\xe2\x94\x80", s->line, none);
        char lines[8][240];
        const int count = help_lines(help, room, lines, 8);
        for (int line = 0; line < count; ++line) nk_text(&ink, bx + 2, hy + line, lines[line], s->dim);
    }
    free(current);
    /* How many values the element does not take as it stands, said on the frame. */
    if (withheld) nk_text(&ink, bx + 2, by + bh - 1, note, s->dim);
    return NT_RESULT_OK;
}

static void pick(Studio *studio, int k)
{
    static int indexes[320];
    const int n = picker_matches(studio, indexes, 320);
    if (k < 0 || k >= n) return;
    char label[64], json[160];
    if (!picker_option(studio, &studio->picker_row, indexes[k], label, sizeof label, json, sizeof json)) return;
    const Row row = studio->picker_row;
    studio->close_picker = true;
    form_pick(studio, &row, json);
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
    /* A row apart when they fit so, else one a line, scrolled to keep the focused one in view; the Gallery's screens after a heading. */
    const int gallery = sample_count() - example_count();
    const int room = sh - 5, step = (n + 1) * 2 <= room ? 2 : 1;
    const int lines = (n + 1) * step;
    int first_line = 0;
    const int focus_line = (studio->samples_focus + (studio->samples_focus >= gallery)) * step;
    if (lines > room && focus_line >= room) first_line = focus_line - room + step;
    for (int i = 0; i < n; ++i) {
        char slug[48], name[64], note[1024];
        if (!sample_info(i, slug, sizeof slug, name, sizeof name, note, sizeof note)) continue;
        const int at = (i + (i >= gallery)) * step - first_line;
        if (i == gallery && at - step >= 0 && at - step < room) nk_spaced(&ink, sx + 2, sy + 3 + at - step, "GALLERY", s->faint);
        if (at < 0) continue;
        const int ry = sy + 3 + at;
        if (ry >= sy + sh - 2) break;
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
        else if (code == NT_KEY_ENTER) { (void)studio_leave(studio, LEAVE_SAMPLE, studio->samples_focus, NULL, NULL, false); studio->close_samples = true; }
    } else if (event->kind == NT_EVENT_POINTER_DOWN && positioned) {
        const NkHit *hit = nk_hits_at(&studio->picker_hits, at.x, at.y);
        if (!hit) studio->close_samples = true;
        else if (hit->id == HIT_OPTION) {
            if (studio->samples_focus == hit->data) { (void)studio_leave(studio, LEAVE_SAMPLE, hit->data, NULL, NULL, false); studio->close_samples = true; }
            else studio->samples_focus = hit->data;
        }
    }
    return NT_RESULT_OK;
}

static const NtComponentOps samples_ops = {.measure = fill_measure, .layout = no_layout, .paint = samples_paint, .event = samples_event};

/* ---- the menu --------------------------------------------------------- */

/* Every function of the top bar, in the bar's order from the left: what it is called, what it does, its key.
 * A window under 140 columns has no button for some of them, and nobody finds a key they were not told of. */
static const struct { int function; const char *name, *does, *key; } menu_rows[] = {
    {BUTTON_IMPORT, "import", "open a program's source as a screen", "i"},
    {BUTTON_PACKS, "packs", "ready components to preview and place", "p"},
    {BUTTON_LIBRARY, "library", "your saved screens and their history", "ctrl+l"},
    {BUTTON_SAMPLES, "samples", "complete screens to open and take apart", "ctrl+o"},
    {BUTTON_SAVE, "save", "keep this screen in the library", "ctrl+s"},
    {BUTTON_EXPORT, "export", "write this screen as a program in five languages", "ctrl+e"},
    {BUTTON_CODE, "code", "the program this screen is, as you change it", "c"},
    {BUTTON_HELP, "help", "every key and what it does", "?"},
};
enum { MENU_ROWS = (int)(sizeof menu_rows / sizeof menu_rows[0]) };

static NtResult menu_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    Studio *studio = (Studio *)state;
    const NkStory *s = nk_now();
    NkInk ink = nk_ink(paint, assigned);
    const int w = nk_w(&ink), h = nk_h(&ink);
    nk_hits_clear(&studio->picker_hits);
    nk_glass(&ink, 0, 0, w, h, s->ink, 0.6);
    const int sw = w - 6 < 78 ? w - 6 : 78, sh = MENU_ROWS + 6 < h - 2 ? MENU_ROWS + 6 : h - 2, sx = (w - sw) / 2, sy = (h - sh) / 2;
    nk_clear(&ink, sx, sy, sw, sh, s->deep);
    nk_hits_add(&studio->picker_hits, &ink, sx, sy, sw, sh, HIT_INSIDE, 0);
    const NkFrame frame = {.line = s->line, .line_to = nk_mix(s->line, s->c, 0.5), .sheen = nk_alpha(s->bright, 0.7), .sheen_at = ink.t * 0.05};
    nk_frame(&ink, sx, sy, sw, sh, &frame);
    const int title = nk_spaced(&ink, sx + 3, sy + 1, "MENU", s->bright);
    const NkType sub = {.fg = s->text, .max = sw - title - 9};
    nk_type(&ink, sx + 6 + title, sy + 1, "everything on the top bar", &sub);
    if (studio->menu_focus < 0) studio->menu_focus = 0;
    if (studio->menu_focus >= MENU_ROWS) studio->menu_focus = MENU_ROWS - 1;
    const int name_w = 10, key_w = 8;
    for (int i = 0; i < MENU_ROWS; ++i) {
        const int ry = sy + 3 + i;
        if (ry >= sy + sh - 2) break;
        const bool focus = i == studio->menu_focus;
        if (focus) nk_fill(&ink, sx + 1, ry, sw - 2, 1, nk_alpha(s->c, 0.9));
        nk_text(&ink, sx + 3, ry, menu_rows[i].name, focus ? s->ink : s->bright);
        const NkType does = {.fg = focus ? s->ink : s->text, .max = sw - 6 - name_w - key_w};
        nk_type(&ink, sx + 3 + name_w, ry, menu_rows[i].does, &does);
        nk_text(&ink, sx + sw - 2 - key_w, ry, menu_rows[i].key, focus ? s->ink : s->text);
        nk_hits_add(&studio->picker_hits, &ink, sx + 1, ry, sw - 2, 1, HIT_OPTION, i);
    }
    nk_text(&ink, sx + 3, sy + sh - 2, "click one, or arrows and enter \xc2\xb7 escape closes", s->text);
    return NT_RESULT_OK;
}

static NtResult menu_event(void *state, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    Studio *studio = state;
    if (nt_event_phase(context) != NT_EVENT_TARGET) return NT_RESULT_OK;
    reply->invalidate = NT_INVALIDATE_PAINT;
    reply->consume = true;
    NtCellPoint at = {0, 0};
    const bool positioned = nt_event_local_position(context, &at);
    int run = -1;
    if (event->kind == NT_EVENT_KEY && event->data.key.state != NT_KEY_RELEASE) {
        const uint32_t code = event->data.key.key;
        if (code == NT_KEY_ESCAPE || code == 'm') studio->close_menu = true;
        else if (code == NT_KEY_UP) studio->menu_focus = (studio->menu_focus + MENU_ROWS - 1) % MENU_ROWS;
        else if (code == NT_KEY_DOWN) studio->menu_focus = (studio->menu_focus + 1) % MENU_ROWS;
        else if (code == NT_KEY_ENTER) run = studio->menu_focus;
    } else if (event->kind == NT_EVENT_POINTER_MOVE && positioned) {
        const NkHit *hit = nk_hits_at(&studio->picker_hits, at.x, at.y);
        if (hit && hit->id == HIT_OPTION) studio->menu_focus = hit->data;
    } else if (event->kind == NT_EVENT_POINTER_DOWN && positioned) {
        const NkHit *hit = nk_hits_at(&studio->picker_hits, at.x, at.y);
        if (!hit) studio->close_menu = true;
        else if (hit->id == HIT_OPTION) run = hit->data;
    }
    if (run >= 0 && run < MENU_ROWS) {
        /* The menu closes first (layers_frame removes it before it opens anything), then the function runs as its button does. */
        studio->close_menu = true;
        studio_function(studio, menu_rows[run].function);
    }
    return NT_RESULT_OK;
}

static const NtComponentOps menu_ops = {.measure = fill_measure, .layout = no_layout, .paint = menu_paint, .event = menu_event};

void menu_open(Studio *studio) { studio->want_menu = true; studio->menu_focus = 0; }

/* ---- importing a program ---------------------------------------------- */

/* The report as visual lines at a width: each line wrapped at spaces, its continuations indented. */
enum { IMPORT_LINES = 600 };
typedef struct Wrapped { char text[IMPORT_LINES][200]; bool first[IMPORT_LINES], numbered[IMPORT_LINES]; int count; } Wrapped;

static void wrap_into(Wrapped *out, const char *text, int width, bool lead)
{
    for (const char *p = text ? text : ""; *p && out->count < IMPORT_LINES;) {
        const char *end = strchr(p, '\n');
        const size_t n = end ? (size_t)(end - p) : strlen(p);
        const bool numbered = n > 5 && !strncmp(p, "line ", 5);
        size_t at = 0;
        bool first = true;
        while (at < n && out->count < IMPORT_LINES) {
            const int room = first ? width : width - 2;
            /* As many bytes as fit, by display width, ended at a space when the line goes on. */
            size_t k = at, cut = 0;
            int used = 0;
            while (k < n && used < room) {
                const unsigned char c = (unsigned char)p[k];
                const size_t step = c < 0x80 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
                if (p[k] == ' ') cut = k;
                k += step;
                ++used;
            }
            if (k < n && cut > at) k = cut;
            snprintf(out->text[out->count], sizeof out->text[0], "%s%.*s", first ? "" : "  ", (int)(k - at), p + at);
            out->first[out->count] = first && lead;
            out->numbered[out->count] = numbered;
            ++out->count;
            at = k;
            while (at < n && p[at] == ' ') ++at;
            first = false;
            lead = false;
        }
        p = end ? end + 1 : p + n;
    }
}

static NtResult import_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    Studio *studio = (Studio *)state;
    const NkStory *s = nk_now();
    NkInk ink = nk_ink(paint, assigned);
    const int w = nk_w(&ink), h = nk_h(&ink);
    nk_hits_clear(&studio->picker_hits);
    nk_glass(&ink, 0, 0, w, h, s->ink, 0.6);
    const int sw = w - 6 < 120 ? w - 6 : 120, sh = h - 4 < 34 ? h - 4 : 34, sx = (w - sw) / 2, sy = (h - sh) / 2, tw = sw - 6;
    nk_clear(&ink, sx, sy, sw, sh, s->deep);
    nk_hits_add(&studio->picker_hits, &ink, sx, sy, sw, sh, HIT_INSIDE, 0);
    const NkFrame frame = {.line = s->line, .line_to = nk_mix(s->line, s->c, 0.5), .sheen = nk_alpha(s->bright, 0.7), .sheen_at = ink.t * 0.05};
    nk_frame(&ink, sx, sy, sw, sh, &frame);
    const int title = nk_spaced(&ink, sx + 3, sy + 1, "IMPORT", s->dim);
    const NkType sub = {.fg = s->faint, .max = sw - title - 9};
    nk_type(&ink, sx + 6 + title, sy + 1, sw >= 100 ? "a program in C, Rust, Go, Python or TypeScript, read without running it" : "a program, read without running it", &sub);
    /* The path, as typed. */
    nk_text(&ink, sx + 3, sy + 3, "path \xe2\x80\xba", s->dim);
    const int fx = sx + 10, fw = sx + sw - 3 - fx;
    nk_fill(&ink, fx - 1, sy + 3, fw + 1, 1, nk_alpha(s->raised, 0.8));
    const size_t length = strlen(studio->import_path);
    const char *shown = studio->import_path + (length > (size_t)(fw - 2) ? length - (size_t)(fw - 2) : 0);
    const int cx = fx + nk_text(&ink, fx, sy + 3, shown, s->bright);
    if (cx < fx + fw) nk_fill(&ink, cx, sy + 3, 1, 1, nk_alpha(s->c, 0.9));
    static Wrapped notes;
    notes.count = 0;
    wrap_into(&notes, "enter reads it \xc2\xb7 a file dropped on the Studio is read too: .c .h .rs .go .py .ts .mts .tsx", tw, false);
    if (studio->import_error[0]) wrap_into(&notes, studio->import_error, tw, true);
    int y = sy + 5;
    for (int k = 0; k < notes.count && y < sy + sh - 4; ++k, ++y)
        nk_text(&ink, sx + 3, y, notes.text[k], k && studio->import_error[0] ? s->bad : s->faint);
    /* What the last import read, and each thing it could not, by line: wrapped, never cut. */
    const int top = y + 1, room = sy + sh - 2 - (top + 1);
    nk_spaced(&ink, sx + 3, top, studio->import_report ? "WHAT IT READ" : "NOTHING IMPORTED YET", s->faint);
    static Wrapped report;
    report.count = 0;
    wrap_into(&report, studio->import_report, tw, true);
    const int total = report.count;
    if (studio->import_scroll > total - room) studio->import_scroll = total - room;
    if (studio->import_scroll < 0) studio->import_scroll = 0;
    for (int k = 0; k < room && studio->import_scroll + k < total; ++k) {
        const int i = studio->import_scroll + k;
        nk_text(&ink, sx + 3, top + 1 + k, report.text[i], report.first[i] ? s->bright : report.numbered[i] ? s->text : s->dim);
    }
    if (total > room) nk_textf(&ink, sx + sw - 22, sy + sh - 1, s->dim, " %d-%d of %d \xe2\x86\x91\xe2\x86\x93 ", studio->import_scroll + 1,
                               studio->import_scroll + room < total ? studio->import_scroll + room : total, total);
    return NT_RESULT_OK;
}

static void import_take(Studio *studio, const char *text, size_t count)
{
    size_t length = strlen(studio->import_path);
    for (size_t i = 0; i < count && length + 1 < sizeof studio->import_path; ++i)
        if (text[i] != '\n' && text[i] != '\r') studio->import_path[length++] = text[i];
    studio->import_path[length] = 0;
}

static NtResult import_event(void *state, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    Studio *studio = state;
    if (nt_event_phase(context) != NT_EVENT_TARGET) return NT_RESULT_OK;
    reply->invalidate = NT_INVALIDATE_PAINT;
    reply->consume = true;
    NtCellPoint at = {0, 0};
    const bool positioned = nt_event_local_position(context, &at);
    if (event->kind == NT_EVENT_KEY && event->data.key.state != NT_KEY_RELEASE) {
        const uint32_t code = event->data.key.key;
        const size_t length = strlen(studio->import_path);
        if (code == NT_KEY_ESCAPE) studio->close_import = true;
        else if (code == NT_KEY_UP) --studio->import_scroll;
        else if (code == NT_KEY_DOWN) ++studio->import_scroll;
        else if (code == NT_KEY_BACKSPACE) { if (length) studio->import_path[length - 1] = 0; }
        else if (code == NT_KEY_ENTER && length) {
            char full[1024];
            file_path_clean(studio->import_path, full, sizeof full);
            (void)studio_leave(studio, LEAVE_IMPORT, 0, full, NULL, true);
        } else if (code >= 32 && code < 127 && !(event->data.key.modifiers & (NT_MOD_CONTROL | NT_MOD_ALT))) {
            const char c = (char)code;
            import_take(studio, &c, 1);
        }
    } else if (event->kind == NT_EVENT_TEXT || event->kind == NT_EVENT_PASTE) {
        import_take(studio, event->data.text.data, event->data.text.count);
    } else if (event->kind == NT_EVENT_POINTER_DOWN && positioned) {
        if (!nk_hits_at(&studio->picker_hits, at.x, at.y)) studio->close_import = true;
    } else if (event->kind == NT_EVENT_WHEEL) studio->import_scroll += event->data.wheel.dy > 0 ? 3 : -3;
    return NT_RESULT_OK;
}

static const NtComponentOps import_ops = {.measure = fill_measure, .layout = no_layout, .paint = import_paint, .event = import_event};

void import_sheet_open(Studio *studio) { studio->want_import = true; studio->import_error[0] = 0; }

void samples_open(Studio *studio) { studio->want_samples = true; }

/* ---- the component packs --------------------------------------------- */

static bool contains_folded(const char *text, const char *word)
{
    for (const char *p = text; *p; ++p) {
        size_t k = 0;
        while (word[k] && p[k] && (p[k] | 32) == (word[k] | 32)) ++k;
        if (!word[k]) return true;
    }
    return false;
}

static bool pack_item_holds(const PackItem *item, const char *words)
{
    return contains_folded(item->title, words) || contains_folded(item->name, words) || contains_folded(item->pack_title, words) ||
           contains_folded(item->description, words) || contains_folded(item->targets, words);
}

/* Every word of the filter somewhere in the item, in any order: "prompt nebula" finds "Nebula prompt". */
static bool pack_item_holds_words(const PackItem *item, const char *filter)
{
    char words[sizeof ((Studio *)0)->packs_filter];
    snprintf(words, sizeof words, "%s", filter);
    char *save = NULL;
    for (char *word = strtok_r(words, " ", &save); word; word = strtok_r(NULL, " ", &save))
        if (!pack_item_holds(item, word)) return false;
    return true;
}

/* The components the filter shows: those holding the filter as typed, in
 * pack order, then those holding its words in another order. */
static int packs_matches(Studio *studio, int *indexes, int capacity)
{
    int n = 0;
    const char *filter = studio->packs_filter;
    for (int pass = 0; pass < (filter[0] ? 2 : 1); ++pass)
        for (int i = 0; i < pack_item_count() && n < capacity; ++i) {
            const PackItem *item = pack_item(i);
            const bool whole = !filter[0] || pack_item_holds(item, filter);
            if (pass ? whole || !pack_item_holds_words(item, filter) : !whole) continue;
            indexes[n++] = i;
        }
    return n;
}

static NtResult packs_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    Studio *studio = (Studio *)state;
    const NkStory *s = nk_now();
    NkInk ink = nk_ink(paint, assigned);
    const int w = nk_w(&ink), h = nk_h(&ink);
    nk_hits_clear(&studio->picker_hits);
    nk_glass(&ink, 0, 0, w, h, s->ink, 0.6);
    const int sw = w - 4 < 170 ? w - 4 : 170, sh = h - 2, sx = (w - sw) / 2, sy = 1;
    nk_clear(&ink, sx, sy, sw, sh, s->deep);
    nk_hits_add(&studio->picker_hits, &ink, sx, sy, sw, sh, HIT_INSIDE, 0);
    const NkFrame frame = {.line = s->line, .line_to = nk_mix(s->line, s->c, 0.5), .sheen = nk_alpha(s->bright, 0.7), .sheen_at = ink.t * 0.05};
    nk_frame(&ink, sx, sy, sw, sh, &frame);
    const int title = nk_spaced(&ink, sx + 3, sy + 1, "PACKS", s->dim);
    char line[240];
    snprintf(line, sizeof line, "%d ready components with their motion, palette colours and rules. Type to filter.", pack_item_count());
    const NkType sub = {.fg = s->faint, .max = sw - title - 9};
    nk_type(&ink, sx + 6 + title, sy + 1, line, &sub);
    static int indexes[1024];
    const int n = packs_matches(studio, indexes, 1024);
    if (studio->packs_focus >= n) studio->packs_focus = n - 1;
    if (studio->packs_focus < 0) studio->packs_focus = 0;
    const int list_w = sw / 3 > 40 ? 40 : sw / 3 > 24 ? sw / 3 : 24, list_y = sy + 3, list_h = sh - 5;
    /* The filter line, then the list with each pack's title over its components. */
    nk_textf(&ink, sx + 3, list_y, studio->packs_filter[0] ? s->text : s->faint, "\xe2\x8c\x95 %s", studio->packs_filter[0] ? studio->packs_filter : "type to filter");
    static int row_item[2048];
    int rows = 0, focus_row = 0;
    const char *pack = "";
    for (int k = 0; k < n && rows < 2046; ++k) {
        const PackItem *item = pack_item(indexes[k]);
        if (strcmp(pack, item->pack)) { pack = item->pack; row_item[rows++] = -1 - indexes[k]; }
        if (k == studio->packs_focus) focus_row = rows;
        row_item[rows++] = k;
    }
    const int visible = list_h - 2;
    if (focus_row < studio->packs_scroll + 1) studio->packs_scroll = focus_row > 0 ? focus_row - 1 : 0;
    if (focus_row >= studio->packs_scroll + visible) studio->packs_scroll = focus_row - visible + 1;
    if (studio->packs_scroll < 0) studio->packs_scroll = 0;
    const NkInk list = nk_sub(&ink, sx + 1, list_y + 2, list_w, visible > 0 ? visible : 1);
    for (int r = studio->packs_scroll; r < rows && r - studio->packs_scroll < visible; ++r) {
        const int y = r - studio->packs_scroll;
        if (row_item[r] < 0) {
            const PackItem *item = pack_item(-1 - row_item[r]);
            const NkType heading = {.fg = s->dim, .max = list_w - 2};
            char text[120];
            snprintf(text, sizeof text, "%s%s", item->pack_title, item->own ? " (yours)" : "");
            nk_type(&list, 1, y, text, &heading);
            continue;
        }
        const int position = row_item[r];
        const PackItem *item = pack_item(indexes[position]);
        const bool focus = position == studio->packs_focus;
        if (focus) nk_fill(&list, 0, y, list_w, 1, nk_alpha(s->c, 0.9));
        const NkType name = {.fg = focus ? s->ink : s->text, .max = list_w - 4};
        nk_type(&list, 3, y, item->title, &name);
        nk_hits_add(&studio->picker_hits, &list, 0, y, list_w, 1, HIT_OPTION, position);
    }
    if (!n) { nk_text(&ink, sx + 3, list_y + 2, "Nothing matches the filter.", s->dim); return NT_RESULT_OK; }
    /* The focused component: what it is, what it takes, and itself, running. */
    const PackItem *item = pack_item(indexes[studio->packs_focus]);
    const int dx = sx + list_w + 4, dw = sx + sw - 3 - dx;
    if (dw < 20) return NT_RESULT_OK;
    const NkType head = {.fg = s->bright, .max = dw};
    nk_type(&ink, dx, list_y, item->title, &head);
    snprintf(line, sizeof line, "%s / %s \xc2\xb7 %d\xc3\x97%d cells", item->pack, item->name, item->w, item->h);
    const NkType quiet = {.fg = s->faint, .max = dw};
    nk_type(&ink, dx, list_y + 1, line, &quiet);
    static char lines[8][240];
    const int count = help_lines(item->description, dw < 238 ? dw : 238, lines, 4);
    for (int k = 0; k < count; ++k) nk_text(&ink, dx, list_y + 3 + k, lines[k], s->text);
    int y = list_y + 4 + count;
    const bool chosen = studio->selected >= 0 && studio->selected < studio->project.count;
    const bool applies = chosen && pack_applies(item, studio->project.pieces[studio->selected].op);
    if (item->targets[0]) {
        snprintf(line, sizeof line, "applies to a %s%s", item->targets, applies ? " \xc2\xb7 enter flies the selected one with it" : "");
        const NkType note = {.fg = applies ? s->c : s->dim, .max = dw};
        nk_type(&ink, dx, y++, line, &note);
    }
    if (item->rules) {
        snprintf(line, sizeof line, "%d interaction rule%s, on the Interaction layer once placed", item->rules, item->rules == 1 ? "" : "s");
        nk_type(&ink, dx, y++, line, &quiet);
    }
    ++y;
    /* The component itself, at its preview size, clipped to the room there is. */
    char why[200] = "";
    const NtFrame *preview = pack_preview(indexes[studio->packs_focus], studio->project.story, ink.now, why, sizeof why);
    const int room_w = dw, room_h = sy + sh - 4 - y;
    if (preview && room_h > 2) {
        const int pw = item->pw < room_w ? item->pw : room_w, ph = item->ph < room_h ? item->ph : room_h;
        const NkInk view = nk_sub(&ink, dx, y, pw, ph);
        nk_blit(&view, 0, 0, item->pw, item->ph, preview, 1.0);
        const NkFrame edge = {.line = nk_alpha(s->line, 0.8)};
        nk_frame(&ink, dx - 1, y - 1, pw + 2, ph + 2, &edge);
    } else if (why[0]) {
        const NkType bad = {.fg = s->bad, .max = dw};
        nk_type(&ink, dx, y, why, &bad);
    }
    snprintf(line, sizeof line, "enter %s%s \xc2\xb7 ctrl+s saves the selection as a component of your own \xc2\xb7 esc closes",
             applies ? "applies it to the selection" : item->standalone ? "places it" : "applies it to a selected piece",
             applies && item->standalone ? " \xc2\xb7 tab places it on its own" : "");
    nk_type(&ink, dx, sy + sh - 2, line, &quiet);
    return NT_RESULT_OK;
}

static NtResult packs_event(void *state, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    Studio *studio = state;
    if (nt_event_phase(context) != NT_EVENT_TARGET) return NT_RESULT_OK;
    reply->invalidate = NT_INVALIDATE_PAINT;
    reply->consume = true;
    static int indexes[1024];
    const int n = packs_matches(studio, indexes, 1024);
    NtCellPoint at = {0, 0};
    const bool positioned = nt_event_local_position(context, &at);
    if (event->kind == NT_EVENT_KEY && event->data.key.state != NT_KEY_RELEASE) {
        const uint32_t code = event->data.key.key;
        const size_t length = strlen(studio->packs_filter);
        if (code == NT_KEY_ESCAPE) {
            if (length) studio->packs_filter[0] = 0;
            else studio->close_packs = true;
        } else if (code == NT_KEY_UP) --studio->packs_focus;
        else if (code == NT_KEY_DOWN) ++studio->packs_focus;
        else if (code == NT_KEY_PAGE_UP) studio->packs_focus -= 10;
        else if (code == NT_KEY_PAGE_DOWN) studio->packs_focus += 10;
        else if (code == NT_KEY_BACKSPACE) { if (length) studio->packs_filter[length - 1] = 0; studio->packs_focus = 0; }
        else if (code == NT_KEY_ENTER || code == NT_KEY_TAB) {
            /* Enter applies it to the selection when the selection takes it (a flight onto a backdrop); Tab places it on its own. */
            const PackItem *item = n ? pack_item(indexes[studio->packs_focus]) : NULL;
            const bool chosen = studio->selected >= 0 && studio->selected < studio->project.count;
            const bool apply = code == NT_KEY_ENTER && item && chosen && pack_applies(item, studio->project.pieces[studio->selected].op);
            if (item && pack_place(studio, indexes[studio->packs_focus], apply)) studio->close_packs = true;
        } else if (code == 's' && (!length || (event->data.key.modifiers & NT_MOD_CONTROL))) {
            char message[400];
            const bool saved = pack_save_selection(studio, message, sizeof message);
            studio_status(studio, !saved, "%s", message);
        } else if (code >= 32 && code < 127 && length + 1 < sizeof studio->packs_filter) {
            studio->packs_filter[length] = (char)code;
            studio->packs_filter[length + 1] = 0;
            studio->packs_focus = 0;
        }
    } else if (event->kind == NT_EVENT_POINTER_DOWN && positioned) {
        const NkHit *hit = nk_hits_at(&studio->picker_hits, at.x, at.y);
        if (!hit) studio->close_packs = true;
        else if (hit->id == HIT_OPTION) {
            if (studio->packs_focus == hit->data && n) { if (pack_place(studio, indexes[hit->data], false)) studio->close_packs = true; }
            else studio->packs_focus = hit->data;
        }
    }
    return NT_RESULT_OK;
}

static const NtComponentOps packs_ops = {.measure = fill_measure, .layout = no_layout, .paint = packs_paint, .event = packs_event};

void packs_open(Studio *studio) { studio->want_packs = true; studio->packs_filter[0] = 0; studio->packs_focus = 0; }

void packs_open_filtered(Studio *studio, const char *filter)
{
    packs_open(studio);
    snprintf(studio->packs_filter, sizeof studio->packs_filter, "%s", filter ? filter : "");
}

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
        if (studio->library_version < version_count) (void)studio_leave(studio, LEAVE_RESTORE, 0, entry.file, versions[studio->library_version].hash, false);
    } else (void)studio_leave(studio, LEAVE_LIBRARY, 0, entry.file, NULL, false);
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
            /* Sharing another screen opens it first, which puts the open one away. */
            if (studio->library_focus < entry_count && strcmp(studio->library_file, entries[studio->library_focus].file))
                (void)studio_leave(studio, LEAVE_SHARE, 0, entries[studio->library_focus].file, NULL, false);
            else {
                library_share(studio);
                library_refresh(studio);
            }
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

/* ---- unsaved changes --------------------------------------------------- */

/* What was asked for, done. */
static bool leave_do(Studio *studio)
{
    switch (studio->leave_kind) {
    case LEAVE_SAMPLE: return studio_open_sample(studio, studio->leave_index);
    case LEAVE_LIBRARY: return library_open(studio, studio->leave_path);
    case LEAVE_RESTORE: return library_restore(studio, studio->leave_path, studio->leave_hash);
    case LEAVE_SHARE:
        if (!library_open(studio, studio->leave_path)) return false;
        library_share(studio);
        library_refresh(studio);
        return true;
    case LEAVE_IMPORT: {
        if (!studio->leave_from_sheet) return studio_import(studio, studio->leave_path);
        studio->import_error[0] = 0;
        const bool ok = studio_import(studio, studio->leave_path);
        if (ok) { studio->import_scroll = 0; studio->import_path[0] = 0; }
        else snprintf(studio->import_error, sizeof studio->import_error, "%s", studio->status);
        return ok;
    }
    case LEAVE_QUIT: nk_app_quit(); return true;
    default: return false;
    }
}

bool studio_leave(Studio *studio, int kind, int index, const char *path, const char *hash, bool from_sheet)
{
    studio->leave_kind = kind;
    studio->leave_index = index;
    studio->leave_from_sheet = from_sheet;
    snprintf(studio->leave_path, sizeof studio->leave_path, "%s", path ? path : "");
    snprintf(studio->leave_hash, sizeof studio->leave_hash, "%s", hash ? hash : "");
    if (!studio->edited) { (void)leave_do(studio); return true; }
    studio->want_leave = true;
    studio->leave_focus = 0;
    return false;
}

/* The three answers, the safe one first: what each is called, what it does, its key. */
enum { LEAVE_SAVE, LEAVE_DISCARD, LEAVE_STAY, LEAVE_ANSWERS };

static NtResult leave_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    Studio *studio = (Studio *)state;
    const NkStory *s = nk_now();
    NkInk ink = nk_ink(paint, assigned);
    const int w = nk_w(&ink), h = nk_h(&ink);
    const bool quit = studio->leave_kind == LEAVE_QUIT;
    nk_hits_clear(&studio->leave_hits);
    nk_glass(&ink, 0, 0, w, h, s->ink, 0.6);
    const int sw = w - 6 < 72 ? w - 6 : 72, sh = 11 < h - 2 ? 11 : h - 2, sx = (w - sw) / 2, sy = (h - sh) / 2;
    nk_clear(&ink, sx, sy, sw, sh, s->deep);
    nk_hits_add(&studio->leave_hits, &ink, sx, sy, sw, sh, HIT_INSIDE, 0);
    const NkFrame frame = {.line = s->d, .line_to = s->b};
    nk_frame(&ink, sx, sy, sw, sh, &frame);
    nk_spaced(&ink, sx + 3, sy + 1, "UNSAVED CHANGES", s->bright);
    char line[160];
    snprintf(line, sizeof line, "%s has changes that are not saved.", studio->project.name[0] ? studio->project.name : "This screen");
    const NkType said = {.fg = s->bright, .max = sw - 6};
    nk_type(&ink, sx + 3, sy + 3, line, &said);
    const char *what = quit ? "Leaving the Studio now loses them."
                     : studio->leave_kind == LEAVE_SAMPLE ? "Opening a sample puts this screen away."
                     : studio->leave_kind == LEAVE_IMPORT ? "Importing a program puts this screen away."
                     : studio->leave_kind == LEAVE_RESTORE ? "Restoring an earlier version puts this one away."
                     : studio->leave_kind == LEAVE_SHARE ? "Sharing another screen opens it and puts this one away."
                     : "Opening another screen puts this one away.";
    const NkType plain = {.fg = s->text, .max = sw - 6};
    nk_type(&ink, sx + 3, sy + 4, what, &plain);
    const char *const names[LEAVE_ANSWERS] = {quit ? "save, then leave" : "save, then go on", quit ? "leave without saving" : "go on without saving", "stay"};
    const char *const does[LEAVE_ANSWERS] = {studio->file_given ? "writes the file first" : "keeps it in the library first", "the changes are lost", "back to the screen as it is"};
    const char *const keys[LEAVE_ANSWERS] = {"s", "d", "esc"};
    if (studio->leave_focus < 0) studio->leave_focus = 0;
    if (studio->leave_focus >= LEAVE_ANSWERS) studio->leave_focus = LEAVE_ANSWERS - 1;
    const int name_w = 23, key_w = 5;
    for (int i = 0; i < LEAVE_ANSWERS; ++i) {
        const int ry = sy + 6 + i;
        if (ry >= sy + sh - 1) break;
        const bool focus = i == studio->leave_focus;
        if (focus) nk_fill(&ink, sx + 1, ry, sw - 2, 1, nk_alpha(s->c, 0.9));
        nk_text(&ink, sx + 3, ry, names[i], focus ? s->ink : s->bright);
        const NkType note = {.fg = focus ? s->ink : s->text, .max = sw - 6 - name_w - key_w};
        nk_type(&ink, sx + 3 + name_w, ry, does[i], &note);
        nk_text(&ink, sx + sw - 2 - key_w, ry, keys[i], focus ? s->ink : s->text);
        nk_hits_add(&studio->leave_hits, &ink, sx + 1, ry, sw - 2, 1, HIT_OPTION, i);
    }
    return NT_RESULT_OK;
}

static NtResult leave_event(void *state, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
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
        if (event->data.key.modifiers & (NT_MOD_CONTROL | NT_MOD_ALT)) return NT_RESULT_OK;   /* Ctrl+Q again does not answer for the person */
        if (code == NT_KEY_ESCAPE) answer = LEAVE_STAY;
        else if (code == NT_KEY_UP) studio->leave_focus = (studio->leave_focus + LEAVE_ANSWERS - 1) % LEAVE_ANSWERS;
        else if (code == NT_KEY_DOWN || code == NT_KEY_TAB) studio->leave_focus = (studio->leave_focus + 1) % LEAVE_ANSWERS;
        else if (code == NT_KEY_ENTER) answer = studio->leave_focus;
        else if (code == 's') answer = LEAVE_SAVE;
        else if (code == 'd') answer = LEAVE_DISCARD;
    } else if (event->kind == NT_EVENT_POINTER_MOVE && positioned) {
        const NkHit *hit = nk_hits_at(&studio->leave_hits, at.x, at.y);
        if (hit && hit->id == HIT_OPTION) studio->leave_focus = hit->data;
    } else if (event->kind == NT_EVENT_POINTER_DOWN && positioned) {
        /* A click beside the sheet is not an answer: the question stays until one of the three is chosen. */
        const NkHit *hit = nk_hits_at(&studio->leave_hits, at.x, at.y);
        if (hit && hit->id == HIT_OPTION) answer = hit->data;
    }
    if (answer < 0) return NT_RESULT_OK;
    /* The sheet closes first (layers_frame removes it before anything else, it is the top layer), then the answer. */
    studio->close_leave = true;
    if (answer == LEAVE_STAY) { studio_status(studio, false, "Stayed. Nothing was put away; Ctrl+S saves."); return NT_RESULT_OK; }
    if (answer == LEAVE_SAVE) {
        const bool asked = studio->share_asked;
        if (!studio_save(studio)) return NT_RESULT_OK;        /* the status line says why; the screen stays as it is */
        /* A first save asks about the Gallery. Not now: that screen is being put away. It is asked at its next save. */
        if (studio->want_question) { studio->want_question = false; studio->share_asked = asked; }
    }
    (void)leave_do(studio);
    return NT_RESULT_OK;
}

static const NtComponentOps leave_ops = {.measure = fill_measure, .layout = no_layout, .paint = leave_paint, .event = leave_event};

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
    /* Each value tried on a copy of the screen: only what the component takes is offered. */
    memset(studio->picker_refused, 0, sizeof studio->picker_refused);
    for (int i = 0; i < n && i < 320 && (row->value_kind == FIELD_CHOICE || row->value_kind == FIELD_CALLBACK || row->value_kind == FIELD_NAMED) && row->special != SPECIAL_NEW; ++i) {
        char label[64], json[160];
        if (!picker_option(studio, row, i, label, sizeof label, json, sizeof json) || json[0] == '\001') continue;
        studio->picker_refused[i] = !form_accepts(studio, row, json, studio->picker_why[i], sizeof studio->picker_why[i]);
    }
    for (int i = 0; current && i < n; ++i) {
        char label[64], json[160];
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
    /* The question about unsaved changes lies over everything else: it is removed first and opened last. */
    if (studio->close_leave) {
        if (studio->leave_node.tree) pop(studio, &studio->leave_layer, &studio->leave_node);
        studio->close_leave = false;
    }
    /* The menu is removed before anything it asked for is opened: it is the top layer while it is open. */
    if (studio->close_menu) {
        if (studio->menu_node.tree) pop(studio, &studio->menu_layer, &studio->menu_node);
        studio->close_menu = false;
    }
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
    if (studio->close_packs) {
        if (studio->packs_node.tree) pop(studio, &studio->packs_layer, &studio->packs_node);
        studio->close_packs = false;
    }
    if (studio->want_packs) {
        studio->want_packs = false;
        if (!studio->packs_node.tree && !studio->options_node.tree && packs_load()) push(studio, &packs_ops, &studio->packs_layer, &studio->packs_node);
    }
    if (studio->close_samples) {
        if (studio->samples_node.tree) pop(studio, &studio->samples_layer, &studio->samples_node);
        studio->close_samples = false;
    }
    if (studio->close_import) {
        if (studio->import_node.tree) pop(studio, &studio->import_layer, &studio->import_node);
        studio->close_import = false;
    }
    if (studio->want_import) {
        studio->want_import = false;
        if (!studio->import_node.tree && !studio->options_node.tree) push(studio, &import_ops, &studio->import_layer, &studio->import_node);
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
    if (studio->want_menu) {
        studio->want_menu = false;
        if (!studio->menu_node.tree && !studio->options_node.tree) push(studio, &menu_ops, &studio->menu_layer, &studio->menu_node);
    }
    if (studio->want_leave) {
        studio->want_leave = false;
        if (!studio->leave_node.tree) push(studio, &leave_ops, &studio->leave_layer, &studio->leave_node);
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
