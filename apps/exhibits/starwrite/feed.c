/* Starwrite: the feed. The page is a prompt; everything that happens around
 * it is the scene's output channel. Every frame the feed reads the scene
 * (snapshot), handles the events the prompt raised ("input-effect" records
 * at the cell where a character landed, "editor-changed", the focus button),
 * answers with commands (weather at that cell, the counts, the fades) and
 * acknowledges the events. The scene keeps an event until it is
 * acknowledged and refuses input once its queue is full, so a document with
 * a prompt must always have a consumer like this one.
 *
 * Two formulas live here, both pure: the sky (a glyph in a cell as a
 * function of its position and the time) and the ripple (a particle's place
 * on an expanding ring as a function of its number and its age). */
#include "exhibit_embed.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <nocturne/backdrop.h>
#include <nocturne/json.h>
#include <nocturne/particle.h>

enum { RINGS = 16, EMBERS = 10, MAX_BATCH = 48 };
#define TAU 6.283185307179586
#define FADE_US 700000
#define INVITE_FADE_US 600000

/* ---- the sky --------------------------------------------------------- */

static uint32_t hash3(int32_t x, int32_t y, uint32_t salt)
{
    uint32_t h = (uint32_t)x * 0x9e3779b1u ^ (uint32_t)y * 0x85ebca6bu ^ salt * 0xc2b2ae35u;
    h ^= h >> 15; h *= 0x2c1b3c6du;
    h ^= h >> 12; h *= 0x297a2d39u;
    h ^= h >> 15;
    return h;
}

static double unit(uint32_t h) { return (double)(h >> 8) / 16777216.0; }

static NtRgba rgba(uint32_t hex, double alpha)
{
    return (NtRgba){(uint8_t)(hex >> 16), (uint8_t)(hex >> 8), (uint8_t)hex, (uint8_t)(255.0 * (alpha < 0 ? 0 : alpha > 1 ? 1 : alpha) + 0.5)};
}

/* One cell of the night: a quiet glyph star in about one cell in sixty,
 * each breathing on its own slow period, and, far rarer, a nova that swells
 * from a dot to a four-pointed star and back over a few seconds. */
static NtResult sky_cell(void *user, const NtBackdropView *view, int32_t x, int32_t y, bool *visible, uint32_t *scalar,
                         NtRgba *color, double *alpha)
{
    (void)user;
    *visible = false;
    const uint32_t h = hash3(x, y, 7);
    const double t = (double)view->time / 1e6;
    if (h % 5200u < 6u) {
        const double u = fmod(t / 26.0 + unit(hash3(x, y, 3)), 1.0), span = 0.13;
        if (u < span) {
            const double s = sin(3.141592653589793 * u / span);
            *visible = true;
            *scalar = s < 0.3 ? 0xb7u : s < 0.62 ? '+' : '*';
            *color = rgba(s < 0.62 ? 0x7f73ad : 0xeeedf8, 1.0);
            *alpha = 0.25 + 0.6 * s;
        }
        return NT_RESULT_OK;
    }
    if (h % 61u != 0) return NT_RESULT_OK;
    static const uint32_t glyphs[] = {0xb7, 0x2219, 0xb7, 0x22c5, 0x2e}, tints[] = {0x647795, 0x6d6f90, 0x7f73ad, 0x647795, 0x69a9a5};
    const double period = 6.0 + 10.0 * unit(hash3(x, y, 1)), phase = TAU * unit(hash3(x, y, 2));
    const double b = 0.5 + 0.5 * sin(TAU * t / period + phase);
    *visible = true;
    *scalar = glyphs[(h >> 12) % 5u];
    *color = rgba(tints[(h >> 17) % 5u], 1.0);
    *alpha = 0.18 + 0.4 * b * b;
    return NT_RESULT_OK;
}

static NtResult sky_provider(void *instance, void *record)
{
    (void)instance;
    NtBackdropCells *cells = record;
    cells->cell = sky_cell;
    return NT_RESULT_OK;
}

/* ---- the ripple ------------------------------------------------------- */

typedef struct Ring { double radius, aspect; } Ring;

/* A ring of particles leaves the origin and slows as it spreads; a cell is
 * twice as tall as wide, so x runs at the aspect. */
static NtResult ring_evaluate(void *context, const NtParticleContext *at, NtParticleSample *sample, bool *alive)
{
    (void)alive;
    const Ring *ring = context;
    const NtParticleEmitterOptions *o = at->options;
    const uint64_t n = o->births_per_tick ? o->births_per_tick : 1u;
    const double turn = ((double)(sample->id % n) + unit(hash3((int32_t)o->seed, 1, 11))) / (double)n;
    const double p = sample->progress, reach = ring->radius * (1.0 - (1.0 - p) * (1.0 - p));
    sample->position.x = o->origin.min.x + reach * ring->aspect * cos(TAU * turn);
    sample->position.y = o->origin.min.y + reach * sin(TAU * turn);
    return NT_RESULT_OK;
}

static NtResult ring_provider(void *instance, void *record)
{
    NtParticleProgram *program = record;
    program->context = instance;
    program->evaluate = ring_evaluate;
    return NT_RESULT_OK;
}

static NtResult ring_make(void *user, const NtSceneArgs *element, const NtJson *params, uint32_t token, void **instance)
{
    (void)user; (void)element;
    Ring *ring = calloc(1, sizeof *ring);
    if (!ring) return NT_RESULT_ALLOCATION_FAILED;
    ring->radius = 4.0;
    ring->aspect = 2.0;
    if (params) {
        uint32_t at = nt_json_field(params, token, "radius");
        if (at != NT_JSON_NONE) ring->radius = nt_json_token(params, at)->number;
        at = nt_json_field(params, token, "aspect");
        if (at != NT_JSON_NONE) ring->aspect = nt_json_token(params, at)->number;
    }
    *instance = ring;
    return NT_RESULT_OK;
}

static void ring_release(void *user, void *instance) { (void)user; free(instance); }

/* ---- the page --------------------------------------------------------- */

typedef struct Page {
    NtJsonWriter *writer;
    NtTimeUs last_read;
    uint64_t last_intent;
    unsigned ring, ember;
    int caret_x, caret_y, left;                /* where the caret is on the screen, as far as the records tell */
    bool has_cell;
    int lines;                                 /* of the text last counted */
    int words, characters;                     /* the true counts */
    double shown_words, shown_characters, shown_lines;
    NtTimeUs counted;
    bool started;                              /* the first edit has happened */
    NtTimeUs started_at;
    bool focus_mode;
    int mode;                                  /* the prompt's modal mode last seen: ctrl+f and F2 flip it */
    NtTimeUs focus_at;
    int shown[3];                              /* the counts last written */
    double sent_visible, sent_invite;
} Page;

static const struct { const char *id; uint32_t color; } furniture[] = {
    {"title", 0x6d6f90}, {"hint", 0x3c3e5a}, {"counts", 0x6d6f90},
};

static void open(Exhibit *exhibit)
{
    Page *page = calloc(1, sizeof *page);
    exhibit->data = page;
    if (!page) return;
    if (nt_json_writer_create(NULL, (size_t)1 << 23, &page->writer)) { free(page); exhibit->data = NULL; return; }
    page->lines = 1;
    page->shown[0] = page->shown[1] = -1;
    page->shown[2] = 1;
    page->sent_visible = page->sent_invite = 1.0;
    nt_scene_register_callback(exhibit->scene, &(NtSceneCallback){
        .name = "starwrite-sky", .kind = NT_SCENE_CALLBACK_FUNCTION, .function = (void (*)(void))sky_provider,
        .signature = "backdrop-cells", .help = "Glyph stars in the cells, slow twinkle and rare novas."});
    nt_scene_register_callback(exhibit->scene, &(NtSceneCallback){
        .name = "starwrite-ring", .kind = NT_SCENE_CALLBACK_FUNCTION, .function = (void (*)(void))ring_provider,
        .signature = "particle-program", .make = ring_make, .release = ring_release,
        .help = "A ring of particles spreading from the emitter origin: params {radius, aspect}."});
}

static void close_page(Exhibit *exhibit)
{
    Page *page = exhibit->data;
    if (page) nt_json_writer_destroy(page->writer);
    free(page);
    exhibit->data = NULL;
}

static double clamp01(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

/* Weather. A profile says how big, how long and in which colour. */
typedef struct Weather { int ring_count; double radius; int ring_us; uint32_t ring_color; double ring_alpha; int embers; uint32_t ember_color; double ember_alpha; } Weather;
static const Weather typed_weather = {14, 5.0, 1000000, 0x9ba3c8, 0.7, 3, 0xb89477, 0.7};
static const Weather deleted_weather = {8, 2.6, 700000, 0x6d6f90, 0.5, 0, 0, 0};
static const Weather pasted_weather = {26, 8.0, 1400000, 0x69a9a5, 0.75, 8, 0xb89477, 0.7};
static const Weather break_weather = {30, 7.5, 1500000, 0xaf88bb, 0.75, 9, 0xb89477, 0.7};

static void weather(Exhibit *exhibit, Page *page, const Weather *w, int x, int y, NtTimeUs at, double intensity)
{
    const double gain = 0.45 + 0.55 * clamp01(intensity);
    const unsigned r = page->ring++ % RINGS;
    exhibit_command(exhibit,
        "{\"op\":\"particle-view\",\"id\":\"ring%u\",\"emitter\":{\"seed\":%u,\"startUs\":%llu,\"periodUs\":0,\"birthsPerTick\":%d,\"capacity\":32,"
        "\"lifetimeMinUs\":%d,\"lifetimeMaxUs\":%d,\"origin\":{\"min\":[%d,%d],\"max\":[%d,%d]},"
        "\"birthColor\":\"#%06x%02x\",\"endColor\":\"#%06x00\",\"colorEasing\":\"ease-in\","
        "\"program\":{\"callback\":\"starwrite-ring\",\"params\":{\"radius\":%.2f,\"aspect\":2}}}}",
        r, (unsigned)(page->ring * 2654435761u), (unsigned long long)at, w->ring_count, w->ring_us, w->ring_us, x, y, x, y,
        w->ring_color, (int)(255.0 * w->ring_alpha * gain), w->ring_color, w->radius);
    if (!w->embers) return;
    const unsigned e = page->ember++ % EMBERS;
    exhibit_command(exhibit,
        "{\"op\":\"particle-view\",\"id\":\"ember%u\",\"emitter\":{\"seed\":%u,\"startUs\":%llu,\"periodUs\":0,\"birthsPerTick\":%d,\"capacity\":12,"
        "\"lifetimeMinUs\":900000,\"lifetimeMaxUs\":1700000,\"origin\":{\"min\":[%d,%d],\"max\":[%d,%d]},"
        "\"velocity\":{\"min\":[-2.2,-3.6],\"max\":[2.2,-1.0]},\"acceleration\":[0,1.3],"
        "\"birthColor\":\"#%06x%02x\",\"endColor\":\"#%06x00\",\"colorEasing\":\"ease-in\"}}",
        e, (unsigned)(page->ember * 40503u + 17u), (unsigned long long)at, w->embers, x - 1, y, x + 1, y,
        w->ember_color, (int)(255.0 * w->ember_alpha * gain), w->ember_color);
}

/* ---- reading the scene ------------------------------------------------ */

static bool is(const NtJson *json, uint32_t token, const char *text)
{
    return token != NT_JSON_NONE && nt_json_string_equal(json, token, text);
}

static double number(const NtJson *json, uint32_t token, double fallback)
{
    const NtJsonToken *t = token == NT_JSON_NONE ? NULL : nt_json_token(json, token);
    return t && t->type == NT_JSON_NUMBER ? t->number : fallback;
}

static void count_text(const char *text, int *words, int *characters, int *lines)
{
    bool inside = false;
    *words = *characters = 0;
    *lines = 1;
    for (const unsigned char *p = (const unsigned char *)text; *p; ++p) {
        if ((*p & 0xc0u) != 0x80u) ++*characters;
        if (*p == '\n') ++*lines;
        const bool space = *p == ' ' || *p == '\n' || *p == '\t' || *p == '\r';
        if (!space && !inside) ++*words;
        inside = !space;
    }
}

static void recount(Page *page, const NtJson *json, bool *line_added, int *removed)
{
    const uint32_t live = nt_json_field(json, 0, "live");
    const uint32_t saved = live == NT_JSON_NONE ? NT_JSON_NONE : nt_json_field(json, live, "saved");
    const uint32_t writing = saved == NT_JSON_NONE ? NT_JSON_NONE : nt_json_field(json, saved, "writing");
    const uint32_t text = writing == NT_JSON_NONE ? NT_JSON_NONE : nt_json_field(json, writing, "text");
    if (text == NT_JSON_NONE) return;
    const NtJsonToken *t = nt_json_token(json, text);
    char *buffer = malloc((size_t)(t->end - t->start) + 1);
    if (!buffer) return;
    size_t length = 0;
    if (!nt_json_string(json, text, buffer, (size_t)(t->end - t->start) + 1, &length)) {
        int lines;
        const int before = page->characters;
        count_text(buffer, &page->words, &page->characters, &lines);
        *removed = before > page->characters ? before - page->characters : 0;
        *line_added = lines > page->lines;
        page->lines = lines;
    }
    free(buffer);
}

/* What one frame owes the scene: handle the new events, acknowledge them. */
static void read_scene(Exhibit *exhibit, Page *page, NtTimeUs now)
{
    if (nt_scene_snapshot(exhibit->scene, page->writer)) return;
    NtJson *json = NULL;
    const NtJsonLimits limits = {.bytes = (size_t)1 << 23, .tokens = (size_t)1 << 18, .depth = 64};
    if (nt_json_parse(NULL, nt_json_writer_view(page->writer), &limits, &json, NULL)) return;

    uint64_t acks[MAX_BATCH];
    NtTimeUs edits[MAX_BATCH], effects[MAX_BATCH];
    int ack_count = 0, edit_count = 0, effect_count = 0;
    bool edited = false, toggled = false;
    /* A focus command is dropped while the page has no geometry (the card in
     * the hall is small), and the page stays the focus unless the focus
     * button holds it: ask again whenever nothing is focused. */
    {
        const uint32_t live = nt_json_field(json, 0, "live"), focus = live == NT_JSON_NONE ? NT_JSON_NONE : nt_json_field(json, live, "focus");
        if (focus == NT_JSON_NONE || nt_json_token(json, focus)->type == NT_JSON_NULL) exhibit_command(exhibit, "{\"op\":\"focus\",\"id\":\"writing\"}");
    }
    const uint32_t intents = nt_json_field(json, 0, "intents");
    for (uint32_t i = intents == NT_JSON_NONE ? NT_JSON_NONE : nt_json_first(json, intents); i != NT_JSON_NONE; i = nt_json_after(json, intents, i)) {
        const uint64_t id = (uint64_t)number(json, nt_json_field(json, i, "id"), 0);
        if (ack_count < MAX_BATCH) acks[ack_count++] = id;
        if (id <= page->last_intent) continue;
        page->last_intent = id;
        const uint32_t event = nt_json_field(json, i, "event");
        const NtTimeUs at = (NtTimeUs)number(json, nt_json_field(json, i, "atUs"), (double)now);
        if (is(json, event, "/element/writing/editor-changed")) {
            edited = true;
            if (edit_count < MAX_BATCH) edits[edit_count++] = at;
        } else if (is(json, event, "/element/writing/input-effect")) {
            const uint32_t payload = nt_json_field(json, i, "payload"), cell = payload == NT_JSON_NONE ? NT_JSON_NONE : nt_json_field(json, payload, "cell");
            if (cell == NT_JSON_NONE) continue;
            const uint32_t kind = nt_json_field(json, payload, "kind");
            const int x = (int)number(json, cell + 1, 0), y = (int)number(json, cell + 2, 0);
            const double intensity = number(json, nt_json_field(json, payload, "intensity"), 0.5);
            page->caret_x = x + 1;
            page->caret_y = y;
            page->left = page->has_cell && page->left < x ? page->left : x;
            page->has_cell = true;
            if (effect_count < MAX_BATCH) effects[effect_count++] = at;
            weather(exhibit, page, is(json, kind, "pasted") ? &pasted_weather : is(json, kind, "deleted") ? &deleted_weather : &typed_weather, x, y, at, intensity);
        } else if (is(json, event, "/element/focus-toggle/activated")) {
            toggled = true;
        }
    }
    {
        const uint32_t live = nt_json_field(json, 0, "live"), saved = live == NT_JSON_NONE ? NT_JSON_NONE : nt_json_field(json, live, "saved");
        const uint32_t writing = saved == NT_JSON_NONE ? NT_JSON_NONE : nt_json_field(json, saved, "writing");
        const int mode = (int)number(json, writing == NT_JSON_NONE ? NT_JSON_NONE : nt_json_field(json, writing, "mode"), page->mode);
        if (mode != page->mode) {
            page->mode = mode;
            toggled = !toggled;
            /* both at once cancel, as two presses would */
        }
    }

    if (edited) {
        bool line_added = false;
        int removed = 0;
        recount(page, json, &line_added, &removed);
        /* A line break and a deletion raise "editor-changed" but no
         * input-effect (a modal prompt reports no deletions at all): weather
         * for them where the caret was, which the records before tell. */
        bool silent = false;
        for (int i = 0; i < edit_count; ++i) {
            bool matched = false;
            for (int k = 0; k < effect_count; ++k) matched |= effects[k] == edits[i];
            silent |= !matched;
        }
        if (silent && page->has_cell) {
            const NtTimeUs at = edits[edit_count - 1];
            if (line_added) {
                weather(exhibit, page, &break_weather, page->caret_x, page->caret_y, at, 0.8);
                page->caret_x = page->left;
                ++page->caret_y;
            } else if (removed && page->caret_x > page->left) {
                const int step = removed < page->caret_x - page->left ? removed : page->caret_x - page->left;
                page->caret_x -= step;
                weather(exhibit, page, &deleted_weather, page->caret_x, page->caret_y, at, 0.6);
            }
        }
        if (!page->started) {
            page->started = true;
            page->started_at = now;
        }
    }
    nt_json_destroy(json);

    if (ack_count) {
        char batch[MAX_BATCH * 40 + 8];
        int n = snprintf(batch, sizeof batch, "[");
        for (int i = 0; i < ack_count; ++i) n += snprintf(batch + n, sizeof batch - (size_t)n, "%s{\"op\":\"ack-intent\",\"id\":%llu}", i ? "," : "", (unsigned long long)acks[i]);
        snprintf(batch + n, sizeof batch - (size_t)n, "]");
        exhibit_command(exhibit, "%s", batch);
    }
    if (toggled) {
        page->focus_mode = !page->focus_mode;
        page->focus_at = now;
        exhibit_command(exhibit, "{\"op\":\"focus\",\"id\":\"writing\"}");
    }
}

/* Counts glide toward the truth, and say it in words. */
static void show_counts(Exhibit *exhibit, Page *page, NtTimeUs now)
{
    const double dt = page->counted ? (double)(now - page->counted) / 1e6 : 0.0, k = 1.0 - exp(-dt / 0.14);
    page->counted = now;
    const double targets[3] = {page->words, page->characters, page->lines};
    double *shown[3] = {&page->shown_words, &page->shown_characters, &page->shown_lines};
    for (int i = 0; i < 3; ++i) {
        *shown[i] += (targets[i] - *shown[i]) * k;
        if (fabs(targets[i] - *shown[i]) < 0.5) *shown[i] = targets[i];
    }
    const int w = (int)(*shown[0] + 0.5), c = (int)(*shown[1] + 0.5), l = (int)(*shown[2] + 0.5);
    if (w == page->shown[0] && c == page->shown[1] && l == page->shown[2]) return;
    page->shown[0] = w; page->shown[1] = c; page->shown[2] = l;
    exhibit_command(exhibit, "{\"op\":\"label\",\"id\":\"counts\",\"text\":\"%d word%s   %d char%s   %d line%s\"}",
                    w, w == 1 ? "" : "s", c, c == 1 ? "" : "s", l, l == 1 ? "" : "s");
}

/* Furniture fades with the focus mode, the invitation when writing begins. */
static void show_fades(Exhibit *exhibit, Page *page, NtTimeUs now)
{
    double visible = 1.0;
    if (page->focus_at) {
        const double p = clamp01((double)(now - page->focus_at) / FADE_US);
        visible = page->focus_mode ? 1.0 - p : p;
    }
    if (fabs(visible - page->sent_visible) > 0.004) {
        page->sent_visible = visible;
        for (size_t i = 0; i < sizeof furniture / sizeof *furniture; ++i)
            exhibit_command(exhibit, "{\"op\":\"label\",\"id\":\"%s\",\"foreground\":\"#%06x%02x\"}", furniture[i].id, furniture[i].color, (int)(255.0 * visible + 0.5));
        exhibit_command(exhibit,
            "[{\"op\":\"panel\",\"id\":\"sheet\",\"fill\":\"#191a2a%02x\",\"border\":{\"foreground\":\"#2a2b42%02x\"}},"
            "{\"op\":\"button\",\"id\":\"focus-toggle\",\"style\":{\"normal\":{\"foreground\":\"#3c3e5a%02x\"},\"focused\":{\"foreground\":\"#b7b8d2\"},"
            "\"engaged\":{\"foreground\":\"#eeedf8\"},\"marks\":{\"buttonOpen\":\"\",\"buttonClose\":\"\"}}}]",
            (int)(144.0 * (0.3 + 0.7 * visible)), (int)(255.0 * visible + 0.5), (int)(255.0 * visible + 0.5));
    }
    double invite = 1.0;
    if (page->started) invite = 1.0 - clamp01((double)(now - page->started_at) / INVITE_FADE_US);
    if (fabs(invite - page->sent_invite) > 0.004) {
        page->sent_invite = invite;
        exhibit_command(exhibit, "{\"op\":\"text-effect\",\"id\":\"invite\",\"foreground\":\"#6d6f90%02x\"}", (int)(255.0 * invite + 0.5));
    }
}

static void feed(Exhibit *exhibit, NtTimeUs now)
{
    Page *page = exhibit->data;
    if (!page) return;
    if (page->last_read && now - page->last_read < 16000) return;
    page->last_read = now;
    read_scene(exhibit, page, now);
    show_counts(exhibit, page, now);
    show_fades(exhibit, page, now);
}

const ExhibitSpec exhibit_starwrite = {
    .id = "starwrite", .title = "STARWRITE",
    .line = "A quiet page. Typing leaves a little weather behind.",
    .medium = "prompt \xc2\xb7 backdrop \xc2\xb7 particle-view \xc2\xb7 text-effect \xc2\xb7 panel \xc2\xb7 button",
    .story = NK_STORY_VELVET, .document = doc_starwrite, .open = open, .feed = feed, .close = close_page, .code = EXHIBIT_SOURCES_starwrite,
};
