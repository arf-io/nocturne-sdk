/* Palettes: the feed. The SDK's forty-eight named palettes (palettes/
 * nocturne.json), each a handful of colours with a background and an ink:
 * the chosen one as a moving field, as swatches with their values, as a
 * smooth ramp and as a chart, and all of them side by side. They are read
 * from the screen's own document, which holds them as a palette set. The
 * room moves on to the next by itself until one is chosen.
 *
 * Colours are sent as numbers (0xRRGGBB) and hex is written without a "#",
 * so that the palettes stay themselves when the Gallery redraws every
 * exhibit in one page palette (it maps "#rrggbb" text). */
#include "exhibit_embed.h"

#include <nocturne/json.h>
#include <nocturne/paint_sample.h>
#include <nocturne/palette.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_ACKS = 64, MAX_COLUMNS = 512, NAME_COLUMNS = 16, BAND_COLUMNS = 9, TEXT = 48 << 10, SPANS = 256 << 10 };
#define CHANGE_US 4000000   /* how long each palette stays until one is chosen */
#define CHART_US 80000

typedef struct Room {
    NtPaletteSet *set;
    NtJsonWriter *writer;
    char *text, *spans;
    int shown, wanted;
    bool chosen;
    NtCellSize laid;
    NtTimeUs turned, charted, last_read;
    uint64_t last_intent;
} Room;

static unsigned hex(NtRgba c) { return (unsigned)c.red << 16 | (unsigned)c.green << 8 | c.blue; }
static double luma(NtRgba c) { return .2126 * c.red + .7152 * c.green + .0722 * c.blue; }

/* The palette set the document holds. */
static NtPaletteSet *palettes_of(const char *document)
{
    NtJson *json = NULL;
    NtPaletteSet *set = NULL;
    const NtJsonLimits limits = {.bytes = (size_t)1 << 20, .tokens = (size_t)1 << 16, .depth = 64};
    if (nt_json_parse(NULL, (NtByteView){document, strlen(document)}, &limits, &json, NULL)) return NULL;
    const uint32_t steps = nt_json_field(json, 0, "steps");
    for (uint32_t i = steps == NT_JSON_NONE ? NT_JSON_NONE : nt_json_first(json, steps); i != NT_JSON_NONE && !set; i = nt_json_after(json, steps, i)) {
        const uint32_t op = nt_json_field(json, i, "op"), list = nt_json_field(json, i, "json");
        if (op == NT_JSON_NONE || list == NT_JSON_NONE || !nt_json_string_equal(json, op, "palette-set")) continue;
        const NtJsonToken *token = nt_json_token(json, list);
        (void)nt_palette_set_decode_json((NtByteView){document + token->start, token->end - token->start}, NULL, NULL, &set);
    }
    nt_json_destroy(json);
    return set;
}

static void close_room(Exhibit *exhibit)
{
    Room *room = exhibit->data;
    if (!room) return;
    nt_palette_set_destroy(room->set);
    nt_json_writer_destroy(room->writer);
    free(room->text);
    free(room->spans);
    free(room);
    exhibit->data = NULL;
}

static void open(Exhibit *exhibit)
{
    Room *room = calloc(1, sizeof *room);
    exhibit->data = room;
    if (!room) return;
    room->shown = -1;
    room->text = malloc(TEXT);
    room->spans = malloc(SPANS);
    room->set = palettes_of(exhibit->spec->document);
    if (!room->text || !room->spans || !room->set || !nt_palette_set_count(room->set) ||
        nt_json_writer_create(NULL, (size_t)1 << 22, &room->writer) != NT_RESULT_OK) close_room(exhibit);
}

/* The palette at a place from 0 (its first colour) to 1 (its last), mixed in OKLab. */
static NtRgba along(const NtNamedPalette *p, double at)
{
    const NtPaletteRamp ramp = {.palette = p->colors, .filter = NT_PALETTE_LINEAR, .address = NT_PAINT_PAD,
                                .interpolation = {.space = NT_COLOR_OKLAB, .gamut = NT_GAMUT_CLIP}};
    NtColor color;
    NtRgba out = p->ink;
    if (nt_palette_sample(&ramp, at, &color) == NT_RESULT_OK) (void)nt_color_to_rgba(color, NT_GAMUT_CLIP, &out);
    return out;
}

/* Text being made together with the spans that colour it. `at` counts the
 * bytes the scene will see, where an escaped line end is one. */
typedef struct Line { char *text, *spans; int t, s, at; } Line;

static void put(Line *line, const char *text, int bytes, int ink, int paper)
{
    const int room = TEXT - line->t;
    if (room <= bytes + 8 || SPANS - line->s < 96) return;
    const int n = snprintf(line->text + line->t, (size_t)room, "%-*.*s", bytes, bytes, text);
    line->t += n;
    line->s += snprintf(line->spans + line->s, (size_t)(SPANS - line->s), "%s{\"begin\":%d,\"end\":%d", line->s ? "," : "", line->at, line->at + n);
    if (ink >= 0) line->s += snprintf(line->spans + line->s, (size_t)(SPANS - line->s), ",\"foreground\":%d", ink);
    if (paper >= 0) line->s += snprintf(line->spans + line->s, (size_t)(SPANS - line->s), ",\"background\":%d", paper);
    line->s += snprintf(line->spans + line->s, (size_t)(SPANS - line->s), "}");
    line->at += n;
}

static void end_line(Line *line)
{
    line->t += snprintf(line->text + line->t, (size_t)(TEXT - line->t), "\\n");
    ++line->at;
}

static void send_line(Exhibit *exhibit, const char *id, const Line *line)
{
    exhibit_command(exhibit, "{\"op\":\"text-effect\",\"id\":\"%s\",\"text\":\"%s\",\"spans\":[%s]}", id, line->text, line->spans);
}

/* Every palette beside its name, as many to a row as fit; on a narrow screen the colours alone. */
static void every(Exhibit *exhibit, Room *room, NtCellSize size)
{
    const int count = (int)nt_palette_set_count(room->set), inner = (int)size.columns - 8;
    const bool names = size.columns >= 100;
    const int least = names ? NAME_COLUMNS + BAND_COLUMNS : 4, across = inner + 2 < least + 2 ? 1 : (inner + 2) / (least + 2);
    const int rows = (count + across - 1) / across, band = names ? (inner + 2) / across - 2 - NAME_COLUMNS : 4;
    Line line = {room->text, room->spans, 0, 0, 0};
    line.text[0] = line.spans[0] = 0;
    for (int y = 0; y < rows; ++y) {
        if (y) end_line(&line);
        for (int x = 0; x < across; ++x) {
            /* Down each column, so that a group stays together. */
            NtNamedPalette p;
            const int index = names ? x * rows + y : y * across + x;
            if (index >= count || nt_palette_set_entry(room->set, (size_t)index, &p) != NT_RESULT_OK) continue;
            if (x) put(&line, "", 2, -1, -1);
            if (names) {
                char name[64];
                snprintf(name, sizeof name, "%.*s", (int)p.id.count, p.id.data);
                put(&line, name, NAME_COLUMNS, index == room->shown ? 0xeeedf8 : 0x6d6f90, -1);
            }
            /* Half a cell is the step, so that sixteen colours fit in eight cells. */
            for (int k = 0; k < band; ++k) {
                const size_t halves = (size_t)band * 2, half = (size_t)k * 2;
                put(&line, "\xe2\x96\x8c", 3, (int)hex(p.colors.colors[half * p.colors.count / halves]),
                    (int)hex(p.colors.colors[(half + 1) * p.colors.count / halves]));
            }
        }
    }
    send_line(exhibit, "all", &line);
    /* The rows each part takes at this size: the chart goes first when there is little height. */
    const int strip = rows + 2, body = (int)size.rows - strip - 6;
    const int detail = body >= 16 ? (body / 2 < 20 ? body / 2 + 1 : 20) : 4;
    exhibit_command(exhibit,
        "[{\"op\":\"box\",\"id\":\"page\",\"items\":[{\"rows\":{\"min\":1,\"max\":1,\"bounded\":true},\"growColumns\":true},{\"growColumns\":true,\"growRows\":true},"
        "{\"rows\":{\"min\":%d,\"max\":%d,\"bounded\":true},\"growColumns\":true},{\"rows\":{\"min\":1,\"max\":1,\"bounded\":true},\"growColumns\":true}]},"
        "{\"op\":\"box\",\"id\":\"shown\",\"items\":[{\"growColumns\":true,\"growRows\":true},{\"rows\":{\"min\":%d,\"max\":%d,\"bounded\":true},\"growColumns\":true}]}]",
        strip, strip, detail, detail);
}

static int detail_columns(NtCellSize size)
{
    const int columns = (int)size.columns - 4 - 28 - 2 - 4;
    return columns < 8 ? 8 : columns > MAX_COLUMNS ? MAX_COLUMNS : columns;
}

static void show(Exhibit *exhibit, Room *room, int index, NtCellSize size)
{
    NtNamedPalette p;
    if (nt_palette_set_entry(room->set, (size_t)index, &p) != NT_RESULT_OK || !p.colors.count) return;
    room->shown = index;
    const int columns = detail_columns(size), count = (int)p.colors.count;
    /* Each colour as a swatch with its value, where there is room for it. */
    Line line = {room->text, room->spans, 0, 0, 0};
    for (int i = 0; i < count; ++i) {
        const NtRgba c = p.colors.colors[i];
        const int width = (i + 1) * columns / count - i * columns / count;
        char value[16] = "";
        if (width >= 6) snprintf(value, sizeof value, width > 6 ? " %06x" : "%06x", hex(c));
        put(&line, value, width, luma(c) > 110 ? 0x0c0d16 : 0xeeedf8, (int)hex(c));
    }
    send_line(exhibit, "swatches", &line);
    line = (Line){room->text, room->spans, 0, 0, 0};
    for (int x = 0; x < columns; ++x) put(&line, " ", 1, -1, (int)hex(along(&p, columns > 1 ? (double)x / (columns - 1) : 0)));
    send_line(exhibit, "ramp", &line);
    /* Its name, group and id, and the field behind it all. */
    char colors[512], title[96];
    int n = 0;
    for (int i = 0; i < count && n < (int)sizeof colors - 12; ++i) n += snprintf(colors + n, sizeof colors - (size_t)n, "%s%u", i ? "," : "", hex(p.colors.colors[i]));
    snprintf(title, sizeof title, "%.*s", (int)p.name.count, p.name.data);
    for (char *c = title; *c; ++c) if (*c >= 'a' && *c <= 'z') *c = (char)(*c - 32);
    exhibit_command(exhibit,
        "[{\"op\":\"backdrop\",\"id\":\"field\",\"stage\":\"plasma\",\"stageOptions\":{\"pattern\":{\"palette\":[%s],\"base\":%u,\"brightness\":1000},\"starDensity\":0},"
        "\"view\":{\"background\":%u}},"
        "{\"op\":\"panel\",\"id\":\"detail\",\"fill\":%u,\"title\":{\"text\":\" %s \",\"style\":{\"foreground\":%u}}},"
        "{\"op\":\"choice\",\"id\":\"list\",\"selected\":%d},"
        "{\"op\":\"label\",\"id\":\"count\",\"text\":\"%.*s  \\u00b7  %.*s  \\u00b7  %d of %zu in the SDK\"}]",
        colors, hex(p.background), hex(p.background), hex(p.background), title, hex(p.ink), index,
        (int)p.id.count, p.id.data, (int)p.group.count, p.group.data, index + 1, nt_palette_set_count(room->set));
}

/* A wave drawn in the palette, its colours from first to last. */
static void chart(Exhibit *exhibit, Room *room, NtTimeUs now, NtCellSize size)
{
    NtNamedPalette p;
    if (nt_palette_set_entry(room->set, (size_t)room->shown, &p) != NT_RESULT_OK) return;
    const int bars = detail_columns(size) / 2;
    const double t = (double)now / 1e6;
    int n = 0;
    for (int i = 0; i < bars && n < TEXT - 64; ++i) {
        const double x = (double)i / (bars > 1 ? bars - 1 : 1);
        const double y = .5 + .3 * sin(x * 7 - t * 1.1) + .16 * sin(x * 17 + t * .7);
        n += snprintf(room->text + n, (size_t)(TEXT - n), "%s{\"y\":%.3f,\"color\":%u}", i ? "," : "", y, hex(along(&p, x)));
    }
    exhibit_command(exhibit, "{\"op\":\"plot\",\"id\":\"chart\",\"data\":[%s]}", room->text);
}

static double number(const NtJson *json, uint32_t token, double fallback)
{
    const NtJsonToken *t = token == NT_JSON_NONE ? NULL : nt_json_token(json, token);
    return t && t->type == NT_JSON_NUMBER ? t->number : fallback;
}

/* What was chosen in the list since the last look. */
static void read_scene(Exhibit *exhibit, Room *room)
{
    if (nt_scene_snapshot(exhibit->scene, room->writer)) return;
    NtJson *json = NULL;
    const NtJsonLimits limits = {.bytes = (size_t)1 << 22, .tokens = (size_t)1 << 17, .depth = 64};
    if (nt_json_parse(NULL, nt_json_writer_view(room->writer), &limits, &json, NULL)) return;
    uint64_t acks[MAX_ACKS];
    int count = 0;
    const uint32_t intents = nt_json_field(json, 0, "intents");
    for (uint32_t i = intents == NT_JSON_NONE ? NT_JSON_NONE : nt_json_first(json, intents); i != NT_JSON_NONE; i = nt_json_after(json, intents, i)) {
        const uint64_t id = (uint64_t)number(json, nt_json_field(json, i, "id"), 0);
        if (count < MAX_ACKS) acks[count++] = id;
        if (id <= room->last_intent) continue;
        room->last_intent = id;
        const uint32_t event = nt_json_field(json, i, "event");
        if (event == NT_JSON_NONE || !nt_json_string_equal(json, event, "/element/list/choice-changed")) continue;
        const int value = (int)number(json, nt_json_field(json, i, "value"), room->wanted);
        if (value != room->shown) { room->wanted = value; room->chosen = true; }
    }
    const uint32_t live = nt_json_field(json, 0, "live"), focus = live == NT_JSON_NONE ? NT_JSON_NONE : nt_json_field(json, live, "focus");
    if (focus == NT_JSON_NONE || nt_json_token(json, focus)->type == NT_JSON_NULL) exhibit_command(exhibit, "{\"op\":\"focus\",\"id\":\"list\"}");
    nt_json_destroy(json);
    if (!count) return;
    char batch[MAX_ACKS * 48 + 8];
    int n = snprintf(batch, sizeof batch, "[");
    for (int i = 0; i < count; ++i) n += snprintf(batch + n, sizeof batch - (size_t)n, "%s{\"op\":\"ack-intent\",\"id\":%llu}", i ? "," : "", (unsigned long long)acks[i]);
    snprintf(batch + n, sizeof batch - (size_t)n, "]");
    exhibit_command(exhibit, "%s", batch);
}

static void feed(Exhibit *exhibit, NtTimeUs now)
{
    Room *room = exhibit->data;
    if (!room) return;
    const int count = (int)nt_palette_set_count(room->set);
    if (!room->last_read || now - room->last_read >= 60000) { room->last_read = now; read_scene(exhibit, room); }
    if (!room->turned) room->turned = now;
    if (!room->chosen && now - room->turned >= CHANGE_US) { room->wanted = (room->shown + 1) % count; room->turned = now; }
    if (room->wanted < 0 || room->wanted >= count) room->wanted = 0;
    const NtCellSize size = exhibit->size;
    const bool sized = size.columns != room->laid.columns || size.rows != room->laid.rows;
    if (room->wanted != room->shown || sized) {
        show(exhibit, room, room->wanted, size);
        every(exhibit, room, size);
        room->laid = size;
        room->charted = 0;
    }
    if (!room->charted || now - room->charted >= CHART_US) { room->charted = now; chart(exhibit, room, now, size); }
}

const ExhibitSpec exhibit_ramps = {
    .id = "ramps", .title = "PALETTES",
    .line = "The SDK's forty-eight named palettes: each as a field, swatches, a ramp and a chart.",
    .medium = "palette set \xc2\xb7 choice \xc2\xb7 backdrop (plasma) \xc2\xb7 text-effect (spans) \xc2\xb7 plot",
    .story = NK_STORY_VELVET, .document = doc_ramps, .open = open, .feed = feed, .close = close_room,
    .code = EXHIBIT_SOURCES_ramps,
};
