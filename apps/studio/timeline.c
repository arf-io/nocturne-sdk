/* The timeline: every number that moves is a lane of keys over the loop. */
#include "studio.h"

#include <nocturne/animation.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HIT_TIME = 200, HIT_KEY, HIT_PLAY, HIT_LOOP, HIT_LANE };

static const char *const easings[] = {"linear", "ease-in", "ease-out", "ease-in-out", "smooth", "smoother", "sine",
                                      "step-start", "step-end", "cubic-in-out", "bounce-out"};

/* Read the keys out of a value: {"track": ...}, or the expression that wraps one. */
bool lane_read(const char *json, Lane *lane)
{
    static const char *const routes[] = {"track.keys", "expression.track.keys", "expression.round.track.keys"};
    char *keys = NULL;
    for (size_t i = 0; i < 3 && !keys; ++i) keys = sj_get(json, routes[i]);
    if (!keys) return false;
    lane->count = 0;
    for (int i = 0; i < KEYS_MAX; ++i) {
        char path[32], name[24];
        double value, at = 0.0;
        snprintf(path, sizeof path, "%d.value", i);
        char *text = sj_get(keys, path);
        if (!text || !sj_number(text, &value)) { free(text); break; }
        free(text);
        snprintf(path, sizeof path, "%d.atUs", i);
        text = sj_get(keys, path);
        if (text) sj_number(text, &at);
        free(text);
        int easing = 0;
        snprintf(path, sizeof path, "%d.easing", i);
        text = sj_get(keys, path);
        if (text && sj_string(text, name, sizeof name))
            for (int k = 0; k < 11; ++k)
                if (!strcmp(name, easings[k])) easing = k;
        free(text);
        lane->keys[lane->count++] = (Key){(uint64_t)at, value, easing};
    }
    free(keys);
    return lane->count > 0;
}

char *lane_write(const Lane *lane, bool integer)
{
    SjBuffer out = {0};
    sj_puts(&out, integer ? "{\"round\":{\"track\":{\"keys\":[" : "{\"track\":{\"keys\":[");
    for (int i = 0; i < lane->count; ++i) {
        char value[48];
        sj_number_text(lane->keys[i].value, value, sizeof value);
        sj_printf(&out, "%s{\"atUs\":%llu,\"value\":%s", i ? "," : "", (unsigned long long)lane->keys[i].at_us, value);
        if (lane->keys[i].easing) sj_printf(&out, ",\"easing\":\"%s\"", easings[lane->keys[i].easing]);
        sj_puts(&out, "}");
    }
    sj_puts(&out, integer ? "]}}}" : "]}}");
    return sj_take(&out);
}

double lane_sample(const Lane *lane, double seconds)
{
    if (!lane->count) return 0.0;
    NtKeyframe keys[KEYS_MAX];
    const uint64_t first = lane->keys[0].at_us;
    for (int i = 0; i < lane->count; ++i)
        keys[i] = (NtKeyframe){lane->keys[i].at_us - first, lane->keys[i].value, (NtEasing)lane->keys[i].easing};
    const NtKeyframeTrack track = {keys, (size_t)lane->count, first, NT_ONCE};
    NtAnimationSample sample;
    if (nt_keyframes_sample(&track, (uint64_t)(seconds * 1e6 + 0.5), &sample) != NT_OK) return lane->keys[0].value;
    return sample.value;
}

static const Row *find_row(const Studio *studio, const char *path, bool geometry)
{
    for (int i = 0; i < studio->row_count; ++i)
        if (studio->rows[i].kind == ROW_VALUE && studio->rows[i].geometry == geometry && !strcmp(studio->rows[i].path, path))
            return &studio->rows[i];
    return NULL;
}

void lanes_build(Studio *studio)
{
    studio->lane_count = 0;
    if (studio->selected < 0 || studio->selected >= studio->project.count) return;
    const Piece *piece = &studio->project.pieces[studio->selected];
    for (int i = 0; i < studio->row_count && studio->lane_count < LANES_MAX; ++i) {
        const Row *row = &studio->rows[i];
        if (row->kind != ROW_VALUE || !row->keyed) continue;
        Lane *lane = &studio->lanes[studio->lane_count];
        char *value = row->geometry ? (piece->motion ? sj_get(piece->motion, row->path) : NULL) : sj_get(piece->fields, row->path);
        if (value && lane_read(value, lane)) {
            snprintf(lane->path, sizeof lane->path, "%s", row->path);
            lane->geometry = row->geometry;
            ++studio->lane_count;
        }
        free(value);
    }
}

/* ---- editing keys ---------------------------------------------------- */

typedef struct LaneChange { const Row *row; Lane lane; bool constant; double value; } LaneChange;

static void apply_lane(Studio *studio, void *context)
{
    const LaneChange *change = context;
    Piece *piece = &studio->project.pieces[studio->selected];
    const bool integer = change->row->value_kind == FIELD_INTEGER;
    char number[48];
    sj_number_text(integer ? floor(change->value + 0.5) : change->value, number, sizeof number);
    if (change->row->geometry) {
        char *track = change->constant ? NULL : lane_write(&change->lane, false);
        char *motion = sj_set(piece->motion ? piece->motion : "{}", change->row->path, track);
        piece_set_motion(piece, motion ? motion : "{}");
        free(motion);
        free(track);
        if (change->constant || change->lane.count) {
            const double v = change->constant ? change->value : change->lane.keys[0].value;
            const int cells = (int)floor(v + 0.5);
            if (!strcmp(change->row->path, "x")) piece->x = cells;
            else if (!strcmp(change->row->path, "y")) piece->y = cells;
            else if (!strcmp(change->row->path, "width")) piece->w = cells < 1 ? 1 : cells;
            else piece->h = cells < 1 ? 1 : cells;
        }
        return;
    }
    char *value;
    if (change->constant) value = sj_dup(number);
    else {
        char *track = lane_write(&change->lane, integer);
        SjBuffer out = {0};
        sj_printf(&out, "{\"expression\":%s}", track ? track : "0");
        free(track);
        value = sj_take(&out);
    }
    char *fields = value ? sj_set(piece->fields, change->row->path, value) : NULL;
    if (fields) { free(piece->fields); piece->fields = fields; }
    free(value);
}

static bool current_lane(const Studio *studio, const Row *row, Lane *lane)
{
    const Piece *piece = &studio->project.pieces[studio->selected];
    char *value = row->geometry ? (piece->motion ? sj_get(piece->motion, row->path) : NULL) : sj_get(piece->fields, row->path);
    const bool ok = value && lane_read(value, lane);
    free(value);
    return ok;
}

static int key_near(const Lane *lane, uint64_t at)
{
    for (int i = 0; i < lane->count; ++i) {
        const uint64_t k = lane->keys[i].at_us;
        if ((k > at ? k - at : at - k) <= 20000) return i;
    }
    return -1;
}

static void insert_key(Lane *lane, uint64_t at, double value)
{
    const int near = key_near(lane, at);
    if (near >= 0) { lane->keys[near].value = value; return; }
    if (lane->count >= KEYS_MAX) return;
    int index = 0;
    while (index < lane->count && lane->keys[index].at_us < at) ++index;
    memmove(&lane->keys[index + 1], &lane->keys[index], (size_t)(lane->count - index) * sizeof(Key));
    lane->keys[index] = (Key){at, value, index > 0 ? lane->keys[index - 1].easing : 2};
    ++lane->count;
}

void key_set(Studio *studio, const Row *row, double value)
{
    LaneChange change = {.row = row, .value = value};
    if (!current_lane(studio, row, &change.lane)) { change.constant = true; }
    else insert_key(&change.lane, (uint64_t)(studio->playhead * 1e6 + 0.5), value);
    stage_try(studio, apply_lane, &change, row->label);
}

void key_toggle(Studio *studio, const Row *row)
{
    if (studio->selected < 0 || row->kind != ROW_VALUE) return;
    if (row->value_kind != FIELD_NUMBER && row->value_kind != FIELD_INTEGER) return;
    const uint64_t at = (uint64_t)(studio->playhead * 1e6 + 0.5);
    LaneChange change = {.row = row};
    char *shown = desk_value(studio, row);
    double value = 0.0;
    if (shown) sj_number(shown, &value);
    free(shown);
    change.value = value;
    if (!current_lane(studio, row, &change.lane)) {
        /* The first key: the value as it stands, at the playhead. */
        change.lane.count = 0;
        insert_key(&change.lane, at, value);
        studio_status(studio, false, "%s is keyed. Move the playhead, change the value, and it moves.", row->label);
    } else {
        const int near = key_near(&change.lane, at);
        if (near < 0) insert_key(&change.lane, at, value);
        else {
            memmove(&change.lane.keys[near], &change.lane.keys[near + 1], (size_t)(change.lane.count - near - 1) * sizeof(Key));
            if (--change.lane.count == 0) change.constant = true;
        }
    }
    stage_try(studio, apply_lane, &change, row->label);
}

/* Move a key in time (dragging on the timeline). */
void key_move(Studio *studio, int lane_index, int key_index, double seconds)
{
    if (lane_index < 0 || lane_index >= studio->lane_count) return;
    const Lane *source = &studio->lanes[lane_index];
    const Row *row = find_row(studio, source->path, source->geometry);
    if (!row || key_index < 0 || key_index >= source->count) return;
    LaneChange change = {.row = row, .lane = *source};
    uint64_t at = (uint64_t)(nk_clamp(seconds, 0.0, studio->project.seconds) * 1e6 + 0.5);
    at = at / 50000 * 50000;
    const uint64_t low = key_index > 0 ? change.lane.keys[key_index - 1].at_us + 50000 : 0;
    if (at < low) at = low;
    if (key_index + 1 < change.lane.count && at + 50000 > change.lane.keys[key_index + 1].at_us)
        at = change.lane.keys[key_index + 1].at_us - 50000;
    if (at == change.lane.keys[key_index].at_us) return;
    change.lane.keys[key_index].at_us = at;
    change.value = change.lane.keys[0].value;
    stage_try(studio, apply_lane, &change, row->label);
}

void key_ease(Studio *studio, int lane_index, int key_index)
{
    if (lane_index < 0 || lane_index >= studio->lane_count) return;
    const Lane *source = &studio->lanes[lane_index];
    const Row *row = find_row(studio, source->path, source->geometry);
    if (!row || key_index < 0 || key_index >= source->count) return;
    LaneChange change = {.row = row, .lane = *source};
    change.lane.keys[key_index].easing = (change.lane.keys[key_index].easing + 1) % 11;
    change.value = change.lane.keys[0].value;
    if (stage_try(studio, apply_lane, &change, row->label))
        studio_status(studio, false, "easing: %s", easings[change.lane.keys[key_index].easing]);
}

/* ---- painting -------------------------------------------------------- */

void timeline_paint(Studio *studio, const NkInk *ink, int x, int y, int w, int h)
{
    const NkStory *s = nk_now();
    const NtRgba none = {0, 0, 0, 0};
    nk_glass(ink, x, y, w, h, s->deep, 0.80);
    const double loop = studio->project.seconds;
    /* Transport. */
    const char *play = studio->playing ? " \xe2\x96\xa0 pause " : " \xe2\x96\xb6 play  ";
    nk_fill(ink, x + 2, y, nk_measure(play, 0), 1, studio->playing ? nk_alpha(s->c, 0.9) : s->raised);
    nk_text(ink, x + 2, y, play, studio->playing ? s->ink : s->text);
    nk_hits_add(&studio->hits, ink, x + 2, y, nk_measure(play, 0), 1, HIT_PLAY, 0);
    int tx = x + 4 + nk_measure(play, 0);
    tx += nk_textf(ink, tx, y, s->bright, "%.2f", studio->playhead) + 1;
    tx += nk_text(ink, tx, y, "s  of", s->dim) + 1;
    char loop_text[24];
    snprintf(loop_text, sizeof loop_text, " %.0f s ", loop);
    nk_fill(ink, tx, y, nk_measure(loop_text, 0), 1, s->raised);
    nk_text(ink, tx, y, loop_text, s->text);
    nk_hits_add(&studio->hits, ink, tx, y, nk_measure(loop_text, 0), 1, HIT_LOOP, 0);
    const char *hint = studio->lane_count ? "drag a key to retime it \xc2\xb7 click one to change its easing"
                                          : "focus a number on the desk and press K (or click \xe2\x97\x87) to key it";
    if (x + w - 2 - nk_measure(hint, 0) > tx + 12) nk_text(ink, x + w - 2 - nk_measure(hint, 0), y, hint, s->faint);

    /* The ruler and the lanes share one time axis. */
    const int label_w = 16, lane_x = x + 2 + label_w, lane_w = w - label_w - 5;
    studio->lane_x = lane_x;
    studio->lane_w = lane_w;
    if (lane_w < 8) return;
    for (int i = 0; i <= lane_w; ++i) nk_glyph(ink, lane_x + i, y + 1, "\xe2\x94\x80", s->line, none);
    const double per_mark = loop > 12.0 ? 2.0 : loop > 6.0 ? 1.0 : 0.5;
    for (double t = 0.0; t <= loop + 1e-9; t += per_mark) {
        const int at = lane_x + (int)(t / loop * lane_w + 0.5);
        const bool whole = t == floor(t);
        nk_glyph(ink, at, y + 1, whole ? "\xe2\x94\xac" : "\xe2\x95\xb7", whole ? s->dim : s->line, none);
        if (whole && at + 4 < lane_x + lane_w) nk_textf(ink, at + 1, y + 1, s->faint, "%.0fs", t);
    }
    nk_hits_add(&studio->hits, ink, lane_x, y + 1, lane_w + 1, h - 1, HIT_TIME, 0);
    for (int l = 0; l < studio->lane_count && l + 2 < h; ++l) {
        const Lane *lane = &studio->lanes[l];
        const int ly = y + 2 + l;
        const NkType label = {.fg = s->text, .max = label_w - 1};
        nk_type(ink, x + 2, ly, lane->path, &label);
        for (int i = 0; i <= lane_w; ++i) nk_glyph(ink, lane_x + i, ly, "\xc2\xb7", s->line, none);
        /* The span the keys cover reads as a bar. */
        if (lane->count > 1) {
            const int a = (int)(lane->keys[0].at_us / 1e6 / loop * lane_w + 0.5), b = (int)(lane->keys[lane->count - 1].at_us / 1e6 / loop * lane_w + 0.5);
            for (int i = a; i <= b && i <= lane_w; ++i) nk_glyph(ink, lane_x + i, ly, "\xe2\x94\x80", nk_mix(s->line, s->d, 0.6), none);
        }
        for (int k = 0; k < lane->count; ++k) {
            const int kx = lane_x + (int)(lane->keys[k].at_us / 1e6 / loop * lane_w + 0.5);
            if (kx > lane_x + lane_w) continue;
            const bool chosen = studio->key_lane == l && studio->key_index == k;
            nk_glyph(ink, kx, ly, "\xe2\x97\x86", chosen ? s->bright : s->d, none);
            nk_hits_add(&studio->hits, ink, kx, ly, 1, 1, HIT_KEY, l * 100 + k);
        }
    }
    if (!studio->lane_count) {
        const NkType quiet = {.fg = s->faint, .max = lane_w};
        nk_type(ink, lane_x, y + 3, "Nothing moves yet.", &quiet);
    }
    /* The playhead. */
    const int px = lane_x + (int)(nk_clamp(studio->playhead / loop, 0.0, 1.0) * lane_w + 0.5);
    for (int j = 1; j < h; ++j) nk_glyph(ink, px, y + j, j == 1 ? "\xe2\x96\xbc" : "\xe2\x94\x82", s->c, none);
}

int timeline_hit_time(void) { return HIT_TIME; }
int timeline_hit_key(void) { return HIT_KEY; }
int timeline_hit_play(void) { return HIT_PLAY; }
int timeline_hit_loop(void) { return HIT_LOOP; }
