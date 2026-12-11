/* The kit's simple entry point, nk_app_run, over the run session
 * (nk_run.h), and the frame dump format the headless harness writes. */
#include "nk.h"
#include "nk_run.h"

#include <nocturne/text.h>

#include <stdio.h>

void nk_app_quit(void) { nk_run_quit(nk_run_current()); }
bool nk_app_reduced(void) { const NkRun *run = nk_run_current(); return run && nk_run_reduced(run); }
bool nk_app_headless(void) { const NkRun *run = nk_run_current(); return run && nk_run_headless(run); }

void nk_app_open(const char *url)
{
    NkRun *run = nk_run_current();
    if (run) (void)nk_run_open_url(run, nk_run_last_origin(run), url);
}

int nk_app_run(const NkAppOptions *options, int *argc, char **argv)
{
    const NkRunOptions run = {
        .name = options->name, .tree = options->tree, .matte = options->matte, .size = options->size,
        .hooks = {.frame = options->frame, .user = options->user},
    };
    return nk_run(&run, argc, argv);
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
