/* One tree, shown in a terminal and in a GTK window at once.
 *
 *   gtk-mirror                the terminal, mirrored in a window
 *   gtk-mirror --window-only  a window only; no terminal needed
 *   gtk-mirror --scale S      the window's pixels per cell, as a multiple of 9x19
 *
 * Typing, clicks and the wheel in either reach the same tree; q quits.
 * Closing the window ends the program. */
#define _POSIX_C_SOURCE 200809L

#include <nocturne/gtk_host.h>
#include <nocturne/posix_host.h>
#include <nocturne/text.h>

#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

typedef struct Demo {
    char typed[48];
    size_t typed_count;
    NtCellPoint pointer;
    uint32_t pressed;
    int32_t scrolled;
    unsigned frame;
    bool quit;
} Demo;

static const NtCellStyle ink = {{220, 226, 240, 255}, {14, 16, 24, 255}};
static const NtCellStyle dim = {{120, 132, 160, 255}, {14, 16, 24, 255}};
static const NtCellStyle accent = {{120, 220, 170, 255}, {14, 16, 24, 255}};

static void text(NtPaintContext *paint, int32_t x, int32_t y, const char *utf8, NtCellStyle style, int32_t right)
{
    const NtByteView all = {utf8, strlen(utf8)};
    for (size_t at = 0; at < all.count && x < right;) {
        size_t next = at;
        uint32_t scalar;
        if (nt_utf8_decode(all, &next, &scalar) != NT_RESULT_OK) return;
        (void)nt_paint_glyph(paint, (NtCellPoint){x++, y}, (NtByteView){utf8 + at, next - at}, 1, style);
        at = next;
    }
}

static NtResult measure(const void *state, NtMeasureContext *context, NtConstraints limits, NtCellSize *out)
{
    (void)state; (void)context;
    *out = (NtCellSize){limits.columns.max, limits.rows.max};
    return NT_RESULT_OK;
}

static NtResult layout(const void *state, NtLayoutContext *context, NtCellSize size)
{
    (void)state; (void)context; (void)size;
    return NT_RESULT_OK;
}

static NtResult update(void *state, NtUpdateInfo info, NtUpdateReply *reply)
{
    Demo *demo = state;
    ++demo->frame;
    reply->invalidate = info.motion == NT_MOTION_FULL ? NT_INVALIDATE_PAINT : NT_INVALIDATE_NONE;
    reply->next = (NtDeadline){true, info.now + 50000};
    return NT_RESULT_OK;
}

static NtResult paint(const void *state, NtPaintContext *paint, NtCellSize size)
{
    const Demo *demo = state;
    const int32_t w = (int32_t)size.columns, h = (int32_t)size.rows;
    (void)nt_paint_fill(paint, (NtCellRect){{0, 0}, size}, ink.background);
    if (w < 24 || h < 12) {
        text(paint, 0, 0, "gtk-mirror: too small", ink, w);
        return NT_RESULT_OK;
    }
    /* A frame in box drawing, joined at the divider. */
    for (int32_t x = 1; x < w - 1; ++x) {
        text(paint, x, 0, "\xe2\x94\x80", dim, w);
        text(paint, x, 4, "\xe2\x94\x80", dim, w);
        text(paint, x, h - 1, "\xe2\x94\x80", dim, w);
    }
    for (int32_t y = 1; y < h - 1; ++y) {
        text(paint, 0, y, "\xe2\x94\x82", dim, w);
        text(paint, w - 1, y, "\xe2\x94\x82", dim, w);
    }
    text(paint, 0, 0, "\xe2\x94\x8c", dim, w);
    text(paint, w - 1, 0, "\xe2\x94\x90", dim, w);
    text(paint, 0, 4, "\xe2\x94\x9c", dim, w);
    text(paint, w - 1, 4, "\xe2\x94\xa4", dim, w);
    text(paint, 0, h - 1, "\xe2\x94\x94", dim, w);
    text(paint, w - 1, h - 1, "\xe2\x94\x98", dim, w);
    text(paint, 2, 0, " gtk-mirror ", accent, w - 1);

    char line[96];
    snprintf(line, sizeof line, "typed: %.*s_", (int)demo->typed_count, demo->typed);
    text(paint, 2, 1, line, ink, w - 1);
    snprintf(line, sizeof line, "pointer: %d,%d  buttons: %u  wheel: %d", demo->pointer.x, demo->pointer.y,
             demo->pressed, demo->scrolled);
    text(paint, 2, 2, line, ink, w - 1);
    text(paint, 2, 3, "q quits", dim, w - 1);

    /* A moving Braille wave: two dots per column, rising and falling. */
    static const char *const heights[] = {"\xe2\xa3\x80", "\xe2\xa3\xa4", "\xe2\xa3\xb6", "\xe2\xa3\xbf",
                                          "\xe2\xa0\xbf", "\xe2\xa0\x9b", "\xe2\xa0\x89", "\xe2\xa0\x80"};
    for (int32_t x = 2; x < w - 2; ++x) {
        const unsigned phase = (unsigned)(x + (int32_t)demo->frame) % 14u;
        text(paint, x, 6, heights[phase < 7 ? phase : 13 - phase], accent, w - 1);
    }
    /* Block elements as a ramp, then wide glyphs. */
    static const char *const blocks[] = {"\xe2\x96\x81", "\xe2\x96\x82", "\xe2\x96\x83", "\xe2\x96\x84",
                                         "\xe2\x96\x85", "\xe2\x96\x86", "\xe2\x96\x87", "\xe2\x96\x88"};
    for (int32_t x = 2; x < w - 2 && x < 34; ++x) text(paint, x, 8, blocks[(x - 2) / 4 % 8], ink, w - 1);
    static const char *const wide[] = {"\xe5\xa4\x9c", "\xe6\x83\xb3", "\xe6\x9b\xb2", "\xe3\x81\xae",
                                       "\xe7\xaa\x93", "\xf0\x9f\x8c\x99"};
    for (int32_t i = 0; i < 6 && 2 + i * 2 < w - 3; ++i)
        (void)nt_paint_glyph(paint, (NtCellPoint){2 + i * 2, 10}, (NtByteView){wide[i], strlen(wide[i])}, 2, ink);
    return NT_RESULT_OK;
}

static NtResult on_event(void *state, NtEventContext *context, const NtEvent *event, NtEventReply *reply)
{
    Demo *demo = state;
    (void)context;
    switch (event->kind) {
        case NT_EVENT_RESIZE: reply->focus = true; break;
        case NT_EVENT_KEY:
            if (event->data.key.key == 'q' && !event->data.key.modifiers) demo->quit = true;
            if (event->data.key.key == NT_KEY_BACKSPACE && demo->typed_count) {
                do --demo->typed_count;
                while (demo->typed_count && ((unsigned char)demo->typed[demo->typed_count] & 0xc0) == 0x80);
                reply->consume = true;
            }
            break;
        case NT_EVENT_TEXT:
            if (demo->typed_count + event->data.text.count < sizeof demo->typed) {
                memcpy(demo->typed + demo->typed_count, event->data.text.data, event->data.text.count);
                demo->typed_count += event->data.text.count;
            }
            break;
        case NT_EVENT_POINTER_DOWN: case NT_EVENT_POINTER_MOVE: case NT_EVENT_POINTER_UP:
            demo->pointer = event->data.pointer.position;
            demo->pressed = event->data.pointer.pressed;
            if (event->kind == NT_EVENT_POINTER_DOWN) reply->focus = true;
            break;
        case NT_EVENT_WHEEL: demo->scrolled += event->data.wheel.dy; break;
        default: break;
    }
    reply->invalidate = NT_INVALIDATE_PAINT;
    return NT_RESULT_OK;
}

static NtTimeUs monotonic(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (NtTimeUs)t.tv_sec * 1000000 + (NtTimeUs)t.tv_nsec / 1000;
}

int main(int argc, char **argv)
{
    bool window_only = false;
    double scale = 0;
    for (int i = 1; i < argc; ++i) {
        char *end = NULL;
        if (!strcmp(argv[i], "--window-only")) window_only = true;
        else if (!strcmp(argv[i], "--scale") && i + 1 < argc && (scale = strtod(argv[++i], &end), *end == 0) && scale > 0) continue;
        else {
            fprintf(stderr, "usage: gtk-mirror [--window-only] [--scale S]\n");
            return 2;
        }
    }

    static const NtComponentOps ops = {measure, layout, update, paint, on_event, NULL};
    Demo demo = {0};
    NtTree *tree = NULL;
    NtNodeId node;
    if (nt_tree_create(NULL, &tree) != NT_RESULT_OK ||
        nt_tree_mount(tree, (NtNodeId){0}, &ops, &demo, (NtMountOptions){true, true, true}, &node) != NT_RESULT_OK)
        return 1;

    /* The terminal host ticks and publishes; the window, in MIRROR, shows what it published and takes
     * its own input. With no terminal the window drives the tree itself. A mirrored terminal is
     * opened without focus reports, so switching to the window does not cancel its input. */
    NtPosixHost *terminal = NULL;
    if (!window_only) {
        NtPosixTerminalReport report;
        if (nt_posix_terminal_probe(STDIN_FILENO, STDOUT_FILENO, NULL, &report) != NT_RESULT_OK || !report.host_available) {
            fprintf(stderr, "gtk-mirror: needs a terminal (or --window-only)\n");
            nt_tree_destroy(tree);
            return 1;
        }
        const NtPosixHostOptions options = {
            .input_fd = STDIN_FILENO, .output_fd = STDOUT_FILENO, .capabilities = report.capabilities,
            .matte = ink.background, .motion = NT_MOTION_FULL, .output_timeout_ms = 250,
            .alternate_screen = true, .hide_cursor = true, .report_focus = false, .catch_signals = true,
        };
        if (nt_posix_host_open(tree, 0, NULL, &options, &terminal) != NT_RESULT_OK) {
            nt_tree_destroy(tree);
            return 1;
        }
    }
    NtGtkHost *window = NULL;
    const NtGtkHostOptions window_options = {
        .title = "gtk-mirror", .mode = window_only ? NT_GTK_HOST_DRIVE : NT_GTK_HOST_MIRROR, .close = NT_GTK_CLOSE_WINDOW,
        .scale = scale, .matte = ink.background, .motion = NT_MOTION_FULL,
    };
    const NtResult opened = nt_gtk_host_open(tree, 0, NULL, &window_options, &window);
    if (opened != NT_RESULT_OK) {
        if (terminal) nt_posix_host_destroy(terminal);
        fprintf(stderr, "gtk-mirror: cannot open a window (result %d); is there a display?\n", (int)opened);
        nt_tree_destroy(tree);
        return 1;
    }

    const NtTimeUs epoch = monotonic();
    int status = 0;
    while (!demo.quit) {
        const NtTimeUs now = monotonic() - epoch;
        if (terminal) {
            NtPosixStep step;
            if (nt_posix_host_step(terminal, now, NULL, &step) != NT_RESULT_OK) { status = 1; break; }
            if (step.signal_number) break;
        }
        NtGtkStep step;
        if (nt_gtk_host_step(window, now, NULL, &step) != NT_RESULT_OK) { status = 1; break; }
        if (step.closed) break;
        /* Wait for the terminal, the window system, or the next frame. */
        struct pollfd fds[32];
        nfds_t count = 0;
        if (terminal) fds[count++] = (struct pollfd){.fd = STDIN_FILENO, .events = POLLIN};
        NtGtkPollFd wanted[24];
        const size_t n = nt_gtk_host_poll_fds(window, wanted, 24);
        for (size_t i = 0; i < n && i < 24; ++i)
            fds[count++] = (struct pollfd){wanted[i].fd, (short)((wanted[i].want_read ? POLLIN : 0) |
                                                                 (wanted[i].want_write ? POLLOUT : 0)), 0};
        /* Sleep until something is due: the window's next frame or update, the terminal's escape timeout, or the
         * tree's next update. In a mirror the window host's deadline does not cover the tree (the terminal host
         * ticks it), so the tree's own next update is asked for here. With nothing due the loop waits on the
         * descriptors alone (a second at most, as a backstop), so an idle window costs nothing. */
        int wait_ms = 1000;
        NtTimeUs due;
        bool have = nt_gtk_host_deadline(window, now, &due);
        NtTimeUs terminal_due;
        if (terminal && nt_posix_host_input_deadline(terminal, &terminal_due) && (!have || terminal_due < due)) {
            due = terminal_due;
            have = true;
        }
        const NtDeadline update_due = nt_tree_next_update(tree);
        if (terminal && update_due.scheduled && (!have || update_due.at < due)) {
            due = update_due.at;
            have = true;
        }
        if (have) {
            const NtTimeUs wait_us = due > now ? due - now : 0;
            const NtTimeUs ms = (wait_us + 999) / 1000;
            wait_ms = ms < 1000 ? (int)ms : 1000;
        }
        (void)poll(fds, count, wait_ms);
    }
    nt_gtk_host_destroy(window);
    if (terminal) nt_posix_host_destroy(terminal);
    nt_tree_destroy(tree);
    return status;
}
