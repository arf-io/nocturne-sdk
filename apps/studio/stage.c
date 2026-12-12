/* The stage: the project compiled to a live scene. */
#include "studio.h"

#include <nocturne/scene_graph.h>
#include <nocturne/scene_simulation.h>
#include <nocturne/scene_spatial.h>

#include <nocturne/scene_feed.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static bool pinned_clock;

void stage_pin_clock(bool pinned) { pinned_clock = pinned; }

/* The playhead in microseconds, rounded: frame times given in whole microseconds come back exact. */
static NtTimeUs playhead_us(const Studio *studio) { return (NtTimeUs)(studio->playhead * 1e6 + 0.5); }

void studio_status(Studio *studio, bool bad, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vsnprintf(studio->status, sizeof studio->status, format, args);
    va_end(args);
    studio->status_bad = bad;
    studio->status_at = studio->now;
}

/* A scene with everything registered, and, for a Gallery screen, its feed's formulas (feed: where its feed goes, or NULL to close it). */
static NtScene *new_scene_for(const Project *project, ExampleFeed **feed)
{
    NtScene *scene = NULL;
    if (feed) *feed = NULL;
    if (nt_scene_create(NULL, NULL, &scene) != NT_RESULT_OK) return NULL;
    nt_scene_register_stock(scene);
    nt_scene_register_graph(scene);
    nt_scene_register_spatial(scene);
    nt_scene_register_simulation(scene);
    if (project && project->feed[0]) {
        ExampleFeed *opened = example_feed_open(project->feed, scene, project->columns, project->rows);
        if (feed) *feed = opened;
        else example_feed_close(opened);
    }
    return scene;
}

/* Build the scene from nothing. On failure the previous scene stays on the stage. */
void stage_rebuild(Studio *studio)
{
    studio->rebuild = false;
    ExampleFeed *feed = NULL;
    NtScene *scene = new_scene_for(&studio->project, &feed);
    char *steps = project_steps(&studio->project);
    bool ok = scene && steps && nt_scene_command(scene, (NtByteView){steps, strlen(steps)}) == NT_RESULT_OK;
    if (!ok) snprintf(studio->scene_error, sizeof studio->scene_error, "%s", scene ? nt_scene_error(scene) : "no scene");
    free(steps);
    if (ok) {
        const NtTimeUs at = playhead_us(studio);
        ok = nt_scene_advance(scene, at, nk_app_reduced() ? NT_MOTION_REDUCED : NT_MOTION_FULL) == NT_RESULT_OK;
        if (!ok) snprintf(studio->scene_error, sizeof studio->scene_error, "%s", nt_scene_error(scene));
    }
    if (ok) {
        /* A screen the scene takes but cannot draw is refused too: the stage would only go blank. */
        const NtFrame *frame;
        const NtResult drawn = nt_scene_render(scene, (NtCellSize){(uint32_t)studio->project.columns, (uint32_t)studio->project.rows}, &frame);
        ok = drawn == NT_RESULT_OK;
        if (!ok) snprintf(studio->scene_error, sizeof studio->scene_error, "the scene takes it but cannot draw it (result %d)", (int)drawn);
    }
    if (!ok) {
        example_feed_close(feed);
        if (scene) nt_scene_destroy(scene);
        return;
    }
    example_feed_close(studio->example);
    studio->example = feed;
    if (studio->scene) nt_scene_destroy(studio->scene);
    studio->scene = scene;
    /* The live data starts over with the scene. */
    nt_scene_feeds_destroy(studio->feeds);
    studio->feeds = NULL;
    char *feeds = project_feeds(&studio->project);
    /* The clock shows the time of day, or in a headless run midnight, 1 January 1970, plus the scene's time. */
    NtSceneFeedOptions clock = {0};
    if (!pinned_clock) {
        const time_t wall = time(NULL);
        struct tm utc;
        if (gmtime_r(&wall, &utc)) {
            utc.tm_isdst = -1;
            clock.utc_offset_seconds = (int32_t)difftime(wall, mktime(&utc));
        }
        clock.wall_seconds = (int64_t)wall - (int64_t)studio->playhead;
    }
    const bool read = !feeds || nt_scene_feeds_create(NULL, (NtByteView){feeds, strlen(feeds)}, &clock, &studio->feeds) == NT_RESULT_OK;
    free(feeds);
    studio->feeds_failed = !read;
    if (!read) studio_status(studio, true, "the live data is not valid: every entry needs op, id, field and a known source");
    studio->frame = NULL;
    studio->scene_seconds = studio->playhead;
    studio->scene_error[0] = 0;
}

bool stage_accepts(const Project *project, double seconds, char *why, size_t capacity)
{
    NtScene *scene = new_scene_for(project, NULL);
    char *steps = project_steps(project);
    bool ok = scene && steps && nt_scene_command(scene, (NtByteView){steps, strlen(steps)}) == NT_RESULT_OK;
    ok = ok && nt_scene_advance(scene, (NtTimeUs)(seconds * 1e6), NT_MOTION_FULL) == NT_RESULT_OK;
    const NtFrame *frame;
    NtResult drawn = NT_RESULT_OK;
    if (ok) ok = (drawn = nt_scene_render(scene, (NtCellSize){(uint32_t)project->columns, (uint32_t)project->rows}, &frame)) == NT_RESULT_OK;
    if (!ok && why) {
        if (drawn != NT_RESULT_OK) snprintf(why, capacity, "the scene takes it but cannot draw it (result %d)", (int)drawn);
        else snprintf(why, capacity, "%s", scene ? nt_scene_error(scene) : "no scene");
    }
    free(steps);
    if (scene) nt_scene_destroy(scene);
    return ok;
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
    studio->unsaved = studio->edited = true;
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
    if (studio->example) {
        example_feed_run(studio->example, playhead_us(studio));
        if (example_feed_error(studio->example)[0] && !studio->feeds_failed) {
            studio->feeds_failed = true;
            studio_status(studio, true, "the screen's feed was refused: %s", example_feed_error(studio->example));
        }
    }
    if (studio->feeds && nt_scene_feeds_run(studio->feeds, studio->scene, playhead_us(studio)) != NT_RESULT_OK && !studio->feeds_failed) {
        studio->feeds_failed = true;
        studio_status(studio, true, "live data was refused: %s", nt_scene_feeds_error(studio->feeds));
    }
    if (nt_scene_advance(studio->scene, playhead_us(studio), nk_app_reduced() ? NT_MOTION_REDUCED : NT_MOTION_FULL) == NT_RESULT_OK)
        studio->scene_seconds = studio->playhead;
    const NtCellSize size = {(uint32_t)studio->project.columns, (uint32_t)studio->project.rows};
    if (nt_scene_render(studio->scene, size, &studio->frame) != NT_RESULT_OK) studio->frame = NULL;
}
