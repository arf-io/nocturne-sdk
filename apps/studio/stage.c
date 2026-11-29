/* The stage: the project compiled to a live scene. */
#include "studio.h"

#include <nocturne/scene_graph.h>
#include <nocturne/scene_simulation.h>
#include <nocturne/scene_spatial.h>

#define NOCTURNE_STOCK_IMPLEMENTATION
#include "nocturne_stock.h"
#define NOCTURNE_FEED_IMPLEMENTATION
#include "nocturne_feed.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void studio_status(Studio *studio, bool bad, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vsnprintf(studio->status, sizeof studio->status, format, args);
    va_end(args);
    studio->status_bad = bad;
    studio->status_at = studio->now;
}

static NtScene *new_scene(void)
{
    NtScene *scene = NULL;
    if (nt_scene_create(NULL, NULL, &scene) != NT_RESULT_OK) return NULL;
    nt_scene_register_stock(scene);
    nt_scene_register_graph(scene);
    nt_scene_register_spatial(scene);
    nt_scene_register_simulation(scene);
    /* The named formulas an exported program registers too (nocturne_stock.h). */
    nocturne_stock_register(scene);
    return scene;
}

/* Build the scene from nothing. On failure the previous scene stays on the stage. */
void stage_rebuild(Studio *studio)
{
    studio->rebuild = false;
    NtScene *scene = new_scene();
    char *steps = project_steps(&studio->project);
    bool ok = scene && steps && nt_scene_command(scene, (NtByteView){steps, strlen(steps)}) == NT_RESULT_OK;
    if (!ok) snprintf(studio->scene_error, sizeof studio->scene_error, "%s", scene ? nt_scene_error(scene) : "no scene");
    free(steps);
    if (ok) {
        const NtTimeUs at = (NtTimeUs)(studio->playhead * 1e6);
        ok = nt_scene_advance(scene, at, nk_app_reduced() ? NT_MOTION_REDUCED : NT_MOTION_FULL) == NT_RESULT_OK;
        if (!ok) snprintf(studio->scene_error, sizeof studio->scene_error, "%s", nt_scene_error(scene));
    }
    if (!ok) {
        if (scene) nt_scene_destroy(scene);
        return;
    }
    if (studio->scene) nt_scene_destroy(studio->scene);
    studio->scene = scene;
    /* The live data starts over with the scene. */
    nocturne_feeds_destroy(studio->feeds);
    char *feeds = project_feeds(&studio->project);
    studio->feeds = feeds ? nocturne_feeds_create(feeds) : NULL;
    free(feeds);
    studio->feeds_failed = false;
    studio->frame = NULL;
    studio->scene_seconds = studio->playhead;
    studio->scene_error[0] = 0;
}

bool stage_command(Studio *studio, const char *json)
{
    if (!studio->scene) return false;
    if (nt_scene_command(studio->scene, (NtByteView){json, strlen(json)}) == NT_RESULT_OK) return true;
    snprintf(studio->scene_error, sizeof studio->scene_error, "%s", nt_scene_error(studio->scene));
    return false;
}

bool stage_try(Studio *studio, void (*apply)(Studio *studio, void *context), void *context, const char *what)
{
    Project before = {0};
    project_copy(&before, &studio->project);
    apply(studio, context);
    stage_rebuild(studio);
    if (studio->scene_error[0]) {
        studio_status(studio, true, "%s: %s", what, studio->scene_error);
        project_clear(&studio->project);
        studio->project = before;
        studio->scene_error[0] = 0;
        stage_rebuild(studio);
        return false;
    }
    project_clear(&before);
    timeline_settle(studio);
    history_push(&studio->history, &studio->project);
    studio->unsaved = true;
    studio->code_stale = true;
    return true;
}

void stage_update(Studio *studio, NtTimeUs now)
{
    if (studio->playing) {
        const double loop = studio->project.seconds > 0.25 ? studio->project.seconds : 0.25;
        double at = studio->play_from + (double)(now - studio->play_from_wall) / 1e6;
        if (at >= loop) {
            /* Around again: the scene's clock only runs forward, so it starts over. */
            at -= loop * (double)(long)(at / loop);
            studio->play_from = at;
            studio->play_from_wall = now;
            studio->rebuild = true;
        }
        studio->playhead = at;
    }
    if (studio->playhead + 1e-9 < studio->scene_seconds) studio->rebuild = true;
    if (studio->rebuild || !studio->scene) stage_rebuild(studio);
    if (!studio->scene) return;
    if (studio->feeds && nocturne_feeds_run(studio->feeds, studio->scene, (NtTimeUs)(studio->playhead * 1e6)) != NT_RESULT_OK && !studio->feeds_failed) {
        studio->feeds_failed = true;
        studio_status(studio, true, "live data was refused: %s", nocturne_feeds_error(studio->feeds));
    }
    if (nt_scene_advance(studio->scene, (NtTimeUs)(studio->playhead * 1e6), nk_app_reduced() ? NT_MOTION_REDUCED : NT_MOTION_FULL) == NT_RESULT_OK)
        studio->scene_seconds = studio->playhead;
    const NtCellSize size = {(uint32_t)studio->project.columns, (uint32_t)studio->project.rows};
    if (nt_scene_render(studio->scene, size, &studio->frame) != NT_RESULT_OK) studio->frame = NULL;
}
