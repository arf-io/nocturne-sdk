/* Nocturne Front: the first thing a visitor sees.
 *
 * A wordmark drawn stroke by stroke in braille, a line about what the SDK
 * is, and a row of exhibits that are running, not pictured. It is the top
 * of the project's web page (site/), where the page hosts this program
 * compiled to WebAssembly, and it is an ordinary terminal program too:
 *
 *   nocturne-front
 *
 * Doors (gallery, studio, docs, source) ask the host to open an address;
 * a terminal has nowhere to go, so there they only light up. */
#include "exhibit.h"
#include "nk.h"
#include "nk_sky.h"

#include <nocturne/text_effect.h>
#include <nocturne/text_layout.h>
#include <nocturne/text_transition.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PI 3.14159265358979323846

enum { HIT_DOOR = 1, HIT_PANE };
enum { MAX_PANES = 3, PANE_W = 64, PANE_H = 20 };

typedef struct Door { const char *label, *url; uint32_t key; } Door;
static const Door doors[] = {
    {"gallery", "gallery/", 'g'},
    {"studio", "studio/", 's'},
    {"docs", "docs/", 'd'},
    {"source", "https://github.com/arf-io/nocturne-sdk", 'o'},
};
enum { DOOR_COUNT = sizeof doors / sizeof doors[0] };

/* A line that keeps changing: what is in the SDK, each statement arriving
 * by one of the SDK's stock text transitions and leaving by the same one.
 * These six keep to their own row, so the lines above stay readable. */
typedef struct Notice { const char *transition, *text; } Notice;
static const Notice notices[] = {
    {"departure-board", "36 text transitions, each one a name in the SDK"},
    {"curtain-type", "43 window transitions and 15 window backgrounds"},
    {"cipher-resolve", "28 kinds of weather, 6 skies and 2 starfields"},
    {"iris-type", "16 prompt materials and 24 pattern materials"},
    {"weft-left", "every one chosen by name, from C or from a scene document"},
    {"static-resolve", "and every formula inside them can be replaced"},
};
enum { NOTICE_COUNT = sizeof notices / sizeof notices[0] };
static const NtTimeUs NOTICE_FIRST_US = 4600000, NOTICE_TURN_US = 7200000, NOTICE_LEAVE_US = 5400000;

typedef struct Front {
    NtTextLayout *notice_layout;
    NtTextTransition *notice_show, *notice_hide;
    int notice_index, notice_x, notice_y, notice_w;
    NtTree *tree;
    NtNodeId node;
    NkSky *sky;
    NtTimeUs now;
    NtCellSize size;
    NkHits hits;
    NkDots dots;
    bool pointer_in;
    NkSpring light_x, light_y;
    int hover_id, hover_data;
    NkSpring lift[MAX_PANES], door_glow[DOOR_COUNT];
    Exhibit exhibits[MAX_PANES];
    int exhibit_total, panes;
} Front;

/* ---- the wordmark ---------------------------------------------------- */

/* A letter is a pen path in a unit box, y downward: segments in the order
 * a hand would draw them. */
typedef struct Segment { double x0, y0, x1, y1; } Segment;
typedef struct Path { Segment s[40]; int n; double length; } Path;

static void line(Path *p, double x0, double y0, double x1, double y1)
{
    if (p->n < 40) p->s[p->n++] = (Segment){x0, y0, x1, y1};
}

/* An elliptical arc; angles in degrees, counter-clockwise from the right. */
static void arc(Path *p, double cx, double cy, double rx, double ry, double from, double to, int steps)
{
    double px = cx + rx * cos(from * PI / 180.0), py = cy - ry * sin(from * PI / 180.0);
    for (int i = 1; i <= steps; ++i) {
        const double a = (from + (to - from) * i / steps) * PI / 180.0;
        const double x = cx + rx * cos(a), y = cy - ry * sin(a);
        line(p, px, py, x, y);
        px = x; py = y;
    }
}

static Path letter(char c)
{
    Path p = {0};
    switch (c) {
    case 'N': line(&p, 0, 1, 0, 0); line(&p, 0, 0, 1, 1); line(&p, 1, 1, 1, 0); break;
    case 'O': arc(&p, 0.5, 0.5, 0.5, 0.5, 90, 450, 20); break;
    case 'C': arc(&p, 0.5, 0.5, 0.5, 0.5, 42, 318, 16); break;
    case 'T': line(&p, 0, 0, 1, 0); line(&p, 0.5, 0, 0.5, 1); break;
    case 'U': line(&p, 0, 0, 0, 0.55); arc(&p, 0.5, 0.55, 0.5, 0.45, 180, 360, 10); line(&p, 1, 0.55, 1, 0); break;
    case 'R': line(&p, 0, 1, 0, 0); line(&p, 0, 0, 0.56, 0); arc(&p, 0.56, 0.25, 0.44, 0.25, 90, -90, 8);
              line(&p, 0.56, 0.5, 0, 0.5); line(&p, 0.48, 0.5, 1, 1); break;
    case 'E': line(&p, 1, 0, 0, 0); line(&p, 0, 0, 0, 1); line(&p, 0, 1, 1, 1); line(&p, 0, 0.5, 0.78, 0.5); break;
    default: break;
    }
    return p;
}

/* Draw the word into the dot grid. progress is seconds since the pen went
 * down; each letter starts a beat after the one before it. Returns how many
 * pen tips are still moving and where they are (in dots). */
static int wordmark(Front *front, const char *word, int dots_w, int dots_h, double progress, bool still,
                    double tips[][2], double t)
{
    const NkStory *s = nk_now();
    const int count = (int)strlen(word);
    /* count letters and count - 1 gaps of 0.42 of a letter fill the width. */
    const double lw = dots_w / (count + (count - 1) * 0.42), gap = lw * 0.42, lh = dots_h - 1;
    const int pen = lw >= 15 ? 2 : 1;
    int moving = 0;
    /* A slow light crossing the finished word. */
    const double sweep = fmod(t * 0.11, 1.6) - 0.3;
    for (int i = 0; i < count; ++i) {
        Path p = letter(word[i]);
        const double ox = i * (lw + gap), w = lw - pen, h = lh - pen;
        double total = 0;
        for (int k = 0; k < p.n; ++k)
            total += hypot((p.s[k].x1 - p.s[k].x0) * w, (p.s[k].y1 - p.s[k].y0) * h);
        const double drawn = still ? 1.0 : nk_smooth(nk_clamp((progress - i * 0.14) / 1.15, 0.0, 1.0));
        double budget = total * drawn, tip_x = 0, tip_y = 0;
        for (int k = 0; k < p.n && budget > 0; ++k) {
            const double x0 = ox + p.s[k].x0 * w, y0 = p.s[k].y0 * h, x1 = ox + p.s[k].x1 * w, y1 = p.s[k].y1 * h;
            const double length = hypot(x1 - x0, y1 - y0), part = length <= budget ? 1.0 : budget / length;
            const int pieces = (int)(length * part / 2.0) + 1;
            for (int j = 0; j < pieces; ++j) {
                const double a = part * j / pieces, b = part * (j + 1) / pieces;
                const double ax = x0 + (x1 - x0) * a, ay = y0 + (y1 - y0) * a, bx = x0 + (x1 - x0) * b, by = y0 + (y1 - y0) * b;
                const double across = (ax + bx) * 0.5 / dots_w;
                NtRgba color = nk_mix(s->c, s->b, nk_clamp(across * 1.15 - 0.05, 0.0, 1.0));
                const double light = 1.0 - nk_clamp(fabs(across - sweep) / 0.14, 0.0, 1.0);
                color = nk_mix(color, s->bright, still ? 0.15 : 0.15 + 0.7 * nk_smooth(light));
                for (int py = 0; py < pen; ++py)
                    for (int px = 0; px < pen; ++px) nk_dots_line(&front->dots, ax + px, ay + py, bx + px, by + py, color);
            }
            tip_x = x0 + (x1 - x0) * part; tip_y = y0 + (y1 - y0) * part;
            budget -= length;
        }
        if (drawn > 0.0 && drawn < 1.0 && moving < 8) { tips[moving][0] = tip_x; tips[moving][1] = tip_y; ++moving; }
    }
    return moving;
}

/* ---- the changing line ------------------------------------------------ */

static void notice_free(Front *front)
{
    nt_text_transition_destroy(front->notice_show);
    nt_text_transition_destroy(front->notice_hide);
    nt_text_layout_destroy(front->notice_layout);
    front->notice_show = front->notice_hide = NULL;
    front->notice_layout = NULL;
    front->notice_index = -1;
}

/* The statement of the moment at row y, centred, and under it the name of
 * the transition that is carrying it. A failure leaves the row empty: the
 * line is decoration, the page is not. */
static void notice(Front *front, NkInk *ink, int w, int h, int y)
{
    const NkStory *s = nk_now();
    if (ink->now < NOTICE_FIRST_US || y + 1 >= h - 2) return;
    const NtTimeUs since = ink->now - NOTICE_FIRST_US, local = since % NOTICE_TURN_US;
    const int index = ink->still ? 0 : (int)(since / NOTICE_TURN_US % NOTICE_COUNT);
    const Notice *n = &notices[index];
    const NtByteView text = {n->text, strlen(n->text)};
    const int columns = nk_measure(n->text, 0), x = (w - columns) / 2;
    if (x < 2) return;
    if (index != front->notice_index || x != front->notice_x || y != front->notice_y || w != front->notice_w) {
        notice_free(front);
        const NtTextLayoutOptions lo = {
            .width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO},
            .bounds = {.columns = {.min = 0, .max = (uint32_t)columns, .bounded = true}, .rows = {.min = 0, .max = 1, .bounded = true}},
            .wrap = NT_WRAP_CLUSTER, .tab_stop = 8};
        NtTextTransitionOptions o = {.position = {ink->ox + x, ink->oy + y}, .width = (uint32_t)columns,
                                     .screen = {(uint32_t)w, (uint32_t)h}, .ink = s->bright};
        if (nt_text_layout_create_borrowed(NULL, text, &lo, &front->notice_layout) != NT_RESULT_OK ||
            nt_text_transition_create(NULL, n->transition, 2030u + (uint32_t)index, text, &o, &front->notice_show) != NT_RESULT_OK) {
            notice_free(front);
            return;
        }
        o.hide = true;
        if (nt_text_transition_create(NULL, n->transition, 2030u + (uint32_t)index, text, &o, &front->notice_hide) != NT_RESULT_OK) {
            notice_free(front);
            return;
        }
        front->notice_index = index; front->notice_x = x; front->notice_y = y; front->notice_w = w;
    }
    const bool leaving = !ink->still && local >= NOTICE_LEAVE_US;
    NtTextEffect effect;
    if (nt_text_transition_effect(leaving ? front->notice_hide : front->notice_show, &effect) != NT_RESULT_OK) return;
    const NtTextPaintOptions paint = {.base = {.color = {.foreground = s->bright, .background = {0}}},
                                      .elapsed_us = leaving ? local - NOTICE_LEAVE_US : local,
                                      .motion = ink->still ? NT_MOTION_REDUCED : NT_MOTION_FULL};
    (void)nt_paint_text_effect(ink->paint, (NtCellPoint){ink->ox + x, ink->oy + y}, front->notice_layout, &paint, &effect);
    if (ink->still) return;
    /* The caption fades with the turn: up as the line arrives, down as it leaves. */
    const double turn = (double)local / 1e6, shown = nk_smooth(nk_clamp(turn / 0.8, 0.0, 1.0)) *
                        (1.0 - nk_smooth(nk_clamp((turn - (double)NOTICE_LEAVE_US / 1e6) / 0.9, 0.0, 1.0)));
    char caption[64];
    snprintf(caption, sizeof caption, "text transition: %s", n->transition);
    nk_text(ink, (w - nk_measure(caption, 0)) / 2, y + 1, caption, nk_alpha(s->dim, shown));
}

/* ---- layout ---------------------------------------------------------- */

typedef struct Layout {
    int w, h;
    int mark_x, mark_y, mark_w, mark_h;     /* the wordmark, in cells */
    int line_y;
    int panes, per_row, pane_w, pane_h, pane_y, pane_gap;
} Layout;

static Layout layout(int w, int h, int available)
{
    Layout l = {.w = w, .h = h};
    l.mark_w = w - 16;
    if (l.mark_w > 132) l.mark_w = 132;
    if (l.mark_w < 24) l.mark_w = w - 4;
    l.mark_h = l.mark_w / 13;
    if (l.mark_h < 4) l.mark_h = 4;
    if (l.mark_h > 10) l.mark_h = 10;
    l.mark_x = (w - l.mark_w) / 2;
    l.pane_w = PANE_W; l.pane_h = PANE_H; l.pane_gap = 4;
    l.per_row = (w - 6 + l.pane_gap) / (l.pane_w + l.pane_gap);
    if (l.per_row > MAX_PANES) l.per_row = MAX_PANES;
    if (l.per_row < 1 && w >= 44) { l.per_row = 1; l.pane_w = w - 6; }
    /* The wordmark, three rows of type, then rows of panes with their
     * captions, stacked and centred. A wide window puts the panes side by
     * side; a tall narrow one stacks them; a short one gives them up. */
    const int above = l.mark_h + 2 + 3 + 3, room = h - 6 - above;
    int rows = l.per_row > 0 ? room / (l.pane_h + 3) : 0;
    if (rows < 1 && l.per_row > 0 && room >= 12 + 3) { rows = 1; l.pane_h = room - 3; }
    l.panes = l.per_row * rows;
    if (l.panes > MAX_PANES) l.panes = MAX_PANES;
    if (l.panes > available) l.panes = available;
    rows = l.panes ? (l.panes + l.per_row - 1) / l.per_row : 0;
    const int stack = rows ? above + rows * (l.pane_h + 3) : l.mark_h + 2 + 3;
    l.mark_y = 3 + (h - 6 - stack) * 2 / 5;
    if (l.mark_y < 3) l.mark_y = 3;
    l.line_y = l.mark_y + l.mark_h + 2;
    l.pane_y = l.line_y + 3 + 3;
    return l;
}

/* Where pane i hangs: rows are centred, the last one too when it is short. */
static void pane_at(const Layout *l, int i, int *x, int *y)
{
    const int row = i / l->per_row, in_row = l->panes - row * l->per_row < l->per_row ? l->panes - row * l->per_row : l->per_row;
    *x = (l->w - (in_row * l->pane_w + (in_row - 1) * l->pane_gap)) / 2 + (i % l->per_row) * (l->pane_w + l->pane_gap);
    *y = l->pane_y + row * (l->pane_h + 3);
}

/* ---- painting -------------------------------------------------------- */

static NtResult front_measure(const void *state, NtMeasureContext *context, NtConstraints constraints, NtCellSize *preferred)
{
    (void)state; (void)context;
    *preferred = (NtCellSize){constraints.columns.bounded ? constraints.columns.max : 160,
                              constraints.rows.bounded ? constraints.rows.max : 48};
    return NT_RESULT_OK;
}

static NtResult front_layout(const void *state, NtLayoutContext *context, NtCellSize assigned)
{
    (void)state; (void)context; (void)assigned;
    return NT_RESULT_OK;
}

static NtResult front_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    Front *front = (Front *)state;
    const NkStory *s = nk_now();
    NkInk ink = nk_ink(paint, assigned);
    const int w = nk_w(&ink), h = nk_h(&ink);
    const Layout l = layout(w, h, front->exhibit_total);
    const double t = ink.t;
    nk_hits_clear(&front->hits);

    if (front->pointer_in)
        nk_glow(&ink, nk_spring_at(&front->light_x, ink.now), nk_spring_at(&front->light_y, ink.now), 34.0,
                nk_mix(s->b, s->bright, 0.3), 0.18);

    /* The wordmark: the pen goes down a moment after the sky is up. */
    if (front->dots.w != l.mark_w || front->dots.h != l.mark_h) {
        nk_dots_free(&front->dots);
        if (!nk_dots_init(&front->dots, l.mark_w, l.mark_h)) return NT_RESULT_ALLOCATION_FAILED;
    }
    nk_dots_clear(&front->dots);
    double tips[8][2];
    const double pen = t - 0.5;
    const int moving = wordmark(front, "NOCTURNE", l.mark_w * 2, l.mark_h * 4, pen, ink.still, tips, t);
    for (int i = 0; i < moving; ++i)
        nk_glow(&ink, l.mark_x + tips[i][0] / 2.0, l.mark_y + tips[i][1] / 4.0, 5.0, s->bright, 0.38);
    nk_dots_draw(&front->dots, &ink, l.mark_x, l.mark_y);

    /* What it is. */
    const double said = ink.still ? 1.0 : nk_clamp((pen - 1.7) / 1.1, 0.0, 1.0);
    const NkType claim = {.fg = s->bright, .fg_to = nk_mix(s->bright, s->b, 0.55), .gradient = true, .max = w - 6, .align = NK_CENTER,
                          .reveal = said, .reveal_on = said < 1.0};
    nk_type(&ink, 3, l.line_y, w >= 70 ? "Terminal interfaces with depth, motion and light." : "Depth, motion and light, in cells.", &claim);
    const double after = ink.still ? 1.0 : nk_smooth(nk_clamp((pen - 2.6) / 0.9, 0.0, 1.0));
    const NkType detail = {.fg = nk_alpha(s->text, after), .max = w - 6, .align = NK_CENTER};
    if (after > 0.0) nk_type(&ink, 3, l.line_y + 1, w >= 96 ? "One C library. Bindings for Rust, Go, Python and TypeScript. The same frame in a terminal and on this page."
                                 : w >= 60 ? "One C library, five languages, a terminal or a page." : "A C SDK for the terminal.", &detail);

    if (after >= 1.0 && l.panes) notice(front, &ink, w, h, l.line_y + 3);

    /* The top line: the name, and the doors. */
    const NkType mark = {.fg = s->c, .fg_to = s->b, .gradient = true, .spacing = 1};
    int x = 3 + nk_type(&ink, 3, 1, "NOCTURNE", &mark);
    if (w >= 84) {
        x += nk_text(&ink, x + 2, 1, "/", s->faint) + 4;
        const NkType sub = {.fg = s->text, .spacing = 1};
        nk_type(&ink, x, 1, "SDK", &sub);
    }
    int door_x = w - 3;
    for (int i = DOOR_COUNT - 1; i >= 0; --i) {
        const int n = nk_measure(doors[i].label, 0);
        door_x -= n + 2;
        if (door_x < 22) break;
        const double lit = nk_spring_at(&front->door_glow[i], ink.now);
        if (lit > 0.01) nk_fill(&ink, door_x, 1, n + 2, 1, nk_alpha(s->raised, 0.9 * lit));
        nk_text(&ink, door_x + 1, 1, doors[i].label, nk_mix(s->text, s->bright, lit));
        if (lit > 0.01) {
            /* An underline that draws itself out from the left. */
            static const char rule[] = "\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80";
            char part[sizeof rule];
            const int cells = (int)(n * lit + 0.5) > 10 ? 10 : (int)(n * lit + 0.5);
            memcpy(part, rule, (size_t)cells * 3);
            part[cells * 3] = 0;
            nk_text(&ink, door_x + 1, 2, part, nk_mix(s->ink, s->c, lit));
        }
        nk_hits_add(&front->hits, &ink, door_x, 0, n + 2, 3, HIT_DOOR, i);
        door_x -= 1;
    }

    /* The running exhibits. */
    for (int i = 0; i < l.panes; ++i) {
        Exhibit *exhibit = &front->exhibits[i];
        const double rise = ink.still ? 1.0 : nk_smooth(nk_clamp((pen - 2.9 - i * 0.18) / 0.9, 0.0, 1.0));
        if (rise <= 0.0) continue;
        const double lift = nk_spring_at(&front->lift[i], ink.now);
        int px, py;
        pane_at(&l, i, &px, &py);
        py += (int)floor((1.0 - rise) * 3.0 - lift + 0.5);
        nk_glass(&ink, px + 1, py + l.pane_h, l.pane_w, 1, nk_shift(s->ink, -0.03), 0.45 * rise);
        if (exhibit->failed || !exhibit->frame) {
            nk_glass(&ink, px, py, l.pane_w, l.pane_h, s->deep, 0.8 * rise);
            const NkType type = {.fg = s->bad, .max = l.pane_w - 4, .align = NK_CENTER};
            nk_type(&ink, px + 2, py + l.pane_h / 2, exhibit->failed ? exhibit->error : "opening", &type);
        } else {
            nk_clear(&ink, px + 1, py + 1, l.pane_w - 2, l.pane_h - 2, s->ink);
            nk_blit(&ink, px + 1, py + 1, l.pane_w - 2, l.pane_h - 2, exhibit->frame, rise);
        }
        const NkFrame frame = {.line = nk_mix(s->ink, s->line, rise), .line_to = nk_mix(s->ink, nk_mix(s->line, s->b, 0.35 + 0.4 * lift), rise),
                               .sheen = nk_alpha(s->bright, (0.45 + 0.5 * lift) * rise), .sheen_at = t * 0.06 + i * 0.31, .sheen_width = 0.09};
        nk_frame(&ink, px, py, l.pane_w, l.pane_h, &frame);
        const NkType title = {.fg = nk_alpha(nk_mix(s->text, s->bright, lift), rise), .spacing = 1, .max = l.pane_w - 12};
        nk_type(&ink, px + 1, py + l.pane_h + 1, exhibit->spec->title, &title);
        const char *open = "open \xe2\x86\x97";
        nk_text(&ink, px + l.pane_w - 1 - nk_measure(open, 0), py + l.pane_h + 1, open, nk_alpha(nk_mix(s->dim, s->c, lift), rise));
        nk_hits_add(&front->hits, &ink, px, py, l.pane_w, l.pane_h + 2, HIT_PANE, i);
    }

    const char *hint = w >= 110 ? "this is a terminal program  \xc2\xb7  the Nocturne SDK is drawing every cell of it"
                                : "a terminal program, drawn by the SDK";
    if (after > 0.0) nk_text(&ink, (w - nk_measure(hint, 0)) / 2, h - 2, hint, nk_alpha(s->dim, after));
    return NT_RESULT_OK;
}

/* ---- input ----------------------------------------------------------- */

static void open_pane(Front *front, int index)
{
    char url[96];
    snprintf(url, sizeof url, "gallery/#%s", front->exhibits[index].spec->id);
    nk_app_open(url);
}

static void hover(Front *front, const NkHit *hit, NtTimeUs now)
{
    const int id = hit ? hit->id : 0, data = hit ? hit->data : -1;
    if (id == front->hover_id && data == front->hover_data) return;
    front->hover_id = id; front->hover_data = data;
    for (int i = 0; i < DOOR_COUNT; ++i) nk_spring_to(&front->door_glow[i], id == HIT_DOOR && data == i ? 1.0 : 0.0, now);
    for (int i = 0; i < MAX_PANES; ++i) nk_spring_to(&front->lift[i], id == HIT_PANE && data == i ? 1.0 : 0.0, now);
}

static NtResult front_event(void *state, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    Front *front = state;
    if (nt_event_phase(context) != NT_EVENT_TARGET) return NT_RESULT_OK;
    const NtTimeUs now = front->now;
    reply->invalidate = NT_INVALIDATE_PAINT;
    NtCellPoint at = {0, 0};
    const bool positioned = nt_event_local_position(context, &at);
    switch (event->kind) {
    case NT_EVENT_KEY: {
        if (event->data.key.state == NT_KEY_RELEASE) break;
        const uint32_t key = event->data.key.key;
        if (key == 'q' || (key == 'c' && (event->data.key.modifiers & NT_MOD_CONTROL))) nk_app_quit();
        else if (key >= '1' && key <= '4') nk_story_set((int)key - '1', now);
        else
            for (int i = 0; i < DOOR_COUNT; ++i)
                if (key == doors[i].key) nk_app_open(doors[i].url);
        reply->consume = true;
        break;
    }
    case NT_EVENT_POINTER_DOWN:
    case NT_EVENT_POINTER_MOVE: {
        const NkHit *hit = positioned ? nk_hits_at(&front->hits, at.x, at.y) : NULL;
        hover(front, hit, now);
        if (event->kind == NT_EVENT_POINTER_DOWN && hit) {
            if (hit->id == HIT_DOOR) nk_app_open(doors[hit->data].url);
            else if (hit->id == HIT_PANE) open_pane(front, hit->data);
        }
        if (positioned) {
            if (!front->pointer_in) {
                nk_spring_set(&front->light_x, at.x + 0.5, 0.09, now);
                nk_spring_set(&front->light_y, at.y + 0.5, 0.09, now);
            }
            front->pointer_in = true;
            nk_spring_to(&front->light_x, at.x + 0.5, now);
            nk_spring_to(&front->light_y, at.y + 0.5, now);
            const double w = front->size.columns ? (double)front->size.columns : 1.0, h = front->size.rows ? (double)front->size.rows : 1.0;
            nk_sky_turn(front->sky, (at.x / w - 0.5) * 9.0, (at.y / h - 0.5) * -4.0, now);
        }
        reply->consume = true;
        break;
    }
    default: break;
    }
    return NT_RESULT_OK;
}

static const NtComponentOps front_ops = {.measure = front_measure, .layout = front_layout, .paint = front_paint, .event = front_event};

static void frame(void *user, NtTimeUs now, NtCellSize size)
{
    Front *front = user;
    front->now = now;
    front->size = size;
    nk_story_tick(now);
    nk_sky_update(front->sky, now);
    const Layout l = layout((int)size.columns, (int)size.rows, front->exhibit_total);
    front->panes = l.panes;
    for (int i = 0; i < l.panes; ++i)
        exhibit_advance(&front->exhibits[i], now, (NtCellSize){(uint32_t)(l.pane_w - 2), (uint32_t)(l.pane_h - 2)});
    if (!nt_tree_focus(front->tree).tree) (void)nt_tree_set_focus(front->tree, front->node);
    (void)nt_tree_invalidate(front->tree, front->node, NT_INVALIDATE_PAINT);
}

int main(int argc, char **argv)
{
    static Front front;
    if (nt_tree_create(NULL, &front.tree) != NT_RESULT_OK) return 1;
    NtNodeId shell;
    if (nk_shell_mount(front.tree, &shell) != NT_RESULT_OK) return 1;
    /* The pieces that read best small come first. */
    static const char *const preferred[] = {"orrery", "departures", "signal", "starwrite"};
    for (size_t p = 0; p < sizeof preferred / sizeof preferred[0] && front.exhibit_total < MAX_PANES; ++p)
        for (size_t i = 0; i < exhibit_count(); ++i)
            if (!strcmp(exhibit_spec(i)->id, preferred[p])) {
                if (exhibit_open(&front.exhibits[front.exhibit_total], exhibit_spec(i))) ++front.exhibit_total;
                break;
            }
    front.sky = nk_sky_mount(front.tree, shell, NULL);
    if (!front.sky) return 1;
    /* A full volume of stars streaming past at a slant, 30 degrees to the
     * side of the camera's axis and 26 above it, each leaving a short streak. */
    nk_sky_stars(front.sky, 14.0, 3);
    nk_sky_stream(front.sky, 30.0, 26.0, 7.0, 320000);
    /* Behind them a haze of deep colours that turns through the hues once
     * every 80 seconds, and a camera that pans and banks as it goes. */
    nk_sky_haze(front.sky, 0.72, 80.0);
    nk_sky_roam(front.sky, 7.0);
    if (nt_tree_mount(front.tree, shell, &front_ops, &front, (NtMountOptions){true, true, true}, &front.node) != NT_RESULT_OK) return 1;
    (void)nt_tree_set_focus(front.tree, front.node);
    nk_story_set(NK_STORY_VELVET, 0);
    front.hover_data = -1;
    front.notice_index = -1;
    for (int i = 0; i < DOOR_COUNT; ++i) nk_spring_set(&front.door_glow[i], 0.0, 0.08, 0);
    for (int i = 0; i < MAX_PANES; ++i) nk_spring_set(&front.lift[i], 0.0, 0.10, 0);

    const NkAppOptions options = {.name = "Nocturne", .tree = front.tree, .matte = nk_now()->ink,
                                  .frame = frame, .user = &front, .size = {160, 48}};
    const int status = nk_app_run(&options, &argc, argv);
    for (int i = 0; i < front.exhibit_total; ++i) exhibit_close(&front.exhibits[i]);
    nt_tree_destroy(front.tree);
    nk_sky_free(front.sky);
    nk_dots_free(&front.dots);
    notice_free(&front);
    return status;
}
