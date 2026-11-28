/* Shared scene description of the surface, flow and float example. A scene
 * is an NtSimulationOptions record of the SDK's simulation view, built from
 * data; what is the original engine's art here is formulas: the weather
 * painters (weather.c), the wave trigonometry, the degree table, the random
 * draw and the colours (surfaces.c, color.c), and the screen around the
 * scene (chrome.c). */
#ifndef SURFACE_FLOW_FLOAT_SCENE_H
#define SURFACE_FLOW_FLOAT_SCENE_H

#include <nocturne/simulation_view.h>
#include <nocturne/spatial_ribbon.h>

#include <stdbool.h>
#include <stdint.h>

#define RGB(v) ((NtRgba){(uint8_t)((v) >> 16), (uint8_t)((v) >> 8), (uint8_t)(v), 255})
#define TRY(call) do { const NtResult status_ = (call); if (status_ != NT_RESULT_OK) return status_; } while (0)

enum { MAX_TRIANGLES = 256, MAX_BODIES = 8, MAX_SURFACES = 8, MAX_EMITTERS = 8, MAX_EVENTS = 16 };

/* Weather algorithms of the original effects: how a particle is drawn. */
enum { LEAF = 0, RAIN = 1, SNOW = 2, CINDER = 3, BURST = 4, NOVA = 5, ARC = 6 };

/* An original weather emitter: the simulation view's emitter and the
 * original's look of its particles. Bursts and novas leave along a
 * topology (0 sphere, 1 ring, 2 fountain, 3 eight spokes, 4 lifted dome,
 * 5 golden-angle shell; profile 1 or 2 the shells of ejecta and pressure)
 * at a speed by radius; arcs stand still and branch toward a point within
 * twice radius. A burst glitters, glows from its emitter for core_us and
 * leaves a residual streak. orientation turns births about the emitter
 * (degrees, x then y then z). Particles nearer the camera than near or
 * farther than far (zero: no limit) are not drawn, and fade over far_fade
 * before far. */
typedef struct Emitter {
    NtSimEmitter sim;
    int algorithm;
    NtVec3 tumble;
    double surface_alpha, vein, curl, back_tint;
    bool two_sided;
    uint32_t colliders[MAX_SURFACES];
    int topology, profile;
    NtVec3 orientation;
    double near_distance, far_distance, far_fade;
    NtTimeUs core_us, residual_us;
    double glitter_hz, glitter_depth, core_alpha, residual_alpha;
    struct {
        const NtSimulation *simulation;
        const NtLayerRaster *raster;
        uint64_t step;
        uint32_t slot;
        double core, ending;
    } best;                         /* The frame's brightest burst. */
} Emitter;

/* Chrome rows and the node label of the original screen. */
typedef struct Chrome {
    bool header, prompt;
    const char *status;
    uint32_t status_color;          /* Material 2's ink. */
    /* A labelled node travelling a closed path. */
    const char *node_label;
    uint32_t node_color;
    NtVec3 path[8];
    size_t path_count;
    double path_speed;
} Chrome;

typedef struct Scene {
    const char *name;
    uint32_t width, height;
    NtSimulationOptions sim;
    NtSimTriangle triangles[MAX_TRIANGLES];
    NtSimSurface surfaces[MAX_SURFACES];
    NtAngularWave waves[MAX_SURFACES][4];
    NtSimThickness thickness[MAX_SURFACES];
    NtSimSectionChange changes[MAX_SURFACES][MAX_EVENTS];
    NtSimFlow flows[1];
    NtFlowStage stages[NT_FLOW_MAX_STAGES];
    NtSimRate rates[MAX_EVENTS];
    NtSimSink sinks[MAX_SURFACES];
    NtSimBody bodies[MAX_BODIES];
    Emitter emitters[MAX_EMITTERS];
    NtSimEmitter emitter_list[MAX_EMITTERS];
    Chrome chrome;
    bool study;                     /* A study of the old floor and emitters: its floor state is dumped. */
} Scene;

/* main.c: the scenes, and a material's ink at rest (l, c, hue in degrees). */
uint32_t material_color(double l, double c, double h);
NtResult build_scene(Scene *s, const char *name, uint32_t width, uint32_t height);
/* The view options of a built scene, its arrays pointing into s. */
void scene_options(Scene *s, NtSimulationViewOptions *out);

/* weather.c: the original weather painters. */
void weather_attach(Emitter *look, NtSimEmitter *emitter);
/* Post-particle painter for burst cores. */
NtResult weather_cores(void *user, const NtSimulation *simulation, NtLayerRaster *raster, const NtLayerCamera *camera, NtTimeUs now);

/* surfaces.c: the original's numerics. */
extern const NtMath original_math;    /* The wave trigonometry (radians) and Newton square root. */
extern const NtMath table_math;       /* The degree table and Newton square root. */
extern const NtParticleRandom original_random;
double original_draw(uint32_t seed, uint32_t index, uint32_t salt);
uint32_t mix_rgb(uint32_t a, uint32_t b, double t);

/* color.c: the original OKLab-to-sRGB conversion. */
uint32_t lab_color(double l, double a, double b);
uint32_t oklch_color(double l, double c, double hue_degrees);

/* chrome.c: the whole screen, the simulation view under the chrome. */
typedef NtResult (*FrameUse)(const NtFrame *frame, const NtSimulation *simulation, void *user);
NtResult screen_frame(Scene *s, NtTimeUs now, FrameUse use, void *user);

#endif
