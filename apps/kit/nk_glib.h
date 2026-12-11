/* The run session under a GLib main loop.
 *
 * A window toolkit owns the main thread, so with a window attached the
 * outer loop is GLib's. nk_run_glib_source wraps a run as a GSource: it is
 * ready when the next step is due (the window's frame clock ticked, or the
 * run's own deadline passed) or a descriptor the run waits on is ready (the
 * terminal, or the web host's sockets), and each dispatch is one
 * nk_run_step. Attach it to any GMainContext; an application with its own
 * GLib loop attaches it to that loop's context. When the run ends, the
 * source calls its callback (if set with g_source_set_callback) and removes
 * itself.
 *
 *     GSource *source = nk_run_glib_source(run);
 *     g_source_set_callback(source, quit_my_loop, loop, NULL);
 *     g_source_attach(source, NULL);
 *
 * Only builds of the kit with the window harness (NocturneKit_HAVE_GTK)
 * have this header's functions. */
#ifndef NOCTURNE_KIT_GLIB_H
#define NOCTURNE_KIT_GLIB_H

#include "nk_run.h"

#include <glib.h>

#ifdef __cplusplus
extern "C" {
#endif

GSource *nk_run_glib_source(NkRun *run);

#ifdef __cplusplus
}
#endif
#endif
