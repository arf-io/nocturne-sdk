/* kit_colors: the two quiet weights of type can be read on a panel in every palette, in the order they are meant to
 * stand in, and nk_story still has the palette as the SDK has it. */
#include "nk.h"

#include <nocturne/page_palette.h>

#include <stdio.h>
#include <string.h>

static int failures;

static void expect(bool condition, const char *palette, const char *what, double found)
{
    if (condition) return;
    fprintf(stderr, "%s: %s (%.2f)\n", palette, what, found);
    ++failures;
}

static bool same(NtRgba a, NtRgba b) { return !memcmp(&a, &b, sizeof a); }

int main(void)
{
    const NtRgba black = {0, 0, 0, 255}, white = {255, 255, 255, 255};
    expect(nk_contrast(black, white) > 20.99 && nk_contrast(white, black) < 21.01, "any", "black on white is 21 to 1", nk_contrast(black, white));
    expect(nk_contrast(white, white) == 1.0, "any", "a colour on itself is 1 to 1", nk_contrast(white, white));
    NtTimeUs now = 0;
    for (int i = 0; i < NK_STORY_COUNT; ++i) {
        nk_story_set(i, now);
        nk_story_tick(now);
        now += 2000000;
        nk_story_tick(now);     /* The change from the story before has ended. */
        const NkStory *s = nk_now();
        const NtRgba grounds[] = {s->ink, s->deep, s->raised};
        for (size_t g = 0; g < sizeof grounds / sizeof *grounds; ++g) {
            expect(nk_contrast(s->faint, grounds[g]) >= NK_FAINT_CONTRAST, s->name, "faint cannot be read on a ground", nk_contrast(s->faint, grounds[g]));
            expect(nk_contrast(s->dim, grounds[g]) >= NK_DIM_CONTRAST, s->name, "dim cannot be read on a ground", nk_contrast(s->dim, grounds[g]));
        }
        const double faint = nk_contrast(s->faint, s->raised), dim = nk_contrast(s->dim, s->raised), text = nk_contrast(s->text, s->raised),
                     bright = nk_contrast(s->bright, s->raised);
        expect(faint < dim && dim < text && text < bright, s->name, "the four weights of type are not in their order", dim);
        NtPagePalette palette;
        const bool got = nt_page_palette_get((size_t)i, &palette) == NT_RESULT_OK;
        const NkStory *own = nk_story(i);
        expect(got && same(own->faint, palette.roles[NT_PAGE_FAINT]) && same(own->dim, palette.roles[NT_PAGE_DIM]) &&
               same(own->text, palette.roles[NT_PAGE_TEXT]), s->name, "nk_story is not the palette as it is", 0);
    }
    if (!failures) puts("kit colours: every palette can be read");
    return failures != 0;
}
