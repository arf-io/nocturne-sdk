#ifndef LEVEL_H
#define LEVEL_H

#include <nocturne/component.h>
#include <nocturne/event_rules.h>

/* A vertical level gauge drawn at half-cell resolution, with an optional
 * caption on its last row. A zero-initialized record is the stock gauge:
 * empty, in the stock colours, easing over 300 ms. */
typedef struct LevelOptions {
    double value;          /* 0 to 1 */
    NtRgba ink, empty;     /* the colour at the top of the fill, and behind it; zero alpha is stock */
    NtByteView caption;    /* copied; may be empty */
    NtTimeUs ease_us;      /* how long a change takes under full motion; zero is 300 ms */
} LevelOptions;

/* A user action (a key or a press) emits one typed intent of this kind with
 * the new value as LEVEL_FIELD_VALUE (REAL). A programmatic write of the
 * value property emits nothing. */
enum { LEVEL_INTENT = 0x4c564c31, LEVEL_FIELD_VALUE = 1 };

/* The gauge's state is reachable through the tree as typed properties:
 * NT_PROPERTY_VALUE (REAL, 0 to 1), NT_PROPERTY_FOREGROUND (the ink),
 * NT_PROPERTY_BACKGROUND (the empty colour) and NT_PROPERTY_TEXT (the
 * caption). Invalid options are refused and leave nothing mounted. */
NtResult level_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                     const LevelOptions *options, NtNodeId *out);

#endif
