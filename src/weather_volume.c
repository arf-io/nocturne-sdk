/* Stepped weather: silver-squall rain and snowglobe snow are simulated, not
 * sampled. A stepped emitter runs 120 steps a second with positions and
 * velocities held in 1/65536 units; these formulas spawn a particle in a box
 * around the emitter and integrate gravity, drag toward a gusting wind and,
 * for snow, flutter and lift. Rain striking the floor becomes a spreading
 * ring for 72 steps. Settled snow is a deposit; past the floor's individual
 * limit it merges into per-cell tiles, which can re-emit it. */
#include "weather_internal.h"

#include "allocator.h"

enum { FALLING = 0, SPLASH = 2 };

static double unit(uint32_t seed, uint32_t index, uint32_t salt)
{
    return (nt_hash32(seed^(index*0x9e3779b9u)^(salt*0x85ebca6bu)) >> 8)/16777216.0;
}

/* The stored position: 1/65536 units, rounded half away from zero. */
static double q16(double v)
{
    v *= 65536;
    return (double)(int64_t)(v+(v < 0 ? -.5 : .5))/65536;
}

static double signed_unit(uint32_t seed, uint32_t index, uint32_t salt)
{
    return unit(seed,index,salt)*2-1;
}

/* Births spread evenly over the running time, one cycle. */
static bool birth(void *context, uint64_t ordinal, NtTimeUs *time_us)
{
    const WeatherVolume *v = context;
    if (ordinal >= v->count) return false;
    *time_us = (NtTimeUs)((double)ordinal/v->count*v->running_us);
    return true;
}

static NtResult spawn(void *context, const NtParticleContext *at, NtParticleState *p)
{
    const WeatherVolume *v = context;
    (void)at;
    const uint32_t i = (uint32_t)p->ordinal, s = v->seed;
    p->life_steps = (uint32_t)(((uint64_t)v->life_min_us+(uint64_t)((v->life_max_us-v->life_min_us)*unit(s,i,3)))*120/1000000);
    if (!p->life_steps) p->life_steps = 1;
    p->size = v->size_min+(v->size_max-v->size_min)*unit(s,i,4);
    p->angle = unit(s,i,5)*360;
    for (int k = 0; k < 3; ++k) {
        p->position[k] = v->position[k]+signed_unit(s,i,6+k)*v->extent[k]*.5;
        p->velocity[k] = v->velocity[k]+v->spread[k]*signed_unit(s,i,12+k);
    }
    p->heat = 1;
    p->phase = FALLING;
    p->user = nt_hash32(s^i);             /* The particle's own seed. */
    return NT_RESULT_OK;
}

/* A settled particle is a floor deposit; past the floor's individual
 * limit it merges into the tile of its floor cell, which keeps the opening
 * particle's ink at that moment. */
static NtResult settle(void *context, const NtParticleContext *at, const NtParticleState *p, NtDeposit *deposit,
                       NtDepositShape *shape, bool *accept)
{
    const WeatherVolume *v = context;
    (void)accept;
    deposit->key[0] = (int64_t)floor(p->position[0]/v->cell_size);
    deposit->key[1] = (int64_t)floor(p->position[2]/v->cell_size);
    if (v->settle_ink) return v->settle_ink(v->settle_user,p->serial+1,at->now,&shape->color);
    shape->color = weather_rgb(0x71c2bc);
    return NT_RESULT_OK;
}

/* A released particle: seeded from the tile's first and its index, at a
 * random point of the cell 0.15 above the floor. */
static NtResult reemit(void *context, const NtParticleContext *at, const NtDepositTile *tile, uint64_t index,
                       NtParticleState *p)
{
    const WeatherVolume *v = context;
    (void)at;
    const uint32_t seed = nt_hash32((uint32_t)tile->first.user^(uint32_t)index);
    p->user = seed;
    p->position[0] = ((double)tile->key[0]+unit(seed,0,201))*v->cell_size;
    p->position[1] = v->floor+.15;
    p->position[2] = ((double)tile->key[1]+unit(seed,0,202))*v->cell_size;
    p->heat = 1;
    p->phase = FALLING;
    return NT_RESULT_OK;
}

static void wind_at(const WeatherVolume *v, const double p[3], double time, double out[3])
{
    const double phase = (p[0]+p[2]*.63)/v->wind_scale*180+time/v->wind_period*360;
    out[0] = v->wind[0]+nt_table_sin(phase)*v->variation[0];
    out[1] = v->wind[1]+nt_table_sin(phase*.73+91)*v->variation[1];
    out[2] = v->wind[2]+nt_table_sin(phase*.87-37)*v->variation[2];
}

static NtResult integrate(void *context, const NtParticleContext *at, NtParticleState *p, bool *alive)
{
    const WeatherVolume *v = context;
    if (p->phase == SPLASH) return NT_RESULT_OK;
    const double dt = 1.0/120.0, now = at->now/1e6, age = (uint32_t)(at->step-p->born_step)/120.0;
    double wind[3], acc[3];
    wind_at(v,p->position,now,wind);
    for (int k = 0; k < 3; ++k) acc[k] = v->gravity[k]+(wind[k]-p->velocity[k])*v->drag;
    if (v->kind == VOLUME_SNOW || v->kind == VOLUME_LEAVES) {
        const double phase = p->angle+age*v->flutter_hz*360;
        acc[0] += nt_table_sin(phase)*v->flutter;
        acc[2] += nt_table_cos(phase*.73)*v->flutter;
        acc[1] += v->lift*fabs(nt_table_sin(phase*.37));
    }
    for (int k = 0; k < 3; ++k) p->velocity[k] += acc[k]*dt;
    for (int k = 0; k < 3; ++k) p->position[k] += p->velocity[k]*dt;
    if (fabs(p->position[0]) > 16000 || fabs(p->position[1]) > 16000 || fabs(p->position[2]) > 16000) {
        *alive = false;
        return NT_RESULT_OK;
    }
    if (p->position[1] <= v->floor) {
        p->position[1] = v->floor+.001;
        if (v->kind == VOLUME_RAIN) {
            p->phase = SPLASH;
            p->born_step = (uint32_t)at->step;
            p->life_steps = 72;
            p->velocity[0] = p->velocity[1] = p->velocity[2] = 0;
            return NT_RESULT_OK;
        }
        /* Snow settles: a deposit 0.02 above the floor at the stored
         * position. */
        p->position[0] = q16(p->position[0]);
        p->position[1] = v->floor+.02;
        p->position[2] = q16(p->position[2]);
        p->settled = true;
        *alive = false;
    }
    return NT_RESULT_OK;
}

static WeatherVolume volume(int kind, uint32_t scene_seed)
{
    WeatherVolume v = {.kind=kind,.seed=nt_hash32(scene_seed^1u),.count=40,.running_us=2000000,.life_min_us=3000000,
                       .life_max_us=4000000,.size_min=.9,.size_max=2.1,.position={-6,17,0},.extent={26,5,23},
                       .spread={1,1,1},.gravity={0,-4,0},.wind={2.2,.1,1.3},.variation={.8,.15,1},.wind_scale=12,
                       .wind_period=6,.flutter_hz=1.4,.flutter=.5,.lift=.3,.floor=0,.deposit_limit=256,
                       .tile_limit=128,.cell_size=3};
    if (kind == VOLUME_RAIN) {
        v.velocity[0] = 1; v.velocity[1] = -20;
        v.drag = .12;
    } else {
        v.velocity[1] = -.6;
        v.drag = 2.1;
    }
    return v;
}

NtResult nt_weather_volume_prepare_(WeatherStepped *s, int kind, const WeatherScene *scene)
{
    const NtWeatherOptions *o = scene->options;
    s->volume = volume(kind,scene->seeded ? scene->seed : 2030);
    WeatherVolume *v = &s->volume;
    if (o->set & NT_WEATHER_SET_EMITTER) {
        v->position[0] = o->emitter.x;
        v->position[1] = o->emitter.y;
        v->position[2] = o->emitter.z;
    }
    if (o->set & NT_WEATHER_SET_COUNT) v->count = o->count;
    if (o->set & NT_WEATHER_SET_RUNNING) v->running_us = o->running_ms*1000;
    if (o->set & NT_WEATHER_SET_VELOCITY) {
        v->velocity[0] = o->velocity.x;
        v->velocity[1] = o->velocity.y;
        v->velocity[2] = o->velocity.z;
    }
    if (o->set & NT_WEATHER_SET_DRAG) v->drag = o->drag;
    if (o->set & NT_WEATHER_SET_DEPOSITS) v->deposit_limit = o->deposits;
    if (o->set & NT_WEATHER_SET_LIFETIME) {
        v->life_min_us = o->lifetime_min_ms*1000;
        v->life_max_us = o->lifetime_max_ms*1000;
    }
    if (o->set & NT_WEATHER_SET_SETTLE_INK) {
        v->settle_ink = o->settle_ink;
        v->settle_user = o->settle_user;
    }
    s->program = (NtParticleProgram){.context=v,.birth=birth,.spawn=spawn,.integrate=integrate,.settle=settle,
                                     .reemit=reemit};
    return NT_RESULT_OK;
}

void nt_weather_volume_release_(WeatherStepped *s)
{
    nt_particle_emitter_destroy(s->emitter);
    nt_deposits_destroy(s->deposits);
    s->emitter = NULL;
    s->deposits = NULL;
}

NtResult nt_weather_volume_simulate_(const NtAllocator *allocator, WeatherStepped *s, const WeatherScene *scene)
{
    nt_weather_volume_release_(s);
    const WeatherVolume *v = &s->volume;
    const NtDepositsOptions store = {.capacity=v->deposit_limit,.tile_capacity=v->tile_limit};
    NtResult made = nt_deposits_create(allocator,&store,&s->deposits);
    if (made == NT_RESULT_OK)
        made = nt_deposits_set_rules(s->deposits,0,&(NtDepositRules){.max_individual=v->deposit_limit,
                                                                     .max_tiles=v->tile_limit,
                                                                     .overflow=NT_DEPOSIT_MERGE_TO_TILE});
    if (made != NT_RESULT_OK) return made;
    NtParticleEmitterOptions options = nt_particle_emitter_options_default();
    options.capacity = 4096;
    options.program = &s->program;
    options.stepping = (NtParticleStepping){.rate=120,.quantum=65536,.limit=32760,.deposits=s->deposits};
    NtResult r = nt_particle_emitter_create(allocator,&options,&s->emitter);
    const NtWeatherOptions *o = scene->options;
    if (r == NT_RESULT_OK && (o->set & NT_WEATHER_SET_REEMIT) && o->reemit.at_us <= scene->now) {
        const double velocity[3] = {o->reemit.velocity.x,o->reemit.velocity.y,o->reemit.velocity.z};
        r = nt_particle_emitter_advance(s->emitter,o->reemit.at_us);
        if (r == NT_RESULT_OK) r = nt_particle_emitter_reemit(s->emitter,o->reemit.tile,o->reemit.count,velocity);
    }
    if (r == NT_RESULT_OK) r = nt_particle_emitter_advance(s->emitter,scene->now);
    return r;
}

/* Drawing: each live particle becomes depth-sorted fragments in the
 * raster, tagged with its slot: rain a trail 0.12 s long and a disc, snow
 * three crossed strokes and a small disc, a splash an 18-sided ring growing
 * 3 units a second on the floor, a settled flake a disc at 0.7. The
 * raster's cell rule then resolves them. */
enum { MATERIAL = 0x71c2bc, PARTICLE_OWNER = 0x20000000u, DEPOSIT_OWNER = 0x30000000u, TILE_OWNER = 3 };

static NtRgba tinted(uint32_t with, double t)
{
    return nt_rgba_mix(weather_rgb(MATERIAL),weather_rgb(with),t,&(NtMixRules){.rounding = NT_MIX_ROUND_NEAREST});
}

static NtLayerTag tag(uint32_t owner)
{
    return (NtLayerTag){.owner=owner,.role=NT_LAYER_DETAIL,.priority=2,.sampling=NT_SAMPLE_BRAILLE};
}

static NtResult particle(NtLayerRaster *r, const NtLayerCamera *view, const WeatherVolume *v, const NtParticleState *p,
                         uint64_t step)
{
    const double age = (uint32_t)(step-p->born_step)/120.0, life = p->life_steps/120.0;
    const double fade = weather_clamp(age/(.12+.001),0,1)*weather_clamp((life-age)/(.7+.001),0,1)*.95;
    const NtVec3 pos = {p->position[0],p->position[1],p->position[2]};
    const NtLayerTag owner = tag(PARTICLE_OWNER|(p->slot+1));
    NtResult status = NT_RESULT_OK;
    if (p->phase == SPLASH) {
        const double radius = age*3;
        for (int k = 0; k < 18 && status == NT_RESULT_OK; ++k) {
            const NtVec3 u = {pos.x+nt_table_cos(k*20)*radius,pos.y+.035,pos.z+nt_table_sin(k*20)*radius};
            const NtVec3 w = {pos.x+nt_table_cos((k+1)*20)*radius,pos.y+.035,pos.z+nt_table_sin((k+1)*20)*radius};
            status = nt_layer_raster_line(r,view,u,w,(NtLayerInk){.color=weather_rgb(MATERIAL),.alpha=fade*.45,.tag=owner});
        }
        return status;
    }
    if (v->kind == VOLUME_RAIN) {
        const NtVec3 tail = {pos.x-p->velocity[0]*.12,pos.y-p->velocity[1]*.12,pos.z-p->velocity[2]*.12};
        status = nt_layer_raster_line(r,view,tail,pos,(NtLayerInk){.color=tinted(0xaedbea,.3),.alpha=fade*.7,.tag=owner});
        return status == NT_RESULT_OK ? nt_layer_raster_point(r,view,pos,p->size,(NtLayerInk){.color=weather_rgb(MATERIAL),.alpha=fade,.tag=owner})
                                      : status;
    }
    const double spin = age*65+p->angle;
    for (int k = 0; k < 3 && status == NT_RESULT_OK; ++k) {
        const double an = spin+k*60;
        const NtVec3 tip = {nt_table_cos(an)*p->size,nt_table_sin(an)*p->size,nt_table_sin(spin*.7)*p->size*.4};
        status = nt_layer_raster_line(r,view,(NtVec3){pos.x-tip.x,pos.y-tip.y,pos.z-tip.z},
                                      (NtVec3){pos.x+tip.x,pos.y+tip.y,pos.z+tip.z},
                                      (NtLayerInk){.color=tinted(0xdbe9f1,.45),.alpha=fade*.7,.tag=owner});
    }
    return status == NT_RESULT_OK ? nt_layer_raster_point(r,view,pos,p->size*.1,(NtLayerInk){.color=weather_rgb(MATERIAL),.alpha=fade,.tag=owner})
                                  : status;
}

NtResult nt_weather_volume_draw_(WeatherStepped *s, const WeatherScene *scene)
{
    if (!s->emitter) return NT_RESULT_WRONG_PHASE;
    NtParticleState *states = malloc(4096*sizeof *states);
    if (!states) return NT_RESULT_ALLOCATION_FAILED;
    size_t count = 0;
    NtResult r = nt_particle_emitter_states(s->emitter,states,4096,&count);
    const NtLayerCamera view = nt_weather_layer_camera_(scene);
    const uint64_t step = ((scene->now+1)*120-1)/1000000;
    for (size_t i = 0; r == NT_RESULT_OK && i < count; ++i) r = particle(scene->raster,&view,&s->volume,&states[i],step);
    free(states);
    size_t slots = 0, tiles = 0;
    if (r == NT_RESULT_OK) r = nt_deposits_capacity(s->deposits,&slots,&tiles);
    for (size_t i = 0; r == NT_RESULT_OK && i < slots; ++i) {
        bool used;
        NtDeposit d;
        r = nt_deposits_get(s->deposits,i,&used,&d);
        if (r != NT_RESULT_OK || !used) continue;
        r = nt_layer_raster_point(scene->raster,&view,d.position,d.size,
                                  (NtLayerInk){.color=weather_rgb(MATERIAL),.alpha=.7,.tag=tag(DEPOSIT_OWNER|(uint32_t)(i+1))});
    }
    if (r == NT_RESULT_OK) r = nt_weather_volume_tiles_(s,scene);
    return r;
}

/* Each tile covers its floor cell 0.008 above the floor with two
 * triangles at 0.055 per particle within [0.08, 0.6], all tiles under one
 * owner, half-block sampled, after the deposits. */
NtResult nt_weather_volume_tiles_(WeatherStepped *s, const WeatherScene *scene)
{
    if (!s->deposits) return NT_RESULT_WRONG_PHASE;
    size_t slots = 0, count = 0;
    NtResult r = nt_deposits_capacity(s->deposits,&slots,&count);
    const NtLayerCamera view = nt_weather_layer_camera_(scene);
    const NtLayerTag owner = {.owner=TILE_OWNER,.role=NT_LAYER_FILL,.priority=0,.sampling=NT_SAMPLE_HALF_BLOCK};
    const double size = s->volume.cell_size, y = s->volume.floor+.008;
    for (size_t i = 0; r == NT_RESULT_OK && i < count; ++i) {
        bool used;
        NtDepositTile tile;
        r = nt_deposits_tile(s->deposits,i,&used,&tile);
        if (r != NT_RESULT_OK || !used) continue;
        const NtDepositTile *t = &tile;
        const NtVec3 a = {(double)t->key[0]*size,y,(double)t->key[1]*size}, b = {a.x+size,y,a.z},
                     d = {a.x,y,a.z+size}, e = {a.x+size,y,a.z+size};
        const NtLayerInk ink = {.color=t->shape.color,.alpha=weather_clamp(t->count*.055,.08,.6),.tag=owner};
        r = nt_layer_raster_triangle(scene->raster,&view,(NtVec3[3]){a,b,e},ink);
        if (r == NT_RESULT_OK) r = nt_layer_raster_triangle(scene->raster,&view,(NtVec3[3]){a,e,d},ink);
    }
    return r;
}
