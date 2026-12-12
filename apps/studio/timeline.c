/* The timeline: every number that moves is a lane of keys over the loop. */
#include "studio.h"

#include <nocturne/animation.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { HIT_TIME = 200, HIT_KEY, HIT_PLAY, HIT_LOOP, HIT_LANE, HIT_NATURAL };

static const char *const easings[] = {"linear", "ease-in", "ease-out", "ease-in-out", "smooth", "smoother", "sine",
                                      "step-start", "step-end", "cubic-in-out", "bounce-out"};

static bool number_lane(const char *json, Lane *lane);

/* A colour whose channels (and alpha) are tracks: one key per time of the
 * first keyed channel, each channel sampled there. */
static bool color_lane(const char *json, Lane *lane)
{
    if (!json || json[0] != '{' || !strstr(json, "\"track\"")) return false;
    char *space = sj_get(json, "space"), name[24] = "";
    const int index = space && sj_string(space, name, sizeof name) ? color_space_index(name) : -1;
    free(space);
    if (index < 0) return false;
    const int count = color_channel_count(index);
    Lane parts[5];
    bool keyed[5] = {false};
    double fixed[5] = {0, 0, 0, 0, 1};
    int first = -1;
    for (int k = 0; k < 5; ++k) {
        if (k >= count && k < 4) continue;
        char path[24];
        if (k < 4) snprintf(path, sizeof path, "channels.%d", k);
        else snprintf(path, sizeof path, "alpha");
        char *value = sj_get(json, path);
        if (value && number_lane(value, &parts[k])) { keyed[k] = true; if (first < 0) first = k; }
        else if (value) sj_number(value, &fixed[k]);
        free(value);
    }
    if (first < 0) return false;
    memset(lane, 0, sizeof *lane);
    lane->color = true;
    lane->space = index;
    lane->gamut = 0;
    char *gamut = sj_get(json, "gamut");
    if (gamut && strstr(gamut, "reduce-chroma")) lane->gamut = 1;
    free(gamut);
    lane->count = parts[first].count;
    for (int i = 0; i < lane->count; ++i) {
        lane->keys[i] = parts[first].keys[i];
        const double at = (double)lane->keys[i].at_us / 1e6;
        for (int k = 0; k < 5; ++k) lane->keys[i].c[k] = keyed[k] ? lane_sample(&parts[k], at) : fixed[k];
    }
    return true;
}

/* Read the keys out of a value: {"track": ...}, the expression that wraps one, or a colour of tracks. */
bool lane_read(const char *json, Lane *lane)
{
    if (number_lane(json, lane)) { lane->color = false; return true; }
    return color_lane(json, lane);
}

static bool number_lane(const char *json, Lane *lane)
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
        lane->keys[lane->count++] = (Key){.at_us = (uint64_t)at, .value = value, .easing = easing};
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

/* One channel of a colour lane as a number lane. */
static Lane channel_of(const Lane *lane, int k)
{
    Lane one = *lane;
    one.color = false;
    for (int i = 0; i < one.count; ++i) one.keys[i].value = lane->keys[i].c[k];
    return one;
}

NtColor lane_sample_color(const Lane *lane, double seconds)
{
    NtColor color = {.space = (NtColorSpace)lane->space, .channel = {0, 0, 0, 0}, .alpha = 1};
    for (int k = 0; k < color_channel_count(lane->space); ++k) { const Lane one = channel_of(lane, k); color.channel[k] = lane_sample(&one, seconds); }
    const Lane alpha = channel_of(lane, 4);
    color.alpha = lane_sample(&alpha, seconds);
    return color;
}

char *lane_write_color(const Lane *lane)
{
    SjBuffer out = {0};
    sj_printf(&out, "{\"space\":\"%s\",\"channels\":[", color_space_name(lane->space));
    bool fades = false;
    for (int i = 0; i < lane->count; ++i) fades = fades || lane->keys[i].c[4] != lane->keys[0].c[4];
    for (int k = 0; k < 5; ++k) {
        if (k >= color_channel_count(lane->space) && k < 4) continue;
        if (k == 4) {
            sj_puts(&out, "],\"alpha\":");
            if (!fades) { char a[40]; sj_number_text(lane->keys[0].c[4], a, sizeof a); sj_puts(&out, a); continue; }
        } else if (k) sj_puts(&out, ",");
        const Lane one = channel_of(lane, k);
        char *track = lane_write(&one, false);
        sj_printf(&out, "{\"expression\":%s}", track ? track : "0");
        free(track);
    }
    /* A keyed colour is clipped into gamut: one that left it between keys would otherwise be refused at that time. */
    sj_printf(&out, ",\"gamut\":\"%s\"}", lane->gamut == 1 ? "reduce-chroma" : "clip");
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
    for (int i = 0; i < studio->lane_count; ++i)
        if (studio->lanes[i].geometry == geometry && !strcmp(studio->lanes[i].path, path)) return &studio->lanes[i].row;
    return NULL;
}

static void add_lane(Studio *studio, const char *value, const char *path, const char *label, const Field *field, bool geometry)
{
    if (studio->lane_count >= LANES_MAX) return;
    Lane *lane = &studio->lanes[studio->lane_count];
    if (!value || !lane_read(value, lane)) return;
    snprintf(lane->path, sizeof lane->path, "%s", path);
    lane->geometry = geometry;
    memset(&lane->row, 0, sizeof lane->row);
    lane->row.kind = ROW_VALUE;
    lane->row.geometry = geometry;
    lane->row.keyed = true;
    lane->row.field = field;
    lane->row.value_kind = field ? field->kind : FIELD_INTEGER;
    snprintf(lane->row.path, sizeof lane->row.path, "%s", path);
    snprintf(lane->row.label, sizeof lane->row.label, "%s", label);
    ++studio->lane_count;
}

/* Keyed numbers anywhere under fields: members, tuple positions, list rows. */
static void collect(Studio *studio, const char *target, const Field *fields, int count, const char *prefix, bool tuple, int depth)
{
    for (int i = 0; i < count && studio->lane_count < LANES_MAX; ++i) {
        const Field *field = &fields[i];
        char path[112];
        if (tuple) snprintf(path, sizeof path, "%s.%d", prefix, i);
        else snprintf(path, sizeof path, "%s%s%s", prefix, *prefix ? "." : "", field->name);
        char *value = sj_get(target, path);
        if (!value) continue;
        if (field->list) {
            for (int k = 0; k < 256 && depth < 6; ++k) {
                char item[112], at[16];
                snprintf(at, sizeof at, "%d", k);
                char *entry = sj_get(value, at);
                if (!entry) break;
                free(entry);
                snprintf(item, sizeof item, "%s.%d", path, k);
                if (field->kind == FIELD_OBJECT || field->kind == FIELD_TUPLE)
                    collect(studio, target, field->fields, field->field_count, item, field->kind == FIELD_TUPLE, depth + 1);
            }
        } else if ((field->kind == FIELD_NUMBER || field->kind == FIELD_INTEGER || field->kind == FIELD_COLOR) && strstr(value, "\"track\""))
            add_lane(studio, value, path, path, field, false);
        else if ((field->kind == FIELD_OBJECT || field->kind == FIELD_TUPLE) && depth < 6)
            collect(studio, target, field->fields, field->field_count, path, field->kind == FIELD_TUPLE, depth + 1);
        free(value);
    }
}

void lanes_build(Studio *studio)
{
    studio->lane_count = 0;
    if (studio->selected < 0 || studio->selected >= studio->project.count) return;
    const Piece *piece = &studio->project.pieces[studio->selected];
    static const char *const names[4] = {"x", "y", "width", "height"};
    if (studio->part < 0)
        for (int i = 0; i < 4 && piece->motion; ++i) {
            char *track = sj_get(piece->motion, names[i]);
            add_lane(studio, track, names[i], names[i], NULL, true);
            free(track);
        }
    const Op *op;
    char **target = desk_target(studio, &op);
    if (op) collect(studio, *target, op->fields, op->field_count, "", false, 0);
}

void lanes_collect(Studio *studio) { lanes_build(studio); }

/* ---- editing keys ---------------------------------------------------- */

typedef struct LaneChange { const Row *row; Lane lane; bool constant; double value; NtColor color; } LaneChange;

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
    if (change->row->value_kind == FIELD_COLOR) value = change->constant ? color_write(change->color, change->color.space, -1) : lane_write_color(&change->lane);
    else if (change->constant) value = sj_dup(number);
    else {
        char *track = lane_write(&change->lane, integer);
        SjBuffer out = {0};
        sj_printf(&out, "{\"expression\":%s}", track ? track : "0");
        free(track);
        value = sj_take(&out);
    }
    char **target = desk_target(studio, NULL);
    char *fields = value ? sj_set(*target, change->row->path, value) : NULL;
    if (fields) { free(*target); *target = fields; }
    free(value);
}

static bool current_lane(const Studio *studio, const Row *row, Lane *lane)
{
    const Piece *piece = &studio->project.pieces[studio->selected];
    char *value = row->geometry ? (piece->motion ? sj_get(piece->motion, row->path) : NULL) : sj_get(*desk_target((Studio *)studio, NULL), row->path);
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

static int insert_key(Lane *lane, uint64_t at, double value)
{
    const int near = key_near(lane, at);
    if (near >= 0) { lane->keys[near].value = value; return near; }
    if (lane->count >= KEYS_MAX) return -1;
    int index = 0;
    while (index < lane->count && lane->keys[index].at_us < at) ++index;
    memmove(&lane->keys[index + 1], &lane->keys[index], (size_t)(lane->count - index) * sizeof(Key));
    lane->keys[index] = (Key){.at_us = at, .value = value, .easing = index > 0 ? lane->keys[index - 1].easing : 2};
    ++lane->count;
    return index;
}

/* A colour key: the colour in the lane's space. */
static void insert_color(Lane *lane, uint64_t at, NtColor color)
{
    NtColor in = color;
    if ((int)color.space != lane->space) nt_color_convert(color, (NtColorSpace)lane->space, NT_GAMUT_CLIP, &in);
    const int index = insert_key(lane, at, 0.0);
    if (index < 0) return;
    for (int k = 0; k < 4; ++k) lane->keys[index].c[k] = in.channel[k];
    lane->keys[index].c[4] = in.alpha;
}

void key_set_color(Studio *studio, const Row *row, const char *value)
{
    LaneChange change = {.row = row};
    NtColor color;
    if (!color_read(value, &color, NULL, NULL)) { studio_status(studio, true, "%s: not a colour.", row->label); return; }
    if (!current_lane(studio, row, &change.lane) || !change.lane.color) { change.constant = true; change.color = color; }
    else insert_color(&change.lane, (uint64_t)(studio->playhead * 1e6 + 0.5), color);
    stage_try(studio, apply_lane, &change, row->label);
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
    if (studio->selected < 0 || row->kind != ROW_VALUE || row->special || row->resource) return;
    const uint64_t at = (uint64_t)(studio->playhead * 1e6 + 0.5);
    LaneChange change = {.row = row};
    if (row->value_kind == FIELD_COLOR) {
        if (row->moving) { studio_status(studio, true, "%s moves with an expression of its own.", row->label); return; }
        char *shown = form_value(studio, row);
        NtColor color = {.space = NT_COLOR_SRGB, .channel = {1, 1, 1, 0}, .alpha = 1};
        bool hex = true;
        if (!shown && row->field && row->field->fallback[0]) shown = sj_dup(row->field->fallback);
        if (shown) color_read(shown, &color, NULL, &hex);
        free(shown);
        if (!current_lane(studio, row, &change.lane) || !change.lane.color) {
            /* The first key: the colour as it stands, keyed in its own space (OKLCH for a hex colour, where hues travel evenly). */
            memset(&change.lane, 0, sizeof change.lane);
            change.lane.color = true;
            change.lane.space = hex ? NT_COLOR_OKLCH : (int)color.space;
            insert_color(&change.lane, at, color);
            studio_status(studio, false, "%s is keyed. Move the playhead, change the colour, and it moves.", row->label);
        } else {
            const int near = key_near(&change.lane, at);
            if (near < 0) insert_color(&change.lane, at, lane_sample_color(&change.lane, studio->playhead));
            else {
                change.color = lane_sample_color(&change.lane, studio->playhead);
                memmove(&change.lane.keys[near], &change.lane.keys[near + 1], (size_t)(change.lane.count - near - 1) * sizeof(Key));
                if (--change.lane.count == 0) change.constant = true;
            }
        }
        stage_try(studio, apply_lane, &change, row->label);
        return;
    }
    if (row->value_kind != FIELD_NUMBER && row->value_kind != FIELD_INTEGER) return;
    char *shown = form_value(studio, row);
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
    /* The length: click to type it, arrows step it while focused. */
    char loop_text[32], number[24];
    sj_number_text(floor(loop * 100.0 + 0.5) / 100.0, number, sizeof number);
    if (studio->length_typing) snprintf(loop_text, sizeof loop_text, " %s\xe2\x96\x8f s ", studio->length_text);
    else snprintf(loop_text, sizeof loop_text, " %s s %s", number, studio->length_focus ? "\xe2\x87\x85 " : "");
    const int lw = nk_measure(loop_text, 0);
    nk_fill(ink, tx, y, lw, 1, studio->length_focus ? (studio->length_typing ? s->ink : nk_alpha(s->c, 0.85)) : s->raised);
    nk_text(ink, tx, y, loop_text, studio->length_focus && !studio->length_typing ? s->ink : s->text);
    nk_hits_add(&studio->hits, ink, tx, y, lw, 1, HIT_LOOP, 0);
    tx += lw + 1;
    /* The natural loop, offered when it differs. */
    if (studio->natural > 0.0 && fabs(studio->natural - loop) > 0.0005) {
        char offer[40];
        sj_number_text(studio->natural, number, sizeof number);
        snprintf(offer, sizeof offer, " loop %s s ", number);
        nk_fill(ink, tx, y, nk_measure(offer, 0), 1, nk_alpha(s->raised, 0.95));
        nk_text(ink, tx, y, offer, s->c);
        nk_hits_add(&studio->hits, ink, tx, y, nk_measure(offer, 0), 1, HIT_NATURAL, 0);
        tx += nk_measure(offer, 0) + 1;
    }
    const char *hint = studio->length_focus ? "type a length, or up and down to step it (shift: 10 s) \xc2\xb7 enter keeps it"
                     : studio->lane_count ? "drag a key to retime it \xc2\xb7 click one to change its easing"
                                          : "focus a number on the desk and press K (or click \xe2\x97\x87) to key it";
    if (x + w - 2 - nk_measure(hint, 0) > tx + 2) nk_text(ink, x + w - 2 - nk_measure(hint, 0), y, hint, s->faint);

    /* The ruler and the lanes share one time axis. */
    const int label_w = w >= 70 ? 16 : 9, lane_x = x + 2 + label_w, lane_w = w - label_w - 5;
    studio->lane_x = lane_x;
    studio->lane_w = lane_w;
    if (lane_w < 8) return;
    for (int i = 0; i <= lane_w; ++i) nk_glyph(ink, lane_x + i, y + 1, "\xe2\x94\x80", s->line, none);
    const double per_mark = loop > 600.0 ? 60.0 : loop > 120.0 ? 10.0 : loop > 40.0 ? 5.0 : loop > 12.0 ? 2.0 : loop > 6.0 ? 1.0 : 0.5;
    for (double t = 0.0; t <= loop + 1e-9; t += per_mark) {
        const int at = lane_x + (int)(t / loop * lane_w + 0.5);
        const bool whole = t == floor(t);
        nk_glyph(ink, at, y + 1, whole ? "\xe2\x94\xac" : "\xe2\x95\xb7", whole ? s->dim : s->line, none);
        const double label_every = per_mark * (lane_w / loop * per_mark >= 6.0 ? 1.0 : lane_w / loop * per_mark >= 1.5 ? 5.0 : 10.0);
        if (whole && fmod(t, label_every) < 1e-9 && at + 4 < lane_x + lane_w) nk_textf(ink, at + 1, y + 1, s->faint, "%.0fs", t);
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
        int beyond = 0;
        for (int k = 0; k < lane->count; ++k) {
            const int kx = lane_x + (int)(lane->keys[k].at_us / 1e6 / loop * lane_w + 0.5);
            if (kx > lane_x + lane_w) { ++beyond; continue; }
            const bool chosen = studio->key_lane == l && studio->key_index == k;
            NtRgba tint = chosen ? s->bright : s->d;
            if (lane->color && !chosen) {
                /* A colour key is drawn in its colour. */
                const NtColor c = {.space = (NtColorSpace)lane->space, .channel = {lane->keys[k].c[0], lane->keys[k].c[1], lane->keys[k].c[2], lane->keys[k].c[3]}, .alpha = 1};
                NtRgba rgba;
                if (nt_color_to_rgba(c, NT_GAMUT_CLIP, &rgba) == NT_RESULT_OK) tint = rgba;
            }
            nk_glyph(ink, kx, ly, "\xe2\x97\x86", tint, none);
            nk_hits_add(&studio->hits, ink, kx, ly, 1, 1, HIT_KEY, l * 100 + k);
        }
        /* Keys past a shortened end are kept: they play again when the timeline grows. */
        if (beyond) nk_textf(ink, lane_x + lane_w + 1, ly, s->warn, "+%d\xe2\x80\xba", beyond);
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
int timeline_hit_natural(void) { return HIT_NATURAL; }

/* How many keys of the selection lie past the end. */
static int keys_beyond(const Studio *studio, double seconds)
{
    int n = 0;
    for (int l = 0; l < studio->lane_count; ++l)
        for (int k = 0; k < studio->lanes[l].count; ++k) n += studio->lanes[l].keys[k].at_us > (uint64_t)(seconds * 1e6 + 0.5);
    return n;
}

void timeline_length(Studio *studio, double seconds)
{
    seconds = nk_clamp(floor(seconds * 1000.0 + 0.5) / 1000.0, 0.5, 3600.0);
    studio->project.seconds = seconds;
    studio->project.seconds_chosen = true;
    if (studio->playhead > seconds) studio->playhead = studio->play_from = 0.0;
    studio->rebuild = true;
    history_push(&studio->history, &studio->project);
    studio->unsaved = studio->edited = true;
    studio->code_stale = true;
    char number[24];
    sj_number_text(seconds, number, sizeof number);
    const int beyond = keys_beyond(studio, seconds);
    if (beyond) studio_status(studio, false, "The timeline is %s s. %d key%s past the end %s kept.", number, beyond, beyond == 1 ? "" : "s", beyond == 1 ? "is" : "are");
    else studio_status(studio, false, "The timeline is %s s.", number);
}

void timeline_settle(Studio *studio)
{
    studio->natural = project_natural_loop(&studio->project);
    if (studio->project.seconds_chosen) return;
    const double length = studio->natural > 0.0 && studio->natural < 60.0 ? studio->natural : 60.0;
    if (fabs(length - studio->project.seconds) > 1e-9) {
        studio->project.seconds = length;
        if (studio->playhead > length) studio->playhead = studio->play_from = 0.0;
        studio->rebuild = true;
    }
}

/* Keys for the focused length. True when it used the key. */
bool timeline_key(Studio *studio, const NtEvent *event)
{
    if (!studio->length_focus) return false;
    const uint32_t code = event->data.key.key;
    const double step = (event->data.key.modifiers & NT_MOD_SHIFT) ? 10.0 : 1.0;
    if (studio->length_typing) {
        const size_t n = strlen(studio->length_text);
        if (code == NT_KEY_ENTER) {
            double seconds;
            studio->length_typing = false;
            if (sj_number(studio->length_text, &seconds) && seconds > 0.0) timeline_length(studio, seconds);
            else studio_status(studio, true, "The length is a number of seconds.");
        } else if (code == NT_KEY_ESCAPE) studio->length_typing = false;
        else if (code == NT_KEY_BACKSPACE) { if (n) studio->length_text[n - 1] = 0; }
        else if (((code >= '0' && code <= '9') || code == '.') && n + 1 < sizeof studio->length_text) {
            studio->length_text[n] = (char)code;
            studio->length_text[n + 1] = 0;
        }
        return true;
    }
    if (code == NT_KEY_UP || code == NT_KEY_RIGHT) { timeline_length(studio, studio->project.seconds + step); return true; }
    if (code == NT_KEY_DOWN || code == NT_KEY_LEFT) { timeline_length(studio, studio->project.seconds - step); return true; }
    if (code == NT_KEY_ESCAPE || code == NT_KEY_ENTER) { studio->length_focus = false; return true; }
    if ((code >= '0' && code <= '9') || code == '.') {
        studio->length_typing = true;
        studio->length_text[0] = (char)code;
        studio->length_text[1] = 0;
        return true;
    }
    return false;
}
