#ifndef NOCTURNE_PRESENT_H
#define NOCTURNE_PRESENT_H

#include <nocturne/color.h>
#include <nocturne/frame.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum NtColorMode { NT_COLOR_MONO, NT_COLOR_INDEXED, NT_COLOR_TRUECOLOR } NtColorMode;

typedef struct NtTerminalCapabilities {
    NtColorMode color;
    bool interactive, utf8, half_blocks, braille, pointer, bracketed_paste;
    NtWidthPolicy width;
} NtTerminalCapabilities;

enum { NT_XTERM256_COLORS = 256 };
/* Fill the first 256 entries with the reference xterm palette. A terminal
 * with a custom palette can supply those entries directly instead. */
NtResult nt_xterm256_palette(NtRgba *colors, size_t count);

typedef struct NtFrameSink {
    void *context;
    NtResult (*present)(void *context, const NtFrame *frame, NtTimeUs now);
} NtFrameSink;

/* The sink borrows the frame during the call. The caller owns clock and I/O. */
NtResult nt_frame_present(const NtFrameSink *sink, const NtFrame *frame, NtTimeUs now);

typedef NtResult (*NtOutputWrite)(void *context, NtByteView bytes);

typedef struct NtAnsiPresenter {
    NtTerminalCapabilities capabilities;
    NtRgba matte;             /* RGB beneath transparent frame colors. */
    NtPaletteView palette;    /* Opaque entries in the terminal's index order. */
    NtOutputWrite write;
    void *write_context;
} NtAnsiPresenter;

/* Compatible with NtFrameSink.present. Context points to an NtAnsiPresenter.
 * Interactive output clears and addresses the display. Noninteractive
 * output writes plain rows. Write callbacks must consume the entire slice
 * before returning success. Transport failures can leave partial output. */
NtResult nt_ansi_present(void *context, const NtFrame *frame, NtTimeUs now);

/* A differential presenter. It remembers what the terminal shows and writes
 * only the cells that changed, each resolved exactly as nt_ansi_present
 * resolves it, so the terminal ends up showing the same cells. It owns the
 * frame rectangle from the terminal origin and never clears the display:
 * content outside the rectangle is left as it is. The caller serializes
 * access; the differ borrows nothing between calls. */
typedef struct NtAnsiDiff NtAnsiDiff;
typedef struct NtAnsiDiffStats {
    uint64_t frames, bytes, cells_changed, runs;   /* totals since create */
    size_t last_bytes, last_cells_changed;         /* the latest present */
} NtAnsiDiffStats;
NtResult nt_ansi_diff_create(const NtAllocator *allocator, NtAnsiDiff **out);
void nt_ansi_diff_destroy(NtAnsiDiff *diff);
/* Forget what the terminal shows: the next present repaints every cell. Call after a resize the caller
 * did not present, after another writer drew on the terminal, or after re-entering the alternate screen. */
void nt_ansi_diff_invalidate(NtAnsiDiff *diff);
/* Present `frame` through `presenter`, writing only what changed since the last successful present.
 * Interactive output goes to the write callback in one call per frame, as cursor-addressed runs with
 * colour changes only where they change; with `synchronized` it is bracketed by DEC 2026. Nothing
 * changed writes nothing. The first present, and the first after an invalidation, a frame size change
 * or a change of capabilities, matte or palette, rewrites every cell in place after an attribute reset.
 * Attributes stay set between frames. Noninteractive presenters get nt_ansi_present's plain rows in
 * one call. Any failure leaves the statistics unchanged and makes the next present a full repaint. */
NtResult nt_ansi_diff_present(NtAnsiDiff *diff, const NtAnsiPresenter *presenter, const NtFrame *frame,
                              bool synchronized);
NtAnsiDiffStats nt_ansi_diff_stats(const NtAnsiDiff *diff);

#ifdef __cplusplus
}
#endif
#endif
