#ifndef NOCTURNE_SIMULATION_VIEW_H
#define NOCTURNE_SIMULATION_VIEW_H

#include <nocturne/backdrop.h>
#include <nocturne/component.h>
#include <nocturne/deposit.h>
#include <nocturne/layer_raster.h>
#include <nocturne/particle.h>
#include <nocturne/simulation.h>

#ifdef __cplusplus
extern "C" {
#endif

/* A surface simulation scene as one object: a mesh of plain and named
 * surfaces (wetness, heat and foam response, waves, water cells, deposit
 * rules), flows with stages, rate histories, surfaces that follow them,
 * water volumes (thickness), sinks and sprays, floating spheres and hulls,
 * weather emitters with colliders and endings, the floor, one deposit
 * store and a camera. It steps at a fixed rate (stock 120 per second) in
 * a fixed order, and draws into an NtLayerRaster in this order: environment, floor, mesh, bodies, particles, deposits,
 * tiles. NtSimulation is the object; nt_simulation_view_mount makes it a
 * tree node that steps on the tree's clock and paints its raster.
 *
 * Everything is data in NtSimulationOptions; zero is stock throughout,
 * where stock means off or none for physical coefficients (a zero record
 * is an inert, empty scene) and the documented value where zero would be
 * degenerate. Formulas are callbacks: the degree and wave math, the random
 * draw, and painters for surfaces, bodies, the floor, particles, deposits
 * and tiles, each with a stock the caller can call itself.
 *
 * One step k (time k * 1e6 / rate microseconds) runs, in order:
 *   1. a change made with nt_simulation_set_at for an earlier time;
 *   2. each surface's wetness and heat decay (nt_surface_response_step),
 *      and the floor's wetness;
 *   3. births, in emitter slot order then ordinal, into the lowest free
 *      particle slots; an emitter whose emission ended with an ending
 *      starts stopping;
 *   4. particles in slot order: expiry by life or ending tail, then
 *      gravity, drag toward the gusting wind, flutter, thermal lift and the
 *      ending's force, the move, and contacts (nt_particle_sweep against
 *      the emitter's surfaces, or the floor plane), each contact wetting,
 *      heating, foaming, filling a water cell, splashing, depositing or
 *      bouncing by the emitter's and the surface's rules; positions and
 *      velocities are then held in 1 / quantum units;
 *   5. deposits whose retention ran out, then wind re-lifting each fourth
 *      ... (step % 24 == slot % 24) deposit whose tangential wind exceeds
 *      its receiver's reentrain_speed back into the air;
 *   6. bodies float on their surface's lifted facets;
 *   7. foam is sourced by curvature and decays, then drifts with each
 *      surface's current.
 * Emitters keep the lowest free slot they were given; a definition is
 * matched to the running state by id. */

enum {
    NT_SIM_MAX_SURFACES = 255, NT_SIM_MAX_TRIANGLES = 4096, NT_SIM_MAX_EMITTERS = 32, NT_SIM_MAX_BODIES = 64,
    NT_SIM_MAX_FLOWS = 8, NT_SIM_MAX_RATES = 128, NT_SIM_MAX_SINKS = 64, NT_SIM_MAX_CHANGES = 64,
    NT_SIM_MAX_COLLIDERS = 64, NT_SIM_MAX_PARTICLES = 8192
};

typedef struct NtSimulation NtSimulation;

/* One mesh triangle. Surface zero is plain mesh: drawn, never collided. */
typedef struct NtSimTriangle {
    NtVec3 vertices[3];
    NtRgba color;                  /* Alpha is ignored. */
    double alpha;
    uint32_t surface;
} NtSimTriangle;

/* A named surface, 1 to NT_SIM_MAX_SURFACES. hidden surfaces are not drawn
 * and passive ones are not collided with. Contacts use restitution,
 * friction and settle_speed (a SETTLE contact slower than settle_speed + 1
 * deposits). Deposits on it follow deposits, and wind lifts them again
 * above reentrain_speed (zero: never). Waves lift its vertices (in
 * wave_math). foam sources and decays foam per triangle, drifting by
 * current; water keeps a water cell per triangle. A nonzero flow makes its
 * alpha follow that flow's stage flow_stage outlet rate over
 * reference_flux, clamped to 0..1. */
typedef struct NtSimSurface {
    uint32_t id;
    bool hidden, passive;
    NtSurfaceResponseOptions response;
    double darkening, heat_strength;
    NtRgba heat_color;
    double restitution, friction, settle_speed, reentrain_speed;
    NtDepositRules deposits;
    const NtAngularWave *waves;
    size_t wave_count;
    bool foam;
    NtFoamOptions foam_options;
    NtRgba foam_color;
    NtPoint current;
    bool water;
    NtWaterCellOptions water_options;
    uint32_t flow, flow_stage;
    double reference_flux;
} NtSimSurface;

/* A water volume over a surface bound to a flow (nt_flow_prism): its
 * triangles become the prism's bottoms in place and the tops and walls
 * follow the mesh, in thickness order; depth follows the stage's outlet
 * rate through the section. A change sets width and speed (zero keeps
 * either) from at_us. */
typedef struct NtSimSectionChange { NtTimeUs at_us; double width, speed; } NtSimSectionChange;
typedef struct NtSimThickness {
    uint32_t surface;
    NtFlowSection section;
    NtVec3 direction;
    const NtSimSectionChange *changes;
    size_t change_count;
} NtSimThickness;

/* A flow: stages and a rate history, each rate holding from at_us until
 * the next (ascending). */
typedef struct NtSimRate { NtTimeUs at_us; double rate; } NtSimRate;
typedef struct NtSimFlow {
    uint32_t id;
    const NtFlowStage *stages;
    size_t stage_count;
    const NtSimRate *rates;
    size_t rate_count;
    NtFlowMethod method;
    uint32_t series_terms;
    double scaling_norm;
} NtSimFlow;

/* A sink takes fraction of a flow's last outlet onto a surface from
 * created_us: received and stored volumes count from then; stored water
 * evaporates through a reservoir of evaporation_us (zero: none). Its
 * wetness, stored / capacity, darkens the surface. */
typedef struct NtSimSink {
    uint32_t surface, flow;
    double fraction, capacity;
    NtTimeUs evaporation_us, created_us;
} NtSimSink;

/* A convex hull body (nt_hull_create geometry, body space): principal
 * inertia (above zero on every axis), center of mass, orientation
 * quaternion (x, y, z, w; zero is identity) and local angular velocity. */
typedef struct NtSimHull {
    const NtVec3 *vertices;
    size_t vertex_count;
    const NtHullTriangle *triangles;
    size_t triangle_count;
    NtVec3 inertia, center_of_mass;
    double orientation[4];
    NtVec3 angular_velocity;
} NtSimHull;

/* A floating body on a surface's water: a sphere (nt_float_sphere_step)
 * or, with a hull, a rigid hull immersed in the lifted facets. position
 * and velocity are where it starts; giving a running body other ones
 * places it again, other fields keep its motion. */
typedef struct NtSimBody {
    uint32_t id, surface;
    NtFloatSphereOptions sphere;
    NtVec3 position, velocity;
    NtRgba color;
    bool hidden;
    const NtSimHull *hull;
} NtSimBody;

typedef enum NtSimShape {
    NT_SIM_SHAPE_BOX, NT_SIM_SHAPE_POINT, NT_SIM_SHAPE_SPHERE, NT_SIM_SHAPE_DISC, NT_SIM_SHAPE_LINE,
    NT_SIM_SHAPE_ELLIPSOID         /* Uniform in the volume: radius by bisected cube root. */
} NtSimShape;
/* What a contact does. SETTLE deposits a slow (or over a second old)
 * particle and bounces the rest; REST deposits any; SPLASH stops it as a
 * ring for splash_steps. Without deposit every contact but SPLASH bounces. */
typedef enum NtSimContact { NT_SIM_CONTACT_SETTLE, NT_SIM_CONTACT_REST, NT_SIM_CONTACT_SPLASH } NtSimContact;
/* How an emitter ends once its emission is over (or at stop_us), over
 * tail_us: DRAIN lets particles live out; the others end every particle at
 * the tail, SETTLE pulling it down, DISSOLVE fading it, GUST blowing it
 * away, QUENCH cooling it (THERMAL emitters), DISPERSE scattering it for
 * half a second. */
typedef enum NtSimEnding {
    NT_SIM_ENDING_DRAIN, NT_SIM_ENDING_SETTLE, NT_SIM_ENDING_DISSOLVE, NT_SIM_ENDING_GUST, NT_SIM_ENDING_QUENCH,
    NT_SIM_ENDING_DISPERSE
} NtSimEnding;
enum { NT_SIM_FLUTTER = 1, NT_SIM_THERMAL = 2 };
enum { NT_SIM_FALLING = 1, NT_SIM_SPLASH = 2 };

typedef struct NtSimParticleDraw NtSimParticleDraw;
typedef struct NtSimDepositDraw NtSimDepositDraw;

/* A weather emitter.
 *   schedule  count births per cycle spread over running_us (with jitter a
 *             seeded offset within each interval), cycles (zero: 1)
 *             gap_us apart, from start_us; or rate births a second over
 *             running_us (zero: unbounded); or, with spray_flow, whole
 *             droplets of spray_fraction of the flow's delivered volume
 *             since spray_us over particle_volume.
 *   spawn     life between life_min_us and life_max_us, size, angle, a
 *             leaf shape by shape_weights (zero: the first), position by
 *             shape within extent around position, velocity plus spread.
 *   motion    gravity, drag toward wind plus wind_variation gusting over
 *             wind_scale units and wind_period seconds (zero: 12 and 6);
 *             FLUTTER adds flutter and lift at flutter_hz, THERMAL a lift
 *             of heat within radius of position and a cooling particle.
 *   contact   collision with the colliders (surface ids), or with none
 *             listed the floor when floor is set; wets and heats the
 *             surface struck; then contact and deposit.
 *   ending    ending over tail_us (zero: 3 s); stop_us stops it early.
 *   look      alpha, birth and death fades, trail, color, sampling
 *             (HYBRID: braille), splash_steps (zero: 72), and paint
 *             painters with user (NULL: the stock ones). */
typedef struct NtSimEmitter {
    uint32_t id, seed;
    NtSimShape shape;
    uint32_t count, cycles;
    double rate;
    bool jitter;
    NtTimeUs start_us, running_us, gap_us, life_min_us, life_max_us;
    NtVec3 position, extent, velocity, spread, gravity, wind, wind_variation, shape_weights;
    double drag, size_min, size_max, wind_scale, wind_period;
    uint32_t motion;
    double flutter_hz, flutter, lift, heat, radius;
    bool collision, floor, wets, heats, deposit;
    const uint32_t *colliders;
    size_t collider_count;
    NtSimContact contact;
    uint32_t splash_steps;
    NtSimEnding ending;
    NtTimeUs tail_us, stop_us;
    uint32_t spray_flow;
    double spray_fraction, particle_volume;
    NtTimeUs spray_us;
    double alpha;
    NtTimeUs birth_fade_us, death_fade_us, trail_us;
    NtRgba color;
    NtSamplingMode sampling;
    NtResult (*paint)(void *user, const NtSimParticleDraw *draw);
    NtResult (*paint_deposit)(void *user, const NtSimDepositDraw *draw);
    /* The particle program after the stock one (NULL: none). spawned
     * adjusts a new particle; moved adjusts one after its step's motion and
     * contacts, before it is held to the quantum (clearing *alive ends it);
     * contacted adjusts the response the stock rule gave a contact. A
     * state's user word and phase belong to the view. */
    NtResult (*spawned)(void *user, const struct NtSimEmitter *emitter, NtParticleState *state);
    NtResult (*moved)(void *user, const struct NtSimEmitter *emitter, NtParticleState *state, bool *alive);
    NtResult (*contacted)(void *user, const struct NtSimEmitter *emitter, const NtSurfaceHit *hit, const NtParticleState *state,
                          NtContactResponse *response);
    void *user;
    /* After spawned, with the birth's ordinal within this emitter (the
     * index its spawn draws and its seed are keyed by). */
    NtResult (*born)(void *user, const struct NtSimEmitter *emitter, uint64_t ordinal, NtParticleState *state);
} NtSimEmitter;

/* The floor plane: collides when enabled (for emitters with floor and no
 * colliders), drawn when visible as lines every 5 units over +-50 at
 * alpha and a matte at alpha * 0.18. A splash on it adds size *
 * wetness_gain to its wetness, which evaporates per second. Deposits on
 * it are surface 0 and tile by cell_size cells (zero: 3). */
typedef struct NtSimFloor {
    bool enabled, visible;
    double height, restitution, friction, settle_speed, reentrain_speed, cell_size, alpha, evaporation, wetness_gain;
    NtDepositRules deposits;
    NtSamplingMode sampling;       /* HYBRID: half blocks. */
    NtRgba line_color, matte_color;
} NtSimFloor;

/* The view: yaw, pitch, roll and fov in degrees through math; orthographic
 * with span world units across (zero: perspective). The projection is made
 * for a viewport of columns by rows (zero: the raster's), centered on its
 * top-left area. Zero fov selects 60, near and far 0.15 and 500. */
typedef struct NtSimCamera {
    NtVec3 position;
    double yaw, pitch, roll, fov, span;
    bool orthographic;
    uint32_t columns, rows;
    double near_plane, far_plane;
} NtSimCamera;

/* A live particle. id is the birth's global ordinal plus one; emitter is
 * the emitter's id, seed the particle's own seed and shape its leaf shape. */
typedef struct NtSimParticle {
    uint64_t id;
    uint32_t slot, emitter, phase, born_step, life_steps, seed, shape;
    NtVec3 position, velocity;
    double size, angle, heat;
    bool contact;
    NtVec3 contact_normal;         /* The last surface struck. */
} NtSimParticle;

/* What a painter sees. tag is the owner the stock painter draws with (detail,
 * priority 2, the emitter's sampling); fade has the alpha, the birth and
 * death fades and the ending's applied; ending is set once the emitter
 * has begun its ending. */
struct NtSimParticleDraw {
    NtLayerRaster *raster;
    const NtLayerCamera *camera;
    const NtSimulation *simulation;
    const NtSimEmitter *emitter;
    const NtSimParticle *particle;
    uint64_t step;
    NtTimeUs now;
    double age, life, fade;
    bool ending;
    NtLayerTag tag;
    NtTimeUs stop_us;              /* When the ending began, once ending is set. */
};
/* A deposit, or a tile when tile is set; fade is the receiver's retention
 * fade, and for a deposit already times 0.7. emitter is NULL when the
 * depositing emitter is gone; particle is the deposit's particle (a tile's
 * first) as it settled. */
struct NtSimDepositDraw {
    NtLayerRaster *raster;
    const NtLayerCamera *camera;
    const NtSimulation *simulation;
    const NtSimEmitter *emitter;
    const NtSimParticle *particle;
    const NtDeposit *deposit;
    const NtDepositTile *tile;
    size_t slot;
    NtTimeUs now;
    double fade;
    NtLayerTag tag;
};
/* A mesh triangle about to be drawn: the surface's state and the inputs of
 * the stock shade. ink arrives with the triangle's color and alpha times
 * flow_alpha and its tag; the stock shade mixes the color toward black by
 * wetness * darkening, toward heat_color by heat * heat_strength and toward
 * foam_color by foam, then darkens it by up to 35 percent of the wetter of
 * the water cell and the sink, truncating. */
typedef struct NtSimSurfaceDraw {
    const NtSimulation *simulation;
    const NtSimSurface *surface;   /* NULL for plain mesh. */
    size_t triangle;
    NtVec3 vertices[3];
    NtSurfaceResponse response;
    double foam, water_wetness, sink_wetness, flow_alpha;
    NtTimeUs now;
} NtSimSurfaceDraw;
typedef struct NtSimBodyDraw {
    NtLayerRaster *raster;
    const NtLayerCamera *camera;
    const NtSimulation *simulation;
    const NtSimBody *body;
    NtFloatSphere state;
    const NtVec3 *hull_vertices;   /* World positions of the hull's vertices; NULL for a sphere. */
    NtLayerTag tag;
} NtSimBodyDraw;
typedef struct NtSimFloorDraw {
    NtLayerRaster *raster;
    const NtLayerCamera *camera;
    const NtSimulation *simulation;
    const NtSimFloor *floor;
    double wetness;
} NtSimFloorDraw;

/* Replaceable formulas, each with its user; NULL is stock. */
typedef struct NtSimPainters {
    NtResult (*shade)(void *user, const NtSimSurfaceDraw *draw, NtLayerInk *ink);
    NtResult (*body)(void *user, const NtSimBodyDraw *draw);
    NtResult (*floor)(void *user, const NtSimFloorDraw *draw);
    NtResult (*tile)(void *user, const NtSimDepositDraw *draw);
    void *user;
    /* After every particle is drawn, before the deposits (NULL: nothing). */
    NtResult (*particles)(void *user, const NtSimulation *simulation, NtLayerRaster *raster, const NtLayerCamera *camera,
                          NtTimeUs now);
} NtSimPainters;

/* math: degrees (camera, wind gusts, flutter, rings) and square roots;
 * wave_math: the waves, facet normals and sweeps (nt_angular_wave_sample,
 * nt_surface_sweep); random: the spawn draws (salts 3 life, 4 size, 5
 * angle, 6-8 position, 9 radius, 10 disc, 11 line, 12-14 spread, 50 leaf
 * shape, 80 jitter, 100-102 directions), the particle's own seed being
 * nt_hash32(emitter seed ^ ordinal). quantum: positions and velocities in
 * 1 / quantum units clamped to +-limit (zero: 65536 and 32760). */
typedef struct NtSimulationOptions {
    NtRgba background;
    NtSamplingMode sampling, mesh_sampling;  /* The raster's unclaimed cells; the mesh (HYBRID: half blocks). */
    NtSimCamera camera;
    const NtBackdropLayer *environment;      /* NULL: a solid field of background. */
    size_t environment_count;
    NtSimFloor floor;
    const NtSimTriangle *triangles;
    size_t triangle_count;
    const NtSimSurface *surfaces;
    size_t surface_count;
    const NtSimThickness *thickness;
    size_t thickness_count;
    const NtSimFlow *flows;
    size_t flow_count;
    const NtSimSink *sinks;
    size_t sink_count;
    const NtSimBody *bodies;
    size_t body_count;
    const NtSimEmitter *emitters;
    size_t emitter_count;
    uint32_t steps_per_second, particle_capacity, deposit_capacity, tile_capacity;
    double quantum, limit;
    NtMath math, wave_math;
    NtParticleRandom random;
    NtSimPainters painters;
} NtSimulationOptions;

/* The options are copied, callbacks and their users borrowed. */
NtResult nt_simulation_create(const NtAllocator *allocator, const NtSimulationOptions *options, NtSimulation **out);
void nt_simulation_destroy(NtSimulation *simulation);
/* Replace the definition now, keeping the running state of every surface,
 * flow, body and emitter whose id remains (a body whose start changed is
 * placed again) and of the mesh while its triangles and volumes are
 * unchanged; removed emitters take their particles with them. Setting the
 * definition that was in force before the last set, before any step has
 * run since, restores the state it had (a rolled-back change loses
 * nothing). History already simulated cannot change: a flow rate before
 * now, a sink's creation or a spray's start before now, or a change to a
 * sink or spray already running is OUT_OF_RANGE. The capacities, rate and
 * quantum are fixed at creation. All or nothing. */
NtResult nt_simulation_set(NtSimulation *simulation, const NtSimulationOptions *options);
/* The same, taking effect as nt_simulation_set would once the simulation
 * has run every step due by at_us: before the first step after at_us, or
 * now when that time has passed. A later call replaces a pending one. */
NtResult nt_simulation_set_at(NtSimulation *simulation, const NtSimulationOptions *options, NtTimeUs at_us);
/* Run every step due by now (time only moves forward). */
NtResult nt_simulation_advance(NtSimulation *simulation, NtTimeUs now);
/* The last step run and its time. */
NtResult nt_simulation_clock(const NtSimulation *simulation, uint64_t *step, NtTimeUs *at_us);
const NtSimulationOptions *nt_simulation_options(const NtSimulation *simulation);

/* The camera's projection for a raster of cells. */
NtResult nt_simulation_camera(const NtSimulation *simulation, NtCellSize cells, NtLayerCamera *out);
/* Everything of the scene at now into a raster the caller made and cleared. */
NtResult nt_simulation_draw(const NtSimulation *simulation, NtLayerRaster *raster, NtTimeUs now);
/* Parts of the scene, in the same order, into a raster that may already
 * hold other drawing. parts is a mask of NT_SIM_DRAW_* (zero: all).
 * camera overrides the projection of geometry (NULL: use the simulation
 * camera for the raster size). Backdrops use the authored camera. */
enum {
    NT_SIM_DRAW_ENVIRONMENT = 1u << 0, NT_SIM_DRAW_FLOOR = 1u << 1, NT_SIM_DRAW_MESH = 1u << 2, NT_SIM_DRAW_BODIES = 1u << 3,
    NT_SIM_DRAW_PARTICLES = 1u << 4, NT_SIM_DRAW_DEPOSITS = 1u << 5
};
typedef struct NtSimulationDraw {
    unsigned parts;
    const NtLayerCamera *camera;
} NtSimulationDraw;
NtResult nt_simulation_draw_with(const NtSimulation *simulation, NtLayerRaster *raster, NtTimeUs now, const NtSimulationDraw *draw);

/* State. Unknown ids are OUT_OF_RANGE. */
NtResult nt_simulation_surface_state(const NtSimulation *simulation, uint32_t id, NtSurfaceResponse *out);
NtResult nt_simulation_body_state(const NtSimulation *simulation, uint32_t id, NtFloatSphere *out);
NtResult nt_simulation_flow_state(const NtSimulation *simulation, uint32_t id, NtTimeUs at, NtFlowSample *out);
/* received, stored and wetness of the sink on a surface. */
NtResult nt_simulation_sink_state(const NtSimulation *simulation, uint32_t surface, NtTimeUs at, double out[3]);
/* The volume over a surface: the stage's outlet rate, the section in force
 * and its sample. */
NtResult nt_simulation_thickness_state(const NtSimulation *simulation, uint32_t surface, NtTimeUs at, double *rate,
                                       NtFlowSection *section, NtFlowSectionSample *out);
/* Mesh triangles after volumes are added; a triangle as drawn at a time
 * (shown false for a volume face at zero depth); its foam, foam transfers
 * and water cell. */
NtResult nt_simulation_triangle_count(const NtSimulation *simulation, size_t *count);
NtResult nt_simulation_triangle(const NtSimulation *simulation, size_t index, NtSimTriangle *out);
NtResult nt_simulation_facet(const NtSimulation *simulation, size_t index, NtTimeUs at, bool *shown, NtVec3 out[3]);
NtResult nt_simulation_cell_state(const NtSimulation *simulation, size_t index, NtFoamCell *foam,
                                  NtFoamTransfer *transfer, NtWaterCell *water);
/* Live particles in slot order; buffer rules as nt_particle_emitter_states. */
NtResult nt_simulation_particles(const NtSimulation *simulation, NtSimParticle *out, size_t capacity, size_t *count);
const NtDeposits *nt_simulation_deposits(const NtSimulation *simulation);
NtResult nt_simulation_floor_wetness(const NtSimulation *simulation, double *out);

/* The whole running state (not the definition) as bytes, little-endian and
 * self-checking; restore needs a simulation made from the same definition
 * and replaces its state wholesale or not at all. NULL buffer queries the
 * size; a short capacity is INSUFFICIENT_BUFFER. */
NtResult nt_simulation_capture(const NtSimulation *simulation, void *buffer, size_t capacity, size_t *size);
NtResult nt_simulation_restore(NtSimulation *simulation, const void *buffer, size_t size);

/* The stock formulas, for painters that add to them. */
NtResult nt_simulation_paint_particle(const NtSimParticleDraw *draw);
NtResult nt_simulation_paint_deposit(const NtSimDepositDraw *draw);
NtResult nt_simulation_paint_tile(const NtSimDepositDraw *draw);
NtResult nt_simulation_shade(const NtSimSurfaceDraw *draw, NtLayerInk *ink);
NtResult nt_simulation_paint_body(const NtSimBodyDraw *draw);
NtResult nt_simulation_paint_floor(const NtSimFloorDraw *draw);

/* The tree node: a leaf that measures to preferred on an unbounded axis
 * and fills a bounded one, steps its simulation to the tree's time on
 * update, and paints a layer raster of its cells (raster options with
 * cells ignored; zero sampling is options.sampling) drawn at that time.
 * Under full motion it asks to be updated at each step. */
typedef struct NtSimulationViewOptions {
    NtSimulationOptions simulation;
    NtLayerRasterOptions raster;
    NtLayerResolve resolve;
    void *resolve_user;
    NtCellSize preferred;
} NtSimulationViewOptions;

NtResult nt_simulation_view_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                                  const NtSimulationViewOptions *options, NtNodeId *out);
/* Redefine as nt_simulation_set; set_at as nt_simulation_set_at. */
NtResult nt_simulation_view_set(NtTree *tree, NtNodeId node, const NtSimulationViewOptions *options);
NtResult nt_simulation_view_set_at(NtTree *tree, NtNodeId node, const NtSimulationViewOptions *options,
                                   NtTimeUs at_us);
/* The node's simulation, for queries and captures; borrowed. */
NtResult nt_simulation_view_get(NtTree *tree, NtNodeId node, NtSimulation **out);

#ifdef __cplusplus
}
#endif
#endif
