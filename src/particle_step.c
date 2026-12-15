#include "particle_internal.h"

#include <nocturne/deposit.h>

#include <math.h>
#include <string.h>

NT_DECLARE_ALIGNMENT(NtParticleState);
NT_DECLARE_ALIGNMENT(bool);

NtResult nt_particle_stepping_create(NtParticleEmitter *emitter)
{
    const size_t capacity = emitter->options.capacity;
    emitter->states = nt_allocate(&emitter->allocator,capacity*sizeof(NtParticleState),NT_ALIGNMENT(NtParticleState));
    emitter->used = nt_allocate(&emitter->allocator,capacity*sizeof(bool),NT_ALIGNMENT(bool));
    if (!emitter->states || !emitter->used) {
        nt_particle_stepping_destroy(emitter);
        return NT_RESULT_ALLOCATION_FAILED;
    }
    memset(emitter->used,0,capacity*sizeof(bool));
    return NT_RESULT_OK;
}

void nt_particle_stepping_destroy(NtParticleEmitter *emitter)
{
    const size_t capacity = emitter->options.capacity;
    nt_release(&emitter->allocator,emitter->states,capacity*sizeof(NtParticleState),NT_ALIGNMENT(NtParticleState));
    nt_release(&emitter->allocator,emitter->used,capacity*sizeof(bool),NT_ALIGNMENT(bool));
    emitter->states = NULL;
    emitter->used = NULL;
}

static double quantized(double v, const NtParticleStepping *stepping)
{
    if (!stepping->quantum) return v;
    if (stepping->limit) v = v < -stepping->limit ? -stepping->limit : v > stepping->limit ? stepping->limit : v;
    v *= stepping->quantum;
    return (double)(int64_t)(v+(v < 0 ? -.5 : .5))/stepping->quantum;
}

static void quantize(NtParticleState *state, const NtParticleStepping *stepping)
{
    for (int k = 0; k < 3; ++k) {
        state->position[k] = quantized(state->position[k],stepping);
        state->velocity[k] = quantized(state->velocity[k],stepping);
    }
}

static NtTimeUs step_time(uint64_t step, uint32_t rate)
{
    return step/rate*1000000+step%rate*1000000/rate;
}

/* A settled particle becomes the deposit program->settle describes. */
static NtResult settle(NtParticleEmitter *emitter, const NtParticleContext *context, const NtParticleState *state)
{
    const NtParticleProgram *program = emitter->options.program;
    NtDeposit deposit = {.id=state->serial+1,.surface=0,.position={state->position[0],state->position[1],state->position[2]},
                         .normal={0,1,0},.size=state->size,.angle=state->angle,.mass=1,.user=state->user,.particle=*state};
    NtDepositShape shape = {.vertex_count=0};
    bool accept = true;
    if (program->settle) {
        const NtResult result = program->settle(program->context,context,state,&deposit,&shape,&accept);
        if (result != NT_RESULT_OK) return result;
    }
    if (!accept) return NT_RESULT_OK;
    NtDepositOutcome outcome;
    return nt_deposits_add(emitter->options.stepping.deposits,&deposit,&shape,context->now,&outcome,NULL);
}

/* live: whether a particle is left. */
static NtResult run_step(NtParticleEmitter *emitter, bool *live)
{
    const NtParticleEmitterOptions *options = &emitter->options;
    const NtParticleProgram *program = options->program;
    const uint64_t step = ++emitter->step;
    const NtTimeUs now = step_time(step,options->stepping.rate);
    NtParticleContext context = {.options=options,.now=now,.step=step,.state=NULL};
    uint32_t cursor = 0;
    while (!emitter->exhausted) {
        NtTimeUs birth;
        if (!program->birth(program->context,emitter->next_ordinal,&birth)) {
            emitter->exhausted = true;
            break;
        }
        if (birth > now) break;
        while (cursor < options->capacity && emitter->used[cursor]) ++cursor;
        if (cursor == options->capacity) {
            ++emitter->next_ordinal;           /* No slot: the birth is rejected. */
            continue;
        }
        NtParticleState *state = &emitter->states[cursor];
        *state = (NtParticleState){.ordinal=emitter->next_ordinal,.slot=cursor,.born_step=(uint32_t)step,
                                   .life_steps=1};
        const NtResult result = program->spawn(program->context,&context,state);
        if (result != NT_RESULT_OK) return result;
        state->ordinal = emitter->next_ordinal++;
        state->serial = emitter->next_serial++;
        state->slot = cursor;
        quantize(state,&options->stepping);
        emitter->used[cursor++] = true;
    }
    for (uint32_t slot = 0; slot < options->capacity; ++slot) {
        if (!emitter->used[slot]) continue;
        NtParticleState *state = &emitter->states[slot];
        if (nt_particle_steps(step,state->born_step) >= state->life_steps) {
            emitter->used[slot] = false;
            continue;
        }
        if (!program->integrate) { *live = true; continue; }
        bool alive = true;
        state->settled = false;
        const NtResult result = program->integrate(program->context,&context,state,&alive);
        if (result != NT_RESULT_OK) return result;
        if (!alive && state->settled && options->stepping.deposits) {
            const NtResult settled = settle(emitter,&context,state);
            if (settled != NT_RESULT_OK) return settled;
        }
        if (!alive) {
            emitter->used[slot] = false;
            continue;
        }
        quantize(state,&options->stepping);
        *live = true;
    }
    return NT_RESULT_OK;
}

NtResult nt_particle_emitter_advance(NtParticleEmitter *emitter, NtTimeUs now)
{
    if (!emitter) return NT_RESULT_INVALID_ARGUMENT;
    const uint32_t rate = emitter->options.stepping.rate;
    if (!rate || !emitter->states) return NT_RESULT_WRONG_PHASE;
    if (now > (UINT64_MAX-1)/rate) return NT_RESULT_OUT_OF_RANGE;
    const uint64_t desired = ((now+1)*rate-1)/1000000;
    while (emitter->step < desired) {
        bool live = false;
        const NtResult result = run_step(emitter,&live);
        if (result != NT_RESULT_OK) return result;
        /* Nothing lives and nothing more is born: the steps left do nothing. */
        if (!live && emitter->exhausted) emitter->step = desired;
    }
    return NT_RESULT_OK;
}

NtResult nt_particle_emitter_states(const NtParticleEmitter *emitter, NtParticleState *states,
                                    size_t capacity, size_t *count)
{
    if (!emitter || !count || (!states && capacity)) return NT_RESULT_INVALID_ARGUMENT;
    if (!emitter->states) return NT_RESULT_WRONG_PHASE;
    size_t live = 0;
    for (uint32_t slot = 0; slot < emitter->options.capacity; ++slot) live += emitter->used[slot];
    *count = live;
    if (!states) return NT_RESULT_OK;
    if (capacity < live) return NT_RESULT_INSUFFICIENT_BUFFER;
    size_t k = 0;
    for (uint32_t slot = 0; slot < emitter->options.capacity; ++slot)
        if (emitter->used[slot]) states[k++] = emitter->states[slot];
    return NT_RESULT_OK;
}

NtResult nt_particle_emitter_reemit(NtParticleEmitter *emitter, uint32_t slot, uint32_t count,
                                    const double velocity[3])
{
    if (!emitter || !count || !velocity || !isfinite(velocity[0]) || !isfinite(velocity[1]) ||
        !isfinite(velocity[2]))
        return NT_RESULT_INVALID_ARGUMENT;
    if (!emitter->states || !emitter->options.stepping.deposits) return NT_RESULT_WRONG_PHASE;
    const NtParticleEmitterOptions *options = &emitter->options;
    bool held = false;
    NtDepositTile tile;
    const NtResult read = nt_deposits_tile(options->stepping.deposits,slot,&held,&tile);
    if (read != NT_RESULT_OK && read != NT_RESULT_OUT_OF_RANGE) return read;
    if (read == NT_RESULT_OUT_OF_RANGE || !held || count > tile.count) return NT_RESULT_OUT_OF_RANGE;
    uint32_t available = 0;
    for (uint32_t i = 0; i < options->capacity && available < count; ++i) available += !emitter->used[i];
    if (available < count) return NT_RESULT_OUT_OF_RANGE;
    const NtParticleProgram *program = options->program;
    const uint64_t serial = emitter->next_serial;
    NtParticleContext context = {.options=options,.now=step_time(emitter->step,options->stepping.rate),.step=emitter->step,.state=NULL};
    uint32_t cursor = 0, made = 0;
    NtResult result = NT_RESULT_OK;
    while (made < count) {
        while (emitter->used[cursor]) ++cursor;
        NtParticleState *state = &emitter->states[cursor];
        *state = tile.first.particle;
        state->slot = cursor;
        state->serial = emitter->next_serial++;
        state->born_step = (uint32_t)emitter->step;
        state->settled = false;
        for (int k = 0; k < 3; ++k) state->velocity[k] = velocity[k];
        context.state = state;
        if (program->reemit) result = program->reemit(program->context,&context,&tile,tile.released+made,state);
        if (result != NT_RESULT_OK) break;
        quantize(state,&options->stepping);
        emitter->used[cursor++] = true;
        ++made;
    }
    if (result == NT_RESULT_OK) result = nt_deposits_take(options->stepping.deposits,slot,count);
    if (result != NT_RESULT_OK) {
        for (uint32_t i = 0; i < options->capacity && made; ++i)
            if (emitter->used[i] && emitter->states[i].serial >= serial) {
                emitter->used[i] = false;
                --made;
            }
        emitter->next_serial = serial;
        return result;
    }
    return NT_RESULT_OK;
}

NtResult nt_particle_emitter_insert(NtParticleEmitter *emitter, const NtParticleState *state, uint32_t *slot)
{
    if (!emitter || !state) return NT_RESULT_INVALID_ARGUMENT;
    if (!emitter->states) return NT_RESULT_WRONG_PHASE;
    uint32_t cursor = 0;
    while (cursor < emitter->options.capacity && emitter->used[cursor]) ++cursor;
    if (cursor == emitter->options.capacity) return NT_RESULT_OUT_OF_RANGE;
    NtParticleState *p = &emitter->states[cursor];
    *p = *state;
    p->slot = cursor;
    p->serial = emitter->next_serial++;
    p->born_step = (uint32_t)emitter->step;
    p->settled = false;
    quantize(p,&emitter->options.stepping);
    emitter->used[cursor] = true;
    if (slot) *slot = cursor;
    return NT_RESULT_OK;
}

NtResult nt_particle_emitter_remove(NtParticleEmitter *emitter, uint32_t slot)
{
    if (!emitter) return NT_RESULT_INVALID_ARGUMENT;
    if (!emitter->states) return NT_RESULT_WRONG_PHASE;
    if (slot >= emitter->options.capacity || !emitter->used[slot]) return NT_RESULT_OUT_OF_RANGE;
    emitter->used[slot] = false;
    return NT_RESULT_OK;
}

NtResult nt_particle_emitter_clock(const NtParticleEmitter *emitter, NtParticleClock *out)
{
    if (!emitter || !out) return NT_RESULT_INVALID_ARGUMENT;
    if (!emitter->states) return NT_RESULT_WRONG_PHASE;
    *out = (NtParticleClock){.step=emitter->step,.next_ordinal=emitter->next_ordinal,.next_serial=emitter->next_serial,
                             .exhausted=emitter->exhausted};
    return NT_RESULT_OK;
}

NtResult nt_particle_emitter_restore(NtParticleEmitter *emitter, const NtParticleClock *clock,
                                     const NtParticleState *states, size_t count)
{
    if (!emitter || !clock || (!states && count)) return NT_RESULT_INVALID_ARGUMENT;
    if (!emitter->states) return NT_RESULT_WRONG_PHASE;
    const uint32_t capacity = emitter->options.capacity;
    for (size_t i = 0; i < count; ++i) {
        if (states[i].slot >= capacity || (i && states[i].slot <= states[i-1].slot)) return NT_RESULT_INVALID_ARGUMENT;
        for (int k = 0; k < 3; ++k)
            if (!isfinite(states[i].position[k]) || !isfinite(states[i].velocity[k])) return NT_RESULT_INVALID_ARGUMENT;
    }
    memset(emitter->used,0,capacity*sizeof(bool));
    for (size_t i = 0; i < count; ++i) {
        emitter->states[states[i].slot] = states[i];
        emitter->used[states[i].slot] = true;
    }
    emitter->step = clock->step;
    emitter->next_ordinal = clock->next_ordinal;
    emitter->next_serial = clock->next_serial;
    emitter->exhausted = clock->exhausted;
    return NT_RESULT_OK;
}
