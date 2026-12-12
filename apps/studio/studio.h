#ifndef NOCTURNE_STUDIO_H
#define NOCTURNE_STUDIO_H

#include "nk.h"
#include "nk_sky.h"
#include "examples.h"
#include "project.h"
#include "sj.h"
#include "vocab.h"

#include <nocturne/scene.h>

enum { LANG_C, LANG_RUST, LANG_GO, LANG_PYTHON, LANG_TYPESCRIPT, LANG_JSON, LANG_COUNT };
enum { ROWS_MAX = 1600, KEYS_MAX = 64, LANES_MAX = 12, FORM_OPEN = 96, FORM_PAGES = 16, LIST_PAGE = 24 };

typedef enum Drag { DRAG_NONE, DRAG_MOVE, DRAG_RESIZE, DRAG_PAN, DRAG_SCRUB, DRAG_TIME, DRAG_KEY } Drag;
/* A line of a form:
 *   SECTION  a heading            GROUP  an object or a tuple, folding
 *   VALUE    one editable value   SWATCHES  the story's colours under a colour
 *   PART     a part of the piece  LIST  a list's heading, with "+ add"
 *   ITEM     one row of a list, with up, down and remove
 *   ACTION   a command (All options)   NOTE  a quiet line (paging a long list) */
typedef enum RowKind { ROW_SECTION, ROW_GROUP, ROW_VALUE, ROW_SWATCHES, ROW_PART, ROW_LIST, ROW_ITEM, ROW_ACTION, ROW_NOTE, ROW_RESOURCE } RowKind;
/* Rows that do more than set the value at their path:
 *   RENAME   a resource's id: renames it and every reference to it
 *   FILE     a path to read: its bytes become the resource's base64 field
 *   PENDING  the path of the file a new font is made from
 *   NEW      "+ new resource": a picker of every resource kind
 *   DELETE   remove the selected resource
 *   SPACE, CHANNEL, ALPHA, GAMUT  the parts of a colour (color_path)
 *   OBJ      a Model's mesh from a Wavefront OBJ file: the path to read
 *   TDF      a font resource from the tdfiglet collection: a searchable list of its files */
typedef enum RowSpecial { SPECIAL_NONE, SPECIAL_RENAME, SPECIAL_FILE, SPECIAL_PENDING, SPECIAL_NEW, SPECIAL_DELETE,
                          SPECIAL_SPACE, SPECIAL_CHANNEL, SPECIAL_ALPHA, SPECIAL_GAMUT, SPECIAL_OBJ, SPECIAL_TDF } RowSpecial;

typedef struct Row {
    RowKind kind;
    char path[112], label[44];
    const Field *field;         /* the vocabulary's field (for an ITEM, the list's) */
    FieldKind value_kind;
    bool geometry, screen, open, set, keyed, moving;
    bool data;                  /* edits the piece's data (live data, rules), not its fields */
    bool resource;              /* edits one of the screen's resources */
    RowSpecial special;
    char color_path[112];       /* the colour a SPACE, CHANNEL, ALPHA or GAMUT row belongs to */
    int depth, part;            /* PART: which part (-1 the piece itself) */
    int item, items;            /* ITEM: its index; LIST: how many it holds */
    /* A position of a tuple that is absent is set by writing the whole tuple. */
    char tuple_path[112];
    const Field *tuple;
} Row;

/* A row as drawn: segments of text on visual lines. Painting draws exactly
 * these, and the layout check measures them, so nothing is cut off:
 *   l label  v value (wrapped)  d description (wrapped)  h heading
 *   n note   s summary of a group or list item   c a list's count
 *   p a part or resource's id   o its op   a an action */
typedef struct Segment { short row, line, x; char part; bool glued; char text[160]; } Segment;   /* glued: continues the previous piece without a space */
enum { SEGMENTS_MAX = 12000 };

/* The rows the desk shows for the selection, or, in the All options sheet,
 * every option of one layer. Forms are built while painting and read by
 * input; open holds the groups the person unfolded (on the desk) or folded
 * (on the sheet, where everything starts open). */
typedef struct Form {
    int index;                  /* 0 the desk, 1 the sheet */
    bool all;
    int layer;
    Row rows[ROWS_MAX];
    int count, focus, scroll, visible;    /* scroll and visible count visual lines */
    int paint_x, paint_y, paint_w;  /* where the rows were last painted */
    char open[FORM_OPEN][112];
    int open_count;
    char page_path[FORM_PAGES][112];
    int page_at[FORM_PAGES], page_count;
    /* The layout: segments, the visual lines they fill, and each row's first line and count. */
    Segment segments[SEGMENTS_MAX];
    int segment_count, line_count;
    short row_line[ROWS_MAX], row_lines[ROWS_MAX];
} Form;

enum { LAYER_BASICS, LAYER_LAYOUT, LAYER_STYLE, LAYER_MOTION, LAYER_DATA, LAYER_INTERACTION, LAYER_COUNT };
extern const char *const layer_names[LAYER_COUNT];

/* A key holds a number, or for a colour lane its channels and alpha (c[4]). */
typedef struct Key { uint64_t at_us; double value; int easing; double c[5]; } Key;
typedef struct Lane {
    char path[112];
    bool geometry, color;
    int space, gamut;           /* a colour lane: NtColorSpace and NtGamutPolicy its keys are in */
    Key keys[KEYS_MAX];
    int count;
    Row row;
} Lane;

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
    /* The person has changed the screen since it was opened, imported or saved: there is work of theirs to
     * lose. A program just imported is unsaved and not edited. */
    bool edited;
    bool file_given;            /* opened from a file named on the command line: saved there, not in the library */
    char library_file[100];     /* its file in the library, once saved there */
    char library_message[120];  /* the next commit's verb, when it is not "Save" */
    bool share_asked;

    /* The stage: the project as a live scene, with its live data running. */
    NtScene *scene;
    struct NtSceneFeeds *feeds;
    bool feeds_failed;
    ExampleFeed *example;       /* a Gallery screen's own feed, on the stage's scene */
    const NtFrame *frame;
    bool rebuild;
    char scene_error[220];
    double playhead, scene_seconds;
    bool playing, interact;
    bool key_used;   /* the screen being tried out used the last key itself */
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
    int resource;               /* the screen's command the desk edits (selected is then -1), or -1 */
    char pending_op[32];        /* a font waiting for the path of its file, or "" */
    Row pending_assign;         /* the value the new resource is for, when pending_assigns */
    bool pending_assigns;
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
    /* The bar on the left is the shelf, or the configurator of the selection (or of the screen). */
    bool bar_shelf;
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
    NtNodeId library_layer, library_node, question_layer, question_node, packs_layer, packs_node;
    bool want_packs, close_packs;
    int packs_focus, packs_scroll;
    char packs_filter[40];
    bool want_options, want_picker, close_options, close_picker, want_samples, close_samples;
    bool want_library, close_library, want_question, close_question;
    int samples_focus, library_focus, library_version, question_focus;
    bool library_in_history;
    Row picker_row;             /* the value being picked */
    /* Which of its options the component takes as things stand (tried when the picker opened), and why not. */
    bool picker_refused[320];
    char picker_why[320][96];
    Form *picker_form;
    int picker_x, picker_y, picker_focus, picker_scroll;
    char picker_filter[40];
    NkHits options_hits, picker_hits;

    /* The code sheet. */
    bool sheet_open, help_open;
    /* The first line the help shows, and how many lie beyond what it can show (set when it is drawn). */
    int help_scroll, help_beyond;
    int language, code_scroll;
    char *code;
    bool code_stale;

    char status[220];
    NtTimeUs status_at;
    bool status_bad;

    /* What the last import read and could not read, line by line, until the project is closed. */
    char *import_report;
    char import_file[128];
    /* The import sheet: a path typed or pasted, and the report of the last import. */
    NtNodeId import_layer, import_node;
    bool want_import, close_import;
    /* The menu: every function of the top bar, for a window too narrow to show them all there. */
    NtNodeId menu_layer, menu_node;
    bool want_menu, close_menu;
    /* A request that would put the open screen away, or leave the Studio, while the screen has changes that are
     * not saved: held here while the Studio asks what to do with them. */
    NtNodeId leave_layer, leave_node;
    bool want_leave, close_leave, leave_from_sheet;
    int leave_kind, leave_index, leave_focus;
    char leave_path[1024], leave_hash[16];
    NkHits leave_hits;
    int menu_focus;
    char import_path[1024], import_error[300];
    int import_scroll;
} Studio;

/* library.c: saved screens, kept in a Git repository in a terminal. */
typedef struct LibraryEntry { char file[100], name[64], saved[32], message[120]; } LibraryEntry;
typedef struct LibraryVersion { char hash[16], date[32], message[120]; } LibraryVersion;
void library_set(const char *directory);
const char *library_path(void);
/* Whether a file is in the library (by its real path). */
bool library_holds(const char *path);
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

/* resources.c: the screen's own resources (paints, materials, palettes, fonts, images, art...). */
bool command_is_resource(const char *command);
void command_op_id(const char *command, char *op, size_t op_size, char *id, size_t id_size);
/* The string field a file's bytes go to (base64, objBase64, ansiBase64), or NULL. */
const char *resource_file_field(const Op *op);
/* Whether a new one can only be made from a file (a font). */
bool resource_needs_file(const char *op);
/* A command that makes a new resource of op with this id, or NULL with why. base64 is a file's bytes, or NULL. */
char *resource_seed(const Project *project, const char *op, const char *id, const char *base64, char *why, size_t capacity);
void resource_new_id(const Project *project, const char *op, char *out, size_t capacity);
/* Where the screen names a resource: "label1.material, material1.ink"; the count. */
int resource_consumers(const Project *project, const char *id, char *out, size_t capacity);
/* Give a resource a new id, and every field that names it. */
void resource_rename_in(Project *project, const char *from, const char *to);
/* A file as base64; malloc'd, or NULL with why. */
char *file_base64(const char *path, char *why, size_t capacity, size_t *bytes);
/* The bytes of a file of at most 6 MiB (full: the cleaned path), or NULL and why. */
unsigned char *file_bytes(const char *path, char *why, size_t capacity, size_t *count, char *full, size_t full_capacity);
void file_path_clean(const char *path, char *full, size_t capacity);
char *base64_of(const unsigned char *data, size_t count);
/* A Wavefront OBJ file read into the selected Model, or a new one placed from
 * the shelf: its mesh becomes the file (objBase64) and the camera fits it.
 * False, with the reason on the status line, when the file is refused. */
bool model_load_obj(Studio *studio, const char *path);
/* Whether text names an OBJ file, as a terminal pastes a dragged one. */
bool looks_like_obj_path(const char *text, size_t length);
/* fonts.c: TheDraw fonts by their path in the tdfiglet collection. */
int tdf_collection_count(void);
const char *tdf_collection_at(int index);
bool tdf_collection_path(const char *path);
/* Where the file of a collection path is on this machine: a clone, the cache, or fetched now. */
bool tdf_resolve(Studio *studio, const char *path, char *full, size_t capacity, char *why, size_t why_capacity);
/* A font by collection path or file path into the selected font resource, or a new one (assigned to assign). */
bool tdf_load(Studio *studio, const char *path, bool into_selected, const Row *assign);
bool looks_like_tdf_path(const char *text, size_t length);
void resource_select(Studio *studio, int index);
/* Make one (from a file when path is given) and, when assign is given, set that value to it. */
bool resource_create(Studio *studio, const char *op, const char *path, const Row *assign);
/* A stock material picked by name for a value: the screen's own material of that stock, made if it has none. */
bool resource_stock_material(Studio *studio, const char *stock, const Row *assign);
void resource_delete(Studio *studio);
void resource_rename(Studio *studio, const char *to);
void resource_load_file(Studio *studio, const char *path);

/* relations.c: what a component takes together. */
/* Whether the option at path is offered, given the rest of target (the op's fields or command). */
bool relation_offered(const char *op, const char *target, const char *path);
/* After the option at path was set (or cleared): clear what it cannot stand beside, or what needed it; note names them. */
void relation_apply(const char *op, char **target, const char *path, bool setting, char *note, size_t capacity);
/* A new row of a list at item_path ("draws.0"), given what its component needs a row to hold. */
void relation_seed(const char *op, const char *item_path, char **item);

/* colors.c: a colour in any space the scene takes. */
#include <nocturne/color.h>
bool color_read(const char *json, NtColor *out, int *gamut, bool *hex);
/* JSON for a colour: "#rrggbb[aa]" when space < 0, else {"space","channels","alpha"[,"gamut"]}; malloc'd. */
char *color_write(NtColor color, int space, int gamut);
bool color_rgba(const char *json, NtRgba *out);
/* What a person typed: "#rrggbb[aa]", "rrggbb", or "oklch 0.7 0.12 250 [alpha]" (commas and parentheses allowed); malloc'd JSON or NULL. */
char *color_typed(const char *typed, bool hex_only);
void color_label(const char *json, char *out, size_t capacity);
const char *color_space_name(int space);
int color_space_index(const char *name);
int color_channel_count(int space);
/* The fields the parts of a colour are edited with. */
const Field *color_space_field(bool hex_only);
const Field *color_channel_field(int space, int channel);
const Field *color_alpha_field(void);
const Field *color_gamut_field(void);

/* studio.c: a piece's cells as drawn at the playhead (keyed geometry sampled). */
void piece_box(const Studio *studio, const Piece *piece, int box[4]);

/* stage.c */
void stage_rebuild(Studio *studio);
/* Live data's clock shows midnight, 1 January 1970, plus the scene time from now on, not the time of day: for headless runs. */
void stage_pin_clock(bool pinned);
void stage_update(Studio *studio, NtTimeUs now);
bool stage_command(Studio *studio, const char *json);
/* Whether a project's scene takes it, built fresh and advanced to seconds (the live stage is left alone). */
bool stage_accepts(const Project *project, double seconds, char *why, size_t capacity);
/* Try an edit: apply() changes the project; if the scene refuses the result the project is restored. */
bool stage_try(Studio *studio, void (*apply)(Studio *studio, void *context), void *context, const char *what);
void studio_status(Studio *studio, bool bad, const char *format, ...);

/* form.c: the desk and the options sheet. */
void form_build(Studio *studio, Form *form);
/* The rows in a rectangle, scrolled; describe adds each option's description where there is room. */
void form_paint(Studio *studio, Form *form, const NkInk *ink, int x, int y, int w, int h, NkHits *hits, bool describe);
/* Lay the rows out at width w from column x: every label, value and description whole, wrapped. */
void form_layout(Studio *studio, Form *form, int x, int w);
/* The text a row's value reads as (what the layout wraps). */
void form_value_text(Studio *studio, const Form *form, const Row *row, int index, char *out, size_t capacity);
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
/* Set a row's value (NULL: back to its default); false when the scene refused it. */
bool form_set(Studio *studio, const Row *row, const char *value);
/* "+ add" on a list row, as a press makes it; false when the scene refused the new row. */
bool form_list_add(Studio *studio, Form *form, const Row *row);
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
/* A line saying what the i-th option is (a callback's help, an event, a kind of resource); false when none. */
bool picker_help(Studio *studio, const Row *row, int index, char *help, size_t capacity);
/* Whether setting a row's value would be taken by the scene, tried on a copy of the screen. */
bool form_accepts(Studio *studio, const Row *row, const char *json, char *why, size_t capacity);
/* Take a picked option: set the value, or make, assign or open a resource. */
void form_pick(Studio *studio, const Row *row, const char *json);

/* The functions of the top bar. A window under 140 columns cannot show a button for each, so there the bar
 * has a menu button, and the menu lists every one of them with what it does and its key. */
enum { BUTTON_LIBRARY, BUTTON_SAMPLES, BUTTON_SAVE, BUTTON_EXPORT, BUTTON_CODE, BUTTON_HELP, BUTTON_PACKS, BUTTON_IMPORT,
       BUTTON_COUNT, BUTTON_MENU = BUTTON_COUNT };
/* What a person can ask for that puts the open screen away, or ends the session. */
enum { LEAVE_SAMPLE = 1, LEAVE_LIBRARY, LEAVE_RESTORE, LEAVE_SHARE, LEAVE_IMPORT, LEAVE_QUIT };
/* Does it at once when the person has changed nothing since the screen was opened, imported or saved.
 * Otherwise asks first: save and go on, go on without saving, or stay; nothing is put away until the answer. `index` is the sample's, `path` the library file or
 * the program to import, `hash` the version to restore; `from_sheet` says the import sheet asked, which shows
 * the import's own refusal. Returns whether it was done at once. */
bool studio_leave(Studio *studio, int kind, int index, const char *path, const char *hash, bool from_sheet);
void studio_function(Studio *studio, int function);
void menu_open(Studio *studio);

/* layers.c: the options sheet and the pickers, on the SDK's modal stack. */
bool layers_mount(Studio *studio, NtNodeId parent, NtNodeId *studio_parent);
void layers_frame(Studio *studio);
void options_open(Studio *studio);
void samples_open(Studio *studio);
void library_sheet_open(Studio *studio);
/* The import sheet: a path to read, and what the last import read and could not. */
void import_sheet_open(Studio *studio);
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
/* A colour at the playhead on a keyed colour row (value is colour JSON). */
void key_set_color(Studio *studio, const Row *row, const char *value);
/* A colour lane's channels at a time. */
NtColor lane_sample_color(const Lane *lane, double seconds);
char *lane_write_color(const Lane *lane);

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

/* packs.c: component packs (docs/PACKS.md), shipped and the person's own. */
typedef struct PackItem {
    char pack[64], pack_title[96], name[64], title[96], description[400];
    char targets[160];          /* the element kinds it applies to, space-separated */
    int w, h, pw, ph, rules;    /* its size, its preview's size, how many rules it has */
    double at;                  /* the preview's time, seconds */
    bool standalone, own;       /* placed on its own; from the person's own pack */
} PackItem;
bool packs_load(void);
/* Every pack the Studio has (shipped and the person's own), registered in a scene. */
void packs_register(NtScene *scene);
void packs_free(void);
int pack_item_count(void);
const PackItem *pack_item(int index);
int pack_find(const char *pack, const char *component);
/* The packs in order: how many, and one's first component (its pack and title) with its count. */
int pack_group_count(void);
const PackItem *pack_group(int group, int *components);
/* The document of a registered pack, or NULL. */
const char *pack_document(const char *pack);
/* nt_scene_expand for a component: id NULL with target_op for the fields it merges; malloc'd or NULL with why. */
char *pack_expand(const PackItem *item, const char *id, const char *palette, const char *target_op, char *why, size_t capacity);
/* Fill a piece from an expansion: the root's fields, the parts, the rules and hidden parts; false without a root. */
bool pack_fill_piece(Piece *piece, const char *expanded);
bool pack_applies(const PackItem *item, const char *op);
/* fields with an expansion's target fields merged in; malloc'd. */
char *pack_apply_fields(const char *fields, const char *expanded);
/* Place a component at the centre of the view, or apply it to the selected piece. */
bool pack_place(Studio *studio, int index, bool apply);
bool pack_save_selection(Studio *studio, char *message, size_t capacity);
/* The component placed by the scene's place op in a scene of its own, at the time since it was first shown. */
const NtFrame *pack_preview(int index, int story, NtTimeUs now, char *why, size_t capacity);
void packs_open(Studio *studio);
/* Open the sheet with a filter typed (a pack's title, the shelf's filter). */
void packs_open_filtered(Studio *studio, const char *filter);

/* codegen.c */
/* Text from a file as Markdown text on one line: what opens Markdown or HTML inside a line (\\ ` * _ [ ] < > & | ~)
 * escaped with a backslash, unsafe code points (project_code_unsafe) as ?. */
void md_text(SjBuffer *out, const char *text);
/* Text as one Markdown code span: nothing in it is a link, emphasis or HTML. */
void md_code(SjBuffer *out, const char *text);
/* Text as md_text writes it, or as a code span when GitHub's Markdown would make a link of it (://, www., @). */
void md_safe(SjBuffer *out, const char *text);
/* A name as a file and target name: a-z, 0-9 and single hyphens ("screen" when nothing is left). */
void name_slug(const char *name, char *out, size_t capacity);
char *codegen(const Project *project, int language);
/* A program as the export writes it: with carried, the project at its end in
 * comments for --import (carries says whether it fitted). */
char *codegen_program(const Project *project, int language, bool carried, bool *carries);
/* A program and its runtime in one file (nocturne_app.h, .rs, .go, .py or .ts inside it), carrying the project:
 * what export writes to single/, for one file to pass on. */
char *codegen_single(const Project *project, int language, bool *carries);
bool codegen_export(const Project *project, const char *directory, char *message, size_t capacity);
extern const char *const language_labels[LANG_COUNT];

/* import.c: a program's source opened as a project (nt_scene_import). */
/* The project the source makes, and a report of what was read and what was not, a line each; false with why. */
bool import_source(const char *name, const char *source, size_t length, Project *out, char **report, char *why, size_t capacity);
/* Open a file as the project; false with the reason on the status line, the open project unchanged. */
bool studio_import(Studio *studio, const char *path);
/* Whether text names a source file by its extension, as a terminal pastes a dragged one. */
bool looks_like_source_path(const char *text, size_t length);

/* studio.c */
bool studio_mount(Studio *studio, NtNodeId parent);
void studio_frame(Studio *studio, NtTimeUs now, NtCellSize size);
bool studio_save(Studio *studio);
bool studio_open(Studio *studio, const char *path);
/* Cells of a rectangle of the stage's frame that show something (main.c). */
int drawn_cells(const Studio *studio, int x0, int y0, int w, int h);
/* submission.c (not in the page): check a screen offered to the Gallery, write what may be published of it into
 * the directory preview (or NULL), and say so in JSON; the exit status, 0 when it may be published. */
int submission_check(Studio *studio, const char *path, const char *preview);
/* The sample screens (samples.json, embedded). */
int sample_count(void);
bool sample_info(int index, char *slug, size_t slug_size, char *name, size_t name_size, char *note, size_t note_size);
int sample_find(const char *slug);
bool studio_open_sample(Studio *studio, int index);

#endif
