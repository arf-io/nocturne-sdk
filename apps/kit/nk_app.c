#include "nk.h"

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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static struct {
    bool quit, reduced, headless;
} state;

void nk_app_quit(void) { state.quit = true; }
bool nk_app_reduced(void) { return state.reduced; }
bool nk_app_headless(void) { return state.headless; }
void nk_app_open(const char *url) { (void)url; }

/* ---- frame dumps ----------------------------------------------------- */

static uint32_t flat(NtRgba below, NtRgba above)
{
    const NtRgba c = nk_over(below, above);
    return (uint32_t)c.red << 16 | (uint32_t)c.green << 8 | c.blue;
}

bool nk_dump_frame(const NtFrame *frame, NtRgba matte, const char *path)
{
    if (!frame) return false;
    FILE *file = fopen(path, "w");
    if (!file) return false;
    const NtCellSize size = nt_frame_size(frame);
    matte.alpha = 255;
    for (uint32_t y = 0; y < size.rows; ++y)
        for (uint32_t x = 0; x < size.columns; ++x) {
            NtCellView cell;
            if (nt_frame_cell(frame, (NtCellPoint){(int32_t)x, (int32_t)y}, &cell) != NT_RESULT_OK) continue;
            NtCellBackground background = {0};
            (void)nt_frame_background(frame, (NtCellPoint){(int32_t)x, (int32_t)y}, &background);
            const NtRgba bg = nk_over(matte, background.color);
            uint32_t scalar = 0x20;
            const bool lead = cell.lead.x == (int32_t)x && cell.lead.y == (int32_t)y;
            if (cell.glyph.count && cell.style.foreground.alpha && lead) {
                size_t offset = 0;
                (void)nt_utf8_decode(cell.glyph, &offset, &scalar);
            }
            fprintf(file, "%u %u %u %u %u %d\n", x, y, scalar, flat(bg, cell.style.foreground),
                    (unsigned)(bg.red << 16 | bg.green << 8 | bg.blue), lead ? 1 : 0);
        }
    return fclose(file) == 0;
}

/* ---- headless -------------------------------------------------------- */

typedef struct Headless {
    const NkAppOptions *options;
    NtCellSize size;
    NtTimeUs now, step;
    double fps;
    const char *record;
    unsigned frame_index;
} Headless;

static NtTimeUs monotonic(void);
static double profile[3];
static unsigned profile_frames;

static bool headless_frame(Headless *h)
{
    const NtTimeUs t0 = monotonic();
    if (h->options->frame) h->options->frame(h->options->user, h->now, h->size);
    const NtTimeUs t1 = monotonic();
    const NtResult ticked = nt_tree_tick(h->options->tree, h->now, state.reduced ? NT_MOTION_REDUCED : NT_MOTION_FULL);
    if (ticked != NT_RESULT_OK) { fprintf(stderr, "tick failed: %d\n", (int)ticked); return false; }
    const NtTimeUs t2 = monotonic();
    const NtResult result = nt_tree_publish(h->options->tree, h->size);
    if (result != NT_RESULT_OK) { fprintf(stderr, "publish failed: %d\n", (int)result); return false; }
    const NtTimeUs t3 = monotonic();
    profile[0] += (double)(t1 - t0); profile[1] += (double)(t2 - t1); profile[2] += (double)(t3 - t2);
    ++profile_frames;
    if (h->record) {
        char path[1024];
        snprintf(path, sizeof path, "%s/frame-%04u.cells", h->record, h->frame_index);
        nk_dump_frame(nt_tree_frame(h->options->tree), h->options->matte, path);
    }
    ++h->frame_index;
    return true;
}

/* Frame k is at k * 1000000 / fps exactly, whatever was run before it. */
static bool headless_run(Headless *h, double seconds)
{
    const NtTimeUs end = h->now + (NtTimeUs)(seconds * 1e6 + 0.5);
    while (!state.quit) {
        const NtTimeUs next = (NtTimeUs)((double)(h->frame_index) * 1e6 / h->fps + 0.5);
        if (next > end) break;
        h->now = next;
        if (!headless_frame(h)) return false;
    }
    return true;
}

static void send(Headless *h, const NtEvent *event, const char *text)
{
    NtDispatchResult result;
    const NtDispatchPolicy policy = {.traverse_focus = false};
    const NtByteView view = {text, text ? strlen(text) : 0};
    (void)nt_tree_dispatch(h->options->tree, event, view, &policy, &result);
}

static void pointer_with(Headless *h, NtEventKind kind, int x, int y, uint32_t button, uint32_t pressed, uint32_t modifiers)
{
    NtEvent event = {.kind = kind, .at = h->now};
    event.data.pointer = (NtPointerInput){.id = 1, .position = {x, y}, .button = button, .pressed = pressed, .has_position = true,
                                          .modifiers = modifiers};
    send(h, &event, NULL);
}

static void pointer(Headless *h, NtEventKind kind, int x, int y, uint32_t button, uint32_t pressed)
{
    pointer_with(h, kind, x, y, button, pressed, 0);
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
 *   wait MS | key NAME [ctrl] [shift] [alt] | text WORDS... | paste TEXT | move X Y | down X Y | up X Y
 *   click X Y [ctrl] [shift] [alt] [right] | drag X0 Y0 X1 Y1 [MS] [ctrl] [shift] [alt] [right]
 *   wheel X Y DY [ctrl] [shift] [alt] | size C R | dump PATH | # comment
 *   click-on [@dx=N] [@dy=N] [@n=N] [@from=X] [@to=X] [@top=Y] [@right] TEXT
 *       click where TEXT is drawn (its first cell, moved by dx and dy): the
 *       n-th match between columns from and to, from row top; fails when it is not drawn
 *   drag-on @by=DX,DY [@ms=N] [@dx=N] [@dy=N] [@n=N] [@from=X] [@to=X] [@right] TEXT
 *       drag from where TEXT is drawn by DX, DY cells */
static bool run_script(Headless *h, const char *path)
{
    FILE *file = fopen(path, "r");
    if (!file) { fprintf(stderr, "cannot read script %s\n", path); return false; }
    char line[2048];
    bool ok = true;
    while (ok && !state.quit && fgets(line, sizeof line, file)) {
        line[strcspn(line, "\r\n")] = 0;
        char *word = line + strspn(line, " \t");
        if (!*word || *word == '#') continue;
        char *rest = word + strcspn(word, " \t");
        if (*rest) { *rest++ = 0; rest += strspn(rest, " \t"); }
        int a = 0, b = 0, c = 0, d = 0, ms = 0;
        if (!strcmp(word, "wait")) ok = headless_run(h, atof(rest) / 1000.0);
        else if (!strcmp(word, "key")) {
            char name[64] = "";
            uint32_t modifiers = 0;
            sscanf(rest, "%63s", name);
            if (strstr(rest, " ctrl")) modifiers |= NT_MOD_CONTROL;
            if (strstr(rest, " shift")) modifiers |= NT_MOD_SHIFT;
            if (strstr(rest, " alt")) modifiers |= NT_MOD_ALT;
            NtEvent event = {.kind = NT_EVENT_KEY, .at = h->now};
            event.data.key = (NtKeyInput){named_key(name), modifiers, NT_KEY_PRESS};
            const bool printable = event.data.key.key < 0x110000 && event.data.key.key >= 0x20 && !(modifiers & ~(uint32_t)NT_MOD_SHIFT);
            send(h, &event, printable ? name[1] || !strcmp(name, "space") ? (!strcmp(name, "space") ? " " : name) : name : NULL);
            ok = headless_run(h, 0.05);
        } else if (!strcmp(word, "text")) {
            for (const char *p = rest; *p && ok;) {
                size_t offset = 0;
                uint32_t scalar = 0;
                const NtByteView remaining = {p, strlen(p)};
                if (nt_utf8_decode(remaining, &offset, &scalar) != NT_RESULT_OK || !offset) break;
                char cluster[8] = {0};
                memcpy(cluster, p, offset < 7 ? offset : 7);
                NtEvent event = {.kind = NT_EVENT_KEY, .at = h->now};
                event.data.key = (NtKeyInput){scalar, 0, NT_KEY_PRESS};
                send(h, &event, cluster);
                p += offset;
                ok = headless_run(h, 0.06);
            }
        } else if (!strcmp(word, "paste")) {
            /* What a terminal sends when text is pasted or a file is dragged onto it. */
            NtEvent event = {.kind = NT_EVENT_PASTE, .at = h->now};
            event.data.text = (NtByteView){rest, strlen(rest)};
            send(h, &event, NULL);
            ok = headless_run(h, 0.05);
        } else if (!strcmp(word, "move") && sscanf(rest, "%d %d", &a, &b) == 2) {
            pointer(h, NT_EVENT_POINTER_MOVE, a, b, 0, 0);
            ok = headless_run(h, 0.03);
        } else if (!strcmp(word, "down") && sscanf(rest, "%d %d", &a, &b) == 2)
            pointer(h, NT_EVENT_POINTER_DOWN, a, b, NT_BUTTON_PRIMARY, NT_BUTTON_PRIMARY);
        else if (!strcmp(word, "up") && sscanf(rest, "%d %d", &a, &b) == 2)
            pointer(h, NT_EVENT_POINTER_UP, a, b, NT_BUTTON_PRIMARY, 0);
        else if (!strcmp(word, "click") && sscanf(rest, "%d %d", &a, &b) == 2) {
            uint32_t button;
            const uint32_t modifiers = modifier_words(rest, &button);
            pointer_with(h, NT_EVENT_POINTER_MOVE, a, b, 0, 0, modifiers);
            pointer_with(h, NT_EVENT_POINTER_DOWN, a, b, button, button, modifiers);
            ok = headless_run(h, 0.05);
            pointer_with(h, NT_EVENT_POINTER_UP, a, b, button, 0, modifiers);
            ok = ok && headless_run(h, 0.05);
        } else if (!strcmp(word, "drag") && sscanf(rest, "%d %d %d %d %d", &a, &b, &c, &d, &ms) >= 4) {
            uint32_t button;
            const uint32_t modifiers = modifier_words(rest, &button);
            if (ms <= 0) ms = 400;
            pointer_with(h, NT_EVENT_POINTER_MOVE, a, b, 0, 0, modifiers);
            pointer_with(h, NT_EVENT_POINTER_DOWN, a, b, button, button, modifiers);
            const int steps = ms / 33 > 1 ? ms / 33 : 2;
            for (int i = 1; i <= steps && ok; ++i) {
                const double t = nk_smooth((double)i / (double)steps);
                pointer_with(h, NT_EVENT_POINTER_MOVE, a + (int)((c - a) * t + 0.5), b + (int)((d - b) * t + 0.5), 0, button, modifiers);
                ok = headless_run(h, 0.033);
            }
            pointer_with(h, NT_EVENT_POINTER_UP, c, d, button, 0, modifiers);
            ok = ok && headless_run(h, 0.05);
        } else if (!strcmp(word, "wheel") && sscanf(rest, "%d %d %d", &a, &b, &c) == 3) {
            NtEvent event = {.kind = NT_EVENT_WHEEL, .at = h->now};
            event.data.wheel = (NtWheelInput){{a, b}, 0, c, modifier_words(rest, NULL)};
            send(h, &event, NULL);
            ok = headless_run(h, 0.03);
        } else if (!strcmp(word, "size") && sscanf(rest, "%d %d", &a, &b) == 2) {
            h->size = (NtCellSize){(uint32_t)a, (uint32_t)b};
            ok = headless_frame(h);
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
            ok = headless_frame(h);
            if (ok && !find_text(nt_tree_frame(h->options->tree), h->size, rest, nth, from, to, top, &x, &y)) {
                fprintf(stderr, "script: %s: \"%s\" is not drawn\n", word, rest);
                ok = false;
            }
            /* NK_SCRIPT_TRACE: where each step landed, for demos written in fixed cells. */
            if (ok && getenv("NK_SCRIPT_TRACE")) fprintf(stderr, "%s %s -> %d %d\n", word, rest, x + dx, y + dy);
            if (ok && drag) {
                a = x + dx; b = y + dy; c = a + by_x; d = b + by_y;
                pointer_with(h, NT_EVENT_POINTER_MOVE, a, b, 0, 0, 0);
                pointer_with(h, NT_EVENT_POINTER_DOWN, a, b, button, button, 0);
                const int steps = duration / 33 > 1 ? duration / 33 : 2;
                for (int i = 1; i <= steps && ok; ++i) {
                    const double t = nk_smooth((double)i / (double)steps);
                    pointer_with(h, NT_EVENT_POINTER_MOVE, a + (int)((c - a) * t + 0.5), b + (int)((d - b) * t + 0.5), 0, button, 0);
                    ok = headless_run(h, 0.033);
                }
                pointer_with(h, NT_EVENT_POINTER_UP, c, d, button, 0, 0);
                ok = ok && headless_run(h, 0.05);
            } else if (ok) {
                pointer_with(h, NT_EVENT_POINTER_MOVE, x + dx, y + dy, 0, 0, 0);
                pointer_with(h, NT_EVENT_POINTER_DOWN, x + dx, y + dy, button, button, 0);
                ok = headless_run(h, 0.05);
                pointer_with(h, NT_EVENT_POINTER_UP, x + dx, y + dy, button, 0, 0);
                ok = ok && headless_run(h, 0.05);
            }
        } else if (!strcmp(word, "dump")) {
            ok = headless_frame(h) && nk_dump_frame(nt_tree_frame(h->options->tree), h->options->matte, rest);
        } else {
            fprintf(stderr, "script: unknown step '%s'\n", word);
            ok = false;
        }
    }
    fclose(file);
    return ok;
}

/* ---- the terminal ---------------------------------------------------- */

static NtTimeUs monotonic(void)
{
    struct timespec time;
    clock_gettime(CLOCK_MONOTONIC, &time);
    return (NtTimeUs)time.tv_sec * 1000000 + (NtTimeUs)time.tv_nsec / 1000;
}

static bool take_flag(int *argc, char **argv, const char *name, const char **value, bool optional_value)
{
    for (int i = 1; i < *argc; ++i) {
        if (strcmp(argv[i], name)) continue;
        int used = 1;
        if (value) {
            *value = NULL;
            if (i + 1 < *argc && argv[i + 1][0] != '-') { *value = argv[i + 1]; used = 2; }
            else if (!optional_value) { fprintf(stderr, "%s needs a value\n", name); exit(2); }
        }
        for (int j = i; j + used <= *argc; ++j) argv[j] = argv[j + used];
        *argc -= used;
        return true;
    }
    return false;
}

#ifdef NK_WEB_HOST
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
#endif

int nk_app_run(const NkAppOptions *options, int *argc, char **argv)
{
    const char *value = NULL, *script = NULL, *dump = NULL, *record = NULL, *serve = NULL;
    NtCellSize size = options->size.columns ? options->size : (NtCellSize){132, 40};
    double fps = 30.0, seconds = 4.0;
    bool want_serve = false, web_only = false, sized = false;
    state.reduced = take_flag(argc, argv, "--reduced", NULL, false);
    if (take_flag(argc, argv, "--size", &value, false)) {
        unsigned c = 0, r = 0;
        if (sscanf(value, "%ux%u", &c, &r) != 2 || !c || !r) { fprintf(stderr, "--size CxR\n"); return 2; }
        size = (NtCellSize){c, r};
        sized = true;
    }
    take_flag(argc, argv, "--script", &script, false);
    take_flag(argc, argv, "--dump", &dump, false);
    take_flag(argc, argv, "--record", &record, false);
    if (take_flag(argc, argv, "--fps", &value, false)) fps = atof(value);
    if (take_flag(argc, argv, "--seconds", &value, false)) seconds = atof(value);
    if (take_flag(argc, argv, "--serve", &serve, true)) want_serve = true;
    if (take_flag(argc, argv, "--web-only", &serve, true)) want_serve = web_only = true;

    if (script || dump || record) {
        state.headless = true;
        Headless h = {.options = options, .size = size, .now = 0, .step = (NtTimeUs)(1e6 / (fps > 0 ? fps : 30.0)), .fps = fps > 0 ? fps : 30.0, .record = record};
        bool ok = headless_frame(&h);
        if (ok && script) ok = run_script(&h, script);
        else if (ok) ok = headless_run(&h, seconds);
        if (ok && dump) ok = nk_dump_frame(nt_tree_frame(options->tree), options->matte, dump);
        if (getenv("NK_PROFILE") && profile_frames)
            fprintf(stderr, "%u frames: update %.2f ms, tick %.2f ms, publish %.2f ms per frame\n", profile_frames,
                    profile[0] / profile_frames / 1000.0, profile[1] / profile_frames / 1000.0, profile[2] / profile_frames / 1000.0);
        return ok ? 0 : 1;
    }

    NtTimeUs now = monotonic();
    const NtTimeUs epoch = now;
    NtPosixHost *host = NULL;
    NtRgba indexed[NT_XTERM256_COLORS];
    NtPosixTerminalReport terminal;
    if (!web_only && (nt_posix_terminal_probe(STDIN_FILENO, STDOUT_FILENO, NULL, &terminal) != NT_RESULT_OK ||
                      !terminal.host_available)) {
        fprintf(stderr, "%s needs a terminal on stdin and stdout (or --web-only, or --dump PATH)\n", options->name);
        return 1;
    }

    /* The web host opens first, so its address can be shown before the
     * terminal switches to the alternate screen. */
#ifdef NK_WEB_HOST
    NtWebHost *web = NULL;
    if (want_serve) {
        uint16_t port = 0;
        if (!parse_port(serve, &port)) {
            fprintf(stderr, "%s: the port must be a number from 1 to 65535\n", options->name);
            return 2;
        }
        if (!open_address_output()) {
            fprintf(stderr, "%s: --web-only needs a terminal to show its address\n", options->name);
            return 2;
        }
        const NtWebHostOptions web_options = {
            .port = port, .title = options->name,
            .mode = web_only ? NT_WEB_HOST_DRIVE : NT_WEB_HOST_MIRROR, .matte = options->matte,
            .size = web_only && sized ? size : (NtCellSize){0, 0},
            .motion = state.reduced ? NT_MOTION_REDUCED : NT_MOTION_FULL,
        };
        const NtResult opened = nt_web_host_open(options->tree, 0, NULL, &web_options, &web);
        if (opened != NT_RESULT_OK) {
            fprintf(stderr, "%s could not open the web host: %s\n", options->name,
                    opened == NT_RESULT_INVALID_ARGUMENT ? "that port cannot be used (80 is refused)"
                    : opened == NT_RESULT_TRANSPORT_FAILED ? "the port is busy or cannot be bound"
                    : "out of memory");
            return 1;
        }
        show_address(options->name, nt_web_host_url(web), ADDRESS_FIRST);
        if (!web_only && isatty(STDIN_FILENO)) {
            printf("Press Enter to start.\n");
            fflush(stdout);
            char line[64];
            if (!fgets(line, sizeof line, stdin)) {
                nt_web_host_destroy(web);
                return 1;
            }
        }
    }
#else
    (void)want_serve; (void)serve; (void)sized;
    if (web_only) { fprintf(stderr, "this build has no web host\n"); return 1; }
#endif

    if (!web_only) {
        nt_xterm256_palette(indexed, NT_XTERM256_COLORS);
        NtPosixHostOptions host_options = {
            .input_fd = STDIN_FILENO, .output_fd = STDOUT_FILENO, .capabilities = terminal.capabilities,
            .matte = options->matte, .palette = {indexed, NT_XTERM256_COLORS},
            .motion = state.reduced ? NT_MOTION_REDUCED : NT_MOTION_FULL, .output_timeout_ms = 250,
            .alternate_screen = true, .hide_cursor = true, .report_focus = true, .catch_signals = true,
        };
#ifdef NK_WEB_HOST
        /* A terminal's focus loss would cancel the browsers' presses and
         * clear the tree's focus under them: do not ask for focus reports
         * while a web host mirrors the terminal. */
        if (web) host_options.report_focus = false;
#endif
        if (nt_posix_host_open(options->tree, 0, NULL, &host_options, &host) != NT_RESULT_OK) {
#ifdef NK_WEB_HOST
            if (web) nt_web_host_destroy(web);
#endif
            fprintf(stderr, "%s could not open the terminal\n", options->name);
            return 1;
        }
#ifdef NK_POSIX_TUNE
        const NtPosixHostTuning tuning = {.hover = true};
        (void)nt_posix_host_tune(host, &tuning);
#endif
    }

    const NtDispatchPolicy policy = {.traverse_focus = false};
    const NtTimeUs frame_us = 16666;
#ifdef NK_WEB_HOST
    NtTimeUs shown_at = now - epoch;   /* when the last address was shown */
#endif
    NtCellSize current = size;
    int status = 0;
    while (!state.quit) {
        const NtTimeUs wall = monotonic();
        now = wall - epoch;
        if (options->frame) options->frame(options->user, now, current);
        if (host) {
            NtPosixStep step;
            if (nt_posix_host_step(host, now, &policy, &step) != NT_RESULT_OK) { status = 1; break; }
            if (step.signal_number) break;
            if (step.size.columns) current = step.size;
        }
#ifdef NK_WEB_HOST
        if (web) {
            NtWebStep step;
            const NtResult stepped = nt_web_host_step(web, now, &policy, &step);
            if (stepped != NT_RESULT_OK && !host) { status = 1; break; }
            if (stepped != NT_RESULT_OK) {
                /* Mirroring: only the terminal's failures end the application. */
                nt_web_host_destroy(web);
                web = NULL;
            } else {
                if (!host && step.size.columns) current = step.size;
                /* A fresh address for the next browser, to the same terminal: after
                 * one is used, and before an unused one expires. */
                if (!host && step.admissions) {
                    show_address(options->name, nt_web_host_url(web), ADDRESS_USED);
                    shown_at = now;
                } else if (!host && !step.clients && now - shown_at >= renew_interval()) {
                    show_address(options->name, nt_web_host_url(web), ADDRESS_RENEWED);
                    shown_at = now;
                }
            }
        }
#endif
        const NtTimeUs spent = monotonic() - wall;
        if (spent < frame_us) {
            struct pollfd fds[1 + WEB_POLL_FDS];
            nfds_t count = 0;
            if (host) fds[count++] = (struct pollfd){.fd = STDIN_FILENO, .events = POLLIN};
#ifdef NK_WEB_HOST
            if (web) {
                NtWebPollFd wanted[WEB_POLL_FDS];
                const size_t n = nt_web_host_poll_fds(web, wanted, sizeof wanted / sizeof *wanted);
                for (size_t i = 0; i < n && i < sizeof wanted / sizeof *wanted; ++i)
                    fds[count++] = (struct pollfd){.fd = wanted[i].fd,
                                                   .events = (short)((wanted[i].want_read ? POLLIN : 0) |
                                                                     (wanted[i].want_write ? POLLOUT : 0))};
            }
#endif
            (void)poll(fds, count, (int)((frame_us - spent) / 1000));
        }
    }
#ifdef NK_WEB_HOST
    if (web) nt_web_host_destroy(web);
    if (address_fd > STDERR_FILENO) close(address_fd);
#endif
    if (host) nt_posix_host_destroy(host);
    return status;
}
