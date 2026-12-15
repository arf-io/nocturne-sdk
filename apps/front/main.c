/* Nocturne Front: the first thing a visitor sees.
 *
 * A wordmark drawn stroke by stroke, a line about what the SDK is, and some of
 * the Gallery's exhibits, running. It is the top of the project's web page
 * (site/), where the page hosts this program compiled to WebAssembly, and it
 * is an ordinary terminal program too:
 *
 *   nocturne-front
 *   nocturne-front --show departures,radio     these, and no others
 *
 * In a terminal the sky and the word are cells, and two exhibits run in this
 * program (wall.c). A web page has finer means: it draws the sky and the word
 * from the numbers this program hands it (nk_app_draws), and runs each exhibit
 * as a program of its own in the place this one keeps for it (page.c).
 *
 * Doors (gallery, studio, docs, source) ask the host to open an address;
 * a terminal has nowhere to go, so there they only light up. */
#include "front.h"

#include <nocturne/text_effect.h>
#include <nocturne/text_layout.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char FRONT_WORD[] = "NOCTURNE";

typedef struct Door { const char *label, *url; uint32_t key; } Door;
static const Door doors[DOOR_COUNT] = {
    {"gallery", "gallery/", 'g'},
    {"studio", "studio/", 's'},
    {"docs", "docs/", 'd'},
    {"source", "https://github.com/arf-io/nocturne-sdk", 'o'},
};

/* A line that keeps changing: what is in the SDK, each statement arriving
 * by one of the SDK's stock text transitions and leaving by the same one.
 * These six keep to their own row, so the lines above stay readable. */
typedef struct Notice { const char *transition, *text; } Notice;
static const Notice notices[] = {
    {"departure-board", "Text can arrive in 36 ways."},
    {"curtain-type", "Windows can open and close in 43."},
    {"cipher-resolve", "There are 28 kinds of weather and 6 skies."},
    {"iris-type", "There are 16 prompts to type into."},
    {"weft-left", "You ask for each by name, in any of five languages."},
    {"static-resolve", "You can write your own and name it too."},
};
enum { NOTICE_COUNT = sizeof notices / sizeof notices[0] };

/* ---- the wordmark ---------------------------------------------------- */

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

Path front_letter(char c)
{
    Path p = {0};
    switch (c) {
    case 'N': line(&p, 0, 1, 0, 0); line(&p, 0, 0, 1, 1); line(&p, 1, 1, 1, 0); break;
    case 'O': arc(&p, 0.5, 0.5, 0.5, 0.5, 90, 450, 36); break;
    case 'C': arc(&p, 0.5, 0.5, 0.5, 0.5, 42, 318, 28); break;
    case 'M': line(&p, 0, 1, 0, 0); line(&p, 0, 0, 0.5, 0.62); line(&p, 0.5, 0.62, 1, 0); line(&p, 1, 0, 1, 1); break;
    case 'T': line(&p, 0, 0, 1, 0); line(&p, 0.5, 0, 0.5, 1); break;
    case 'U': line(&p, 0, 0, 0, 0.55); arc(&p, 0.5, 0.55, 0.5, 0.45, 180, 360, 18); line(&p, 1, 0.55, 1, 0); break;
    case 'R': line(&p, 0, 1, 0, 0); line(&p, 0, 0, 0.56, 0); arc(&p, 0.56, 0.25, 0.44, 0.25, 90, -90, 16);
              line(&p, 0.56, 0.5, 0, 0.5); line(&p, 0.48, 0.5, 1, 1); break;
    case 'E': line(&p, 1, 0, 0, 0); line(&p, 0, 0, 0, 1); line(&p, 0, 1, 1, 1); line(&p, 0, 0.5, 0.78, 0.5); break;
    default: break;
    }
    return p;
}

double front_sweep(double t) { return fmod(t * 0.11, 1.6) - 0.3; }

/* Draw the word into the dot grid. progress is seconds since the pen went
 * down; each letter starts a beat after the one before it. Returns how many
 * pen tips are still moving and where they are (in dots). */
static int wordmark(Front *front, const char *word, int dots_w, int dots_h, double progress, bool still,
                    double tips[][2], double t)
{
    const NkStory *s = nk_now();
    const int count = (int)strlen(word);
    /* count letters and the gaps between them fill the width. */
    const double lw = dots_w / (count + (count - 1) * LETTER_GAP), gap = lw * LETTER_GAP, lh = dots_h - 1;
    const int pen = lw >= 34 ? 3 : lw >= 15 ? 2 : 1;
    int moving = 0;
    /* A slow light crossing the finished word. */
    const double sweep = front_sweep(t);
    for (int i = 0; i < count; ++i) {
        Path p = front_letter(word[i]);
        const double ox = i * (lw + gap), w = lw - pen, h = lh - pen;
        double total = 0;
        for (int k = 0; k < p.n; ++k)
            total += hypot((p.s[k].x1 - p.s[k].x0) * w, (p.s[k].y1 - p.s[k].y0) * h);
        const double drawn = still ? 1.0 : nk_smooth(nk_clamp((progress - i * LETTER_DELAY) / LETTER_TIME, 0.0, 1.0));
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

bool front_word(Front *front, NkInk *ink, int x, int y, int w, int h, double pen)
{
    if (front->dots.w != w || front->dots.h != h) {
        nk_dots_free(&front->dots);
        if (!nk_dots_init(&front->dots, w, h)) return false;
    }
    nk_dots_clear(&front->dots);
    double tips[8][2];
    const int moving = wordmark(front, FRONT_WORD, w * 2, h * 4, pen, ink->still, tips, ink->t);
    for (int i = 0; i < moving; ++i)
        nk_glow(ink, x + tips[i][0] / 2.0, y + tips[i][1] / 4.0, 5.0, nk_now()->bright, 0.38);
    nk_dots_draw(&front->dots, ink, x, y);
    return true;
}

/* ---- the changing line ------------------------------------------------ */

void front_notice_free(Front *front)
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
void front_notice(Front *front, NkInk *ink, int w, int h, int y)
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
        front_notice_free(front);
        const NtTextLayoutOptions lo = {
            .width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO},
            .bounds = {.columns = {.min = 0, .max = (uint32_t)columns, .bounded = true}, .rows = {.min = 0, .max = 1, .bounded = true}},
            .wrap = NT_WRAP_CLUSTER, .tab_stop = 8};
        NtTextTransitionOptions o = {.position = {ink->ox + x, ink->oy + y}, .width = (uint32_t)columns,
                                     .screen = {(uint32_t)w, (uint32_t)h}, .ink = s->bright};
        if (nt_text_layout_create_borrowed(NULL, text, &lo, &front->notice_layout) != NT_RESULT_OK ||
            nt_text_transition_create(NULL, n->transition, 2030u + (uint32_t)index, text, &o, &front->notice_show) != NT_RESULT_OK) {
            front_notice_free(front);
            return;
        }
        o.hide = true;
        if (nt_text_transition_create(NULL, n->transition, 2030u + (uint32_t)index, text, &o, &front->notice_hide) != NT_RESULT_OK) {
            front_notice_free(front);
            return;
        }
        front->notice_index = index; front->notice_x = x; front->notice_y = y; front->notice_w = w;
    }
    const bool leaving = !ink->still && local >= NOTICE_LEAVE_US;
    NtTextEffect effect;
    if (nt_text_transition_effect(leaving ? front->notice_hide : front->notice_show, &effect) != NT_RESULT_OK) return;
    /* A sky the page draws is not in the cells under the letters for them to be mixed with: they are laid over it. */
    if (nk_app_draws(NK_PART_SKY)) effect.ink = NT_TEXT_INK_OVER;
    const NtTextPaintOptions paint = {.base = {.color = {.foreground = s->bright, .background = {0}}},
                                      .elapsed_us = leaving ? local - NOTICE_LEAVE_US : local,
                                      .motion = ink->still ? NT_MOTION_REDUCED : NT_MOTION_FULL};
    (void)nt_paint_text_effect(ink->paint, (NtCellPoint){ink->ox + x, ink->oy + y}, front->notice_layout, &paint, &effect);
    if (ink->still) return;
    /* The caption fades with the turn: up as the line arrives, down as it leaves. */
    const double turn = (double)local / 1e6, shown = nk_smooth(nk_clamp(turn / 0.8, 0.0, 1.0)) *
                        (1.0 - nk_smooth(nk_clamp((turn - (double)NOTICE_LEAVE_US / 1e6) / 0.9, 0.0, 1.0)));
    char caption[64];
    snprintf(caption, sizeof caption, "this line: %s", n->transition);
    nk_text(ink, (w - nk_measure(caption, 0)) / 2, y + 1, caption, nk_alpha(s->dim, shown));
}

/* ---- the lines that stay ---------------------------------------------- */

double front_claim(const NkInk *ink, int w, int y, double pen)
{
    const NkStory *s = nk_now();
    const double said = ink->still ? 1.0 : nk_clamp((pen - 1.7) / 1.1, 0.0, 1.0);
    const NkType claim = {.fg = s->bright, .fg_to = nk_mix(s->bright, s->b, 0.55), .gradient = true, .max = w - 6, .align = NK_CENTER,
                          .reveal = said, .reveal_on = said < 1.0};
    nk_type(ink, 3, y, w >= 70 ? "A toolkit for designing and building terminal applications" : "A toolkit for terminal applications", &claim);
    const double after = ink->still ? 1.0 : nk_smooth(nk_clamp((pen - 2.6) / 0.9, 0.0, 1.0));
    const NkType detail = {.fg = nk_alpha(s->text, after), .max = w - 6, .align = NK_CENTER};
    if (after > 0.0) nk_type(ink, 3, y + 1, w >= 60 ? "C  \xc2\xb7  Rust  \xc2\xb7  Go  \xc2\xb7  Python  \xc2\xb7  TypeScript" : "C, Rust, Go, Python, TypeScript", &detail);
    return after;
}

void front_top(Front *front, const NkInk *ink, int w, int spacing)
{
    const NkStory *s = nk_now();
    const NkType mark = {.fg = s->c, .fg_to = s->b, .gradient = true, .spacing = spacing};
    int x = 3 + nk_type(ink, 3, 1, "NOCTURNE", &mark);
    const bool close = !spacing && w < 52;                  /* all four doors, on the narrowest phone */
    const int door_left = spacing ? 22 : 13;
    if (w >= 84) {
        x += nk_text(ink, x + 2, 1, "/", s->faint) + 4;
        const NkType sub = {.fg = s->text, .spacing = 1};
        nk_type(ink, x, 1, "SDK", &sub);
    }
    int door_x = w - (close ? 1 : 3);
    for (int i = DOOR_COUNT - 1; i >= 0; --i) {
        const int n = nk_measure(doors[i].label, 0);
        door_x -= n + 2;
        if (door_x < door_left) break;
        const double lit = nk_spring_at(&front->door_glow[i], ink->now);
        if (lit > 0.01) nk_fill(ink, door_x, 1, n + 2, 1, nk_alpha(s->raised, 0.9 * lit));
        nk_text(ink, door_x + 1, 1, doors[i].label, nk_mix(s->text, s->bright, lit));
        if (lit > 0.01) {
            /* An underline that draws itself out from the left. */
            static const char rule[] = "\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80\xe2\x94\x80";
            char part[sizeof rule];
            const int cells = (int)(n * lit + 0.5) > 10 ? 10 : (int)(n * lit + 0.5);
            memcpy(part, rule, (size_t)cells * 3);
            part[cells * 3] = 0;
            nk_text(ink, door_x + 1, 2, part, nk_mix(s->ink, s->c, lit));
        }
        nk_hits_add(&front->hits, ink, door_x, 0, n + 2, 3, HIT_DOOR, i);
        door_x -= close ? 0 : 1;
    }
}

/* ---- painting -------------------------------------------------------- */

static NtResult front_measure(const void *state, NtMeasureContext *context, NtConstraints constraints, NtCellSize *preferred)
{
    (void)state;
    *preferred = (NtCellSize){constraints.columns.bounded ? constraints.columns.max : 160,
                              constraints.rows.bounded ? constraints.rows.max : 48};
    /* A view places its own parts (view_layout), and each has to have been measured first, at the size it likes. */
    NtNodeId part = {0};
    constraints.columns.min = constraints.rows.min = 0;
    while (nt_measure_child_after(context, part, &part) == NT_RESULT_OK && part.tree) {
        NtCellSize size;
        const NtResult result = nt_measure_child(context, part, constraints, &size);
        if (result != NT_RESULT_OK) return result;
    }
    return NT_RESULT_OK;
}

static NtResult front_layout(const void *state, NtLayoutContext *context, NtCellSize assigned)
{
    return view_layout((Front *)state, context, assigned);
}

static NtResult front_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    Front *front = (Front *)state;
    NkInk ink = nk_ink(paint, assigned);
    nk_hits_clear(&front->hits);
    return view_paint(front, &ink);
}

/* ---- input ----------------------------------------------------------- */

/* Whether the pointer has come to something else. */
static bool hover(Front *front, const NkHit *hit, NtTimeUs now)
{
    const int id = hit ? hit->id : 0, data = hit ? hit->data : -1;
    if (id == front->hover_id && data == front->hover_data) return false;
    front->hover_id = id; front->hover_data = data;
    for (int i = 0; i < DOOR_COUNT; ++i) nk_spring_to(&front->door_glow[i], id == HIT_DOOR && data == i ? 1.0 : 0.0, now);
    view_hover(front, id, data, now);
    return true;
}

static NtResult front_event(void *state, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    Front *front = state;
    if (nt_event_phase(context) != NT_EVENT_TARGET) return NT_RESULT_OK;
    const NtTimeUs now = front->now;
    NtCellPoint at = {0, 0};
    const bool positioned = nt_event_local_position(context, &at);
    switch (event->kind) {
    case NT_EVENT_KEY: {
        if (event->data.key.state == NT_KEY_RELEASE) break;
        const uint32_t key = event->data.key.key;
        if (key == 'q' || (key == 'c' && (event->data.key.modifiers & NT_MOD_CONTROL))) nk_app_quit();
        else if (key >= '1' && key <= '4') nk_story_set((int)key - '1', now);
        else if (!view_key(front, key, now))
            for (int i = 0; i < DOOR_COUNT; ++i)
                if (key == doors[i].key) nk_app_open(doors[i].url);
        reply->consume = true;
        reply->invalidate = NT_INVALIDATE_PAINT;
        break;
    }
    case NT_EVENT_POINTER_DOWN:
    case NT_EVENT_POINTER_MOVE: {
        const NkHit *hit = positioned ? nk_hits_at(&front->hits, at.x, at.y) : NULL;
        /* The light under the pointer and the sky that turns with it are in every picture as it is. */
        if (hover(front, hit, now) || event->kind == NT_EVENT_POINTER_DOWN) reply->invalidate = NT_INVALIDATE_PAINT;
        if (event->kind == NT_EVENT_POINTER_DOWN && hit) {
            if (hit->id == HIT_DOOR) nk_app_open(doors[hit->data].url);
            else view_press(front, hit, now);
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
    view_frame(front, now, size);
    if (!nt_tree_focus(front->tree).tree) (void)nt_tree_set_focus(front->tree, front->node);
}

static const char usage[] =
    "nocturne-front [options]\n"
    "\n"
    "The opening picture: the wordmark, and pieces of the Gallery running under it. Ctrl+Q leaves.\n"
    "\n"
    "  --show NAME,NAME        hang these pieces instead of ones drawn by lot\n";

int main(int argc, char **argv)
{
    static const char *const own[] = {"--show=", NULL};
    const int left = nk_app_options("nocturne-front", usage, own, argc, argv);
    if (left >= 0) return left;
    static Front front;
    if (nt_tree_create(NULL, &front.tree) != NT_RESULT_OK) return 1;
    NtNodeId shell;
    if (nk_shell_mount(front.tree, &shell) != NT_RESULT_OK) return 1;
    if (!view_open(&front, &argc, argv)) return 1;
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
    if (!view_mount(&front)) return 1;
    (void)nt_tree_set_focus(front.tree, front.node);
    nk_story_set(NK_STORY_VELVET, 0);
    front.hover_data = -1;
    front.notice_index = -1;
    for (int i = 0; i < DOOR_COUNT; ++i) nk_spring_set(&front.door_glow[i], 0.0, 0.08, 0);

    const NkAppOptions options = {.name = "Nocturne", .tree = front.tree, .matte = nk_now()->ink,
                                  .frame = frame, .user = &front, .size = {160, 48}};
    const int status = nk_app_run(&options, &argc, argv);
    view_close(&front);
    nt_tree_destroy(front.tree);
    nk_sky_free(front.sky);
    nk_dots_free(&front.dots);
    front_notice_free(&front);
    return status;
}
