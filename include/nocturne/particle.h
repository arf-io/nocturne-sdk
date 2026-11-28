#ifndef NOCTURNE_PARTICLE_H
#define NOCTURNE_PARTICLE_H

#include <nocturne/cell_layer.h>
#include <nocturne/color.h>
#include <nocturne/component.h>
#include <nocturne/motion.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    NT_PARTICLE_MAX_CAPACITY = 4096, NT_PARTICLE_MAX_BATCH = 4096,
    NT_PARTICLE_MAX_TRAIL_SAMPLES = 16, NT_PARTICLE_MAX_GLYPH_BYTES = 128
};

typedef struct NtParticleRange { NtPoint min, max; } NtParticleRange;

/* A unit draw in [0, 1) for (seed, particle ID, salt). A NULL unit selects
 * the stock SplitMix64 stream. Stock properties use salts 0 to 8 and read
 * a result outside [0, 1) as zero; nt_particle_random reports it. */
typedef struct NtParticleRandom {
    double (*unit)(void *context, uint64_t seed, uint64_t id, uint64_t salt);
    void *context;
} NtParticleRandom;
typedef struct NtParticleProgram NtParticleProgram;
typedef struct NtDeposits NtDeposits;      /* <nocturne/deposit.h> */
struct NtDeposit;
struct NtDepositShape;
struct NtDepositTile;

/* A nonzero rate makes the emitter a fixed-step simulation. Step k is at
 * floor(k * 1000000 / rate) microseconds and nt_particle_emitter_advance
 * runs every step due by a time. A step first spawns, in ordinal order and
 * into the lowest free slots, each ordinal whose birth time has come; then
 * in slot order it frees particles whose age in steps reached their life
 * and integrates the rest. With a quantum, each position and velocity
 * component is then clamped to +-limit (zero: no clamp) and rounded half
 * away from zero to a multiple of 1 / quantum. */
typedef struct NtParticleStepping {
    uint32_t rate;
    double quantum, limit;
    /* Particles whose integrate set settled and cleared alive go to this
     * store (<nocturne/deposit.h>), borrowed: program->settle describes the
     * deposit, the store's rules keep it, merge it into a tile or reject
     * it. NULL keeps none. */
    NtDeposits *deposits;
} NtParticleStepping;

/* One simulated particle. phase and user belong to the program. */
typedef struct NtParticleState {
    uint64_t ordinal;
    uint64_t serial;                   /* Creation order over births and re-emissions, from zero. */
    uint32_t slot, born_step, life_steps, phase;
    double position[3], velocity[3];
    double size, angle, heat;
    uint64_t user;
    bool settled;                      /* Set by integrate to become a deposit. */
} NtParticleState;

typedef struct NtParticleEmitterOptions {
    uint64_t seed, stream;
    NtTimeUs start_us, period_us;       /* Zero period produces one batch. */
    uint64_t emission_limit;           /* Zero allows the full representable schedule. */
    uint32_t births_per_tick, capacity;
    NtTimeUs lifetime_min_us, lifetime_max_us;
    NtParticleRange origin, velocity;
    NtPoint acceleration;
    NtRgba birth_color, end_color;
    NtEasing color_easing;
    NtParticleRandom random;
    const NtParticleProgram *program;  /* Borrowed; must outlive the emitter. */
    NtParticleStepping stepping;
} NtParticleEmitterOptions;

typedef struct NtParticleEmitter NtParticleEmitter;
typedef struct NtParticleSample {
    uint64_t id;                       /* Zero-based birth ordinal. */
    NtTimeUs born_us, age_us, lifetime_us;
    double progress;
    NtPoint position, velocity;
    NtRgba color;
    /* Program state. Stock sampling sets depth zero, opacity to the color's
     * alpha / 255, tone zero and scalar zero. */
    double depth, opacity, tone;
    uint32_t scalar;
} NtParticleSample;
typedef struct NtParticleTrailOptions { NtTimeUs spacing_us; uint32_t samples; } NtParticleTrailOptions;

NtParticleEmitterOptions nt_particle_emitter_options_default(void);
NtResult nt_particle_emitter_create(const NtAllocator *allocator, const NtParticleEmitterOptions *options,
                                    NtParticleEmitter **out);
void nt_particle_emitter_destroy(NtParticleEmitter *emitter);
/* Sample live particles among the newest capacity scheduled births, in ID
 * order. NULL/zero queries the count. Insufficient capacity writes only
 * the required count. Other failures leave both outputs untouched. */
NtResult nt_particle_emitter_sample(const NtParticleEmitter *emitter, NtTimeUs now,
                                    NtParticleSample *samples, size_t capacity, size_t *count);
/* Pure analytic trajectory, independent of the presentation budget.
 * An unborn, expired or unscheduled ID gives alive=false and no sample. */
NtResult nt_particle_emitter_particle(const NtParticleEmitter *emitter, uint64_t id, NtTimeUs now,
                                      bool *alive, NtParticleSample *out);
/* Samples behind a live head with the given ID, oldest first. Does not
 * include the head or any time before birth. Uses the same buffer rules. */
NtResult nt_particle_emitter_trail(const NtParticleEmitter *emitter, uint64_t id, NtTimeUs now,
                                   NtParticleTrailOptions trail, NtParticleSample *samples,
                                   size_t capacity, size_t *count);
/* Next admitted birth, expiry or full-motion sample. A zero frame interval
 * selects 16 ms. No deadline beyond the representable clock is returned. */
NtResult nt_particle_emitter_deadline(const NtParticleEmitter *emitter, NtTimeUs now,
                                      NtMotionPolicy motion, NtTimeUs frame_interval_us, NtDeadline *out);

typedef struct NtParticlePaintOptions {
    NtByteView glyph;                   /* One display cell under width. */
    NtWidthPolicy width;
    NtParticleTrailOptions trail;
    double trail_opacity;
} NtParticlePaintOptions;
typedef struct NtParticleViewOptions {
    NtParticleEmitterOptions emitter;
    NtParticlePaintOptions paint;
    NtCellSize preferred;
    NtTimeUs frame_interval_us;
} NtParticleViewOptions;

NtParticlePaintOptions nt_particle_paint_options_default(void);
NtParticleViewOptions nt_particle_view_options_default(void);
/* Draw in component-local cell coordinates. Reduced motion keeps births
 * and expiry while using stationary birth positions and no trails. */
NtResult nt_particle_emitter_draw(const NtParticleEmitter *emitter, NtPaintContext *paint, NtTimeUs now,
                                  NtMotionPolicy motion, const NtParticlePaintOptions *options);
/* A timed leaf with owned emitter settings and glyph bytes. Set replaces
 * its complete configuration and keeps the latest observed motion policy. */
NtResult nt_particle_view_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                                const NtParticleViewOptions *options, NtNodeId *out);
NtResult nt_particle_view_set(NtTree *tree, NtNodeId node, const NtParticleViewOptions *options);

/* Programs: user formulas over the emitter's schedule, random source and
 * primitive painter. Each callback is optional and receives the context
 * below; a callback error stops the call that invoked it. */
typedef struct NtParticleContext {
    const NtParticleEmitterOptions *options;
    NtTimeUs now;
    uint64_t step;                     /* Stepped emitters: the current step. */
    const NtParticleState *state;      /* Stepped emitters: the particle being emitted. */
} NtParticleContext;
/* The emitter's unit draw: options->random, or the stock stream. */
NtResult nt_particle_random(const NtParticleContext *context, uint64_t id, uint64_t salt, double *out);

typedef enum NtParticlePrimitiveKind {
    NT_PARTICLE_PRIMITIVE_POINT,      /* A glyph stamped in the cell under from. */
    NT_PARTICLE_PRIMITIVE_SEGMENT     /* A braille line from from to to. */
} NtParticlePrimitiveKind;
typedef struct NtParticlePrimitive {
    NtParticlePrimitiveKind kind;
    uint32_t pass;                     /* Passes paint in ascending order. */
    double from[3], to[3];             /* Program-local coordinates. */
    double opacity, tone;
    uint32_t scalar;
} NtParticlePrimitive;
typedef struct NtParticleSink NtParticleSink;
/* Append in paint order within the primitive's pass. */
NtResult nt_particle_sink_add(NtParticleSink *sink, const NtParticlePrimitive *primitive);

typedef struct NtParticleLayerPaint NtParticleLayerPaint;
struct NtParticleProgram {
    void *context;
    /* Replace the stock sample of a scheduled, unexpired particle. Clearing
     * *alive omits it from sampling, counts, trails and painting. */
    NtResult (*evaluate)(void *context, const NtParticleContext *at, NtParticleSample *sample, bool *alive);
    /* Primitives that belong to the emitter as a whole, before any particle's. */
    NtResult (*emit_shared)(void *context, const NtParticleContext *at, NtParticleSink *sink);
    /* Primitives for one live particle. NULL emits a pass-zero point at
     * (x, y, depth) with the sample's scalar, opacity and tone. */
    NtResult (*emit)(void *context, const NtParticleContext *at, const NtParticleSample *sample,
                     NtParticleSink *sink);
    /* Direct painting after each pass's primitives: glows, cores, rings. */
    NtResult (*paint)(void *context, const NtParticleContext *at, uint32_t pass, NtCellLayer *layer,
                      const NtParticleLayerPaint *options);
    /* Stepped emitters. birth gives an ordinal's birth time, false past the
     * schedule; birth times never decrease. A time after the step being
     * run defers the ordinal to a later step and asks again then, so a
     * schedule can grow as it runs. spawn fills a new particle,
     * whose ordinal, slot and born_step are set. integrate advances one
     * live particle by one step; clearing *alive frees its slot. Required
     * for a stepped emitter: birth and spawn. */
    bool (*birth)(void *context, uint64_t ordinal, NtTimeUs *time_us);
    NtResult (*spawn)(void *context, const NtParticleContext *at, NtParticleState *state);
    NtResult (*integrate)(void *context, const NtParticleContext *at, NtParticleState *state, bool *alive);
    /* Settling. settle describes the deposit a settling particle makes,
     * prefilled with id serial + 1, surface zero, the state's position,
     * size, angle and user, unit mass, the normal (0, 1, 0) and the state
     * itself as particle; shape is the tile it opens, if it opens one,
     * prefilled zero. Clearing *accept drops the particle (NULL: as
     * prefilled). reemit adjusts the re-emission index of a tile (see
     * nt_particle_emitter_reemit); NULL keeps the copy as made. */
    NtResult (*settle)(void *context, const NtParticleContext *at, const NtParticleState *state,
                       struct NtDeposit *deposit, struct NtDepositShape *shape, bool *accept);
    NtResult (*reemit)(void *context, const NtParticleContext *at, const struct NtDepositTile *tile, uint64_t index,
                       NtParticleState *state);
};

/* Run a stepped emitter's steps due by now. Time only moves forward: an
 * earlier now does nothing. WRONG_PHASE for an analytic emitter. A stepped
 * emitter has no analytic schedule: sample, particle, trail, deadline and
 * draw return WRONG_PHASE for it, and views and effects refuse stepping;
 * read it with nt_particle_emitter_states or nt_particle_emitter_paint. */
NtResult nt_particle_emitter_advance(NtParticleEmitter *emitter, NtTimeUs now);
/* Live particles of a stepped emitter in slot order; buffer rules as
 * nt_particle_emitter_sample. */
NtResult nt_particle_emitter_states(const NtParticleEmitter *emitter, NtParticleState *states,
                                    size_t capacity, size_t *count);
/* Release count particles held by the stepping store's tile in slot, at
 * the current step, into the lowest free particle slots. Each starts as a
 * copy of the particle of the tile's first deposit with a new serial, born at the current step (so its first
 * integrate sees age one), not settled, at the given velocity; reemit then
 * adjusts it with indices released, released + 1, ...; it is quantized and
 * integrates like any particle. The store then takes count from the tile
 * (nt_deposits_take). All or nothing: WRONG_PHASE without a store,
 * OUT_OF_RANGE for no tile held in slot, a count above its count or fewer
 * free particle slots than count; a callback error undoes the call.
 * Births are unaffected. */
NtResult nt_particle_emitter_reemit(NtParticleEmitter *emitter, uint32_t slot, uint32_t count,
                                    const double velocity[3]);
/* A copy of state in the lowest free slot (written to slot, which may be
 * NULL): a new serial, born at the current step, not settled, quantized.
 * OUT_OF_RANGE with no slot free. */
NtResult nt_particle_emitter_insert(NtParticleEmitter *emitter, const NtParticleState *state, uint32_t *slot);
/* Free a live particle's slot. */
NtResult nt_particle_emitter_remove(NtParticleEmitter *emitter, uint32_t slot);
/* A stepped emitter's counters, which with its states (in slot order, as
 * nt_particle_emitter_states gives them) are all of its state. restore
 * replaces both; states must have ascending slots below the capacity. */
typedef struct NtParticleClock {
    uint64_t step, next_ordinal, next_serial;
    bool exhausted;                    /* birth reported the end of the schedule. */
} NtParticleClock;
NtResult nt_particle_emitter_clock(const NtParticleEmitter *emitter, NtParticleClock *out);
NtResult nt_particle_emitter_restore(NtParticleEmitter *emitter, const NtParticleClock *clock,
                                     const NtParticleState *states, size_t count);

/* Local coordinates to cell coordinates; false culls the vertex. */
typedef struct NtParticleProjector {
    bool (*project)(void *context, const double local[3], double cell[2]);
    void *context;
} NtParticleProjector;
/* Tone to ink. NULL with an empty palette uses the birth color. */
typedef struct NtParticleShader {
    NtRgba (*shade)(void *context, double tone);
    void *context;
} NtParticleShader;
struct NtParticleLayerPaint {
    double origin_x, origin_y;         /* Cell of local (0, 0) without a projector. */
    NtParticleProjector projector;
    NtParticleShader shader;
    NtPaletteView palette;             /* palette[floor(tone + 0.5) mod count]. */
    double weight;                     /* Multiplies every primitive's opacity. */
    uint32_t passes;                   /* Passes 0 to passes - 1 are painted. */
    uint32_t primitive_limit;          /* Zero selects 65536. */
    NtMixRules rules;
};
/* Weight one, one pass, origin zero, stock rules. */
NtParticleLayerPaint nt_particle_layer_paint_default(void);
/* The paint's own mappings, for program paint callbacks. */
NtResult nt_particle_layer_project(const NtParticleLayerPaint *paint, const double local[3],
                                   bool *visible, double cell[2]);
NtResult nt_particle_layer_ink(const NtParticleLayerPaint *paint, const NtParticleEmitterOptions *options,
                               double tone, NtRgba *out);
/* Sample live particles in ID order, collect shared then per-particle
 * primitives, and paint pass by pass onto the layer. A point stamps its
 * scalar at the floor of its projected cell; a segment is drawn only when
 * both ends project. Exceeding the limit returns OUT_OF_RANGE unpainted. */
NtResult nt_particle_emitter_paint(const NtParticleEmitter *emitter, NtTimeUs now, NtCellLayer *layer,
                                   const NtParticleLayerPaint *options);

#ifdef __cplusplus
}
#endif
#endif
