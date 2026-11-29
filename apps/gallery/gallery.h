#ifndef NOCTURNE_GALLERY_H
#define NOCTURNE_GALLERY_H

#include "exhibit.h"
#include "nk.h"
#include "nk_sky.h"

enum { GALLERY_MAX_EXHIBITS = 32 };

typedef struct Gallery {
    NtTree *tree;
    NtNodeId hall;
    NkSky *sky;
    NtTimeUs now;
    NtCellSize size;
    void *hall_state;
    Exhibit exhibits[GALLERY_MAX_EXHIBITS];
    size_t count;
} Gallery;

bool hall_mount(Gallery *gallery, NtNodeId parent);
void hall_update(Gallery *gallery, NtTimeUs now, NtCellSize size);
/* Walk to an exhibit and optionally step into it. */
void hall_goto(Gallery *gallery, int index, bool inside, NtTimeUs now);

#endif
