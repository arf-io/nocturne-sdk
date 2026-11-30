/* Nocturne Gallery: where the work is shown. */
#include "gallery.h"

#include <nocturne/page_palette.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void frame(void *user, NtTimeUs now, NtCellSize size)
{
    Gallery *gallery = user;
    gallery->now = now;
    gallery->size = size;
    nk_story_tick(now);
    nk_sky_update(gallery->sky, now);
    hall_update(gallery, now, size);
    if (!nt_tree_focus(gallery->tree).tree) (void)nt_tree_set_focus(gallery->tree, gallery->hall);
    (void)nt_tree_invalidate(gallery->tree, gallery->hall, NT_INVALIDATE_PAINT);
}

int main(int argc, char **argv)
{
    Gallery gallery = {0};
    gallery.palette = -1;
    if (nt_tree_create(NULL, &gallery.tree) != NT_RESULT_OK) return 1;
    NtNodeId shell;
    if (nk_shell_mount(gallery.tree, &shell) != NT_RESULT_OK) {
        fprintf(stderr, "shell mount failed\n");
        return 1;
    }
    for (size_t i = 0; i < exhibit_count() && i < GALLERY_MAX_EXHIBITS; ++i)
        if (exhibit_open(&gallery.exhibits[gallery.count], exhibit_spec(i)) || gallery.exhibits[gallery.count].failed) ++gallery.count;
    gallery.sky = nk_sky_mount(gallery.tree, shell, NULL);
    if (!gallery.sky) { fprintf(stderr, "sky mount failed\n"); return 1; }
    if (!hall_mount(&gallery, shell)) { fprintf(stderr, "hall mount failed\n"); return 1; }
    (void)nt_tree_set_focus(gallery.tree, gallery.hall);

    /* --palette NAME draws everything in one of the SDK's page palettes. */
    for (int i = 1; i + 1 < argc; ++i)
        if (!strcmp(argv[i], "--palette")) {
            size_t index;
            if (nt_page_palette_find(argv[i + 1], &index) == NT_RESULT_OK) hall_palette(&gallery, (int)index, 0);
        }
    const NkAppOptions options = {.name = "Nocturne Gallery", .tree = gallery.tree, .matte = nk_now()->ink,
                                  .frame = frame, .user = &gallery, .size = {160, 48}};
    /* --exhibit ID opens at a piece; --inside steps into it. */
    for (int i = 1; i + 1 < argc; ++i)
        if (!strcmp(argv[i], "--exhibit"))
            for (size_t k = 0; k < gallery.count; ++k)
                if (!strcmp(gallery.exhibits[k].spec->id, argv[i + 1])) {
                    bool inside = false;
                    for (int j = 1; j < argc; ++j) inside |= !strcmp(argv[j], "--inside");
                    hall_goto(&gallery, (int)k, inside, 0);
                }
    const int status = nk_app_run(&options, &argc, argv);
    if (getenv("NK_PROFILE")) exhibit_profile();
    for (size_t i = 0; i < gallery.count; ++i) exhibit_close(&gallery.exhibits[i]);
    nt_tree_destroy(gallery.tree);
    nk_sky_free(gallery.sky);
    return status;
}
