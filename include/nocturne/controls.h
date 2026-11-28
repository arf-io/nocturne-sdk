#ifndef NOCTURNE_CONTROLS_H
#define NOCTURNE_CONTROLS_H

#include <nocturne/editor.h>
#include <nocturne/skin.h>
#include <nocturne/widgets.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { NT_INTENT_CONTROL = 0x4e430001 };
typedef enum NtControlEventKind {
    NT_CONTROL_ACTIVATED, NT_CONTROL_ITEM_CHANGED, NT_CONTROL_CHECKBOX_CHANGED,
    NT_CONTROL_CHOICE_CHANGED, NT_CONTROL_SCROLL_CHANGED, NT_CONTROL_EDITOR_CHANGED,
    NT_CONTROL_EDITOR_SUBMITTED,
} NtControlEventKind;
typedef struct NtControlEvent { NtControlEventKind kind; uint64_t value; } NtControlEvent;
NtResult nt_control_event_decode(NtIntentView intent, NtControlEvent *out);

/* A short decoration drawn beside a control's label: a run of scalars
 * that each occupy one column, possibly empty. Malformed, wide or
 * oversized input returns the empty mark. */
enum { NT_MARK_BYTES = 23 };
typedef struct NtMark { char utf8[NT_MARK_BYTES]; uint8_t length; } NtMark;
NtMark nt_mark_text(const char *utf8);

/* The marks of every press and choice control. A two-state control
 * reserves the wider of its two marks, so a change of state never moves
 * the label. An empty mark draws nothing and reserves no columns. */
typedef struct NtControlMarks {
    NtMark button_open, button_close;
    NtMark item_off, item_on;
    NtMark checkbox_off, checkbox_on;
    NtMark radio_off, radio_on;
    NtMark list_off, list_on;
    NtMark choice_disabled;
    NtMark select_closed, select_open;
} NtControlMarks;
/* The stock ASCII marks, as a starting point to change. A zero-initialized
 * record draws labels alone. */
NtControlMarks nt_control_marks_default(void);

typedef struct NtControlStyle {
    NtCellStyle normal, focused, engaged;
    NtWidthPolicy width;
    bool custom_marks;      /* Draw marks exactly as given. False draws the stock marks. */
    NtControlMarks marks;
    NtWrapMode wrap;        /* Button, item and checkbox labels wrap over the assigned rows.
                               NT_WRAP_NONE keeps one row. */
} NtControlStyle;
NtControlStyle nt_control_style_default(void);

/* Label views are copied. NULL style uses the stock palette. User actions
 * emit typed intents. Programmatic setters only change state and invalidate. */
NtResult nt_button_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                         NtByteView label, const NtControlStyle *style, NtNodeId *out);
NtResult nt_button_pressed(const NtTree *tree, NtNodeId node, bool *out);
NtResult nt_item_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                       NtByteView label, const NtControlStyle *style, bool selected, NtNodeId *out);
NtResult nt_item_get(const NtTree *tree, NtNodeId node, bool *out);
NtResult nt_item_set(NtTree *tree, NtNodeId node, bool selected);
NtResult nt_checkbox_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                           NtByteView label, const NtControlStyle *style, bool checked, NtNodeId *out);
NtResult nt_checkbox_get(const NtTree *tree, NtNodeId node, bool *out);
NtResult nt_checkbox_set(NtTree *tree, NtNodeId node, bool checked);
/* Replace a mounted control's label and style (NULL: the stock palette).
 * The node, focus, the selected or checked value and a press in progress
 * are kept. */
NtResult nt_button_configure(NtTree *tree, NtNodeId node, NtByteView label, const NtControlStyle *style);
NtResult nt_item_configure(NtTree *tree, NtNodeId node, NtByteView label, const NtControlStyle *style);
NtResult nt_checkbox_configure(NtTree *tree, NtNodeId node, NtByteView label, const NtControlStyle *style);

#define NT_CHOICE_NONE SIZE_MAX
typedef enum NtChoiceKind { NT_CHOICE_LIST, NT_CHOICE_RADIO, NT_CHOICE_SELECT } NtChoiceKind;
typedef struct NtChoiceEntry { NtByteView label; bool disabled; } NtChoiceEntry;
typedef struct NtChoiceOptions {
    NtChoiceKind kind;
    const NtChoiceEntry *entries;
    size_t count, selected;
    uint32_t visible_rows;       /* Zero selects all available rows. */
    const NtControlStyle *style;
} NtChoiceOptions;
typedef struct NtChoiceState { size_t selected; bool expanded; } NtChoiceState;
/* A list or radio group displays a bounded window. A select can expand
 * inside its assigned bounds. The tree copies the array and labels. */
NtResult nt_choice_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                         const NtChoiceOptions *options, NtNodeId *out);
NtResult nt_choice_configure(NtTree *tree, NtNodeId node, const NtChoiceOptions *options);
NtResult nt_choice_get(const NtTree *tree, NtNodeId node, NtChoiceState *out);
NtResult nt_choice_set(NtTree *tree, NtNodeId node, size_t selected);

/* The cursor glyph defaults to a full block. */
typedef struct NtCursorOptions {
    NtCellStyle style;
    NtTimeUs phase_us;
    bool visible;
    NtGlyph glyph;
} NtCursorOptions;
/* The wait frames default to a four-step braille spinner, or to the ASCII
 * bar when ascii is set. A pattern supplies any number of frames up to
 * NT_GLYPH_PATTERN_STEPS, one per phase; its own offset and step are unused. */
typedef struct NtWaitOptions {
    NtCellStyle style;
    NtTimeUs phase_us;
    bool ascii;
    NtGlyphPattern frames;
    /* Any number of frames, one grapheme cluster each, copied at mount and
     * set; nonempty, it takes precedence over the pattern. */
    NtByteView sequence;
    /* A positive alpha mixes the frame's ink over the cell beneath
     * (<nocturne/paint_mix.h>) in place of the style colors. */
    NtRgba ink;
    double ink_alpha;
} NtWaitOptions;
/* A bar fills from the left or the top, or from the far end when reversed.
 * The ramp resolves the boundary cell: its first step is drawn in the
 * remaining colors, every later step in the filled foreground over the
 * remaining background. The stock ramp is left-anchored eighth blocks for a
 * horizontal bar, bottom-anchored eighths for a reversed vertical bar and a
 * solid block otherwise. Set ascii for '-' and '#'. */
typedef struct NtProgressOptions {
    uint32_t value, maximum;
    NtCellStyle filled, remaining;
    bool vertical;
    bool reversed, ascii;
    NtGlyphRamp ramp;
} NtProgressOptions;
/* The stock track is a light line that turns heavy under focus, and the
 * stock thumb is a full block. Set ascii for '.', '#' and a focused '@'. */
typedef struct NtScrollBarOptions {
    uint32_t content, viewport, offset;
    NtCellStyle thumb, track;
    bool vertical;
    bool ascii;
    NtGlyph thumb_glyph, track_glyph, focused_thumb_glyph, focused_track_glyph;
} NtScrollBarOptions;
/* Cursor and wait use caller ticks. A zero phase leaves them steady. An
 * invalid glyph, ramp or pattern fails a mount or set with INVALID_ARGUMENT. */
NtResult nt_cursor_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                         NtCursorOptions options, NtNodeId *out);
NtResult nt_cursor_set(NtTree *tree, NtNodeId node, NtCursorOptions options);
NtResult nt_wait_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                       NtWaitOptions options, NtNodeId *out);
NtResult nt_wait_set(NtTree *tree, NtNodeId node, NtWaitOptions options);
NtResult nt_progress_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                           NtProgressOptions options, NtNodeId *out);
NtResult nt_progress_set(NtTree *tree, NtNodeId node, NtProgressOptions options);
NtResult nt_progress_get(const NtTree *tree, NtNodeId node, NtProgressOptions *out);
NtResult nt_scrollbar_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                            NtScrollBarOptions options, NtNodeId *out);
NtResult nt_scrollbar_set(NtTree *tree, NtNodeId node, NtScrollBarOptions options);
NtResult nt_scrollbar_get(const NtTree *tree, NtNodeId node, NtScrollBarOptions *out);

typedef struct NtEditorViewOptions {
    NtEditor *editor;
    const NtEditorKeyMap *keys;
    const NtControlStyle *style;
    NtWrapMode wrap;
    bool follow_caret, show_caret, submit_on_enter, scroll_keys;
} NtEditorViewOptions;
/* The editor and optional register bank are borrowed for the mount's
 * lifetime. Key bindings and styles are copied. Frame using a parent panel. */
NtResult nt_editor_view_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                              const NtEditorViewOptions *options, NtNodeId *out);
/* Replace every option of a mounted view in place, keeping the node, its
 * focus, its scroll request and a press in progress. */
NtResult nt_editor_view_configure(NtTree *tree, NtNodeId node, const NtEditorViewOptions *options);
NtResult nt_editor_view_scroll(NtTree *tree, NtNodeId node, NtCellSize requested);
NtResult nt_editor_view_offset(const NtTree *tree, NtNodeId node, NtCellSize *out);

#ifdef __cplusplus
}
#endif
#endif
