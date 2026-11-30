#ifndef WEATHER_CATALOG_SCENE_H
#define WEATHER_CATALOG_SCENE_H

#include <nocturne/cell_layer.h>
#include <nocturne/field.h>
#include <nocturne/shade.h>
#include <nocturne/backdrop.h>
#include <nocturne/layer_raster.h>
#include <nocturne/editor.h>
#include <nocturne/component.h>
#include <nocturne/numeric.h>
#include <nocturne/weather.h>

#include <math.h>
#include <stdio.h>
#include <stdint.h>

#define PI 3.14159265358979323846

/* The catalogue study scene: a pinhole camera over the cell grid, the
 * emitter's world position and the clock. The weather itself is the SDK's
 * (<nocturne/weather.h>); this is the composition it is drawn in. */
typedef struct Camera {
    double position[3], yaw, pitch, roll, fov, near, far;
    bool orthographic;
    double span;                /* Orthographic: world units across the screen. */
} Camera;

typedef struct Scene {
    NtCellSize size;
    int32_t viewport_rows;      /* Rows above the status and prompt lines. */
    Camera camera;
    double emitter[3];
    double orientation[3];      /* Authored birth orientation, degrees. */
    NtTimeUs now;
    uint32_t seed;              /* Replaces the identity's seed when seeded. */
    bool seeded;
    const char *particles;      /* Stepped identities: write particle states here. */
    uint32_t scene_seed;        /* The scene's seed: stars and emitter seeds. */
    uint32_t background;        /* The environment's solid color. */
    unsigned stars;             /* Default starfield density; zero hides it. */
    double star_far;            /* Starfield radius in world units; zero is 150. */
    double life_min_ms, life_max_ms;   /* Stepped identities: lifetime override when nonzero. */
    NtLayerRaster *raster;      /* The scene's samples: environment and stepped weather. */
    int env_style;              /* The sky field (<nocturne/sky.h>): 0 solid, 1 linear, 2 plasma, 3 wave, 4 caustic, 5 contours. */
    const char *status_text;    /* A horizontal status message on the bottom row, or NULL. */
    double prompt_alpha;        /* The prompt band's fill; zero is 0.22. */
    const char *draft;          /* Text drafted into the prompt, or NULL. */
    struct { int32_t x, y; const char *text; uint32_t color; } labels[4];   /* Text widgets. */
    int label_count;
    /* Stepped identities: at reemit_us, release reemit_count particles
     * of floor tile reemit_tile at reemit_velocity (the aggregate-reemit op). */
    NtTimeUs reemit_us;
    uint32_t reemit_tile, reemit_count;
    double reemit_velocity[3];
    const NtRgba *inks;         /* The weather's 360 inks, or NULL for the SDK's. */
} Scene;

/* Fragment owners in the scene raster. */
enum { STAR_OWNER = 0x10000000u, PARTICLE_OWNER = 0x20000000u, DEPOSIT_OWNER = 0x30000000u, TILE_OWNER = 3 };
NtResult environment_draw(const Scene *scene, NtLayerRaster *raster);
NtResult chrome_compose(const Scene *scene, const NtCellLayer *layer, NtTree **tree, NtEditor **editor);

/* The scene as the SDK's weather view and frame, and its camera. */
NtWeatherCamera scene_weather_camera(const Scene *scene);
NtWeatherView scene_view(const Scene *scene);
NtLayerViewFrame scene_frame(const Scene *scene);
NtLayerCamera scene_layer_view(const Scene *scene);
/* Project a world point to 2 x 4 sample coordinates and depth (table sine). */
bool scene_project(const Scene *scene, const double world[3], double out[3]);
/* The scene's options for a weather: its camera and viewport, and the
 * seed, lifetime, re-emission and inks it sets where the weather takes them. */
NtWeatherOptions scene_weather_options(const Scene *scene, const char *weather);

/* The painters' wheel of 360 inks: the SDK's (table) or nt_color_to_rgba's
 * OKLCH conversion (--wheel sdk). */
typedef enum WheelSource { WHEEL_TABLE, WHEEL_SDK } WheelSource;
extern WheelSource wheel_source;
const NtRgba *scene_inks(void);

static inline NtRgba rgb(uint32_t v)
{
    return (NtRgba){(uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v, 255};
}

/* Electrical studies (electrical.c): each a scene of SDK arcs. */
NtResult electrical_samples(const Scene *scene, int profile);
void electrical_commands(int profile, FILE *out);

/* The visible floor guide at height h, alpha and sampling. */
NtResult floor_draw(NtLayerRaster *raster, const NtLayerCamera *view, double h, double alpha, NtSamplingMode sampling);

void atlas_floor_setup(Scene *scene);
NtResult atlas_floor_samples(const Scene *scene, int profile);
void atlas_field_setup(Scene *scene);
void atlas_emitter_setup(Scene *scene);
NtResult atlas_emitter_samples(const Scene *scene, int profile);
NtResult atlas_field_samples(const Scene *scene, int profile);

/* A stepped weather's particle states as "serial phase x y z vx vy vz born
 * life" lines, positions and velocities in 1/65536 units. */
int volume_dump(const NtParticleEmitter *emitter, const char *path);

#endif
