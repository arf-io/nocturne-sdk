#ifndef NOCTURNE_SIMULATION_VIEW_INTERNAL_H
#define NOCTURNE_SIMULATION_VIEW_INTERNAL_H

#include <nocturne/simulation_view.h>

#include "allocator.h"
#include "heap_internal.h"
#include "math_source_internal.h"

#include <math.h>
#include <string.h>

/* A deep copy of NtSimulationOptions: every array is owned. */
typedef struct SimDefinition {
    NtSimulationOptions o;
    NtBackdropLayer *environment;
    NtSimTriangle *triangles;
    NtSimSurface *surfaces;
    NtAngularWave *waves;              /* All surfaces' waves, back to back. */
    NtSimThickness *thickness;
    NtSimSectionChange *changes;
    NtSimFlow *flows;
    NtFlowStage *stages;
    NtSimRate *rates;
    NtSimSink *sinks;
    NtSimBody *bodies;
    NtSimHull *hulls;
    NtVec3 *hull_vertices;
    NtHullTriangle *hull_triangles;
    NtSimEmitter *emitters;
    uint32_t *colliders;
} SimDefinition;

/* One drawn and simulated mesh triangle, after volumes are added. */
typedef struct SimTriangle {
    NtSimTriangle t;
    bool prism;
    NtFlowPrismFace face;
    int thickness;                     /* Index of its volume, -1 for none. */
} SimTriangle;

typedef struct SimSurface {
    bool used;
    size_t index;                      /* In the definition's surfaces. */
    NtSurfaceResponse state;
} SimSurface;

typedef struct SimBody {
    bool used;
    uint32_t id;
    NtSimBody def;
    NtFloatSphere state;
    NtHull *hull;
    double orientation[4];
    NtVec3 angular_velocity;
} SimBody;

/* An emitter slot: its definition and running state. */
typedef struct SimEmitter {
    bool used;
    uint32_t generation;               /* Distinguishes the emitters a slot has held. */
    NtSimEmitter def;
    uint64_t scheduled;                /* Ordinals scheduled so far. */
    bool stopping;
    NtTimeUs stop_us;
    NtSurfaceCollider *colliders;      /* Its surfaces' triangles in mesh order. */
    size_t *collider_mesh;
    size_t collider_count;
} SimEmitter;

typedef struct SimBirth { uint64_t step; uint32_t emitter; uint64_t ordinal; } SimBirth;

typedef struct SimPending { bool used; NtTimeUs at_us; SimDefinition definition; } SimPending;

struct NtSimulation {
    NtAllocator allocator;
    SimDefinition def;
    uint32_t rate, capacity;
    double quantum, limit;
    /* Mesh. */
    SimTriangle *mesh;
    size_t mesh_count;
    uint64_t mesh_generation;
    NtFoamCell *foam;
    NtFoamTransfer *transfer;
    NtWaterCell *water;
    SimSurface surfaces[NT_SIM_MAX_SURFACES+1];  /* By id. */
    SimBody bodies[NT_SIM_MAX_BODIES];
    SimEmitter emitters[NT_SIM_MAX_EMITTERS];
    uint32_t next_generation;
    /* Births: ordinals base .. base + birth_count - 1 of the global schedule. */
    SimBirth *births;
    size_t birth_count, birth_capacity;
    uint64_t birth_base;
    NtParticleEmitter *particles;
    NtParticleProgram program;
    NtDeposits *deposits;
    NtVec3 *contact_normal;
    bool *contact_used;
    double floor_wetness;
    uint64_t step;
    SimPending pending;
    /* The definition and state before the last immediate set, at its step:
     * setting that definition again before a step restores the state. */
    struct { bool valid; uint64_t step; uint8_t *definition, *state; size_t definition_size, state_size; } undo;
};

/* User word of a particle: its seed, emitter slot, emitter generation and leaf shape. */
static inline uint64_t sim_pack(uint32_t seed, uint32_t slot, uint32_t generation, uint32_t shape)
{
    return (uint64_t)seed | (uint64_t)(slot & 255) << 32 | (uint64_t)(shape & 3) << 40 | (uint64_t)(generation & 0xfffff) << 42;
}
static inline uint32_t sim_seed(uint64_t u) { return (uint32_t)u; }
static inline uint32_t sim_slot(uint64_t u) { return (uint32_t)(u >> 32) & 255; }
static inline uint32_t sim_shape(uint64_t u) { return (uint32_t)(u >> 40) & 3; }
static inline uint32_t sim_generation(uint64_t u) { return (uint32_t)(u >> 42) & 0xfffff; }

static inline NtVec3 sv_add(NtVec3 a, NtVec3 b) { return (NtVec3){a.x+b.x,a.y+b.y,a.z+b.z}; }
static inline NtVec3 sv_sub(NtVec3 a, NtVec3 b) { return (NtVec3){a.x-b.x,a.y-b.y,a.z-b.z}; }
static inline NtVec3 sv_scale(NtVec3 a, double s) { return (NtVec3){a.x*s,a.y*s,a.z*s}; }
static inline double sv_dot(NtVec3 a, NtVec3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
static inline NtVec3 sv_cross(NtVec3 a, NtVec3 b) { return (NtVec3){a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
static inline double sv_clamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline NtVec3 sv_unit(const NtMath *math, NtVec3 v)
{
    const double l = nt_math_root(math,sv_dot(v,v));
    return l > 1e-12 ? sv_scale(v,1/l) : (NtVec3){0,1,0};
}
static inline NtSamplingMode sim_dictated(NtSamplingMode policy, NtSamplingMode family)
{
    return policy == NT_SAMPLE_HYBRID ? family : policy;
}
static inline NtTimeUs sim_step_time(const NtSimulation *s, uint64_t step) { return step/s->rate*1000000+step%s->rate*1000000/s->rate; }

const NtSimSurface *sim_surface(const NtSimulation *s, uint32_t id);
const NtSimFlow *sim_flow(const NtSimulation *s, uint32_t id);
const NtSimSink *sim_sink(const NtSimulation *s, uint32_t surface);
NtResult sim_flow_at(const NtSimFlow *flow, NtTimeUs t, NtFlowSample *out);
NtResult sim_sink_at(const NtSimulation *s, const NtSimSink *sink, NtTimeUs t, double out[3]);
NtResult sim_section_at(const NtSimulation *s, int thickness, NtTimeUs t, NtFlowSection *out, double *rate,
                        NtFlowSectionSample *sample);
double sim_draw(const NtSimulation *s, uint32_t seed, uint64_t index, uint32_t salt);
NtVec3 sim_wind(const NtSimulation *s, const NtSimEmitter *e, NtVec3 p, double seconds);
void sim_basis(const NtMath *math, NtVec3 n, NtVec3 *tangent, NtVec3 *bitangent);
NtResult sim_hull_vertices(const SimBody *b, NtVec3 *out);
/* A definition as canonical bytes (owned by the allocator) for comparing
 * definitions: values and function pointers, not users or contexts. */
NtResult sim_definition_bytes(const NtAllocator *allocator, const SimDefinition *d, uint8_t **out, size_t *size);

#endif
