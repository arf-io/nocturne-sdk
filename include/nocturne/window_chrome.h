#ifndef NOCTURNE_WINDOW_CHROME_H
#define NOCTURNE_WINDOW_CHROME_H

#include <nocturne/component.h>
#include <nocturne/skin.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { NT_WINDOW_CHROME_MAX_CONTROLS = 8 };
/* A click on a control. The payload is one byte: the control's index. */
enum { NT_INTENT_WINDOW_CHROME = 0x4e570001 };

typedef enum NtWindowAction {
    NT_WINDOW_ACTION_CLOSE, NT_WINDOW_ACTION_MINIMIZE, NT_WINDOW_ACTION_MAXIMIZE,
    NT_WINDOW_ACTION_BACKGROUND, NT_WINDOW_ACTION_CUSTOM
} NtWindowAction;
typedef enum NtWindowChromeSide { NT_WINDOW_CHROME_RIGHT, NT_WINDOW_CHROME_LEFT } NtWindowChromeSide;

/* Where a control's text starts on its middle row.
 *   FRAMED    centered when narrower than the control less two columns,
 *             otherwise two columns in (the stock placement for framed
 *             controls).
 *   CENTERED  centered whenever it fits, otherwise at column zero.
 *   MIDDLE    at the middle column, width / 2 rounded down.
 * Text wraps by cluster from its start column and is clipped to the control. */
typedef enum NtWindowChromePlacement {
    NT_WINDOW_CHROME_TEXT_FRAMED, NT_WINDOW_CHROME_TEXT_CENTERED, NT_WINDOW_CHROME_TEXT_MIDDLE
} NtWindowChromePlacement;

/* One title-bar control. Its text is the glyph, a space and the label;
 * either may be empty. */
typedef struct NtWindowControl {
    NtWindowAction action;
    NtGlyph glyph;
    NtByteView label;
    NtCellStyle ink;          /* Text and frame ink; the background fills the face, alpha honored. */
    bool framed;
    NtBorderGlyphs border;    /* Empty strokes are light square ones. */
} NtWindowControl;

/* Controls run from the chosen side in array order: the first control is
 * nearest the left edge on the left side, and the last is nearest the
 * right edge on the right side. */
typedef struct NtWindowChrome {
    NtWindowControl controls[NT_WINDOW_CHROME_MAX_CONTROLS];
    size_t count;
    NtWindowChromeSide side;
    NtCellSize control;       /* Every control's size; both nonzero. */
    uint32_t inset, gap, top; /* Columns from the side edge, columns between controls, row. */
    NtWindowChromePlacement placement;
} NtWindowChrome;

/* Control rectangles within a chrome area of the given width. A row that
 * does not fit starts at the near edge's inset on the left side and at
 * column zero on the right. */
NtResult nt_window_chrome_layout(const NtWindowChrome *chrome, uint32_t width,
                                 NtCellRect out[NT_WINDOW_CHROME_MAX_CONTROLS]);
/* *index is the control under the point, or count when none is. */
NtResult nt_window_chrome_hit(const NtWindowChrome *chrome, uint32_t width, NtCellPoint point, size_t *index);
/* A leaf that paints the chrome across its assigned width and emits
 * NT_INTENT_WINDOW_CHROME when a press and release land on one control.
 * Labels are copied. */
NtResult nt_window_chrome_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                                const NtWindowChrome *chrome, NtNodeId *out);
NtResult nt_window_chrome_set(NtTree *tree, NtNodeId node, const NtWindowChrome *chrome);

#ifdef __cplusplus
}
#endif
#endif
