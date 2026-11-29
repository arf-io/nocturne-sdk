#ifndef NOCTURNE_MODAL_EDIT_H
#define NOCTURNE_MODAL_EDIT_H

#include <nocturne/prompt.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Modal editing over an NtEditor. Each mode is data: a key map, whether
 * plain text inserts, builds counts or edits a command line, a label and
 * an optional caret style. A binding runs one action and may then enter
 * another mode. Counts multiply, operators wait for a motion, a register
 * prefix names where the next deletion or yank goes, and the last deletion
 * can be repeated. Positions are Unicode scalars of the document; every
 * edit lands on grapheme boundaries. */
typedef struct NtModalEditor NtModalEditor;

typedef enum NtModalAction {
    NT_MODAL_UNBOUND,
    NT_MODAL_MOVE,          /* value: NtModalMotion. */
    NT_MODAL_OPERATOR,      /* value: NtModalOperator; waits for a motion. */
    NT_MODAL_COMMAND,       /* value: NtModalCommand. */
    NT_MODAL_REGISTER,      /* The next key names a register. */
    NT_MODAL_COMMAND_LINE,  /* Enter the binding's mode with the key's scalar typed. */
    NT_MODAL_ENTER          /* Only change mode. */
} NtModalAction;

/* Motions. Character steps cross line ends. Rows are resolved by the view
 * that lays the document out (see NtModalView). Line start, first
 * non-blank, last character and end are on the caret's hard line. Word
 * motions classify scalars as blank, word or punctuation; big words join
 * the last two. An empty line is a word. */
typedef enum NtModalMotion {
    NT_MODAL_CHAR_PREVIOUS, NT_MODAL_CHAR_NEXT, NT_MODAL_ROW_UP, NT_MODAL_ROW_DOWN,
    NT_MODAL_DOCUMENT_START, NT_MODAL_DOCUMENT_END, NT_MODAL_LINE_START, NT_MODAL_LINE_FIRST,
    NT_MODAL_LINE_LAST, NT_MODAL_LINE_END, NT_MODAL_WORD_NEXT, NT_MODAL_WORD_PREVIOUS, NT_MODAL_WORD_END
} NtModalMotion;
/* An operator's range runs from the caret to its motion; word ends and the
 * last character are inclusive. Its own key again, or a row motion, makes
 * it linewise over whole lines. Change over a word from inside one stops
 * at the word's end. */
typedef enum NtModalOperator { NT_MODAL_DELETE, NT_MODAL_CHANGE, NT_MODAL_YANK } NtModalOperator;
typedef enum NtModalCommand {
    NT_MODAL_INSERT_NEWLINE,
    NT_MODAL_DELETE_BACKWARD,     /* The selection, or the scalar before the caret. */
    NT_MODAL_DELETE_FORWARD,      /* The selection, or the scalar at the caret. */
    NT_MODAL_DELETE_UNDER,        /* Count scalars from the caret, never joining lines, into a register. */
    NT_MODAL_DELETE_BEFORE,       /* Count scalars before the caret, likewise. */
    NT_MODAL_DELETE_TO_LINE_END,
    NT_MODAL_PUT_AFTER, NT_MODAL_PUT_BEFORE,   /* Linewise registers put whole lines. */
    NT_MODAL_OPEN_BELOW, NT_MODAL_OPEN_ABOVE,  /* A new line below or above the caret's line. */
    NT_MODAL_STEP_RIGHT,          /* One scalar right unless at the end (append). */
    NT_MODAL_UNDO, NT_MODAL_REDO,
    NT_MODAL_REPEAT,              /* The last counted deletion again. */
    NT_MODAL_ESCAPE,              /* Collapse a selection; otherwise enter the binding's mode. */
    NT_MODAL_SEARCH_NEXT,         /* The next occurrence of the last search, wrapping. */
    NT_MODAL_SELECT_ALL
} NtModalCommand;

/* Modes are numbered from zero; next_mode is that number plus one, zero
 * staying in the current mode. extend selects with the motion; collapse
 * drops a selection to its near end first (as plain arrows do). */
typedef struct NtModalBinding {
    NtKeyChord chord;               /* A printable key uses its scalar. */
    NtModalAction action;
    uint32_t value;
    bool big, extend, collapse;
    bool not_after_operator;        /* A motion an operator may not take. */
    uint32_t next_mode;
} NtModalBinding;

typedef struct NtModalMode {
    NtByteView label;
    const NtModalBinding *bindings;
    size_t count;
    bool inserts;         /* Unbound printable keys, text and paste insert. */
    bool counts;          /* Digits build a count; zero only continues one. */
    bool registers;       /* Pending counts, operators and registers apply. */
    bool command_line;    /* Text extends the command line; see nt_modal_editor_input. */
    uint32_t return_mode; /* One-based mode after a command line ends. */
    bool own_caret;
    NtCaretOptions caret;
} NtModalMode;

/* Registers are named by scalars: a lower-case letter writes its slot, the
 * upper-case letter appends to it, discard throws the text away and
 * unnamed is the default, which every write also fills. */
typedef struct NtModalOptions {
    const NtModalMode *modes;
    size_t mode_count;
    uint32_t initial_mode;
    uint32_t count_limit;            /* Zero selects 9999; a longer count is rejected. */
    uint32_t unnamed_register, discard_register;
    uint32_t search_prefix;          /* A command line starting with it searches on Enter. */
    int (*word_class)(void *user, uint32_t scalar);   /* NULL: blank 0, word 1 (alphanumeric, _, non-ASCII), else 2. */
    void *word_user;
    /* Runs a finished command line (without its prefix scalar trimmed) and
     * may set the message. */
    NtResult (*execute)(void *user, NtModalEditor *modal, NtByteView line);
    void *execute_user;
    NtByteView not_found;            /* Message when a search fails. */
} NtModalOptions;

/* How the view resolves row motions: from a caret byte offset, the offset
 * one visual row up (direction -1) or down (+1). The prompt supplies this
 * when it hosts a modal editor. */
typedef struct NtModalView {
    NtResult (*row)(void *user, size_t caret, int direction, size_t *out);
    void *user;
} NtModalView;

/* The editor is borrowed; mode tables and their bindings are copied. */
NtResult nt_modal_editor_create(const NtAllocator *allocator, NtEditor *editor, const NtModalOptions *options,
                         NtModalEditor **out);
void nt_modal_editor_destroy(NtModalEditor *modal);
/* Handle one key, text or paste event. Unbound keys and invalid commands
 * return UNSUPPORTED_CAPABILITY or OUT_OF_RANGE and change nothing; handled
 * is set when the event was consumed. A command line consumes text, removes
 * its last scalar on Backspace, ends on Escape and runs on Enter. */
NtResult nt_modal_editor_input(NtModalEditor *modal, const NtEvent *event, const NtModalView *view, bool *handled);
uint32_t nt_modal_editor_mode(const NtModalEditor *modal);
NtResult nt_modal_editor_set_mode(NtModalEditor *modal, uint32_t mode);
const NtModalMode *nt_modal_editor_mode_record(const NtModalEditor *modal, uint32_t mode);
NtByteView nt_modal_editor_command_line(const NtModalEditor *modal);
NtByteView nt_modal_editor_message(const NtModalEditor *modal);
NtResult nt_modal_editor_set_message(NtModalEditor *modal, NtByteView message);
/* A register's text and whether it holds whole lines. */
NtResult nt_modal_editor_register(const NtModalEditor *modal, uint32_t name, NtByteView *text, bool *linewise);
/* Pending state: a count being typed, a waiting operator, a named register. */
typedef struct NtModalPending { uint32_t count, register_name; bool operating, naming; } NtModalPending;
NtModalPending nt_modal_editor_pending(const NtModalEditor *modal);
/* Undo or redo steps: undo returns to the caret before each edit and redo
 * to the caret held when it was undone. Edits through the modal editor
 * record these carets; use this rather than nt_editor_undo for them. */
NtResult nt_modal_editor_history(NtModalEditor *modal, bool redo, uint32_t steps);
/* The result of the last nt_modal_editor_input, for hosts that consume input. */
NtResult nt_modal_editor_last_result(const NtModalEditor *modal);

#ifdef __cplusplus
}
#endif
#endif
