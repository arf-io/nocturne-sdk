/* nk-probe: a kit application that reports what the run session did to it.
 *
 *   nk-probe --log FILE [--steps N] [--fixture] [--final PATH] [--copy TEXT] [--url URL]
 *            [--lend 'SHELL COMMAND'] [--lend-from tui|gui|headless] [--lend-at STEP | --lend-on-press]
 *            [--glib | --own-loop] [--attach-gui-at STEP] [--detach-on-x] [kit flags]
 *   nk-probe --available
 *
 * One focusable component asks for an update on every tick and repaints; a
 * post-process counts publishes; the frame hook counts steps. After N steps
 * (default 600) the probe quits and writes, to FILE, one line per thing
 * that happened (harnesses attached and detached, every input the
 * component received, every reserved key and its origin) and a summary.
 * Signal dispositions are compared before the run opens and after it
 * closes.
 *
 * --fixture paints a still frame that exercises what a window must show
 * as a terminal does: 24-bit backgrounds, text, wide glyphs, block
 * elements, braille, box drawing and translucent colours. --final writes
 * the last published frame as cells after the run closes. --available
 * prints the harness kinds this build can open (nk_run_available).
 * --glib runs under a GLib main loop whatever the harnesses (as an
 * application with its own GLib loop does), --own-loop steps the run from
 * a loop of the probe's own, with nk_run_step, nk_run_next_deadline and
 * nk_run_poll_fds (as an application with a loop and no GLib does),
 * --attach-gui-at opens a window
 * at that step, and --detach-on-x closes the window from the reserved-key
 * hook when x is pressed in it. --lend-on-press lends the terminal at the
 * step in which the component has had a pointer press, in place of a
 * counted step: the press is then held when the terminal goes, on a
 * machine of any speed.
 * Used by test_run.py and window.py. */
#include "nk.h"
#include "nk_run.h"
#include "nk_harness.h"

#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>

static struct {
    FILE *log;
    unsigned steps, ticks, publishes, limit, lend_at, attach_gui_at;
    const char *copy, *url, *lend;
    NkHarnessKind lend_from;
    bool lent, done, fixture, glib, own_loop, detach_on_x, lend_on_press, pressed;
    NtTree *tree;
    NtNodeId node;
    NtTimeUs first, last;       /* the run's clock at the first and the last step */
} probe;

static NtResult measure(const void *state, NtMeasureContext *context, NtConstraints constraints, NtCellSize *out)
{
    (void)state; (void)context;
    *out = (NtCellSize){constraints.columns.min, constraints.rows.min};
    return NT_RESULT_OK;
}

static NtResult layout(const void *state, NtLayoutContext *context, NtCellSize size)
{
    (void)state; (void)context; (void)size;
    return NT_RESULT_OK;
}

static NtResult update(void *state, NtUpdateInfo info, NtUpdateReply *reply)
{
    (void)state;
    ++probe.ticks;
    reply->invalidate = NT_INVALIDATE_PAINT;
    reply->next = (NtDeadline){true, info.now};
    return NT_RESULT_OK;
}

static void put(NtPaintContext *context, int x, int y, const char *glyph, uint8_t columns, NtRgba fg, NtRgba bg)
{
    (void)nt_paint_glyph(context, (NtCellPoint){x, y}, (NtByteView){glyph, strlen(glyph)}, columns, (NtCellStyle){fg, bg});
}

static void text(NtPaintContext *context, int x, int y, const char *line, NtRgba fg, NtRgba bg)
{
    for (size_t i = 0; line[i]; ++i) {
        const char glyph[2] = {line[i], 0};
        put(context, x + (int)i, y, glyph, 1, fg, bg);
    }
}

/* The still frame (rows 0..9 of the first 40 columns). */
static void fixture(NtPaintContext *context)
{
    const NtRgba white = {230, 232, 240, 255}, ink = {12, 14, 22, 255};
    text(context, 0, 0, "probe fixture", white, (NtRgba){30, 40, 90, 255});
    for (int i = 0; i < 16; ++i)   /* a 24-bit ramp, background only */
        put(context, i, 1, " ", 1, white, (NtRgba){(uint8_t)(i * 16 + 7), (uint8_t)(250 - i * 13), (uint8_t)(i * 37 % 256), 255});
    put(context, 0, 2, "\xe6\xbc\xa2", 2, white, (NtRgba){120, 20, 40, 255});        /* 漢, wide */
    put(context, 2, 2, "\xe5\xad\x97", 2, white, (NtRgba){20, 100, 40, 255});        /* 字, wide */
    put(context, 6, 2, "\xe7\x95\x8c", 2, (NtRgba){250, 200, 60, 255}, ink);        /* 界, wide */
    const NtRgba red = {220, 40, 30, 255}, blue = {30, 60, 200, 255};
    for (int i = 0; i < 4; ++i) put(context, i, 3, "\xe2\x96\x80", 1, red, blue);    /* ▀ upper half */
    for (int i = 4; i < 8; ++i) put(context, i, 3, "\xe2\x96\x84", 1, red, blue);    /* ▄ lower half */
    put(context, 8, 3, "\xe2\x96\x88", 1, red, blue);                                /* █ full */
    put(context, 9, 3, "\xe2\x96\x8c", 1, red, blue);                                /* ▌ left half */
    const NtRgba green = {80, 230, 120, 255};
    for (int i = 0; i < 4; ++i) put(context, i, 4, "\xe2\xa3\xbf", 1, green, ink);   /* ⣿ all eight dots */
    put(context, 5, 4, "\xe2\xa0\x81", 1, green, ink);                               /* ⠁ dot 1 */
    put(context, 7, 4, "\xe2\xa2\xb8", 1, green, ink);                               /* ⢸ right column */
    for (int i = 0; i < 8; ++i)   /* translucent: flattened over the matte */
        put(context, i, 5, " ", 1, white, (NtRgba){255, 255, 255, 96});
    text(context, 9, 5, "half", (NtRgba){255, 255, 255, 140}, (NtRgba){200, 60, 160, 128});
    put(context, 0, 6, "\xe2\x94\x8c", 1, white, ink);                               /* ┌ */
    put(context, 1, 6, "\xe2\x94\x80", 1, white, ink);                               /* ─ */
    put(context, 2, 6, "\xe2\x94\x90", 1, white, ink);                               /* ┐ */
    put(context, 3, 6, "\xe2\x95\x90", 1, white, ink);                               /* ═ */
    put(context, 4, 6, "\xe2\x95\xad", 1, white, ink);                               /* ╭ */
    text(context, 0, 8, "The quick brown fox jumps", white, ink);
}

static NtResult paint(const void *state, NtPaintContext *context, NtCellSize size)
{
    (void)state;
    if (probe.fixture) {
        if (size.columns >= 40 && size.rows >= 10) fixture(context);
        return NT_RESULT_OK;
    }
    char line[64];
    snprintf(line, sizeof line, "probe step %u", probe.steps);
    if (size.rows && size.columns > 20) text(context, 0, 0, line, (NtRgba){220, 220, 220, 255}, (NtRgba){0, 0, 0, 0});
    return NT_RESULT_OK;
}

static const char *kind_name(NkHarnessKind kind)
{
    return kind == NK_HARNESS_TUI ? "tui" : kind == NK_HARNESS_GUI ? "gui" : kind == NK_HARNESS_WEB ? "web" : "headless";
}

/* Every input the component receives, in one line each. */
static NtResult event(void *state, NtEventContext *context, const NtEvent *ev, NtEventReply *reply)
{
    (void)state; (void)context; (void)reply;
    switch (ev->kind) {
    case NT_EVENT_KEY:
        fprintf(probe.log, "event key=%u modifiers=%u\n", (unsigned)ev->data.key.key, (unsigned)ev->data.key.modifiers);
        break;
    case NT_EVENT_TEXT:
        fprintf(probe.log, "event text=%.*s\n", (int)ev->data.text.count, ev->data.text.data);
        break;
    case NT_EVENT_POINTER_DOWN: case NT_EVENT_POINTER_UP: case NT_EVENT_POINTER_MOVE:
        if (ev->kind == NT_EVENT_POINTER_DOWN) probe.pressed = true;
        fprintf(probe.log, "event pointer=%s id=%u x=%d y=%d button=%u pressed=%u\n",
                ev->kind == NT_EVENT_POINTER_DOWN ? "down" : ev->kind == NT_EVENT_POINTER_UP ? "up" : "move",
                (unsigned)ev->data.pointer.id, (int)ev->data.pointer.position.x, (int)ev->data.pointer.position.y,
                (unsigned)ev->data.pointer.button, (unsigned)ev->data.pointer.pressed);
        break;
    case NT_EVENT_WHEEL:
        fprintf(probe.log, "event wheel x=%d y=%d dx=%d dy=%d\n", (int)ev->data.wheel.position.x, (int)ev->data.wheel.position.y,
                (int)ev->data.wheel.dx, (int)ev->data.wheel.dy);
        break;
    case NT_EVENT_POINTER_CANCEL:
        fprintf(probe.log, "cancel pointer=%u\n", (unsigned)ev->data.pointer_cancel.id);
        break;
    default:
        break;
    }
    return NT_RESULT_OK;
}

static NtResult publish(void *user, NtFrame *frame, NtTimeUs now, NtMotionPolicy motion)
{
    (void)user; (void)frame; (void)now; (void)motion;
    ++probe.publishes;
    return NT_RESULT_OK;
}

static void lent(void *user, int status)
{
    (void)user;
    fprintf(probe.log, "lend-done step=%u exit=%d attached=%u\n", probe.steps,
            status >= 0 && WIFEXITED(status) ? WEXITSTATUS(status) : -1, nk_run_attached(nk_run_current()));
    probe.done = true;
}

static void frame(void *user, NtTimeUs now, NtCellSize size)
{
    (void)user;
    NkRun *run = nk_run_current();
    if (!probe.steps) probe.first = now;
    probe.last = now;
    ++probe.steps;
    /* Focus needs a placement: from the first published frame on. */
    if (!nt_tree_focus(probe.tree).tree) (void)nt_tree_set_focus(probe.tree, probe.node);
    if (probe.steps == 1) fprintf(probe.log, "size %ux%u\n", (unsigned)size.columns, (unsigned)size.rows);
    if (probe.steps == 5 && probe.copy)
        fprintf(probe.log, "copy=%d\n", (int)nk_run_copy(run, (NkOrigin){NK_HARNESS_TUI, 0}, (NtByteView){probe.copy, strlen(probe.copy)}));
    if (probe.steps == 6 && probe.url) {
        fprintf(probe.log, "url-tui=%d\n", (int)nk_run_open_url(run, (NkOrigin){NK_HARNESS_TUI, 0}, probe.url));
        fprintf(probe.log, "url-headless=%d\n", (int)nk_run_open_url(run, (NkOrigin){NK_HARNESS_HEADLESS, 0}, probe.url));
    }
    if ((probe.lend_on_press ? probe.pressed : probe.steps == probe.lend_at) && probe.lend && !probe.lent) {
        char *argv[] = {"/bin/sh", "-c", (char *)probe.lend, NULL};
        const NtResult status = nk_run_lend_terminal(run, (NkOrigin){probe.lend_from, 0}, argv, lent, NULL);
        fprintf(probe.log, "lend from=%s result=%d\n", kind_name(probe.lend_from), (int)status);
        probe.lent = true;
    }
    if (probe.attach_gui_at && probe.steps == probe.attach_gui_at)
        fprintf(probe.log, "attach-gui result=%d\n", (int)nk_run_attach(run, NK_HARNESS_GUI));
    if (probe.steps >= probe.limit && (!probe.lent || probe.done || !nk_run_lending(run))) nk_run_quit(run);
}

static NtResult after(void *user, NkOrigin from, const NtDispatchResult *dispatch)
{
    (void)user; (void)dispatch;
    fprintf(probe.log, "after from=%s\n", kind_name(from.kind));
    return NT_RESULT_OK;
}

static NtResult reserved(void *user, NkOrigin from, const NtEvent *key, NtByteView text)
{
    (void)user; (void)text;
    fprintf(probe.log, "key %u from=%s\n", (unsigned)key->data.key.key, kind_name(from.kind));
    if (key->data.key.key == 'q') nk_run_quit(nk_run_current());
    if (key->data.key.key == 'x' && from.kind == NK_HARNESS_GUI && probe.detach_on_x)
        fprintf(probe.log, "detach-gui result=%d\n", (int)nk_run_detach(nk_run_current(), NK_HARNESS_GUI));
    return NT_RESULT_OK;
}

static const NtDispatchPolicy *policy(void *user)
{
    (void)user;
    static const NtKeyChord keys[] = {{'q', 0}, {'x', 0}};
    static const NtDispatchPolicy reserve = {keys, 2, false};
    return &reserve;
}

static void attached(void *user, NkHarnessKind kind, bool on)
{
    (void)user;
    fprintf(probe.log, "%s %s step=%u\n", on ? "attach" : "detach", kind_name(kind), probe.steps);
}

/* The handler and the flags POSIX defines. glibc adds its own SA_RESTORER
 * bit to an action that has been saved and restored, which changes nothing. */
static bool same(const struct sigaction *a, const struct sigaction *b)
{
    const int flags = SA_NOCLDSTOP | SA_NOCLDWAIT | SA_NODEFER | SA_ONSTACK | SA_RESETHAND | SA_RESTART | SA_SIGINFO;
    return a->sa_handler == b->sa_handler && (a->sa_flags & flags) == (b->sa_flags & flags);
}

/* What an application that owns its loop, and has no GLib loop, does: step
 * the run, then wait on its descriptors until the next step is due. */
static int own_loop(const NkRunOptions *options, int *argc, char **argv)
{
    NkRun *run = NULL;
    const NtResult opened = nk_run_open(options, argc, argv, &run);
    if (opened != NT_RESULT_OK) return opened == NT_RESULT_INVALID_ARGUMENT ? 2 : 1;
    struct pollfd fds[16];
    const size_t capacity = sizeof fds / sizeof *fds;
    while (!nk_run_done(run)) {
        if (nk_run_step(run, nk_run_clock(run)) != NT_RESULT_OK) break;
        NtTimeUs due = 0;
        (void)nk_run_next_deadline(run, &due);
        const NtTimeUs after = nk_run_clock(run);
        if (due > after) {
            const size_t n = nk_run_poll_fds(run, fds, capacity);
            (void)poll(fds, (nfds_t)(n < capacity ? n : capacity), (int)((due - after) / 1000));
        }
    }
    const int status = nk_run_failed(run) ? 1 : 0;
    nk_run_close(run);
    return status;
}

int main(int argc, char **argv)
{
    const char *log = NULL, *final = NULL;
    probe.limit = 600;
    probe.lend_at = 10;
    probe.lend_from = NK_HARNESS_TUI;
    int kept = 1;
    for (int i = 1; i < argc; ++i) {
        const bool value = i + 1 < argc;
        if (!strcmp(argv[i], "--available")) {
            const uint32_t kinds = nk_run_available();
            printf("%s%s%s%s\n", kinds & NK_HARNESS_TUI ? "tui " : "", kinds & NK_HARNESS_GUI ? "gui " : "",
                   kinds & NK_HARNESS_WEB ? "web " : "", kinds & NK_HARNESS_HEADLESS ? "headless" : "");
            return 0;
        }
        if (!strcmp(argv[i], "--log") && value) log = argv[++i];
        else if (!strcmp(argv[i], "--final") && value) final = argv[++i];
        else if (!strcmp(argv[i], "--fixture")) probe.fixture = true;
        else if (!strcmp(argv[i], "--steps") && value) probe.limit = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--copy") && value) probe.copy = argv[++i];
        else if (!strcmp(argv[i], "--url") && value) probe.url = argv[++i];
        else if (!strcmp(argv[i], "--lend") && value) probe.lend = argv[++i];
        else if (!strcmp(argv[i], "--lend-at") && value) probe.lend_at = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--lend-on-press")) probe.lend_on_press = true;
        else if (!strcmp(argv[i], "--attach-gui-at") && value) probe.attach_gui_at = (unsigned)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--glib")) probe.glib = true;
        else if (!strcmp(argv[i], "--own-loop")) probe.own_loop = true;
        else if (!strcmp(argv[i], "--detach-on-x")) probe.detach_on_x = true;
        else if (!strcmp(argv[i], "--lend-from") && value) {
            const char *k = argv[++i];
            probe.lend_from = !strcmp(k, "gui") ? NK_HARNESS_GUI : !strcmp(k, "headless") ? NK_HARNESS_HEADLESS : NK_HARNESS_TUI;
        } else argv[kept++] = argv[i];
    }
    argc = kept;
    argv[argc] = NULL;
    probe.log = log ? fopen(log, "w") : stderr;
    if (!probe.log) return 3;
    setvbuf(probe.log, NULL, _IOLBF, 0);
    static const int watched[] = {SIGPIPE, SIGINT, SIGTERM, SIGHUP, SIGCHLD, SIGWINCH};
    struct sigaction before[6], after_run[6];
    for (int i = 0; i < 6; ++i) sigaction(watched[i], NULL, &before[i]);

    NtTree *tree = NULL;
    static const NtComponentOps ops = {.measure = measure, .layout = layout, .update = update, .paint = paint, .event = event};
    if (nt_tree_create(NULL, &tree) != NT_RESULT_OK ||
        nt_tree_mount(tree, (NtNodeId){0}, &ops, NULL, (NtMountOptions){.enabled = true, .focusable = true, .hit_testable = true}, &probe.node) != NT_RESULT_OK ||
        nt_tree_set_post_process(tree, publish, NULL) != NT_RESULT_OK)
        return 3;
    probe.tree = tree;
    const NkRunOptions options = {
        .name = "nk-probe", .tree = tree, .matte = {10, 12, 20, 255}, .size = {80, 24},
        .hooks = {.frame = frame, .reserved_key = reserved, .after_input = after, .policy = policy, .attached = attached},
    };
    int status;
#ifdef NK_HAVE_GTK
    if (probe.glib) {
        NkRun *run = NULL;
        const NtResult opened = nk_run_open(&options, &argc, argv, &run);
        if (opened != NT_RESULT_OK) status = opened == NT_RESULT_INVALID_ARGUMENT ? 2 : 1;
        else {
            status = nk_glib_loop(run);
            nk_run_close(run);
        }
    } else
#endif
    if (probe.own_loop) status = own_loop(&options, &argc, argv);
    else status = nk_run(&options, &argc, argv);
    for (int i = 0; i < 6; ++i) sigaction(watched[i], NULL, &after_run[i]);
    bool unchanged = true;
    for (int i = 0; i < 6; ++i)
        if (!same(&before[i], &after_run[i])) {
            unchanged = false;
            fprintf(probe.log, "signal %d changed: handler %p -> %p\n", watched[i], (void *)(uintptr_t)before[i].sa_handler,
                    (void *)(uintptr_t)after_run[i].sa_handler);
        }
    if (final && !nk_dump_frame(nt_tree_frame(tree), options.matte, final)) fprintf(probe.log, "final dump failed\n");
    fprintf(probe.log, "steps=%u ticks=%u publishes=%u status=%d signals=%s span_us=%lld\n", probe.steps, probe.ticks, probe.publishes,
            status, unchanged ? "unchanged" : "changed", (long long)(probe.last - probe.first));
    nt_tree_destroy(tree);
    if (log) fclose(probe.log);
    return status;
}
