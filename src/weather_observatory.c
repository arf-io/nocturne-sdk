/* Observatory weathers (rain-threads, snow-dust, lantern-motes, pinfire)
 * and corona-flare: a local tile of glyphs or a Gaussian ring, placed on
 * the projected emitter. */
#include "weather_internal.h"

enum { RAIN, SNOW, MOTES, SPARKS };

typedef struct Observatory {
    int kind;
    uint32_t seed;
    double speed, intensity, duration_ms;
} Observatory;

static double unit(uint32_t seed, uint32_t index)
{
    return nt_hash32(seed^((index+1u)*2654435769u))/4294967296.0;
}

static double draw(void *context, uint64_t seed, uint64_t id, uint64_t salt)
{
    (void)context;
    return unit((uint32_t)(seed+salt),(uint32_t)id);
}

/* The tile ink follows the event's hue clock. */
static NtRgba event_ink(const NtRgba *inks, uint32_t seed, double elapsed_ms)
{
    const double hue = seed*53.0+elapsed_ms*.02;
    return nt_weather_ink_(inks,floor(hue+.5));
}

static NtResult evaluate(void *context, const NtParticleContext *at, NtParticleSample *sample, bool *alive)
{
    const Observatory *o = context;
    const double t = at->now/1000000.0, remaining = 1-(double)at->now/(o->duration_ms*1000);
    double r, r2;
    NtResult status = nt_particle_random(at,sample->id,0,&r);
    if (status == NT_RESULT_OK) status = nt_particle_random(at,sample->id,7919,&r2);
    if (status != NT_RESULT_OK) return status;
    const uint32_t index = (uint32_t)sample->id;
    double x = 0, y = 0;
    uint32_t glyph = 0xb7;
    if (o->kind == RAIN) {
        x = (r-.5)*20;
        y = -r2*14+t*o->speed;
        glyph = index%2 ? 0x2571 : 0x2502;
    } else if (o->kind == SNOW) {
        x = (r-.5)*24+nt_series_sin(2*t+r2*2*PI)*2;
        y = -12-r2*8+t*o->speed*.4;
        glyph = (const uint32_t[]){0xb7,0x2219,0x22c5}[index%3];
    } else if (o->kind == MOTES) {
        x = (r-.5)*t*8;
        y = -t*o->speed*(.2+r2*.4);
        glyph = 0x2219;
    } else {
        x = nt_series_cos(r*2*PI)*t*o->speed*r2;
        y = nt_series_sin(r*2*PI)*t*o->speed*r2*.5+t*t*2;
    }
    sample->position = (NtPoint){x,y};
    sample->opacity = o->intensity*(remaining*remaining)*(.5+.5*r);
    sample->scalar = glyph;
    *alive = true;
    return NT_RESULT_OK;
}

/* The tile keeps the last glyph written to each cell over transparent black. */
NtResult nt_weather_observatory_paint_(const WeatherScene *scene, int profile, NtCellLayer *screen)
{
    double anchor[2];
    if (!nt_weather_anchor_(scene,anchor)) return NT_RESULT_OK;
    Observatory o = {profile,scene->seeded ? scene->seed : 1,12,.6,3200};
    o.speed = WEATHER_PARAMETER(scene,NT_WEATHER_SET_SPEED,speed,o.speed);
    o.intensity = WEATHER_PARAMETER(scene,NT_WEATHER_SET_INTENSITY,intensity,o.intensity);
    o.duration_ms = WEATHER_PARAMETER(scene,NT_WEATHER_SET_DURATION,duration_ms,o.duration_ms);
    const double elapsed = scene->now/1000.0;
    if (elapsed >= o.duration_ms || o.intensity == 0) return NT_RESULT_OK;
    const NtRgba ink = event_ink(scene->inks,o.seed,elapsed);
    const NtParticleProgram program = {.context=&o,.evaluate=evaluate};
    NtParticleEmitterOptions options = nt_weather_event_emitter_((uint32_t)(16+24*o.intensity+.5),0,o.duration_ms,&program);
    options.seed = o.seed;
    options.random = (NtParticleRandom){.unit=draw,.context=NULL};
    options.birth_color = ink;
    NtParticleEmitter *emitter;
    NtCellLayer *tile;
    NtResult r = nt_particle_emitter_create(NULL,&options,&emitter);
    if (r != NT_RESULT_OK) return r;
    r = nt_weather_tile_create_(&tile);
    if (r == NT_RESULT_OK) {
        NtParticleLayerPaint paint = nt_particle_layer_paint_default();
        paint.origin_x = WEATHER_TILE_COLUMNS/2;
        paint.origin_y = WEATHER_TILE_ROWS/2;
        r = nt_particle_emitter_paint(emitter,scene->now,tile,&paint);
        if (r == NT_RESULT_OK) r = nt_weather_tile_composite_(screen,tile,anchor[0],anchor[1],1);
        nt_cell_layer_destroy(tile);
    }
    nt_particle_emitter_destroy(emitter);
    return r;
}

/* Corona: a ring of width w expanding at speed, its strength falling with
 * the square of the remaining time, and a three-step core glyph. */
typedef struct Corona { double radius, width, strength, age; NtRgba ink; NtFieldCenter center; } Corona;

static NtResult corona_shade(void *context, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    const Corona *c = context;
    (void)keep;
    const double ring = nt_field_offset(&c->center,sample->cell).distance-c->radius;
    *out = nt_shade_tint(*out,c->ink,nt_series_exp_negative(ring*ring/(c->width*c->width))*c->strength*.65,false,
                         sample->rules);
    if (sample->cell.x == WEATHER_TILE_COLUMNS/2 && sample->cell.y == WEATHER_TILE_ROWS/2 && c->age < 650) {
        const char *glyph = c->age < 200 ? "\xe2\x88\x99" : c->age < 430 ? "\xe2\x9c\xa6" : "\xe2\x9c\xa7";
        *out = nt_shade_glyph(*out,(NtByteView){glyph,3},c->ink,c->strength,sample->rules);
    }
    return NT_RESULT_OK;
}

NtResult nt_weather_corona_paint_(const WeatherScene *scene, int profile, NtCellLayer *screen)
{
    (void)profile;
    double anchor[2];
    if (!nt_weather_anchor_(scene,anchor)) return NT_RESULT_OK;
    const double speed = WEATHER_PARAMETER(scene,NT_WEATHER_SET_SPEED,speed,12);
    const double width = WEATHER_PARAMETER(scene,NT_WEATHER_SET_WIDTH,width,1.7);
    const double intensity = WEATHER_PARAMETER(scene,NT_WEATHER_SET_INTENSITY,intensity,.51);
    const double duration = WEATHER_PARAMETER(scene,NT_WEATHER_SET_DURATION,duration_ms,3200), id = 1;
    const double age = scene->now/1000.0;
    if (age >= duration || intensity == 0) return NT_RESULT_OK;
    const double remaining = 1-age/duration;
    Corona c = {age/1000*speed,width,intensity*(remaining*remaining),age,event_ink(scene->inks,(uint32_t)id,age),
                {.x=40,.y=22,.offset_y=.5,.aspect_y=2,.root=NT_FIELD_ROOT_NEWTON}};
    const double extent = c.radius+width*3;
    const NtCellRect bounds = nt_weather_cells_between_(fmax(0,floor(40-extent)),fmin(WEATHER_TILE_COLUMNS,40+extent),
                                                        fmax(0,floor(22-extent/2)),fmin(WEATHER_TILE_ROWS,22+extent/2));
    NtCellLayer *tile = NULL;
    NtResult r = nt_weather_tile_create_(&tile);
    if (r == NT_RESULT_OK) r = nt_cell_layer_shade(tile,bounds,0,NT_MOTION_FULL,(NtMixRules){0},corona_shade,&c);
    if (r == NT_RESULT_OK) r = nt_weather_tile_composite_(screen,tile,anchor[0],anchor[1],1);
    nt_cell_layer_destroy(tile);
    return r;
}
