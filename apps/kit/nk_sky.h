#ifndef NOCTURNE_APP_KIT_SKY_H
#define NOCTURNE_APP_KIT_SKY_H

#include "nk.h"

#include <nocturne/backdrop.h>

/* A mounted SDK backdrop: an aurora field in the story's colours and a
 * three-dimensional volume of twinkling stars under a drifting camera. */
typedef struct NkSky NkSky;
NkSky *nk_sky_mount(NtTree *tree, NtNodeId parent, NtNodeId *out);
void nk_sky_free(NkSky *sky);
/* Call once per frame before the tree is published. */
void nk_sky_update(NkSky *sky, NtTimeUs now);
/* Turn the camera (degrees, sprung): moving through an interface moves the sky. */
void nk_sky_turn(NkSky *sky, double yaw_degrees, double pitch_degrees, NtTimeUs now);
/* Stars that stream through the volume past the camera: the heading they
 * travel along (degrees off the camera's axis: yaw to the right, pitch up),
 * their speed in world units a second, and how long a streak each leaves
 * (zero: none). An oblique heading sends them across the screen at a slant
 * instead of out from its centre. A zero speed stops them. */
void nk_sky_stream(NkSky *sky, double yaw_degrees, double pitch_degrees, double speed, NtTimeUs trail_us);
/* How full the volume is: stars fill a lattice of cells cell_size across
 * (world units, at least 8; 22 when not set) with per_cell stars in each
 * (1 to 8; 2 when not set), out to 95 units from the camera. */
void nk_sky_stars(NkSky *sky, double cell_size, uint32_t per_cell);
/* A haze of deep colours behind the stars, in place of the aurora: the
 * SDK's stock "haze" sky field (<nocturne/sky.h>), carried by the camera's
 * heading and quieted with nk_sky_energy. depth
 * (0..1) is how much of the dark sky the thickest haze covers, thinning to
 * nothing between its clouds, and its colours go once round the hue wheel
 * every turn_seconds. The stars are in clear space in front of it. A zero
 * depth is the aurora again. */
void nk_sky_haze(NkSky *sky, double depth, double turn_seconds);
/* How far the camera wanders as it drifts: 1 is a slight sway, larger
 * values pan, tilt and bank it further, so near stars cross far ones. */
void nk_sky_roam(NkSky *sky, double amount);
/* 0 quiet .. 1 full: dim the sky behind dense content. */
void nk_sky_energy(NkSky *sky, double energy, NtTimeUs now);

#endif
