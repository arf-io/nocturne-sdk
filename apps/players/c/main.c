/* nocturne-play: one exhibit, the whole window.
 *
 * This is the reference player. The players in the other languages
 * (apps/players/<language>) load the same documents, run the same feeds and
 * must produce the same cells: `--dump` writes a frame to compare.
 *
 *   nocturne-play ID                         in a terminal
 *   nocturne-play ID --serve [PORT]          and in a browser
 *   nocturne-play ID --size 120x36 --fps 30 --seconds 2 --dump out.cells
 *   nocturne-play --list
 *
 * Headless time is exact: frame k is fed, advanced and rendered at
 * k * 1000000 / fps microseconds, k = 0, 1, ... and the last frame is dumped. */
#include "exhibit.h"
#include "nk.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Player {
    NtTree *tree;
    NtNodeId stage;
    Exhibit exhibit;
    NtTimeUs now;
} Player;

static NtResult stage_measure(const void *state, NtMeasureContext *context, NtConstraints constraints, NtCellSize *preferred)
{
    (void)state; (void)context;
    *preferred = (NtCellSize){constraints.columns.bounded ? constraints.columns.max : 120,
                              constraints.rows.bounded ? constraints.rows.max : 36};
    return NT_RESULT_OK;
}

static NtResult stage_layout(const void *state, NtLayoutContext *context, NtCellSize assigned)
{
    (void)state; (void)context; (void)assigned;
    return NT_RESULT_OK;
}

static NtResult stage_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    const Player *player = state;
    const NkInk ink = nk_ink(paint, assigned);
    if (player->exhibit.failed) nk_text(&ink, 2, 1, player->exhibit.error, nk_now()->bad);
    else nk_blit(&ink, 0, 0, nk_w(&ink), nk_h(&ink), player->exhibit.frame, 1.0);
    return NT_RESULT_OK;
}

static NtResult stage_event(void *state, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    Player *player = state;
    if (nt_event_phase(context) != NT_EVENT_TARGET) return NT_RESULT_OK;
    const NtKeyInput pressed = event->data.key;
    if (event->kind == NT_EVENT_KEY && (pressed.modifiers & NT_MOD_CONTROL) && (pressed.key == 'q' || pressed.key == 'c')) {
        nk_app_quit();
        return NT_RESULT_OK;
    }
    const bool used = exhibit_dispatch(&player->exhibit, event);
    if (event->kind == NT_EVENT_POINTER_DOWN) reply->capture = NT_CAPTURE_TAKE;
    if (event->kind == NT_EVENT_POINTER_UP) reply->capture = NT_CAPTURE_RELEASE;
    /* A typing key the exhibit did not use stays unconsumed, so its text follows and reaches the exhibit. */
    reply->consume = used || !nk_key_types(event);
    reply->invalidate = NT_INVALIDATE_PAINT;
    return NT_RESULT_OK;
}

static const NtComponentOps stage_ops = {.measure = stage_measure, .layout = stage_layout, .paint = stage_paint, .event = stage_event};

static void frame(void *user, NtTimeUs now, NtCellSize size)
{
    Player *player = user;
    const unsigned long renders = nk_scene_renders(false), kept = nk_scene_renders(true);
    const bool failed = player->exhibit.failed;
    player->now = now;
    exhibit_advance(&player->exhibit, now, size);
    if (!nt_tree_focus(player->tree).tree) (void)nt_tree_set_focus(player->tree, player->stage);
    /* The exhibit's last frame stands where nothing in it asked to be drawn again. */
    if (nk_scene_renders(false) - renders == nk_scene_renders(true) - kept && renders &&
        failed == player->exhibit.failed && !nk_app_every_frame()) return;
    (void)nt_tree_invalidate(player->tree, player->stage, NT_INVALIDATE_PAINT);
}

int main(int argc, char **argv)
{
    const ExhibitSpec *spec = NULL;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--list")) {
            for (size_t k = 0; k < exhibit_count(); ++k) printf("%-12s %s\n", exhibit_spec(k)->id, exhibit_spec(k)->line);
            return 0;
        }
        for (size_t k = 0; k < exhibit_count() && !spec; ++k)
            if (!strcmp(argv[i], exhibit_spec(k)->id)) spec = exhibit_spec(k);
    }
    if (!spec) {
        fprintf(stderr, "usage: nocturne-play ID [--serve [PORT]] [--size CxR --fps N --seconds S --dump PATH]\n       nocturne-play --list\n");
        return 2;
    }
    Player player = {0};
    if (nt_tree_create(NULL, &player.tree) != NT_RESULT_OK) return 1;
    if (nt_tree_mount(player.tree, (NtNodeId){0}, &stage_ops, &player, (NtMountOptions){true, true, true}, &player.stage) != NT_RESULT_OK) return 1;
    if (!exhibit_open(&player.exhibit, spec)) {
        fprintf(stderr, "%s: %s\n", spec->id, player.exhibit.error);
        return 1;
    }
    nk_story_set(spec->story, 0);
    const NkAppOptions options = {.name = spec->title, .tree = player.tree, .matte = {0, 0, 0, 255}, .frame = frame,
                                  .user = &player, .size = {120, 36}};
    const int status = nk_app_run(&options, &argc, argv);
    if (player.exhibit.failed) fprintf(stderr, "%s: %s\n", spec->id, player.exhibit.error);
    exhibit_close(&player.exhibit);
    nt_tree_destroy(player.tree);
    return status || player.exhibit.failed;
}
