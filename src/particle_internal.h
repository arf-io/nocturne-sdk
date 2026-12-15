#ifndef NOCTURNE_INTERNAL_PARTICLE_H
#define NOCTURNE_INTERNAL_PARTICLE_H

#include <nocturne/particle_effect.h>

#include "allocator.h"

struct NtParticleEmitter {
    NtAllocator allocator;
    NtParticleEmitterOptions options;
    NtParticleEffectMotion motion;
    NtParticleState *states;           /* Stepped emitters: capacity slots. */
    bool *used;
    uint64_t step, next_ordinal;
    bool exhausted;
    uint64_t next_serial;
};
NtResult nt_particle_stepping_create(NtParticleEmitter *emitter);
void nt_particle_stepping_destroy(NtParticleEmitter *emitter);

typedef struct NtParticleRangeId { uint64_t first; size_t count; } NtParticleRangeId;
typedef struct NtParticleAge { NtTimeUs born, lifetime, age; } NtParticleAge;

NtResult nt_particle_options_validate(const NtParticleEmitterOptions *options);
NtResult nt_particle_effect_motion_validate(const NtParticleEffectMotion *motion);
NtResult nt_particle_glyph_validate(NtByteView glyph, NtWidthPolicy width);
NtResult nt_particle_paint_validate(const NtParticlePaintOptions *options);
NtResult nt_particle_trail_validate(NtParticleTrailOptions trail);
NtParticleRangeId nt_particle_recent(const NtParticleEmitter *emitter, NtTimeUs now);
bool nt_particle_alive(const NtParticleEmitter *emitter, uint64_t id, NtTimeUs now, NtParticleAge *out);
NtResult nt_particle_sample_age(const NtParticleEmitter *emitter, uint64_t id, NtParticleAge age,
                                 bool preserve_cell, NtParticleSample *out);
/* Stock sample, then the program's evaluate. A dead result leaves out untouched. */
NtResult nt_particle_evaluate(const NtParticleEmitter *emitter, uint64_t id, NtParticleAge age, NtTimeUs now,
                              bool preserve_cell, NtParticleSample *out, bool *alive);
uint32_t nt_particle_trail_count(NtParticleAge age, NtParticleTrailOptions trail);

/* Steps since born_step, which holds the low 32 bits of a step: exact for any
 * particle, whose life is a 32-bit count, however long the emitter has run. */
static inline uint32_t nt_particle_steps(uint64_t step, uint32_t born_step) { return (uint32_t)(step-born_step); }

#endif
