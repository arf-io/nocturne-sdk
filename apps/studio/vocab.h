/* What the Studio knows about the SDK: read from the scene registry's own
 * help document, so a new op or field shows up without a change here. */
#ifndef NOCTURNE_STUDIO_VOCAB_H
#define NOCTURNE_STUDIO_VOCAB_H

#include <nocturne/scene.h>

typedef enum FieldKind {
    FIELD_NUMBER, FIELD_INTEGER, FIELD_BOOLEAN, FIELD_STRING, FIELD_CHOICE, FIELD_COLOR, FIELD_GLYPH,
    FIELD_OBJECT, FIELD_OTHER
} FieldKind;

typedef struct Field {
    char name[40], help[128];
    FieldKind kind;
    bool list, bounded;
    double minimum, maximum;
    char choices[20][28];
    int choice_count;
    struct Field *fields;
    int field_count;
} Field;

typedef struct Op {
    char name[32], help[160];
    bool element;
    Field *fields;
    int field_count;
} Op;

bool vocab_load(NtScene *scene);
void vocab_free(void);
const Op *vocab_op(const char *name);
int vocab_count(void);
const Op *vocab_at(int index);
/* The field at a dotted path under an op, or NULL. */
const Field *vocab_field(const Op *op, const char *path);

/* What the shelf offers: an op with a look worth starting from. Colours in
 * `fields` and `commands` are written as story tokens ($ink, $deep, $raised,
 * $line, $faint, $dim, $text, $bright, $a..$e, $good, $warn, $bad) and
 * resolved when the piece is placed. `$id` in commands and fields is the
 * new piece's id, for the resources a piece brings with it. */
typedef struct Starter {
    const char *group, *label, *op, *mark, *hint;
    int w, h;
    const char *fields, *commands;
} Starter;

int starter_count(void);
const Starter *starter_at(int index);
/* Replace story tokens and $id; malloc'd. */
char *starter_resolve(const char *text, int story, const char *id);

#endif
