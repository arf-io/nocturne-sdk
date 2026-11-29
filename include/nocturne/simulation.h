#ifndef NOCTURNE_SIMULATION_H
#define NOCTURNE_SIMULATION_H

#include <nocturne/numeric.h>
#include <nocturne/motion.h>
#include <nocturne/spatial.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { NT_WATER_MAX_WAVES = 32, NT_FLOW_MAX_STAGES = 8,
       NT_FLOW_MAX_INPUTS = 64, NT_SPRAY_MAX_DROPLETS = 4096 };

typedef struct NtWaterWave {
    double amplitude;
    NtPoint cycles_per_unit;       /* World x and z. */
    double cycles_per_second;      /* Positive frequency subtracts phase. */
    double phase_turns;
} NtWaterWave;

typedef struct NtWaterWaveSample {
    double height;
    NtPoint gradient;
    NtVec3 normal;
    double vertical_velocity, laplacian;
} NtWaterWaveSample;

NtResult nt_water_wave_sample(const NtWaterWave *waves, size_t count, NtPoint xz,
                               double seconds, NtWaterWaveSample *out);

/* The same field in angular units, evaluated directly in binary64 in wave
 * order: each wave takes theta = kx * x + kz * z - omega * t + phase and
 * adds amplitude * cos(theta) to the height. Sine and cosine of theta
 * (radians) come from math (<nocturne/numeric.h>); its stock is the C
 * library. */
typedef struct NtAngularWave { double amplitude, kx, kz, omega, phase; } NtAngularWave;

NtResult nt_angular_wave_sample(const NtAngularWave *waves, size_t count, NtPoint xz, double seconds,
                                const NtMath *math, NtWaterWaveSample *out);

typedef struct NtFlowStage {
    NtTimeUs transit_us, residence_us;
} NtFlowStage;

typedef struct NtFlowInput {
    NtTimeUs begin_us, end_us;     /* Half-open interval. Gaps supply zero. */
    double rate;
} NtFlowInput;

/* How the reservoir chain is evaluated.
 *   UNIFORMIZED  Poisson-weighted uniformization, columns renormalized so
 *                roundoff cannot create or destroy volume (stock).
 *   STEP_EXPONENTIAL  each input adds rate * (R(a) - R(b)), R the unit-step
 *                response at a = (t - begin - delay) / 1e6 seconds and b
 *                likewise from its end (zero before it). R comes from the
 *                exponential of the chain's generator augmented with an
 *                integrating state, by a series_terms-term Taylor series
 *                (zero: 24) after halving the time until every rate times
 *                it is at most scaling_norm (zero: 0.25), then squaring
 *                back. Outlet rate is clamped to 0..1 of the input and R to
 *                0..elapsed; each port's volume to 0..the previous port's. */
typedef enum NtFlowMethod { NT_FLOW_UNIFORMIZED, NT_FLOW_STEP_EXPONENTIAL } NtFlowMethod;

typedef struct NtFlow {
    const NtFlowStage *stages;
    size_t stage_count;
    const NtFlowInput *inputs;
    size_t input_count;
    NtFlowMethod method;
    uint32_t series_terms;          /* STEP_EXPONENTIAL only; at most 64. */
    double scaling_norm;            /* STEP_EXPONENTIAL only. */
} NtFlow;

typedef struct NtFlowPort {
    double volume, rate;
} NtFlowPort;

typedef struct NtFlowSample {
    size_t stage_count;
    NtFlowPort ports[NT_FLOW_MAX_STAGES + 1]; /* Inlet, then successive outlets. */
    double retained[NT_FLOW_MAX_STAGES];      /* Transit plus reservoir per stage. */
} NtFlowSample;

NtResult nt_flow_sample(const NtFlow *flow, NtTimeUs time, NtFlowSample *out);

/* EXACT rounds each result once from exact arithmetic (stock).
 * BINARY64 evaluates depth = rate / (width * speed) and capacity =
 * (width * speed) * maximum_depth with every operation rounded, then
 * clamps depth to 0..maximum_depth. */
typedef enum NtFlowSectionArithmetic { NT_FLOW_SECTION_EXACT, NT_FLOW_SECTION_BINARY64 } NtFlowSectionArithmetic;

typedef struct NtFlowSection {
    double width, speed, maximum_depth;
    NtFlowSectionArithmetic arithmetic;
} NtFlowSection;

typedef struct NtFlowSectionSample {
    double depth, carried_rate, excess_rate;
} NtFlowSectionSample;

NtResult nt_flow_section_sample(const NtFlowSection *section, double rate,
                                 NtFlowSectionSample *out);
/* Interpolate selected parts of a mesh between a dry point and the full depth. */
NtResult nt_flow_section_point(NtVec3 dry, NtVec3 depth_direction, double depth,
                                double weight, NtVec3 *out);


typedef struct NtSprayOptions {
    NtVec3 origin, velocity, velocity_spread, acceleration;
    NtTimeUs lifetime_us;
    double droplet_volume;
    uint64_t seed, stream;
} NtSprayOptions;

typedef struct NtSprayBatch {
    NtSprayOptions options;
    NtTimeUs birth_us;
    uint64_t first_id;
    size_t count;
    double emitted_volume, remaining_volume;
} NtSprayBatch;

typedef struct NtSpraySample {
    uint64_t id;
    NtVec3 position, velocity;
    double volume, progress;
} NtSpraySample;

/* Exchange available volume for a bounded batch. The batch owns its options by value. */
NtResult nt_spray_emit(const NtSprayOptions *options, double available_volume, size_t capacity,
                      uint64_t first_id, NtTimeUs birth, NtSprayBatch *out);
/* An inactive droplet writes only active=false. */
NtResult nt_spray_sample(const NtSprayBatch *batch, size_t index, NtTimeUs now,
                         bool *active, NtSpraySample *out);

enum { NT_TRANSPORT_MAX_CELLS = 128, NT_TRANSPORT_MAX_EDGES = 512,
       NT_TRANSPORT_DRAIN = NT_TRANSPORT_MAX_CELLS };

typedef struct NtThermalStore {
    double heat_capacity, energy;
} NtThermalStore;

typedef struct NtThermalPair {
    NtThermalStore first, second;
} NtThermalPair;

/* Conductive contact between two isolated stores of constant heat capacity. */
NtResult nt_thermal_exchange(const NtThermalPair *stores, double conductance,
                               NtTimeUs elapsed, NtThermalPair *out);

typedef struct NtTransportCell {
    double water, foam, energy;
} NtTransportCell;

typedef struct NtTransportCellOptions {
    double water_capacity, foam_capacity, substrate_heat_capacity;
    double inlet_rate, inlet_temperature;
    double foam_generation, foam_decay;
    double evaporation, latent_heat;
    double ambient_temperature, ambient_conductance, power;
} NtTransportCellOptions;

typedef struct NtTransportEdge {
    size_t source, destination;  /* Destination may be NT_TRANSPORT_DRAIN. */
    double water_rate, foam_rate, conductance;
} NtTransportEdge;

typedef struct NtTransportOptions {
    const NtTransportCellOptions *cells;
    size_t cell_count;
    const NtTransportEdge *edges;
    size_t edge_count;
    double water_heat_capacity; /* Per unit of volume. */
} NtTransportOptions;

typedef struct NtTransportBudget {
    double water_inlet, water_drained, water_spilled, water_evaporated;
    double foam_generated, foam_drained, foam_spilled, foam_decayed;
    double heat_inlet, heat_drained, heat_spilled, heat_evaporated, heat_latent;
    double heat_applied, heat_ambient; /* Signed positive into the network. */
} NtTransportBudget;

/* The caller owns all arrays. A failed step preserves cells and budget.
 * A nonempty step with positive elapsed time may fail to allocate scratch storage.
 * Elapsed time is caller supplied. Budget may be NULL. */
NtResult nt_surface_transport_step(const NtTransportOptions *options, NtTransportCell *cells,
                                     NtTimeUs elapsed, NtTransportBudget *budget);

enum { NT_HULL_MAX_VERTICES = 128, NT_HULL_MAX_TRIANGLES = 252,
       NT_WATER_MAX_TRIANGLES = 64 };

typedef struct NtHull NtHull;
typedef struct NtHullTriangle { uint32_t indices[3]; } NtHullTriangle;
typedef struct NtHullGeometry {
    const NtVec3 *vertices;
    size_t vertex_count;
    const NtHullTriangle *triangles;
    size_t triangle_count;
} NtHullGeometry;

/* The hull copies one closed, outward-wound convex boundary in body space. */
NtResult nt_hull_create(const NtAllocator *allocator, const NtHullGeometry *geometry, NtHull **out);
void nt_hull_destroy(NtHull *hull);

typedef struct NtFloatingBody {
    NtVec3 position;              /* World center of mass, whose local position is zero. */
    NtVec3 rotation_axis;         /* World axis of the body-to-world orientation. */
    double rotation_radians;
    double mass;
    NtVec3 principal_inertia;     /* Positive moments along the local axes. */
    NtVec3 linear_velocity, angular_velocity; /* World axes, per second. */
} NtFloatingBody;

NtResult nt_floating_body_transform(const NtFloatingBody *body, NtSpatialTransform *out);

typedef struct NtWaterPlane { NtVec3 point, normal; } NtWaterPlane;
typedef struct NtWaterTriangle { NtVec3 vertices[3]; } NtWaterTriangle;
typedef struct NtHullImmersion {
    double full_volume, displaced_volume;
    NtVec3 center;                /* World center of displaced water, zero when dry. */
    NtVec3 center_offset;         /* World displacement from the body's center of mass. */
} NtHullImmersion;

/* Either immersion query may allocate temporary clipping storage and use
 * the hull allocator to resolve a rounding midpoint. */
/* Water lies below the plane, whose normal must have positive y. */
NtResult nt_hull_immerse_plane(const NtHull *hull, const NtFloatingBody *body,
                               const NtWaterPlane *plane, NtHullImmersion *out);
/* Water exists below finite XZ triangles with disjoint projected interiors. */
NtResult nt_hull_immerse_water(const NtHull *hull, const NtFloatingBody *body,
                               const NtWaterTriangle *triangles, size_t count,
                               NtHullImmersion *out);

/* A water volume over a surface: the surface's triangles are its bottom,
 * a copy offset by direction * maximum_depth its top, and two wall faces
 * stand on every boundary edge (an edge used by one triangle only). Faces
 * are wound outward. The first count faces are the bottoms in source order,
 * each reversed when its normal points along direction; then, per source
 * triangle, its top and the walls of its boundary edges in edge order
 * (a->b, b->c, c->a). Each wall edge (a, b) gives (a, b, A) and (b, B, A),
 * capitals at full depth. Vertices are stored at full depth; weight 1
 * marks a vertex that moves with the water's depth. */
enum { NT_FLOW_PRISM_MAX_SOURCES = 256 };
typedef enum NtFlowPrismRole { NT_FLOW_PRISM_BOTTOM, NT_FLOW_PRISM_TOP, NT_FLOW_PRISM_WALL } NtFlowPrismRole;
typedef struct NtFlowPrismFace {
    NtVec3 vertices[3];
    uint8_t weights[3];
    NtFlowPrismRole role;
    size_t source;
} NtFlowPrismFace;

/* Shared edges match by exact vertex equality; an edge shared by more
 * than two triangles, a surface without a boundary, a degenerate face or
 * a direction within 1e-12 of a face plane is INVALID_ARGUMENT. direction
 * must be unit length within 1e-6 and maximum_depth positive. The
 * capacity counts faces; too little writes only the count with
 * INSUFFICIENT_BUFFER. */
NtResult nt_flow_prism(const NtWaterTriangle *triangles, size_t count, NtVec3 direction, double maximum_depth,
                       NtFlowPrismFace *faces, size_t capacity, size_t *face_count);
/* The face at a water depth: each weighted vertex moves by
 * direction * (depth - maximum_depth), in binary64. */
NtResult nt_flow_prism_place(const NtFlowPrismFace *face, NtVec3 direction, double depth, double maximum_depth,
                             NtVec3 out[3]);

typedef struct NtBuoyancy {
    NtVec3 lift, weight, force, torque; /* Torque is about the body's center of mass. */
} NtBuoyancy;

/* Use the immersion from the same body placement. Gravity acts along -Y. */
NtResult nt_hull_buoyancy(const NtHullImmersion *immersion, const NtFloatingBody *body,
                          double density, double gravity, NtBuoyancy *out);

typedef struct NtLinearStore { double mass; NtVec3 velocity; } NtLinearStore;
typedef struct NtLinearPair { NtLinearStore first, second; } NtLinearPair;

typedef struct NtAngularStore { NtVec3 inertia, velocity; } NtAngularStore;
typedef struct NtAngularPair { NtAngularStore first, second; } NtAngularPair;

typedef struct NtDragResult {
    NtVec3 first_velocity, second_velocity;
    NtVec3 impulse_on_second;
    double dissipated_energy;
} NtDragResult;

/* Isolated exchange in one shared frame. The impulse on the first store
 * is the negative of impulse_on_second. */
NtResult nt_linear_drag_exchange(const NtLinearPair *stores, double conductance, NtTimeUs elapsed,
                                  NtDragResult *out);
/* Diagonal inertias and conductances use the same explicit principal frame. */
NtResult nt_angular_drag_exchange(const NtAngularPair *stores, NtVec3 conductance, NtTimeUs elapsed,
                                   NtDragResult *out);

typedef struct NtBodyLoad { NtVec3 force, torque; } NtBodyLoad;

/* Advance under a world-frame load about the center of mass. The input and
 * output snapshots may alias. Time or range failures preserve the output. */
NtResult nt_floating_body_step(const NtFloatingBody *body, const NtBodyLoad *load,
                                NtTimeUs elapsed, NtFloatingBody *out);

/* Fixed-step surface models. A step lasts 1 / steps_per_second seconds and
 * divides every per-second rate by steps_per_second; zero selects 120. */

/* The water surface at one XZ position: height, unit normal (positive y)
 * and the vertical speed of the surface there. */
typedef struct NtWaterSurfacePoint {
    double height;
    NtVec3 normal;
    double vertical_velocity;
} NtWaterSurfacePoint;

/* One displaced water facet and the vertical speed of each vertex. */
typedef struct NtWaterFacet {
    NtVec3 vertices[3];
    double vertical_velocity[3];
} NtWaterFacet;

/* The highest facet whose XZ projection holds xz, the first on ties. The
 * normal is the facet normal turned upward; the speed interpolates the
 * vertex speeds at the hit. A successful miss writes only found=false. */
NtResult nt_water_facets_sample(const NtWaterFacet *facets, size_t count, NtPoint xz,
                                bool *found, NtWaterSurfacePoint *out);
/* The same with the square root of the normal's length from math; its stock
 * is the C library's; nt_newton_sqrt is a Newton iteration with pinned results. */
NtResult nt_water_facets_sample_with(const NtWaterFacet *facets, size_t count, NtPoint xz,
                                     const NtMath *math, bool *found, NtWaterSurfacePoint *out);

/* A sphere riding a water surface: spherical-cap immersion below the
 * tangent plane, vertical buoyancy, and drag toward the surface speed in
 * proportion to immersion. Zero radius, mass, fluid_density or gravity
 * select 1, 1000, 1000 and 9.81. */
typedef struct NtFloatSphereOptions {
    double radius, mass, fluid_density, gravity, drag;
} NtFloatSphereOptions;

typedef struct NtFloatSphere {
    NtVec3 position, velocity, normal;
    double immersion;              /* Displaced fraction of the sphere, 0 to 1. */
    double buoyant_force;
} NtFloatSphere;

/* Integrate one step: the free velocity takes the buoyant and gravity
 * acceleration, then v = (v_free + w * k) / (1 + k) with k = drag *
 * immersion * dt and w the surface speed, then the position moves by v * dt.
 * A NULL water point leaves the sphere dry. Failures preserve the sphere. */
NtResult nt_float_sphere_step(const NtFloatSphereOptions *options, NtFloatSphere *sphere,
                              const NtWaterSurfacePoint *water, double steps_per_second);

/* Swept contact of a moving point with surface triangles. A collider
 * with waves is a triangle whose rest vertices are each lifted by the
 * wave field's height at their x and z at the time of contact (vertices
 * move vertically only); any other collider is fixed. */
typedef struct NtSurfaceCollider {
    NtVec3 vertices[3];
    uint32_t surface;              /* Reported with a hit. */
    const NtAngularWave *waves;    /* Borrowed; NULL or zero count is fixed. */
    size_t wave_count;
} NtSurfaceCollider;

typedef struct NtSurfaceSweepOptions {
    const NtSurfaceCollider *colliders;
    size_t count;
    const NtMath *math;            /* Waves as in nt_angular_wave_sample; normals' square root (stock: the C library's). */
} NtSurfaceSweepOptions;

/* The normal is the struck face's unit normal turned against the motion
 * relative to the surface; surface_velocity is the struck point's. */
typedef struct NtSurfaceHit {
    double fraction;               /* Of the segment. */
    NtVec3 position, normal, surface_velocity;
    size_t collider;
    uint32_t surface;
} NtSurfaceHit;

/* The earliest contact of a point moving from first to last over the
 * seconds [start, start + duration]. Fixed triangles: a segment-triangle
 * test whose edges extend by 1e-10 in barycentric terms, rejecting a
 * segment within 1e-12 of the face plane relative to the edge and segment
 * lengths. Wave triangles: the interval in which the point lies over the
 * triangle's rest xz projection is subdivided, earliest half first, with
 * bounds on the height gap's slope and curvature from the waves'
 * amplitudes and frequencies, to a crossing within 1e-10 of the segment;
 * only crossings before the earliest fixed contact count, and more than
 * 4096 subdivisions are OUT_OF_RANGE. A hit earlier by more than 1e-12
 * wins; closer than that, the lower collider index. A successful miss
 * writes only found=false. */
NtResult nt_surface_sweep(const NtSurfaceSweepOptions *options, NtVec3 first, NtVec3 last, double start,
                          double duration, bool *found, NtSurfaceHit *out);

/* What a particle does at a contact: stop there, or leave with its
 * velocity relative to the surface split at the normal, the tangential
 * part scaled by 1 - friction and an approaching normal part reversed and
 * scaled by restitution. */
typedef enum NtContactAction { NT_CONTACT_REFLECT, NT_CONTACT_STOP } NtContactAction;
typedef struct NtContactResponse { NtContactAction action; double restitution, friction; } NtContactResponse;

/* contact sees each hit with the velocity that struck and the point the
 * particle continues from (hit + normal * separation); it fills the
 * response, which starts as a reflection with zero restitution and
 * friction. Zero max_contacts selects 4 (at most 64); zero separation
 * selects 0.001. */
typedef struct NtParticleSweepOptions {
    NtSurfaceSweepOptions sweep;
    uint32_t max_contacts;
    double separation;
    NtResult (*contact)(void *user, const NtSurfaceHit *hit, NtVec3 velocity, NtVec3 resume,
                        NtContactResponse *response);
    void *user;
} NtParticleSweepOptions;

typedef struct NtParticleSweep {
    NtVec3 position, velocity;
    uint32_t contacts;
    bool stopped;                  /* A contact stopped the particle at position. */
    bool exhausted;                /* Contacts ran out; position is the last resume point. */
} NtParticleSweep;

/* Move a particle with constant velocity for duration seconds from start,
 * resolving contacts in time order: after each reflection the remaining
 * time shrinks by the hit fraction and the sweep continues from the
 * resume point; under 1e-12 seconds left ends the motion there. */
NtResult nt_particle_sweep(const NtParticleSweepOptions *options, NtVec3 position, NtVec3 velocity, double start,
                           double duration, NtParticleSweep *out);

/* Wetness and heat of a surface, both 0 to 1. Impacts add size * gain
 * (heat also scales by the particle heat). A step first evaporates
 * wetness at evaporation + thermal_evaporation * heat, then cools heat. */
typedef struct NtSurfaceResponseOptions {
    double wetness_gain, evaporation, thermal_evaporation;
    double heat_gain, cooling;
} NtSurfaceResponseOptions;

typedef struct NtSurfaceResponse { double wetness, heat; } NtSurfaceResponse;

NtResult nt_surface_response_wet(const NtSurfaceResponseOptions *options, NtSurfaceResponse *state,
                                 double size);
NtResult nt_surface_response_heat(const NtSurfaceResponseOptions *options, NtSurfaceResponse *state,
                                  double size, double heat);
/* Add amounts that are already scaled by their gains, clamping to 0..1. */
NtResult nt_surface_response_add(NtSurfaceResponse *state, double wetness, double heat);
NtResult nt_surface_response_step(const NtSurfaceResponseOptions *options, NtSurfaceResponse *state,
                                  double steps_per_second);

/* Foam density on one facet, 0 to 1, with its exact budget:
 * generated = density + decayed + saturated (less any transfers). */
typedef struct NtFoamOptions {
    double source_rate, curvature_threshold, decay, impact_gain;
} NtFoamOptions;

typedef struct NtFoamCell { double density, generated, decayed, saturated; } NtFoamCell;

/* Add foam; density above 1 moves to saturated. */
NtResult nt_foam_add(NtFoamCell *cell, double amount);
/* An impact adds impact_gain * size^2 * normal_speed. */
NtResult nt_foam_impact(const NtFoamOptions *options, NtFoamCell *cell, double size, double normal_speed);
/* One step: where |curvature| exceeds the threshold by e the surface
 * sources source_rate * e / (1 + e) per second, then density decays as
 * density / (1 + decay * dt). */
NtResult nt_foam_step(const NtFoamOptions *options, NtFoamCell *cell, double curvature,
                      double steps_per_second);

/* Foam carried by a horizontal current across the shared edges of one
 * surface's triangles (rest positions; edges shared by exact vertex
 * equality). Per step, each cell with foam sends rate / steps_per_second
 * through every edge whose outward xz normal (toward the neighbour's
 * centroid, length the edge's) has rate = velocity . normal / projected
 * area > 0, scaled down together when they exceed the cell's density;
 * all cells then take their net change, clamped at 0 and saturating above
 * 1. transfers (optional, one per cell) accumulate the amounts moved. An
 * edge shared by more than two triangles or a cell with projected area
 * under 1e-12 is INVALID_ARGUMENT. */
typedef struct NtFoamTransfer { double incoming, outgoing; } NtFoamTransfer;
NtResult nt_foam_transport(const NtWaterTriangle *triangles, size_t count, NtPoint velocity, NtFoamCell *cells,
                           NtFoamTransfer *transfers, double steps_per_second);

/* Water retained on one surface cell since its last change at at_us.
 * Stored water evaporates continuously with time constant evaporation_us;
 * zero keeps it. Wetness is stored / capacity, at most 1. Zero capacity
 * selects 1. The evaporated fraction is 1 - exp(-t / tau) from the C
 * library, or with STEP_EXPONENTIAL the one-reservoir step response of
 * NtFlow with stock terms and scaling. */
typedef struct NtWaterCellOptions {
    double capacity;
    NtTimeUs evaporation_us;
    NtFlowMethod method;
} NtWaterCellOptions;
typedef struct NtWaterCell { double received, stored; NtTimeUs at_us; } NtWaterCell;
typedef struct NtWaterCellSample { double received, stored, wetness; } NtWaterCellSample;

/* Times before at_us are WRONG_PHASE. */
NtResult nt_water_cell_sample(const NtWaterCellOptions *options, const NtWaterCell *cell, NtTimeUs now,
                              NtWaterCellSample *out);
/* Settle evaporation to now, then add volume to the received and stored totals. */
NtResult nt_water_cell_receive(const NtWaterCellOptions *options, NtWaterCell *cell, double volume, NtTimeUs now);

/* Surface color: the base mixes toward wet_color by wetness * darkening,
 * then toward heat_color by heat * heat_strength, then toward foam_color
 * by foam. Each mix rounds the encoded channels to nearest; alpha is kept. */
typedef struct NtSurfaceResponseShade {
    double wetness, darkening;
    NtRgba wet_color;
    double heat, heat_strength;
    NtRgba heat_color;
    double foam;
    NtRgba foam_color;
} NtSurfaceResponseShade;

NtResult nt_surface_response_shade(const NtSurfaceResponseShade *shade, NtRgba base, NtRgba *out);

#ifdef __cplusplus
}
#endif
#endif
