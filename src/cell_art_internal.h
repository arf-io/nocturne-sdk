#ifndef NOCTURNE_CELL_ART_INTERNAL_H
#define NOCTURNE_CELL_ART_INTERNAL_H

#include <nocturne/cell_art.h>

#include "allocator.h"

struct NtCellArt {
    NtAllocator allocator;
    NtArtCell *cells;
    NtCellSize size;
    size_t count;
};

/* An owned grid whose cells the caller fills before publishing it. */
NtResult nt_cell_art_allocate(const NtAllocator *allocator, NtCellSize size, NtCellArt **out);

#endif
