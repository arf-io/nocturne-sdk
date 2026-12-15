/* The simulation scene object: its definition, reconciliation by id,
 * fixed steps in a stated order and its weather program. */
#include "simulation_view_internal.h"
#include "nt_math.h"

#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

NT_DECLARE_ALIGNMENT(NtSimulation);

/* ---- Definitions ------------------------------------------------------ */

static void *dup(const NtAllocator *a, const void *from, size_t count, size_t size, NtResult *r)
{
    if (*r || !count) return NULL;
    if (count > SIZE_MAX/size) { *r = NT_RESULT_OUT_OF_RANGE; return NULL; }
    void *to = nt_heap_alloc(a,count*size);
    if (!to) { *r = NT_RESULT_ALLOCATION_FAILED; return NULL; }
    memcpy(to,from,count*size);
    return to;
}

static void def_free(const NtAllocator *a, SimDefinition *d)
{
    void *arrays[] = {d->environment,d->triangles,d->surfaces,d->waves,d->thickness,d->changes,d->flows,d->stages,
                      d->rates,d->sinks,d->bodies,d->hulls,d->hull_vertices,d->hull_triangles,d->emitters,d->colliders};
    for (size_t i = 0; i < sizeof arrays/sizeof *arrays; ++i) nt_heap_free(a,arrays[i]);
    memset(d,0,sizeof(*d));
}

static bool finite3(NtVec3 v) { return isfinite(v.x) && isfinite(v.y) && isfinite(v.z); }
static bool valid_sampling(NtSamplingMode m) { return m >= NT_SAMPLE_CELL && m <= NT_SAMPLE_HYBRID; }

static NtResult validate(const NtSimulationOptions *o)
{
    if (!o) return NT_RESULT_INVALID_ARGUMENT;
    if ((o->triangle_count && !o->triangles) || (o->surface_count && !o->surfaces) ||
        (o->thickness_count && !o->thickness) || (o->flow_count && !o->flows) || (o->sink_count && !o->sinks) ||
        (o->body_count && !o->bodies) || (o->emitter_count && !o->emitters) ||
        (o->environment_count && !o->environment)) return NT_RESULT_INVALID_ARGUMENT;
    if (o->triangle_count > NT_SIM_MAX_TRIANGLES || o->surface_count > NT_SIM_MAX_SURFACES ||
        o->flow_count > NT_SIM_MAX_FLOWS || o->sink_count > NT_SIM_MAX_SINKS || o->body_count > NT_SIM_MAX_BODIES ||
        o->emitter_count > NT_SIM_MAX_EMITTERS || o->thickness_count > NT_SIM_MAX_SURFACES ||
        o->particle_capacity > NT_SIM_MAX_PARTICLES) return NT_RESULT_OUT_OF_RANGE;
    if (!nt_math_valid(&o->math) || !nt_math_valid(&o->wave_math) || !valid_sampling(o->sampling) ||
        !valid_sampling(o->mesh_sampling) || !valid_sampling(o->floor.sampling) || !isfinite(o->quantum) ||
        o->quantum < 0 || !isfinite(o->limit) || o->limit < 0) return NT_RESULT_INVALID_ARGUMENT;
    for (size_t i = 0; i < o->triangle_count; ++i) {
        const NtSimTriangle *t = &o->triangles[i];
        if (!finite3(t->vertices[0]) || !finite3(t->vertices[1]) || !finite3(t->vertices[2]) || !isfinite(t->alpha) ||
            t->surface > NT_SIM_MAX_SURFACES) return NT_RESULT_INVALID_ARGUMENT;
    }
    for (size_t i = 0; i < o->surface_count; ++i) {
        const NtSimSurface *q = &o->surfaces[i];
        if (!q->id || q->id > NT_SIM_MAX_SURFACES || (q->wave_count && !q->waves) || q->wave_count > NT_WATER_MAX_WAVES)
            return NT_RESULT_INVALID_ARGUMENT;
        for (size_t j = 0; j < i; ++j) if (o->surfaces[j].id == q->id) return NT_RESULT_INVALID_ARGUMENT;
        if (q->flow && !(q->reference_flux > 0)) return NT_RESULT_INVALID_ARGUMENT;
    }
    for (size_t i = 0; i < o->flow_count; ++i) {
        const NtSimFlow *f = &o->flows[i];
        if (!f->id || (f->stage_count && !f->stages) || f->stage_count > NT_FLOW_MAX_STAGES - 1 ||
            (f->rate_count && !f->rates) || f->rate_count > NT_SIM_MAX_RATES) return NT_RESULT_INVALID_ARGUMENT;
        for (size_t j = 0; j < i; ++j) if (o->flows[j].id == f->id) return NT_RESULT_INVALID_ARGUMENT;
        for (size_t k = 1; k < f->rate_count; ++k) if (f->rates[k].at_us <= f->rates[k-1].at_us) return NT_RESULT_INVALID_ARGUMENT;
    }
    for (size_t i = 0; i < o->surface_count; ++i) {
        const NtSimSurface *q = &o->surfaces[i];
        if (!q->flow) continue;
        size_t k = 0;
        while (k < o->flow_count && o->flows[k].id != q->flow) ++k;
        if (k == o->flow_count || q->flow_stage >= o->flows[k].stage_count) return NT_RESULT_INVALID_ARGUMENT;
    }
    for (size_t i = 0; i < o->thickness_count; ++i) {
        const NtSimThickness *v = &o->thickness[i];
        size_t k = 0;
        while (k < o->surface_count && o->surfaces[k].id != v->surface) ++k;
        if (k == o->surface_count || !o->surfaces[k].flow || (v->change_count && !v->changes) ||
            v->change_count > NT_SIM_MAX_CHANGES) return NT_RESULT_INVALID_ARGUMENT;
        for (size_t j = 0; j < i; ++j) if (o->thickness[j].surface == v->surface) return NT_RESULT_INVALID_ARGUMENT;
    }
    for (size_t i = 0; i < o->sink_count; ++i) {
        const NtSimSink *k = &o->sinks[i];
        bool surface = false, flow = false;
        for (size_t j = 0; j < o->surface_count; ++j) surface |= o->surfaces[j].id == k->surface;
        for (size_t j = 0; j < o->flow_count; ++j) flow |= o->flows[j].id == k->flow;
        if (!surface || !flow || !(k->fraction > 0 && k->fraction <= 1) || !(k->capacity > 0))
            return NT_RESULT_INVALID_ARGUMENT;
        for (size_t j = 0; j < i; ++j) if (o->sinks[j].surface == k->surface) return NT_RESULT_INVALID_ARGUMENT;
    }
    for (size_t i = 0; i < o->body_count; ++i) {
        const NtSimBody *b = &o->bodies[i];
        if (!b->id || !finite3(b->position) || !finite3(b->velocity)) return NT_RESULT_INVALID_ARGUMENT;
        for (size_t j = 0; j < i; ++j) if (o->bodies[j].id == b->id) return NT_RESULT_INVALID_ARGUMENT;
        if (b->hull && (!b->hull->vertices || !b->hull->triangles || b->hull->vertex_count > NT_HULL_MAX_VERTICES ||
                        b->hull->triangle_count > NT_HULL_MAX_TRIANGLES)) return NT_RESULT_INVALID_ARGUMENT;
        /* A hull turns by torque over inertia: an axis of none cannot be stepped. */
        if (b->hull && (!finite3(b->hull->inertia) || !(b->hull->inertia.x > 0) || !(b->hull->inertia.y > 0) ||
                        !(b->hull->inertia.z > 0))) return NT_RESULT_INVALID_ARGUMENT;
    }
    for (size_t i = 0; i < o->emitter_count; ++i) {
        const NtSimEmitter *e = &o->emitters[i];
        if (!e->id || e->shape > NT_SIM_SHAPE_ELLIPSOID || e->contact > NT_SIM_CONTACT_SPLASH ||
            e->ending > NT_SIM_ENDING_DISPERSE || (e->collider_count && !e->colliders) ||
            e->collider_count > NT_SIM_MAX_COLLIDERS || !valid_sampling(e->sampling) || !isfinite(e->rate) ||
            e->rate < 0 || (e->rate > 0 && e->count) || e->life_max_us < e->life_min_us || e->size_max < e->size_min ||
            (e->spray_flow && !(e->particle_volume > 0))) return NT_RESULT_INVALID_ARGUMENT;
        for (size_t j = 0; j < i; ++j) if (o->emitters[j].id == e->id) return NT_RESULT_INVALID_ARGUMENT;
        if (e->spray_flow) {
            bool flow = false;
            for (size_t j = 0; j < o->flow_count; ++j) flow |= o->flows[j].id == e->spray_flow;
            if (!flow) return NT_RESULT_INVALID_ARGUMENT;
        }
    }
    return NT_RESULT_OK;
}

static NtResult def_copy(const NtAllocator *a, const NtSimulationOptions *o, SimDefinition *d)
{
    memset(d,0,sizeof(*d));
    NtResult r = validate(o);
    if (r) return r;
    d->o = *o;
    size_t waves = 0, changes = 0, stages = 0, rates = 0, hulls = 0, vertices = 0, faces = 0, colliders = 0;
    for (size_t i = 0; i < o->surface_count; ++i) waves += o->surfaces[i].wave_count;
    for (size_t i = 0; i < o->thickness_count; ++i) changes += o->thickness[i].change_count;
    for (size_t i = 0; i < o->flow_count; ++i) { stages += o->flows[i].stage_count; rates += o->flows[i].rate_count; }
    for (size_t i = 0; i < o->body_count; ++i)
        if (o->bodies[i].hull) {
            ++hulls;
            vertices += o->bodies[i].hull->vertex_count;
            faces += o->bodies[i].hull->triangle_count;
        }
    for (size_t i = 0; i < o->emitter_count; ++i) colliders += o->emitters[i].collider_count;
    d->environment = dup(a,o->environment,o->environment_count,sizeof(NtBackdropLayer),&r);
    d->triangles = dup(a,o->triangles,o->triangle_count,sizeof(NtSimTriangle),&r);
    d->surfaces = dup(a,o->surfaces,o->surface_count,sizeof(NtSimSurface),&r);
    d->thickness = dup(a,o->thickness,o->thickness_count,sizeof(NtSimThickness),&r);
    d->flows = dup(a,o->flows,o->flow_count,sizeof(NtSimFlow),&r);
    d->sinks = dup(a,o->sinks,o->sink_count,sizeof(NtSimSink),&r);
    d->bodies = dup(a,o->bodies,o->body_count,sizeof(NtSimBody),&r);
    d->emitters = dup(a,o->emitters,o->emitter_count,sizeof(NtSimEmitter),&r);
    if (!r && waves && !(d->waves = nt_heap_alloc(a,waves*sizeof(NtAngularWave)))) r = NT_RESULT_ALLOCATION_FAILED;
    if (!r && changes && !(d->changes = nt_heap_alloc(a,changes*sizeof(NtSimSectionChange)))) r = NT_RESULT_ALLOCATION_FAILED;
    if (!r && stages && !(d->stages = nt_heap_alloc(a,stages*sizeof(NtFlowStage)))) r = NT_RESULT_ALLOCATION_FAILED;
    if (!r && rates && !(d->rates = nt_heap_alloc(a,rates*sizeof(NtSimRate)))) r = NT_RESULT_ALLOCATION_FAILED;
    if (!r && hulls && !(d->hulls = nt_heap_alloc(a,hulls*sizeof(NtSimHull)))) r = NT_RESULT_ALLOCATION_FAILED;
    if (!r && vertices && !(d->hull_vertices = nt_heap_alloc(a,vertices*sizeof(NtVec3)))) r = NT_RESULT_ALLOCATION_FAILED;
    if (!r && faces && !(d->hull_triangles = nt_heap_alloc(a,faces*sizeof(NtHullTriangle)))) r = NT_RESULT_ALLOCATION_FAILED;
    if (!r && colliders && !(d->colliders = nt_heap_alloc(a,colliders*sizeof(uint32_t)))) r = NT_RESULT_ALLOCATION_FAILED;
    if (r) { def_free(a,d); return r; }
    size_t at = 0;
    for (size_t i = 0; i < o->surface_count; ++i) {
        const size_t n = o->surfaces[i].wave_count;
        if (n) memcpy(d->waves+at,o->surfaces[i].waves,n*sizeof(NtAngularWave));
        d->surfaces[i].waves = n ? d->waves+at : NULL;
        at += n;
    }
    at = 0;
    for (size_t i = 0; i < o->thickness_count; ++i) {
        const size_t n = o->thickness[i].change_count;
        if (n) memcpy(d->changes+at,o->thickness[i].changes,n*sizeof(NtSimSectionChange));
        d->thickness[i].changes = n ? d->changes+at : NULL;
        at += n;
    }
    size_t sa = 0, ra = 0;
    for (size_t i = 0; i < o->flow_count; ++i) {
        const size_t ns = o->flows[i].stage_count, nr = o->flows[i].rate_count;
        if (ns) memcpy(d->stages+sa,o->flows[i].stages,ns*sizeof(NtFlowStage));
        if (nr) memcpy(d->rates+ra,o->flows[i].rates,nr*sizeof(NtSimRate));
        d->flows[i].stages = ns ? d->stages+sa : NULL;
        d->flows[i].rates = nr ? d->rates+ra : NULL;
        sa += ns;
        ra += nr;
    }
    size_t h = 0, va = 0, fa = 0;
    for (size_t i = 0; i < o->body_count; ++i) {
        if (!o->bodies[i].hull) continue;
        const NtSimHull *src = o->bodies[i].hull;
        d->hulls[h] = *src;
        if (src->vertex_count) memcpy(d->hull_vertices+va,src->vertices,src->vertex_count*sizeof(NtVec3));
        if (src->triangle_count) memcpy(d->hull_triangles+fa,src->triangles,src->triangle_count*sizeof(NtHullTriangle));
        d->hulls[h].vertices = src->vertex_count ? d->hull_vertices+va : NULL;
        d->hulls[h].triangles = src->triangle_count ? d->hull_triangles+fa : NULL;
        d->bodies[i].hull = &d->hulls[h++];
        va += src->vertex_count;
        fa += src->triangle_count;
    }
    at = 0;
    for (size_t i = 0; i < o->emitter_count; ++i) {
        const size_t n = o->emitters[i].collider_count;
        if (n) memcpy(d->colliders+at,o->emitters[i].colliders,n*sizeof(uint32_t));
        d->emitters[i].colliders = n ? d->colliders+at : NULL;
        at += n;
    }
    d->o.environment = d->environment;
    d->o.triangles = d->triangles;
    d->o.surfaces = d->surfaces;
    d->o.thickness = d->thickness;
    d->o.flows = d->flows;
    d->o.sinks = d->sinks;
    d->o.bodies = d->bodies;
    d->o.emitters = d->emitters;
    return NT_RESULT_OK;
}

/* ---- Lookups ---------------------------------------------------------- */

const NtSimSurface *sim_surface(const NtSimulation *s, uint32_t id)
{
    return id && id <= NT_SIM_MAX_SURFACES && s->surfaces[id].used ? &s->def.surfaces[s->surfaces[id].index] : NULL;
}

const NtSimFlow *sim_flow(const NtSimulation *s, uint32_t id)
{
    for (size_t i = 0; i < s->def.o.flow_count; ++i) if (s->def.flows[i].id == id) return &s->def.flows[i];
    return NULL;
}

const NtSimSink *sim_sink(const NtSimulation *s, uint32_t surface)
{
    for (size_t i = 0; i < s->def.o.sink_count; ++i) if (s->def.sinks[i].surface == surface) return &s->def.sinks[i];
    return NULL;
}

/* The flow's rate history as inputs, with extra stages appended. */
static NtResult flow_sample(const NtSimFlow *f, const NtFlowStage *extra, size_t extra_count, NtTimeUs t,
                            NtFlowSample *out)
{
    NtFlowStage stages[NT_FLOW_MAX_STAGES];
    NtFlowInput inputs[NT_SIM_MAX_RATES];
    if (f->stage_count+extra_count > NT_FLOW_MAX_STAGES || f->rate_count > NT_FLOW_MAX_INPUTS) return NT_RESULT_OUT_OF_RANGE;
    if (f->stage_count) memcpy(stages,f->stages,f->stage_count*sizeof(NtFlowStage));
    if (extra_count) memcpy(stages+f->stage_count,extra,extra_count*sizeof(NtFlowStage));
    for (size_t k = 0; k < f->rate_count; ++k)
        inputs[k] = (NtFlowInput){.begin_us=f->rates[k].at_us,.end_us=k+1 < f->rate_count ? f->rates[k+1].at_us : UINT64_MAX,
                                  .rate=f->rates[k].rate};
    const NtFlow flow = {.stages=stages,.stage_count=f->stage_count+extra_count,.inputs=inputs,.input_count=f->rate_count,
                         .method=f->method,.series_terms=f->series_terms,.scaling_norm=f->scaling_norm};
    return nt_flow_sample(&flow,t,out);
}

NtResult sim_flow_at(const NtSimFlow *flow, NtTimeUs t, NtFlowSample *out)
{
    return flow_sample(flow,NULL,0,t,out);
}

/* A sink: received from creation, stored through a reservoir
 * of the evaporation time less what was stored at creation, decayed. */
static NtResult sink_raw(const NtSimulation *s, const NtSimSink *k, const NtSimFlow *f, NtTimeUs t, double *received,
                         double *stored)
{
    (void)s;
    NtFlowSample sample;
    const NtFlowStage evaporation = {.transit_us=0,.residence_us=k->evaporation_us};
    NtResult r = flow_sample(f,&evaporation,k->evaporation_us ? 1 : 0,t,&sample);
    if (r) return r;
    *received = sample.ports[f->stage_count].volume;
    *stored = k->evaporation_us ? sample.retained[f->stage_count] : *received;
    return NT_RESULT_OK;
}

NtResult sim_sink_at(const NtSimulation *s, const NtSimSink *k, NtTimeUs t, double out[3])
{
    const NtSimFlow *f = sim_flow(s,k->flow);
    if (!f) return NT_RESULT_INVALID_ARGUMENT;
    double received, stored, first_received = 0, first_stored = 0;
    NtResult r = sink_raw(s,k,f,t,&received,&stored);
    if (!r && k->created_us) r = sink_raw(s,k,f,k->created_us,&first_received,&first_stored);
    if (r) return r;
    if (k->created_us) {
        received = sv_clamp(received-first_received,0,1e12);
        if (k->evaporation_us) {
            /* What was stored at creation leaves through the same reservoir. */
            const NtSimFlow unit = {.stages=(const NtFlowStage[]){{.transit_us=0,.residence_us=k->evaporation_us}},.stage_count=1,
                                    .rates=(const NtSimRate[]){{.at_us=0,.rate=1}},.rate_count=1,.method=f->method,
                                    .series_terms=f->series_terms,.scaling_norm=f->scaling_norm};
            NtFlowSample decay;
            r = flow_sample(&unit,NULL,0,t >= k->created_us ? t-k->created_us : 0,&decay);
            if (r) return r;
            stored = sv_clamp(stored-first_stored*(1-decay.ports[1].rate),0,received);
        } else stored = received;
    }
    const double wet = stored*k->fraction/k->capacity;
    out[0] = received*k->fraction;
    out[1] = stored*k->fraction;
    out[2] = wet < 0 ? 0 : wet > 1 ? 1 : wet;
    return NT_RESULT_OK;
}

NtResult sim_section_at(const NtSimulation *s, int index, NtTimeUs t, NtFlowSection *out, double *rate,
                        NtFlowSectionSample *sample)
{
    const NtSimThickness *v = &s->def.thickness[index];
    const NtSimSurface *q = sim_surface(s,v->surface);
    const NtSimFlow *f = q ? sim_flow(s,q->flow) : NULL;
    if (!f) return NT_RESULT_INVALID_ARGUMENT;
    NtFlowSection section = v->section;
    for (size_t i = 0; i < v->change_count; ++i)
        if (v->changes[i].at_us <= t) {
            if (v->changes[i].width) section.width = v->changes[i].width;
            if (v->changes[i].speed) section.speed = v->changes[i].speed;
        }
    NtFlowSample flow;
    NtResult r = sim_flow_at(f,t,&flow);
    if (!r && sample) r = nt_flow_section_sample(&section,flow.ports[q->flow_stage+1].rate,sample);
    if (r) return r;
    if (out) *out = section;
    if (rate) *rate = flow.ports[q->flow_stage+1].rate;
    return NT_RESULT_OK;
}

/* ---- Draws ------------------------------------------------------------ */

double sim_draw(const NtSimulation *s, uint32_t seed, uint64_t index, uint32_t salt)
{
    const NtParticleRandom *random = &s->def.o.random;
    if (random->unit) {
        const double v = random->unit(random->context,seed,index,salt);
        return v >= 0 && v < 1 ? v : 0;
    }
    const NtParticleEmitterOptions options = {.seed=seed};
    const NtParticleContext at = {.options=&options};
    double v = 0;
    return nt_particle_random(&at,index,salt,&v) == NT_RESULT_OK ? v : 0;
}

static double signed_draw(const NtSimulation *s, uint32_t seed, uint64_t index, uint32_t salt)
{
    return sim_draw(s,seed,index,salt)*2-1;
}

static NtVec3 draw_direction(const NtSimulation *s, uint32_t seed, uint64_t index)
{
    return sv_unit(&s->def.o.math,(NtVec3){signed_draw(s,seed,index,100),signed_draw(s,seed,index,101),
                                          signed_draw(s,seed,index,102)});
}

static double ms(const NtMath *m, double degrees) { return nt_math_sin(m,degrees); }
static double mc(const NtMath *m, double degrees) { return nt_math_cos(m,degrees); }

NtVec3 sim_wind(const NtSimulation *s, const NtSimEmitter *e, NtVec3 p, double time)
{
    const NtMath *m = &s->def.o.math;
    const double scale = e->wind_scale ? e->wind_scale : 12, period = e->wind_period ? e->wind_period : 6;
    const double phase = (p.x+p.z*.63)/scale*180+time/period*360;
    return sv_add(e->wind,(NtVec3){ms(m,phase)*e->wind_variation.x,ms(m,phase*.73+91)*e->wind_variation.y,
                                   ms(m,phase*.87-37)*e->wind_variation.z});
}

void sim_basis(const NtMath *math, NtVec3 n, NtVec3 *tangent, NtVec3 *bitangent)
{
    const NtVec3 reference = fabs(n.y) > .9 ? (NtVec3){0,0,1} : (NtVec3){0,1,0};
    *tangent = sv_unit(math,sv_cross(n,reference));
    *bitangent = sv_unit(math,sv_cross(n,*tangent));
}

/* ---- Mesh ------------------------------------------------------------- */

/* The triangles, with each volume's tops and walls appended in order. */
static NtResult build_mesh(const NtAllocator *a, const SimDefinition *d, SimTriangle **out, size_t *count)
{
    size_t n = d->o.triangle_count, capacity = n;
    for (size_t v = 0; v < d->o.thickness_count; ++v) {
        size_t sources = 0;
        for (size_t i = 0; i < d->o.triangle_count; ++i) sources += d->triangles[i].surface == d->thickness[v].surface;
        capacity += sources*7;
    }
    if (capacity > NT_SIM_MAX_TRIANGLES) return NT_RESULT_OUT_OF_RANGE;
    SimTriangle *mesh = capacity ? nt_heap_zalloc(a,capacity*sizeof(SimTriangle)) : NULL;
    if (capacity && !mesh) return NT_RESULT_ALLOCATION_FAILED;
    for (size_t i = 0; i < n; ++i) mesh[i] = (SimTriangle){.t=d->triangles[i],.thickness=-1};
    NtResult r = NT_RESULT_OK;
    for (size_t v = 0; v < d->o.thickness_count && !r; ++v) {
        const NtSimThickness *t = &d->thickness[v];
        NtWaterTriangle sources[NT_FLOW_PRISM_MAX_SOURCES];
        size_t index[NT_FLOW_PRISM_MAX_SOURCES], k = 0;
        for (size_t i = 0; i < n; ++i)
            if (mesh[i].t.surface == t->surface) {
                if (k == NT_FLOW_PRISM_MAX_SOURCES) { r = NT_RESULT_OUT_OF_RANGE; break; }
                sources[k] = (NtWaterTriangle){.vertices={mesh[i].t.vertices[0],mesh[i].t.vertices[1],mesh[i].t.vertices[2]}};
                index[k++] = i;
            }
        if (r) break;
        NtFlowPrismFace *faces = nt_heap_alloc(a,(k*8+1)*sizeof(NtFlowPrismFace));
        if (!faces) { r = NT_RESULT_ALLOCATION_FAILED; break; }
        size_t made = 0;
        r = nt_flow_prism(sources,k,t->direction,t->section.maximum_depth,faces,k*8+1,&made);
        if (!r && n+made-k > capacity) r = NT_RESULT_OUT_OF_RANGE;
        for (size_t i = 0; !r && i < made; ++i) {
            const size_t slot = i < k ? index[i] : n++;
            const NtSimTriangle source = mesh[index[faces[i].source]].t;
            mesh[slot] = (SimTriangle){.t={.vertices={faces[i].vertices[0],faces[i].vertices[1],faces[i].vertices[2]},
                                           .color=source.color,.alpha=source.alpha,.surface=t->surface},
                                       .prism=true,.face=faces[i],.thickness=(int)v};
        }
        nt_heap_free(a,faces);
    }
    if (r) { nt_heap_free(a,mesh); return r; }
    *out = mesh;
    *count = n;
    return NT_RESULT_OK;
}

static bool same_vec(NtVec3 a, NtVec3 b)
{
    return a.x == b.x && a.y == b.y && a.z == b.z;
}

static bool same_mesh(const SimDefinition *a, const SimDefinition *b)
{
    if (a->o.triangle_count != b->o.triangle_count || a->o.thickness_count != b->o.thickness_count) return false;
    /* Structure padding can differ between otherwise identical definitions. */
    for (size_t i = 0; i < a->o.triangle_count; ++i) {
        const NtSimTriangle *x = &a->triangles[i], *y = &b->triangles[i];
        if (x->surface != y->surface || x->alpha != y->alpha ||
            x->color.red != y->color.red || x->color.green != y->color.green ||
            x->color.blue != y->color.blue || x->color.alpha != y->color.alpha) return false;
        for (size_t k = 0; k < 3; ++k) if (!same_vec(x->vertices[k],y->vertices[k])) return false;
    }
    for (size_t i = 0; i < a->o.thickness_count; ++i) {
        const NtSimThickness *x = &a->thickness[i], *y = &b->thickness[i];
        if (x->surface != y->surface || x->section.width != y->section.width || x->section.speed != y->section.speed ||
            x->section.maximum_depth != y->section.maximum_depth || !same_vec(x->direction,y->direction)) return false;
    }
    return true;
}

/* Each emitter collides with its surfaces' triangles, in mesh order. */
static NtResult build_colliders(NtSimulation *s, SimEmitter *e)
{
    nt_heap_free(&s->allocator,e->colliders);
    nt_heap_free(&s->allocator,e->collider_mesh);
    e->colliders = NULL;
    e->collider_mesh = NULL;
    e->collider_count = 0;
    if (!e->def.collider_count || !s->mesh_count) return NT_RESULT_OK;
    e->colliders = nt_heap_alloc(&s->allocator,s->mesh_count*sizeof(NtSurfaceCollider));
    e->collider_mesh = nt_heap_alloc(&s->allocator,s->mesh_count*sizeof(size_t));
    if (!e->colliders || !e->collider_mesh) return NT_RESULT_ALLOCATION_FAILED;
    for (size_t t = 0; t < s->mesh_count; ++t) {
        const uint32_t id = s->mesh[t].t.surface;
        bool listed = false;
        for (size_t k = 0; k < e->def.collider_count; ++k) listed |= e->def.colliders[k] == id;
        const NtSimSurface *q = sim_surface(s,id);
        if (!id || !listed || !q || q->passive) continue;
        e->colliders[e->collider_count] = (NtSurfaceCollider){.vertices={s->mesh[t].t.vertices[0],s->mesh[t].t.vertices[1],
                                                                         s->mesh[t].t.vertices[2]},
                                                              .surface=id,.waves=q->wave_count ? q->waves : NULL,
                                                              .wave_count=q->wave_count};
        e->collider_mesh[e->collider_count++] = t;
    }
    return NT_RESULT_OK;
}

/* ---- The weather program ---------------------------------------------- */

static bool program_birth(void *context, uint64_t ordinal, NtTimeUs *time_us)
{
    const NtSimulation *s = context;
    if (ordinal >= s->birth_base && ordinal < s->birth_base+s->birth_count) {
        *time_us = sim_step_time(s,s->births[ordinal-s->birth_base].step);
        return true;
    }
    /* Not scheduled yet: ask again at the next step. */
    *time_us = sim_step_time(s,s->step+1);
    return true;
}

static NtTimeUs tail_of(const NtSimEmitter *e) { return e->tail_us ? e->tail_us : 3000000; }
static uint32_t cycles_of(const NtSimEmitter *e) { return e->cycles ? e->cycles : 1; }

static NtResult program_spawn(void *context, const NtParticleContext *at, NtParticleState *p)
{
    NtSimulation *s = context;
    (void)at;
    const SimBirth b = s->births[p->ordinal-s->birth_base];
    const SimEmitter *slot = &s->emitters[b.emitter];
    const NtSimEmitter *e = &slot->def;
    const uint64_t o = b.ordinal;
    const uint32_t seed = e->seed;
    const NtMath *m = &s->def.o.math;
    p->life_steps = (uint32_t)((e->life_min_us+(uint64_t)((double)(e->life_max_us-e->life_min_us)*sim_draw(s,seed,o,3)))*
                               s->rate/1000000);
    if (!p->life_steps) p->life_steps = 1;
    p->size = e->size_min+(e->size_max-e->size_min)*sim_draw(s,seed,o,4);
    p->angle = sim_draw(s,seed,o,5)*360;
    NtVec3 w = e->shape_weights;
    if (!w.x && !w.y && !w.z) w = (NtVec3){1,0,0};
    const double weights = w.x+w.y+w.z, pick = sim_draw(s,seed,o,50)*weights;
    const uint32_t leaf = pick < w.x ? 0 : pick < w.x+w.y ? 1 : 2;
    const NtVec3 x = e->extent;
    NtVec3 local = {signed_draw(s,seed,o,6)*x.x*.5,signed_draw(s,seed,o,7)*x.y*.5,signed_draw(s,seed,o,8)*x.z*.5};
    switch (e->shape) {
    case NT_SIM_SHAPE_POINT: local = (NtVec3){0,0,0}; break;
    case NT_SIM_SHAPE_SPHERE: {
        const NtVec3 d = draw_direction(s,seed,o);
        const double r = sim_draw(s,seed,o,9);
        local = (NtVec3){d.x*x.x*.5*r,d.y*x.y*.5*r,d.z*x.z*.5*r};
        break;
    }
    case NT_SIM_SHAPE_ELLIPSOID: {
        /* Uniform azimuth and height, the radius's cube-root CDF bisected. */
        const double z = signed_draw(s,seed,o,100), theta = sim_draw(s,seed,o,101)*360;
        const double radial = nt_math_root(m,1-z*z), u = sim_draw(s,seed,o,9);
        double lo = 0, hi = 1;
        for (int k = 0; k < 32; ++k) {
            const double mid = (lo+hi)*.5;
            if (mid*mid*mid < u) lo = mid; else hi = mid;
        }
        const double radius = (lo+hi)*.5;
        local = (NtVec3){radial*mc(m,theta)*x.x*.5*radius,z*x.y*.5*radius,radial*ms(m,theta)*x.z*.5*radius};
        break;
    }
    case NT_SIM_SHAPE_DISC:
        local = (NtVec3){mc(m,p->angle)*x.x*.5*nt_math_root(m,sim_draw(s,seed,o,10)),0,
                         ms(m,p->angle)*x.z*.5*nt_math_root(m,sim_draw(s,seed,o,10))};
        break;
    case NT_SIM_SHAPE_LINE: local = sv_scale(x,signed_draw(s,seed,o,11)*.5); break;
    default: break;
    }
    const NtVec3 pos = sv_add(e->position,local);
    const NtVec3 vel = sv_add(e->velocity,(NtVec3){e->spread.x*signed_draw(s,seed,o,12),e->spread.y*signed_draw(s,seed,o,13),
                                                  e->spread.z*signed_draw(s,seed,o,14)});
    p->position[0] = pos.x; p->position[1] = pos.y; p->position[2] = pos.z;
    p->velocity[0] = vel.x; p->velocity[1] = vel.y; p->velocity[2] = vel.z;
    p->heat = 1;
    p->phase = NT_SIM_FALLING;
    p->user = sim_pack(nt_hash32(seed^(uint32_t)o),b.emitter,slot->generation,leaf);
    s->contact_used[p->slot] = false;
    if (e->spawned) {
        const NtResult r = e->spawned(e->user,e,p);
        if (r) return r;
    }
    return e->born ? e->born(e->user,e,o,p) : NT_RESULT_OK;
}

typedef enum Outcome { ONWARD, SPLASHED, DEPOSITED } Outcome;

typedef struct Contact {
    NtSimulation *s;
    const SimEmitter *slot;
    NtParticleState *particle;
    uint32_t age;
    NtTimeUs now;
    Outcome outcome;
} Contact;

/* A spray droplet that lands on a surface with water cells fills its cell. */
static NtResult water_impact(Contact *c, const NtSimSurface *q, size_t mesh)
{
    const NtSimEmitter *e = &c->slot->def;
    if (!e->spray_flow || !q->water) return NT_RESULT_OK;
    return nt_water_cell_receive(&q->water_options,&c->s->water[mesh],e->particle_volume,c->now);
}

/* A deposit on a surface triangle 0.02 off the face, or merged into a tile
 * of that triangle 0.008 off it; on the floor (q NULL) 0.02 above it, tiled
 * by floor cell. */
static NtResult deposit(Contact *c, const NtSurfaceHit *hit, const NtSimSurface *q, size_t mesh)
{
    NtSimulation *s = c->s;
    const NtParticleState *p = c->particle;
    const NtSimEmitter *e = &c->slot->def;
    NtDeposit d = {.id=p->ordinal+1,.group=e->id,.kind=(uint64_t)c->slot->generation*4+sim_shape(p->user),.size=p->size,
                   .angle=p->angle,.color=e->color,.user=p->user,.particle=*p};
    NtDepositShape tile = {.color=e->color};
    if (q) {
        const NtResult wet = water_impact(c,q,mesh);
        if (wet) return wet;
        d.surface = hit->surface;
        d.key[0] = (int64_t)mesh;
        d.key[1] = (int64_t)s->mesh_generation;
        d.position = sv_add(hit->position,sv_scale(hit->normal,.02));
        d.normal = hit->normal;
        bool shown;
        tile.vertex_count = 3;
        const NtResult r = nt_simulation_facet(s,mesh,c->now,&shown,tile.vertices);
        if (r) return r;
        for (int k = 0; k < 3; ++k) tile.vertices[k] = sv_add(tile.vertices[k],sv_scale(hit->normal,.008));
    } else {
        const NtSimFloor *f = &s->def.o.floor;
        const double size = f->cell_size ? f->cell_size : 3;
        d.surface = 0;
        d.position = (NtVec3){p->position[0],f->height+.02,p->position[2]};
        d.normal = (NtVec3){0,1,0};
        d.key[0] = (int64_t)floor(p->position[0]/size);
        d.key[1] = (int64_t)floor(p->position[2]/size);
        const NtVec3 a = {(double)d.key[0]*size,f->height+.008,(double)d.key[1]*size};
        tile.vertex_count = 4;
        tile.vertices[0] = a;
        tile.vertices[1] = sv_add(a,(NtVec3){size,0,0});
        tile.vertices[2] = sv_add(a,(NtVec3){size,0,size});
        tile.vertices[3] = sv_add(a,(NtVec3){0,0,size});
    }
    NtDepositOutcome outcome;
    return nt_deposits_add(s->deposits,&d,&tile,c->now,&outcome,NULL);
}

static NtResult contact(void *user, const NtSurfaceHit *hit, NtVec3 velocity, NtVec3 resume, NtContactResponse *response)
{
    Contact *c = user;
    NtSimulation *s = c->s;
    const NtSimEmitter *e = &c->slot->def;
    NtParticleState *p = c->particle;
    const NtSimSurface *q = sim_surface(s,hit->surface);
    SimSurface *state = &s->surfaces[hit->surface];
    const size_t mesh = c->slot->collider_mesh[hit->collider];
    (void)resume;
    if (!q) return NT_RESULT_INVALID_ARGUMENT;
    s->contact_used[p->slot] = true;
    s->contact_normal[p->slot] = hit->normal;
    if (e->wets) { const NtResult r = nt_surface_response_wet(&q->response,&state->state,p->size); if (r) return r; }
    if (e->heats) { const NtResult r = nt_surface_response_heat(&q->response,&state->state,p->size,p->heat); if (r) return r; }
    if (q->foam) {
        const NtResult r = nt_foam_impact(&q->foam_options,&s->foam[mesh],p->size,
                                          sv_dot(sv_sub(velocity,hit->surface_velocity),hit->normal));
        if (r) return r;
    }
    if (e->contact == NT_SIM_CONTACT_SPLASH) {
        const NtResult r = water_impact(c,q,mesh);
        if (r) return r;
        c->outcome = SPLASHED;
        response->action = NT_CONTACT_STOP;
        return NT_RESULT_OK;
    }
    const double normal_speed = sv_dot(sv_sub(velocity,hit->surface_velocity),hit->normal);
    if (e->deposit && (fabs(normal_speed) < q->settle_speed+1 || c->age > s->rate || e->contact == NT_SIM_CONTACT_REST)) {
        c->outcome = DEPOSITED;
        response->action = NT_CONTACT_STOP;
        return deposit(c,hit,q,mesh);
    }
    response->restitution = q->restitution;
    response->friction = q->friction;
    return e->contacted ? e->contacted(e->user,e,hit,p,response) : NT_RESULT_OK;
}

static void splash(NtSimulation *s, NtParticleState *p, const NtSimEmitter *e, uint64_t step)
{
    p->velocity[0] = p->velocity[1] = p->velocity[2] = 0;
    p->phase = NT_SIM_SPLASH;
    p->born_step = (uint32_t)step;
    p->life_steps = e->splash_steps ? e->splash_steps : 72;
    (void)s;
}

static NtResult program_integrate(void *context, const NtParticleContext *at, NtParticleState *p, bool *alive)
{
    NtSimulation *s = context;
    const SimEmitter *slot = &s->emitters[sim_slot(p->user)];
    if (!slot->used || slot->generation != sim_generation(p->user)) { *alive = false; return NT_RESULT_OK; }
    const NtSimEmitter *e = &slot->def;
    const NtTimeUs tail = tail_of(e);
    if (slot->stopping && e->ending != NT_SIM_ENDING_DRAIN && at->now-slot->stop_us >= tail) {
        *alive = false;
        return NT_RESULT_OK;
    }
    if (p->phase == NT_SIM_SPLASH) return NT_RESULT_OK;
    const NtMath *m = &s->def.o.math;
    const double dt = 1.0/s->rate;
    const uint32_t age = (uint32_t)(at->step-p->born_step);
    const double age_seconds = age/(double)s->rate, now = at->now/1e6;
    NtVec3 pos = {p->position[0],p->position[1],p->position[2]}, v = {p->velocity[0],p->velocity[1],p->velocity[2]};
    NtVec3 acc = sv_add(e->gravity,sv_scale(sv_sub(sim_wind(s,e,pos,now),v),e->drag));
    if (e->motion & NT_SIM_FLUTTER) {
        const double phase = p->angle+age_seconds*e->flutter_hz*360;
        acc.x += ms(m,phase)*e->flutter;
        acc.z += mc(m,phase*.73)*e->flutter;
        acc.y += e->lift*fabs(ms(m,phase*.37));
    }
    const bool quench = slot->stopping && e->ending == NT_SIM_ENDING_QUENCH;
    if ((e->motion & NT_SIM_THERMAL) && !quench) {
        const double radius = e->radius ? e->radius : 6;
        const double h = sv_clamp((pos.y-e->position.y)/radius,0,1);
        const double dx = pos.x-e->position.x, dz = pos.z-e->position.z, r = nt_math_root(m,dx*dx+dz*dz);
        acc.y += e->heat*(1-h)*sv_clamp(1-r/radius,0,1);
        p->heat = sv_clamp(1-age_seconds/(p->life_steps/(double)s->rate),0,1);
    }
    if (slot->stopping) {
        const double since = (at->now-slot->stop_us)/1e6;
        if (quench) p->heat = sv_clamp(p->heat-dt/(tail/1e6),0,1);
        if (e->ending == NT_SIM_ENDING_SETTLE) acc.y -= 10;
        else if (e->ending == NT_SIM_ENDING_GUST) acc = sv_add(acc,(NtVec3){18,3,10});
        else if (e->ending == NT_SIM_ENDING_DISPERSE && since < .5)
            acc = sv_add(acc,sv_scale(draw_direction(s,sim_seed(p->user),1),60));
    }
    v = sv_add(v,sv_scale(acc,dt));
    const NtVec3 from = pos;
    pos = sv_add(pos,sv_scale(v,dt));
    const bool mesh = e->collision && e->collider_count;
    if (mesh) {
        Contact c = {s,slot,p,age,at->now,ONWARD};
        const NtParticleSweepOptions o = {.sweep={.colliders=slot->colliders,.count=slot->collider_count,.math=&s->def.o.wave_math},
                                          .max_contacts=0,.separation=0,.contact=contact,.user=&c};
        NtParticleSweep result;
        const NtResult r = nt_particle_sweep(&o,from,v,(at->step-1)/(double)s->rate,dt,&result);
        if (r) return r;
        if (c.outcome == SPLASHED) {
            p->position[0] = result.position.x; p->position[1] = result.position.y; p->position[2] = result.position.z;
            splash(s,p,e,at->step);
            return NT_RESULT_OK;
        }
        if (c.outcome == DEPOSITED) {
            *alive = false;
            return NT_RESULT_OK;
        }
        pos = result.position;
        v = result.velocity;
    }
    if (fabs(pos.x) > 16000 || fabs(pos.y) > 16000 || fabs(pos.z) > 16000) {
        *alive = false;
        return NT_RESULT_OK;
    }
    const NtSimFloor *f = &s->def.o.floor;
    if (!mesh && e->floor && f->enabled && e->collision && pos.y <= f->height) {
        pos.y = f->height+.001;
        if (e->contact == NT_SIM_CONTACT_SPLASH) {
            s->floor_wetness = sv_clamp(s->floor_wetness+p->size*f->wetness_gain,0,1);
            p->position[0] = pos.x; p->position[1] = pos.y; p->position[2] = pos.z;
            splash(s,p,e,at->step);
            return NT_RESULT_OK;
        }
        if (e->deposit && (fabs(v.y) < f->settle_speed+1 || age > s->rate || e->contact == NT_SIM_CONTACT_REST)) {
            /* The deposit keys its cell from the held position. */
            p->position[0] = pos.x; p->position[1] = pos.y; p->position[2] = pos.z;
            for (int k = 0; k < 3; ++k) {
                double q = p->position[k];
                if (s->limit) q = q < -s->limit ? -s->limit : q > s->limit ? s->limit : q;
                q *= s->quantum;
                p->position[k] = (double)(int64_t)(q+(q < 0 ? -.5 : .5))/s->quantum;
            }
            Contact c = {s,slot,p,age,at->now,DEPOSITED};
            *alive = false;
            return deposit(&c,NULL,NULL,0);
        }
        v.y = fabs(v.y)*f->restitution;
        v.x *= 1-f->friction;
        v.z *= 1-f->friction;
    }
    p->position[0] = pos.x; p->position[1] = pos.y; p->position[2] = pos.z;
    p->velocity[0] = v.x; p->velocity[1] = v.y; p->velocity[2] = v.z;
    return e->moved ? e->moved(e->user,e,p,alive) : NT_RESULT_OK;
}

/* ---- Scheduling ------------------------------------------------------- */

/* When a count emitter's birth falls due. */
static NtTimeUs count_time(const NtSimulation *s, const NtSimEmitter *e, uint64_t ordinal)
{
    const uint64_t within = e->count ? ordinal%e->count : 0, cycle = e->count ? ordinal/e->count : 0;
    uint64_t birth = e->start_us+(e->running_us+e->gap_us)*cycle;
    if (e->running_us) {
        const double fraction = ((double)within+(e->jitter ? sim_draw(s,e->seed,ordinal,80) : 0))/(double)(e->count ? e->count : 1);
        birth += (uint64_t)(fraction*(double)e->running_us);
    }
    return birth;
}

static NtTimeUs emission_end(const NtSimEmitter *e)
{
    return e->start_us+(e->running_us+e->gap_us)*(uint64_t)(cycles_of(e)-1)+e->running_us;
}

static bool count_due(const NtSimulation *s, const NtSimEmitter *e, uint64_t ordinal, NtTimeUs time)
{
    if (time < e->start_us) return false;
    if (e->rate > 0) {
        NtTimeUs cutoff = time;
        if (e->running_us && cutoff > e->start_us+e->running_us) cutoff = e->start_us+e->running_us;
        const double offset = (double)(ordinal+1)*1000000.0/e->rate;
        return offset < (double)(cutoff-e->start_us)+1;
    }
    return count_time(s,e,ordinal) <= time;
}

static uint64_t scheduled_limit(const NtSimEmitter *e) { return e->rate > 0 ? 1000000000 : (uint64_t)e->count*cycles_of(e); }

/* A spray emitter's births: whole droplets of its share of the delivered volume since it began. */
static NtResult spray_due(const NtSimulation *s, const NtSimEmitter *e, NtTimeUs time, uint64_t *out)
{
    const NtSimFlow *f = sim_flow(s,e->spray_flow);
    NtFlowSample now, first;
    NtResult r = sim_flow_at(f,time,&now);
    double initial = 0;
    if (!r && e->spray_us) {
        r = sim_flow_at(f,e->spray_us,&first);
        initial = first.ports[f->stage_count].volume;
    }
    if (r) return r;
    const double received = sv_clamp(now.ports[f->stage_count].volume-initial,0,86400000000.0)*e->spray_fraction;
    const double count = received/e->particle_volume;
    *out = count >= 1000000000 ? 1000000000 : (uint64_t)(int64_t)(count+1e-9);
    return NT_RESULT_OK;
}

/* Births are scheduled only into slots free before the step (no slot frees
 * during births): at a full pool a count or rate emitter's due births are
 * dropped, taking no ordinal, and a spray's wait for the next step. */
static NtResult schedule_step(NtSimulation *s, uint64_t step)
{
    const NtTimeUs t = sim_step_time(s,step);
    size_t live = 0;
    const NtResult counted = nt_particle_emitter_states(s->particles,NULL,0,&live);
    if (counted) return counted;
    size_t room = s->capacity > live+s->birth_count ? s->capacity-live-s->birth_count : 0;
    for (uint32_t i = 0; i < NT_SIM_MAX_EMITTERS; ++i) {
        SimEmitter *slot = &s->emitters[i];
        const NtSimEmitter *e = &slot->def;
        if (!slot->used) continue;
        if (e->stop_us && t > e->stop_us && !slot->stopping) {
            slot->stopping = true;
            slot->stop_us = e->stop_us;
        }
        if (slot->stopping || t < e->start_us) continue;
        uint64_t limit = scheduled_limit(e);
        if (e->spray_flow) {
            const NtResult r = spray_due(s,e,t,&limit);
            if (r) return r;
        }
        while (slot->scheduled < limit && (e->spray_flow || count_due(s,e,slot->scheduled,t))) {
            if (!room) {
                if (e->spray_flow) break;
                ++slot->scheduled;
                continue;
            }
            --room;
            if (s->birth_count == s->birth_capacity) {
                const size_t grown = s->birth_capacity ? s->birth_capacity*2 : 256;
                SimBirth *births = nt_heap_alloc(&s->allocator,grown*sizeof(SimBirth));
                if (!births) return NT_RESULT_ALLOCATION_FAILED;
                if (s->birth_count) memcpy(births,s->births,s->birth_count*sizeof(SimBirth));
                nt_heap_free(&s->allocator,s->births);
                s->births = births;
                s->birth_capacity = grown;
            }
            s->births[s->birth_count++] = (SimBirth){.step=step,.emitter=i,.ordinal=slot->scheduled++};
        }
        const uint64_t end = emission_end(e);
        if (!e->spray_flow && e->ending != NT_SIM_ENDING_DRAIN && (e->rate == 0 || e->running_us > 0) && t >= end) {
            slot->stopping = true;
            slot->stop_us = end;
        }
    }
    return NT_RESULT_OK;
}

/* Drop births the emitter has consumed. */
static NtResult consume_births(NtSimulation *s)
{
    NtParticleClock clock;
    const NtResult r = nt_particle_emitter_clock(s->particles,&clock);
    if (r) return r;
    if (clock.next_ordinal <= s->birth_base) return NT_RESULT_OK;
    const size_t used = (size_t)(clock.next_ordinal-s->birth_base);
    const size_t drop = used < s->birth_count ? used : s->birth_count;
    memmove(s->births,s->births+drop,(s->birth_count-drop)*sizeof(SimBirth));
    s->birth_count -= drop;
    s->birth_base += drop;
    return NT_RESULT_OK;
}

/* ---- Steps ------------------------------------------------------------ */

static NtResult facets_of(const NtSimulation *s, uint32_t surface, double seconds, NtWaterFacet *out, size_t *count)
{
    *count = 0;
    const NtSimSurface *q = sim_surface(s,surface);
    for (size_t i = 0; i < s->mesh_count; ++i) {
        if (s->mesh[i].t.surface != surface || !q) continue;
        NtWaterFacet *f = &out[(*count)++];
        for (int k = 0; k < 3; ++k) {
            f->vertices[k] = s->mesh[i].t.vertices[k];
            f->vertical_velocity[k] = 0;
            if (!q->wave_count) continue;
            NtWaterWaveSample w;
            const NtResult r = nt_angular_wave_sample(q->waves,q->wave_count,(NtPoint){f->vertices[k].x,f->vertices[k].z},
                                                      seconds,&s->def.o.wave_math,&w);
            if (r) return r;
            f->vertices[k].y += w.height;
            f->vertical_velocity[k] = w.vertical_velocity;
        }
    }
    return NT_RESULT_OK;
}

static NtResult float_hull(NtSimulation *s, SimBody *b, const NtWaterFacet *facets, size_t count, double seconds);

static NtResult float_bodies(NtSimulation *s, double seconds)
{
    NtWaterFacet *facets = NULL;
    size_t capacity = 0;
    NtResult r = NT_RESULT_OK;
    for (size_t i = 0; i < NT_SIM_MAX_BODIES && !r; ++i) {
        SimBody *b = &s->bodies[i];
        if (!b->used) continue;
        if (!facets && s->mesh_count) {
            facets = nt_heap_alloc(&s->allocator,s->mesh_count*sizeof(NtWaterFacet));
            if (!facets) return NT_RESULT_ALLOCATION_FAILED;
            capacity = s->mesh_count;
        }
        size_t count = 0;
        if (capacity) r = facets_of(s,b->def.surface,seconds,facets,&count);
        if (r) break;
        if (b->hull) { r = float_hull(s,b,facets,count,seconds); continue; }
        bool found = false;
        NtWaterSurfacePoint point;
        if (count) r = nt_water_facets_sample_with(facets,count,(NtPoint){b->state.position.x,b->state.position.z},
                                                   &s->def.o.math,&found,&point);
        if (!r) r = nt_float_sphere_step(&b->def.sphere,&b->state,found ? &point : NULL,s->rate);
    }
    nt_heap_free(&s->allocator,facets);
    return r;
}

/* A hull: immersion in the lifted facets, buoyant force and
 * torque, drag toward the surface speed and a quaternion step of the local
 * angular velocity. */
static NtVec3 quaternion_rotate(const double q[4], NtVec3 v, bool inverse)
{
    NtVec3 axis = {q[0],q[1],q[2]};
    if (inverse) axis = sv_scale(axis,-1);
    const NtVec3 t = sv_scale(sv_cross(axis,v),2);
    return sv_add(v,sv_add(sv_scale(t,q[3]),sv_cross(axis,t)));
}

NtResult sim_hull_vertices(const SimBody *b, NtVec3 *out)
{
    const NtSimHull *h = b->def.hull;
    for (size_t k = 0; k < h->vertex_count; ++k)
        out[k] = sv_add(b->state.position,quaternion_rotate(b->orientation,sv_sub(h->vertices[k],h->center_of_mass),false));
    return NT_RESULT_OK;
}

/* The rigid pose of a hull body: its center of mass and the quaternion as
 * an axis and angle. */
static NtFloatingBody hull_pose(const SimBody *b, double mass)
{
    const double *q = b->orientation;
    const double sine = sqrt(q[0]*q[0]+q[1]*q[1]+q[2]*q[2]);
    const NtVec3 axis = sine > 0 ? (NtVec3){q[0]/sine,q[1]/sine,q[2]/sine} : (NtVec3){0,1,0};
    return (NtFloatingBody){.position=b->state.position,.rotation_axis=axis,.rotation_radians=2*nt_atan2(sine,q[3]),
                            .mass=mass,.principal_inertia=b->def.hull->inertia};
}

static NtResult float_hull(NtSimulation *s, SimBody *b, const NtWaterFacet *facets, size_t count, double seconds)
{
    const NtSimHull *h = b->def.hull;
    const double dt = 1.0/s->rate;
    const NtFloatSphereOptions *o = &b->def.sphere;
    const double mass = o->mass ? o->mass : 1000, density = o->fluid_density ? o->fluid_density : 1000;
    const double gravity = o->gravity ? o->gravity : 9.81;
    (void)seconds;
    b->state.normal = (NtVec3){0,1,0};
    b->state.immersion = b->state.buoyant_force = 0;
    NtVec3 torque = {0,0,0};
    double water_speed = 0;
    if (count) {
        NtWaterTriangle *water = nt_heap_alloc(&s->allocator,count*sizeof(NtWaterTriangle));
        if (!water) return NT_RESULT_ALLOCATION_FAILED;
        size_t n = 0;
        for (size_t i = 0; i < count; ++i) {
            const NtVec3 normal = sv_cross(sv_sub(facets[i].vertices[1],facets[i].vertices[0]),
                                           sv_sub(facets[i].vertices[2],facets[i].vertices[0]));
            if (fabs(normal.y) <= 1e-12) continue;
            water[n++] = (NtWaterTriangle){.vertices={facets[i].vertices[0],facets[i].vertices[1],facets[i].vertices[2]}};
        }
        const NtFloatingBody pose = hull_pose(b,mass);
        NtHullImmersion immersion = {0};
        NtResult r = n ? nt_hull_immerse_water(b->hull,&pose,water,n,&immersion) : NT_RESULT_OK;
        nt_heap_free(&s->allocator,water);
        if (r) return r;
        if (immersion.full_volume > 0 && immersion.displaced_volume > 0) {
            b->state.immersion = sv_clamp(immersion.displaced_volume/immersion.full_volume,0,1);
            b->state.buoyant_force = density*gravity*immersion.displaced_volume;
            torque = quaternion_rotate(b->orientation,sv_cross(immersion.center_offset,(NtVec3){0,b->state.buoyant_force,0}),true);
        }
        bool found = false;
        NtWaterSurfacePoint point;
        r = nt_water_facets_sample_with(facets,count,(NtPoint){b->state.position.x,b->state.position.z},&s->def.o.math,
                                        &found,&point);
        if (r) return r;
        if (found) { b->state.normal = point.normal; water_speed = point.vertical_velocity; }
    }
    const double drag = o->drag*b->state.immersion*dt;
    const NtVec3 free_velocity = sv_add(b->state.velocity,sv_scale((NtVec3){0,b->state.buoyant_force/mass-gravity,0},dt));
    b->state.velocity = sv_scale(sv_add(free_velocity,sv_scale((NtVec3){0,water_speed,0},drag)),1/(1+drag));
    b->state.position = sv_add(b->state.position,sv_scale(b->state.velocity,dt));
    NtVec3 w = b->angular_velocity;
    const NtVec3 I = h->inertia, momentum = {I.x*w.x,I.y*w.y,I.z*w.z};
    const NtVec3 force = sv_sub(torque,sv_cross(w,momentum));
    const NtVec3 angular = {force.x/I.x,force.y/I.y,force.z/I.z};
    b->angular_velocity = sv_scale(sv_add(w,sv_scale(angular,dt)),1/(1+drag));
    w = b->angular_velocity;
    NtVec3 q = {b->orientation[0],b->orientation[1],b->orientation[2]};
    double scalar = b->orientation[3];
    const NtVec3 delta = sv_add(sv_scale(w,scalar),sv_cross(q,w));
    q = sv_add(q,sv_scale(delta,.5*dt));
    scalar -= .5*dt*sv_dot((NtVec3){b->orientation[0],b->orientation[1],b->orientation[2]},w);
    const double norm = nt_math_root(&s->def.o.math,sv_dot(q,q)+scalar*scalar);
    if (!(norm > 0 && norm <= 1e12)) return NT_RESULT_OUT_OF_RANGE;
    b->orientation[0] = q.x/norm; b->orientation[1] = q.y/norm; b->orientation[2] = q.z/norm; b->orientation[3] = scalar/norm;
    return NT_RESULT_OK;
}

/* Wind lifts each deposit at its turn, step % 24 == slot % 24, when the
 * wind along its receiver exceeds the receiver's reentrain speed: it flies
 * again from 0.15 above, at the wind plus 3 along the normal, for 1800
 * steps, keeping its identity. */
static NtResult relift(NtSimulation *s, uint64_t step, NtTimeUs now)
{
    size_t capacity, tiles;
    NtResult r = nt_deposits_capacity(s->deposits,&capacity,&tiles);
    for (size_t i = 0; !r && i < capacity; ++i) {
        bool used;
        NtDeposit d;
        r = nt_deposits_get(s->deposits,i,&used,&d);
        if (r || !used || step%24 != i%24) continue;
        const NtSimSurface *q = d.surface ? sim_surface(s,d.surface) : NULL;
        if (d.surface && !q) continue;
        const double reentrain = q ? q->reentrain_speed : s->def.o.floor.reentrain_speed;
        const SimEmitter *slot = &s->emitters[sim_slot(d.user)];
        if (!(reentrain > 0) || !slot->used || slot->generation != sim_generation(d.user) ||
            (slot->stopping && slot->def.ending != NT_SIM_ENDING_DRAIN)) continue;
        const NtVec3 normal = q ? d.normal : (NtVec3){0,1,0};
        const NtVec3 w = sim_wind(s,&slot->def,d.position,now/1e6);
        const NtVec3 tangent = sv_sub(w,sv_scale(normal,sv_dot(w,normal)));
        if (!(nt_math_root(&s->def.o.math,sv_dot(tangent,tangent)) > reentrain)) continue;
        const NtVec3 pos = sv_add(d.position,sv_scale(normal,.15)), vel = sv_add(w,sv_scale(normal,3));
        NtParticleState p = {.ordinal=d.particle.ordinal,.life_steps=1800,.phase=NT_SIM_FALLING,
                             .position={pos.x,pos.y,pos.z},.velocity={vel.x,vel.y,vel.z},.size=d.size,.angle=d.angle,
                             .heat=0,.user=d.user};
        uint32_t at;
        r = nt_particle_emitter_insert(s->particles,&p,&at);
        if (r == NT_RESULT_OUT_OF_RANGE) { r = NT_RESULT_OK; continue; }
        if (!r) {
            s->contact_used[at] = false;
            r = nt_deposits_remove(s->deposits,i);
        }
    }
    return r;
}

static NtResult apply(NtSimulation *s, const SimDefinition *next);

static NtResult step(NtSimulation *s, uint64_t k)
{
    if (s->pending.used && s->pending.at_us < sim_step_time(s,k)) {
        SimDefinition next = s->pending.definition;
        s->pending.used = false;
        memset(&s->pending.definition,0,sizeof(s->pending.definition));
        const NtResult r = apply(s,&next);
        def_free(&s->allocator,&next);
        if (r) return r;
    }
    const NtTimeUs at = sim_step_time(s,k);
    const double seconds = (double)at/1e6;
    for (uint32_t id = 1; id <= NT_SIM_MAX_SURFACES; ++id) {
        if (!s->surfaces[id].used) continue;
        const NtResult r = nt_surface_response_step(&s->def.surfaces[s->surfaces[id].index].response,&s->surfaces[id].state,s->rate);
        if (r) return r;
    }
    s->floor_wetness = sv_clamp(s->floor_wetness-s->def.o.floor.evaporation*(1.0/s->rate),0,1);
    NtResult r = schedule_step(s,k);
    s->step = k;
    if (!r) r = nt_particle_emitter_advance(s->particles,at);
    if (!r) r = consume_births(s);
    if (!r) r = nt_deposits_advance(s->deposits,at);
    if (!r) r = relift(s,k,at);
    if (!r) r = float_bodies(s,seconds);
    for (size_t i = 0; !r && i < s->mesh_count; ++i) {
        const SimTriangle *t = &s->mesh[i];
        const NtSimSurface *q = sim_surface(s,t->t.surface);
        if (!q || !q->foam) continue;
        const double third = 1.0/3;
        const NtVec3 *p = t->t.vertices;
        const double cx = (p[0].x+p[1].x+p[2].x)*third, cz = (p[0].z+p[1].z+p[2].z)*third;
        NtWaterWaveSample w;
        r = nt_angular_wave_sample(q->waves,q->wave_count,(NtPoint){cx,cz},seconds,&s->def.o.wave_math,&w);
        if (!r) r = nt_foam_step(&q->foam_options,&s->foam[i],w.laplacian,s->rate);
    }
    for (size_t j = 0; !r && j < s->def.o.surface_count; ++j) {
        const NtSimSurface *q = &s->def.surfaces[j];
        if (!q->foam || (q->current.x == 0 && q->current.y == 0)) continue;
        size_t n = 0;
        for (size_t i = 0; i < s->mesh_count; ++i) n += s->mesh[i].t.surface == q->id;
        if (!n) continue;
        NtWaterTriangle *tris = nt_heap_alloc(&s->allocator,n*sizeof(NtWaterTriangle));
        size_t *index = nt_heap_alloc(&s->allocator,n*sizeof(size_t));
        NtFoamCell *cells = nt_heap_alloc(&s->allocator,n*sizeof(NtFoamCell));
        NtFoamTransfer *moved = nt_heap_alloc(&s->allocator,n*sizeof(NtFoamTransfer));
        if (!tris || !index || !cells || !moved) r = NT_RESULT_ALLOCATION_FAILED;
        size_t m = 0;
        for (size_t i = 0; !r && i < s->mesh_count; ++i)
            if (s->mesh[i].t.surface == q->id) {
                tris[m] = (NtWaterTriangle){.vertices={s->mesh[i].t.vertices[0],s->mesh[i].t.vertices[1],s->mesh[i].t.vertices[2]}};
                cells[m] = s->foam[i];
                moved[m] = s->transfer[i];
                index[m++] = i;
            }
        if (!r) r = nt_foam_transport(tris,m,q->current,cells,moved,s->rate);
        for (size_t i = 0; !r && i < m; ++i) { s->foam[index[i]] = cells[i]; s->transfer[index[i]] = moved[i]; }
        nt_heap_free(&s->allocator,tris);
        nt_heap_free(&s->allocator,index);
        nt_heap_free(&s->allocator,cells);
        nt_heap_free(&s->allocator,moved);
    }
    return r;
}

/* ---- Quiet stretches -------------------------------------------------- */

static void earlier(NtTimeUs *until, NtTimeUs at) { if (at < *until) *until = at; }

/* The first time a resting deposit or tile expires; *stir when the wind may
 * lift one again at any step (the conditions of relift that do not depend
 * on the time). */
static NtResult deposits_rest(const NtSimulation *s, NtTimeUs *until, bool *stir)
{
    size_t capacity, tiles;
    NtResult r = nt_deposits_capacity(s->deposits,&capacity,&tiles);
    for (size_t i = 0; !r && i < capacity+tiles; ++i) {
        bool used;
        NtDeposit d = {0};
        NtDepositTile t;
        r = i < capacity ? nt_deposits_get(s->deposits,i,&used,&d) : nt_deposits_tile(s->deposits,i-capacity,&used,&t);
        if (r || !used) continue;
        const uint32_t surface = i < capacity ? d.surface : t.surface;
        NtDepositRules rules;
        r = nt_deposits_rules(s->deposits,surface,&rules);
        if (!r && rules.retention_us) earlier(until,(i < capacity ? d.at_us : t.at_us)+rules.retention_us);
        const NtSimSurface *q = surface ? sim_surface(s,surface) : NULL;
        if (i >= capacity || (surface && !q)) continue;
        const SimEmitter *slot = &s->emitters[sim_slot(d.user)];
        *stir |= (q ? q->reentrain_speed : s->def.o.floor.reentrain_speed) > 0 && slot->used &&
                 slot->generation == sim_generation(d.user) && (!slot->stopping || slot->def.ending == NT_SIM_ENDING_DRAIN);
    }
    return r;
}

/* A step does nothing but count when nothing flies, floats or foams, the
 * surfaces have dried and cooled, the deposits lie still and no emitter has
 * a birth or an ending due. *until is the first time that may change, or
 * zero when the next step may already do something. */
static NtResult quiet(const NtSimulation *s, NtTimeUs *until)
{
    *until = 0;
    const NtTimeUs now = sim_step_time(s,s->step);
    NtTimeUs next = UINT64_MAX;
    if (s->birth_count) return NT_RESULT_OK;
    if (s->pending.used) earlier(&next,s->pending.at_us+1);
    for (size_t i = 0; i < NT_SIM_MAX_BODIES; ++i) if (s->bodies[i].used) return NT_RESULT_OK;
    for (uint32_t i = 0; i < NT_SIM_MAX_EMITTERS; ++i) {
        const SimEmitter *slot = &s->emitters[i];
        const NtSimEmitter *e = &slot->def;
        if (!slot->used || slot->stopping) continue;
        if (e->stop_us) earlier(&next,e->stop_us+1);
        if (now < e->start_us) { earlier(&next,e->start_us); continue; }
        if (e->spray_flow) return NT_RESULT_OK;
        if (slot->scheduled < scheduled_limit(e)) {
            if (!(e->rate > 0)) earlier(&next,count_time(s,e,slot->scheduled));
            else if (!e->running_us || now < e->start_us+e->running_us) return NT_RESULT_OK;
        }
        if (e->ending != NT_SIM_ENDING_DRAIN && (e->rate == 0 || e->running_us > 0)) earlier(&next,emission_end(e));
    }
    if (next <= now) return NT_RESULT_OK;
    if (sv_clamp(s->floor_wetness-s->def.o.floor.evaporation*(1.0/s->rate),0,1) != s->floor_wetness) return NT_RESULT_OK;
    for (uint32_t id = 1; id <= NT_SIM_MAX_SURFACES; ++id) {
        if (!s->surfaces[id].used) continue;
        const NtSimSurface *q = &s->def.surfaces[s->surfaces[id].index];
        NtSurfaceResponse after = s->surfaces[id].state;
        if (q->foam) return NT_RESULT_OK;
        const NtResult r = nt_surface_response_step(&q->response,&after,s->rate);
        if (r) return r;
        if (after.wetness != s->surfaces[id].state.wetness || after.heat != s->surfaces[id].state.heat) return NT_RESULT_OK;
    }
    size_t live = 0;
    bool stir = false;
    NtResult r = nt_particle_emitter_states(s->particles,NULL,0,&live);
    if (!r && !live) r = deposits_rest(s,&next,&stir);
    if (!r && !live && !stir && next > now) *until = next;
    return r;
}

/* Pass over the steps of a quiet stretch, up to desired. */
enum { QUIET_STEPS = 64 };         /* Fewer are walked: looking costs about a step. */
static NtResult pass_quiet(NtSimulation *s, uint64_t desired)
{
    NtTimeUs until;
    const NtResult r = quiet(s,&until);
    if (r || !until) return r;
    const NtTimeUs end = sim_step_time(s,desired);
    const uint64_t last = until > end ? desired : (until*s->rate-1)/1000000;
    if (last <= s->step) return NT_RESULT_OK;
    NtParticleClock clock;
    const NtResult read = nt_particle_emitter_clock(s->particles,&clock);
    if (read) return read;
    clock.step = s->step = last;
    return nt_particle_emitter_restore(s->particles,&clock,NULL,0);
}

/* ---- Reconciliation --------------------------------------------------- */

static void release_emitter(NtSimulation *s, SimEmitter *e)
{
    nt_heap_free(&s->allocator,e->colliders);
    nt_heap_free(&s->allocator,e->collider_mesh);
    memset(e,0,sizeof(*e));
}

static NtResult remove_particles(NtSimulation *s, uint32_t slot, uint32_t generation)
{
    size_t count;
    NtResult r = nt_particle_emitter_states(s->particles,NULL,0,&count);
    if (r || !count) return r;
    NtParticleState *states = nt_heap_alloc(&s->allocator,count*sizeof(NtParticleState));
    if (!states) return NT_RESULT_ALLOCATION_FAILED;
    r = nt_particle_emitter_states(s->particles,states,count,&count);
    for (size_t i = 0; !r && i < count; ++i)
        if (sim_slot(states[i].user) == slot && sim_generation(states[i].user) == generation)
            r = nt_particle_emitter_remove(s->particles,states[i].slot);
    nt_heap_free(&s->allocator,states);
    return r;
}

static void place_body(SimBody *b, const NtSimBody *def)
{
    b->state = (NtFloatSphere){.position=def->position,.velocity=def->velocity,.normal={0,1,0}};
    if (def->hull) {
        memcpy(b->orientation,def->hull->orientation,sizeof(b->orientation));
        if (!b->orientation[0] && !b->orientation[1] && !b->orientation[2] && !b->orientation[3]) b->orientation[3] = 1;
        b->angular_velocity = def->hull->angular_velocity;
    }
}

/* Make next the definition, keeping what persists by id. next's arrays move
 * into the simulation (the caller frees what remains in next). */
static NtResult apply(NtSimulation *s, const SimDefinition *next_in)
{
    SimDefinition next = *next_in;
    const NtAllocator *a = &s->allocator;
    /* Everything that can fail first. */
    const bool remesh = !same_mesh(&s->def,&next);
    SimTriangle *mesh = s->mesh;
    size_t mesh_count = s->mesh_count;
    NtFoamCell *foam = s->foam;
    NtFoamTransfer *transfer = s->transfer;
    NtWaterCell *water = s->water;
    if (remesh) {
        NtResult r = build_mesh(a,&next,&mesh,&mesh_count);
        if (r) return r;
        foam = mesh_count ? nt_heap_zalloc(a,mesh_count*sizeof(NtFoamCell)) : NULL;
        transfer = mesh_count ? nt_heap_zalloc(a,mesh_count*sizeof(NtFoamTransfer)) : NULL;
        water = mesh_count ? nt_heap_zalloc(a,mesh_count*sizeof(NtWaterCell)) : NULL;
        if (mesh_count && (!foam || !transfer || !water)) {
            nt_heap_free(a,mesh); nt_heap_free(a,foam); nt_heap_free(a,transfer); nt_heap_free(a,water);
            return NT_RESULT_ALLOCATION_FAILED;
        }
    }
    NtHull *hulls[NT_SIM_MAX_BODIES] = {0};
    NtResult r = NT_RESULT_OK;
    for (size_t i = 0; i < next.o.body_count && !r; ++i)
        if (next.bodies[i].hull) {
            const NtSimHull *h = next.bodies[i].hull;
            NtVec3 local[NT_HULL_MAX_VERTICES];
            for (size_t k = 0; k < h->vertex_count; ++k) local[k] = sv_sub(h->vertices[k],h->center_of_mass);
            r = nt_hull_create(nt_allocator_arg(a),&(NtHullGeometry){.vertices=local,.vertex_count=h->vertex_count,.triangles=h->triangles,
                                                   .triangle_count=h->triangle_count},&hulls[i]);
        }
    if (r) {
        for (size_t i = 0; i < NT_SIM_MAX_BODIES; ++i) nt_hull_destroy(hulls[i]);
        if (remesh) { nt_heap_free(a,mesh); nt_heap_free(a,foam); nt_heap_free(a,transfer); nt_heap_free(a,water); }
        return r;
    }
    /* Emitter slots: kept by id, new ones the lowest free. */
    int slots[NT_SIM_MAX_EMITTERS];
    bool taken[NT_SIM_MAX_EMITTERS] = {0};
    for (size_t i = 0; i < next.o.emitter_count; ++i) {
        slots[i] = -1;
        for (uint32_t k = 0; k < NT_SIM_MAX_EMITTERS; ++k)
            if (s->emitters[k].used && s->emitters[k].def.id == next.emitters[i].id) { slots[i] = (int)k; taken[k] = true; }
    }
    for (uint32_t k = 0; k < NT_SIM_MAX_EMITTERS && !r; ++k)
        if (s->emitters[k].used && !taken[k]) r = remove_particles(s,k,s->emitters[k].generation);
    if (r) {
        for (size_t i = 0; i < NT_SIM_MAX_BODIES; ++i) nt_hull_destroy(hulls[i]);
        if (remesh) { nt_heap_free(a,mesh); nt_heap_free(a,foam); nt_heap_free(a,transfer); nt_heap_free(a,water); }
        return r;
    }
    /* Commit. */
    if (remesh) {
        nt_heap_free(a,s->mesh); nt_heap_free(a,s->foam); nt_heap_free(a,s->transfer); nt_heap_free(a,s->water);
        s->mesh = mesh; s->mesh_count = mesh_count; s->foam = foam; s->transfer = transfer; s->water = water;
        ++s->mesh_generation;
    }
    SimDefinition old = s->def;
    s->def = next;
    memset((void *)next_in,0,sizeof(*next_in));
    SimSurface surfaces[NT_SIM_MAX_SURFACES+1] = {{0}};
    for (size_t i = 0; i < s->def.o.surface_count; ++i) {
        const uint32_t id = s->def.surfaces[i].id;
        surfaces[id] = (SimSurface){.used=true,.index=i,.state=s->surfaces[id].used ? s->surfaces[id].state : (NtSurfaceResponse){0}};
    }
    memcpy(s->surfaces,surfaces,sizeof(surfaces));
    SimBody bodies[NT_SIM_MAX_BODIES];
    memset(bodies,0,sizeof(bodies));
    for (size_t i = 0; i < s->def.o.body_count; ++i) {
        const NtSimBody *d = &s->def.bodies[i];
        SimBody *b = &bodies[i];
        const SimBody *was = NULL;
        for (size_t k = 0; k < NT_SIM_MAX_BODIES; ++k) if (s->bodies[k].used && s->bodies[k].id == d->id) was = &s->bodies[k];
        *b = (SimBody){.used=true,.id=d->id,.def=*d,.hull=hulls[i]};
        if (was && same_vec(was->def.position,d->position) && same_vec(was->def.velocity,d->velocity) &&
            !was->def.hull == !d->hull) {
            b->state = was->state;
            memcpy(b->orientation,was->orientation,sizeof(b->orientation));
            b->angular_velocity = was->angular_velocity;
        } else place_body(b,d);
    }
    for (size_t k = 0; k < NT_SIM_MAX_BODIES; ++k) nt_hull_destroy(s->bodies[k].hull);
    memcpy(s->bodies,bodies,sizeof(bodies));
    for (uint32_t k = 0; k < NT_SIM_MAX_EMITTERS; ++k)
        if (s->emitters[k].used && !taken[k]) release_emitter(s,&s->emitters[k]);
    for (size_t i = 0; i < s->def.o.emitter_count; ++i) {
        if (slots[i] < 0) {
            uint32_t k = 0;
            while (k < NT_SIM_MAX_EMITTERS && (s->emitters[k].used || taken[k])) ++k;
            slots[i] = (int)k;
            taken[k] = true;
            s->emitters[k] = (SimEmitter){.used=true,.generation=++s->next_generation};
        }
        s->emitters[slots[i]].def = s->def.emitters[i];
    }
    for (uint32_t k = 0; k < NT_SIM_MAX_EMITTERS && !r; ++k) if (s->emitters[k].used) r = build_colliders(s,&s->emitters[k]);
    r = r ? r : nt_deposits_set_rules(s->deposits,0,&s->def.o.floor.deposits);
    for (uint32_t id = 1; id <= NT_SIM_MAX_SURFACES && !r; ++id) {
        const NtDepositRules none = {0};
        r = nt_deposits_set_rules(s->deposits,id,s->surfaces[id].used ? &s->def.surfaces[s->surfaces[id].index].deposits : &none);
    }
    def_free(a,&old);
    return r;
}

/* ---- Public ----------------------------------------------------------- */

NtResult nt_simulation_create(const NtAllocator *allocator, const NtSimulationOptions *options, NtSimulation **out)
{
    NtAllocator resolved;
    if (!out || !options || !nt_allocator_get(allocator,&resolved)) return NT_RESULT_INVALID_ARGUMENT;
    SimDefinition def;
    NtResult r = def_copy(&resolved,options,&def);
    if (r) return r;
    NtSimulation *s = nt_allocate(&resolved,sizeof(*s),NT_ALIGNMENT(NtSimulation));
    if (!s) { def_free(&resolved,&def); return NT_RESULT_ALLOCATION_FAILED; }
    memset(s,0,sizeof(*s));
    s->allocator = resolved;
    s->rate = options->steps_per_second ? options->steps_per_second : 120;
    s->capacity = options->particle_capacity ? options->particle_capacity : 2048;
    s->quantum = options->quantum ? options->quantum : 65536;
    s->limit = options->quantum ? options->limit : 32760;
    s->contact_normal = nt_heap_zalloc(&resolved,s->capacity*sizeof(NtVec3));
    s->contact_used = nt_heap_zalloc(&resolved,s->capacity*sizeof(bool));
    r = s->contact_normal && s->contact_used ? NT_RESULT_OK : NT_RESULT_ALLOCATION_FAILED;
    if (!r) r = nt_deposits_create(nt_allocator_arg(&resolved),&(NtDepositsOptions){.capacity=options->deposit_capacity ? options->deposit_capacity : 512,
                                                                  .tile_capacity=options->tile_capacity ? options->tile_capacity : 256},
                                   &s->deposits);
    if (!r) {
        s->program = (NtParticleProgram){.context=s,.birth=program_birth,.spawn=program_spawn,.integrate=program_integrate};
        NtParticleEmitterOptions o = nt_particle_emitter_options_default();
        o.capacity = s->capacity;
        o.program = &s->program;
        o.stepping = (NtParticleStepping){.rate=s->rate,.quantum=s->quantum,.limit=s->limit};
        r = nt_particle_emitter_create(nt_allocator_arg(&resolved),&o,&s->particles);
    }
    if (!r) r = apply(s,&def);
    def_free(&resolved,&def);
    if (r) { nt_simulation_destroy(s); return r; }
    *out = s;
    return NT_RESULT_OK;
}

void nt_simulation_destroy(NtSimulation *s)
{
    if (!s) return;
    const NtAllocator a = s->allocator;
    for (uint32_t k = 0; k < NT_SIM_MAX_EMITTERS; ++k) release_emitter(s,&s->emitters[k]);
    for (size_t k = 0; k < NT_SIM_MAX_BODIES; ++k) nt_hull_destroy(s->bodies[k].hull);
    nt_particle_emitter_destroy(s->particles);
    nt_deposits_destroy(s->deposits);
    nt_heap_free(&a,s->mesh); nt_heap_free(&a,s->foam); nt_heap_free(&a,s->transfer); nt_heap_free(&a,s->water);
    nt_heap_free(&a,s->births);
    nt_heap_free(&a,s->contact_normal);
    nt_heap_free(&a,s->contact_used);
    def_free(&a,&s->def);
    if (s->pending.used) def_free(&a,&s->pending.definition);
    nt_heap_free(&a,s->undo.definition);
    nt_heap_free(&a,s->undo.state);
    nt_release(&a,s,sizeof(*s),NT_ALIGNMENT(NtSimulation));
}

static bool same_rates(const NtSimFlow *a, const NtSimFlow *b, NtTimeUs before)
{
    size_t i = 0, j = 0;
    for (;;) {
        while (i < a->rate_count && a->rates[i].at_us >= before) ++i;
        while (j < b->rate_count && b->rates[j].at_us >= before) ++j;
        if (i == a->rate_count || j == b->rate_count) return i == a->rate_count && j == b->rate_count;
        if (a->rates[i].at_us != b->rates[j].at_us || a->rates[i].rate != b->rates[j].rate) return false;
        ++i; ++j;
    }
}

/* What a definition taking effect at time now may not change. */
static NtResult check_history(const NtSimulation *s, const SimDefinition *next, NtTimeUs now)
{
    for (size_t i = 0; i < next->o.flow_count; ++i) {
        const NtSimFlow *f = &next->flows[i], *was = sim_flow(s,f->id);
        const NtSimFlow none = {.id=f->id};
        if (!same_rates(was ? was : &none,f,now) || (!was && f->rate_count && f->rates[0].at_us < now)) return NT_RESULT_OUT_OF_RANGE;
    }
    for (size_t i = 0; i < next->o.sink_count; ++i) {
        const NtSimSink *k = &next->sinks[i], *was = sim_sink(s,k->surface);
        if (was && was->created_us < now) {
            if (k->flow != was->flow || k->fraction != was->fraction || k->capacity != was->capacity ||
                k->evaporation_us != was->evaporation_us || k->created_us != was->created_us) return NT_RESULT_OUT_OF_RANGE;
        } else if (k->created_us < now && now > 0) return NT_RESULT_OUT_OF_RANGE;
    }
    for (size_t i = 0; i < next->o.emitter_count; ++i) {
        const NtSimEmitter *e = &next->emitters[i], *was = NULL;
        for (uint32_t k = 0; k < NT_SIM_MAX_EMITTERS; ++k)
            if (s->emitters[k].used && s->emitters[k].def.id == e->id) was = &s->emitters[k].def;
        const bool running = was && was->spray_flow && was->spray_us < now;
        if (running && (e->spray_flow != was->spray_flow || e->spray_us != was->spray_us || e->spray_fraction != was->spray_fraction ||
                        e->particle_volume != was->particle_volume)) return NT_RESULT_OUT_OF_RANGE;
        if (!running && e->spray_flow && e->spray_us < now && now > 0) return NT_RESULT_OUT_OF_RANGE;
    }
    return NT_RESULT_OK;
}

static void forget_undo(NtSimulation *s)
{
    nt_heap_free(&s->allocator,s->undo.definition);
    nt_heap_free(&s->allocator,s->undo.state);
    memset(&s->undo,0,sizeof(s->undo));
}

NtResult nt_simulation_set(NtSimulation *s, const NtSimulationOptions *options)
{
    if (!s || !options) return NT_RESULT_INVALID_ARGUMENT;
    SimDefinition next;
    NtResult r = def_copy(&s->allocator,options,&next);
    if (r) return r;
    uint8_t *bytes = NULL;
    size_t size = 0;
    r = sim_definition_bytes(&s->allocator,&next,&bytes,&size);
    const bool back = !r && s->undo.valid && s->undo.step == s->step && size == s->undo.definition_size &&
                      !memcmp(bytes,s->undo.definition,size);
    if (!r && !back) r = check_history(s,&next,sim_step_time(s,s->step));
    if (back) {
        /* Back to the definition before the last set, with no step since. */
        r = apply(s,&next);
        if (!r) r = nt_simulation_restore(s,s->undo.state,s->undo.state_size);
        forget_undo(s);
        nt_heap_free(&s->allocator,bytes);
        def_free(&s->allocator,&next);
        return r;
    }
    uint8_t *before = NULL, *state = NULL;
    size_t before_size = 0, state_size = 0;
    if (!r) r = sim_definition_bytes(&s->allocator,&s->def,&before,&before_size);
    if (!r) r = nt_simulation_capture(s,NULL,0,&state_size);
    if (!r && !(state = nt_heap_alloc(&s->allocator,state_size))) r = NT_RESULT_ALLOCATION_FAILED;
    if (!r) r = nt_simulation_capture(s,state,state_size,&state_size);
    if (!r) r = apply(s,&next);
    nt_heap_free(&s->allocator,bytes);
    def_free(&s->allocator,&next);
    forget_undo(s);
    if (r) { nt_heap_free(&s->allocator,before); nt_heap_free(&s->allocator,state); return r; }
    s->undo.valid = true;
    s->undo.step = s->step;
    s->undo.definition = before;
    s->undo.definition_size = before_size;
    s->undo.state = state;
    s->undo.state_size = state_size;
    return NT_RESULT_OK;
}

NtResult nt_simulation_set_at(NtSimulation *s, const NtSimulationOptions *options, NtTimeUs at_us)
{
    if (!s || !options) return NT_RESULT_INVALID_ARGUMENT;
    if (at_us <= sim_step_time(s,s->step)) {
        if (s->pending.used) { def_free(&s->allocator,&s->pending.definition); s->pending.used = false; }
        return nt_simulation_set(s,options);
    }
    SimDefinition next;
    NtResult r = def_copy(&s->allocator,options,&next);
    if (!r) r = check_history(s,&next,at_us);
    if (r) { def_free(&s->allocator,&next); return r; }
    if (s->pending.used) def_free(&s->allocator,&s->pending.definition);
    s->pending = (SimPending){.used=true,.at_us=at_us,.definition=next};
    return NT_RESULT_OK;
}

NtResult nt_simulation_advance(NtSimulation *s, NtTimeUs now)
{
    if (!s) return NT_RESULT_INVALID_ARGUMENT;
    if (now > (UINT64_MAX-1)/s->rate) return NT_RESULT_OUT_OF_RANGE;
    const uint64_t desired = ((now+1)*s->rate-1)/1000000;
    while (s->step < desired) {
        NtResult r = step(s,s->step+1);
        if (!r && desired-s->step >= QUIET_STEPS) r = pass_quiet(s,desired);
        if (r) return r;
    }
    if (s->pending.used && s->pending.at_us <= sim_step_time(s,s->step)) {
        SimDefinition next = s->pending.definition;
        s->pending.used = false;
        memset(&s->pending.definition,0,sizeof(s->pending.definition));
        const NtResult r = apply(s,&next);
        def_free(&s->allocator,&next);
        return r;
    }
    return NT_RESULT_OK;
}

NtResult nt_simulation_clock(const NtSimulation *s, uint64_t *step_out, NtTimeUs *at_us)
{
    if (!s || !step_out || !at_us) return NT_RESULT_INVALID_ARGUMENT;
    *step_out = s->step;
    *at_us = sim_step_time(s,s->step);
    return NT_RESULT_OK;
}

const NtSimulationOptions *nt_simulation_options(const NtSimulation *s) { return s ? &s->def.o : NULL; }

/* ---- Queries ---------------------------------------------------------- */

NtResult nt_simulation_surface_state(const NtSimulation *s, uint32_t id, NtSurfaceResponse *out)
{
    if (!s || !out) return NT_RESULT_INVALID_ARGUMENT;
    if (!sim_surface(s,id)) return NT_RESULT_OUT_OF_RANGE;
    *out = s->surfaces[id].state;
    return NT_RESULT_OK;
}

NtResult nt_simulation_body_state(const NtSimulation *s, uint32_t id, NtFloatSphere *out)
{
    if (!s || !out) return NT_RESULT_INVALID_ARGUMENT;
    for (size_t k = 0; k < NT_SIM_MAX_BODIES; ++k)
        if (s->bodies[k].used && s->bodies[k].id == id) { *out = s->bodies[k].state; return NT_RESULT_OK; }
    return NT_RESULT_OUT_OF_RANGE;
}

NtResult nt_simulation_flow_state(const NtSimulation *s, uint32_t id, NtTimeUs at, NtFlowSample *out)
{
    if (!s || !out) return NT_RESULT_INVALID_ARGUMENT;
    const NtSimFlow *f = sim_flow(s,id);
    return f ? sim_flow_at(f,at,out) : NT_RESULT_OUT_OF_RANGE;
}

NtResult nt_simulation_sink_state(const NtSimulation *s, uint32_t surface, NtTimeUs at, double out[3])
{
    if (!s || !out) return NT_RESULT_INVALID_ARGUMENT;
    const NtSimSink *k = sim_sink(s,surface);
    return k ? sim_sink_at(s,k,at,out) : NT_RESULT_OUT_OF_RANGE;
}

NtResult nt_simulation_thickness_state(const NtSimulation *s, uint32_t surface, NtTimeUs at, double *rate,
                                       NtFlowSection *section, NtFlowSectionSample *out)
{
    if (!s || !rate || !section || !out) return NT_RESULT_INVALID_ARGUMENT;
    for (size_t i = 0; i < s->def.o.thickness_count; ++i)
        if (s->def.thickness[i].surface == surface) return sim_section_at(s,(int)i,at,section,rate,out);
    return NT_RESULT_OUT_OF_RANGE;
}

NtResult nt_simulation_triangle_count(const NtSimulation *s, size_t *count)
{
    if (!s || !count) return NT_RESULT_INVALID_ARGUMENT;
    *count = s->mesh_count;
    return NT_RESULT_OK;
}

NtResult nt_simulation_triangle(const NtSimulation *s, size_t index, NtSimTriangle *out)
{
    if (!s || !out) return NT_RESULT_INVALID_ARGUMENT;
    if (index >= s->mesh_count) return NT_RESULT_OUT_OF_RANGE;
    *out = s->mesh[index].t;
    return NT_RESULT_OK;
}

NtResult nt_simulation_facet(const NtSimulation *s, size_t index, NtTimeUs now, bool *shown, NtVec3 out[3])
{
    if (!s || !shown || !out) return NT_RESULT_INVALID_ARGUMENT;
    if (index >= s->mesh_count) return NT_RESULT_OUT_OF_RANGE;
    const SimTriangle *t = &s->mesh[index];
    for (int k = 0; k < 3; ++k) out[k] = t->t.vertices[k];
    *shown = true;
    const NtSimSurface *q = sim_surface(s,t->t.surface);
    if (!q) return NT_RESULT_OK;
    if (t->prism) {
        NtFlowSection section;
        NtFlowSectionSample depth;
        const NtResult r = sim_section_at(s,t->thickness,now,&section,NULL,&depth);
        if (r) return r;
        if (!(depth.depth > 0)) { *shown = false; return NT_RESULT_OK; }
        const NtResult placed = nt_flow_prism_place(&t->face,s->def.thickness[t->thickness].direction,depth.depth,
                                                    section.maximum_depth,out);
        if (placed) return placed;
    }
    for (int k = 0; k < 3 && q->wave_count; ++k) {
        NtWaterWaveSample w;
        const NtResult r = nt_angular_wave_sample(q->waves,q->wave_count,(NtPoint){out[k].x,out[k].z},now/1e6,
                                                  &s->def.o.wave_math,&w);
        if (r) return r;
        out[k].y += w.height;
    }
    return NT_RESULT_OK;
}

NtResult nt_simulation_cell_state(const NtSimulation *s, size_t index, NtFoamCell *foam, NtFoamTransfer *transfer,
                                  NtWaterCell *water)
{
    if (!s) return NT_RESULT_INVALID_ARGUMENT;
    if (index >= s->mesh_count) return NT_RESULT_OUT_OF_RANGE;
    if (foam) *foam = s->foam[index];
    if (transfer) *transfer = s->transfer[index];
    if (water) *water = s->water[index];
    return NT_RESULT_OK;
}

static NtSimParticle particle_of(const NtSimulation *s, const NtParticleState *p)
{
    const SimEmitter *slot = &s->emitters[sim_slot(p->user)];
    return (NtSimParticle){.id=p->ordinal+1,.slot=p->slot,.emitter=slot->used ? slot->def.id : 0,.phase=p->phase,
                           .born_step=p->born_step,.life_steps=p->life_steps,.seed=sim_seed(p->user),.shape=sim_shape(p->user),
                           .position={p->position[0],p->position[1],p->position[2]},
                           .velocity={p->velocity[0],p->velocity[1],p->velocity[2]},.size=p->size,.angle=p->angle,.heat=p->heat,
                           .contact=s->contact_used[p->slot],.contact_normal=s->contact_normal[p->slot]};
}

NtResult nt_simulation_particles(const NtSimulation *s, NtSimParticle *out, size_t capacity, size_t *count)
{
    if (!s || !count || (!out && capacity)) return NT_RESULT_INVALID_ARGUMENT;
    size_t live;
    NtResult r = nt_particle_emitter_states(s->particles,NULL,0,&live);
    if (r) return r;
    *count = live;
    if (!out) return NT_RESULT_OK;
    if (capacity < live) return NT_RESULT_INSUFFICIENT_BUFFER;
    if (!live) return NT_RESULT_OK;
    NtParticleState *states = nt_heap_alloc(&s->allocator,live*sizeof(NtParticleState));
    if (!states) return NT_RESULT_ALLOCATION_FAILED;
    r = nt_particle_emitter_states(s->particles,states,live,&live);
    for (size_t i = 0; !r && i < live; ++i) out[i] = particle_of(s,&states[i]);
    nt_heap_free(&s->allocator,(void *)states);
    return r;
}

NtResult sim_particle_states(const NtSimulation *s, NtParticleState **out, size_t *count);
NtResult sim_particle_states(const NtSimulation *s, NtParticleState **out, size_t *count)
{
    size_t live;
    NtResult r = nt_particle_emitter_states(s->particles,NULL,0,&live);
    *out = NULL;
    *count = 0;
    if (r || !live) return r;
    NtParticleState *states = nt_heap_alloc(&s->allocator,live*sizeof(NtParticleState));
    if (!states) return NT_RESULT_ALLOCATION_FAILED;
    r = nt_particle_emitter_states(s->particles,states,live,&live);
    if (r) { nt_heap_free(&s->allocator,states); return r; }
    *out = states;
    *count = live;
    return NT_RESULT_OK;
}

NtSimParticle sim_particle_of(const NtSimulation *s, const NtParticleState *p);
NtSimParticle sim_particle_of(const NtSimulation *s, const NtParticleState *p) { return particle_of(s,p); }

const NtDeposits *nt_simulation_deposits(const NtSimulation *s) { return s ? s->deposits : NULL; }

NtResult nt_simulation_floor_wetness(const NtSimulation *s, double *out)
{
    if (!s || !out) return NT_RESULT_INVALID_ARGUMENT;
    *out = s->floor_wetness;
    return NT_RESULT_OK;
}
