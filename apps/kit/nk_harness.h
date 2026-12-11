/* Inside the kit: what a pixel harness (a window) implements, and what the
 * run offers it. The terminal, the web host and the headless session are
 * built into nk_run.c, because the terminal's POSIX host and the web host
 * drive the tree themselves when they are the driver. */
#ifndef NOCTURNE_KIT_HARNESS_H
#define NOCTURNE_KIT_HARNESS_H

#include "nk_run.h"

typedef struct NkHarness NkHarness;
typedef struct NkHarnessOps {
    NkHarnessKind kind;
    /* Deliver what was queued since the last step, at most 64 events, each
     * through nk_run_deliver. */
    NtResult (*input)(NkHarness *harness, NkRun *run, NtTimeUs now);
    /* Show a frame. The frame is borrowed for the call only. */
    NtResult (*present)(NkHarness *harness, const NtFrame *frame, NtRgba matte, NtTimeUs now);
    /* The size this harness would like published, in cells. */
    bool (*viewport)(const NkHarness *harness, NtCellSize *out);
    NtResult (*copy)(NkHarness *harness, NtByteView text);
    NtResult (*open_url)(NkHarness *harness, const char *url);
    /* The user closed it. */
    bool (*closing)(const NkHarness *harness);
    void (*close)(NkHarness *harness);
} NkHarnessOps;
struct NkHarness { const NkHarnessOps *ops; };

/* nk_gtk.c, in builds with GTK 4: TRANSPORT_FAILED when there is no display. */
NtResult nk_gtk_open(NkRun *run, const char *title, NtCellSize size, NkHarness **out);
/* nk_glib.c, in builds with GTK 4: run a GLib main loop until the run ends;
 * returns the exit status. */
int nk_glib_loop(NkRun *run);
/* True while a GLib loop drives the run (set by nk_glib.c). */
void nk_run_set_glib(NkRun *run, bool driven);
bool nk_run_glib_driven(const NkRun *run);
bool nk_run_failed(const NkRun *run);
/* Counts the times the tree cancelled every press, the window's included,
 * from outside the window: the terminal closed (lent, detached or failed).
 * A harness that counts its buttons held resets them when this changes. */
uint32_t nk_run_cancels(const NkRun *run);
/* The window's frame clock ticked: the next step is due now. While ticks
 * arrive, steps follow the frame clock; when they stop (the window is
 * hidden or unmapped) the run falls back to its own 60 Hz deadline after
 * two frame periods. */
void nk_run_frame_tick(NkRun *run);
/* The tree the run shows, for a harness that writes it out (a capture). */
NtTree *nk_run_tree(const NkRun *run);

#endif
