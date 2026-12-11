/* The run session as a GSource (nk_glib.h). */
#include "nk_glib.h"
#include "nk_harness.h"

/* The terminal and the web host's listener, pending connections and browsers. */
enum { NK_GLIB_FDS = 96 };

typedef struct NkSource {
    GSource source;
    NkRun *run;
    struct pollfd fds[NK_GLIB_FDS];
    gpointer tags[NK_GLIB_FDS];
    size_t count;
} NkSource;

static GIOCondition condition(short events)
{
    return (GIOCondition)((events & POLLIN ? G_IO_IN : 0) | (events & POLLOUT ? G_IO_OUT : 0) | G_IO_HUP | G_IO_ERR);
}

/* The terminal comes and goes (it is lent to a child) and the web host's
 * sockets change with its clients, so the descriptors are compared with
 * the run's before every wait. */
static void sync_fds(NkSource *s)
{
    struct pollfd fds[NK_GLIB_FDS];
    size_t n = nk_run_poll_fds(s->run, fds, NK_GLIB_FDS);
    if (n > NK_GLIB_FDS) n = NK_GLIB_FDS;
    bool same = n == s->count;
    for (size_t i = 0; same && i < n; ++i) same = fds[i].fd == s->fds[i].fd;
    if (same) {
        for (size_t i = 0; i < n; ++i)
            if (fds[i].events != s->fds[i].events) {
                g_source_modify_unix_fd(&s->source, s->tags[i], condition(fds[i].events));
                s->fds[i].events = fds[i].events;
            }
        return;
    }
    for (size_t i = 0; i < s->count; ++i) g_source_remove_unix_fd(&s->source, s->tags[i]);
    for (size_t i = 0; i < n; ++i) {
        s->fds[i] = fds[i];
        s->tags[i] = g_source_add_unix_fd(&s->source, fds[i].fd, condition(fds[i].events));
    }
    s->count = n;
}

static bool due(const NkSource *s, gint *timeout)
{
    NtTimeUs deadline = 0;
    (void)nk_run_next_deadline(s->run, &deadline);
    const NtTimeUs now = nk_run_clock(s->run);
    if (deadline <= now) { if (timeout) *timeout = 0; return true; }
    if (timeout) *timeout = (gint)((deadline - now + 999) / 1000);
    return false;
}

static gboolean prepare(GSource *source, gint *timeout)
{
    NkSource *s = (NkSource *)source;
    sync_fds(s);
    return due(s, timeout);
}

static gboolean check(GSource *source)
{
    NkSource *s = (NkSource *)source;
    if (due(s, NULL)) return TRUE;
    for (size_t i = 0; i < s->count; ++i)
        if (g_source_query_unix_fd(source, s->tags[i])) return TRUE;
    return FALSE;
}

static gboolean dispatch(GSource *source, GSourceFunc callback, gpointer data)
{
    NkSource *s = (NkSource *)source;
    const NtResult status = nk_run_step(s->run, nk_run_clock(s->run));
    if (status == NT_RESULT_WRONG_PHASE) return G_SOURCE_CONTINUE;   /* re-entered from a hook */
    if (nk_run_done(s->run) || status != NT_RESULT_OK) {
        if (callback) callback(data);
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

static void finalize(GSource *source)
{
    NkSource *s = (NkSource *)source;
    nk_run_set_glib(s->run, false);
}

static GSourceFuncs funcs = {prepare, check, dispatch, finalize, NULL, NULL};

GSource *nk_run_glib_source(NkRun *run)
{
    GSource *source = g_source_new(&funcs, sizeof(NkSource));
    NkSource *s = (NkSource *)source;
    s->run = run;
    s->count = 0;
    g_source_set_name(source, "nocturne kit run");
    /* Below GTK's input (G_PRIORITY_DEFAULT) and redraw (G_PRIORITY_HIGH_IDLE
     * + 20): a step that takes longer than a frame must not keep the window
     * from painting, or from ticking the frame clock that paces the steps. */
    g_source_set_priority(source, G_PRIORITY_HIGH_IDLE + 30);
    nk_run_set_glib(run, true);
    return source;
}

static gboolean stop(gpointer loop)
{
    g_main_loop_quit(loop);
    return G_SOURCE_REMOVE;
}

/* nk_run's loop when a window is attached at open. */
int nk_glib_loop(NkRun *run)
{
    GMainLoop *loop = g_main_loop_new(NULL, FALSE);
    GSource *source = nk_run_glib_source(run);
    g_source_set_callback(source, stop, loop, NULL);
    g_source_attach(source, NULL);
    g_main_loop_run(loop);
    g_source_destroy(source);
    g_source_unref(source);
    g_main_loop_unref(loop);
    return nk_run_failed(run) ? 1 : 0;
}
