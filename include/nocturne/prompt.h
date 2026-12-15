#ifndef NOCTURNE_PROMPT_H
#define NOCTURNE_PROMPT_H

#include <nocturne/controls.h>
#include <nocturne/paint_mix.h>
#include <nocturne/paint_sample.h>
#include <nocturne/twinkle.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A marquee keeps one row and slides so the caret stays on its last
 * column. A growing prompt wraps every cluster at the text width, a hard
 * break starting a new row, and scrolls rows to keep the caret visible.
 * NT_PROMPT_GROW_WORDS grows the same way but wraps between words: a row
 * breaks after the last run of spaces that fits, the spaces hang at the end
 * of their row (drawn nowhere, and never at the start of the next), a word
 * longer than the row breaks at a cluster, and a hard break ends its row
 * even when the row is full. */
typedef enum NtPromptFlow { NT_PROMPT_MARQUEE, NT_PROMPT_GROW, NT_PROMPT_GROW_WORDS } NtPromptFlow;
/* The unit laid out per cell and reported per effect record: a grapheme
 * cluster at its measured width (stock), or every Unicode scalar in one
 * column, combining marks and wide characters included. The caret still
 * sits at cluster boundaries. */
typedef enum NtPromptUnit { NT_PROMPT_CLUSTER, NT_PROMPT_SCALAR } NtPromptUnit;
/* What a marquee shows. Stock shows the whole document and scrolls so the
 * caret holds the last column. The before-caret choices show only the
 * clusters before the caret, with the caret just past them: the newest
 * that fit (tail) or the first that fit (head). */
typedef enum NtPromptShow {
    NT_PROMPT_SHOW_ALL, NT_PROMPT_SHOW_BEFORE_CARET_TAIL, NT_PROMPT_SHOW_BEFORE_CARET_HEAD
} NtPromptShow;

typedef enum NtPromptAnchor {
    NT_PROMPT_TOP_LEFT, NT_PROMPT_TOP_RIGHT, NT_PROMPT_BOTTOM_LEFT, NT_PROMPT_BOTTOM_RIGHT
} NtPromptAnchor;
/* One run of text at a fixed place: a title, a button, a status line, a
 * mark. The offset counts inward from the anchored corner, so a right
 * anchor starts offset.x columns left of the right edge. At most
 * max_columns clusters are drawn (zero: up to the node's edge). Labels are
 * drawn after the border, or after the caret when above is set. */
/* A label's text: its own, the hosted modal editor's mode label, or its
 * status: the command line while one is open, else a set message, else
 * the label's own text. */
typedef enum NtPromptLabelSource { NT_PROMPT_LABEL_TEXT, NT_PROMPT_LABEL_MODE, NT_PROMPT_LABEL_STATUS } NtPromptLabelSource;
typedef struct NtPromptLabel {
    NtByteView text;
    NtPromptAnchor anchor;
    NtCellPoint offset;
    uint32_t max_columns;
    NtTint ink;
    bool above;
    NtPromptLabelSource source;
} NtPromptLabel;
enum { NT_PROMPT_MAX_LABELS = 8 };

/* Caret drawing. A tint mixes color into the cell's background; a glyph
 * is written over the cell; glyph-on-space writes the glyph when the
 * cluster at the caret is absent or decorative and tints otherwise. */
typedef enum NtCaretShape {
    NT_CARET_TINT, NT_CARET_GLYPH, NT_CARET_GLYPH_ON_SPACE, NT_CARET_HIDDEN
} NtCaretShape;
/* Fixed ink; a pulse eases from color to secondary and back over the
 * period, as 1/2 - cos(2 pi t / period) / 2; a cycle turns the OKLab hue of
 * color a full turn per period, reducing chroma into gamut. */
typedef enum NtCaretInk { NT_CARET_INK_FIXED, NT_CARET_INK_PULSE, NT_CARET_INK_CYCLE } NtCaretInk;
/* What the caret is about to draw, handed to the style callback, which can
 * change any member. Under is the document cluster at the caret, empty at
 * the end or on a hard break. */
typedef struct NtCaretState {
    NtTimeUs now;
    NtMotionPolicy motion;
    NtCellPoint cell;          /* Node-local. */
    NtByteView under;
    bool visible;
    NtCaretShape shape;
    NtGlyph glyph;
    NtRgba color;
    double alpha, tint_alpha;
} NtCaretState;
/* A zero record is a steady tinted block in the stock engaged color. The
 * glyph defaults to a left one-eighth block. A frame pattern animates the
 * glyph by its step under full motion and shows its first frame otherwise.
 * A nonzero blink hides the caret for the part of each period at or past
 * duty; reduced motion keeps it steady and its ink fixed. */
typedef struct NtCaretOptions {
    NtCaretShape shape;
    NtGlyph glyph;
    NtGlyphPattern frames;
    NtRgba color, secondary;
    double alpha;              /* Glyph coverage. Zero selects 1. */
    double tint_alpha;         /* Tint coverage. Zero selects 0.25. */
    NtCaretInk ink;
    NtTimeUs ink_period_us;
    NtTimeUs blink_us;
    double duty;               /* 0..1 visible share of a blink period. */
    bool erase_hidden;         /* While blinked off, clear the cell's glyph instead of leaving it. */
    NtResult (*style)(void *user, NtCaretState *state);
    void *user;
} NtCaretOptions;

/* A line-number gutter left of the text: each drawn row shows its visual
 * row number right-aligned, then a space. Its width is the digit count of
 * the logical line count plus one, at least min_columns. */
typedef struct NtPromptGutter { bool enabled; uint32_t min_columns; NtTint ink; } NtPromptGutter;

/* Accepted input reported for effects ("typing weather"). Each inserted
 * cluster gives one record at the frame cell where it is laid out right
 * after the edit; a cluster outside the frame reports the caret cell,
 * clamped into the frame. Hard breaks are skipped. A paste reports every
 * cluster, only its last one (burst) or nothing (off). Deletion and
 * submission optionally report one record at the caret. */
typedef enum NtInputEffectKind {
    NT_INPUT_TYPED, NT_INPUT_PASTED, NT_INPUT_DRAFTED, NT_INPUT_DELETED, NT_INPUT_SUBMITTED
} NtInputEffectKind;
typedef enum NtPastePolicy { NT_PASTE_EACH, NT_PASTE_BURST, NT_PASTE_OFF } NtPastePolicy;
typedef struct NtInputEffectOptions {
    bool enabled;
    NtPastePolicy paste;
    double intensity;          /* 0..1, carried on every record. */
    uint32_t limit;            /* Newest records kept per edit. Zero selects 64. */
    uint32_t capacity;         /* Undrained records kept, oldest dropped first. Zero selects 64. */
    bool deletions, submissions;
} NtInputEffectOptions;
typedef struct NtInputEffect {
    uint64_t serial;           /* Starts at 1 and increases per record. */
    NtInputEffectKind kind;
    NtTimeUs at;               /* Tree time of acceptance. */
    NtCellPoint cell;          /* Frame coordinates. */
    size_t offset;             /* Byte offset of the cluster after the edit. */
    NtGlyph text;              /* Empty for clusters a glyph cannot hold. */
    double intensity;
} NtInputEffect;

/* A prompt draws a borrowed editor. Everything it draws is mixed over what
 * lies beneath: the fill, the border, the labels, the gutter, the prefix,
 * the text (per-cluster ink by callback), the selection and the caret.
 * Text sits inside the node at the insets, after the gutter and the
 * prefix. Visible text rows are the content rows plus extra_rows, between
 * min_rows and max_rows (grow), or one (marquee). Strings are copied. */
typedef struct NtPromptOptions {
    NtEditor *editor;
    const NtEditorKeyMap *keys;
    NtPromptFlow flow;
    NtPromptUnit unit;
    uint32_t min_rows, max_rows, extra_rows;
    /* Size a growing prompt by the rows holding text: a caret that wraps
     * past an exactly full last row scrolls instead of adding a row. Stock
     * sizing counts the caret's row so no text leaves view while typing. */
    bool size_by_text_rows;
    /* Rows below the visible ones that still count for scrolling; text and
     * caret there are not drawn. Stock zero keeps the caret always visible. */
    uint32_t overhang_rows;
    NtBoxInsets insets;
    NtTint fill;
    NtMixOptions fill_mix;
    bool framed;
    NtBorderGlyphs border;
    NtTint border_ink;
    NtPromptLabel labels[NT_PROMPT_MAX_LABELS];
    size_t label_count;
    NtPromptGutter gutter;
    NtMark prefix;             /* Drawn on the first drawn row only. */
    NtTint prefix_ink;
    NtTint text;
    NtTint text_scrim;         /* Mixed into the background under each document glyph. */
    NtMixOptions text_mix;     /* Classes and rounding for text, labels and the caret glyph. */
    NtPromptShow show;
    bool center;               /* A marquee centers what it shows in the text columns. */
    NtGlyph newline;           /* Marquee glyph for a hard break; empty leaves its cell blank. */
    NtResult (*ink)(void *user, size_t cluster, NtTimeUs now, NtRgba *color);
    void *ink_user;
    NtTint selection;
    bool selection_above;      /* Tint the selection after its text rather than before. */
    NtCaretOptions caret;
    bool submit_on_enter;
    /* A borrowed modal editor over the same editor takes key, text and
     * paste input; its current mode's caret replaces caret when the mode
     * has one, and row motions follow this prompt's layout. */
    struct NtModalEditor *modal;
    NtInputEffectOptions effects;
    NtTimeUs repaint_us;       /* Repaint cadence for an animated caret or ink. Zero: none. */
    /* Under NT_PROMPT_SCALAR a lone combining mark has a column of its own.
     * Stock draws it on a dotted circle (U+25CC); this stores the mark
     * alone in its cell, and the presenter adds the base. */
    bool bare_marks;
    /* The prompt as a material, with no callback. Each paint is optional
     * and borrowed, and is sampled at paint_origin plus the cell.
     *   fill_paint       The field behind the prompt, cell by cell, in
     *                    place of fill's color. fill.alpha scales it (zero
     *                    is 1). With fill_index_rows the sample index is
     *                    each row's distance from the caret's row and the
     *                    caret's row is y = 0 of the paint, so a per-index
     *                    paint, or a paint with a row focus at 0, dims,
     *                    desaturates or slows away from the row being
     *                    typed on.
     *   stars            Stock twinkling cells drawn over the fill and
     *                    beneath the text.
     *   selection_paint  The selection, in place of selection's color.
     *   ink_paint        The text ink, cluster by cluster, when there is
     *                    no ink callback: cluster n samples at index
     *                    ink_index + ink_index_step * n, so a hue steps
     *                    along what is typed.
     * With any of these and a zero repaint_us the prompt repaints 30 times
     * a second. */
    const NtPaint *fill_paint, *selection_paint, *ink_paint;
    bool fill_index_rows;
    double ink_index, ink_index_step;
    const NtCellStars *stars;
    NtCellPoint paint_origin;
} NtPromptOptions;

/* Stock text and caret colors, one marquee row, no chrome. */
NtPromptOptions nt_prompt_options_default(void);
/* Mounts take focus input as the editor view does and emit the same
 * control intents. The editor must outlive the mount. */
NtResult nt_prompt_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                         const NtPromptOptions *options, NtNodeId *out);
NtResult nt_prompt_set(NtTree *tree, NtNodeId node, const NtPromptOptions *options);
/* Replace the whole document and place the caret at a byte offset, as an
 * accepted draft: the clusters between the common prefix and suffix of the
 * old and new text are reported as drafted. */
NtResult nt_prompt_draft(NtTree *tree, NtNodeId node, NtByteView text, size_t caret);
/* Move queued records out, oldest first. NULL/zero queries the count.
 * Records past capacity stay queued. */
NtResult nt_prompt_input_effects(NtTree *tree, NtNodeId node, NtInputEffect *out, size_t capacity,
                                 size_t *count);

#ifdef __cplusplus
}
#endif
#endif
