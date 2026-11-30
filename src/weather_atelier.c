/* Atelier weathers: fractured-sun nova, livewire arcs, copper-cinders
 * embers, slantfall rain and crystalline-drift snow. One event painted into
 * a local tile, then placed on the projected emitter. */
#include "weather_internal.h"

enum { NOVA, ARCS, EMBERS, RAIN, SNOW };

typedef struct Atelier {
    int kind;
    double count, branches, life_ms, speed, gravity, rise, drag, turbulence, glitter_hz, trail_ms, jaggedness,
           core_ms, core_radius, ejecta, shockwave, intensity;
    uint32_t seed;
    uint32_t ejected;           /* Nova fragments: floor(count * ejecta). */
    const NtRgba *inks;
} Atelier;

static double unit(uint32_t seed, uint32_t index)
{
    return nt_hash32(seed^((index+1u)*2654435769u))/4294967296.0;
}

static double draw(void *context, uint64_t seed, uint64_t id, uint64_t salt)
{
    (void)context;
    return unit((uint32_t)seed,(uint32_t)(id+salt));
}

static double age_ms(NtTimeUs now) { return now/1000.0; }

static NtResult add(NtParticleSink *sink, const Atelier *a, NtParticlePrimitiveKind kind, double x0, double y0,
                    double x1, double y1, double alpha, double heat, uint32_t glyph)
{
    const bool point = kind == NT_PARTICLE_PRIMITIVE_POINT;
    const NtParticlePrimitive p = {.kind=kind,.pass=point ? 1 : 0,.from={x0,y0,0},.to={x1,y1,0},.opacity=weather_clamp(alpha*a->intensity,0,1),
                                   .tone=point ? 35+weather_clamp(heat,0,1)*75 : 30+weather_clamp(heat,0,1)*70,.scalar=glyph};
    return nt_particle_sink_add(sink,&p);
}
#define SEGMENT(x0,y0,x1,y1,alpha,heat) add(sink,a,NT_PARTICLE_PRIMITIVE_SEGMENT,x0,y0,x1,y1,alpha,heat,0)
#define POINT(x,y,glyph,alpha,heat) add(sink,a,NT_PARTICLE_PRIMITIVE_POINT,x,y,0,0,alpha,heat,glyph)

static bool live(const Atelier *a, double age) { return age >= 0 && age < a->life_ms && a->intensity != 0; }

static void ember(const Atelier *a, double r, double r2, double t, double out[2])
{
    out[0] = (r-.5)*a->speed*t/(1+a->drag*t)+nt_table_sin((t*2+r2*2*PI)*180/PI)*a->turbulence*t;
    out[1] = -a->rise*(.6+r2*.4)*t+.5*a->gravity*t*t;
}

static NtResult emit_shared(void *context, const NtParticleContext *at, NtParticleSink *sink)
{
    const Atelier *a = context;
    const double age = age_ms(at->now), t = age/1000;
    if (a->kind != ARCS || !live(a,age)) return NT_RESULT_OK;
    const double strike = a->life_ms < 1100 ? a->life_ms : 1100, fade = weather_clamp(1-age/strike,0,1);
    if (fade == 0) return NT_RESULT_OK;
    double period = 1000/a->glitter_hz;
    if (period < 34) period = 34;
    const uint32_t flash = (uint32_t)floor(age/period);
    const uint32_t seed = a->seed;
    const double jitter = .65+.35*unit(seed,flash+901);
    for (uint32_t branch = 0; branch < (uint32_t)a->branches; ++branch) {
        const double angle = unit(seed,branch*41)*360;
        const double length = a->speed*(.2+.8*unit(seed,branch*41+1))*(.45+.55*weather_clamp(t*8,0,1));
        double x = 0, y = 0;
        for (uint32_t j = 1; j <= 8; ++j) {
            const double q = j/8.0, kink = (unit(seed^(branch+17),flash*97+j)-.5)*a->jaggedness*nt_table_sin(q*180);
            const double xx = nt_table_cos(angle)*length*q+nt_table_sin(angle)*kink;
            const double yy = nt_table_sin(angle)*length*q*.5-nt_table_cos(angle)*kink*.5;
            NtResult r = SEGMENT(x,y,xx,yy,fade*jitter*(1-q*.4),.8+q*.2);
            if (r == NT_RESULT_OK && (j == 4 || j == 6)) {
                const double fork = angle+(j == 4 ? .8 : -.8)*180/PI, reach = length*.28;
                r = SEGMENT(xx,yy,xx+nt_table_cos(fork)*reach,yy+nt_table_sin(fork)*reach*.5,fade*.6,.65);
            }
            if (r != NT_RESULT_OK) return r;
            x = xx;
            y = yy;
        }
        const NtResult r = POINT(x,y,flash%3 == 0 ? 0x2727 : 0xb7,fade,.98);
        if (r != NT_RESULT_OK) return r;
    }
    return NT_RESULT_OK;
}

static NtResult emit(void *context, const NtParticleContext *at, const NtParticleSample *sample,
                     NtParticleSink *sink)
{
    const Atelier *a = context;
    const double age = age_ms(at->now), t = age/1000, p = age/a->life_ms;
    const double fade = nt_series_pow_unit(1-p,1.8);
    const uint32_t seed = a->seed, j = (uint32_t)sample->id;
    if (!live(a,age) || a->kind == ARCS) return NT_RESULT_OK;
    if (a->kind == NOVA) {
        const uint32_t n = a->ejected;
        if (j < n) {
            const double angle = unit(seed,j*13)*360, v = a->speed*(.28+unit(seed,j*13+1));
            const double radius = v*(1-nt_series_exp_negative(t*.7))/.7;
            const double x = nt_table_cos(angle)*radius, y = nt_table_sin(angle)*radius*.5+.2*t*t;
            const double tail = weather_clamp(t-a->trail_ms/1000,0,1e12);
            const double r0 = v*(1-nt_series_exp_negative(tail*.7))/.7;
            const double flicker = unit(seed+j,(uint32_t)floor(t*a->glitter_hz));
            const double alpha = fade*(.25+.75*flicker), heat = weather_clamp(1-p*.8-(double)j/a->count*.2,0,1);
            const NtResult r = SEGMENT(nt_table_cos(angle)*r0,nt_table_sin(angle)*r0*.5,x,y,alpha,heat);
            return r != NT_RESULT_OK ? r : POINT(x,y,flicker > .94 ? 0x2727 : flicker > .65 ? 0x2219 : 0xb7,alpha,heat);
        }
        if (j < n+12) {
            const uint32_t k = j-n;
            const double angle = k*30+unit(seed,k)*.2*180/PI, r = a->speed*t*.7;
            return SEGMENT(nt_table_cos(angle)*r*.15,nt_table_sin(angle)*r*.075,nt_table_cos(angle)*r,
                           nt_table_sin(angle)*r*.5,nt_series_exp_negative(t*5)*.75,1);
        }
        if (age >= 450) return NT_RESULT_OK;
        return POINT(0,0,age < 90 ? 0x2736 : age < 180 ? 0x2739 : 0x2727,nt_series_exp_negative(age/220),1);
    }
    const double r = unit(seed,j*5), r2 = unit(seed,j*5+1), q = unit(seed,j*5+2);
    const double glint = unit(seed+j,(uint32_t)floor(t*a->glitter_hz));
    double x = 0, y = 0, heat = .8;
    uint32_t glyph = 0xb7;
    if (a->kind == EMBERS) {
        double position[2];
        ember(a,r,r2,t,position);
        x = position[0];
        y = position[1];
        heat = .25+.55*(1-p);
        glyph = glint > .9 ? 0x2727 : glint > .5 ? 0x2219 : 0xb7;
        if (a->trail_ms) {
            double previous[2];
            ember(a,r,r2,weather_clamp(t-a->trail_ms/1000,0,1e12),previous);
            const NtResult status = SEGMENT(previous[0],previous[1],x,y,fade*.3,heat);
            if (status != NT_RESULT_OK) return status;
        }
    } else if (a->kind == RAIN) {
        x = (r-.5)*24+a->turbulence*t;
        y = -r2*18+t*a->speed;
        glyph = j%3 ? 0x2571 : 0x2502;
        heat = .7;
    } else {
        x = (r-.5)*32+nt_table_sin((t*1.6+r2*2*PI)*180/PI)*a->turbulence*2;
        y = -r2*20+t*a->speed*.22;
        glyph = q > .5 ? 0xb7 : 0x22c5;
    }
    return POINT(x,y,glyph,fade*(a->kind == EMBERS ? .25+.75*glint : .7),heat);
}

/* Glows tint the tile's backgrounds between the segments and the points:
 * a disc falling off to twice the radius, or a ring 1.2 wide. */
typedef struct Glow { double radius, alpha; bool ring; NtRgba ink; NtFieldCenter center; } Glow;

static NtResult glow_shade(void *context, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    const Glow *g = context;
    (void)keep;
    const double d = nt_field_offset(&g->center,sample->cell).distance;
    const double a = (g->ring ? weather_clamp(1-fabs(d-g->radius)/1.2,0,1) :
                      weather_clamp(1-d/(g->radius*2 > .2 ? g->radius*2 : .2),0,1))*g->alpha;
    if (a > .004) *out = nt_shade_tint(*out,g->ink,a,false,sample->rules);
    return NT_RESULT_OK;
}

static NtResult glow(const Atelier *at, NtCellLayer *tile, double radius, double alpha, double heat, bool ring, NtMixRules rules)
{
    const double cx = WEATHER_TILE_COLUMNS/2, cy = WEATHER_TILE_ROWS/2;
    Glow g = {radius,alpha,ring,nt_weather_ink_(at->inks,40+heat*30),{.x=cx,.y=cy,.aspect_y=2,.root=NT_FIELD_ROOT_NEWTON}};
    const NtCellRect bounds = nt_weather_cells_between_(weather_clamp(floor(cx-radius*2),0,WEATHER_TILE_COLUMNS),
                                                        weather_clamp(cx+radius*2+1,0,WEATHER_TILE_COLUMNS),
                                                        weather_clamp(floor(cy-radius),0,WEATHER_TILE_ROWS),
                                                        weather_clamp(cy+radius+1,0,WEATHER_TILE_ROWS));
    return nt_cell_layer_shade(tile,bounds,0,NT_MOTION_FULL,rules,glow_shade,&g);
}

static NtResult paint(void *context, const NtParticleContext *at, uint32_t pass, NtCellLayer *tile,
                      const NtParticleLayerPaint *options)
{
    const Atelier *a = context;
    const double age = age_ms(at->now), t = age/1000, p = age/a->life_ms;
    if (pass != 0 || !live(a,age)) return NT_RESULT_OK;
    NtResult r = NT_RESULT_OK;
    if (a->kind == ARCS) {
        const double strike = a->life_ms < 1100 ? a->life_ms : 1100, fade = weather_clamp(1-age/strike,0,1);
        if (fade > 0) r = glow(a,tile,1.2,fade*.3*a->intensity,1,false,options->rules);
    } else if (a->kind == NOVA) {
        const double core = a->core_ms ? weather_clamp(1-age/a->core_ms,0,1) : 0;
        if (core > 0)
            r = glow(a,tile,a->core_radius*(.5+age/(a->core_ms > 1 ? a->core_ms : 1)),core*.8*a->intensity,1,false,
                     options->rules);
        if (r == NT_RESULT_OK && age > 180 && a->shockwave > 0)
            r = glow(a,tile,a->speed*t*1.1,nt_series_pow_unit(1-p,1.8)*a->shockwave*a->intensity,.6,true,
                     options->rules);
    }
    return r;
}

NtResult nt_weather_atelier_paint_(const WeatherScene *scene, int profile, NtCellLayer *screen)
{
    double anchor[2];
    if (!nt_weather_anchor_(scene,anchor)) return NT_RESULT_OK;
    Atelier a = {.kind=profile,.count=64,.branches=7,.life_ms=4200,.speed=20,.gravity=9,.rise=10,.drag=.22,
                 .turbulence=1.3,.glitter_hz=14,.trail_ms=100,.jaggedness=2.2,.core_ms=280,.core_radius=3,
                 .ejecta=1,.shockwave=0,.intensity=.8};
    a.seed = 4711u^(scene->seeded ? scene->seed : 4711u);
    a.inks = scene->inks;
    a.count = WEATHER_PARAMETER(scene,NT_WEATHER_SET_COUNT,count,a.count);
    a.life_ms = WEATHER_PARAMETER(scene,NT_WEATHER_SET_DURATION,duration_ms,a.life_ms);
    a.speed = WEATHER_PARAMETER(scene,NT_WEATHER_SET_SPEED,speed,a.speed);
    a.intensity = WEATHER_PARAMETER(scene,NT_WEATHER_SET_INTENSITY,intensity,a.intensity);
    a.gravity = WEATHER_PARAMETER(scene,NT_WEATHER_SET_GRAVITY,gravity,a.gravity);
    a.ejected = (uint32_t)floor(a.count*a.ejecta);
    const uint32_t particles = profile == NOVA ? a.ejected+13 : profile == ARCS ? 1 : (uint32_t)a.count;
    const NtParticleProgram program = {.context=&a,.emit_shared=emit_shared,.emit=emit,.paint=paint};
    NtParticleEmitterOptions options = nt_weather_event_emitter_(particles,0,a.life_ms,&program);
    options.seed = a.seed;
    options.random = (NtParticleRandom){.unit=draw,.context=NULL};
    NtParticleEmitter *emitter;
    NtCellLayer *tile;
    NtResult r = nt_particle_emitter_create(NULL,&options,&emitter);
    if (r != NT_RESULT_OK) return r;
    r = nt_weather_tile_create_(&tile);
    if (r == NT_RESULT_OK) {
        NtParticleLayerPaint paint_options = nt_particle_layer_paint_default();
        paint_options.origin_x = WEATHER_TILE_COLUMNS/2;
        paint_options.origin_y = WEATHER_TILE_ROWS/2;
        paint_options.palette = nt_weather_inks_palette_(a.inks);
        paint_options.passes = 2;
        r = nt_particle_emitter_paint(emitter,scene->now,tile,&paint_options);
        if (r == NT_RESULT_OK) r = nt_weather_tile_composite_(screen,tile,anchor[0],anchor[1],1);
        nt_cell_layer_destroy(tile);
    }
    nt_particle_emitter_destroy(emitter);
    return r;
}
