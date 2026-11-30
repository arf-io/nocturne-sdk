#ifndef NOCTURNE_SKY_INTERNAL_H
#define NOCTURNE_SKY_INTERNAL_H

#include <nocturne/sky.h>

/* A sky built in memory the caller owns (nt_sky_size_ bytes), so a scene
 * element can keep it for one realization. init validates exactly as create
 * does; nt_sky_destroy leaves such a block alone. */
size_t nt_sky_size_(void);
NtResult nt_sky_init_(void *memory, const char *name, const NtSkyOptions *options);

#endif
