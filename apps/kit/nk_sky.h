#ifndef NOCTURNE_APP_KIT_SKY_H
#define NOCTURNE_APP_KIT_SKY_H

#include "nk.h"

#include <nocturne/backdrop.h>

/* A mounted SDK backdrop: an aurora field in the story's colours and a
 * three-dimensional starfield under a drifting camera. */
typedef struct NkSky NkSky;
NkSky *nk_sky_mount(NtTree *tree, NtNodeId parent, NtNodeId *out);
void nk_sky_free(NkSky *sky);
/* Call once per frame before the tree is published. */
void nk_sky_update(NkSky *sky, NtTimeUs now);
/* Turn the camera (degrees, sprung): moving through an interface moves the sky. */
void nk_sky_turn(NkSky *sky, double yaw_degrees, double pitch_degrees, NtTimeUs now);
/* 0 quiet .. 1 full: dim the sky behind dense content. */
void nk_sky_energy(NkSky *sky, double energy, NtTimeUs now);

#endif
