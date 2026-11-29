#ifndef NOCTURNE_STUDIO_H
#define NOCTURNE_STUDIO_H

#include "nk.h"
#include "nk_sky.h"
#include "project.h"
#include "sj.h"
#include "vocab.h"

#include <nocturne/scene.h>

enum { LANG_C, LANG_RUST, LANG_GO, LANG_PYTHON, LANG_TYPESCRIPT, LANG_JSON, LANG_COUNT };
enum { ROWS_MAX = 640, KEYS_MAX = 64, LANES_MAX = 12, FORM_OPEN = 96, FORM_PAGES = 16, LIST_PAGE = 24 };

typedef enum Drag { DRAG_NONE, DRAG_MOVE, DRAG_RESIZE, DRAG_PAN, DRAG_SCRUB, DRAG_TIME, DRAG_KEY } Drag;
/* A line of a form:
 *   SECTION  a heading            GROUP  an object or a tuple, folding
 *   VALUE    one editable value   SWATCHES  the story's colours under a colour
 *   PART     a part of the piece  LIST  a list's heading, with "+ add"
 *   ITEM     one row of a list, with up, down and remove
 *   ACTION   a command (All options)   NOTE  a quiet line (paging a long list) */
typedef enum RowKind { ROW_SECTION, ROW_GROUP, ROW_VALUE, ROW_SWATCHES, ROW_PART, ROW_LIST, ROW_ITEM, ROW_ACTION, ROW_NOTE } RowKind;

typedef struct Row {
    RowKind kind;
    char path[112], label[44];
    const Field *field;         /* the vocabulary's field (for an ITEM, the list's) */
    FieldKind value_kind;
    bool geometry, screen, open, set, keyed, moving;
    bool data;                  /* edits the piece's data (live data, rules), not its fields */
    int depth, part;            /* PART: which part (-1 the piece itself) */
    int item, items;            /* ITEM: its index; LIST: how many it holds */
    /* A position of a tuple that is absent is set by writing the whole tuple. */
    char tuple_path[112];
    const Field *tuple;
} Row;

/* The rows the desk shows for the selection, or, in the All options sheet,
 * every option of one layer. Forms are built while painting and read by
 * input; open holds the groups the person unfolded (on the desk) or folded
 * (on the sheet, where everything starts open). */
typedef struct Form {
    int index;                  /* 0 the desk, 1 the sheet */
    bool all;
    int layer;
    Row rows[ROWS_MAX];
    int count, focus, scroll, visible;
    int paint_x, paint_y, paint_w;  /* where the rows were last painted */
    char open[FORM_OPEN][112];
    int open_count;
    char page_path[FORM_PAGES][112];
    int page_at[FORM_PAGES], page_count;
} Form;

enum { LAYER_BASICS, LAYER_LAYOUT, LAYER_STYLE, LAYER_MOTION, LAYER_DATA, LAYER_INTERACTION, LAYER_COUNT };
extern const char *const layer_names[LAYER_COUNT];

typedef struct Key { uint64_t at_us; double value; int easing; } Key;
typedef struct Lane { char path[112]; bool geometry; Key keys[KEYS_MAX]; int count; Row row; } Lane;

typedef struct Studio {
    NtTree *tree;
    NtNodeId node;
    NkSky *sky;
    NtTimeUs now;
    NtCellSize size;

    Project project;
    History history;
    char file[512];
    bool unsaved;
    bool file_given;            /* opened from a file named on the command line: saved there, not in the library */
    char library_file[100];     /* its file in the library, once saved there */
    char library_message[120];  /* the next commit's verb, when it is not "Save" */
    bool share_asked;

    /* The stage: the project as a live scene, with its live data running. */
    NtScene *scene;
    struct NocturneFeeds *feeds;
    bool feeds_failed;
    const NtFrame *frame;
    bool rebuild;
    char scene_error[220];
    double playhead, scene_seconds;
    bool playing, interact;
    NtTimeUs play_from_wall;
    double play_from;

    /* Layout, set while painting and read by input. canvas_x and canvas_y
     * are where design cell (0, 0) would be on the window: the view shows
     * view_cols by view_rows design cells from (pan_x, pan_y). */
    int shelf_w, desk_w, timeline_h;
    int stage_x, stage_y, stage_w, stage_h, canvas_x, canvas_y;
    int view_x, view_y, view_cols, view_rows, pan_x, pan_y;
    int pan_grab_x, pan_grab_y, pan_from_x, pan_from_y;
    int timeline_x, timeline_y, timeline_w, lane_x, lane_w;
    NkHits hits;

    int selected, hover;
    int part;                   /* the part of the selected piece the desk edits, -1 the piece itself */
    Drag drag;
    int handle, grab_x, grab_y;
    int before_box[4];          /* the dragged piece's cells where it was drawn when the drag began */
    int down_selected;          /* the selection before the press, to cycle through a stack */
    bool down_moved;
    Piece before;
    bool pointer_in;
    int pointer_x, pointer_y;
    bool guide_x_on, guide_y_on;
    int guide_x, guide_y;
    NkSpring sel[4], light_x, light_y, sheet;

    /* The desk, and the All options sheet on a modal layer. One value is
     * edited as text at a time, in edit_form. */
    Form desk, options;
    Form *edit_form, *scrub_form;
    int shelf_scroll;
    /* The shelf: type to filter ("/" or a click on the filter line), click a group to fold it. */
    char shelf_filter[40];
    bool shelf_typing;
    unsigned shelf_folded;      /* one bit per group, in shelf order */
    bool editing;
    char edit[600];
    double scrub_from;
    int scrub_x;

    /* The timeline. Its length is typed (click it) or stepped with the
     * arrows while it has focus; natural is the screen's natural loop. */
    Lane lanes[LANES_MAX];
    int lane_count, key_lane, key_index;
    bool length_focus, length_typing;
    char length_text[16];
    double natural;

    /* Modal layers over the Studio: the options sheet and the pickers. They
     * are pushed and removed between frames (the tree is busy during input). */
    NtNodeId stack, options_layer, options_node, picker_layer, picker_node, samples_layer, samples_node;
    NtNodeId library_layer, library_node, question_layer, question_node;
    bool want_options, want_picker, close_options, close_picker, want_samples, close_samples;
    bool want_library, close_library, want_question, close_question;
    int samples_focus, library_focus, library_version, question_focus;
    bool library_in_history;
    Row picker_row;             /* the value being picked */
    Form *picker_form;
    int picker_x, picker_y, picker_focus, picker_scroll;
    char picker_filter[40];
    NkHits options_hits, picker_hits;

    /* The code sheet. */
    bool sheet_open, help_open;
    int language, code_scroll;
    char *code;
    bool code_stale;

    char status[220];
    NtTimeUs status_at;
    bool status_bad;
} Studio;

/* library.c: saved screens, kept in a Git repository in a terminal. */
typedef struct LibraryEntry { char file[100], name[64], saved[32], message[120]; } LibraryEntry;
typedef struct LibraryVersion { char hash[16], date[32], message[120]; } LibraryVersion;
void library_set(const char *directory);
const char *library_path(void);
bool library_save(struct Studio *studio);
bool library_open(struct Studio *studio, const char *file);
int library_list(LibraryEntry *entries, int capacity);
/* -1 where there is no Git (a page). */
int library_history(const char *file, LibraryVersion *versions, int capacity);
bool library_restore(struct Studio *studio, const char *file, const char *hash);
bool library_has_remote(void);
void library_push(struct Studio *studio);
void library_share(struct Studio *studio);
/* The answer to "May this screen be shown in the public Gallery?": yes, no or later. */
void library_answer(struct Studio *studio, const char *answer);

/* studio.c: a piece's cells as drawn at the playhead (keyed geometry sampled). */
void piece_box(const Studio *studio, const Piece *piece, int box[4]);

/* stage.c */
void stage_rebuild(Studio *studio);
void stage_update(Studio *studio, NtTimeUs now);
bool stage_command(Studio *studio, const char *json);
/* Try an edit: apply() changes the project; if the scene refuses the result the project is restored. */
bool stage_try(Studio *studio, void (*apply)(Studio *studio, void *context), void *context, const char *what);
void studio_status(Studio *studio, bool bad, const char *format, ...);

/* form.c: the desk and the options sheet. */
void form_build(Studio *studio, Form *form);
/* The rows in a rectangle, scrolled; describe adds each option's description where there is room. */
void form_paint(Studio *studio, Form *form, const NkInk *ink, int x, int y, int w, int h, NkHits *hits, bool describe);
/* The desk: the selection's name and its form. */
void desk_paint(Studio *studio, const NkInk *ink, int x, int y, int w, int h);
/* A press on a form's hit (see form_hit); x is the window column. */
void form_press(Studio *studio, Form *form, int data, int x, bool secondary);
bool form_key(Studio *studio, Form *form, const NtEvent *event);
/* Turn the focused number into a wave over time, or a wave back into a number. */
void form_wave(Studio *studio, Form *form);
void form_text(Studio *studio, const char *text);
void form_scrub(Studio *studio, int x);
void form_release(Studio *studio, int x);
void form_wheel(Studio *studio, Form *form, int row, int dy);
void form_set(Studio *studio, const Row *row, const char *value);
/* The current value of a row as JSON text (sampled at the playhead when keyed); malloc'd or NULL. */
char *form_value(const Studio *studio, const Row *row);
/* The JSON the forms edit for the selected piece: its fields, or one of its
 * parts (a whole command). op is the vocabulary entry for it. */
char **desk_target(Studio *studio, const Op **op);
/* The hit id every form row registers; data is form << 24 | row << 8 | sub. */
int form_hit(void);
Form *form_of(Studio *studio, int data);
/* Which layer of the options sheet a field belongs to, and a line saying what it is. */
int field_layer(const Field *field);
void field_describe(const Field *field, char *out, size_t capacity);
/* Whether the Studio has an editor for a field (and everything inside it). */
bool field_editable(const Field *field, char *why, size_t capacity);
/* What a picker offers for a row: count, and the i-th value (as shown, and as JSON). */
int picker_count(Studio *studio, const Row *row);
bool picker_option(Studio *studio, const Row *row, int index, char *label, size_t label_size, char *json, size_t json_size);

/* layers.c: the options sheet and the pickers, on the SDK's modal stack. */
bool layers_mount(Studio *studio, NtNodeId parent, NtNodeId *studio_parent);
void layers_frame(Studio *studio);
void options_open(Studio *studio);
void samples_open(Studio *studio);
void library_sheet_open(Studio *studio);
void picker_open(Studio *studio, Form *form, const Row *row, int x, int y);

/* timeline.c */
void lanes_build(Studio *studio);
void timeline_paint(Studio *studio, const NkInk *ink, int x, int y, int w, int h);
bool lane_read(const char *json, Lane *lane);
char *lane_write(const Lane *lane, bool integer);
double lane_sample(const Lane *lane, double seconds);
/* Add, move or remove the key at the playhead for a row; value NULL toggles. */
void key_toggle(Studio *studio, const Row *row);
void key_set(Studio *studio, const Row *row, double value);

void key_move(Studio *studio, int lane, int key, double seconds);
/* Every keyed value of the selection, in the order of the vocabulary. */
void lanes_collect(Studio *studio);
void key_ease(Studio *studio, int lane, int key);
int timeline_hit_time(void);
int timeline_hit_key(void);
int timeline_hit_play(void);
int timeline_hit_loop(void);
int timeline_hit_natural(void);
/* Set the timeline's length (the person chose it); keys past a shorter end are kept. */
void timeline_length(Studio *studio, double seconds);
/* After an edit: a screen whose length nobody chose follows its natural loop, up to 60 s. */
void timeline_settle(Studio *studio);
bool timeline_key(Studio *studio, const NtEvent *event);

/* codegen.c */
char *codegen(const Project *project, int language);
bool codegen_export(const Project *project, const char *directory, char *message, size_t capacity);
extern const char *const language_labels[LANG_COUNT];

/* studio.c */
bool studio_mount(Studio *studio, NtNodeId parent);
void studio_frame(Studio *studio, NtTimeUs now, NtCellSize size);
bool studio_save(Studio *studio);
bool studio_open(Studio *studio, const char *path);
/* The sample screens (samples.json, embedded). */
int sample_count(void);
bool sample_info(int index, char *slug, size_t slug_size, char *name, size_t name_size, char *note, size_t note_size);
int sample_find(const char *slug);
bool studio_open_sample(Studio *studio, int index);

#endif
