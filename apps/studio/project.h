/* A Studio project: pieces placed on a canvas of cells, saved as
 * `nocturne.project.v2` JSON and compiled to a scene document. */
#ifndef NOCTURNE_STUDIO_PROJECT_H
#define NOCTURNE_STUDIO_PROJECT_H

#include <stdbool.h>
#include <stddef.h>

enum { PROJECT_PIECES = 256, PROJECT_UNDO = 128, PIECE_PARTS = 2048 };

/* One element of the scene vocabulary at a place on the canvas, with the
 * parts it brings: resources it names (a mesh, a paint) and elements inside
 * it (the window in a workspace, the layer on a modal stack). A part is a
 * whole command whose id begins "<piece id>-"; one with a "parent" is an
 * element and comes after the piece, one without is a resource and comes
 * before it. */
typedef struct Piece {
    char id[48], op[32];
    int x, y, w, h;
    char *fields;       /* the op's fields: a JSON object, expressions included */
    char *motion;       /* optional {"x"|"y"|"width"|"height": {"track": ...}}: geometry that moves */
    char **parts;       /* as many as it brings, up to PIECE_PARTS (a whole Gallery screen is one piece) */
    int part_count, part_capacity;
    /* What the piece does when the screen runs, or NULL:
     *   {"feeds": [...], "rules": [...], "hidden": [part ids]}
     * feeds: live data written into it or its parts (nocturne_feed.h);
     * rules: when it raises an event, set an option, show, hide or focus
     * an element (compiled to scene triggers); hidden: parts that start
     * hidden, for a rule to show. */
    char *data;
} Piece;

typedef struct Project {
    char name[64];
    int columns, rows, story;
    char background[12];
    double seconds;     /* the length of the timeline: 60 s for a new screen, or its natural loop */
    bool seconds_chosen;        /* the person set the length; otherwise it follows the natural loop */
    /* Commands that run before the pieces, each a JSON object: the screen's
     * own resources (paints, materials, palettes, fonts, images, art...)
     * and values. Compiled in an order where each comes after what it names. */
    char **commands;
    int command_count;
    char *note;         /* what the screen is for and what to look at, or NULL */
    char share[8];      /* may the public Gallery show it: "yes", "no", or "" not answered */
    char share_date[16];        /* when that was answered */
    char feed[32];      /* a Gallery screen's feed (apps/exhibits/<id>/feed.c) that runs with it, or "" */
    Piece pieces[PROJECT_PIECES];
    int count;
} Project;

void project_init(Project *project, const char *name, int columns, int rows, int story);
void project_clear(Project *project);
bool project_copy(Project *to, const Project *from);
/* A new piece on top; its id is the op with the lowest free number. NULL when full. */
Piece *project_add(Project *project, const char *op, const char *fields, int x, int y, int w, int h);
void project_remove(Project *project, int index);
/* Move a piece up (+1) or down (-1) the stack; returns its new index. */
int project_reorder(Project *project, int index, int direction);
int project_find(const Project *project, const char *id);
bool piece_set_fields(Piece *piece, const char *fields);
bool piece_set_motion(Piece *piece, const char *motion);
/* The screen's commands: append (at == count), replace, or remove (command NULL). */
bool project_command_put(Project *project, int at, const char *command);
/* Replace them all with the commands of a JSON array. */
bool project_commands_set(Project *project, const char *array);
/* As a JSON array, in the order they were made; malloc'd. */
char *project_commands_json(const Project *project);
/* The index of the command with this id, or -1. */
int project_command_find(const Project *project, const char *id);

/* Replace a piece's parts with the commands of a JSON array (NULL or "[]": none). */
bool piece_set_parts(Piece *piece, const char *array);
/* The parts as a JSON array; malloc'd. */
char *piece_parts_json(const Piece *piece);
/* Give a piece a new id, renaming its parts and every reference to them. */
void piece_rename(Piece *piece, const char *id);

/* The period after which every looping track and wave of the screen
 * repeats, in seconds: the least common multiple of their periods (to the
 * millisecond). Zero when nothing loops, or when that period is longer
 * than an hour. */
double project_natural_loop(const Project *project);

/* The project file, and its reading. Both produce or need valid JSON. */
char *project_save(const Project *project);
bool project_load(Project *project, const char *json, char *error, size_t capacity);
/* The live data of the screen as nocturne_feed.h reads it: a JSON array. */
char *project_feeds(const Project *project);

/* The compiled scene: the array of commands, and the whole document. */
char *project_steps(const Project *project);
char *project_document(const Project *project);
/* The commands that place one piece: its slot and the element itself. */
char *piece_steps(const Piece *piece);
/* Only the slot, for a cheap update while a piece is dragged. */
char *piece_slot(const Piece *piece);

typedef struct History { char *states[PROJECT_UNDO]; int count, at; } History;
/* Record the project as it stands (after an edit). */
void history_push(History *history, const Project *project);
bool history_undo(History *history, Project *project);
bool history_redo(History *history, Project *project);
void history_clear(History *history);

#endif
