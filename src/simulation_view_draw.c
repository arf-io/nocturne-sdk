/* Drawing the simulation scene in its stated order, its stock
 * painters, its tree node and its captures. */
#include "simulation_view_internal.h"

#include "controls_internal.h"

#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

NtResult sim_particle_states(const NtSimulation *s, NtParticleState **out, size_t *count);
NtSimParticle sim_particle_of(const NtSimulation *s, const NtParticleState *p);

#define TRY(call) do { const NtResult status_ = (call); if (status_ != NT_RESULT_OK) return status_; } while (0)

static NtRgba opaque(NtRgba c) { c.alpha = 255; return c; }

static NtLayerInk ink(NtRgba color, double alpha, NtLayerTag tag) { return (NtLayerInk){.color=opaque(color),.alpha=alpha,.tag=tag}; }

/* ---- Camera ----------------------------------------------------------- */

NtResult nt_simulation_camera(const NtSimulation *s, NtCellSize cells, NtLayerCamera *out)
{
    if (!s || !out) return NT_RESULT_INVALID_ARGUMENT;
    const NtSimCamera *c = &s->def.o.camera;
    const NtMath *m = &s->def.o.math;
    const double columns = c->columns ? c->columns : cells.columns, rows = c->rows ? c->rows : cells.rows;
    const double fov = c->fov ? c->fov : 60;
    const double cy = nt_math_cos(m,c->yaw), sy = nt_math_sin(m,c->yaw), cp = nt_math_cos(m,c->pitch);
    const double sp = nt_math_sin(m,c->pitch), cr = nt_math_cos(m,c->roll), sr = nt_math_sin(m,c->roll);
    const NtVec3 a = {cy,0,sy}, b = {-sy*sp,cp,cy*sp};
    *out = (NtLayerCamera){
        .position=c->position,
        .forward={sy*cp,sp,-cy*cp},
        .right={a.x*cr+b.x*sr,a.y*cr+b.y*sr,a.z*cr+b.z*sr},
        .up={b.x*cr+a.x*-sr,b.y*cr+a.y*-sr,b.z*cr+a.z*-sr},
        .center={columns,rows*2.0},
        .focal=rows*2*nt_math_cos(m,fov*.5)/nt_math_sin(m,fov*.5),
        .scale=c->span ? columns*2/c->span : 0,
        .near_plane=c->near_plane ? c->near_plane : .15,.far_plane=c->far_plane ? c->far_plane : 500,
        .orthographic=c->orthographic,
    };
    return NT_RESULT_OK;
}

/* ---- Stock painters --------------------------------------------------- */

NtResult nt_simulation_paint_floor(const NtSimFloorDraw *d)
{
    if (!d || !d->raster || !d->camera || !d->floor) return NT_RESULT_INVALID_ARGUMENT;
    const NtSimFloor *f = d->floor;
    const NtSamplingMode sampling = sim_dictated(f->sampling,NT_SAMPLE_HALF_BLOCK);
    const NtLayerTag lines = {.owner=1,.role=sampling == NT_SAMPLE_BRAILLE ? NT_LAYER_DETAIL : NT_LAYER_FILL,.priority=0,
                              .sampling=sampling};
    const NtLayerTag matte = {.owner=1,.role=NT_LAYER_FILL,.priority=0,.sampling=sampling};
    const double h = f->height;
    for (int i = -10; i <= 10; ++i) {
        TRY(nt_layer_raster_line(d->raster,d->camera,(NtVec3){i*5,h,-50},(NtVec3){i*5,h,50},ink(f->line_color,f->alpha,lines)));
        TRY(nt_layer_raster_line(d->raster,d->camera,(NtVec3){-50,h,i*5},(NtVec3){50,h,i*5},ink(f->line_color,f->alpha,lines)));
    }
    const NtVec3 a[3] = {{-50,h,-50},{50,h,-50},{50,h,50}}, b[3] = {{-50,h,-50},{50,h,50},{-50,h,50}};
    TRY(nt_layer_raster_triangle(d->raster,d->camera,a,ink(f->matte_color,f->alpha*.18,matte)));
    return nt_layer_raster_triangle(d->raster,d->camera,b,ink(f->matte_color,f->alpha*.18,matte));
}

NtResult nt_simulation_shade(const NtSimSurfaceDraw *d, NtLayerInk *out)
{
    if (!d || !out) return NT_RESULT_INVALID_ARGUMENT;
    const NtSimSurface *q = d->surface;
    if (!q) return NT_RESULT_OK;
    const NtSurfaceResponseShade shade = {
        .wetness=d->response.wetness,.darkening=q->darkening,.wet_color={0,0,0,255},
        .heat=d->response.heat,.heat_strength=q->heat_strength,.heat_color=opaque(q->heat_color),
        .foam=q->foam ? d->foam : 0,.foam_color=opaque(q->foam_color)};
    NtRgba color = out->color;
    TRY(nt_surface_response_shade(&shade,color,&color));
    const double local = d->sink_wetness > d->water_wetness ? d->sink_wetness : d->water_wetness, dim = 1-.35*local;
    out->color = (NtRgba){(uint8_t)(color.red*dim),(uint8_t)(color.green*dim),(uint8_t)(color.blue*dim),255};
    return NT_RESULT_OK;
}

NtResult nt_simulation_paint_body(const NtSimBodyDraw *d)
{
    if (!d || !d->raster || !d->camera || !d->body) return NT_RESULT_INVALID_ARGUMENT;
    const NtLayerInk fill = ink(d->body->color,1,d->tag);
    if (d->hull_vertices) {
        const NtSimHull *h = d->body->hull;
        for (size_t k = 0; k < h->triangle_count; ++k) {
            const NtVec3 face[3] = {d->hull_vertices[h->triangles[k].indices[0]],d->hull_vertices[h->triangles[k].indices[1]],
                                    d->hull_vertices[h->triangles[k].indices[2]]};
            TRY(nt_layer_raster_triangle(d->raster,d->camera,face,fill));
        }
        return NT_RESULT_OK;
    }
    const NtVec3 p = d->state.position;
    const double r = d->body->sphere.radius ? d->body->sphere.radius : 1;
    const NtVec3 v[6] = {{p.x+r,p.y+0,p.z+0},{p.x+0,p.y+0,p.z+r},{p.x-r,p.y+0,p.z+0},{p.x+0,p.y+0,p.z-r},
                         {p.x+0,p.y+r,p.z+0},{p.x+0,p.y-r,p.z+0}};
    for (int k = 0; k < 4; ++k)
        for (int pole = 4; pole < 6; ++pole) {
            const NtVec3 face[3] = {v[k],v[(k+1)%4],v[pole]};
            TRY(nt_layer_raster_triangle(d->raster,d->camera,face,fill));
        }
    return NT_RESULT_OK;
}

/* A splash is an 18-sided ring growing 3 units a second across the surface
 * it struck at 0.45; otherwise a trail at 0.55 behind a disc of its size. */
NtResult nt_simulation_paint_particle(const NtSimParticleDraw *d)
{
    if (!d || !d->raster || !d->camera || !d->particle || !d->emitter || !d->simulation) return NT_RESULT_INVALID_ARGUMENT;
    const NtSimParticle *p = d->particle;
    const NtMath *m = &d->simulation->def.o.math;
    const NtRgba color = d->emitter->color;
    if (p->phase == NT_SIM_SPLASH) {
        const double radius = d->age*3;
        NtVec3 tangent = {1,0,0}, bitangent = {0,0,1}, normal = {0,1,0};
        if (p->contact) {
            normal = p->contact_normal;
            sim_basis(m,normal,&tangent,&bitangent);
        }
        const NtVec3 offset = sv_add(p->position,sv_scale(normal,.035));
        for (int k = 0; k < 18; ++k) {
            const NtVec3 u = sv_add(offset,sv_add(sv_scale(tangent,nt_math_cos(m,k*20)*radius),
                                                  sv_scale(bitangent,nt_math_sin(m,k*20)*radius)));
            const NtVec3 w = sv_add(offset,sv_add(sv_scale(tangent,nt_math_cos(m,(k+1)*20)*radius),
                                                  sv_scale(bitangent,nt_math_sin(m,(k+1)*20)*radius)));
            TRY(nt_layer_raster_line(d->raster,d->camera,u,w,ink(color,d->fade*.45,d->tag)));
        }
        return NT_RESULT_OK;
    }
    const NtVec3 trail = sv_sub(p->position,sv_scale(p->velocity,d->emitter->trail_us/1e6));
    TRY(nt_layer_raster_line(d->raster,d->camera,trail,p->position,ink(color,d->fade*.55,d->tag)));
    return nt_layer_raster_point(d->raster,d->camera,p->position,p->size,ink(color,d->fade,d->tag));
}

NtResult nt_simulation_paint_deposit(const NtSimDepositDraw *d)
{
    if (!d || !d->raster || !d->camera || !d->deposit) return NT_RESULT_INVALID_ARGUMENT;
    return nt_layer_raster_point(d->raster,d->camera,d->deposit->position,d->deposit->size,
                                 ink(d->deposit->color,d->fade,d->tag));
}

NtResult nt_simulation_paint_tile(const NtSimDepositDraw *d)
{
    if (!d || !d->raster || !d->camera || !d->tile) return NT_RESULT_INVALID_ARGUMENT;
    const NtDepositShape *shape = &d->tile->shape;
    const NtLayerInk fill = ink(shape->color,sv_clamp(d->tile->count*.055,.08,.6)*d->fade,d->tag);
    if (shape->vertex_count >= 3) TRY(nt_layer_raster_triangle(d->raster,d->camera,shape->vertices,fill));
    if (shape->vertex_count == 4) {
        const NtVec3 second[3] = {shape->vertices[0],shape->vertices[2],shape->vertices[3]};
        TRY(nt_layer_raster_triangle(d->raster,d->camera,second,fill));
    }
    return NT_RESULT_OK;
}

/* ---- Drawing ---------------------------------------------------------- */

static NtResult solid(void *user, const NtBackdropView *view, double scalar, NtRgba *out)
{
    (void)user; (void)scalar;
    *out = view->background;
    return NT_RESULT_OK;
}

static NtResult environment(const NtSimulation *s, NtCellSize cells, NtTimeUs now, NtLayerRaster *raster)
{
    const NtSimulationOptions *o = &s->def.o;
    const NtSimCamera *c = &o->camera;
    const NtBackdropLayer stock = {.kind=NT_BACKDROP_LAYER_FIELD,.field={.color=solid,.grid=NT_BACKDROP_SAMPLES,.sampling=o->sampling}};
    const NtBackdropView view = {.size=cells,.time=now,.background=opaque(o->background),
                                 .camera={.position=c->position,.yaw=c->yaw,.pitch=c->pitch,.roll=c->roll},
                                 .fov_degrees=c->fov ? c->fov : 60,.near_depth=c->near_plane ? c->near_plane : .15,
                                 .far_depth=c->far_plane ? c->far_plane : 500,.target=raster};
    return o->environment_count ? nt_backdrop_render(o->environment,o->environment_count,&view,NULL)
                                : nt_backdrop_render(&stock,1,&view,NULL);
}

static NtResult draw_mesh(const NtSimulation *s, NtLayerRaster *r, const NtLayerCamera *view, NtTimeUs now)
{
    const NtSimulationOptions *o = &s->def.o;
    const NtSamplingMode sampling = sim_dictated(o->mesh_sampling,NT_SAMPLE_HALF_BLOCK);
    double alpha[NT_SIM_MAX_SURFACES+1], wet[NT_SIM_MAX_SURFACES+1];
    for (uint32_t id = 0; id <= NT_SIM_MAX_SURFACES; ++id) {
        alpha[id] = 1;
        wet[id] = 0;
        const NtSimSurface *q = sim_surface(s,id);
        if (!q) continue;
        if (q->flow) {
            NtFlowSample flow;
            TRY(sim_flow_at(sim_flow(s,q->flow),now,&flow));
            const double a = flow.ports[q->flow_stage+1].rate/q->reference_flux;
            alpha[id] = a < 0 ? 0 : a > 1 ? 1 : a;
        }
        const NtSimSink *k = sim_sink(s,id);
        if (k) {
            double sink[3];
            TRY(sim_sink_at(s,k,now,sink));
            wet[id] = sink[2];
        }
    }
    for (size_t i = 0; i < s->mesh_count; ++i) {
        const SimTriangle *t = &s->mesh[i];
        const NtSimSurface *q = sim_surface(s,t->t.surface);
        bool shown;
        NtSimSurfaceDraw d = {.simulation=s,.surface=q,.triangle=i,.now=now};
        TRY(nt_simulation_facet(s,i,now,&shown,d.vertices));
        if (!shown || (q && q->hidden)) continue;
        NtLayerInk fill = {.color=opaque(t->t.color),.alpha=t->t.alpha,
                           .tag={.owner=q ? 0x40000000u|t->t.surface : 2,.role=NT_LAYER_FILL,.priority=0,.sampling=sampling}};
        if (q) {
            NtWaterCellSample held = {0};
            if (q->water) TRY(nt_water_cell_sample(&q->water_options,&s->water[i],now,&held));
            d.response = s->surfaces[t->t.surface].state;
            d.foam = s->foam[i].density;
            d.water_wetness = held.wetness;
            d.sink_wetness = wet[t->t.surface];
            d.flow_alpha = alpha[t->t.surface];
            fill.alpha = t->t.alpha*alpha[t->t.surface];
        } else d.flow_alpha = 1;
        TRY(o->painters.shade ? o->painters.shade(o->painters.user,&d,&fill) : nt_simulation_shade(&d,&fill));
        TRY(nt_layer_raster_triangle(r,view,d.vertices,fill));
    }
    return NT_RESULT_OK;
}

static NtResult draw_bodies(const NtSimulation *s, NtLayerRaster *r, const NtLayerCamera *view)
{
    const NtSimulationOptions *o = &s->def.o;
    for (size_t i = 0; i < NT_SIM_MAX_BODIES; ++i) {
        const SimBody *b = &s->bodies[i];
        if (!b->used || b->def.hidden) continue;
        NtVec3 vertices[NT_HULL_MAX_VERTICES];
        if (b->def.hull) TRY(sim_hull_vertices(b,vertices));
        const NtSimBodyDraw d = {.raster=r,.camera=view,.simulation=s,.body=&b->def,.state=b->state,
                                 .hull_vertices=b->def.hull ? vertices : NULL,
                                 .tag={.owner=0x41000000u|b->id,.role=NT_LAYER_FILL,.priority=0,
                                       .sampling=sim_dictated(o->mesh_sampling,NT_SAMPLE_HALF_BLOCK)}};
        TRY(o->painters.body ? o->painters.body(o->painters.user,&d) : nt_simulation_paint_body(&d));
    }
    return NT_RESULT_OK;
}

static const SimEmitter *emitter_of(const NtSimulation *s, uint64_t user)
{
    const SimEmitter *e = &s->emitters[sim_slot(user)];
    return e->used && e->generation == sim_generation(user) ? e : NULL;
}

static NtResult draw_particles(const NtSimulation *s, NtLayerRaster *r, const NtLayerCamera *view, NtTimeUs now)
{
    NtParticleState *states;
    size_t count;
    TRY(sim_particle_states(s,&states,&count));
    NtResult result = NT_RESULT_OK;
    for (size_t i = 0; i < count && !result; ++i) {
        const NtParticleState *p = &states[i];
        const SimEmitter *slot = emitter_of(s,p->user);
        if (!slot) continue;
        const NtSimEmitter *e = &slot->def;
        const double age = (double)(uint32_t)(s->step-p->born_step)/s->rate, life = p->life_steps/(double)s->rate;
        double fade = sv_clamp(age/(e->birth_fade_us/1e6+.001),0,1)*sv_clamp((life-age)/(e->death_fade_us/1e6+.001),0,1)*e->alpha;
        const NtTimeUs tail = e->tail_us ? e->tail_us : 3000000;
        if (slot->stopping && e->ending == NT_SIM_ENDING_DISSOLVE)
            fade *= 1-sv_clamp((double)(sim_step_time(s,s->step)-slot->stop_us)/(double)tail,0,1);
        if (slot->stopping && e->ending == NT_SIM_ENDING_QUENCH) fade *= p->heat;
        const NtSimParticle particle = sim_particle_of(s,p);
        const NtSimParticleDraw d = {.raster=r,.camera=view,.simulation=s,.emitter=e,.particle=&particle,.step=s->step,.now=now,
                                     .age=age,.life=life,.fade=fade,.ending=slot->stopping,
                                     .tag={.owner=0x20000000u|(p->slot+1),.role=NT_LAYER_DETAIL,.priority=2,
                                           .sampling=sim_dictated(e->sampling,NT_SAMPLE_BRAILLE)},
                                     .stop_us=slot->stopping ? slot->stop_us : 0};
        result = e->paint ? e->paint(e->user,&d) : nt_simulation_paint_particle(&d);
    }
    nt_heap_free(&s->allocator,states);
    return result;
}

static NtResult draw_deposits(const NtSimulation *s, NtLayerRaster *r, const NtLayerCamera *view, NtTimeUs now)
{
    const NtSimulationOptions *o = &s->def.o;
    const NtTimeUs at = sim_step_time(s,s->step);
    size_t capacity, tiles;
    TRY(nt_deposits_capacity(s->deposits,&capacity,&tiles));
    for (size_t i = 0; i < capacity; ++i) {
        bool used;
        NtDeposit d;
        TRY(nt_deposits_get(s->deposits,i,&used,&d));
        if (!used) continue;
        NtDepositRules rules;
        double fade;
        TRY(nt_deposits_rules(s->deposits,d.surface,&rules));
        TRY(nt_deposits_fade(&rules,d.at_us,at,&fade));
        const SimEmitter *slot = emitter_of(s,d.user);
        const NtSimEmitter *e = slot ? &slot->def : NULL;
        const NtSimParticle particle = sim_particle_of(s,&d.particle);
        const NtSimDepositDraw draw = {.raster=r,.camera=view,.simulation=s,.emitter=e,.particle=&particle,.deposit=&d,.slot=i,
                                       .now=now,.fade=.7*fade,
                                       .tag={.owner=0x30000000u|(uint32_t)(i+1),.role=NT_LAYER_DETAIL,.priority=2,
                                             .sampling=sim_dictated(e ? e->sampling : NT_SAMPLE_HYBRID,NT_SAMPLE_BRAILLE)}};
        TRY(e && e->paint_deposit ? e->paint_deposit(e->user,&draw) : nt_simulation_paint_deposit(&draw));
    }
    for (size_t i = 0; i < tiles; ++i) {
        bool used;
        NtDepositTile t;
        TRY(nt_deposits_tile(s->deposits,i,&used,&t));
        if (!used) continue;
        NtDepositRules rules;
        double fade;
        TRY(nt_deposits_rules(s->deposits,t.surface,&rules));
        TRY(nt_deposits_fade(&rules,t.at_us,at,&fade));
        const SimEmitter *slot = emitter_of(s,t.first.user);
        const NtSimParticle particle = sim_particle_of(s,&t.first.particle);
        const NtLayerTag tag = t.surface ? (NtLayerTag){.owner=0x40010000u|(uint32_t)(i+1),.role=NT_LAYER_FILL,.priority=0,
                                                        .sampling=sim_dictated(o->mesh_sampling,NT_SAMPLE_HALF_BLOCK)}
                                         : (NtLayerTag){.owner=3,.role=NT_LAYER_FILL,.priority=0,
                                                        .sampling=sim_dictated(o->floor.sampling,NT_SAMPLE_HALF_BLOCK)};
        const NtSimDepositDraw draw = {.raster=r,.camera=view,.simulation=s,.emitter=slot ? &slot->def : NULL,.particle=&particle,
                                       .tile=&t,.slot=i,
                                       .now=now,.fade=fade,.tag=tag};
        TRY(o->painters.tile ? o->painters.tile(o->painters.user,&draw) : nt_simulation_paint_tile(&draw));
    }
    return NT_RESULT_OK;
}

NtResult nt_simulation_draw_with(const NtSimulation *s, NtLayerRaster *raster, NtTimeUs now, const NtSimulationDraw *draw)
{
    if (!s || !raster) return NT_RESULT_INVALID_ARGUMENT;
    const unsigned geometry = NT_SIM_DRAW_FLOOR|NT_SIM_DRAW_MESH|NT_SIM_DRAW_BODIES|NT_SIM_DRAW_PARTICLES|NT_SIM_DRAW_DEPOSITS;
    const unsigned parts = draw && draw->parts ? draw->parts : ~0u;
    const NtCellSize samples = nt_layer_raster_samples(raster), cells = {samples.columns/2,samples.rows/4};
    const NtSimulationOptions *o = &s->def.o;
    if (parts & NT_SIM_DRAW_ENVIRONMENT) TRY(environment(s,cells,now,raster));
    if (!(parts & geometry)) return NT_RESULT_OK;
    NtLayerCamera view;
    if (draw && draw->camera) view = *draw->camera;
    else TRY(nt_simulation_camera(s,cells,&view));
    if ((parts & NT_SIM_DRAW_FLOOR) && o->floor.visible) {
        const NtSimFloorDraw d = {.raster=raster,.camera=&view,.simulation=s,.floor=&o->floor,.wetness=s->floor_wetness};
        TRY(o->painters.floor ? o->painters.floor(o->painters.user,&d) : nt_simulation_paint_floor(&d));
    }
    if (parts & NT_SIM_DRAW_MESH) TRY(draw_mesh(s,raster,&view,now));
    if (parts & NT_SIM_DRAW_BODIES) TRY(draw_bodies(s,raster,&view));
    if (parts & NT_SIM_DRAW_PARTICLES) {
        TRY(draw_particles(s,raster,&view,now));
        if (o->painters.particles) TRY(o->painters.particles(o->painters.user,s,raster,&view,now));
    }
    return parts & NT_SIM_DRAW_DEPOSITS ? draw_deposits(s,raster,&view,now) : NT_RESULT_OK;
}

NtResult nt_simulation_draw(const NtSimulation *s, NtLayerRaster *raster, NtTimeUs now)
{
    return nt_simulation_draw_with(s,raster,now,NULL);
}

/* ---- The tree node ---------------------------------------------------- */

typedef struct View {
    NtAllocator allocator;
    NtSimulation *simulation;
    NtLayerRasterOptions raster;
    NtLayerResolve resolve;
    void *resolve_user;
    NtCellSize preferred;
} View;

static void dispose_view(void *value)
{
    View *v = value;
    const NtAllocator a = v->allocator;
    nt_simulation_destroy(v->simulation);
    nt_heap_free(&a,v);
}

static NtResult measure_view(const void *value, NtMeasureContext *context, NtConstraints bounds, NtCellSize *out)
{
    const View *v = value;
    if (nt_measure_child_count(context)) return NT_RESULT_INVALID_ARGUMENT;
    *out = nt_control_fit(v->preferred,bounds);
    if (bounds.columns.bounded) out->columns = bounds.columns.max;
    if (bounds.rows.bounded) out->rows = bounds.rows.max;
    return NT_RESULT_OK;
}

static NtResult update_view(void *value, NtUpdateInfo info, NtUpdateReply *reply)
{
    View *v = value;
    TRY(nt_simulation_advance(v->simulation,info.now));
    reply->invalidate = NT_INVALIDATE_PAINT;
    if (info.motion == NT_MOTION_FULL) {
        const NtTimeUs next = sim_step_time(v->simulation,v->simulation->step+1);
        reply->next = (NtDeadline){.scheduled=true,.at=next > info.now ? next : info.now+1};
    }
    return NT_RESULT_OK;
}

static NtResult paint_view(const void *value, NtPaintContext *paint, NtCellSize assigned)
{
    const View *v = value;
    if (!assigned.columns || !assigned.rows) return NT_RESULT_OK;
    const NtLayerRasterOptions *o = &v->raster;
    const NtLayerRasterOptions ro = {.cells=assigned,.layers=o->layers,.kept_layers=o->kept_layers,.depth_scale=o->depth_scale,
                                     .merge_depth=o->merge_depth,
                                     .sampling=o->sampling ? o->sampling : v->simulation->def.o.sampling};
    NtLayerRaster *raster = NULL;
    NtResult r = nt_layer_raster_create(nt_allocator_arg(&v->allocator),&ro,&raster);
    if (!r) r = nt_layer_raster_clear(raster,opaque(v->simulation->def.o.background));
    if (!r) r = nt_simulation_draw(v->simulation,raster,nt_paint_time(paint));
    if (!r) r = nt_layer_raster_paint(raster,paint,(NtCellPoint){0,0},v->resolve,v->resolve_user);
    nt_layer_raster_destroy(raster);
    return r;
}

static const NtComponentOps view_ops = {.measure=measure_view,.layout=nt_control_leaf,.update=update_view,.paint=paint_view,
                                        .event=NULL,.dispose=dispose_view};

NtResult nt_simulation_view_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount, const NtSimulationViewOptions *options,
                                  NtNodeId *out)
{
    NtResult r = nt_control_validate_mount(tree,parent,out);
    if (r) return r;
    if (!options) return NT_RESULT_INVALID_ARGUMENT;
    tree->busy = true;
    View *v = nt_heap_zalloc(&tree->allocator,sizeof *v);
    r = v ? nt_simulation_create(nt_allocator_arg(&tree->allocator),&options->simulation,&v->simulation)
          : NT_RESULT_ALLOCATION_FAILED;
    tree->busy = false;
    if (r) { nt_heap_free(&tree->allocator,v); return r; }
    v->allocator = tree->allocator;
    v->raster = options->raster;
    v->resolve = options->resolve;
    v->resolve_user = options->resolve_user;
    v->preferred = options->preferred;
    r = nt_tree_mount(tree,parent,&view_ops,v,mount,out);
    if (r) dispose_view(v);
    return r;
}

static NtResult view_lookup(NtTree *tree, NtNodeId node, View **out)
{
    if (!tree) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    void *state;
    TRY(nt_control_lookup(tree,node,&view_ops,&state));
    *out = state;
    return NT_RESULT_OK;
}

static NtResult view_set(NtTree *tree, NtNodeId node, const NtSimulationViewOptions *options, bool timed, NtTimeUs at)
{
    View *v;
    TRY(view_lookup(tree,node,&v));
    if (!options) return NT_RESULT_INVALID_ARGUMENT;
    tree->busy = true;
    const NtResult r = timed ? nt_simulation_set_at(v->simulation,&options->simulation,at)
                             : nt_simulation_set(v->simulation,&options->simulation);
    tree->busy = false;
    if (r) return r;
    v->raster = options->raster;
    v->resolve = options->resolve;
    v->resolve_user = options->resolve_user;
    v->preferred = options->preferred;
    nt_tree_dirty(tree,NT_INVALIDATE_LAYOUT);
    return NT_RESULT_OK;
}

NtResult nt_simulation_view_set(NtTree *tree, NtNodeId node, const NtSimulationViewOptions *options)
{
    return view_set(tree,node,options,false,0);
}

NtResult nt_simulation_view_set_at(NtTree *tree, NtNodeId node, const NtSimulationViewOptions *options, NtTimeUs at_us)
{
    return view_set(tree,node,options,true,at_us);
}

NtResult nt_simulation_view_get(NtTree *tree, NtNodeId node, NtSimulation **out)
{
    if (!out) return NT_RESULT_INVALID_ARGUMENT;
    View *v;
    TRY(view_lookup(tree,node,&v));
    *out = v->simulation;
    return NT_RESULT_OK;
}
