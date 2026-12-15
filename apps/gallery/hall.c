/* The hall: the room the exhibits hang in.
 *
 * Every exhibit is running. The one in front of you is drawn cell for cell;
 * the ones to either side are soft miniatures of their live frames, falling
 * out of focus with distance. Walking pulls focus; stepping in grows the
 * frame until the piece is the whole window and takes your input. */
#include "gallery.h"
#include "side.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HIT_CARD = 1, HIT_LANG };
enum { SIDE_US = 66000 };       /* a piece beside the one in front moves no more often than this */

typedef struct Hall {
    Gallery *gallery;
    NkHits hits;
    bool pointer_in;
    NkSpring light_x, light_y;
    NkSpring focus;             /* which exhibit is in front, as a position along the wall */
    NkSpring zoom;              /* 0 in the hall, 1 inside the piece */
    NkSpring sheet;             /* the sheet of source code */
    int target, language, scroll;
    bool inside, sheet_open;
    NtTimeUs focus_changed, entered;
    unsigned tick;
    size_t side;                /* the piece whose turn on the second thread is next */
} Hall;

static NtResult hall_measure(const void *state, NtMeasureContext *context, NtConstraints constraints, NtCellSize *preferred)
{
    (void)state; (void)context;
    *preferred = (NtCellSize){constraints.columns.bounded ? constraints.columns.max : 132,
                              constraints.rows.bounded ? constraints.rows.max : 40};
    return NT_RESULT_OK;
}

static NtResult hall_layout(const void *state, NtLayoutContext *context, NtCellSize assigned)
{
    (void)state; (void)context; (void)assigned;
    return NT_RESULT_OK;
}

/* ---- geometry -------------------------------------------------------- */

typedef struct Card { int x, y, w, h; double scale, away; } Card;

static void card_size(int w, int h, int *cw, int *ch)
{
    *ch = h - 15;
    if (*ch > 34) *ch = 34;
    if (*ch < 10) *ch = 10;
    /* Wide enough to read, narrow enough that a neighbour shows whole on each side. */
    *cw = (w - 14) / 2;
    if (*cw < 64) *cw = w - 10 < 64 ? w - 10 : 64;
    if (*cw > *ch * 7 / 2) *cw = *ch * 7 / 2;
    *cw &= ~1;
}

static double lerp(double a, double b, double t) { return a + (b - a) * t; }

/* Where the exhibit at signed distance d from the focus hangs. */
static Card card_at(double d, int w, int h, double zoom)
{
    int cw, ch;
    card_size(w, h, &cw, &ch);
    const double a = fabs(d);
    double scale, reach;
    const double p1 = cw * 0.5 + 4 + cw * 0.25, p2 = p1 + cw * 0.25 + 3 + cw * 0.17, p3 = p2 + cw * 0.17 + 2 + cw * 0.13;
    if (a <= 1.0) { scale = lerp(1.0, 0.5, a); reach = lerp(0.0, p1, a); }
    else if (a <= 2.0) { scale = lerp(0.5, 0.34, a - 1.0); reach = lerp(p1, p2, a - 1.0); }
    else { scale = lerp(0.34, 0.26, nk_clamp(a - 2.0, 0.0, 1.0)); reach = lerp(p2, p3, a - 2.0); }
    /* Stepping in pushes the neighbours out of the room. */
    reach += zoom * w * 0.6 * (a > 0.02 ? 1.0 : 0.0);
    const double top = 3.0 + (h - 14 - ch) / 2.0;
    Card card;
    card.scale = scale;
    card.away = a;
    card.w = (int)(cw * scale + 0.5);
    card.h = (int)(ch * scale + 0.5);
    card.x = (int)floor(w / 2.0 + (d < 0 ? -reach : reach) - card.w / 2.0 + 0.5);
    card.y = (int)floor(top + (ch - card.h) / 2.0 + a * 0.7 + 0.5);
    if (a < 0.02 && zoom > 0.0) {
        /* The piece in front grows to the window. */
        const double z = nk_smooth(zoom);
        card.x = (int)floor(lerp(card.x, -1, z) + 0.5);
        card.y = (int)floor(lerp(card.y, -1, z) + 0.5);
        card.w = (int)floor(lerp(card.w, w + 2, z) + 0.5);
        card.h = (int)floor(lerp(card.h, h + 2, z) + 0.5);
    }
    return card;
}

/* ---- painting -------------------------------------------------------- */

static void chip(const NkInk *ink, int *x, int y, const char *text, NtRgba fg, NtRgba bg)
{
    const int n = nk_measure(text, 0);
    nk_fill(ink, *x, y, n + 2, 1, bg);
    nk_text(ink, *x + 1, y, text, fg);
    *x += n + 3;
}

static void paint_card(Hall *hall, const NkInk *ink, int index, double d, int w, int h, double zoom)
{
    const NkStory *s = nk_now();
    Exhibit *exhibit = &hall->gallery->exhibits[index];
    const Card card = card_at(d, w, h, zoom);
    if (card.x >= w || card.x + card.w <= 0 || card.w < 6 || card.h < 3) return;
    const bool front = card.away < 0.02;
    const double fade_out = front ? 0.0 : nk_clamp(zoom * 1.4, 0.0, 1.0);
    if (fade_out >= 1.0) return;

    /* A shadow under the card lifts it off the wall. */
    if (!front || zoom < 0.5) nk_glass(ink, card.x + 1, card.y + card.h, card.w, 1, nk_shift(s->ink, -0.03), 0.45 * (1.0 - fade_out));

    const int ix = card.x + 1, iy = card.y + 1, iw = card.w - 2, ih = card.h - 2;
    const NtFrame *const shown = exhibit_shown(exhibit);
    const bool failed = !exhibit->away && exhibit->failed;
    if (failed || !shown) {
        nk_glass(ink, card.x, card.y, card.w, card.h, s->deep, 0.8);
        const NkType type = {.fg = s->bad, .max = iw - 2, .align = NK_CENTER};
        nk_type(ink, ix + 1, iy + ih / 2, failed ? exhibit->error : "opening", &type);
    } else {
        const double sharp = nk_clamp(1.0 - card.away / 0.3, 0.0, 1.0);
        const double veil = nk_clamp(0.16 + 0.22 * card.away, 0.0, 0.7) + fade_out * 0.6;
        /* The piece is opaque: nothing of the sky's own glyphs may show through it. */
        if (sharp < 1.0) nk_thumb(ink, ix, iy, iw, ih, shown, s->ink, nk_clamp(veil, 0.0, 1.0));
        else nk_clear(ink, ix, iy, iw, ih, s->ink);
        if (sharp > 0.0) nk_blit(ink, ix, iy, iw, ih, shown, sharp);
    }
    if (front && zoom >= 1.0) return;

    const double lit = nk_clamp(1.0 - card.away, 0.0, 1.0) * (1.0 - zoom);
    const NkFrame frame = {
        .line = nk_mix(s->line, s->ink, nk_clamp(card.away * 0.35 + fade_out, 0.0, 0.9)),
        .line_to = nk_mix(nk_mix(s->line, s->b, 0.55 * lit), s->ink, fade_out),
        .sheen = nk_alpha(s->bright, 0.85 * lit), .sheen_at = ink->t * 0.06, .sheen_width = 0.09};
    nk_frame(ink, card.x, card.y, card.w, card.h, &frame);
    if (zoom < 0.05) nk_hits_add(&hall->hits, ink, card.x, card.y, card.w, card.h, HIT_CARD, index);
}

static void paint_sheet(Hall *hall, const NkInk *ink, int w, int h, double open)
{
    const NkStory *s = nk_now();
    const ExhibitSpec *spec = hall->gallery->exhibits[hall->target].spec;
    const int sheet_h = h - 6, sy = h - (int)(sheet_h * nk_smooth(open) + 0.5);
    const int sx = 6, sw = w - 12;
    if (sy >= h) return;
    nk_glass(ink, sx, sy, sw, h - sy, s->deep, 0.93);
    const NkFrame frame = {.line = s->line, .line_to = nk_mix(s->line, s->c, 0.5), .sheen = nk_alpha(s->bright, 0.7), .sheen_at = ink->t * 0.05};
    nk_frame(ink, sx, sy, sw, h - sy + 1, &frame);
    int x = sx + 3;
    x += nk_spaced(ink, x, sy + 1, "SOURCE CODE", s->dim) + 3;
    for (int i = 0; i < LANG_COUNT; ++i) {
        const bool on = i == hall->language, has = spec->code[i] != NULL;
        const int start = x;
        chip(ink, &x, sy + 1, language_names[i], on ? s->ink : has ? s->text : s->faint, on ? s->c : nk_alpha(s->raised, 0.9));
        nk_hits_add(&hall->hits, ink, start, sy + 1, x - start - 1, 1, HIT_LANG, i);
    }
    const char *note = "one screen \xc2\xb7 the code that supplies its data, in six languages";
    if (sx + sw - 3 - nk_measure(note, 0) > x + 2) nk_text(ink, sx + sw - 3 - nk_measure(note, 0), sy + 1, note, s->dim);
    const char *code = spec->code[hall->language];
    if (!code) {
        const NkType type = {.fg = s->dim, .max = sw - 6, .align = NK_CENTER};
        nk_type(ink, sx + 3, sy + 5, "This piece has no code in this language yet.", &type);
        return;
    }
    int line_number = 0, row = sy + 3;
    for (const char *p = code; *p && row < h - 1;) {
        const char *end = strchr(p, '\n');
        const size_t n = end ? (size_t)(end - p) : strlen(p);
        if (line_number >= hall->scroll) {
            nk_textf(ink, sx + 2, row, s->faint, "%3d", line_number + 1);
            nk_code(ink, sx + 7, row, p, n, sw - 10);
            ++row;
        }
        ++line_number;
        p += n + (end ? 1 : 0);
    }
}

static NtResult hall_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    Hall *hall = (Hall *)state;
    Gallery *gallery = hall->gallery;
    const NkStory *s = nk_now();
    NkInk ink = nk_ink(paint, assigned);
    const int w = nk_w(&ink), h = nk_h(&ink);
    const double focus = nk_spring_at(&hall->focus, ink.now), zoom = nk_clamp(nk_spring_at(&hall->zoom, ink.now), 0.0, 1.0);
    const double chrome = 1.0 - nk_clamp(zoom * 2.0, 0.0, 1.0);
    nk_hits_clear(&hall->hits);

    if (hall->pointer_in && zoom < 1.0)
        nk_glow(&ink, nk_spring_at(&hall->light_x, ink.now), nk_spring_at(&hall->light_y, ink.now), 30.0,
                nk_mix(s->b, s->bright, 0.3), 0.20 * chrome);

    /* Farthest first, the one in front last. */
    const int count = (int)gallery->count;
    for (int pass = 3; pass >= 0; --pass)
        for (int i = 0; i < count; ++i) {
            const double d = (double)i - focus;
            if (fabs(d) > 3.4) continue;
            int ring = (int)floor(fabs(d) + 0.5);
            if (ring > 3) ring = 3;
            if (ring == pass) paint_card(hall, &ink, i, fabs(d) < 0.02 ? 0.0 : d, w, h, zoom);
        }

    if (chrome > 0.0) {
        const NtRgba ink_bg = s->ink;
#define FADE(color) nk_mix(ink_bg, (color), chrome)
        const NkType mark = {.fg = FADE(s->c), .fg_to = FADE(s->b), .gradient = true, .spacing = 1};
        int x = 3 + nk_type(&ink, 3, 1, "NOCTURNE", &mark);
        x += nk_text(&ink, x + 2, 1, "/", FADE(s->faint)) + 4;
        const NkType sub = {.fg = FADE(s->text), .spacing = 1};
        nk_type(&ink, x, 1, "GALLERY", &sub);
        char right[96];
        snprintf(right, sizeof right, "%02d / %02d  \xc2\xb7  %s", hall->target + 1, count, s->name);
        nk_text(&ink, w - 3 - nk_measure(right, 0), 1, right, FADE(s->dim));

        /* The title and the lines under the piece in front. */
        const ExhibitSpec *spec = gallery->exhibits[hall->target].spec;
        const Card front = card_at(0.0, w, h, 0.0);
        const int py = front.y + front.h + 2;
        const double arrive = nk_clamp((double)(ink.now - hall->focus_changed) / 550000.0, 0.0, 1.0);
        const NkType title = {.fg = FADE(s->bright), .fg_to = FADE(nk_mix(s->bright, s->b, 0.6)), .gradient = true, .spacing = 1,
                              .max = w - 8, .align = NK_CENTER, .reveal = arrive, .reveal_on = arrive < 1.0};
        nk_type(&ink, 4, py, spec->title, &title);
        const NkType line = {.fg = nk_mix(ink_bg, s->text, chrome * nk_smooth(arrive)), .max = w - 8, .align = NK_CENTER};
        nk_type(&ink, 4, py + 2, spec->line, &line);
        const NkType medium = {.fg = nk_mix(ink_bg, s->dim, chrome * nk_smooth(arrive)), .max = w - 8, .align = NK_CENTER};
        nk_type(&ink, 4, py + 3, spec->medium, &medium);

        /* Position along the wall. */
        const int dots_x = (w - (count * 2 - 1)) / 2;
        for (int i = 0; i < count; ++i) {
            const double near = nk_clamp(1.0 - fabs((double)i - focus), 0.0, 1.0);
            nk_glyph(&ink, dots_x + i * 2, py + 5, near > 0.5 ? "\xe2\x97\x8f" : "\xc2\xb7", FADE(nk_mix(s->faint, s->c, near)), (NtRgba){0, 0, 0, 0});
        }

        const char *hint = hall->sheet_open ? "\xe2\x86\x90 \xe2\x86\x92 language    \xe2\x86\x91 \xe2\x86\x93 scroll    c close"
                                            : "\xe2\x86\x90 \xe2\x86\x92 walk    enter step in    c source    1-8 palette  0 own colours    q leave";
        nk_text(&ink, (w - nk_measure(hint, 0)) / 2, h - 2, hint, FADE(s->dim));
#undef FADE
    } else if (hall->inside && ink.now - hall->entered < 2600000) {
        const double late = ink.now - hall->entered > 1600000 ? (double)(ink.now - hall->entered - 1600000) / 1000000.0 : 0.0;
        const double a = 1.0 - nk_clamp(late, 0.0, 1.0);
        const char *hint = " esc  back to the hall ";
        const int n = nk_measure(hint, 0);
        nk_glass(&ink, w - n - 3, 1, n, 1, s->raised, 0.85 * a);
        nk_text(&ink, w - n - 3, 1, hint, nk_alpha(s->text, a));
    }

    const double sheet = nk_spring_at(&hall->sheet, ink.now);
    if (sheet > 0.01) paint_sheet(hall, &ink, w, h, sheet);
    return NT_RESULT_OK;
}

/* ---- input ----------------------------------------------------------- */

static void walk_to(Hall *hall, int index, NtTimeUs now)
{
    const int count = (int)hall->gallery->count;
    if (index < 0) index = 0;
    if (index >= count) index = count - 1;
    if (index == hall->target) return;
    hall->target = index;
    hall->focus_changed = now;
    hall->scroll = 0;
    nk_spring_to(&hall->focus, index, now);
    nk_story_set(hall->gallery->palette >= 0 ? hall->gallery->palette : hall->gallery->exhibits[index].spec->story, now);
    nk_sky_turn(hall->gallery->sky, index * 7.0, 0.0, now);
}

static void step(Hall *hall, bool in, NtTimeUs now)
{
    hall->inside = in;
    hall->entered = now;
    nk_spring_to(&hall->zoom, in ? 1.0 : 0.0, now);
    nk_sky_energy(hall->gallery->sky, in ? 0.35 : 1.0, now);
}

static void toggle_sheet(Hall *hall, NtTimeUs now)
{
    hall->sheet_open = !hall->sheet_open;
    nk_spring_to(&hall->sheet, hall->sheet_open ? 1.0 : 0.0, now);
}

/* True when the exhibit consumed the event. */
static bool forward(Hall *hall, const NtEvent *event, const NtCellPoint *local)
{
    Exhibit *exhibit = &hall->gallery->exhibits[hall->target];
    side_take(exhibit);
    NtEvent copy = *event;
    if (local) {
        if (event->kind == NT_EVENT_WHEEL) copy.data.wheel.position = *local;
        else if (event->kind == NT_EVENT_POINTER_DOWN || event->kind == NT_EVENT_POINTER_MOVE || event->kind == NT_EVENT_POINTER_UP)
            copy.data.pointer.position = *local;
    }
    return exhibit_dispatch(exhibit, &copy);
}

static NtResult hall_event(void *state, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    Hall *hall = state;
    if (nt_event_phase(context) != NT_EVENT_TARGET) return NT_RESULT_OK;
    const NtTimeUs now = hall->gallery->now;
    reply->invalidate = NT_INVALIDATE_PAINT;
    NtCellPoint at = {0, 0};
    const bool positioned = nt_event_local_position(context, &at);

    if (hall->inside) {
        if (event->kind == NT_EVENT_KEY && event->data.key.state != NT_KEY_RELEASE && event->data.key.key == NT_KEY_ESCAPE) {
            Exhibit *exhibit = &hall->gallery->exhibits[hall->target];
            side_take(exhibit);
            if (!exhibit->spec->back || !exhibit->spec->back(exhibit)) step(hall, false, now);
            reply->consume = true;
            return NT_RESULT_OK;
        }
        if (event->kind == NT_EVENT_KEY && (event->data.key.modifiers & NT_MOD_CONTROL) && (event->data.key.key == 'q' || event->data.key.key == 'c')) {
            nk_app_quit();
            return NT_RESULT_OK;
        }
        const bool used = forward(hall, event, positioned ? &at : NULL);
        if (event->kind == NT_EVENT_POINTER_DOWN) reply->capture = NT_CAPTURE_TAKE;
        if (event->kind == NT_EVENT_POINTER_UP) reply->capture = NT_CAPTURE_RELEASE;
        /* A typing key the exhibit did not use stays unconsumed, so its text follows and is forwarded too. */
        reply->consume = used || !nk_key_types(event);
        return NT_RESULT_OK;
    }

    switch (event->kind) {
    case NT_EVENT_KEY: {
        if (event->data.key.state == NT_KEY_RELEASE) break;
        const uint32_t key = event->data.key.key;
        if (key == 'q' || (key == 'c' && (event->data.key.modifiers & NT_MOD_CONTROL))) nk_app_quit();
        else if (hall->sheet_open && (key == NT_KEY_LEFT || key == 'h')) { hall->language = (hall->language + LANG_COUNT - 1) % LANG_COUNT; hall->scroll = 0; }
        else if (hall->sheet_open && (key == NT_KEY_RIGHT || key == 'l')) { hall->language = (hall->language + 1) % LANG_COUNT; hall->scroll = 0; }
        else if (hall->sheet_open && (key == NT_KEY_DOWN || key == 'j')) hall->scroll += 3;
        else if (hall->sheet_open && (key == NT_KEY_UP || key == 'k')) hall->scroll = hall->scroll > 3 ? hall->scroll - 3 : 0;
        else if (hall->sheet_open && key == NT_KEY_ESCAPE) toggle_sheet(hall, now);
        else if (key == NT_KEY_LEFT || key == 'h') walk_to(hall, hall->target - 1, now);
        else if (key == NT_KEY_RIGHT || key == 'l') walk_to(hall, hall->target + 1, now);
        else if (key == NT_KEY_HOME) walk_to(hall, 0, now);
        else if (key == NT_KEY_END) walk_to(hall, (int)hall->gallery->count - 1, now);
        else if (key == NT_KEY_ENTER || key == ' ') { if (hall->sheet_open) toggle_sheet(hall, now); step(hall, true, now); }
        else if (key == 'c') toggle_sheet(hall, now);
        else if (key >= '1' && key <= '0' + NK_STORY_COUNT) hall_palette(hall->gallery, (int)key - '1', now);
        else if (key == '0') hall_palette(hall->gallery, -1, now);
        reply->consume = true;
        break;
    }
    case NT_EVENT_WHEEL:
        if (hall->sheet_open) { hall->scroll += event->data.wheel.dy * 2; if (hall->scroll < 0) hall->scroll = 0; }
        else walk_to(hall, hall->target + (event->data.wheel.dy > 0 || event->data.wheel.dx > 0 ? 1 : -1), now);
        reply->consume = true;
        break;
    case NT_EVENT_POINTER_DOWN:
    case NT_EVENT_POINTER_MOVE:
        if (event->kind == NT_EVENT_POINTER_DOWN) {
            const NkHit *hit = positioned ? nk_hits_at(&hall->hits, at.x, at.y) : NULL;
            if (hit && hit->id == HIT_LANG) { hall->language = hit->data; hall->scroll = 0; }
            else if (hit && hit->id == HIT_CARD && !hall->sheet_open) {
                if (hit->data == hall->target) step(hall, true, now);
                else walk_to(hall, hit->data, now);
            }
        }
        if (positioned) {
            if (!hall->pointer_in) {
                nk_spring_set(&hall->light_x, at.x + 0.5, 0.09, now);
                nk_spring_set(&hall->light_y, at.y + 0.5, 0.09, now);
            }
            hall->pointer_in = true;
            nk_spring_to(&hall->light_x, at.x + 0.5, now);
            nk_spring_to(&hall->light_y, at.y + 0.5, now);
            const double w = hall->gallery->size.columns ? (double)hall->gallery->size.columns : 1.0;
            const double h = hall->gallery->size.rows ? (double)hall->gallery->size.rows : 1.0;
            nk_sky_turn(hall->gallery->sky, hall->target * 7.0 + (at.x / w - 0.5) * 6.0, (at.y / h - 0.5) * -3.0, now);
        }
        reply->consume = true;
        break;
    default: break;
    }
    return NT_RESULT_OK;
}

static void hall_dispose(void *state) { free(state); }

static const NtComponentOps hall_ops = {.measure = hall_measure, .layout = hall_layout, .paint = hall_paint,
                                        .event = hall_event, .dispose = hall_dispose};

bool hall_mount(Gallery *gallery, NtNodeId parent)
{
    Hall *hall = calloc(1, sizeof *hall);
    if (!hall) return false;
    hall->gallery = gallery;
    gallery->hall_state = hall;
    nk_spring_set(&hall->focus, 0.0, 0.16, 0);
    nk_spring_set(&hall->zoom, 0.0, 0.13, 0);
    nk_spring_set(&hall->sheet, 0.0, 0.10, 0);
    if (gallery->count) nk_story_set(gallery->palette >= 0 ? gallery->palette : gallery->exhibits[0].spec->story, 0);
    return nt_tree_mount(gallery->tree, parent, &hall_ops, hall, (NtMountOptions){true, true, true}, &gallery->hall) == NT_RESULT_OK;
}

void hall_goto(Gallery *gallery, int index, bool inside, NtTimeUs now)
{
    Hall *hall = gallery->hall_state;
    walk_to(hall, index, now);
    if (inside) step(hall, true, now);
}

void hall_palette(Gallery *gallery, int palette, NtTimeUs now)
{
    Hall *hall = gallery->hall_state;
    gallery->palette = palette >= 0 && palette < NK_STORY_COUNT ? palette : -1;
    side_take(NULL);
    for (size_t i = 0; i < gallery->count; ++i)
        (void)exhibit_recolor(&gallery->exhibits[i], gallery->palette >= 0 ? gallery->palette : gallery->exhibits[i].spec->story);
    if (hall && gallery->count) nk_story_set(gallery->palette >= 0 ? gallery->palette : gallery->exhibits[hall->target].spec->story, now);
}

void hall_update(Gallery *gallery, NtTimeUs now, NtCellSize size)
{
    Hall *hall = gallery->hall_state;
    const double focus = nk_spring_at(&hall->focus, now), zoom = nk_clamp(nk_spring_at(&hall->zoom, now), 0.0, 1.0);
    const int w = (int)size.columns, h = (int)size.rows;
    ++hall->tick;
    /* The piece in front runs every frame. The rest take turns on a second thread, so that none of them holds the picture
     * up; a script, whose pictures must not depend on how fast the machine is, and a web page have them here in turn. */
    const bool aside = !nk_app_headless() && side_there();
    bool room = aside && side_free();
    const size_t first = hall->side;
    for (size_t k = 0; k < gallery->count; ++k) {
        const size_t i = (first + k) % gallery->count;
        Exhibit *const exhibit = &gallery->exhibits[i];
        const double d = (double)i - focus;
        if (fabs(d) > 3.4) continue;
        const bool front = (int)i == hall->target;
        const Card card = card_at(0.0, w, h, front ? zoom : 0.0);
        const NtCellSize inner = {(uint32_t)(card.w > 10 ? card.w - 2 : 8), (uint32_t)(card.h > 6 ? card.h - 2 : 4)};
        if (front) side_take(exhibit);
        else if (exhibit->away) continue;
        else if (exhibit->frame && aside) {
            if (!room || now - exhibit->moved < SIDE_US) continue;
            exhibit->card = true;
            exhibit->moved = now;
            room = !side_give(exhibit, now, inner);
            hall->side = i + 1;
            continue;
        } else if (exhibit->frame && (hall->tick + i) % 4) continue;
        exhibit->visited = front && hall->inside;
        exhibit->card = !exhibit->visited;
        exhibit->moved = now;
        exhibit_advance(exhibit, now, inner);
    }
}
