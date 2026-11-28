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
#include <nocturne/deposit.h>
#include <nocturne/particle.h>

#include <math.h>
#include <stdio.h>
#include <stdint.h>

#define PI 3.14159265358979323846

/* The catalogue study scene: a pinhole camera over the cell grid, the
 * emitter's world position and the clock. */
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
    const char *particles;      /* Simulated identities: write particle states here. */
    uint32_t scene_seed;        /* The scene's seed: stars and emitter seeds. */
    uint32_t background;        /* The environment's solid color. */
    unsigned stars;             /* Default starfield density; zero hides it. */
    double star_far;            /* Starfield radius in world units; zero is 150. */
    double life_min_ms, life_max_ms;   /* Simulated identities: lifetime override when nonzero. */
    NtLayerRaster *raster;      /* The scene's samples: environment and simulated weather. */
    int env_style;              /* 0 solid, 1 linear, 2 plasma, 3 wave, 4 caustic, 5 contours. */
    const char *status_text;    /* A horizontal status message on the bottom row, or NULL. */
    double prompt_alpha;        /* The prompt band's fill; zero is 0.22. */
    const char *draft;          /* Text drafted into the prompt, or NULL. */
    struct { int32_t x, y; const char *text; uint32_t color; } labels[4];   /* Text widgets. */
    int label_count;
    /* Simulated identities: at reemit_us, release reemit_count particles
     * of floor tile reemit_tile at reemit_velocity (the old aggregate-reemit). */
    NtTimeUs reemit_us;
    uint32_t reemit_tile, reemit_count;
    double reemit_velocity[3];
} Scene;

/* Fragment owners in the scene raster, as the original tagged them. */
enum { STAR_OWNER = 0x10000000u, PARTICLE_OWNER = 0x20000000u, DEPOSIT_OWNER = 0x30000000u, TILE_OWNER = 3 };
NtResult environment_draw(const Scene *scene, NtLayerRaster *raster);
NtResult chrome_compose(const Scene *scene, const NtCellLayer *layer, NtTree **tree, NtEditor **editor);
/* Simulated identities draw their samples before the cells are resolved. */
NtResult volume_samples(const Scene *scene, int profile);
NtResult electrical_samples(const Scene *scene, int profile);
void electrical_commands(int profile, FILE *out);
/* An electrical arc (electrical.c): a tree of points (the root's parent
 * -1, every other's an earlier point) whose leader grows at speed from
 * start_us + delay_us, holds, fades and repeats every period_us when
 * nonzero; jitter, alpha, flicker, the source seed and the ink as data. */
typedef struct ElectricalPoint { double position[3]; int parent; } ElectricalPoint;
typedef struct ElectricalArc {
    uint32_t id, count;
    ElectricalPoint points[32];
    double speed, jitter, alpha, flicker;
    uint64_t delay_us, hold_us, fade_us, period_us;
    uint32_t seed;               /* The scenes' table: zero derives it from the scene seed and id. */
    uint32_t color;
    NtTimeUs start_us;
} ElectricalArc;
NtResult electrical_arc_draw(const Scene *scene, const NtLayerCamera *view, const ElectricalArc *arc);
/* The scene camera over the raster's samples (table-sine basis). */
NtLayerCamera scene_layer_view(const Scene *scene);

/* Which trigonometry builds the camera basis: the table sine of the
 * ordinary renderer, or the series sine of the original source painters. */
typedef enum Trig { TRIG_TABLE, TRIG_SERIES } Trig;

/* Project a world point to 2 x 4 sample coordinates and depth. */
bool scene_project(const Scene *scene, Trig trig, const double world[3], double out[3]);
/* The emitter's projected cell position (samples x 0.5, 0.25). */
bool scene_anchor(const Scene *scene, double out[2]);

static inline NtRgba rgb(uint32_t v)
{
    return (NtRgba){(uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v, 255};
}
static inline double clamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }

/* The original painters' wheel of 360 inks: the original bytes (table) or
 * the SDK's OKLCH conversion (--wheel sdk). */
typedef enum WheelSource { WHEEL_TABLE, WHEEL_SDK } WheelSource;
extern WheelSource wheel_source;
NtPaletteView ink_palette(void);
NtRgba ink_at(double hue);

/* The original source painters draw an 80 x 44 local tile centred on
 * (40, 22) and place it with its centre on an anchor: backgrounds at 0.7
 * and glyphs at 0.95 of weight. */
enum { TILE_COLUMNS = 80, TILE_ROWS = 44 };
NtResult tile_create(NtCellLayer **out);
NtResult tile_composite(NtCellLayer *screen, const NtCellLayer *tile, double x, double y, double weight);
/* An emitter configured for one event: count particles, all born at
 * start_ms, living life_ms. */
NtParticleEmitterOptions event_emitter(uint32_t count, double start_ms, double life_ms,
                                       const NtParticleProgram *program);

/* Cells x in [left, right) and y in [top, bottom) for integral left, top. */
NtCellRect cells_between(double left, double right, double top, double bottom);

/* An identity paints onto the screen layer at scene->now. */
typedef NtResult (*IdentityPaint)(const Scene *scene, int profile, NtCellLayer *screen);
typedef NtResult (*IdentitySamples)(const Scene *scene, int profile);
typedef void (*IdentitySetup)(Scene *scene);
typedef struct Identity {
    const char *name;
    IdentityPaint paint;       /* Cells, after the samples resolve; may be NULL. */
    int profile;
    double emitter[3];
    double orientation[3];
    IdentitySamples samples;   /* Samples of the scene raster; may be NULL. */
    IdentitySetup setup;       /* Scene other than the catalogue study; may be NULL. */
} Identity;

/* An environment style of render.c background (1 linear .. 5 contours). */
NtBackdropField environment_style(int style, uint32_t background);
/* The visible floor guide at height h, alpha and sampling. */
NtResult floor_draw(NtLayerRaster *raster, const NtLayerCamera *view, double h, double alpha, NtSamplingMode sampling);

/* An old surface field (fields.c): born at at_us, centred at x, y cells
 * drifting at vx, vy cells a second, optionally clipped to a declared
 * surface; the curve's controls; optics 1..4 (an algorithm's source
 * optics, or 0) and paint (drawn by the source painters on cells instead of
 * mixed into the samples). */
typedef struct SurfaceField {
    double x, y, width, speed, strength;
    NtTimeUs at_us, life_us;
    int algorithm, optics, falloff;
    bool paint, continuous, surface;
    double frequency, phase, interference, vx, vy;
    double surface_x, surface_y, surface_width, surface_height;
    uint32_t id, seed, rings;
} SurfaceField;
bool surface_field_live(const Scene *scene, const SurfaceField *field);
void surface_field_center(const Scene *scene, const SurfaceField *field, double *x, double *y);
bool surface_field_contains(const SurfaceField *field, double x, double y);
/* render.c background(): a live field without source paint, mixed into the raster's samples. */
NtResult surface_field_blend(const Scene *scene, const SurfaceField *field);
/* source_field_paint.c: a live field with source paint, on the screen's cells. */
NtResult surface_field_paint(const Scene *scene, const SurfaceField *field, NtCellLayer *screen);

void atlas_floor_setup(Scene *scene);
NtResult atlas_floor_samples(const Scene *scene, int profile);
void atlas_field_setup(Scene *scene);
void atlas_emitter_setup(Scene *scene);
NtResult atlas_emitter_samples(const Scene *scene, int profile);
NtResult atlas_field_samples(const Scene *scene, int profile);

NtResult kinetic_paint(const Scene *scene, int profile, NtCellLayer *screen);
NtResult atelier_paint(const Scene *scene, int profile, NtCellLayer *screen);
NtResult observatory_paint(const Scene *scene, int profile, NtCellLayer *screen);
NtResult corona_paint(const Scene *scene, int profile, NtCellLayer *screen);
NtResult world_paint(const Scene *scene, int profile, NtCellLayer *screen);
NtResult thermal_paint(const Scene *scene, int profile, NtCellLayer *screen);
NtResult studio_paint(const Scene *scene, int profile, NtCellLayer *screen);
NtResult field_paint(const Scene *scene, int profile, NtCellLayer *screen);
NtResult volume_simulate(const Scene *scene, int profile, NtParticleEmitter **out);
int volume_dump(const NtParticleEmitter *emitter, const char *path);
/* The floor's merged deposit tiles: two half-block triangles per cell. */
NtResult volume_tiles(const Scene *scene, const NtParticleEmitter *emitter);
/* The floor store of the last volume_simulate. */
NtDeposits *volume_deposits(void);
/* Material 1 of the autumn recipe for particle id at a time. */
uint32_t autumn_color(uint64_t id, NtTimeUs now);

#endif
