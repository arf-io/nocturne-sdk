/* Text Transitions: 36 named text transitions played through the public
 * text-effect API.
 *
 *   text_transitions NAME [options] [--run SPEC]... [--dump PATH]
 *
 *   --time-ms T      evaluation time since the runs started (default 600)
 *   --text S         text of the first run
 *   --size WxH       frame size (default 120x40)
 *   --seed N         seed of the first run (default 2030)
 *   --phase show|hide
 *   --set KEY=VALUE  any text parameter of the first run (see keys below)
 *   --run SPEC       another run: "NAME;KEY=VALUE;KEY=VALUE..."
 *   --background RRGGBB   solid backdrop (default 101319)
 *   --backdrop PATH  backdrop cells as "x y scalar fg bg" lines
 *   --reduced        reduced motion
 *
 * Keys use the command names: text x y width durationMs staggerMs
 * jitterMs delayMs batchSize distance scatter variation wind overshoot
 * cycles scrambleHz hueSpread material seed alphabet easing phase
 * reverseOrder randomOrder trailLength local phaseModel (canonical, source,
 * reverse-show, source-paint), and screenWidth, screenHeight, startUs (the
 * screen and clock that source paint wraps, clips and colors by).
 *
 * The transitions are the SDK's own (<nocturne/text_transition.h>): this
 * program parses the command keys into a transition's options, paints the
 * effect the SDK returns over a backdrop, and dumps or prints the frame.
 */
#include "transitions.h"

#include <nocturne/content.h>
#include <nocturne/present.h>
#include <nocturne/text_effect.h>
#include <nocturne/text_layout.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RGB(v) ((NtRgba){(uint8_t)((v) >> 16), (uint8_t)((v) >> 8), (uint8_t)(v), 255})
#define MAX_RUNS 8

static int check(NtResult result, const char *what)
{
    if (result != NT_RESULT_OK) fprintf(stderr, "text_transitions: %s failed (%d)\n", what, (int)result);
    return result != NT_RESULT_OK;
}

static NtResult paint_run(NtFrame *frame, Run *q, NtTimeUs elapsed, NtMotionPolicy motion)
{
    NtSurfaceView root;
    NtResult result = nt_surface_root(frame, &root);
    if (result != NT_RESULT_OK) return result;
    const NtTextLayoutOptions options = {
        .width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO},
        .bounds = {.columns = {.min = 0, .max = q->options.width, .bounded = true}, .rows = {.min = 0, .max = UINT32_MAX, .bounded = false}},
        .wrap = NT_WRAP_CLUSTER, .tab_stop = 8};
    NtTextLayout *layout;
    result = nt_text_layout_create_borrowed(NULL, (NtByteView){q->text, strlen(q->text)}, &options, &layout);
    if (result != NT_RESULT_OK) return result;
    NtTextEffect effect;
    result = tt_start(q);
    if (result == NT_RESULT_OK) result = nt_text_transition_effect(q->transition, &effect);
    if (result == NT_RESULT_OK) {
        const NtTextPaintOptions paint = {.base = {.color = {.foreground = q->options.ink, .background = {0}}}, .elapsed_us = elapsed, .motion = motion};
        result = nt_text_effect_paint(&root, q->options.position, layout, &paint, &effect);
    }
    tt_stop(q);
    nt_text_layout_destroy(layout);
    return result;
}

/* A backdrop cell's glyph: the UTF-8 of its scalar. */
typedef struct Glyph { char bytes[4]; uint8_t count; } Glyph;

static Glyph tt_encode(uint32_t c)
{
    Glyph g = {{0}, 0};
    if (c < 0x80) { g.bytes[0] = (char)c; g.count = 1; }
    else if (c < 0x800) { g.bytes[0] = (char)(0xc0 | c >> 6); g.bytes[1] = (char)(0x80 | (c & 63)); g.count = 2; }
    else if (c < 0x10000) {
        g.bytes[0] = (char)(0xe0 | c >> 12); g.bytes[1] = (char)(0x80 | ((c >> 6) & 63));
        g.bytes[2] = (char)(0x80 | (c & 63)); g.count = 3;
    } else {
        g.bytes[0] = (char)(0xf0 | c >> 18); g.bytes[1] = (char)(0x80 | ((c >> 12) & 63));
        g.bytes[2] = (char)(0x80 | ((c >> 6) & 63)); g.bytes[3] = (char)(0x80 | (c & 63)); g.count = 4;
    }
    return g;
}

static NtFrame *backdrop(const char *path, NtCellSize size, uint32_t background)
{
    NtFrame *frame = NULL;
    if (!path) {
        NtSurfaceView root;
        if (check(nt_frame_create(NULL, size, &frame), "frame") || check(nt_surface_root(frame, &root), "root") ||
            check(nt_surface_fill(&root, (NtCellRect){{0, 0}, size}, RGB(background), 0), "fill")) return NULL;
        return frame;
    }
    FILE *in = fopen(path, "r");
    if (!in) { perror(path); return NULL; }
    const size_t total = (size_t)size.columns * size.rows;
    NtContentCell *cells = calloc(total, sizeof(*cells));
    Glyph *glyphs = calloc(total, sizeof(*glyphs));
    size_t count = 0;
    int x, y; unsigned g, f, b;
    while (cells && glyphs && count < total && fscanf(in, "%d %d %u %u %u", &x, &y, &g, &f, &b) == 5) {
        glyphs[count] = tt_encode(g);
        cells[count] = (NtContentCell){.position = {x, y}, .glyph = {glyphs[count].bytes, glyphs[count].count}, .columns = 1, .style = {.foreground = RGB(f), .background = RGB(b)}, .owner = 0};
        ++count;
    }
    fclose(in);
    if (cells && glyphs) check(nt_frame_from_cells(NULL, size, cells, count, &frame), "backdrop");
    free(cells); free(glyphs);
    return frame;
}

static uint32_t scalar(NtByteView g)
{
    uint32_t c = 32;
    if (g.count) tt_decode(g.data, g.count, &c, 1);
    return c;
}

static NtResult file_write(void *stream, NtByteView bytes)
{
    return fwrite(bytes.data, 1, bytes.count, stream) == bytes.count ? NT_RESULT_OK : NT_RESULT_TRANSPORT_FAILED;
}

static int usage(void)
{
    fputs("usage: text_transitions NAME [--time-ms T] [--text S] [--size WxH] [--seed N] [--phase show|hide]\n"
          "       [--set KEY=VALUE]... [--run 'NAME;KEY=VALUE...']... [--background RRGGBB]\n"
          "       [--backdrop PATH] [--reduced] [--dump PATH]\n", stderr);
    return 2;
}

static int parse_spec(Run *q, char *spec)
{
    char *name = strtok(spec, ";");
    if (!name || !tt_defaults(q, name, 2030)) return 0;
    snprintf(q->text, sizeof(q->text), "Nocturne Ink 2030");
    for (char *kv; (kv = strtok(NULL, ";"));) {
        char *eq = strchr(kv, '=');
        if (!eq) return 0;
        *eq = 0;
        if (!tt_set_param(q, kv, eq + 1)) return 0;
    }
    return 1;
}

int main(int argc, char **argv)
{
    static Run runs[MAX_RUNS];
    int run_count = 0;
    double time_ms = 600;
    NtCellSize size = {120, 40};
    uint32_t background = 0x101319;
    const char *dump = NULL, *backdrop_path = NULL;
    NtMotionPolicy motion = NT_MOTION_FULL;
    if (argc < 2) return usage();
    int first = 1;
    if (argv[1][0] != '-') {
        if (!tt_defaults(&runs[0], argv[1], 2030)) {
            fprintf(stderr, "text_transitions: unknown transition %s\n", argv[1]);
            return 2;
        }
        snprintf(runs[0].text, sizeof(runs[0].text), "Nocturne Ink 2030");
        runs[0].options.position = (NtCellPoint){30, 18};
        runs[0].options.width = 60;
        run_count = 1;
        first = 2;
    }
    for (int i = first; i < argc; ++i) {
        const char *arg = argv[i], *value = i + 1 < argc ? argv[i + 1] : NULL;
        Run *q = run_count ? &runs[0] : NULL;
        if (!strcmp(arg, "--reduced")) { motion = NT_MOTION_REDUCED; continue; }
        if (!value) return usage();
        ++i;
        if (!strcmp(arg, "--time-ms")) time_ms = atof(value);
        else if (!strcmp(arg, "--size")) {
            unsigned w, h;
            if (sscanf(value, "%ux%u", &w, &h) != 2) return usage();
            size = (NtCellSize){w, h};
        } else if (!strcmp(arg, "--dump")) dump = value;
        else if (!strcmp(arg, "--backdrop")) backdrop_path = value;
        else if (!strcmp(arg, "--background")) background = (uint32_t)strtoul(value, NULL, 16);
        else if (!strcmp(arg, "--run")) {
            char spec[MAX_TEXT * 4 + 256];
            snprintf(spec, sizeof(spec), "%s", value);
            if (run_count == MAX_RUNS || !parse_spec(&runs[run_count], spec)) {
                fprintf(stderr, "text_transitions: bad run %s\n", value);
                return 2;
            }
            ++run_count;
        } else if (!q) return usage();
        else if (!strcmp(arg, "--text")) tt_set_param(q, "text", value);
        else if (!strcmp(arg, "--seed")) tt_set_param(q, "seed", value);
        else if (!strcmp(arg, "--phase")) tt_set_param(q, "phase", value);
        else if (!strcmp(arg, "--set")) {
            char kv[MAX_TEXT * 4 + 64];
            snprintf(kv, sizeof(kv), "%s", value);
            char *eq = strchr(kv, '=');
            if (!eq) return usage();
            *eq = 0;
            if (!tt_set_param(q, kv, eq + 1)) { fprintf(stderr, "text_transitions: bad parameter %s\n", kv); return 2; }
        } else return usage();
    }
    if (!run_count) return usage();
    NtFrame *frame = backdrop(backdrop_path, size, background);
    if (!frame) return 1;
    const NtTimeUs elapsed = (NtTimeUs)llround(time_ms * 1000);
    for (int r = 0; r < run_count; ++r) {
        if (!runs[r].options.screen.columns) runs[r].options.screen.columns = size.columns;
        if (!runs[r].options.screen.rows) runs[r].options.screen.rows = size.rows;
        if (check(paint_run(frame, &runs[r], elapsed, motion), runs[r].name)) return 1;
    }
    int ok = 1;
    if (dump) {
        FILE *out = fopen(dump, "w");
        ok = out != NULL;
        for (int32_t y = 0; ok && y < (int32_t)size.rows; ++y)
            for (int32_t x = 0; ok && x < (int32_t)size.columns; ++x) {
                NtCellView cell;
                ok = nt_frame_cell(frame, (NtCellPoint){x, y}, &cell) == NT_RESULT_OK;
                const NtRgba f = cell.style.foreground, b = cell.style.background;
                if (ok) fprintf(out, "%d\t%d\t%u\t%u\t%u\n", x, y, scalar(cell.glyph),
                                ((unsigned)f.red << 16) | ((unsigned)f.green << 8) | f.blue,
                                ((unsigned)b.red << 16) | ((unsigned)b.green << 8) | b.blue);
            }
        if (out && fclose(out)) ok = 0;
    } else {
        NtAnsiPresenter presenter = {.capabilities = {.color = NT_COLOR_TRUECOLOR, .interactive = false,
                                                      .utf8 = true, .half_blocks = true, .braille = true,
                                                      .width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO}},
                                     .matte = RGB(background), .write = file_write, .write_context = stdout};
        const NtFrameSink sink = {.context = &presenter, .present = nt_ansi_present};
        ok = nt_frame_present(&sink, frame, 0) == NT_RESULT_OK;
    }
    nt_frame_destroy(frame);
    return ok ? 0 : 1;
}
