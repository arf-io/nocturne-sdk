/* nocturne_app.h: run a scene document as a terminal application.
 *
 * One header on the plain SDK, with no other code behind it. The Studio's C
 * export includes it; so can anything else that has a document and wants a
 * window for it.
 *
 *   #define NOCTURNE_APP_IMPLEMENTATION
 *   #include "nocturne_app.h"
 *   static void feed(NtScene *scene, NtTimeUs now, void *user) { ... nt_scene_command ... }
 *   int main(int argc, char **argv)
 *   { return nocturne_app_main(argc, argv, "Title", STEPS_JSON, LIVE_JSON, 96, 28, feed, NULL); }
 *
 * The document is drawn at its designed size, centred in the terminal.
 * Keys, text, paste, the pointer and the wheel go to the scene. Ctrl+Q
 * and Ctrl+C leave. LIVE_JSON (or NULL) is the screen's live data, run
 * by <nocturne/scene_feed.h> before the feed on every frame.
 *
 * Headless, as every Studio export in every language runs:
 *
 *   program --seconds S [--fps N] [--dump PATH]
 *
 * frame k is run at round(k * 1e6 / N) microseconds (N defaults to 30)
 * while that is within S, the live data's clock showing midnight, 1 January
 * 1970, plus the scene's time, and the last frame is
 * written to PATH, one line per cell: x y scalar fg bg lead, colours
 * flattened over black. The Studio writes the same cells for the same
 * screen (nocturne-studio FILE --scene-dump PATH --scene-seconds S).
 *
 * NOCTURNE_APP_CHECK=SECONDS in the environment runs the program without a
 * terminal instead: the feed and the clock for that long at 30 frames a
 * second, with keys and pointer presses sent to the scene along the way,
 * and exits 0, or 1 with the scene's error if any command or frame failed.
 *
 * Link Nocturne::posix_host; define NOCTURNE_APP_GRAPH,
 * NOCTURNE_APP_SPATIAL or NOCTURNE_APP_SIMULATION (and link the library)
 * when the document uses those vocabularies. */
#ifndef NOCTURNE_APP_H
#define NOCTURNE_APP_H

#include <nocturne/blend.h>
#include <nocturne/scene.h>

/* Called before every frame with the scene's time: send commands to change it. */
typedef void (*NocturneFeed)(NtScene *scene, NtTimeUs now, void *user);

/* Returns a process exit status. steps is the document's array of commands;
 * live is its live data (a JSON array, see <nocturne/scene_feed.h>) or NULL. */
int nocturne_app_main(int argc, char **argv, const char *title, const char *steps, const char *live, unsigned columns,
                      unsigned rows, NocturneFeed feed, void *user);
/* The same without arguments or live data. */
int nocturne_app_run(const char *title, const char *steps, unsigned columns, unsigned rows, NocturneFeed feed, void *user);

#endif

#ifdef NOCTURNE_APP_IMPLEMENTATION

#include <nocturne/panel_transform.h>
#include <nocturne/posix_host.h>
#include <nocturne/scene_feed.h>
#include <nocturne/text.h>
#ifdef NOCTURNE_APP_GRAPH
#include <nocturne/scene_graph.h>
#endif
#ifdef NOCTURNE_APP_SPATIAL
#include <nocturne/scene_spatial.h>
#endif
#ifdef NOCTURNE_APP_SIMULATION
#include <nocturne/scene_simulation.h>
#endif

#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

typedef struct NocturneApp {
    NtScene *scene;
    NtSceneFeeds *live;
    NocturneFeed feed;
    void *user;
    const NtFrame *frame;
    NtCellSize design;
    NtCellPoint origin;         /* where the document sits in the window */
    bool quit;
} NocturneApp;

static NtResult nocturne_app_measure(const void *state, NtMeasureContext *context, NtConstraints constraints, NtCellSize *preferred)
{
    const NocturneApp *app = state;
    (void)context;
    *preferred = (NtCellSize){constraints.columns.bounded ? constraints.columns.max : app->design.columns,
                              constraints.rows.bounded ? constraints.rows.max : app->design.rows};
    return NT_RESULT_OK;
}

static NtResult nocturne_app_layout(const void *state, NtLayoutContext *context, NtCellSize assigned)
{
    (void)state; (void)context; (void)assigned;
    return NT_RESULT_OK;
}

static NtResult nocturne_app_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    NocturneApp *app = (NocturneApp *)state;
    if (!app->frame) return NT_RESULT_OK;
    const NtCellSize size = nt_frame_size(app->frame);
    const uint32_t columns = size.columns < assigned.columns ? size.columns : assigned.columns;
    const uint32_t rows = size.rows < assigned.rows ? size.rows : assigned.rows;
    app->origin = (NtCellPoint){(int32_t)((assigned.columns - columns) / 2), (int32_t)((assigned.rows - rows) / 2)};
    const NtPanelLayer layer = {
        .source = app->frame, .region = {{0, 0}, {columns, rows}}, .viewport = {app->origin, {columns, rows}},
        .pose = {.scale = {1.0, 1.0}, .opacity = 1.0},
    };
    return nt_paint_project_panels(paint, &layer, 1);
}

static NtResult nocturne_app_event(void *state, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    NocturneApp *app = state;
    if (nt_event_phase(context) != NT_EVENT_TARGET) return NT_RESULT_OK;
    NtEvent copy = *event;
    if (event->kind == NT_EVENT_KEY) {
        const NtKeyInput pressed = event->data.key;
        if ((pressed.modifiers & NT_MOD_CONTROL) && (pressed.key == 'q' || pressed.key == 'c')) { app->quit = true; return NT_RESULT_OK; }
    } else if (event->kind == NT_EVENT_POINTER_DOWN || event->kind == NT_EVENT_POINTER_MOVE || event->kind == NT_EVENT_POINTER_UP) {
        copy.data.pointer.position.x -= app->origin.x;
        copy.data.pointer.position.y -= app->origin.y;
        if (event->kind == NT_EVENT_POINTER_DOWN) reply->capture = NT_CAPTURE_TAKE;
        if (event->kind == NT_EVENT_POINTER_UP) reply->capture = NT_CAPTURE_RELEASE;
    } else if (event->kind == NT_EVENT_WHEEL) {
        copy.data.wheel.position.x -= app->origin.x;
        copy.data.wheel.position.y -= app->origin.y;
    }
    NtDispatchResult result = {0};
    const NtDispatchPolicy policy = {.traverse_focus = true};
    const bool used = nt_scene_dispatch(app->scene, &copy, (NtByteView){0}, &policy, &result) == NT_RESULT_OK && result.consumed;
    /* A press focuses what it lands on, when that takes focus (a prompt, an editor). */
    if (event->kind == NT_EVENT_POINTER_DOWN) {
        NtNodeId hit;
        if (nt_tree_hit(nt_scene_tree(app->scene), copy.data.pointer.position, &hit) == NT_RESULT_OK && hit.tree)
            (void)nt_tree_set_focus(nt_scene_tree(app->scene), hit);
    }
    /* The tree delivers a key's text only when the key was not consumed, so a
     * key that types a character is left for its text to follow, unless the
     * screen has used the key itself (an editor with modes inserts from it). */
    const uint32_t chord = NT_MOD_ALT | NT_MOD_CONTROL | NT_MOD_SUPER | NT_MOD_HYPER | NT_MOD_META;
    const bool types = event->kind == NT_EVENT_KEY && event->data.key.state != NT_KEY_RELEASE && !(event->data.key.modifiers & chord) &&
                       event->data.key.key >= 0x20 && event->data.key.key != 0x7f && event->data.key.key < 0x110000;
    reply->consume = used || !types;
    reply->invalidate = NT_INVALIDATE_PAINT;
    return NT_RESULT_OK;
}

static NtTimeUs nocturne_app_clock(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (NtTimeUs)now.tv_sec * 1000000 + (NtTimeUs)now.tv_nsec / 1000;
}

/* One frame at now: the live data, the feed, the clock and the frame. */
static bool nocturne_app_frame(NocturneApp *app, NtTimeUs now)
{
    if (app->live && nt_scene_feeds_run(app->live, app->scene, now) != NT_RESULT_OK && getenv("NOCTURNE_APP_CHECK")) return false;
    if (app->feed) app->feed(app->scene, now, app->user);
    return nt_scene_advance(app->scene, now, NT_MOTION_FULL) == NT_RESULT_OK &&
           nt_scene_render(app->scene, app->design, &app->frame) == NT_RESULT_OK;
}

/* Linear-light source-over, as the terminal presenter flattens a cell. False
 * when the composite fails, so a dump is never written from a wrong color. */
static bool nocturne_app_over(NtRgba below, NtRgba above, NtRgba *out)
{
    *out = below;
    return nt_rgba_composite(below, above, NULL, out) == NT_RESULT_OK;
}

/* The frame, one line per cell: x y scalar fg bg lead, over black. It is written to
 * PATH.tmp and renamed over PATH when complete, so a failure leaves no partial
 * file and keeps the dump that was there. */
static bool nocturne_app_dump(const NtFrame *frame, const char *path)
{
    char temporary[4096];
    if (snprintf(temporary, sizeof temporary, "%s.tmp", path) >= (int)sizeof temporary) return false;
    FILE *file = fopen(temporary, "w");
    if (!file) return false;
    const NtCellSize size = nt_frame_size(frame);
    const NtRgba matte = {0, 0, 0, 255};
    for (uint32_t y = 0; y < size.rows; ++y)
        for (uint32_t x = 0; x < size.columns; ++x) {
            const NtCellPoint at = {(int32_t)x, (int32_t)y};
            NtCellView cell;
            if (nt_frame_cell(frame, at, &cell) != NT_RESULT_OK) continue;
            NtCellBackground background = {0};
            (void)nt_frame_background(frame, at, &background);
            NtRgba bg, fg;
            if (!nocturne_app_over(matte, background.color, &bg) || !nocturne_app_over(bg, cell.style.foreground, &fg)) {
                fclose(file);
                remove(temporary);
                return false;
            }
            uint32_t scalar = 0x20;
            const bool lead = cell.lead.x == at.x && cell.lead.y == at.y;
            if (cell.glyph.count && cell.style.foreground.alpha && lead) {
                size_t offset = 0;
                (void)nt_utf8_decode(cell.glyph, &offset, &scalar);
            }
            fprintf(file, "%u %u %u %u %u %d\n", x, y, scalar, (unsigned)(fg.red << 16 | fg.green << 8 | fg.blue),
                    (unsigned)(bg.red << 16 | bg.green << 8 | bg.blue), lead ? 1 : 0);
        }
    /* The data reaches the disk before the name does. */
    const bool written = fflush(file) == 0 && !ferror(file) && fsync(fileno(file)) == 0;
    if (fclose(file) != 0 || !written || rename(temporary, path) != 0) {
        remove(temporary);
        return false;
    }
    return true;
}

/* The program without a terminal on an exact clock: frame k at round(k * 1e6 / fps). */
static int nocturne_app_headless(NocturneApp *app, const char *title, double seconds, double fps, const char *path)
{
    const NtTimeUs end = (NtTimeUs)(seconds * 1e6 + 0.5);
    for (unsigned k = 0;; ++k) {
        const NtTimeUs now = (NtTimeUs)((double)k * 1e6 / fps + 0.5);
        if (now > end) break;
        if (app->live && nt_scene_feeds_run(app->live, app->scene, now) != NT_RESULT_OK) {
            fprintf(stderr, "%s: live data refused at %.3f s: %s\n", title, (double)now / 1e6, nt_scene_feeds_error(app->live));
            return 1;
        }
        if (app->feed) app->feed(app->scene, now, app->user);
        if (nt_scene_advance(app->scene, now, NT_MOTION_FULL) != NT_RESULT_OK ||
            nt_scene_render(app->scene, app->design, &app->frame) != NT_RESULT_OK) {
            fprintf(stderr, "%s: at %.3f s: %s\n", title, (double)now / 1e6, nt_scene_error(app->scene));
            return 1;
        }
    }
    if (path && !nocturne_app_dump(app->frame, path)) {
        fprintf(stderr, "%s: cannot write %s\n", title, path);
        return 1;
    }
    return 0;
}

/* The program without a terminal: time, the feed and input, checked. */
static int nocturne_app_check(NocturneApp *app, const char *title, double seconds)
{
    static const uint32_t keys[] = {NT_KEY_TAB, NT_KEY_DOWN, NT_KEY_DOWN, NT_KEY_ENTER, NT_KEY_UP, 'a', NT_KEY_TAB, NT_KEY_ENTER, NT_KEY_ESCAPE};
    const NtDispatchPolicy policy = {.traverse_focus = true};
    const int frames = (int)(seconds * 30.0);
    for (int frame = 0; frame <= frames; ++frame) {
        const NtTimeUs now = (NtTimeUs)frame * 1000000 / 30;
        if (!nocturne_app_frame(app, now)) {
            fprintf(stderr, "%s: at %.2f s: %s\n", title, (double)now / 1e6,
                    app->live && nt_scene_feeds_error(app->live)[0] ? nt_scene_feeds_error(app->live) : nt_scene_error(app->scene));
            return 1;
        }
        if (frame % 10 == 5) {
            const int k = frame / 10 % (int)(sizeof keys / sizeof keys[0]);
            NtEvent event = {.kind = NT_EVENT_KEY, .at = now};
            event.data.key = (NtKeyInput){keys[k], 0, NT_KEY_PRESS};
            const char text[2] = {(char)keys[k], 0};
            NtDispatchResult result;
            (void)nt_scene_dispatch(app->scene, &event, keys[k] < 0x80 ? (NtByteView){text, 1} : (NtByteView){0}, &policy, &result);
        } else if (frame % 30 == 20) {
            /* A press and release somewhere new each second. */
            const NtCellPoint at = {(int32_t)((uint32_t)(frame * 7) % (app->design.columns ? app->design.columns : 1)),
                                    (int32_t)((uint32_t)(frame * 3) % (app->design.rows ? app->design.rows : 1))};
            NtEvent event = {.kind = NT_EVENT_POINTER_DOWN, .at = now};
            event.data.pointer = (NtPointerInput){1, at, NT_BUTTON_PRIMARY, NT_BUTTON_PRIMARY, true, 0};
            NtDispatchResult result;
            (void)nt_scene_dispatch(app->scene, &event, (NtByteView){0}, &policy, &result);
            event.kind = NT_EVENT_POINTER_UP;
            event.data.pointer.pressed = 0;
            (void)nt_scene_dispatch(app->scene, &event, (NtByteView){0}, &policy, &result);
        }
    }
    printf("%s: %.1f s, %d frames, no command or frame refused\n", title, seconds, frames + 1);
    return 0;
}

int nocturne_app_run(const char *title, const char *steps, unsigned columns, unsigned rows, NocturneFeed feed, void *user)
{
    return nocturne_app_main(0, NULL, title, steps, NULL, columns, rows, feed, user);
}

int nocturne_app_main(int argc, char **argv, const char *title, const char *steps, const char *live, unsigned columns,
                      unsigned rows, NocturneFeed feed, void *user)
{
    static const NtComponentOps ops = {.measure = nocturne_app_measure, .layout = nocturne_app_layout,
                                       .paint = nocturne_app_paint, .event = nocturne_app_event};
    NocturneApp app = {.design = {columns, rows}, .feed = feed, .user = user};
    const char *dump = NULL;
    double seconds = -1.0, fps = 30.0;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--dump") && i + 1 < argc) dump = argv[++i];
        else if (!strcmp(argv[i], "--seconds") && i + 1 < argc) seconds = atof(argv[++i]);
        else if (!strcmp(argv[i], "--fps") && i + 1 < argc) fps = atof(argv[++i]);
        else {
            fprintf(stderr, "usage: %s [--seconds S] [--fps N] [--dump PATH]\n", argv[0]);
            return 2;
        }
    }
    const bool headless = dump || seconds >= 0.0;
    if (headless && seconds < 0.0) seconds = 4.0;
    if (headless && (!(seconds <= 3600.0) || !(fps >= 1.0 && fps <= 1000.0))) {
        fprintf(stderr, "%s: --seconds is 0 to 3600 and --fps 1 to 1000\n", title);
        return 2;
    }
    NtTree *tree = NULL;
    NtNodeId stage;
    NtPosixHost *host = NULL;
    int status = 1;
    if (nt_scene_create(NULL, NULL, &app.scene) != NT_RESULT_OK) return 1;
    nt_scene_register_stock(app.scene);
#ifdef NOCTURNE_APP_GRAPH
    nt_scene_register_graph(app.scene);
#endif
#ifdef NOCTURNE_APP_SPATIAL
    nt_scene_register_spatial(app.scene);
#endif
#ifdef NOCTURNE_APP_SIMULATION
    nt_scene_register_simulation(app.scene);
#endif
    if (live) {
        /* The clock shows the time of day; headless runs show midnight, 1 January 1970, plus the scene's time. */
        NtSceneFeedOptions clock = {0};
        if (!headless && !getenv("NOCTURNE_APP_CHECK")) {
            const time_t wall = time(NULL);
            struct tm utc;
            if (gmtime_r(&wall, &utc)) {
                utc.tm_isdst = -1;
                clock.utc_offset_seconds = (int32_t)difftime(wall, mktime(&utc));
            }
            clock.wall_seconds = (int64_t)wall;
        }
        if (nt_scene_feeds_create(NULL, (NtByteView){live, strlen(live)}, &clock, &app.live) != NT_RESULT_OK) {
            fprintf(stderr, "%s: the live data is not valid\n", title);
            goto done;
        }
    }
    /* The document, then the scene at time zero, drawn once: as the Studio's stage opens it. */
    if (nt_scene_command(app.scene, (NtByteView){steps, strlen(steps)}) != NT_RESULT_OK ||
        nt_scene_advance(app.scene, 0, NT_MOTION_FULL) != NT_RESULT_OK ||
        nt_scene_render(app.scene, app.design, &app.frame) != NT_RESULT_OK) {
        fprintf(stderr, "%s: %s\n", title, nt_scene_error(app.scene));
        goto done;
    }
    if (headless) {
        status = nocturne_app_headless(&app, title, seconds, fps, dump);
        goto done;
    }
    if (getenv("NOCTURNE_APP_CHECK")) {
        status = nocturne_app_check(&app, title, atof(getenv("NOCTURNE_APP_CHECK")));
        goto done;
    }
    NtPosixTerminalReport terminal;
    if (nt_posix_terminal_probe(STDIN_FILENO, STDOUT_FILENO, NULL, &terminal) != NT_RESULT_OK || !terminal.host_available) {
        fprintf(stderr, "%s needs a terminal on stdin and stdout\n", title);
        goto done;
    }
    if (nt_tree_create(NULL, &tree) != NT_RESULT_OK ||
        nt_tree_mount(tree, (NtNodeId){0}, &ops, &app, (NtMountOptions){true, true, true}, &stage) != NT_RESULT_OK) goto done;
    NtRgba palette[NT_XTERM256_COLORS];
    nt_xterm256_palette(palette, NT_XTERM256_COLORS);
    const NtPosixHostOptions options = {
        .input_fd = STDIN_FILENO, .output_fd = STDOUT_FILENO, .capabilities = terminal.capabilities,
        .matte = {0, 0, 0, 255}, .palette = {palette, NT_XTERM256_COLORS}, .output_timeout_ms = 250,
        .alternate_screen = true, .hide_cursor = true, .report_focus = true, .catch_signals = true,
    };
    if (nt_posix_host_open(tree, 0, NULL, &options, &host) != NT_RESULT_OK) goto done;
    /* Placed and focused before any input is read: what is typed before the first picture reaches the screen. */
    if (nt_tree_publish(tree, app.design) == NT_RESULT_OK) (void)nt_tree_set_focus(tree, stage);
    const NtDispatchPolicy policy = {.traverse_focus = false};
    const NtTimeUs epoch = nocturne_app_clock();
    status = 0;
    while (!app.quit) {
        const NtTimeUs wall = nocturne_app_clock(), now = wall - epoch;
        if (!nocturne_app_frame(&app, now)) {
            status = 1;
            break;
        }
        if (!nt_tree_focus(tree).tree) (void)nt_tree_set_focus(tree, stage);
        (void)nt_tree_invalidate(tree, stage, NT_INVALIDATE_PAINT);
        NtPosixStep step;
        if (nt_posix_host_step(host, now, &policy, &step) != NT_RESULT_OK) { status = 1; break; }
        if (step.signal_number) break;
        const NtTimeUs spent = nocturne_app_clock() - wall;
        if (spent < 16666) {
            struct pollfd input = {.fd = STDIN_FILENO, .events = POLLIN};
            (void)poll(&input, 1, (int)((16666 - spent) / 1000));
        }
    }
    nt_posix_host_destroy(host);
    host = NULL;
    if (status) fprintf(stderr, "%s: %s\n", title, nt_scene_error(app.scene));
done:
    if (host) nt_posix_host_destroy(host);
    if (tree) nt_tree_destroy(tree);
    nt_scene_feeds_destroy(app.live);
    nt_scene_destroy(app.scene);
    return status;
}

#endif
