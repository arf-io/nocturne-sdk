/* A scene document on the POSIX terminal host, with a headless mode.
 *
 *   terminal_host SCREEN.json [--reduced]          in a terminal; q, Ctrl+Q or Ctrl+C quits
 *   terminal_host SCREEN.json --dump OUT.cells [--time MS] [--size CxR]
 *
 * The scene is drawn at the terminal's size and follows it when it changes.
 * The scene owns its own tree; the terminal gets an outer tree with one
 * stage component that projects the scene's frame and passes input to the
 * scene's dispatch, so pointer and key input becomes scene events.
 *
 * Headless, the scene is advanced once to MS and its frame is written in
 * the format of scene_json --dump: "x<TAB>y<TAB>scalar<TAB>fg<TAB>bg". */
#include <nocturne/abi.h>
#include <nocturne/json.h>
#include <nocturne/panel_transform.h>
#include <nocturne/posix_host.h>
#include <nocturne/scene.h>
#include <nocturne/text.h>

#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

typedef struct App {
    NtScene *scene;
    const NtFrame *frame;   /* the scene's last frame; borrowed from the scene's tree */
    NtCellSize size;        /* the terminal's size, from the host */
    NtMotionPolicy motion;
    bool quit;
} App;

/* ---- the stage: one component that shows the scene ------------------- */

static NtResult stage_measure(const void *state, NtMeasureContext *context, NtConstraints constraints, NtCellSize *preferred)
{
    (void)state; (void)context;
    *preferred = (NtCellSize){constraints.columns.bounded ? constraints.columns.max : 80,
                              constraints.rows.bounded ? constraints.rows.max : 24};
    return NT_RESULT_OK;
}

static NtResult stage_layout(const void *state, NtLayoutContext *context, NtCellSize assigned)
{
    (void)state; (void)context; (void)assigned;
    return NT_RESULT_OK;
}

static NtResult stage_paint(const void *state, NtPaintContext *paint, NtCellSize assigned)
{
    const App *app = state;
    if (!app->frame) return NT_RESULT_OK;
    const NtCellSize source = nt_frame_size(app->frame);
    const NtCellSize shown = {source.columns < assigned.columns ? source.columns : assigned.columns,
                              source.rows < assigned.rows ? source.rows : assigned.rows};
    const NtPanelLayer layer = {.source = app->frame, .region = {{0, 0}, shown}, .viewport = {{0, 0}, shown},
                                .pose = {.scale = {1.0, 1.0}, .opacity = 1.0}};
    return nt_paint_project_panels(paint, &layer, 1);
}

static bool types_text(const NtEvent *event)
{
    const uint32_t chord = NT_MOD_ALT | NT_MOD_CONTROL | NT_MOD_SUPER | NT_MOD_HYPER | NT_MOD_META;
    return event->kind == NT_EVENT_KEY && event->data.key.state != NT_KEY_RELEASE && !(event->data.key.modifiers & chord) &&
           event->data.key.key >= 0x20 && event->data.key.key != 0x7f && event->data.key.key < 0x110000;
}

static NtResult stage_event(void *state, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    App *app = state;
    if (nt_event_phase(context) != NT_EVENT_TARGET) return NT_RESULT_OK;
    if (event->kind == NT_EVENT_KEY && event->data.key.state == NT_KEY_PRESS) {
        const NtKeyInput key = event->data.key;
        /* The host puts the terminal in raw mode, so Ctrl+C arrives as a key, not as SIGINT. */
        if ((key.modifiers & NT_MOD_CONTROL) && (key.key == 'q' || key.key == 'c')) { app->quit = true; return NT_RESULT_OK; }
        if (key.key == 'q' && !(key.modifiers & ~(uint32_t)NT_MOD_SHIFT)) { app->quit = true; return NT_RESULT_OK; }
    }
    if (event->kind == NT_EVENT_POINTER_DOWN) reply->capture = NT_CAPTURE_TAKE;
    if (event->kind == NT_EVENT_POINTER_UP) reply->capture = NT_CAPTURE_RELEASE;
    NtDispatchResult routed;
    const NtDispatchPolicy policy = {.traverse_focus = true};
    (void)nt_scene_dispatch(app->scene, event, (NtByteView){0}, &policy, &routed);
    /* The tree sends a key's text as a following TEXT event only when the key is not consumed. */
    reply->consume = !types_text(event);
    reply->invalidate = NT_INVALIDATE_PAINT;
    return NT_RESULT_OK;
}

static const NtComponentOps stage_ops = {.measure = stage_measure, .layout = stage_layout, .paint = stage_paint, .event = stage_event};

/* ---- time and size ---------------------------------------------------- */

static NtTimeUs monotonic_us(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (NtTimeUs)now.tv_sec * 1000000u + (NtTimeUs)now.tv_nsec / 1000u;
}

typedef struct Resize { App *app; NtTree *tree; NtNodeId stage; } Resize;

/* The host has published the outer tree at a new size: draw the scene at it. */
static NtResult after_resize(void *context, NtCellSize size)
{
    Resize *resize = context;
    resize->app->size = size;
    NtResult result = nt_scene_render(resize->app->scene, size, &resize->app->frame);
    if (result == NT_RESULT_OK) result = nt_tree_invalidate(resize->tree, resize->stage, NT_INVALIDATE_PAINT);
    return result;
}

/* ---- the two modes ---------------------------------------------------- */

static int dump(App *app, const char *path, long long time_ms, NtCellSize size)
{
    if (nt_scene_advance(app->scene, (NtTimeUs)time_ms * 1000u, app->motion) != NT_RESULT_OK ||
        nt_scene_render(app->scene, size, &app->frame) != NT_RESULT_OK) {
        fprintf(stderr, "terminal_host: %s\n", nt_scene_error(app->scene));
        return 1;
    }
    FILE *out = fopen(path, "w");
    if (!out) { fprintf(stderr, "terminal_host: cannot write %s\n", path); return 1; }
    for (int32_t y = 0; y < (int32_t)size.rows; ++y)
        for (int32_t x = 0; x < (int32_t)size.columns; ++x) {
            NtCellView cell;
            if (nt_frame_cell(app->frame, (NtCellPoint){x, y}, &cell) != NT_RESULT_OK) { fclose(out); return 1; }
            uint32_t scalar = 32;
            size_t offset = 0;
            if (cell.glyph.count) (void)nt_utf8_decode(cell.glyph, &offset, &scalar);
            const NtRgba f = cell.style.foreground, b = cell.style.background;
            fprintf(out, "%d\t%d\t%u\t%u\t%u\n", (int)x, (int)y, (unsigned)scalar,
                    (unsigned)f.red << 16 | (unsigned)f.green << 8 | f.blue,
                    (unsigned)b.red << 16 | (unsigned)b.green << 8 | b.blue);
        }
    return fclose(out) == 0 ? 0 : 1;
}

static int run_terminal(App *app)
{
    NtPosixTerminalReport report;
    if (nt_posix_terminal_probe(STDIN_FILENO, STDOUT_FILENO, NULL, &report) != NT_RESULT_OK || !report.host_available) {
        fputs("terminal_host: stdin and stdout must be one terminal (or use --dump)\n", stderr);
        return 1;
    }
    NtTree *tree = NULL;
    NtNodeId stage;
    if (nt_tree_create(NULL, &tree) != NT_RESULT_OK ||
        nt_tree_mount(tree, (NtNodeId){0}, &stage_ops, app, (NtMountOptions){true, true, true}, &stage) != NT_RESULT_OK) {
        fputs("terminal_host: the stage could not be mounted\n", stderr);
        nt_tree_destroy(tree);
        return 1;
    }
    /* The palette is only read for indexed colour; the probe chooses the mode. */
    NtRgba palette[NT_XTERM256_COLORS];
    nt_xterm256_palette(palette, NT_XTERM256_COLORS);
    const NtPosixHostOptions options = {
        .input_fd = STDIN_FILENO, .output_fd = STDOUT_FILENO, .capabilities = report.capabilities,
        .matte = {12, 13, 22, 255}, .palette = {palette, NT_XTERM256_COLORS}, .motion = app->motion,
        .output_timeout_ms = 250, .alternate_screen = true, .hide_cursor = true, .report_focus = true,
        .catch_signals = true,
    };
    NtPosixHost *host = NULL;
    const NtTimeUs epoch = monotonic_us();
    if (nt_posix_host_open(tree, 0, NULL, &options, &host) != NT_RESULT_OK) {
        fputs("terminal_host: the terminal could not be opened\n", stderr);
        nt_tree_destroy(tree);
        return 1;
    }
    Resize resize = {app, tree, stage};
    int status = nt_posix_host_set_after_resize(host, after_resize, &resize) == NT_RESULT_OK ? 0 : 1;
    const NtDispatchPolicy policy = {.traverse_focus = false};
    int signal_number = 0;
    const char *host_failure = NULL;
    while (!status && !app->quit) {
        const NtTimeUs now = monotonic_us() - epoch;
        if (nt_scene_advance(app->scene, now, app->motion) != NT_RESULT_OK ||
            (app->size.columns && nt_scene_render(app->scene, app->size, &app->frame) != NT_RESULT_OK)) {
            status = 1;
            break;
        }
        (void)nt_tree_invalidate(tree, stage, NT_INVALIDATE_PAINT);
        NtPosixStep step;
        const NtResult stepped = nt_posix_host_step(host, now, &policy, &step);
        if (stepped != NT_RESULT_OK) { host_failure = nt_result_name(stepped); status = 1; break; }
        if (step.signal_number) { signal_number = step.signal_number; break; }
        /* Focus needs a published node: give it to the stage after the first frame. */
        if (!nt_tree_focus(tree).tree) (void)nt_tree_set_focus(tree, stage);
        /* Sleep until input, the decoder's Escape deadline, or the next frame. */
        int wait_ms = 16;
        NtTimeUs deadline;
        if (nt_posix_host_input_deadline(host, &deadline)) {
            const NtTimeUs at = monotonic_us() - epoch;
            const int until = deadline > at ? (int)((deadline - at) / 1000u) + 1 : 0;
            if (until < wait_ms) wait_ms = until;
        }
        struct pollfd input = {.fd = STDIN_FILENO, .events = POLLIN};
        (void)poll(&input, 1, wait_ms);
    }
    /* Destroy closes the host first: the terminal is restored before anything is printed. */
    nt_posix_host_destroy(host);
    nt_tree_destroy(tree);
    if (status) fprintf(stderr, "terminal_host: %s\n", host_failure ? host_failure : nt_scene_error(app->scene));
    if (signal_number) return 128 + signal_number;
    return status;
}

/* ---- the document ----------------------------------------------------- */

static char *slurp(const char *path, size_t *length)
{
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    char *text = NULL;
    size_t used = 0, capacity = 0, got;
    char chunk[65536];
    while ((got = fread(chunk, 1, sizeof chunk, file)) > 0) {
        if (used + got > capacity) {
            capacity = (used + got) * 2;
            char *grown = realloc(text, capacity);
            if (!grown) { free(text); fclose(file); return NULL; }
            text = grown;
        }
        memcpy(text + used, chunk, got);
        used += got;
    }
    fclose(file);
    *length = used;
    return text ? text : calloc(1, 1);
}

int main(int argc, char **argv)
{
    const char *path = NULL, *dump_path = NULL;
    long long time_ms = 0;
    NtCellSize size = {0, 0};
    App app = {.motion = NT_MOTION_FULL};
    for (int i = 1; i < argc; ++i) {
        const bool more = i + 1 < argc;
        if (!strcmp(argv[i], "--dump") && more) dump_path = argv[++i];
        else if (!strcmp(argv[i], "--time") && more) time_ms = atoll(argv[++i]);
        else if (!strcmp(argv[i], "--size") && more) {
            unsigned c = 0, r = 0;
            if (sscanf(argv[++i], "%ux%u", &c, &r) != 2 || !c || !r) { fputs("terminal_host: --size CxR\n", stderr); return 2; }
            size = (NtCellSize){c, r};
        } else if (!strcmp(argv[i], "--reduced")) app.motion = NT_MOTION_REDUCED;
        else if (!path && argv[i][0] != '-') path = argv[i];
        else { fprintf(stderr, "terminal_host: unexpected argument %s\n", argv[i]); return 2; }
    }
    if (!path) {
        fputs("usage: terminal_host SCREEN.json [--reduced] [--dump OUT.cells [--time MS] [--size CxR]]\n", stderr);
        return 2;
    }
    size_t length = 0;
    char *text = slurp(path, &length);
    NtJson *doc = NULL;
    NtJsonError error;
    if (!text || nt_json_parse(NULL, (NtByteView){text, length}, NULL, &doc, &error) != NT_RESULT_OK) {
        fprintf(stderr, "terminal_host: cannot read %s%s%s\n", path, text ? ": " : "", text ? error.message : "");
        free(text);
        return 2;
    }
    const uint32_t steps = nt_json_field(doc, 0, "steps"), designed = nt_json_field(doc, 0, "size");
    if (!size.columns && designed != NT_JSON_NONE && nt_json_token(doc, designed)->count == 2)
        size = (NtCellSize){(uint32_t)nt_json_token(doc, designed + 1)->number, (uint32_t)nt_json_token(doc, designed + 2)->number};
    if (!size.columns) size = (NtCellSize){80, 24};
    int status = 1;
    if (steps == NT_JSON_NONE) fprintf(stderr, "terminal_host: %s has no steps\n", path);
    else if (nt_scene_create(NULL, NULL, &app.scene) != NT_RESULT_OK || nt_scene_register_stock(app.scene) != NT_RESULT_OK)
        fputs("terminal_host: the scene could not be created\n", stderr);
    else if (nt_scene_command(app.scene, nt_json_span(doc, steps)) != NT_RESULT_OK)
        fprintf(stderr, "terminal_host: %s: %s\n", path, nt_scene_error(app.scene));
    else status = dump_path ? dump(&app, dump_path, time_ms, size) : run_terminal(&app);
    nt_scene_destroy(app.scene);
    nt_json_destroy(doc);
    free(text);
    return status;
}
