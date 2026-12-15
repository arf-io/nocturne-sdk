/* The front on a web page. The page has the screen's own pixels, so this
 * program hands it what is finer than cells: the sky's camera and stars
 * (nk_sky.c), the word's strokes, the light under the pointer, and the places
 * where the exhibits hang. Each exhibit there is a program of its own
 * (nocturne-play) at the size of a real screen, and the page runs it beside
 * this one, so none of them is in this module. What is left in this program's
 * cells is its text, and that is painted only when it changes.
 *
 * Where the page cannot draw the sky and the word itself they are in the cells
 * too, as in a terminal. */
#include "front.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The exhibits that show best at this size, in the order they hang. site/test/front.test.mjs holds the titles and lines
 * to the exhibits' own. */
typedef struct Piece { const char *id, *title, *line; } Piece;
static const Piece pieces[] = {
    {"orrery", "ORRERY", "A model on the bench: import, light, orbit."},
    {"prompts", "PROMPT MATERIALS", "Sixteen prompt materials, each a name in the SDK. Choose one and type into it."},
    {"signal", "SIGNAL DESK", "Throughput, latency and channel load, redrawn eleven times a second."},
    {"oblique", "OBLIQUE SKY", "Stars in a clear volume, streaming at a slant past a wandering camera, over a haze that turns through every hue."},
    {"departures", "DEPARTURES", "Every letter has an entrance and an exit."},
    {"radio", "NIGHT RADIO", "Eight pieces a small sequencer writes as it plays, each in a room of its own."},
};
enum { PIECES = sizeof pieces / sizeof pieces[0], HIT_SCREEN = HIT_VIEW, HIT_NAME, HIT_STEP_IN, MAX_SCREENS = 6 };
/* A screen has the middle for this long, until somebody chooses one. */
static const NtTimeUs SCREEN_STAYS_US = 18000000;

typedef struct Plan {
    int w, h;
    int word_x, word_y, word_w, word_h;     /* cells */
    int line_y, notice_y, names_y, foot_y;
    double screen_w, screen_h, screen_y, step;
} Plan;

static struct {
    int order[PIECES], count;
    NkSpring at;                            /* which screen has the middle, as a position along the row */
    int target;
    NtTimeUs came;
    bool chosen;
    NkSpring lift, glow[PIECES];
    NtNodeId notice;
    Plan plan;
    NkStory story;                          /* the colours of the last picture */
    bool painted, says;
    NtTimeUs settled;                       /* cells move until then */
} page;

static int piece_at(int slot) { return page.order[((slot % page.count) + page.count) % page.count]; }

/* ---- where things are ------------------------------------------------ */

static Plan plan_for(int w, int h)
{
    Plan p = {.w = w, .h = h};
    const bool narrow = w < 80;
    p.word_x = w / 20 > 2 ? w / 20 : 2;
    p.word_w = w - 2 * p.word_x;
    p.word_y = 4;
    /* A cell is twice as tall as it is wide: the word stands a seventh as tall as it is wide, and taller in a narrow window. */
    p.word_h = (int)(p.word_w * (narrow ? 0.20 : 0.135) / 2.0 + 0.5);
    if (p.word_h < 3) p.word_h = 3;
    p.line_y = p.word_y + p.word_h + 1;
    p.notice_y = p.line_y + 3;
    p.names_y = p.notice_y + 3;
    p.screen_y = p.names_y + 2;
    p.foot_y = h - 4;
    p.screen_w = narrow ? w - 2.0 : floor(w * 0.86);
    p.screen_h = p.foot_y - 1 - p.screen_y;
    p.step = p.screen_w + (narrow ? 2.0 : 4.0);
    return p;
}

/* ---- the numbers the page draws from --------------------------------- */

static float channel(uint8_t v) { return (float)v / 255.0f; }
static size_t color(float *out, NtRgba c)
{
    out[0] = channel(c.red); out[1] = channel(c.green); out[2] = channel(c.blue);
    return 3;
}

/* Each stroke: its ends, in cell widths from the word's corner; how much of its letter is drawn when the pen comes to
 * it and when it leaves it, 0 to 1; and which letter it is of. */
enum { STROKE_NUMBERS = 7 };
static double word_letter(void)
{
    const int letters = (int)strlen(FRONT_WORD);
    return page.plan.word_w / (letters + (letters - 1) * LETTER_GAP);
}

static void hand_over_strokes(double pen_width)
{
    static float strokes[8 * 40 * STROKE_NUMBERS];
    const double letter = word_letter(), w = letter - pen_width, h = page.plan.word_h * 2.0 - pen_width;
    size_t n = 0;
    for (int i = 0; FRONT_WORD[i] && i < 8; ++i) {
        const Path path = front_letter(FRONT_WORD[i]);
        const double x = i * letter * (1.0 + LETTER_GAP) + pen_width / 2, y = pen_width / 2;
        double total = 0, gone = 0;
        for (int k = 0; k < path.n; ++k) total += hypot((path.s[k].x1 - path.s[k].x0) * w, (path.s[k].y1 - path.s[k].y0) * h);
        for (int k = 0; k < path.n && total > 0; ++k) {
            const Segment *s = &path.s[k];
            const double length = hypot((s->x1 - s->x0) * w, (s->y1 - s->y0) * h);
            const double numbers[STROKE_NUMBERS] = {x + s->x0 * w, y + s->y0 * h, x + s->x1 * w, y + s->y1 * h,
                                                    gone / total, (gone + length) / total, i};
            for (int j = 0; j < STROKE_NUMBERS; ++j) strokes[n++] = (float)numbers[j];
            gone += length;
        }
    }
    nk_app_part(NK_PART_STROKES, strokes, n);
}

/* Where the pen of each unfinished letter is, as lights on the sky. */
static size_t pen_lights(float *out, double pen, double pen_width, const NkStory *s)
{
    const double letter = word_letter(), w = letter - pen_width, h = page.plan.word_h * 2.0 - pen_width;
    size_t n = 0;
    for (int i = 0; FRONT_WORD[i]; ++i) {
        const double drawn = nk_smooth(nk_clamp((pen - i * LETTER_DELAY) / LETTER_TIME, 0.0, 1.0));
        if (drawn <= 0.0 || drawn >= 1.0) continue;
        const Path path = front_letter(FRONT_WORD[i]);
        double total = 0;
        for (int k = 0; k < path.n; ++k) total += hypot((path.s[k].x1 - path.s[k].x0) * w, (path.s[k].y1 - path.s[k].y0) * h);
        double left = total * drawn;
        for (int k = 0; k < path.n; ++k) {
            const Segment *g = &path.s[k];
            const double length = hypot((g->x1 - g->x0) * w, (g->y1 - g->y0) * h);
            if (left > length && k + 1 < path.n) { left -= length; continue; }
            const double part = length > 0 ? nk_clamp(left / length, 0.0, 1.0) : 0.0;
            out[n++] = (float)(page.plan.word_x + i * letter * (1.0 + LETTER_GAP) + pen_width / 2 + (g->x0 + (g->x1 - g->x0) * part) * w);
            out[n++] = (float)(page.plan.word_y + (pen_width / 2 + (g->y0 + (g->y1 - g->y0) * part) * h) / 2);
            out[n++] = 10.0f;
            out[n++] = 0.42f;
            n += color(out + n, nk_mix(nk_mix(s->c, s->b, i / (double)(strlen(FRONT_WORD) - 1)), s->bright, 0.35));
            break;
        }
    }
    return n;
}

/* The word: its place and size in cells, seconds since the pen went down, where the light on it is, the pen's width in
 * cell widths, when each letter starts after the last and how long it takes, how many letters; then the two colours it
 * runs between and the light's. */
static void hand_over_word(const Front *front, double pen, bool still)
{
    const NkStory *s = nk_now();
    const double letter = word_letter(), pen_width = nk_clamp(letter * 0.082, 0.55, 4.0), t = (double)front->now / 1e6;
    float numbers[20], lights[9 * NK_LIGHT_NUMBERS];
    size_t n = 0;
    const double head[11] = {page.plan.word_x, page.plan.word_y, page.plan.word_w, page.plan.word_h, still ? 1000.0 : fmin(pen, 1000.0),
                             still ? -1.0 : front_sweep(t), pen_width, LETTER_DELAY, LETTER_TIME, (double)strlen(FRONT_WORD), still ? 1.0 : 0.0};
    for (; n < 11; ++n) numbers[n] = (float)head[n];
    n += color(numbers + n, s->c);
    n += color(numbers + n, s->b);
    n += color(numbers + n, s->bright);
    nk_app_part(NK_PART_WORD, numbers, n);
    hand_over_strokes(pen_width);

    n = 0;
    if (front->pointer_in) {
        lights[n++] = (float)nk_spring_at(&front->light_x, front->now);
        lights[n++] = (float)nk_spring_at(&front->light_y, front->now);
        lights[n++] = 34.0f;
        lights[n++] = 0.18f;
        n += color(lights + n, nk_mix(s->b, s->bright, 0.3));
    }
    if (!still) n += pen_lights(lights + n, pen, pen_width, s);
    nk_app_part(NK_PART_LIGHTS, lights, n);
}

/* The places of the screens in view: the colours of their frames (its line, its far end, the light that goes round it),
 * then for each its slot along the row, its piece, its place in cells, how far it has come in, how far it is lifted,
 * and where the light is on its frame, 0 to 1 round it. */
static void hand_over_screens(const Front *front, double pen, bool still)
{
    const NkStory *s = nk_now();
    const Plan *p = &page.plan;
    float numbers[9 + MAX_SCREENS * NK_SCREEN_NUMBERS];
    size_t n = color(numbers, s->line);
    n += color(numbers + n, s->b);
    n += color(numbers + n, s->bright);
    const double at = nk_spring_at(&page.at, front->now), left = (p->w - p->screen_w) / 2.0;
    int shown = 0;
    for (int slot = (int)floor(at) - 2; slot <= (int)ceil(at) + 2 && shown < MAX_SCREENS && p->screen_h >= 4; ++slot) {
        const double x = left + (slot - at) * p->step, away = fabs(slot - at);
        /* One that is out of sight but next to the middle is named too, so the page can have it ready. */
        if ((x >= p->w || x + p->screen_w <= 0) && away > 1.01) continue;
        const double come = still ? 1.0 : nk_smooth(nk_clamp((pen - 1.1 - away * 0.2) / 0.9, 0.0, 1.0));
        const double lift = slot == page.target ? nk_spring_at(&page.lift, front->now) : 0.0;
        const double screen[NK_SCREEN_NUMBERS] = {slot, piece_at(slot), x, p->screen_y + (1.0 - come) * 2.0, p->screen_w, p->screen_h, come, lift,
                                                  still ? 0.0 : (double)front->now / 1e6 * 0.05 - floor((double)front->now / 1e6 * 0.05)};
        for (int j = 0; j < NK_SCREEN_NUMBERS; ++j) numbers[n++] = (float)screen[j];
        ++shown;
    }
    nk_app_part(NK_PART_SCREENS, numbers, n);
}

/* ---- the text -------------------------------------------------------- */

NtResult view_layout(Front *front, NtLayoutContext *context, NtCellSize size)
{
    (void)front;
    const Plan p = plan_for((int)size.columns, (int)size.rows);
    NtNodeId child = {0};
    if (nt_layout_child_after(context, child, &child) != NT_RESULT_OK || !child.tree) return NT_RESULT_OK;
    const uint32_t rows = p.notice_y + 2 <= p.h ? 2 : 0;
    return nt_layout_place(context, child, (NtCellRect){{0, rows ? p.notice_y : 0}, {size.columns, rows}}, 1, NULL);
}

/* One name of the row, lit as a door is. */
static void name(Front *front, const NkInk *ink, int x, int y, int index, const char *text)
{
    const NkStory *s = nk_now();
    const int n = nk_measure(text, 0);
    const bool here = piece_at(page.target) == index;
    const double lit = nk_spring_at(&page.glow[index], ink->now);
    nk_text(ink, x, y, text, nk_mix(here ? s->bright : s->dim, s->bright, lit));
    if (here)
        for (int i = 0; i < n; ++i) nk_scalar(ink, x + i, y + 1, 0x2500, nk_mix(s->c, s->b, n > 1 ? (double)i / (n - 1) : 0.0), (NtRgba){0, 0, 0, 0});
    nk_hits_add(&front->hits, ink, x - 2, y, n + 4, 2, HIT_NAME, index);
}

static void names(Front *front, const NkInk *ink, const Plan *p, double shown)
{
    if (shown <= 0.0) return;
    int width = -4;
    for (int i = 0; i < page.count; ++i) width += nk_measure(pieces[page.order[i]].title, 0) + 4;
    if (width <= p->w - 6) {
        int x = (p->w - width) / 2;
        for (int i = 0; i < page.count; ++i) {
            const Piece *piece = &pieces[page.order[i]];
            name(front, ink, x, p->names_y, page.order[i], piece->title);
            x += nk_measure(piece->title, 0) + 4;
        }
        return;
    }
    const int index = piece_at(page.target), x = (p->w - nk_measure(pieces[index].title, 0)) / 2;
    name(front, ink, x, p->names_y, index, pieces[index].title);
    if (page.count < 2) return;
    nk_text(ink, x - 5, p->names_y, "\xe2\x80\xb9", nk_now()->text);
    nk_hits_add(&front->hits, ink, x - 8, p->names_y - 1, 6, 3, HIT_NAME, piece_at(page.target - 1));
    const int right = x + nk_measure(pieces[index].title, 0);
    nk_text(ink, right + 4, p->names_y, "\xe2\x80\xba", nk_now()->text);
    nk_hits_add(&front->hits, ink, right + 2, p->names_y - 1, 6, 3, HIT_NAME, piece_at(page.target + 1));
}

NtResult view_paint(Front *front, NkInk *ink)
{
    const NkStory *s = nk_now();
    const int w = nk_w(ink), h = nk_h(ink);
    const Plan p = plan_for(w, h);
    const double pen = ink->t - FRONT_PEN_DOWN;

    if (!nk_app_draws(NK_PART_WORD)) {
        if (front->pointer_in)
            nk_glow(ink, nk_spring_at(&front->light_x, ink->now), nk_spring_at(&front->light_y, ink->now), 34.0,
                    nk_mix(s->b, s->bright, 0.3), 0.18);
        if (p.word_w > 0 && p.word_h > 0 && !front_word(front, ink, p.word_x, p.word_y, p.word_w, p.word_h, pen)) return NT_RESULT_ALLOCATION_FAILED;
    }
    const double after = front_claim(ink, w, p.line_y, pen);
    front_top(front, ink, w, w >= 60 ? 1 : 0);      /* a phone has room for all the doors then */
    if (p.screen_h >= 4) {
        const double left = (w - p.screen_w) / 2.0;
        const int x = (int)left, right = (int)(left + p.screen_w);
        names(front, ink, &p, after);
        if (after > 0.0) {
            static const char open[] = "step in \xe2\x86\x92";
            const Piece *piece = &pieces[piece_at(page.target)];
            const double lift = nk_spring_at(&page.lift, ink->now);
            const int go = right - nk_measure(open, 0);
            const NkType line = {.fg = nk_alpha(nk_mix(s->text, s->bright, lift), after), .max = go - x - 3};
            nk_type(ink, x, p.foot_y, piece->line, &line);
            nk_text(ink, go, p.foot_y, open, nk_alpha(nk_mix(s->c, s->bright, lift), after));
            nk_hits_add(&front->hits, ink, go - 1, p.foot_y, right - go + 2, 1, HIT_STEP_IN, 0);
        }
        /* The neighbours show at the sides: a press on one brings it to the middle. */
        for (int d = -1; d <= 1; ++d) {
            const double sx = left + d * p.step;
            nk_hits_add(&front->hits, ink, (int)floor(sx), (int)p.screen_y, (int)p.screen_w, (int)p.screen_h, HIT_SCREEN, page.target + d);
        }
    }
    const char *hint = w >= 96 && p.screen_h >= 4 ? "You are looking at a terminal program. The screen in it is another one, running; click it to step in."
                                                  : "A terminal program, running here.";
    if (after > 0.0 && h > 8) nk_text(ink, (w - nk_measure(hint, 0)) / 2, h - 2, hint, nk_alpha(s->dim, after));
    return NT_RESULT_OK;
}

/* The line that keeps changing is a part of its own, so its letters move without anything else being painted. */
static NtResult notice_measure(const void *state, NtMeasureContext *context, NtConstraints constraints, NtCellSize *preferred)
{
    (void)state; (void)context;
    *preferred = (NtCellSize){constraints.columns.bounded ? constraints.columns.max : 80, 2};
    return NT_RESULT_OK;
}

static NtResult notice_layout(const void *state, NtLayoutContext *context, NtCellSize assigned)
{
    (void)state; (void)context; (void)assigned;
    return NT_RESULT_OK;
}

static NtResult notice_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    NkInk ink = nk_ink(paint, assigned);
    if (ink.still || (ink.now >= NOTICE_FIRST_US && ink.t - FRONT_PEN_DOWN >= 3.5)) front_notice((Front *)state, &ink, nk_w(&ink), 100, 0);
    return NT_RESULT_OK;
}

static const NtComponentOps notice_ops = {.measure = notice_measure, .layout = notice_layout, .paint = notice_paint};

/* Whether the letters of the changing line are moving: while it arrives, and from when it leaves. */
static bool notice_moves(NtTimeUs now)
{
    if (now < NOTICE_FIRST_US || nk_app_reduced()) return false;
    const NtTimeUs local = (now - NOTICE_FIRST_US) % NOTICE_TURN_US;
    return local < 3300000 || local >= NOTICE_LEAVE_US;
}

/* ---- input ----------------------------------------------------------- */

static void go_to(Front *front, int slot, NtTimeUs now)
{
    page.target = slot;
    page.came = now;
    nk_spring_to(&page.lift, front->hover_id == HIT_SCREEN && front->hover_data == slot ? 1.0 : 0.0, now);
    if (nk_app_reduced()) nk_spring_set(&page.at, slot, 0.42, now);
    else nk_spring_to(&page.at, slot, now);
    (void)nt_tree_invalidate(front->tree, front->node, NT_INVALIDATE_PAINT);
}

static void step_in(void)
{
    char url[96];
    snprintf(url, sizeof url, "gallery/#%s", pieces[piece_at(page.target)].id);
    nk_app_open(url);
}

void view_hover(Front *front, int id, int data, NtTimeUs now)
{
    (void)front;
    nk_spring_to(&page.lift, id == HIT_STEP_IN || (id == HIT_SCREEN && data == page.target) ? 1.0 : 0.0, now);
    for (int i = 0; i < PIECES; ++i) nk_spring_to(&page.glow[i], id == HIT_NAME && data == i ? 1.0 : 0.0, now);
    page.settled = now + 900000;
}

void view_press(Front *front, const NkHit *hit, NtTimeUs now)
{
    if (hit->id == HIT_STEP_IN || (hit->id == HIT_SCREEN && hit->data == page.target)) { step_in(); return; }
    page.chosen = true;
    if (hit->id == HIT_SCREEN) go_to(front, hit->data, now);
    if (hit->id != HIT_NAME) return;
    /* The nearest place along the row where that piece hangs. */
    for (int d = 0; d <= page.count; ++d) {
        if (piece_at(page.target + d) == hit->data) { go_to(front, page.target + d, now); return; }
        if (piece_at(page.target - d) == hit->data) { go_to(front, page.target - d, now); return; }
    }
}

bool view_key(Front *front, uint32_t key, NtTimeUs now)
{
    if (key == NT_KEY_LEFT || key == NT_KEY_RIGHT) {
        page.chosen = true;
        go_to(front, page.target + (key == NT_KEY_RIGHT ? 1 : -1), now);
        return true;
    }
    if (key != NT_KEY_ENTER) return false;
    step_in();
    return true;
}

/* ---- every picture --------------------------------------------------- */

void view_frame(Front *front, NtTimeUs now, NtCellSize size)
{
    const bool still = nk_app_reduced();
    const double pen = (double)now / 1e6 - FRONT_PEN_DOWN;
    page.plan = plan_for((int)size.columns, (int)size.rows);
    /* The next one comes to the middle by itself until somebody has chosen, and never from under the pointer. */
    const bool over = front->pointer_in && ((front->hover_id == HIT_SCREEN && front->hover_data == page.target) ||
                                            front->hover_id == HIT_STEP_IN || front->hover_id == HIT_NAME);
    if (over || still) page.came = now;
    else if (!page.chosen && page.count > 1 && now - page.came >= SCREEN_STAYS_US) go_to(front, page.target + 1, now);

    if (nk_app_draws(NK_PART_WORD)) hand_over_word(front, pen, still);
    hand_over_screens(front, pen, still);

    /* The text arrives in the first seconds, and changes under the pointer and while the colours cross-fade; a word in
     * the cells has a light on it that never rests. */
    const NkStory story = *nk_now();
    if (memcmp(&story, &page.story, sizeof story)) page.settled = now + 100000;
    page.story = story;
    if (!page.painted || pen < 3.7 || now < page.settled || !nk_app_draws(NK_PART_WORD)) {
        (void)nt_tree_invalidate(front->tree, front->node, NT_INVALIDATE_PAINT);
        page.painted = true;
    }
    const bool says = now >= NOTICE_FIRST_US;
    if (notice_moves(now) || says != page.says) (void)nt_tree_invalidate(front->tree, page.notice, NT_INVALIDATE_PAINT);
    page.says = says;
}

bool view_mount(Front *front)
{
    return nt_tree_mount(front->tree, front->node, &notice_ops, front, (NtMountOptions){true, false, false}, &page.notice) == NT_RESULT_OK;
}

void view_close(Front *front) { (void)front; }

bool view_open(Front *front, int *argc, char **argv)
{
    (void)front;
    static const char *ids[PIECES];
    for (int i = 0; i < PIECES; ++i) ids[i] = pieces[i].id;
    nk_app_names(ids, PIECES);
    /* The ones asked for, in that order, or all of them. */
    for (int i = 1; i + 1 < *argc; ++i) {
        if (strcmp(argv[i], "--show")) continue;
        for (const char *p = argv[i + 1]; *p; p += strcspn(p, ","), p += *p == ',')
            for (int k = 0; k < PIECES && page.count < PIECES; ++k)
                if (strlen(pieces[k].id) == strcspn(p, ",") && !strncmp(pieces[k].id, p, strcspn(p, ","))) page.order[page.count++] = k;
        for (int k = i; k + 2 <= *argc; ++k) argv[k] = argv[k + 2];
        *argc -= 2;
        break;
    }
    if (!page.count)
        for (; page.count < PIECES; ++page.count) page.order[page.count] = page.count;
    nk_spring_set(&page.at, 0.0, 0.42, 0);
    nk_spring_set(&page.lift, 0.0, 0.10, 0);
    for (int i = 0; i < PIECES; ++i) nk_spring_set(&page.glow[i], 0.0, 0.08, 0);
    return true;
}
