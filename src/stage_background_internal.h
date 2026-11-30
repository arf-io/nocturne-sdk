#ifndef NOCTURNE_STAGE_BACKGROUND_INTERNAL_H
#define NOCTURNE_STAGE_BACKGROUND_INTERNAL_H

#include <nocturne/stage_background.h>

/* A stage built in memory the caller owns (nt_stage_size_ bytes), so a
 * scene element can keep it for one realization. init validates exactly as
 * create does; nt_stage_destroy leaves such a block alone. */
size_t nt_stage_size_(void);
NtResult nt_stage_init_(void *memory, const NtStageBackground *background);

#endif
