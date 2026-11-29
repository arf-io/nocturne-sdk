/* The four surface fields: silk-tide (studio ripple train), satin-rings
 * (one Gaussian ring), opal-fronts (a ring of dots, the kinetic ripple
 * event) and interference-tide (a linear band and a seeded spray). Each is
 * a local tile placed with its centre on the field's cell position. */
#include "kinetic.h"
#include "studio.h"

enum { SILK, SATIN, OPAL, INTERFERENCE };

typedef struct Field {
    double x, y, width, speed, strength, life_ms;
    uint32_t id, seed, rings;
} Field;

static const Field fields[4] = {
    {50,20,1.5,9,1,3600,1,1,3},
    {50,20,1.7,12,.6,3200,1,1,0},
    {50,20,.25,48,.85,5000,1,2030,0},
    {50,20,1.2,20,.8,4200,1,2030,0},
};

static double unit(uint32_t seed, uint32_t index)
{
    return nt_hash32(seed^((index+1u)*2654435769u))/4294967296.0;
}

static NtResult silk(const Field *f, uint64_t age, NtCellLayer *tile)
{
    Studio b = studio_defaults();
    b.seed = f->seed;
    b.duration_ms = (uint32_t)f->life_ms;
    b.speed = (uint32_t)floor(f->speed*256+.5);
    b.width = (uint32_t)floor(f->width*256+.5);
    b.opacity = 700;
    b.rings = f->rings ? f->rings : 3;
    b.strength = (uint32_t)floor(f->strength*1000+.5);
    return studio_tile(&b,age,tile);
}

typedef struct Ring { double radius, width, strength, alpha; NtRgba ink; NtFieldCenter center; } Ring;

static NtResult satin_shade(void *context, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    const Ring *g = context;
    (void)keep;
    const double ring = fabs(nt_field_offset(&g->center,sample->cell).distance-g->radius);
    *out = nt_shade_tint(*out,g->ink,nt_series_exp_negative(ring*ring/(g->width*g->width))*g->strength*.65,false,
                         sample->rules);
    return NT_RESULT_OK;
}

static NtResult satin(const Field *f, double age, NtCellLayer *tile)
{
    const double fade = 1-age/f->life_ms;
    Ring g = {age/1000*f->speed,f->width,f->strength*fade*fade,0,ink_at(f->seed*53+age*.02),
              {.x=40,.y=22,.offset_y=.5,.aspect_y=2,.root=NT_FIELD_ROOT_NEWTON}};
    const double max = g.radius+g.width*3;
    const NtCellRect bounds = cells_between(clamp(floor(40-max),0,TILE_COLUMNS),clamp(40+max,0,TILE_COLUMNS),
                                            clamp(floor(22-max/2),0,TILE_ROWS),clamp(22+max/2,0,TILE_ROWS));
    return nt_cell_layer_shade(tile,bounds,0,NT_MOTION_FULL,(NtMixRules){0},satin_shade,&g);
}

static NtResult opal(const Field *f, NtTimeUs now, NtCellLayer *tile)
{
    Kinetic k = kinetic_defaults(RIPPLES);
    k.life_ms = f->life_ms;
    k.force = f->speed;
    k.brightness = f->strength;
    k.seed = f->seed;
    k.x = TILE_COLUMNS/2;
    k.y = TILE_ROWS/2;
    return kinetic_event(&k,f->id,now,tile);
}

static NtResult band_shade(void *context, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    const Ring *g = context;
    (void)keep;
    const double a = clamp(1-fabs(nt_field_offset(&g->center,sample->cell).distance-g->radius)/g->width,0,1)*g->alpha;
    if (a > .004) *out = nt_shade_tint(*out,g->ink,a,false,sample->rules);
    return NT_RESULT_OK;
}

typedef struct Spray { const Field *field; double t, opacity; uint32_t seed; } Spray;

static NtResult spray(void *context, const NtParticleContext *at, NtParticleSample *sample, bool *alive)
{
    const Spray *s = context;
    (void)at;
    const uint32_t j = (uint32_t)sample->id;
    const double angle = unit(s->seed,j*5)*2*PI, q = unit(s->seed,j*5+2), reach = s->t*s->field->speed*q;
    sample->position = (NtPoint){nt_series_cos(angle)*reach,nt_series_sin(angle)*reach*.5};
    sample->opacity = s->opacity;
    sample->scalar = 0xb7;
    *alive = true;
    return NT_RESULT_OK;
}

static NtResult interference(const Field *f, double age, NtCellLayer *tile)
{
    const double t = age/1000, p = age/f->life_ms, fade = nt_series_pow(1-p,1.8);
    Ring g = {t*f->speed,f->width,0,fade*.35*f->strength,ink_at(40+.65*30),{.x=40,.y=22,.aspect_y=2,.root=NT_FIELD_ROOT_NEWTON}};
    const NtCellRect bounds = cells_between(clamp(floor(40-g.radius*2),0,TILE_COLUMNS),clamp(40+g.radius*2+1,0,TILE_COLUMNS),
                                            clamp(floor(22-g.radius),0,TILE_ROWS),clamp(22+g.radius+1,0,TILE_ROWS));
    NtResult r = nt_cell_layer_shade(tile,bounds,0,NT_MOTION_FULL,(NtMixRules){0},band_shade,&g);
    if (r != NT_RESULT_OK) return r;
    /* Sixty-four sparks thrown on seeded bearings, a fraction q of the band. */
    Spray s = {f,t,clamp(fade*.7*f->strength,0,1),f->seed^f->seed};
    const NtParticleProgram program = {.context=&s,.evaluate=spray};
    NtParticleEmitterOptions options = event_emitter(64,0,f->life_ms,&program);
    options.birth_color = ink_at(35+.8*75);
    NtParticleEmitter *emitter;
    r = nt_particle_emitter_create(NULL,&options,&emitter);
    if (r != NT_RESULT_OK) return r;
    NtParticleLayerPaint paint = nt_particle_layer_paint_default();
    paint.origin_x = 40;
    paint.origin_y = 22;
    r = nt_particle_emitter_paint(emitter,(NtTimeUs)(age*1000+.5),tile,&paint);
    nt_particle_emitter_destroy(emitter);
    return r;
}

/* One field's tile at an age in milliseconds, by its algorithm. */
static NtResult field_tile(const Field *f, int profile, NtTimeUs age_us, NtCellLayer *tile)
{
    const double age = age_us/1000.0;
    if (profile == SILK) return silk(f,age_us/1000,tile);
    if (profile == SATIN) return satin(f,age,tile);
    if (profile == OPAL) return opal(f,age_us,tile);
    return interference(f,age,tile);
}

NtResult field_paint(const Scene *scene, int profile, NtCellLayer *screen)
{
    const Field *f = &fields[profile];
    Field seeded = *f;
    if (scene->seeded) seeded.seed = scene->seed;
    f = &seeded;
    if (scene->now/1000.0 >= f->life_ms) return NT_RESULT_OK;
    NtCellLayer *tile = NULL;
    NtResult r = tile_create(&tile);
    if (r == NT_RESULT_OK) r = field_tile(f,profile,scene->now,tile);
    if (r == NT_RESULT_OK) r = tile_composite(screen,tile,f->x,f->y,1);
    nt_cell_layer_destroy(tile);
    return r;
}

/* An authored field with source paint: the same painters at its own
 * centre, width, speed, strength, life, id, seed and rings. */
NtResult surface_field_paint(const Scene *scene, const SurfaceField *field, NtCellLayer *screen)
{
    if (!field->paint || !surface_field_live(scene,field) || field->optics < 1 || field->optics > 4) return NT_RESULT_OK;
    Field f = {0,0,field->width,field->speed,field->strength,field->life_us/1000.0,field->id,field->seed,field->rings};
    surface_field_center(scene,field,&f.x,&f.y);
    NtCellLayer *tile = NULL;
    NtResult r = tile_create(&tile);
    if (r == NT_RESULT_OK) r = field_tile(&f,field->optics-1,scene->now-field->at_us,tile);
    if (r == NT_RESULT_OK) r = tile_composite(screen,tile,f.x,f.y,1);
    nt_cell_layer_destroy(tile);
    return r;
}
