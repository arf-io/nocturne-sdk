#ifndef NOCTURNE_STUDIO_H
#define NOCTURNE_STUDIO_H

#include "nk.h"
#include "nk_sky.h"
#include "project.h"
#include "sj.h"
#include "vocab.h"

#include <nocturne/scene.h>

enum { LANG_C, LANG_RUST, LANG_GO, LANG_PYTHON, LANG_TYPESCRIPT, LANG_JSON, LANG_COUNT };
enum { ROWS_MAX = 220, KEYS_MAX = 64, LANES_MAX = 6 };

typedef enum Drag { DRAG_NONE, DRAG_MOVE, DRAG_RESIZE, DRAG_PLACE, DRAG_SCRUB, DRAG_TIME, DRAG_KEY } Drag;
typedef enum RowKind { ROW_SECTION, ROW_GROUP, ROW_VALUE, ROW_SWATCHES } RowKind;

/* One line of the desk: a geometry number, a field of the op, or a group of fields. */
typedef struct Row {
    RowKind kind;
    char path[112], label[44];
    const Field *field;
    FieldKind value_kind;
    bool geometry, open, set, keyed;
    int depth;
} Row;

typedef struct Key { uint64_t at_us; double value; int easing; } Key;
typedef struct Lane { char path[112]; bool geometry; Key keys[KEYS_MAX]; int count; } Lane;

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

    /* The stage: the project as a live scene. */
    NtScene *scene;
    const NtFrame *frame;
    bool rebuild;
    char scene_error[220];
    double playhead, scene_seconds;
    bool playing, interact;
    NtTimeUs play_from_wall;
    double play_from;

    /* Layout, set while painting and read by input. */
    int shelf_w, desk_w, timeline_h;
    int stage_x, stage_y, stage_w, stage_h, canvas_x, canvas_y;
    int timeline_x, timeline_y, timeline_w, lane_x, lane_w;
    NkHits hits;

    int selected, hover;
    Drag drag;
    int handle, grab_x, grab_y, armed;
    Piece before;
    bool pointer_in;
    int pointer_x, pointer_y;
    bool guide_x_on, guide_y_on;
    int guide_x, guide_y;
    NkSpring sel[4], light_x, light_y, sheet;

    /* The desk. */
    Row rows[ROWS_MAX];
    int row_count, row_focus, desk_scroll, shelf_scroll;
    char open[48][112];
    int open_count;
    bool editing;
    char edit[600];
    double scrub_from;
    int scrub_x;

    /* The timeline. */
    Lane lanes[LANES_MAX];
    int lane_count, key_lane, key_index;

    /* The code sheet. */
    bool sheet_open, help_open;
    int language, code_scroll;
    char *code;
    bool code_stale;

    char status[220];
    NtTimeUs status_at;
    bool status_bad;
} Studio;

/* stage.c */
void stage_rebuild(Studio *studio);
void stage_update(Studio *studio, NtTimeUs now);
bool stage_command(Studio *studio, const char *json);
/* Try an edit: apply() changes the project; if the scene refuses the result the project is restored. */
bool stage_try(Studio *studio, void (*apply)(Studio *studio, void *context), void *context, const char *what);
void studio_status(Studio *studio, bool bad, const char *format, ...);

/* desk.c */
void desk_build(Studio *studio);
void desk_paint(Studio *studio, const NkInk *ink, int x, int y, int w, int h);
bool desk_key(Studio *studio, const NtEvent *event);
void desk_text(Studio *studio, const char *text);
void desk_click(Studio *studio, int row, int x, bool secondary);
void desk_scrub(Studio *studio, int x);
void desk_wheel(Studio *studio, int row, int dy);
void desk_set(Studio *studio, const Row *row, const char *value);
/* The current value of a row as JSON text (sampled at the playhead when keyed); malloc'd or NULL. */
char *desk_value(const Studio *studio, const Row *row);

int desk_hit_row(void);
int desk_hit_key(void);
int desk_hit_swatch(void);
void desk_swatch(Studio *studio, int data);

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
void key_ease(Studio *studio, int lane, int key);
int timeline_hit_time(void);
int timeline_hit_key(void);
int timeline_hit_play(void);
int timeline_hit_loop(void);

/* codegen.c */
char *codegen(const Project *project, int language);
bool codegen_export(const Project *project, const char *directory, char *message, size_t capacity);
extern const char *const language_labels[LANG_COUNT];

/* studio.c */
bool studio_mount(Studio *studio, NtNodeId parent);
void studio_frame(Studio *studio, NtTimeUs now, NtCellSize size);
bool studio_save(Studio *studio);
bool studio_open(Studio *studio, const char *path);

#endif
