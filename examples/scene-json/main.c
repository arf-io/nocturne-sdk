/* Scene JSON: feed a JSON document to an NtScene and render it.
 *
 *   scene_json FILE [--time MS] [--size CxR] [--dump PATH] [--info PATH]
 *              [--log PATH] [--help-doc PATH] [--snapshot PATH] [--restore PATH]
 *
 * FILE holds an array of steps, or {"size":[C,R], "timeUs":N, "steps":[...]}.
 * A step is one command object, an array of commands (one transaction) or
 * {"advance": microseconds} or {"click": [column, row]} (a primary press and
 * release at the current time, routed through the rendered frame), or input
 * at the current time: {"move": [column, row]}, {"press": [column, row]},
 * {"release": [column, row]}, {"text": "..."}, {"paste": "..."} or
 * {"key": code, "modifiers": bits}, or {"render": true} to publish a frame
 * there (as examples that publish partway). --chunk N commits advances every N
 * value steps, as the original engine does with 240. An advance step past
 * the sample time ends the script there, so one document plays a scripted
 * input to any sample time. With
 * --restore the scene starts from a snapshot file instead of empty, and the
 * document's steps run after it. After the steps the scene advances to --time
 * (milliseconds) or timeUs, renders at the size, and writes the requested
 * outputs: --dump writes "x y scalar fg bg" per cell (--dump-style lead
 * writes glyphless cells as spaces in their background), --info the scene
 * description, --log one {"ok","error"} record per step, --help-doc the
 * vocabulary, --snapshot the scene snapshot. Without --dump the frame goes
 * to stdout as ANSI.
 *
 * The runner registers the stock vocabulary and two named callbacks that
 * carry art formulas of the original engine: "rule-hue", a paint hook that
 * inks each rule cell with an OKLCH hue travelling along the rule and with
 * time, and "segment-hue", a digits ink giving each segment its own hue.
 * streams/ registers every stream's formulas, compiled from the examples'
 * own sources, so a document draws what those examples draw.
 */
#include "streams/streams.h"

#include <nocturne/present.h>
#include <nocturne/scene.h>
#include <nocturne/scene_graph.h>
#include <nocturne/scene_spatial.h>
#include <nocturne/text.h>
#ifdef SCENE_JSON_FLOAT
#include <nocturne/scene_simulation.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static NtResult rule_hue(void *user, NtPaintCell *cell, bool *keep)
{
    (void)user; (void)keep;
    /* The original converts with its table cosine, 16 chroma bisection
     * steps and the byte nearest in linear light. */
    static const NtMath table = {.source = NT_MATH_TABLE};
    const double hue = (double)((cell->lead.x * 7 + (int64_t)(cell->now / 20000)) % 360);
    return nt_color_to_rgba_with((NtColor){.space = NT_COLOR_OKLCH, .channel = {.70, .065, hue}, .alpha = 1},
                                 (NtRgbaConversion){.gamut = NT_GAMUT_REDUCE_CHROMA, .rounding = NT_QUANTIZE_LINEAR, .chroma_steps = 16, .math = &table},
                                 &cell->style.foreground);
}

static NtResult segment_hue(void *user, NtDigitsSegment at, NtRgba *color)
{
    (void)user;
    const double hue = (double)((at.segment * 47 + at.slot * 90 + at.now / 20000) % 360);
    return nt_color_to_rgba((NtColor){.space = NT_COLOR_OKLCH, .channel = {.78, .11, hue}, .alpha = 1}, NT_GAMUT_CLIP, color);
}

static char *slurp(const char *path, size_t *length)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    size_t cap = 1 << 16, n = 0;
    char *data = malloc(cap);
    for (size_t got; data && (got = fread(data + n, 1, cap - n, f)) > 0;) {
        n += got;
        if (n == cap) { char *grown = realloc(data, cap *= 2); if (!grown) { free(data); data = NULL; } else data = grown; }
    }
    fclose(f);
    *length = n;
    return data;
}

static int write_file(const char *path, NtByteView bytes)
{
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    const int ok = fwrite(bytes.data, 1, bytes.count, f) == bytes.count;
    return fclose(f) == 0 && ok;
}

/* The dump has one scalar column. A multi-scalar grapheme is U+FFFD. */
static uint32_t decode(NtByteView glyph)
{
    uint32_t scalar;
    size_t offset = 0;
    if (nt_utf8_decode(glyph, &offset, &scalar) == NT_RESULT_OK && offset == glyph.count)
        return scalar;
    return 0xfffd;
}

static NtResult file_write(void *stream, NtByteView bytes)
{
    return fwrite(bytes.data, 1, bytes.count, stream) == bytes.count ? NT_RESULT_OK : NT_RESULT_TRANSPORT_FAILED;
}

/* Dump styles of the examples: raw writes every cell as stored; lead
 * writes a cell without a glyph of its own (empty, or the second column of
 * a wide glyph) as a space in its background colour, as the prompt
 * catalogue and the original grid do. */
static int lead_style;

static int dump(const NtFrame *frame, NtCellSize size, const char *path)
{
    FILE *out = fopen(path, "w");
    int ok = out != NULL;
    for (int32_t y = 0; ok && y < (int32_t)size.rows; ++y)
        for (int32_t x = 0; ok && x < (int32_t)size.columns; ++x) {
            NtCellView cell;
            ok = nt_frame_cell(frame, (NtCellPoint){x, y}, &cell) == NT_RESULT_OK;
            if (!ok) break;
            const bool blank = lead_style && (!cell.glyph.count || cell.lead.x != x);
            const NtRgba f = blank ? cell.style.background : cell.style.foreground, b = cell.style.background;
            fprintf(out, "%d\t%d\t%u\t%u\t%u\n", x, y, cell.glyph.count && !blank ? decode(cell.glyph) : 32,
                            ((unsigned)f.red << 16) | ((unsigned)f.green << 8) | f.blue,
                            ((unsigned)b.red << 16) | ((unsigned)b.green << 8) | b.blue);
        }
    if (out && fclose(out)) ok = 0;
    return ok;
}

/* One input event at the scene's time, routed through the rendered frame. */
static NtResult deliver(NtScene *scene, NtCellSize size, const NtJson *doc, uint32_t step, int which, uint32_t input,
                        uint32_t *held)
{
    const NtTimeUs now = nt_scene_time(scene);
    NtEvent event = {.kind = NT_EVENT_POINTER_MOVE, .at = now, .data = {.pointer = {.id = 1, .position = {0, 0}, .button = 0, .pressed = 0, .has_position = true, .modifiers = 0}}};
    char text[4096];
    size_t n = 0;
    const NtJsonToken *v = nt_json_token(doc, input);
    if (which <= 2) {
        if (v->type != NT_JSON_ARRAY || v->count != 2) return NT_RESULT_INVALID_ARGUMENT;
        const NtCellPoint at = {(int32_t)nt_json_token(doc, input + 1)->number, (int32_t)nt_json_token(doc, input + 2)->number};
        if (which == 1) *held |= NT_BUTTON_PRIMARY;
        if (which == 2) *held &= ~(uint32_t)NT_BUTTON_PRIMARY;
        event.kind = which == 0 ? NT_EVENT_POINTER_MOVE : which == 1 ? NT_EVENT_POINTER_DOWN : NT_EVENT_POINTER_UP;
        event.data.pointer = (NtPointerInput){.id = 1, .position = at, .button = which ? NT_BUTTON_PRIMARY : 0, .pressed = *held, .has_position = true, .modifiers = 0};
    } else if (which <= 4) {
        if (nt_json_string(doc, input, text, sizeof text, &n)) return NT_RESULT_INVALID_ARGUMENT;
        event.kind = which == 3 ? NT_EVENT_TEXT : NT_EVENT_PASTE;
        event.data.text = (NtByteView){text, n};
    } else {
        const uint32_t modifiers = nt_json_field(doc, step, "modifiers");
        event.kind = NT_EVENT_KEY;
        event.data.key = (NtKeyInput){.key = (uint32_t)v->number,
                                      .modifiers = modifiers != NT_JSON_NONE ? (uint32_t)nt_json_token(doc, modifiers)->number : 0, .state = NT_KEY_PRESS};
    }
    const NtFrame *ignored;
    NtDispatchResult routed;
    NtResult r = nt_scene_render(scene, size, &ignored);
    return r ? r : nt_scene_dispatch(scene, &event, (NtByteView){0}, NULL, &routed);
}

/* Streams whose example sources link together share one runner; the
 * others (their sources define the same helper names) get their own build
 * of this file, selected by SCENE_JSON_STREAMS. */
static NtResult register_streams(NtScene *scene)
{
    NtResult r = nt_scene_register_spatial(scene);
    if (!r) r = nt_scene_register_graph(scene);
#ifdef SCENE_JSON_CORE
    if (!r) r = register_text_stream(scene);
    if (!r) r = register_prompt_stream(scene);
    if (!r) r = register_graph_stream(scene);
    if (!r) r = register_stage_stream(scene);
#endif
#ifdef SCENE_JSON_WINDOW
    if (!r) r = register_window_stream(scene);
#endif
#ifdef SCENE_JSON_WEATHER
    if (!r) r = register_weather_stream(scene);
#endif
#ifdef SCENE_JSON_SKY
    if (!r) r = register_sky_stream(scene);
#endif
#ifdef SCENE_JSON_FLOAT
    if (!r) r = nt_scene_register_simulation(scene);
    if (!r) r = register_float_stream(scene);
#endif
    return r;
}

int main(int argc, char **argv)
{
    const char *restore_path = NULL;
    const char *file = NULL, *dump_path = NULL, *info_path = NULL, *log_path = NULL, *help_path = NULL, *snap_path = NULL;
    long long time_ms = -1;
    uint32_t chunk = 0;
    NtCellSize size = {80, 24};
    bool size_given = false;
    for (int i = 1; i < argc; i++) {
        const bool more = i + 1 < argc;
        if (!strcmp(argv[i], "--time") && more) time_ms = atoll(argv[++i]);
        else if (!strcmp(argv[i], "--size") && more) {
            unsigned c, r;
            if (sscanf(argv[++i], "%ux%u", &c, &r) != 2) { fputs("scene_json: --size CxR\n", stderr); return 2; }
            size = (NtCellSize){c, r};
            size_given = true;
        } else if (!strcmp(argv[i], "--dump") && more) dump_path = argv[++i];
        else if (!strcmp(argv[i], "--info") && more) info_path = argv[++i];
        else if (!strcmp(argv[i], "--log") && more) log_path = argv[++i];
        else if (!strcmp(argv[i], "--help-doc") && more) help_path = argv[++i];
        else if (!strcmp(argv[i], "--snapshot") && more) snap_path = argv[++i];
        else if (!strcmp(argv[i], "--restore") && more) restore_path = argv[++i];
        else if (!strcmp(argv[i], "--chunk") && more) chunk = (uint32_t)atoll(argv[++i]);
        else if (!strcmp(argv[i], "--dump-style") && more) lead_style = !strcmp(argv[++i], "lead");
        else if (!file && argv[i][0] != '-') file = argv[i];
        else { fprintf(stderr, "scene_json: unexpected argument %s\n", argv[i]); return 2; }
    }
    if (!file) {
        fputs("usage: scene_json FILE [--time MS] [--size CxR] [--dump PATH] [--info PATH] [--log PATH]"
              " [--help-doc PATH] [--snapshot PATH] [--restore PATH]\n", stderr);
        return 2;
    }
    size_t length;
    char *text = slurp(file, &length);
    if (!text) { fprintf(stderr, "scene_json: cannot read %s\n", file); return 2; }
    NtJson *doc;
    NtJsonError error;
    const NtJsonLimits document_limits = {.bytes = 0, .tokens = 1u << 22, .depth = 0};
    if (nt_json_parse(NULL, (NtByteView){text, length}, &document_limits, &doc, &error)) {
        fprintf(stderr, "scene_json: %s: %s at byte %zu\n", file, error.message, error.offset);
        return 2;
    }
    NtScene *scene;
    NtJsonWriter *w, *log;
    /* Documents carry fonts, meshes and textures: raise the stock token limit. */
    const NtSceneOptions options = {.advance_chunk_steps = chunk, .json = {.bytes = 0, .tokens = 1u << 20, .depth = 0}};
    if (nt_scene_create(NULL, &options, &scene) || nt_scene_register_stock(scene) || register_streams(scene) ||
        nt_json_writer_create(NULL, 0, &w) || nt_json_writer_create(NULL, 0, &log)) {
        fputs("scene_json: scene setup failed\n", stderr);
        return 1;
    }
    const NtSceneCallback hue = {.name = "rule-hue", .kind = NT_SCENE_CALLBACK_PAINT_HOOK,
                                 .paint = {.glyph = rule_hue, .repaint_us = 20000},
                                 .help = "OKLCH hue advancing 7 degrees per column and one per 20 ms."};
    const NtSceneCallback ink = {.name = "segment-hue", .kind = NT_SCENE_CALLBACK_DIGITS_INK,
                                 .ink = {.color = segment_hue, .user = NULL, .repaint_us = 20000},
                                 .help = "OKLCH hue per segment and digit slot, turning with time."};
    if (nt_scene_register_callback(scene, &hue) || nt_scene_register_callback(scene, &ink)) return 1;
    if (restore_path) {
        size_t n;
        char *bytes = slurp(restore_path, &n);
        if (!bytes || nt_scene_restore(scene, (NtByteView){bytes, n})) {
            fprintf(stderr, "scene_json: restore failed: %s\n", nt_scene_error(scene));
            return 1;
        }
        free(bytes);
    }
    uint32_t steps = 0;
    if (nt_json_token(doc, 0)->type == NT_JSON_ARRAY) steps = 0;
    else {
        steps = nt_json_field(doc, 0, "steps");
        if (steps == NT_JSON_NONE) { fputs("scene_json: document needs steps\n", stderr); return 2; }
        const uint32_t sz = nt_json_field(doc, 0, "size");
        if (sz != NT_JSON_NONE && !size_given && nt_json_token(doc, sz)->count == 2) {
            size.columns = (uint32_t)nt_json_token(doc, sz + 1)->number;
            size.rows = (uint32_t)nt_json_token(doc, sz + 2)->number;
        }
        const uint32_t t = nt_json_field(doc, 0, "timeUs");
        if (t != NT_JSON_NONE && time_ms < 0) time_ms = (long long)(nt_json_token(doc, t)->number / 1000);
    }
    int failures = 0;
    uint32_t held = 0;
    nt_json_write_begin(log, '[');
    for (uint32_t step = nt_json_first(doc, steps); step != NT_JSON_NONE; step = nt_json_after(doc, steps, step)) {
        const uint32_t advance = nt_json_field(doc, step, "advance");
        NtResult r;
        const uint32_t click = nt_json_field(doc, step, "click");
        const uint32_t render = nt_json_token(doc, step)->type == NT_JSON_OBJECT && nt_json_field(doc, step, "op") == NT_JSON_NONE ?
                                nt_json_field(doc, step, "render") : NT_JSON_NONE;
        uint32_t input = NT_JSON_NONE;
        static const char *const inputs[] = {"move", "press", "release", "text", "paste", "key"};
        int which = -1;
        for (int k = 0; k < 6 && nt_json_token(doc, step)->type == NT_JSON_OBJECT && nt_json_field(doc, step, "op") == NT_JSON_NONE && which < 0; k++)
            if ((input = nt_json_field(doc, step, inputs[k])) != NT_JSON_NONE) which = k;
        /* The sample time cuts a script: steps after it do not run. */
        if (advance != NT_JSON_NONE && time_ms >= 0 && nt_json_token(doc, advance)->number > (double)time_ms * 1000) break;
        if (advance != NT_JSON_NONE) r = nt_scene_advance(scene, (NtTimeUs)nt_json_token(doc, advance)->number, NT_MOTION_FULL);
        else if (which >= 0) r = deliver(scene, size, doc, step, which, input, &held);
        else if (render != NT_JSON_NONE) {
            const NtFrame *ignored;
            r = nt_scene_render(scene, size, &ignored);
        }
        else if (click != NT_JSON_NONE) {
            const NtCellPoint at = {(int32_t)nt_json_token(doc, click + 1)->number, (int32_t)nt_json_token(doc, click + 2)->number};
            const NtTimeUs now = nt_scene_time(scene);
            const NtEvent down = {.kind = NT_EVENT_POINTER_DOWN, .at = now, .data = {.pointer = {.id = 1, .position = at, .button = NT_BUTTON_PRIMARY, .pressed = NT_BUTTON_PRIMARY, .has_position = true, .modifiers = 0}}};
            const NtEvent up = {.kind = NT_EVENT_POINTER_UP, .at = now, .data = {.pointer = {.id = 1, .position = at, .button = NT_BUTTON_PRIMARY, .pressed = 0, .has_position = true, .modifiers = 0}}};
            const NtFrame *ignored;
            NtDispatchResult routed;
            r = nt_scene_render(scene, size, &ignored);
            if (!r) r = nt_scene_dispatch(scene, &down, (NtByteView){0}, NULL, &routed);
            if (!r) r = nt_scene_dispatch(scene, &up, (NtByteView){0}, NULL, &routed);
        }
        else r = nt_scene_command(scene, nt_json_span(doc, step));
        nt_json_write_begin(log, '{');
        nt_json_write_key(log, "ok");
        nt_json_write_bool(log, r == NT_RESULT_OK);
        nt_json_write_key(log, "error");
        nt_json_write_text(log, r ? nt_scene_error(scene) : "");
        nt_json_write_end(log);
        if (r) {
            failures++;
            if (!log_path) fprintf(stderr, "scene_json: step failed: %s\n", nt_scene_error(scene));
        }
    }
    nt_json_write_end(log);
    if (time_ms >= 0 && nt_scene_advance(scene, (NtTimeUs)time_ms * 1000, NT_MOTION_FULL)) {
        fprintf(stderr, "scene_json: advance failed: %s\n", nt_scene_error(scene));
        failures++;
    }
    int ok = 1;
    if (log_path) ok &= write_file(log_path, nt_json_writer_view(log));
    if (info_path) ok &= !nt_scene_info(scene, w) && write_file(info_path, nt_json_writer_view(w));
    if (help_path) ok &= !nt_scene_help(scene, w) && write_file(help_path, nt_json_writer_view(w));
    if (snap_path) ok &= !nt_scene_snapshot(scene, w) && write_file(snap_path, nt_json_writer_view(w));
    const NtFrame *frame = NULL;
    if (nt_scene_render(scene, size, &frame) == NT_RESULT_OK && frame) {
        if (dump_path) ok &= dump(frame, size, dump_path);
        else if (!info_path && !log_path && !help_path && !snap_path) {
            NtAnsiPresenter presenter = {.capabilities = {.color = NT_COLOR_TRUECOLOR, .interactive = false, .utf8 = true,
                                                          .half_blocks = true, .braille = true,
                                                          .width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO}},
                                         .write = file_write, .write_context = stdout};
            const NtFrameSink sink = {.context = &presenter, .present = nt_ansi_present};
            ok &= nt_frame_present(&sink, frame, 0) == NT_RESULT_OK;
        }
    } else if (dump_path) ok = 0;
    nt_json_writer_destroy(w);
    nt_json_writer_destroy(log);
    nt_scene_destroy(scene);
    nt_json_destroy(doc);
    free(text);
    return !ok ? 1 : failures && !log_path ? 1 : 0;
}
