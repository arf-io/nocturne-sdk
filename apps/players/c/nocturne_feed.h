/* nocturne_feed.h: live data for a scene, described as data.
 *
 * A Studio screen names, for each live value, the element and option it
 * writes and where the value comes from. This header turns that list into
 * commands every frame: the Studio's preview runs it, and so does the
 * program a screen exports, so both show the same data.
 *
 *   [{"op": "progress", "id": "cpu", "field": "value", "source": "walk",
 *     "min": 10, "max": 90, "step": 6, "intervalUs": 400000, "round": true}, ...]
 *
 * Sources:
 *   walk      a number wandering between min and max by up to step
 *   series    the last count points of a walk, as plot data
 *   bars      count walks side by side, as plot bars (colors, optional)
 *   clock     the local time, through strftime format (default %H:%M:%S)
 *   counter   from min, adding step, back to min after max
 *   cycle     the next of lines
 *   log       the last count lines, each a template from lines with every
 *             "#" replaced by a number between min and max, as list entries
 *             ({"label": line}, newest first); with from, only the lines
 *             holding the text typed into that editor or prompt
 *   messages  the next of lines, posted as a status-area message
 *   follow    lines[k], where k is the live selection of the element named
 *             by from (a choice the person moves through), or 0 and 1 for a
 *             checkbox unchecked and checked; a line that reads as a number,
 *             true or false is written as one (to drive enabled, say)
 *
 * Every source writes when it starts and then every intervalUs (default
 * 500 ms). With "restart": true it also writes startUs, the scene time of
 * the write, so a text effect plays its entrance again for the new text. When time goes backward (the preview starting its loop again)
 * every source starts over, seeded the same way, so a loop repeats.
 *
 *   #define NOCTURNE_FEED_IMPLEMENTATION
 *   #include "nocturne_feed.h"
 *   NocturneFeeds *feeds = nocturne_feeds_create(json);
 *   nocturne_feeds_run(feeds, scene, now);   before every advance
 *
 * Plain C99 on the public SDK. */
#ifndef NOCTURNE_FEED_H
#define NOCTURNE_FEED_H

#include <nocturne/scene.h>

typedef struct NocturneFeeds NocturneFeeds;

/* NULL when the description does not parse. */
NocturneFeeds *nocturne_feeds_create(const char *json);
void nocturne_feeds_destroy(NocturneFeeds *feeds);
/* Send what is due at now. A refused command is returned (the scene's
 * error says why) and the other sources still run. */
NtResult nocturne_feeds_run(NocturneFeeds *feeds, NtScene *scene, NtTimeUs now);
/* Why the last refused run failed: "<id>.<option>: <the scene's reason>", or "". */
const char *nocturne_feeds_error(const NocturneFeeds *feeds);

#endif

#ifdef NOCTURNE_FEED_IMPLEMENTATION
#ifndef NOCTURNE_FEED_DONE
#define NOCTURNE_FEED_DONE

#include <nocturne/json.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { NOCTURNE_FEED_HISTORY = 128, NOCTURNE_FEED_LINES = 32 };

typedef enum NocturneSource {
    NOCTURNE_WALK, NOCTURNE_SERIES, NOCTURNE_BARS, NOCTURNE_CLOCK, NOCTURNE_COUNTER, NOCTURNE_CYCLE,
    NOCTURNE_LOG, NOCTURNE_MESSAGES, NOCTURNE_FOLLOW
} NocturneSource;

typedef struct NocturneLive {
    char op[32], id[64], field[48], from[64], format[48], member[24], mode[24];
    NocturneSource source;
    double min, max, step;
    NtTimeUs interval;
    int count, line_count;
    bool round, restart;
    char *lines[NOCTURNE_FEED_LINES];
    char *colors[NOCTURNE_FEED_LINES];
    int color_count;
    /* state */
    uint32_t seed, random;
    NtTimeUs next, last;
    bool started;
    double value, values[NOCTURNE_FEED_HISTORY];
    int filled, tick;
    char *log[NOCTURNE_FEED_HISTORY];
} NocturneLive;

struct NocturneFeeds { NocturneLive *feed; int count; char error[300]; };

const char *nocturne_feeds_error(const NocturneFeeds *feeds) { return feeds ? feeds->error : ""; }

static char *nocturne_feed_dup(const char *text)
{
    const size_t n = strlen(text) + 1;
    char *copy = malloc(n);
    if (copy) memcpy(copy, text, n);
    return copy;
}

static void nocturne_feed_text(const NtJson *json, uint32_t at, const char *name, char *out, size_t capacity)
{
    const uint32_t member = nt_json_field(json, at, name);
    if (member == NT_JSON_NONE || nt_json_string(json, member, out, capacity, NULL) != NT_RESULT_OK) out[0] = 0;
}

static double nocturne_feed_number(const NtJson *json, uint32_t at, const char *name, double fallback)
{
    const uint32_t member = nt_json_field(json, at, name);
    if (member == NT_JSON_NONE) return fallback;
    const NtByteView span = nt_json_span(json, member);
    double value;
    return nt_json_decimal(span, &value) == NT_RESULT_OK ? value : fallback;
}

static int nocturne_feed_strings(const NtJson *json, uint32_t at, const char *name, char **out)
{
    const uint32_t list = nt_json_field(json, at, name);
    int n = 0;
    if (list == NT_JSON_NONE) return 0;
    for (uint32_t item = nt_json_first(json, list); item != NT_JSON_NONE && n < NOCTURNE_FEED_LINES; item = nt_json_after(json, list, item)) {
        char text[512];
        if (nt_json_string(json, item, text, sizeof text, NULL) == NT_RESULT_OK) out[n++] = nocturne_feed_dup(text);
    }
    return n;
}

NocturneFeeds *nocturne_feeds_create(const char *text)
{
    NtJson *json = NULL;
    const NtJsonLimits limits = {.bytes = 4u << 20, .tokens = 1u << 18, .depth = 16};
    if (nt_json_parse(NULL, (NtByteView){text, strlen(text)}, &limits, &json, NULL) != NT_RESULT_OK) return NULL;
    NocturneFeeds *feeds = calloc(1, sizeof *feeds);
    int n = 0;
    for (uint32_t at = nt_json_first(json, 0); at != NT_JSON_NONE; at = nt_json_after(json, 0, at)) ++n;
    if (feeds && n) feeds->feed = calloc((size_t)n, sizeof *feeds->feed);
    if (!feeds || (n && !feeds->feed)) { free(feeds); nt_json_destroy(json); return NULL; }
    static const char *const sources[] = {"walk", "series", "bars", "clock", "counter", "cycle", "log", "messages", "follow"};
    for (uint32_t at = nt_json_first(json, 0); at != NT_JSON_NONE; at = nt_json_after(json, 0, at)) {
        NocturneLive *f = &feeds->feed[feeds->count++];
        char source[24];
        nocturne_feed_text(json, at, "op", f->op, sizeof f->op);
        nocturne_feed_text(json, at, "id", f->id, sizeof f->id);
        nocturne_feed_text(json, at, "field", f->field, sizeof f->field);
        nocturne_feed_text(json, at, "from", f->from, sizeof f->from);
        nocturne_feed_text(json, at, "format", f->format, sizeof f->format);
        nocturne_feed_text(json, at, "member", f->member, sizeof f->member);
        nocturne_feed_text(json, at, "mode", f->mode, sizeof f->mode);
        nocturne_feed_text(json, at, "source", source, sizeof source);
        for (int k = 0; k < (int)(sizeof sources / sizeof sources[0]); ++k)
            if (!strcmp(source, sources[k])) f->source = (NocturneSource)k;
        f->min = nocturne_feed_number(json, at, "min", 0.0);
        f->max = nocturne_feed_number(json, at, "max", 100.0);
        f->step = nocturne_feed_number(json, at, "step", 1.0);
        f->interval = (NtTimeUs)nocturne_feed_number(json, at, "intervalUs", 500000.0);
        if (f->interval < 16000) f->interval = 16000;
        f->count = (int)nocturne_feed_number(json, at, "count", 24.0);
        if (f->count < 1) f->count = 1;
        if (f->count > NOCTURNE_FEED_HISTORY) f->count = NOCTURNE_FEED_HISTORY;
        const uint32_t round = nt_json_field(json, at, "round");
        f->round = round != NT_JSON_NONE && nt_json_token(json, round)->type == NT_JSON_TRUE;
        const uint32_t restart = nt_json_field(json, at, "restart");
        f->restart = restart != NT_JSON_NONE && nt_json_token(json, restart)->type == NT_JSON_TRUE;
        f->seed = (uint32_t)nocturne_feed_number(json, at, "seed", (double)(feeds->count * 7919 + 17));
        f->line_count = nocturne_feed_strings(json, at, "lines", f->lines);
        f->color_count = nocturne_feed_strings(json, at, "colors", f->colors);
        if (!f->member[0]) snprintf(f->member, sizeof f->member, "label");
        if (!f->format[0]) snprintf(f->format, sizeof f->format, "%%H:%%M:%%S");
    }
    nt_json_destroy(json);
    return feeds;
}

void nocturne_feeds_destroy(NocturneFeeds *feeds)
{
    if (!feeds) return;
    for (int i = 0; i < feeds->count; ++i) {
        NocturneLive *f = &feeds->feed[i];
        for (int k = 0; k < f->line_count; ++k) free(f->lines[k]);
        for (int k = 0; k < f->color_count; ++k) free(f->colors[k]);
        for (int k = 0; k < NOCTURNE_FEED_HISTORY; ++k) free(f->log[k]);
    }
    free(feeds->feed);
    free(feeds);
}

static double nocturne_feed_random(NocturneLive *f)
{
    uint32_t x = f->random ? f->random : 0x9e3779b9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    f->random = x;
    return (double)(x >> 8) / 16777216.0;
}

static double nocturne_feed_walk(NocturneLive *f, double v)
{
    v += (nocturne_feed_random(f) * 2.0 - 1.0) * f->step;
    if (v < f->min) v = f->min + (f->min - v);
    if (v > f->max) v = f->max - (v - f->max);
    if (v < f->min) v = f->min;
    return f->round ? floor(v + 0.5) : v;
}

typedef struct NocturneOut { char *text; size_t count, capacity; bool failed; } NocturneOut;

static void nocturne_put(NocturneOut *out, const char *text, size_t n)
{
    if (out->failed) return;
    if (out->count + n + 1 > out->capacity) {
        size_t capacity = out->capacity ? out->capacity * 2 : 1024;
        while (capacity < out->count + n + 1) capacity *= 2;
        char *grown = realloc(out->text, capacity);
        if (!grown) { out->failed = true; return; }
        out->text = grown;
        out->capacity = capacity;
    }
    memcpy(out->text + out->count, text, n);
    out->count += n;
    out->text[out->count] = 0;
}

static void nocturne_puts(NocturneOut *out, const char *text) { nocturne_put(out, text, strlen(text)); }

static void nocturne_number(NocturneOut *out, double v)
{
    char text[48];
    if (v == floor(v) && fabs(v) < 1e15) snprintf(text, sizeof text, "%.0f", v);
    else snprintf(text, sizeof text, "%.4g", v);
    nocturne_puts(out, text);
}

static void nocturne_string(NocturneOut *out, const char *text)
{
    nocturne_puts(out, "\"");
    for (const char *p = text; *p; ++p) {
        char escaped[8];
        if (*p == '"' || *p == '\\') { escaped[0] = '\\'; escaped[1] = *p; nocturne_put(out, escaped, 2); }
        else if ((unsigned char)*p < 0x20) { snprintf(escaped, sizeof escaped, "\\u%04x", (unsigned char)*p); nocturne_puts(out, escaped); }
        else nocturne_put(out, p, 1);
    }
    nocturne_puts(out, "\"");
}

/* A template with every "#" replaced by a number. */
static void nocturne_fill(NocturneLive *f, const char *line, char *out, size_t capacity)
{
    size_t n = 0;
    for (const char *p = line; *p && n + 24 < capacity; ++p) {
        if (*p != '#') { out[n++] = *p; continue; }
        const double v = f->min + nocturne_feed_random(f) * (f->max - f->min);
        n += (size_t)snprintf(out + n, capacity - n, "%.0f", v);
    }
    out[n] = 0;
}

/* What the person did to an element: its live selection (the property-backed
 * state a snapshot keeps) and its typed text (an editor's saved state). */
static int nocturne_selection(NtScene *scene, const char *id, char *typed, size_t capacity)
{
    NtJsonWriter *writer = NULL;
    NtJson *json = NULL;
    int selected = -1;
    if (typed) typed[0] = 0;
    if (nt_json_writer_create(NULL, 0, &writer) != NT_RESULT_OK) return -1;
    const NtJsonLimits limits = {.bytes = 64u << 20, .tokens = 1u << 22, .depth = 64};
    if (nt_scene_snapshot(scene, writer) == NT_RESULT_OK &&
        nt_json_parse(NULL, nt_json_writer_view(writer), &limits, &json, NULL) == NT_RESULT_OK) {
        const uint32_t live = nt_json_field(json, 0, "live");
        const uint32_t saved = live == NT_JSON_NONE ? NT_JSON_NONE : nt_json_field(json, live, "saved");
        const uint32_t state = saved == NT_JSON_NONE ? NT_JSON_NONE : nt_json_field(json, saved, id);
        if (typed && state != NT_JSON_NONE) nocturne_feed_text(json, state, "text", typed, capacity);
        const uint32_t elements = live == NT_JSON_NONE ? NT_JSON_NONE : nt_json_field(json, live, "elements");
        const uint32_t element = elements == NT_JSON_NONE ? NT_JSON_NONE : nt_json_field(json, elements, id);
        const uint32_t value = element == NT_JSON_NONE ? NT_JSON_NONE : nt_json_field(json, element, "selected");
        const uint32_t checked = element == NT_JSON_NONE ? NT_JSON_NONE : nt_json_field(json, element, "checked");
        if (value != NT_JSON_NONE) selected = (int)nocturne_feed_number(json, element, "selected", -1.0);
        else if (checked != NT_JSON_NONE) selected = nt_json_token(json, checked)->type == NT_JSON_TRUE;
        else {
            /* Not moved yet: the authored selection. */
            const uint32_t list = nt_json_field(json, 0, "elements");
            for (uint32_t e = list == NT_JSON_NONE ? NT_JSON_NONE : nt_json_first(json, list); e != NT_JSON_NONE; e = nt_json_after(json, list, e)) {
                char name[64];
                nocturne_feed_text(json, e, "id", name, sizeof name);
                if (strcmp(name, id)) continue;
                const uint32_t args = nt_json_field(json, e, "args");
                const uint32_t box = args == NT_JSON_NONE ? NT_JSON_NONE : nt_json_field(json, args, "checked");
                if (box != NT_JSON_NONE) selected = nt_json_token(json, box)->type == NT_JSON_TRUE;
                else if (args != NT_JSON_NONE) selected = (int)nocturne_feed_number(json, args, "selected", 0.0);
            }
        }
    }
    nt_json_destroy(json);
    nt_json_writer_destroy(writer);
    return selected;
}

static NtResult nocturne_feed_send(NocturneLive *f, NtScene *scene, NtTimeUs now)
{
    NocturneOut out = {0};
    nocturne_puts(&out, "{\"op\":");
    nocturne_string(&out, f->op);
    nocturne_puts(&out, ",\"id\":");
    nocturne_string(&out, f->id);
    nocturne_puts(&out, ",");
    nocturne_string(&out, f->field);
    nocturne_puts(&out, ":");
    char line[512];
    switch (f->source) {
    case NOCTURNE_WALK:
        f->value = f->tick ? nocturne_feed_walk(f, f->value) : (f->round ? floor((f->min + f->max) / 2 + 0.5) : (f->min + f->max) / 2);
        nocturne_number(&out, f->value);
        break;
    case NOCTURNE_SERIES:
        if (!f->tick) { f->value = (f->min + f->max) / 2; for (int k = 0; k < f->count; ++k) f->values[k] = f->value = nocturne_feed_walk(f, f->value); f->filled = f->count; }
        else {
            memmove(f->values, f->values + 1, (size_t)(f->count - 1) * sizeof f->values[0]);
            f->values[f->count - 1] = f->value = nocturne_feed_walk(f, f->value);
        }
        nocturne_puts(&out, "[");
        for (int k = 0; k < f->count; ++k) {
            nocturne_puts(&out, k ? ",{\"x\":" : "{\"x\":");
            nocturne_number(&out, (double)(f->tick + k));
            nocturne_puts(&out, ",\"y\":");
            nocturne_number(&out, f->values[k]);
            nocturne_puts(&out, "}");
        }
        nocturne_puts(&out, "]");
        break;
    case NOCTURNE_BARS:
        nocturne_puts(&out, "[");
        for (int k = 0; k < f->count; ++k) {
            f->values[k] = f->tick ? nocturne_feed_walk(f, f->values[k]) : f->min + (f->max - f->min) * (0.3 + 0.5 * nocturne_feed_random(f));
            nocturne_puts(&out, k ? ",{\"y\":" : "{\"y\":");
            nocturne_number(&out, f->values[k]);
            if (f->color_count) { nocturne_puts(&out, ",\"color\":"); nocturne_string(&out, f->colors[k % f->color_count]); }
            nocturne_puts(&out, "}");
        }
        nocturne_puts(&out, "]");
        break;
    case NOCTURNE_CLOCK: {
        const time_t wall = time(NULL);
        struct tm local;
        const struct tm *t = localtime(&wall);
        if (t) local = *t; else memset(&local, 0, sizeof local);
        if (!strftime(line, sizeof line, f->format, &local)) line[0] = 0;
        nocturne_string(&out, line);
        break;
    }
    case NOCTURNE_COUNTER:
        f->value = !f->tick ? f->min : f->value + f->step > f->max ? f->min : f->value + f->step;
        nocturne_number(&out, f->value);
        break;
    case NOCTURNE_CYCLE:
        nocturne_string(&out, f->line_count ? f->lines[f->tick % f->line_count] : "");
        break;
    case NOCTURNE_LOG: {
        const int fill = f->tick ? 1 : f->count;
        for (int k = 0; k < fill && f->line_count; ++k) {
            nocturne_fill(f, f->lines[(int)(nocturne_feed_random(f) * f->line_count) % f->line_count], line, sizeof line);
            free(f->log[NOCTURNE_FEED_HISTORY - 1]);
            memmove(f->log + 1, f->log, (NOCTURNE_FEED_HISTORY - 1) * sizeof f->log[0]);
            f->log[0] = nocturne_feed_dup(line);
        }
        char filter[128] = "";
        if (f->from[0]) nocturne_selection(scene, f->from, filter, sizeof filter);
        nocturne_puts(&out, "[");
        int shown = 0;
        for (int k = 0; k < NOCTURNE_FEED_HISTORY && f->log[k] && shown < f->count; ++k) {
            if (filter[0]) {
                bool found = false;
                for (const char *p = f->log[k]; *p && !found; ++p) {
                    size_t i = 0;
                    while (filter[i] && p[i] && (p[i] | 0x20) == (filter[i] | 0x20)) ++i;
                    found = !filter[i];
                }
                if (!found) continue;
            }
            nocturne_puts(&out, shown++ ? ",{" : "{");
            nocturne_string(&out, f->member);
            nocturne_puts(&out, ":");
            nocturne_string(&out, f->log[k]);
            nocturne_puts(&out, "}");
        }
        nocturne_puts(&out, "]");
        break;
    }
    case NOCTURNE_MESSAGES: {
        char head[96];
        nocturne_puts(&out, "[{\"id\":");
        nocturne_number(&out, (double)(f->tick + 1));
        nocturne_puts(&out, ",\"text\":");
        if (f->line_count) nocturne_fill(f, f->lines[f->tick % f->line_count], line, sizeof line); else line[0] = 0;
        nocturne_string(&out, line);
        snprintf(head, sizeof head, ",\"mode\":\"%s\",\"durationUs\":%lld}]", f->mode[0] ? f->mode : "fade", (long long)(f->interval * 9 / 10));
        nocturne_puts(&out, head);
        break;
    }
    case NOCTURNE_FOLLOW: {
        const int k = nocturne_selection(scene, f->from, NULL, 0);
        const char *line = k >= 0 && k < f->line_count ? f->lines[k] : "";
        double number;
        if (!strcmp(line, "true") || !strcmp(line, "false")) nocturne_puts(&out, line);
        else if (line[0] && nt_json_decimal((NtByteView){line, strlen(line)}, &number) == NT_RESULT_OK) nocturne_number(&out, number);
        else nocturne_string(&out, line);
        break;
    }
    }
    if (f->restart) {
        char start[48];
        snprintf(start, sizeof start, ",\"startUs\":%lld", (long long)now);
        nocturne_puts(&out, start);
    }
    nocturne_puts(&out, "}");
    ++f->tick;
    if (out.failed) { free(out.text); return NT_RESULT_ALLOCATION_FAILED; }
    const NtResult r = nt_scene_command(scene, (NtByteView){out.text, out.count});
    free(out.text);
    return r;
}

NtResult nocturne_feeds_run(NocturneFeeds *feeds, NtScene *scene, NtTimeUs now)
{
    NtResult status = NT_RESULT_OK;
    for (int i = 0; feeds && i < feeds->count; ++i) {
        NocturneLive *f = &feeds->feed[i];
        if (f->started && now < f->last) {
            /* Time went back: start over, the same way. */
            f->started = false;
            f->tick = 0;
            for (int k = 0; k < NOCTURNE_FEED_HISTORY; ++k) { free(f->log[k]); f->log[k] = NULL; }
        }
        if (!f->started) { f->started = true; f->random = f->seed * 2654435761u + 1u; f->next = now; }
        f->last = now;
        if (now < f->next) continue;
        f->next = now + f->interval;
        const NtResult r = nocturne_feed_send(f, scene, now);
        if (r != NT_RESULT_OK && status == NT_RESULT_OK) {
            status = r;
            snprintf(feeds->error, sizeof feeds->error, "%s.%s: %s", f->id, f->field, nt_scene_error(scene));
        }
    }
    return status;
}

#endif
#endif
