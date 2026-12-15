/* The run session (nk_run.h): the terminal harness, the web host, the
 * headless harness, and the step that drives them and a window.
 *
 * One step (nk_run_step):
 *   1. a child that borrowed the terminal is reaped, and the terminal taken back;
 *   2. the window delivers the input it queued since the last step;
 *   3. the published size is chosen: the terminal's when one is attached,
 *      else the window's, else the last one (the web host's with --web-only);
 *   4. the application's frame hook runs;
 *   5. exactly one driver ticks and publishes: the POSIX host when a
 *      terminal is attached (it also reads and dispatches the terminal's
 *      input and presents), otherwise the run itself when a window is
 *      attached or the terminal is lent, otherwise the web host (--web-only);
 *   6. the web host delivers the browsers' input and sends the frame;
 *   7. the window presents the published frame;
 *   8. deferred work: a terminal lent to a child, a clipboard write, a
 *      window the user closed. */
#include "nk.h"
#include "nk_pace.h"
#include "nk_harness.h"

#include <nocturne/abi.h>
#include <nocturne/posix_host.h>
#include <nocturne/text.h>
#ifdef NK_WEB_HOST
#include <nocturne/web_host.h>
enum { WEB_POLL_FDS = NT_WEB_HOST_MAX_POLL_FDS };
#else
enum { WEB_POLL_FDS = 0 };
#endif

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

enum { NK_FRAME_US = 16666, NK_IDLE_US = 250000, NK_COPY_MAX = 1u << 20 };

struct NkRun {
    NkRunOptions options;
    char name[128];
    bool quit, in_step, headless, reduced, glib, failed;
    uint32_t script_buttons;            /* the buttons a script holds down */
    bool windowed;                      /* a window was asked for: no focus reports from the terminal */
    bool reopen_tty;                    /* at the end of the step: reopen the terminal without focus reports */
    bool close_gui;                     /* at the end of the step: close the window (nk_run_detach in a step) */
    uint32_t cancels;                   /* times the tree cancelled every press (nk_run_cancels) */
    int signal;
    NtTimeUs epoch, now, last_step;
    NkPace pace;                        /* poll_loop's: when a picture is due */
    bool moved;                         /* the last step sent the terminal a picture */
    NtCellSize size;                    /* last published */
    NtColorMode color;
    bool color_forced;
    NkOrigin last;
    bool heard;                         /* the host being stepped had input: step_begin, step_end */
    NtResult why;                       /* what a failed step returned */
    /* terminal */
    NtPosixHost *tty;
    NtTerminalCapabilities terminal;
    NtRgba indexed[NT_XTERM256_COLORS];
    /* window */
    NkHarness *gui;
    bool frame_due, ticked;
    NtTimeUs last_tick;
    /* browsers */
    bool web_only;
#ifdef NK_WEB_HOST
    NtWebHost *web;
    NtTimeUs shown_at;                  /* when the last address was shown */
#endif
    /* headless */
    const char *script, *dump, *record;
    double fps, seconds;
    unsigned frame_index;
    /* deferred */
    char **lend_argv;
    pid_t child;
    void (*lend_done)(void *user, int status);
    void *lend_user;
    char *copy_text;
    size_t copy_length;
};

static NkRun *current;
/* What nk_app_reduced answers. An exhibit asks it on a thread of its own (apps/gallery/side.c), so it is not read from the
 * run, which that thread may outlive. */
static int reduced_now;
static bool quit_before_open;

static NtTimeUs monotonic(void)
{
    struct timespec time;
    clock_gettime(CLOCK_MONOTONIC, &time);
    return (NtTimeUs)time.tv_sec * 1000000 + (NtTimeUs)time.tv_nsec / 1000;
}

NkRun *nk_run_current(void) { return current; }
NtTimeUs nk_run_paced(const NkRun *run, NtTimeUs usual) { return run ? nk_pace_step(&run->pace, usual) : usual; }
void nk_run_quit(NkRun *run) { if (run) run->quit = true; else quit_before_open = true; }
bool nk_run_done(const NkRun *run) { return run->quit; }
int nk_run_signal(const NkRun *run) { return run->signal; }
bool nk_run_headless(const NkRun *run) { return run->headless; }
NtCellSize nk_run_size(const NkRun *run) { return run->size; }
bool nk_run_reduced(const NkRun *run) { return run->reduced; }
bool nk_run_reduced_now(void) { return __atomic_load_n(&reduced_now, __ATOMIC_RELAXED) != 0; }
static void share_reduced(bool reduced) { __atomic_store_n(&reduced_now, reduced, __ATOMIC_RELAXED); }
void nk_run_set_reduced(NkRun *run, bool reduced)
{
    run->reduced = reduced;
    if (run == current) share_reduced(reduced);
}
NtColorMode nk_run_color_mode(const NkRun *run) { return run->color; }
NkOrigin nk_run_last_origin(const NkRun *run) { return run->last; }
NtTimeUs nk_run_clock(const NkRun *run) { return monotonic() - run->epoch; }
bool nk_run_lending(const NkRun *run) { return run->child > 0 || run->lend_argv; }
void nk_run_set_glib(NkRun *run, bool driven) { run->glib = driven; }
bool nk_run_glib_driven(const NkRun *run) { return run->glib; }
bool nk_run_failed(const NkRun *run) { return run->failed; }
uint32_t nk_run_cancels(const NkRun *run) { return run->cancels; }
NtTree *nk_run_tree(const NkRun *run) { return run->options.tree; }

void nk_run_frame_tick(NkRun *run)
{
    run->last_tick = nk_run_clock(run);
    run->ticked = true;
    run->frame_due = true;
}

static bool web_attached(const NkRun *run)
{
#ifdef NK_WEB_HOST
    return run->web != NULL;
#else
    (void)run;
    return false;
#endif
}

uint32_t nk_run_available(void)
{
    uint32_t kinds = NK_HARNESS_TUI | NK_HARNESS_HEADLESS;
#ifdef NK_HAVE_GTK
    kinds |= NK_HARNESS_GUI;
#endif
#ifdef NK_WEB_HOST
    kinds |= NK_HARNESS_WEB;
#endif
    return kinds;
}

uint32_t nk_run_attached(const NkRun *run)
{
    return (run->tty ? NK_HARNESS_TUI : 0u) | (run->gui ? NK_HARNESS_GUI : 0u) | (web_attached(run) ? NK_HARNESS_WEB : 0u) |
           (run->headless ? NK_HARNESS_HEADLESS : 0u);
}

static void announce(NkRun *run, NkHarnessKind kind, bool attached)
{
    if (run->options.hooks.attached) run->options.hooks.attached(run->options.hooks.user, kind, attached);
}

/* ---- input ----------------------------------------------------------- */

static const NtDispatchPolicy *policy_for(NkRun *run)
{
    static const NtDispatchPolicy plain = {.traverse_focus = false};
    const NtDispatchPolicy *policy = run->options.hooks.policy ? run->options.hooks.policy(run->options.hooks.user) : NULL;
    return policy ? policy : &plain;
}

NtResult nk_run_deliver(NkRun *run, NkOrigin from, const NtEvent *event, NtByteView key_text)
{
    const NkAppHooks *hooks = &run->options.hooks;
    NtDispatchResult result = {0};
    run->last = from;
    NtResult status = nt_tree_dispatch(run->options.tree, event, key_text, policy_for(run), &result);
    if (status != NT_RESULT_OK) return status;
    if (result.reserved && hooks->reserved_key && (status = hooks->reserved_key(hooks->user, from, event, key_text)) != NT_RESULT_OK)
        return status;
    if (hooks->after_input) status = hooks->after_input(hooks->user, from, &result);
    return status;
}

/* A host dispatches from inside its step, and says so only when an event is done: while one is being handled, the origin
 * is the host whose step it is. A step with no input leaves the one before. */
static NkOrigin step_begin(NkRun *run, NkHarnessKind kind)
{
    const NkOrigin before = run->last;
    run->last = (NkOrigin){kind, 0};
    run->heard = false;
    return before;
}

static void step_end(NkRun *run, NkOrigin before) { if (!run->heard) run->last = before; }

/* The POSIX host and the web host call these from inside their steps. */
static NtResult reserved_from(NkRun *run, NkHarnessKind kind, const NtEvent *key, NtByteView key_text)
{
    run->last = (NkOrigin){kind, 0};
    return run->options.hooks.reserved_key ? run->options.hooks.reserved_key(run->options.hooks.user, run->last, key, key_text) : NT_RESULT_OK;
}

static NtResult after_from(NkRun *run, NkHarnessKind kind, const NtDispatchResult *dispatch)
{
    run->heard = true;
    run->last = (NkOrigin){kind, 0};
    return run->options.hooks.after_input ? run->options.hooks.after_input(run->options.hooks.user, run->last, dispatch) : NT_RESULT_OK;
}

static NtResult tui_reserved(void *context, const NtEvent *key, NtByteView key_text)
{
    return reserved_from(context, NK_HARNESS_TUI, key, key_text);
}

static NtResult tui_after(void *context, const NtDispatchResult *dispatch) { return after_from(context, NK_HARNESS_TUI, dispatch); }

/* ---- the terminal ---------------------------------------------------- */

static bool tui_probe(NkRun *run, bool quiet)
{
    NtPosixTerminalReport report;
    if (nt_posix_terminal_probe(STDIN_FILENO, STDOUT_FILENO, NULL, &report) != NT_RESULT_OK || !report.host_available) {
        if (!quiet)
            fprintf(stderr, "%s needs a terminal on stdin and stdout (or %s--dump PATH)\n", run->name,
                    nk_run_available() & NK_HARNESS_GUI ? "--gui, or --web-only, or " : "--web-only, or ");
        return false;
    }
    run->terminal = report.capabilities;
    if (run->color_forced) run->terminal.color = run->color;
    else run->color = report.capabilities.color;
    return true;
}

static NtResult tui_attach(NkRun *run, bool quiet)
{
    nt_xterm256_palette(run->indexed, NT_XTERM256_COLORS);
    const NkAppHooks *hooks = &run->options.hooks;
    const NtPosixHostOptions host_options = {
        .input_fd = STDIN_FILENO, .output_fd = STDOUT_FILENO, .capabilities = run->terminal,
        .matte = run->options.matte, .palette = {run->indexed, NT_XTERM256_COLORS},
        .motion = run->reduced ? NT_MOTION_REDUCED : NT_MOTION_FULL, .output_timeout_ms = 250,
        .alternate_screen = true, .hide_cursor = true, .catch_signals = true,
        /* A terminal's focus loss would cancel the browsers' presses and
         * clear the tree's focus under them: do not ask for focus reports
         * while a web host mirrors the terminal. Nor beside a window: the
         * terminal loses focus whenever the user clicks into the window. */
        .report_focus = !web_attached(run) && !run->windowed,
        .reserved_key = hooks->reserved_key ? tui_reserved : NULL, .reserved_context = run,
        .after_input = tui_after, .input_context = run,
    };
    if (nt_posix_host_open(run->options.tree, run->now, NULL, &host_options, &run->tty) != NT_RESULT_OK) {
        if (!quiet) fprintf(stderr, "%s could not open the terminal\n", run->name);
        run->tty = NULL;
        return NT_RESULT_TRANSPORT_FAILED;
    }
#ifdef NK_POSIX_TUNE
    /* A step of one level in 255 is not seen, and in a sky or a slow fade most steps are that: without them a picture is
     * a half to a third of the bytes. tmux throws away what it cannot pass on and then shows nothing for a tenth of a
     * second, so it is sent less still. */
    const NtPosixHostTuning tuning = {.hover = true, .color_tolerance = getenv("TMUX") ? 2 : 1};
    (void)nt_posix_host_tune(run->tty, &tuning);
#endif
    announce(run, NK_HARNESS_TUI, true);
    return NT_RESULT_OK;
}

static NtResult tui_open(NkRun *run, bool quiet)
{
    return tui_probe(run, quiet) ? tui_attach(run, quiet) : NT_RESULT_UNSUPPORTED_CAPABILITY;
}

static void tui_close(NkRun *run)
{
    if (!run->tty) return;
    (void)nt_posix_host_close(run->tty);   /* cancels every press */
    nt_posix_host_destroy(run->tty);
    run->tty = NULL;
    ++run->cancels;
    announce(run, NK_HARNESS_TUI, false);
}

/* Write all of bytes to a descriptor that may be non-blocking. */
static bool write_all(int fd, const char *bytes, size_t count)
{
    while (count) {
        const ssize_t wrote = write(fd, bytes, count);
        if (wrote > 0) { bytes += wrote; count -= (size_t)wrote; continue; }
        if (wrote < 0 && errno == EINTR) continue;
        if (wrote < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            struct pollfd out = {.fd = fd, .events = POLLOUT};
            if (poll(&out, 1, 250) <= 0) return false;
            continue;
        }
        return false;
    }
    return true;
}

/* OSC 52: the terminal puts base64 text on the system clipboard. */
static void tui_copy(NkRun *run)
{
    static const char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const unsigned char *in = (const unsigned char *)run->copy_text;
    const size_t n = run->copy_length, out_n = 4 * ((n + 2) / 3);
    char *out = malloc(out_n + 16);
    if (!out) return;
    size_t o = 0;
    memcpy(out, "\033]52;c;", 7);
    o = 7;
    for (size_t i = 0; i < n; i += 3) {
        const uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < n ? (uint32_t)in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
        out[o++] = table[v >> 18 & 63];
        out[o++] = table[v >> 12 & 63];
        out[o++] = i + 1 < n ? table[v >> 6 & 63] : '=';
        out[o++] = i + 2 < n ? table[v & 63] : '=';
    }
    out[o++] = '\a';
    (void)write_all(STDOUT_FILENO, out, o);
    free(out);
}

/* ---- browsers -------------------------------------------------------- */

#ifdef NK_WEB_HOST
static NtResult web_reserved(void *context, const NtEvent *key, NtByteView key_text)
{
    return reserved_from(context, NK_HARNESS_WEB, key, key_text);
}

static NtResult web_after(void *context, const NtDispatchResult *dispatch) { return after_from(context, NK_HARNESS_WEB, dispatch); }

/* --serve and --web-only take an optional port: a decimal 1..65535. */
static bool parse_port(const char *text, uint16_t *out)
{
    if (!text) { *out = 0; return true; }
    char *end = NULL;
    errno = 0;
    const unsigned long value = strtoul(text, &end, 10);
    if (errno || end == text || *end || text[0] == '-' || text[0] == '+' || value < 1 || value > 65535) return false;
    *out = (uint16_t)value;
    return true;
}

/* The address goes only to a terminal: stdout when it is one, else the
 * controlling terminal. Never stderr or a redirected stdout, which are
 * often kept in a log, where the address would stay usable. */
static int address_fd = -1;

static bool open_address_output(void)
{
    if (isatty(STDOUT_FILENO)) address_fd = STDOUT_FILENO;
    else address_fd = open("/dev/tty", O_WRONLY | O_CLOEXEC);
    return address_fd >= 0;
}

/* An address works once, within 10 minutes of being made. Without a
 * terminal host, a fresh one is shown after an admission, and after 9
 * minutes with no browser connected, so there is always a way in. */
typedef enum AddressReason { ADDRESS_FIRST, ADDRESS_USED, ADDRESS_RENEWED } AddressReason;

static NtTimeUs renew_interval(void)
{
#ifdef NK_TEST_SEAMS
    /* Test builds only (nocturne_kit_test): a shorter interval for kit_serve. */
    const char *milliseconds = getenv("NK_TEST_RENEW_MS");
    if (milliseconds && atol(milliseconds) > 0) return (NtTimeUs)atol(milliseconds) * 1000;
#endif
    return (NtTimeUs)9 * 60 * 1000000;
}

static void show_address(const char *name, const char *url, AddressReason reason)
{
    char line[512];
    const int n = snprintf(line, sizeof line, "%s: %s %s %s\n", name,
                           reason == ADDRESS_RENEWED ? "no browser came; the earlier address expires unused. Open" : "open", url,
                           reason == ADDRESS_FIRST ? "in a browser (it works once, within 10 minutes; that tab can reload)"
                           : reason == ADDRESS_USED ? "in the next browser (the previous address has been used; this one works once, within 10 minutes)"
                           : "instead (it works once, within 10 minutes)");
    if (n <= 0 || (size_t)n >= sizeof line) return;
    fflush(stdout);
    for (size_t at = 0; at < (size_t)n;) {
        const ssize_t written = write(address_fd, line + at, (size_t)n - at);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) return;
        at += (size_t)written;
    }
}

/* The web host opens before the terminal, so its address can be shown
 * before the terminal switches to the alternate screen. */
static NtResult web_open(NkRun *run, const char *serve, bool sized)
{
    uint16_t port = 0;
    if (!parse_port(serve, &port)) {
        fprintf(stderr, "%s: the port must be a number from 1 to 65535\n", run->name);
        return NT_RESULT_INVALID_ARGUMENT;
    }
    if (!open_address_output()) {
        fprintf(stderr, "%s: --web-only needs a terminal to show its address\n", run->name);
        return NT_RESULT_INVALID_ARGUMENT;
    }
    const NkAppHooks *hooks = &run->options.hooks;
    const NtWebHostOptions web_options = {
        .port = port, .title = run->name,
        .mode = run->web_only ? NT_WEB_HOST_DRIVE : NT_WEB_HOST_MIRROR, .matte = run->options.matte,
        .size = run->web_only && sized ? run->size : (NtCellSize){0, 0},
        .motion = run->reduced ? NT_MOTION_REDUCED : NT_MOTION_FULL,
        .reserved_key = hooks->reserved_key ? web_reserved : NULL, .reserved_context = run,
        .after_input = web_after, .input_context = run,
    };
    const NtResult opened = nt_web_host_open(run->options.tree, 0, NULL, &web_options, &run->web);
    if (opened != NT_RESULT_OK) {
        run->web = NULL;
        fprintf(stderr, "%s could not open the web host: %s\n", run->name,
                opened == NT_RESULT_INVALID_ARGUMENT ? "that port cannot be used (80 is refused)"
                : opened == NT_RESULT_TRANSPORT_FAILED ? "the port is busy or cannot be bound"
                : "out of memory");
        return NT_RESULT_TRANSPORT_FAILED;
    }
    show_address(run->name, nt_web_host_url(run->web), ADDRESS_FIRST);
    announce(run, NK_HARNESS_WEB, true);
    if (!run->web_only && isatty(STDIN_FILENO)) {
        printf("Press Enter to start.\n");
        fflush(stdout);
        char line[64];
        if (!fgets(line, sizeof line, stdin)) return NT_RESULT_TRANSPORT_FAILED;
    }
    return NT_RESULT_OK;
}

static void web_close(NkRun *run)
{
    if (!run->web) return;
    nt_web_host_destroy(run->web);
    run->web = NULL;
    announce(run, NK_HARNESS_WEB, false);
}

static NtResult web_step(NkRun *run, NtTimeUs now)
{
    NtWebStep step;
    const NkOrigin before = step_begin(run, NK_HARNESS_WEB);
    const NtResult stepped = nt_web_host_step(run->web, now, policy_for(run), &step);
    step_end(run, before);
    /* Beside another driver, only that driver's failures end the application. */
    if (stepped != NT_RESULT_OK && run->web_only) return stepped;
    if (stepped != NT_RESULT_OK) {
        web_close(run);
        return NT_RESULT_OK;
    }
    if (!run->web_only) return NT_RESULT_OK;
    if (step.size.columns) run->size = step.size;
    /* A fresh address for the next browser, to the same terminal: after
     * one is used, and before an unused one expires. */
    if (step.admissions) {
        show_address(run->name, nt_web_host_url(run->web), ADDRESS_USED);
        run->shown_at = now;
    } else if (!step.clients && now - run->shown_at >= renew_interval()) {
        show_address(run->name, nt_web_host_url(run->web), ADDRESS_RENEWED);
        run->shown_at = now;
    }
    return NT_RESULT_OK;
}
#endif

/* ---- services -------------------------------------------------------- */

NtResult nk_run_copy(NkRun *run, NkOrigin to, NtByteView text)
{
    if (text.count > NK_COPY_MAX || (text.count && !text.data)) return NT_RESULT_INVALID_ARGUMENT;
    if (to.kind == NK_HARNESS_GUI && run->gui) return run->gui->ops->copy(run->gui, text);
    if (to.kind != NK_HARNESS_TUI || !run->tty) return NT_RESULT_UNSUPPORTED_CAPABILITY;
    char *copy = malloc(text.count + 1);
    if (!copy) return NT_RESULT_ALLOCATION_FAILED;
    if (text.count) memcpy(copy, text.data, text.count);
    free(run->copy_text);
    run->copy_text = copy;
    run->copy_length = text.count;
    return NT_RESULT_OK;
}

static bool web_scheme(const char *url)
{
    return url && (!strncmp(url, "http://", 7) || !strncmp(url, "https://", 8)) && !strpbrk(url, " \t\r\n\"<>\\");
}

NtResult nk_run_open_url(NkRun *run, NkOrigin to, const char *url)
{
    if (!web_scheme(url)) return NT_RESULT_INVALID_ARGUMENT;
    if (to.kind == NK_HARNESS_GUI && run->gui) return run->gui->ops->open_url(run->gui, url);
    return NT_RESULT_UNSUPPORTED_CAPABILITY;
}

NtResult nk_run_attach(NkRun *run, NkHarnessKind kind)
{
    if (kind == NK_HARNESS_TUI) {
        if (run->tty) return NT_RESULT_OK;
        if (nk_run_lending(run) || run->headless || run->web_only) return NT_RESULT_WRONG_PHASE;
        return tui_open(run, true);
    }
    if (kind != NK_HARNESS_GUI) return NT_RESULT_UNSUPPORTED_CAPABILITY;
#ifdef NK_HAVE_GTK
    if (run->gui) {
        run->close_gui = false;
        return NT_RESULT_OK;
    }
    /* Without a GLib loop nothing would deliver the window's events. */
    if (run->headless || !run->glib || web_attached(run)) return NT_RESULT_WRONG_PHASE;
    const NtCellSize size = run->size.columns ? run->size : run->options.size;
    const NtResult status = nk_gtk_open(run, run->name, size, &run->gui);
    if (status != NT_RESULT_OK) return status;
    announce(run, NK_HARNESS_GUI, true);
    /* A terminal opened before there was a window reports focus, and its
     * focus loss would cancel the window's press: reopen it without, at the
     * end of the step (not inside the terminal's own step). */
    if (!run->windowed && run->tty) run->reopen_tty = true;
    run->windowed = true;
    return NT_RESULT_OK;
#else
    return NT_RESULT_UNSUPPORTED_CAPABILITY;
#endif
}

static void gui_close(NkRun *run)
{
    if (!run->gui) return;
    run->gui->ops->close(run->gui);
    run->gui = NULL;
    run->ticked = run->frame_due = false;
    announce(run, NK_HARNESS_GUI, false);
}

NtResult nk_run_detach(NkRun *run, NkHarnessKind kind)
{
    /* Inside a step the window may be delivering its own input: it closes
     * at the end of the step. */
    if (kind == NK_HARNESS_GUI) {
        if (run->in_step) run->close_gui = run->gui != NULL;
        else gui_close(run);
    } else if (kind == NK_HARNESS_TUI) {
        if (run->in_step) return NT_RESULT_WRONG_PHASE;
        tui_close(run);
    } else return NT_RESULT_UNSUPPORTED_CAPABILITY;
    return NT_RESULT_OK;
}

static void free_argv(char **argv)
{
    if (!argv) return;
    for (char **p = argv; *p; ++p) free(*p);
    free(argv);
}

NtResult nk_run_lend_terminal(NkRun *run, NkOrigin from, char *const argv[], void (*done)(void *user, int status), void *user)
{
    if (from.kind != NK_HARNESS_TUI && from.kind != NK_HARNESS_GUI) return NT_RESULT_UNSUPPORTED_CAPABILITY;
    if (!argv || !argv[0]) return NT_RESULT_INVALID_ARGUMENT;
    if (!run->tty || nk_run_lending(run)) return NT_RESULT_WRONG_PHASE;
    size_t n = 0;
    while (argv[n]) ++n;
    char **copy = calloc(n + 1, sizeof *copy);
    if (!copy) return NT_RESULT_ALLOCATION_FAILED;
    for (size_t i = 0; i < n; ++i)
        if (!(copy[i] = strdup(argv[i]))) { free_argv(copy); return NT_RESULT_ALLOCATION_FAILED; }
    run->lend_argv = copy;
    run->lend_done = done;
    run->lend_user = user;
    return NT_RESULT_OK;
}

/* At the end of a step: the terminal goes to the child. */
static void lend_now(NkRun *run)
{
    char **argv = run->lend_argv;
    run->lend_argv = NULL;
    tui_close(run);
    pid_t pid = 0;
    if (posix_spawnp(&pid, argv[0], NULL, NULL, argv, environ) != 0) {
        free_argv(argv);
        (void)tui_open(run, true);
        if (run->lend_done) run->lend_done(run->lend_user, -1);
        return;
    }
    free_argv(argv);
    run->child = pid;
}

/* At the start of a step: take the terminal back once the child is gone. */
static void reap(NkRun *run)
{
    if (run->child <= 0) return;
    int status = 0;
    const pid_t got = waitpid(run->child, &status, WNOHANG);
    if (got == 0 || (got < 0 && errno == EINTR)) return;
    run->child = 0;
    (void)tui_open(run, true);
    if (run->lend_done) run->lend_done(run->lend_user, got < 0 ? -1 : status);
}

/* ---- one step -------------------------------------------------------- */

NtResult nk_run_step(NkRun *run, NtTimeUs now)
{
    if (run->in_step) return NT_RESULT_WRONG_PHASE;
    if (run->quit) return NT_RESULT_OK;
    run->in_step = true;
    run->frame_due = false;
    if (now < run->now) now = run->now;
    run->now = now;
    NtResult status = NT_RESULT_OK;
    const NkAppHooks *hooks = &run->options.hooks;
    reap(run);

    if (run->gui && (status = run->gui->ops->input(run->gui, run, now)) != NT_RESULT_OK) goto failed;

    NtCellSize size = run->size;
    NtCellSize viewport;
    if (!run->tty && run->gui && run->gui->ops->viewport(run->gui, &viewport)) size = viewport;

    if (hooks->frame) hooks->frame(hooks->user, now, size);

    if (run->tty) {
        NtPosixStep step;
        const NkOrigin before = step_begin(run, NK_HARNESS_TUI);
        status = nt_posix_host_step(run->tty, now, policy_for(run), &step);
        step_end(run, before);
        if (status != NT_RESULT_OK) {
            /* A failed step has closed the host. */
            nt_posix_host_destroy(run->tty);
            run->tty = NULL;
            ++run->cancels;
            goto failed;
        }
        if (step.signal_number) {
            run->signal = step.signal_number;
            run->quit = true;
        }
        if (step.size.columns) run->size = step.size;
        run->moved = step.presented;
    } else if (run->gui || nk_run_lending(run)) {
        const NtMotionPolicy motion = run->reduced ? NT_MOTION_REDUCED : NT_MOTION_FULL;
        if ((status = nt_tree_tick(run->options.tree, now, motion)) != NT_RESULT_OK) goto failed;
        if ((status = nt_tree_publish(run->options.tree, size)) != NT_RESULT_OK) goto failed;
        run->size = size;
    }
#ifdef NK_WEB_HOST
    if (run->web && (status = web_step(run, now)) != NT_RESULT_OK) goto failed;
#endif

    if (run->gui && (status = run->gui->ops->present(run->gui, nt_tree_frame(run->options.tree), run->options.matte, now)) != NT_RESULT_OK)
        goto failed;

    if (run->copy_text) {
        if (run->tty) tui_copy(run);
        free(run->copy_text);
        run->copy_text = NULL;
    }
    if (run->lend_argv) lend_now(run);
    if (run->gui && (run->close_gui || run->gui->ops->closing(run->gui))) gui_close(run);
    run->close_gui = false;
    if (run->reopen_tty) {
        run->reopen_tty = false;
        if (run->tty && !nk_run_lending(run)) {
            tui_close(run);
            (void)tui_open(run, true);
        }
    }
    if (!run->tty && !run->gui && !nk_run_lending(run) && !(run->web_only && web_attached(run))) run->quit = true;
    run->last_step = now;
    run->in_step = false;
    return NT_RESULT_OK;
failed:
    run->failed = true;
    run->why = status;
    run->quit = true;
    run->in_step = false;
    return status;
}

size_t nk_run_poll_fds(const NkRun *run, struct pollfd *fds, size_t capacity)
{
    size_t n = 0;
    if (run->tty) {
        if (n < capacity) fds[n] = (struct pollfd){.fd = STDIN_FILENO, .events = POLLIN};
        ++n;
    }
#ifdef NK_WEB_HOST
    if (run->web) {
        NtWebPollFd wanted[WEB_POLL_FDS];
        const size_t count = nt_web_host_poll_fds(run->web, wanted, WEB_POLL_FDS);
        for (size_t i = 0; i < count && i < WEB_POLL_FDS; ++i, ++n)
            if (n < capacity)
                fds[n] = (struct pollfd){.fd = wanted[i].fd,
                                         .events = (short)((wanted[i].want_read ? POLLIN : 0) | (wanted[i].want_write ? POLLOUT : 0))};
    }
#endif
    return n;
}

bool nk_run_next_deadline(const NkRun *run, NtTimeUs *out)
{
    if (run->quit || run->frame_due) { *out = run->now; return true; }
    /* While the window's frame clock ticks, it paces the steps; two missed
     * frames and the run steps on its own again. */
    if (run->gui && run->ticked && nk_run_clock(run) < run->last_tick + 2 * NK_FRAME_US) {
        *out = run->last_tick + 2 * NK_FRAME_US;
        return true;
    }
    const bool presenting = run->tty || run->gui || web_attached(run);
    *out = run->last_step + (presenting ? NK_FRAME_US : NK_IDLE_US);
    return true;
}

/* ---- headless -------------------------------------------------------- */

static double profile[3];
static unsigned profile_frames;

static bool headless_frame(NkRun *run)
{
    const NtTimeUs t0 = monotonic();
    const NkAppHooks *hooks = &run->options.hooks;
    if (hooks->frame) hooks->frame(hooks->user, run->now, run->size);
    const NtTimeUs t1 = monotonic();
    const NtResult ticked = nt_tree_tick(run->options.tree, run->now, run->reduced ? NT_MOTION_REDUCED : NT_MOTION_FULL);
    if (ticked != NT_RESULT_OK) { fprintf(stderr, "tick failed: %d\n", (int)ticked); return false; }
    const NtTimeUs t2 = monotonic();
    const NtResult result = nt_tree_publish(run->options.tree, run->size);
    if (result != NT_RESULT_OK) { fprintf(stderr, "publish failed: %d\n", (int)result); return false; }
    const NtTimeUs t3 = monotonic();
    profile[0] += (double)(t1 - t0); profile[1] += (double)(t2 - t1); profile[2] += (double)(t3 - t2);
    ++profile_frames;
    if (run->record) {
        char path[1024];
        snprintf(path, sizeof path, "%s/frame-%04u.cells", run->record, run->frame_index);
        nk_dump_frame(nt_tree_frame(run->options.tree), run->options.matte, path);
    }
    ++run->frame_index;
    return true;
}

/* Frame k is at k * 1000000 / fps exactly, whatever was run before it. */
static bool headless_run(NkRun *run, double seconds)
{
    const NtTimeUs end = run->now + (NtTimeUs)(seconds * 1e6 + 0.5);
    while (!run->quit) {
        const NtTimeUs next = (NtTimeUs)((double)(run->frame_index) * 1e6 / run->fps + 0.5);
        if (next > end) break;
        run->now = next;
        if (!headless_frame(run)) return false;
    }
    return true;
}

static void send(NkRun *run, const NtEvent *event, const char *text)
{
    const NtByteView view = {text, text ? strlen(text) : 0};
    const NtResult status = nk_run_deliver(run, (NkOrigin){NK_HARNESS_HEADLESS, 0}, event, view);
    if (status != NT_RESULT_OK) {
        /* In a terminal the same error ends the program. */
        fprintf(stderr, "%s: input failed: %s\n", run->name, nt_result_name(status));
        run->failed = true;
        run->quit = true;
    }
}

/* A script's pointer is held to what a terminal's and a window's are: a press of a button that is down already and a release of
 * one that is not go no further, and the buttons reported down are the ones that are. */
static void pointer_with(NkRun *run, NtEventKind kind, int x, int y, uint32_t button, uint32_t modifiers)
{
    if (kind == NT_EVENT_POINTER_DOWN) {
        if (run->script_buttons & button) return;
        run->script_buttons |= button;
    } else if (kind == NT_EVENT_POINTER_UP) {
        if (!(run->script_buttons & button)) return;
        run->script_buttons &= ~button;
    }
    NtEvent event = {.kind = kind, .at = run->now};
    event.data.pointer = (NtPointerInput){.id = NK_POINTER_HEADLESS, .position = {x, y}, .button = button, .pressed = run->script_buttons,
                                          .has_position = true, .modifiers = modifiers};
    send(run, &event, NULL);
}

static void pointer(NkRun *run, NtEventKind kind, int x, int y, uint32_t button)
{
    pointer_with(run, kind, x, y, button, 0);
}

/* Modifier words after a step's numbers: ctrl, shift, alt; "right" uses the secondary button. */
static uint32_t modifier_words(const char *rest, uint32_t *button)
{
    uint32_t modifiers = 0;
    if (strstr(rest, "ctrl")) modifiers |= NT_MOD_CONTROL;
    if (strstr(rest, "shift")) modifiers |= NT_MOD_SHIFT;
    if (strstr(rest, "alt")) modifiers |= NT_MOD_ALT;
    if (button) *button = strstr(rest, "right") ? NT_BUTTON_SECONDARY : NT_BUTTON_PRIMARY;
    return modifiers;
}

static uint32_t named_key(const char *name)
{
    static const struct { const char *name; uint32_t key; } keys[] = {
        {"escape", NT_KEY_ESCAPE}, {"enter", NT_KEY_ENTER}, {"tab", NT_KEY_TAB}, {"backspace", NT_KEY_BACKSPACE},
        {"delete", NT_KEY_DELETE}, {"home", NT_KEY_HOME}, {"end", NT_KEY_END}, {"pageup", NT_KEY_PAGE_UP},
        {"pagedown", NT_KEY_PAGE_DOWN}, {"up", NT_KEY_UP}, {"down", NT_KEY_DOWN}, {"left", NT_KEY_LEFT},
        {"right", NT_KEY_RIGHT}, {"space", ' '}, {"f1", NT_KEY_F1}, {"f2", NT_KEY_F2}, {"f3", NT_KEY_F3},
        {"f4", NT_KEY_F4}, {"f5", NT_KEY_F5}, {"f6", NT_KEY_F6},
    };
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; ++i)
        if (!strcmp(name, keys[i].name)) return keys[i].key;
    size_t offset = 0;
    uint32_t scalar = 0;
    (void)nt_utf8_decode((NtByteView){name, strlen(name)}, &offset, &scalar);
    return scalar;
}

/* Where text is drawn in the frame: the n-th match (1-based) within
 * columns [from, to), as the cell its first character is in. A cell's
 * glyph is read as its bytes, an empty cell as a space. */
static bool find_text(const NtFrame *frame, NtCellSize size, const char *text, int n, int from, int to, int top, int *x, int *y)
{
    static char row[16384];
    static int column[16384];
    for (int r = top; r < (int)size.rows; ++r) {
        size_t used = 0;
        for (int c = 0; c < (int)size.columns && used + 8 < sizeof row; ++c) {
            NtCellView cell;
            const bool drawn = nt_frame_cell(frame, (NtCellPoint){c, r}, &cell) == NT_RESULT_OK && cell.glyph.count;
            const size_t k = drawn ? cell.glyph.count : 1;
            if (k > 7) continue;
            memcpy(row + used, drawn ? (const char *)cell.glyph.data : " ", k);
            for (size_t i = 0; i < k; ++i) column[used + i] = c;
            used += k;
        }
        row[used] = 0;
        for (const char *p = row; (p = strstr(p, text)) != NULL; ++p) {
            const int c = column[p - row];
            if (c < from || c >= to) continue;
            if (--n == 0) { *x = c; *y = r; return true; }
        }
    }
    return false;
}

/* One step per line:
 *   wait MS: that much of the program's time, which passes as fast as it draws
 *   sleep MS: that much of real time, for what reads the machine's own clock; the program's stands still
 *   key NAME [ctrl] [shift] [alt] [held] | text WORDS... | paste TEXT | move X Y | up X Y
 *   down X Y [ctrl] [shift] [alt] [right]: the button stays down, and the moves drag, until up; held: the key repeats
 *   click X Y [ctrl] [shift] [alt] [right] | drag X0 Y0 X1 Y1 [MS] [ctrl] [shift] [alt] [right]
 *   wheel X Y DY [ctrl] [shift] [alt] | size C R | dump PATH | # comment
 *   click-on [@dx=N] [@dy=N] [@n=N] [@from=X] [@to=X] [@top=Y] [@right] TEXT
 *       click where TEXT is drawn (its first cell, moved by dx and dy): the
 *       n-th match between columns from and to, from row top; fails when it is not drawn
 *   drag-on @by=DX,DY [@ms=N] [@dx=N] [@dy=N] [@n=N] [@from=X] [@to=X] [@right] TEXT
 *       drag from where TEXT is drawn by DX, DY cells */
static bool run_script(NkRun *run, const char *path)
{
    FILE *file = fopen(path, "r");
    if (!file) { fprintf(stderr, "cannot read script %s\n", path); return false; }
    char line[2048];
    bool ok = true;
    uint32_t held = 0;
    while (ok && !run->quit && fgets(line, sizeof line, file)) {
        line[strcspn(line, "\r\n")] = 0;
        char *word = line + strspn(line, " \t");
        if (!*word || *word == '#') continue;
        char *rest = word + strcspn(word, " \t");
        if (*rest) { *rest++ = 0; rest += strspn(rest, " \t"); }
        int a = 0, b = 0, c = 0, d = 0, ms = 0;
        if (!strcmp(word, "wait")) ok = headless_run(run, atof(rest) / 1000.0);
        else if (!strcmp(word, "sleep")) {
            const long real = (long)nk_clamp(atof(rest), 0, 60000);
            struct timespec left = {real / 1000, real % 1000 * 1000000};
            while (nanosleep(&left, &left) && errno == EINTR) { }
        }
        else if (!strcmp(word, "key")) {
            char name[64] = "";
            uint32_t modifiers = 0;
            sscanf(rest, "%63s", name);
            if (strstr(rest, " ctrl")) modifiers |= NT_MOD_CONTROL;
            if (strstr(rest, " shift")) modifiers |= NT_MOD_SHIFT;
            if (strstr(rest, " alt")) modifiers |= NT_MOD_ALT;
            NtEvent event = {.kind = NT_EVENT_KEY, .at = run->now};
            event.data.key = (NtKeyInput){named_key(name), modifiers, strstr(rest, " held") ? NT_KEY_REPEAT : NT_KEY_PRESS};
            const bool printable = event.data.key.key < 0x110000 && event.data.key.key >= 0x20 && !(modifiers & ~(uint32_t)NT_MOD_SHIFT);
            send(run, &event, printable ? name[1] || !strcmp(name, "space") ? (!strcmp(name, "space") ? " " : name) : name : NULL);
            ok = headless_run(run, 0.05);
        } else if (!strcmp(word, "text")) {
            for (const char *p = rest; *p && ok;) {
                size_t offset = 0;
                uint32_t scalar = 0;
                const NtByteView remaining = {p, strlen(p)};
                if (nt_utf8_decode(remaining, &offset, &scalar) != NT_RESULT_OK || !offset) break;
                char cluster[8] = {0};
                memcpy(cluster, p, offset < 7 ? offset : 7);
                NtEvent event = {.kind = NT_EVENT_KEY, .at = run->now};
                event.data.key = (NtKeyInput){scalar, 0, NT_KEY_PRESS};
                send(run, &event, cluster);
                p += offset;
                ok = headless_run(run, 0.06);
            }
        } else if (!strcmp(word, "paste")) {
            /* What a terminal sends when text is pasted or a file is dragged onto it. */
            NtEvent event = {.kind = NT_EVENT_PASTE, .at = run->now};
            event.data.text = (NtByteView){rest, strlen(rest)};
            send(run, &event, NULL);
            ok = headless_run(run, 0.05);
        } else if (!strcmp(word, "move") && sscanf(rest, "%d %d", &a, &b) == 2) {
            pointer(run, NT_EVENT_POINTER_MOVE, a, b, 0);
            ok = headless_run(run, 0.03);
        } else if (!strcmp(word, "down") && sscanf(rest, "%d %d", &a, &b) == 2) {
            uint32_t button;
            const uint32_t modifiers = modifier_words(rest, &button);
            pointer_with(run, NT_EVENT_POINTER_DOWN, a, b, button, modifiers);
            held = button;                      /* the moves until "up" drag */
        } else if (!strcmp(word, "up") && sscanf(rest, "%d %d", &a, &b) == 2) {
            pointer(run, NT_EVENT_POINTER_UP, a, b, held ? held : NT_BUTTON_PRIMARY);
            held = 0;
        } else if (!strcmp(word, "click") && sscanf(rest, "%d %d", &a, &b) == 2) {
            uint32_t button;
            const uint32_t modifiers = modifier_words(rest, &button);
            pointer_with(run, NT_EVENT_POINTER_MOVE, a, b, 0, modifiers);
            pointer_with(run, NT_EVENT_POINTER_DOWN, a, b, button, modifiers);
            ok = headless_run(run, 0.05);
            pointer_with(run, NT_EVENT_POINTER_UP, a, b, button, modifiers);
            ok = ok && headless_run(run, 0.05);
        } else if (!strcmp(word, "drag") && sscanf(rest, "%d %d %d %d %d", &a, &b, &c, &d, &ms) >= 4) {
            uint32_t button;
            const uint32_t modifiers = modifier_words(rest, &button);
            if (ms <= 0) ms = 400;
            pointer_with(run, NT_EVENT_POINTER_MOVE, a, b, 0, modifiers);
            pointer_with(run, NT_EVENT_POINTER_DOWN, a, b, button, modifiers);
            const int steps = ms / 33 > 1 ? ms / 33 : 2;
            for (int i = 1; i <= steps && ok; ++i) {
                const double t = nk_smooth((double)i / (double)steps);
                pointer_with(run, NT_EVENT_POINTER_MOVE, a + (int)((c - a) * t + 0.5), b + (int)((d - b) * t + 0.5), 0, modifiers);
                ok = headless_run(run, 0.033);
            }
            pointer_with(run, NT_EVENT_POINTER_UP, c, d, button, modifiers);
            ok = ok && headless_run(run, 0.05);
        } else if (!strcmp(word, "wheel") && sscanf(rest, "%d %d %d", &a, &b, &c) == 3) {
            NtEvent event = {.kind = NT_EVENT_WHEEL, .at = run->now};
            event.data.wheel = (NtWheelInput){{a, b}, 0, c, modifier_words(rest, NULL)};
            send(run, &event, NULL);
            ok = headless_run(run, 0.03);
        } else if (!strcmp(word, "size") && sscanf(rest, "%d %d", &a, &b) == 2) {
            run->size = (NtCellSize){(uint32_t)a, (uint32_t)b};
            ok = headless_frame(run);
        } else if (!strcmp(word, "click-on") || !strcmp(word, "drag-on")) {
            const bool drag = word[0] == 'd';
            int dx = 0, dy = 0, nth = 1, from = 0, to = 1 << 30, top = 0, by_x = 0, by_y = 0, duration = 400;
            uint32_t button = NT_BUTTON_PRIMARY;
            while (*rest == '@') {
                if (sscanf(rest, "@by=%d,%d", &a, &b) == 2) { by_x = a; by_y = b; }
                else if (sscanf(rest, "@ms=%d", &a) == 1) duration = a;
                else if (sscanf(rest, "@dx=%d", &a) == 1) dx = a;
                else if (sscanf(rest, "@dy=%d", &a) == 1) dy = a;
                else if (sscanf(rest, "@n=%d", &a) == 1) nth = a;
                else if (sscanf(rest, "@from=%d", &a) == 1) from = a;
                else if (sscanf(rest, "@to=%d", &a) == 1) to = a;
                else if (sscanf(rest, "@top=%d", &a) == 1) top = a;
                else if (!strncmp(rest, "@right", 6)) button = NT_BUTTON_SECONDARY;
                rest += strcspn(rest, " \t");
                rest += strspn(rest, " \t");
            }
            int x = 0, y = 0;
            ok = headless_frame(run);
            if (ok && !find_text(nt_tree_frame(run->options.tree), run->size, rest, nth, from, to, top, &x, &y)) {
                fprintf(stderr, "script: %s: \"%s\" is not drawn\n", word, rest);
                ok = false;
            }
            /* NK_SCRIPT_TRACE: where each step landed, for demos written in fixed cells. */
            if (ok && getenv("NK_SCRIPT_TRACE")) fprintf(stderr, "%s %s -> %d %d\n", word, rest, x + dx, y + dy);
            if (ok && drag) {
                a = x + dx; b = y + dy; c = a + by_x; d = b + by_y;
                pointer_with(run, NT_EVENT_POINTER_MOVE, a, b, 0, 0);
                pointer_with(run, NT_EVENT_POINTER_DOWN, a, b, button, 0);
                const int steps = duration / 33 > 1 ? duration / 33 : 2;
                for (int i = 1; i <= steps && ok; ++i) {
                    const double t = nk_smooth((double)i / (double)steps);
                    pointer_with(run, NT_EVENT_POINTER_MOVE, a + (int)((c - a) * t + 0.5), b + (int)((d - b) * t + 0.5), 0, 0);
                    ok = headless_run(run, 0.033);
                }
                pointer_with(run, NT_EVENT_POINTER_UP, c, d, button, 0);
                ok = ok && headless_run(run, 0.05);
            } else if (ok) {
                pointer_with(run, NT_EVENT_POINTER_MOVE, x + dx, y + dy, 0, 0);
                pointer_with(run, NT_EVENT_POINTER_DOWN, x + dx, y + dy, button, 0);
                ok = headless_run(run, 0.05);
                pointer_with(run, NT_EVENT_POINTER_UP, x + dx, y + dy, button, 0);
                ok = ok && headless_run(run, 0.05);
            }
        } else if (!strcmp(word, "dump")) {
            ok = headless_frame(run) && nk_dump_frame(nt_tree_frame(run->options.tree), run->options.matte, rest);
        } else if (!strcmp(word, "dump-whole")) {
            /* The moment of the dump before it, with every node painted again: no frame is run, and a publish with
             * nothing invalidated paints the tree. A cell that differs belongs to a node that changed and was not
             * named in an invalidation. */
            ok = nt_tree_publish(run->options.tree, run->size) == NT_RESULT_OK &&
                 nk_dump_frame(nt_tree_frame(run->options.tree), run->options.matte, rest);
        } else {
            fprintf(stderr, "script: unknown step '%s'\n", word);
            ok = false;
        }
        ok = ok && !run->failed;
    }
    fclose(file);
    return ok;
}

int nk_run_script(NkRun *run)
{
    if (!run->headless) return 2;
    run->in_step = false;
    bool ok = headless_frame(run);
    if (ok && run->script) ok = run_script(run, run->script);
    else if (ok) ok = headless_run(run, run->seconds);
    if (ok && run->dump) ok = nk_dump_frame(nt_tree_frame(run->options.tree), run->options.matte, run->dump);
    if (getenv("NK_PROFILE") && profile_frames)
        fprintf(stderr, "%u frames: update %.2f ms, tick %.2f ms, publish %.2f ms per frame\n", profile_frames,
                profile[0] / profile_frames / 1000.0, profile[1] / profile_frames / 1000.0, profile[2] / profile_frames / 1000.0);
    return ok && !run->failed ? 0 : 1;
}

/* ---- flags ----------------------------------------------------------- */

static int take_flag(int *argc, char **argv, const char *name, const char **value, bool optional_value)
{
    for (int i = 1; i < *argc; ++i) {
        if (strcmp(argv[i], name)) continue;
        int used = 1;
        if (value) {
            *value = NULL;
            if (i + 1 < *argc && argv[i + 1][0] != '-') { *value = argv[i + 1]; used = 2; }
            else if (!optional_value) { fprintf(stderr, "%s needs a value\n", name); return -1; }
        }
        for (int j = i; j + used <= *argc; ++j) argv[j] = argv[j + used];
        *argc -= used;
        return 1;
    }
    return 0;
}

/* Undo a half-opened run. */
static NtResult open_failed(NkRun *run, NtResult status)
{
    if (run->gui) run->gui->ops->close(run->gui);
    tui_close(run);
#ifdef NK_WEB_HOST
    if (run->web) nt_web_host_destroy(run->web);
    if (address_fd > STDERR_FILENO) close(address_fd);
    address_fd = -1;
#endif
    if (current == run) { current = NULL; share_reduced(false); }
    free(run);
    return status;
}

NtResult nk_run_open(const NkRunOptions *options, int *argc, char **argv, NkRun **out)
{
    if (!out) return NT_RESULT_INVALID_ARGUMENT;
    *out = NULL;
    if (!options || !options->tree || !argc || !argv) return NT_RESULT_INVALID_ARGUMENT;
    if (current) return NT_RESULT_WRONG_PHASE;
    NkRun *run = calloc(1, sizeof *run);
    if (!run) return NT_RESULT_ALLOCATION_FAILED;
    run->options = *options;
    snprintf(run->name, sizeof run->name, "%s", options->name ? options->name : "nocturne");
    run->options.name = run->name;
    run->options.size = options->size.columns && options->size.rows ? options->size : (NtCellSize){132, 40};
    run->size = run->options.size;
    run->fps = 30.0;
    run->seconds = 4.0;
    run->color = NT_COLOR_TRUECOLOR;
    run->quit = quit_before_open;
    quit_before_open = false;

    const char *value = NULL, *serve = NULL;
    bool sized = false, want_serve = false, want_tui = false, want_gui = false;
    int took = 0;
#define FLAG(name, valuep, optional) \
    if ((took = take_flag(argc, argv, name, valuep, optional)) < 0) return open_failed(run, NT_RESULT_INVALID_ARGUMENT)
    FLAG("--reduced", NULL, false);
    run->reduced = took;
    FLAG("--size", &value, false);
    if (took) {
        unsigned c = 0, r = 0;
        if (sscanf(value, "%ux%u", &c, &r) != 2 || !c || !r) { fprintf(stderr, "--size CxR\n"); return open_failed(run, NT_RESULT_INVALID_ARGUMENT); }
        run->size = run->options.size = (NtCellSize){c, r};
        sized = true;
    }
    FLAG("--script", &run->script, false);
    FLAG("--dump", &run->dump, false);
    FLAG("--record", &run->record, false);
    FLAG("--fps", &value, false);
    if (took) run->fps = atof(value);
    if (run->fps <= 0) run->fps = 30.0;
    FLAG("--seconds", &value, false);
    if (took) run->seconds = atof(value);
    FLAG("--serve", &serve, true);
    want_serve = took;
    {
        const char *only = NULL;
        FLAG("--web-only", &only, true);
        if (took) { want_serve = run->web_only = true; serve = only; }
    }
    FLAG("--color", &value, false);
    if (took) {
        if (!strcmp(value, "mono")) run->color = NT_COLOR_MONO;
        else if (!strcmp(value, "indexed")) run->color = NT_COLOR_INDEXED;
        else if (!strcmp(value, "truecolor")) run->color = NT_COLOR_TRUECOLOR;
        else { fprintf(stderr, "--color mono, indexed or truecolor\n"); return open_failed(run, NT_RESULT_INVALID_ARGUMENT); }
        run->color_forced = true;
    }
    FLAG("--tui", NULL, false);
    want_tui = took;
    FLAG("--gui", NULL, false);
    want_gui = took;
#undef FLAG
    want_tui = want_tui || (options->harnesses & NK_HARNESS_TUI);
    want_gui = want_gui || (options->harnesses & NK_HARNESS_GUI);

    run->epoch = monotonic();
    current = run;
    share_reduced(run->reduced);
    if (run->script || run->dump || run->record) {
        run->headless = true;
        *out = run;
        return NT_RESULT_OK;
    }
    if (want_gui && !(nk_run_available() & NK_HARNESS_GUI)) {
        fprintf(stderr, "%s: --gui is not available: this build has no window harness (GTK 4 was not found)\n", run->name);
        return open_failed(run, NT_RESULT_UNSUPPORTED_CAPABILITY);
    }
    if (want_gui && want_serve) {
        fprintf(stderr, "%s: --gui cannot be combined with --serve or --web-only\n", run->name);
        return open_failed(run, NT_RESULT_INVALID_ARGUMENT);
    }
    if (want_tui && run->web_only) {
        fprintf(stderr, "%s: --web-only runs without the terminal; --serve shows both\n", run->name);
        return open_failed(run, NT_RESULT_INVALID_ARGUMENT);
    }
    if (!want_gui && !run->web_only) want_tui = true;
#ifndef NK_WEB_HOST
    (void)serve; (void)sized;
    if (run->web_only) { fprintf(stderr, "this build has no web host\n"); return open_failed(run, NT_RESULT_UNSUPPORTED_CAPABILITY); }
#endif
    if (want_tui && !tui_probe(run, false)) return open_failed(run, NT_RESULT_UNSUPPORTED_CAPABILITY);
    NtResult status = NT_RESULT_OK;
#ifdef NK_WEB_HOST
    if (want_serve && (status = web_open(run, serve, sized)) != NT_RESULT_OK) return open_failed(run, status);
#endif
#ifdef NK_HAVE_GTK
    run->windowed = want_gui;
#endif
    if (want_tui && (status = tui_attach(run, false)) != NT_RESULT_OK) return open_failed(run, status);
#ifdef NK_HAVE_GTK
    if (want_gui) {
        if ((status = nk_gtk_open(run, run->name, run->size, &run->gui)) != NT_RESULT_OK) {
            run->gui = NULL;
            fprintf(stderr, "%s: the window could not open (no display?)\n", run->name);
            return open_failed(run, status);
        }
        announce(run, NK_HARNESS_GUI, true);
    }
#endif
    *out = run;
    return NT_RESULT_OK;
}

void nk_run_close(NkRun *run)
{
    if (!run) return;
    if (run->child > 0) {
        /* The child has the terminal; leave it running and stop waiting. */
        run->child = 0;
    }
    gui_close(run);
    tui_close(run);
#ifdef NK_WEB_HOST
    /* After the terminal, as the web host's MIRROR contract asks. */
    web_close(run);
    if (address_fd > STDERR_FILENO) close(address_fd);
    address_fd = -1;
#endif
    free_argv(run->lend_argv);
    free(run->copy_text);
    if (current == run) { current = NULL; share_reduced(false); }
    free(run);
}

/* ---- the loop -------------------------------------------------------- */

/* Wait for `due`, or until there is input. While the picture in the terminal moves, a key waits for the next one, which is
 * never long: drawn at once, each movement of the mouse would put a picture between two others. poll counts in whole
 * milliseconds, and what is left of the last one is slept. */
static void wait_until(NkRun *run, NtTimeUs due)
{
    struct pollfd fds[1 + WEB_POLL_FDS];
    const size_t capacity = sizeof fds / sizeof *fds, wanted = nk_run_poll_fds(run, fds, capacity);
    const bool beat_only = run->tty && run->moved && !web_attached(run);
    const nfds_t n = beat_only ? 0 : (nfds_t)(wanted < capacity ? wanted : capacity);
    for (NtTimeUs now; (now = nk_run_clock(run)) < due;) {
        const NtTimeUs left = due - now;
        if (left >= 1000) {
            if (poll(fds, n, (int)(left / 1000))) return;       /* input, or a signal */
        } else {
            if (n && poll(fds, n, 0)) return;
            const struct timespec rest = {.tv_nsec = (long)left * 1000};
            if (nanosleep(&rest, NULL)) return;
        }
    }
}

static int poll_loop(NkRun *run)
{
    while (!nk_run_done(run)) {
        const NtTimeUs began = nk_run_clock(run);
        if (nk_run_step(run, nk_pace_at(&run->pace, began)) != NT_RESULT_OK) break;
        nk_pace_done(&run->pace, began, nk_run_clock(run));
        NtTimeUs due = 0;
        (void)nk_run_next_deadline(run, &due);
        /* A step that is wanted at once, and the slow ones of a run that shows nobody anything, are not on the beat. */
        if (due > run->now && due < run->last_step + NK_IDLE_US) due = nk_pace_due(&run->pace);
        wait_until(run, due);
    }
    return run->failed ? 1 : 0;
}

int nk_run(const NkRunOptions *options, int *argc, char **argv)
{
    NkRun *run = NULL;
    const NtResult opened = nk_run_open(options, argc, argv, &run);
    if (opened != NT_RESULT_OK) return opened == NT_RESULT_INVALID_ARGUMENT ? 2 : 1;
    int status;
    if (run->headless) status = nk_run_script(run);
#ifdef NK_HAVE_GTK
    else if (run->gui) status = nk_glib_loop(run);
#endif
    else status = poll_loop(run);
    const NtResult why = run->why;
    char name[sizeof run->name];
    memcpy(name, run->name, sizeof name);
    nk_run_close(run);
    /* Once the terminal is itself again. */
    if (why != NT_RESULT_OK) fprintf(stderr, "%s stopped on an error: %s\n", name, nt_result_name(why));
    return status;
}
