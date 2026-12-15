/* The kit's simple entry point, nk_app_run, over the run session
 * (nk_run.h), and the frame dump format the headless harness writes. */
#include "nk.h"
#include "nk_run.h"

#include <nocturne/text.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void nk_app_quit(void) { nk_run_quit(nk_run_current()); }
bool nk_app_reduced(void) { return nk_run_reduced_now(); }
bool nk_app_headless(void) { const NkRun *run = nk_run_current(); return run && nk_run_headless(run); }
bool nk_app_truecolor(void) { const NkRun *run = nk_run_current(); return !run || nk_run_color_mode(run) == NT_COLOR_TRUECOLOR; }

NtTimeUs nk_app_step(NtTimeUs usual)
{
    const char *pace = getenv("NK_PACE");
    return pace && !strcmp(pace, "display") ? 1 : nk_run_paced(nk_run_current(), usual);
}

bool nk_app_every_frame(void)
{
    static int every = -1;
    if (every < 0) {
        const char *value = getenv("NK_EVERY_FRAME");
        every = value && value[0] == '1';
    }
    return every != 0;
}

/* A terminal and a window have cells and nothing finer: the program draws every part itself. */
bool nk_app_draws(NkPart part) { (void)part; return false; }
void nk_app_part(NkPart part, const float *numbers, size_t count) { (void)part; (void)numbers; (void)count; }
void nk_app_names(const char *const *names, size_t count) { (void)names; (void)count; }

void nk_app_open(const char *url)
{
    NkRun *run = nk_run_current();
    if (run) (void)nk_run_open_url(run, nk_run_last_origin(run), url);
}

bool nk_app_copy(const char *text, size_t bytes)
{
    NkRun *run = nk_run_current();
    return run && nk_run_copy(run, nk_run_last_origin(run), (NtByteView){text, bytes}) == NT_RESULT_OK;
}

int nk_app_run(const NkAppOptions *options, int *argc, char **argv)
{
    const NkRunOptions run = {
        .name = options->name, .tree = options->tree, .matte = options->matte, .size = options->size,
        .hooks = {.frame = options->frame, .user = options->user},
    };
    return nk_run(&run, argc, argv);
}

/* 0: not this option; 1: it alone; 2: it and the value after it; -1: its value is missing. */
static int option_words(const char *option, int argc, char **argv, int i)
{
    const size_t n = strcspn(option, "=?");
    if (strlen(argv[i]) != n || strncmp(argv[i], option, n)) return 0;
    if (!option[n]) return 1;
    if (i + 1 < argc && argv[i + 1][0] != '-') return 2;
    return option[n] == '?' ? 1 : -1;
}

int nk_app_options(const char *program, const char *usage, const char *const *own, int argc, char **argv)
{
    /* The kit's, '?' where the value may be left out (nk_run_open takes them). */
    static const char *const kit[] = {"--size=", "--script=", "--dump=", "--record=", "--fps=", "--seconds=", "--color=",
                                      "--serve?", "--web-only?", "--reduced", "--tui", "--gui", NULL};
    for (int i = 1; i < argc; ++i)
        if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) {
            fputs(usage, stdout);
            fputs("\n"
                  "  --tui  --gui            in the terminal, or in a window where the build has one\n"
                  "  --serve [HOST:PORT]     show it in a browser too;  --web-only [HOST:PORT]  in a browser alone\n"
                  "  --size CxR              the size without a terminal;  --fps N  frames a second;  --color mono|indexed|truecolor\n"
                  "  --script FILE           play input from a file;  --dump FILE  --record FOLDER  --seconds N  what it drew\n"
                  "  --reduced               less motion;  --help  this\n", stdout);
            return 0;
        }
    for (int i = 1; i < argc;) {
        int words = 0;
        for (const char *const *o = own; !words && o && *o; ++o) words = option_words(*o, argc, argv, i);
        for (const char *const *o = kit; !words && *o; ++o) words = option_words(*o, argc, argv, i);
        if (words <= 0) {
            fprintf(stderr, words ? "%s: %s needs a value; --help lists the options\n" : argv[i][0] == '-' ?
                    "%s: there is no option %s; --help lists them\n" : "%s: nothing takes %s; --help lists the options\n", program, argv[i]);
            return 2;
        }
        i += words;
    }
    return -1;
}

/* ---- frame dumps ----------------------------------------------------- */

static uint32_t flat(NtRgba below, NtRgba above)
{
    const NtRgba c = nk_flatten(below, above);
    return (uint32_t)c.red << 16 | (uint32_t)c.green << 8 | c.blue;
}

bool nk_dump_frame(const NtFrame *frame, NtRgba matte, const char *path)
{
    if (!frame) return false;
    FILE *file = fopen(path, "w");
    if (!file) return false;
    const NtCellSize size = nt_frame_size(frame);
    matte.alpha = 255;
    for (uint32_t y = 0; y < size.rows; ++y)
        for (uint32_t x = 0; x < size.columns; ++x) {
            NtCellView cell;
            if (nt_frame_cell(frame, (NtCellPoint){(int32_t)x, (int32_t)y}, &cell) != NT_RESULT_OK) continue;
            NtCellBackground background = {0};
            (void)nt_frame_background(frame, (NtCellPoint){(int32_t)x, (int32_t)y}, &background);
            const NtRgba bg = nk_flatten(matte, background.color);
            uint32_t scalar = 0x20;
            const bool lead = cell.lead.x == (int32_t)x && cell.lead.y == (int32_t)y;
            if (cell.glyph.count && cell.style.foreground.alpha && lead) {
                size_t offset = 0;
                (void)nt_utf8_decode(cell.glyph, &offset, &scalar);
            }
            fprintf(file, "%u %u %u %u %u %d\n", x, y, scalar, flat(bg, cell.style.foreground),
                    (unsigned)(bg.red << 16 | bg.green << 8 | bg.blue), lead ? 1 : 0);
        }
    return fclose(file) == 0;
}
