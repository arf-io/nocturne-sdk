#ifndef CAMERA_SKY_H
#define CAMERA_SKY_H

#include <nocturne/backdrop.h>
#include <stdio.h>

typedef enum SkyKind { SKY_ENVIRONMENT, SKY_SOURCE, SKY_APPLICATION } SkyKind;

typedef struct SkyOptions {
    SkyKind kind;
    NtCellSize size, viewport;
    NtTimeUs time_us;
    uint32_t seed, background;
    int style;
    NtSamplingMode sampling;
    unsigned stars;
    double star_far;
    NtCameraPose camera, previous;
    double fov, near_depth, far_depth;
    unsigned sky_density;
    double sky_radius, sky_exposure, trail_ms, text_lightness, text_chroma;
    int app_style, app_sampling;
    bool observatory;
} SkyOptions;

typedef struct Sky Sky;

int camera_sky_poses(FILE *in, FILE *out);
int camera_sky_scene(const SkyOptions *options, NtBackdropView *view, Sky **out);
int camera_sky_render(Sky *sky, const NtBackdropView *view, NtFrame *frame);
/* The scene's backdrop layers, for a host that mounts them (nt_backdrop_mount). */
const NtBackdropLayer *camera_sky_layers(const Sky *sky, size_t *count);
void camera_sky_free(Sky *sky);
int camera_sky_style(const char *name);
int camera_sky_app_style(const char *name);

#endif
