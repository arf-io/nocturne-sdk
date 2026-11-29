/* A Studio project: pieces placed on a canvas of cells, saved as
 * `nocturne.project.v2` JSON and compiled to a scene document. */
#ifndef NOCTURNE_STUDIO_PROJECT_H
#define NOCTURNE_STUDIO_PROJECT_H

#include <stdbool.h>
#include <stddef.h>

enum { PROJECT_PIECES = 256, PROJECT_UNDO = 128 };

/* One element of the scene vocabulary at a place on the canvas. */
typedef struct Piece {
    char id[48], op[32];
    int x, y, w, h;
    char *fields;       /* the op's fields: a JSON object, expressions included */
    char *motion;       /* optional {"x"|"y"|"width"|"height": {"track": ...}}: geometry that moves */
} Piece;

typedef struct Project {
    char name[64];
    int columns, rows, story;
    char background[12];
    double seconds;     /* the length of the timeline loop */
    char *commands;     /* a JSON array of commands that run before the pieces (resources, values) */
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

/* The project file, and its reading. Both produce or need valid JSON. */
char *project_save(const Project *project);
bool project_load(Project *project, const char *json, char *error, size_t capacity);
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
