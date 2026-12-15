/* Surface fields: silk-tide (studio ripple train), satin-rings (one
 * Gaussian ring), opal-fronts (a ring of dots, the kinetic ripple event)
 * and interference-tide (a linear band and a seeded spray), as painters on
 * a local tile placed with its centre on the field's position, or as
 * curves mixed into a raster's sample backgrounds. */
#include "weather_internal.h"

#include <nocturne/color.h>

#include <string.h>

enum { SILK, SATIN, OPAL, INTERFERENCE };

/* ---- Numerics ---- */

/* Per channel a + (b - a) * t, t clamped to [0, 1], rounded half up. */
static uint32_t mix(uint32_t a, uint32_t b, double t)
{
    t = weather_clamp(t,0,1);
    uint32_t o = 0;
    for (int k = 0; k < 3; k++) {
        const int shift = k*8;
        const double x = (a >> shift) & 255, y = (b >> shift) & 255;
        o |= (uint32_t)(x+(y-x)*t+.5) << shift;
    }
    return o;
}

/* OKLab to sRGB, chroma reduced into sRGB by 16 bisection steps,
 * quantized in linear light. */
static uint32_t lab_color(double L, double a, double b)
{
    NtRgba c = {0,0,0,255};
    const NtColor in = {.space=NT_COLOR_OKLAB,.channel={L,a,b,0},.alpha=1};
    if (nt_color_to_rgba_with(in,(NtRgbaConversion){.gamut=NT_GAMUT_REDUCE_CHROMA,.rounding=NT_QUANTIZE_LINEAR,.chroma_steps=16},&c))
        return 0;
    return (uint32_t)c.red << 16 | (uint32_t)c.green << 8 | c.blue;
}

/* OKLCH in millionths of lightness and chroma and thousandths of a degree
 * (table sine). */
static uint32_t oklch(int32_t l, int32_t c, int32_t h)
{
    if (l < 0 || l > 1000000 || c < 0 || c > 500000 || h < -36000000 || h > 36000000) return 0xffffffffu;
    if (!l) return 0;
    if (l == 1000000) return 0xffffffu;
    return lab_color(l/1e6,c/1e6*nt_table_cos(h/1000.0),c/1e6*nt_table_sin(h/1000.0));
}

static double unit(uint32_t seed, uint32_t index)
{
    return nt_hash32(seed^((index+1u)*2654435769u))/4294967296.0;
}

/* ---- The painters ---- */

typedef struct Field {
    double x, y, width, speed, strength, life_ms;
    uint32_t id, seed, rings;
} Field;

static NtResult silk(const Field *f, uint64_t age, NtCellLayer *tile)
{
    WeatherStudio b = nt_weather_studio_defaults_();
    b.seed = f->seed;
    b.duration_ms = (uint32_t)f->life_ms;
    b.speed = (uint32_t)floor(f->speed*256+.5);
    b.width = (uint32_t)floor(f->width*256+.5);
    b.opacity = 700;
    b.rings = f->rings ? f->rings : 3;
    b.strength = (uint32_t)floor(f->strength*1000+.5);
    return nt_weather_studio_tile_(&b,age,tile);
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

static NtResult satin(const Field *f, double age, const NtRgba *inks, NtCellLayer *tile)
{
    const double fade = 1-age/f->life_ms;
    Ring g = {age/1000*f->speed,f->width,f->strength*fade*fade,0,nt_weather_ink_(inks,f->seed*53+age*.02),
              {.x=40,.y=22,.offset_y=.5,.aspect_y=2,.root=NT_FIELD_ROOT_NEWTON}};
    const double max = g.radius+g.width*3;
    const NtCellRect bounds = nt_weather_cells_between_(weather_clamp(floor(40-max),0,WEATHER_TILE_COLUMNS),
                                                        weather_clamp(40+max,0,WEATHER_TILE_COLUMNS),
                                                        weather_clamp(floor(22-max/2),0,WEATHER_TILE_ROWS),
                                                        weather_clamp(22+max/2,0,WEATHER_TILE_ROWS));
    return nt_cell_layer_shade(tile,bounds,0,NT_MOTION_FULL,(NtMixRules){0},satin_shade,&g);
}

static NtResult opal(const Field *f, NtTimeUs now, const NtRgba *inks, NtCellLayer *tile)
{
    WeatherKinetic k = nt_weather_kinetic_defaults_(KINETIC_RIPPLES);
    k.life_ms = f->life_ms;
    k.force = f->speed;
    k.brightness = f->strength;
    k.seed = f->seed;
    k.x = WEATHER_TILE_COLUMNS/2;
    k.y = WEATHER_TILE_ROWS/2;
    k.inks = inks;
    return nt_weather_kinetic_event_(&k,f->id,now,tile);
}

static NtResult band_shade(void *context, const NtShadeSample *sample, NtShadeCell *out, bool *keep)
{
    const Ring *g = context;
    (void)keep;
    const double a = weather_clamp(1-fabs(nt_field_offset(&g->center,sample->cell).distance-g->radius)/g->width,0,1)*g->alpha;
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

static NtResult interference(const Field *f, double age, const NtRgba *inks, NtCellLayer *tile)
{
    const double t = age/1000, p = age/f->life_ms, fade = nt_series_pow(1-p,1.8);
    Ring g = {t*f->speed,f->width,0,fade*.35*f->strength,nt_weather_ink_(inks,40+.65*30),{.x=40,.y=22,.aspect_y=2,.root=NT_FIELD_ROOT_NEWTON}};
    const NtCellRect bounds = nt_weather_cells_between_(weather_clamp(floor(40-g.radius*2),0,WEATHER_TILE_COLUMNS),
                                                        weather_clamp(40+g.radius*2+1,0,WEATHER_TILE_COLUMNS),
                                                        weather_clamp(floor(22-g.radius),0,WEATHER_TILE_ROWS),
                                                        weather_clamp(22+g.radius+1,0,WEATHER_TILE_ROWS));
    NtResult r = nt_cell_layer_shade(tile,bounds,0,NT_MOTION_FULL,(NtMixRules){0},band_shade,&g);
    if (r != NT_RESULT_OK) return r;
    /* Sixty-four sparks thrown on seeded bearings, a fraction q of the band. */
    Spray s = {f,t,weather_clamp(fade*.7*f->strength,0,1),f->seed^f->seed};
    const NtParticleProgram program = {.context=&s,.evaluate=spray};
    NtParticleEmitterOptions options = nt_weather_event_emitter_(64,0,f->life_ms,&program);
    options.birth_color = nt_weather_ink_(inks,35+.8*75);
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

NtResult nt_surface_field_tile_(const NtSurfaceField *field, int algorithm, NtTimeUs age_us, const NtRgba *inks,
                                NtCellLayer *tile)
{
    const Field f = {0,0,field->width,field->speed,field->strength,field->life_us/1000.0,field->id,field->seed,field->rings};
    const double age = age_us/1000.0;
    if (algorithm == SILK) return silk(&f,age_us/1000,tile);
    if (algorithm == SATIN) return satin(&f,age,inks,tile);
    if (algorithm == OPAL) return opal(&f,age_us,inks,tile);
    return interference(&f,age,inks,tile);
}

/* ---- Names, stock and validation ---- */

static const NtSurfaceFieldInfo names[4] = {
    {"silk-tide", "A train of soft ripples in a five-stop silk palette."},
    {"satin-rings", "One soft Gaussian ring expanding and fading."},
    {"opal-fronts", "A ring of dots expanding from the centre."},
    {"interference-tide", "A linear band expanding with a seeded spray of sparks."},
};

size_t nt_surface_field_count(void) { return 4; }

NtResult nt_surface_field_info(size_t index, NtSurfaceFieldInfo *out)
{
    if (!out || index >= 4) return NT_RESULT_INVALID_ARGUMENT;
    *out = names[index];
    return NT_RESULT_OK;
}

NtResult nt_surface_field_find(const char *name, size_t *index)
{
    if (!name || !index) return NT_RESULT_INVALID_ARGUMENT;
    for (size_t i = 0; i < 4; i++)
        if (!strcmp(names[i].name,name)) { *index = i; return NT_RESULT_OK; }
    return NT_RESULT_INVALID_ARGUMENT;
}

NtResult nt_surface_field_stock(const char *name, NtSurfaceFieldMode mode, NtSurfaceField *out)
{
    size_t a;
    if (!out || nt_surface_field_find(name,&a) || mode < NT_SURFACE_FIELD_BAND || mode > NT_SURFACE_FIELD_PAINT)
        return NT_RESULT_INVALID_ARGUMENT;
    static const double widths[] = {1.5,1.7,.25,1.2}, optics_speeds[] = {10,12,48,20}, optics_strengths[] = {.28,.38,.85,.8};
    static const double paint_speeds[] = {9,12,48,20}, paint_strengths[] = {1,.6,.85,.8};
    static const NtTimeUs optics_lives[] = {3200000,2400000,5000000,4200000}, paint_lives[] = {3600000,3200000,5000000,4200000};
    memset(out,0,sizeof *out);
    out->algorithm = (uint32_t)a;
    out->id = 1;
    out->seed = nt_hash32(2030u^1u);
    out->falloff = 2;
    out->frequency = 100;
    out->width = 1.4;
    out->speed = 8;
    out->strength = .65;
    out->life_us = 3000000;
    if (mode != NT_SURFACE_FIELD_BAND) {
        out->optics = (uint32_t)a+1;
        out->width = widths[a];
        out->speed = optics_speeds[a];
        out->strength = optics_strengths[a];
        out->life_us = optics_lives[a];
    }
    if (mode == NT_SURFACE_FIELD_PAINT) {
        out->paint = true;
        out->speed = paint_speeds[a];
        out->strength = paint_strengths[a];
        out->life_us = paint_lives[a];
        out->seed = a < 2 ? 1 : 2030;
    }
    return NT_RESULT_OK;
}

static bool finite_in(double v, double lo, double hi) { return v >= lo && v <= hi; }

static NtResult check(const NtSurfaceField *f)
{
    if (!f || f->algorithm > 3 || f->optics > 4 || (f->paint && !f->optics) || f->falloff > 8 || f->rings > 16 ||
        !finite_in(f->x,-1e15,1e15) || !finite_in(f->y,-1e15,1e15) || !finite_in(f->vx,-100,100) || !finite_in(f->vy,-100,100) ||
        !(f->width > 0 && f->width <= 2147483648.0) || !finite_in(f->speed,0,1e6) || !finite_in(f->strength,0,1) ||
        !finite_in(f->frequency,0,1000) || !finite_in(f->phase,-3600,3600) || !finite_in(f->interference,0,1) ||
        f->at_us > INT64_MAX / 2 || f->life_us > INT64_MAX / 2)
        return NT_RESULT_INVALID_ARGUMENT;
    if (f->surface && (!finite_in(f->surface_x,-1e15,1e15) || !finite_in(f->surface_y,-1e15,1e15) ||
                       !(f->surface_width > 0 && f->surface_width <= 1e15) || !(f->surface_height > 0 && f->surface_height <= 1e15)))
        return NT_RESULT_INVALID_ARGUMENT;
    return NT_RESULT_OK;
}

/* ---- Life, centre and the curves ---- */

static double field_age(NtTimeUs now, const NtSurfaceField *f)
{
    return (double)(now-f->at_us)/1e6;
}

static bool live(NtTimeUs now, const NtSurfaceField *f)
{
    return now >= f->at_us && (f->continuous || now-f->at_us < f->life_us);
}

/* The authored centre, drifting at the velocity, offset by the declared
 * surface. */
static void center(NtTimeUs now, const NtSurfaceField *f, double *x, double *y)
{
    const double age = field_age(now,f);
    *x = f->x+age*f->vx+(f->surface ? f->surface_x : 0);
    *y = f->y+age*f->vy+(f->surface ? f->surface_y : 0);
}

static bool contains(const NtSurfaceField *f, double x, double y)
{
    return !f->surface || (x >= f->surface_x && x < f->surface_x+f->surface_width && y >= f->surface_y &&
                           y < f->surface_y+f->surface_height);
}

NtResult nt_surface_field_live(const NtSurfaceField *field, NtTimeUs now, bool *out)
{
    if (!out || check(field)) return NT_RESULT_INVALID_ARGUMENT;
    *out = live(now,field);
    return NT_RESULT_OK;
}

NtResult nt_surface_field_center(const NtSurfaceField *field, NtTimeUs now, double *x, double *y)
{
    if (!x || !y || check(field)) return NT_RESULT_INVALID_ARGUMENT;
    center(now,field,x,y);
    return NT_RESULT_OK;
}

/* The five-stop silk palette. */
static uint32_t silk_color(const NtSurfaceField *f, double distance)
{
    static const uint32_t palette[] = {0x28304f,0x785c89,0x367876,0xae7357,0x504565};
    double phase = (f->seed%1024)/1024.0+distance/48*f->frequency/100+f->phase/360;
    phase -= floor(phase);
    phase *= 5;
    const int a = (int)phase;
    double p = phase-a;
    p = p*p*(3-2*p);
    return mix(palette[a],palette[(a+1)%5],p);
}

/* The optics of each algorithm. */
static void optics_curve(NtTimeUs now, const NtSurfaceField *f, double distance, uint32_t *color, double *intensity)
{
    const int profile = (int)f->optics;
    const double age = field_age(now,f), radius = f->continuous ? 0 : 2*age*f->speed, band = 2*f->width;
    const double fade = f->continuous ? 1 : weather_clamp(1-age/(f->life_us/1e6),0,1);
    double value = 0;
    if (profile == 1) {
        const uint32_t count = f->rings ? f->rings : 2;
        for (uint32_t k = 0; k < count; k++) {
            const double r = radius-4*band*k;
            if (r < 0) continue;
            const double p = weather_clamp(1-fabs(distance-r)/band,0,1), v = p*p*(3-2*p)/(1+.42*k);
            if (v > value) value = v;
        }
        value *= fade*fade*(3-2*fade);
    } else if (profile == 2) {
        const double d = (distance-radius)/band;
        if (fabs(d) <= 3) value = nt_series_pow(.3678794411714423216,d*d)*fade*fade*.65;
    } else if (profile == 3) value = nt_series_pow(fade,1.5);
    else if (profile == 4) value = weather_clamp(1-fabs(distance-radius)/band,0,1)*nt_series_pow(fade,1.8)*.35;
    if (profile == 1) *color = silk_color(f,distance);
    else {
        double hue = (profile == 2 ? f->id*53.0+age*20 : profile == 3 ? 290 : 60)+f->phase;
        hue = floor(hue+.5);
        hue -= 360*floor(hue/360);
        *color = oklch(830000,100000,(int32_t)(hue*1000));
    }
    *intensity = value*f->strength;
}

/* The band curve: a band around the expanding radius (or still, when
 * continuous) with a falloff envelope, a cosine wave with optional
 * interference, OKLCH ink; rings replace the envelope with soft fronts. */
static void field_curve(NtTimeUs now, const NtSurfaceField *f, double dist, uint32_t *color, double *intensity)
{
    if (f->optics) { optics_curve(now,f,dist,color,intensity); return; }
    const double age = field_age(now,f);
    const double band = f->width*2, radius = f->continuous ? 0 : age*f->speed*2, d = dist-radius;
    const double angle = (dist-age*f->speed*2)/(band+.01)*f->frequency-age*90+f->phase+f->algorithm*35;
    double wave = .5+.5*nt_table_cos(angle);
    if (f->interference) wave = wave*(1-f->interference)+f->interference*(.5+.5*nt_table_cos(2*angle+f->seed%360));
    double envelope;
    if (f->falloff == 2) envelope = 1/(1+d*d/(band*band));
    else {
        double power = 1;
        const double normalized = fabs(d/band);
        for (uint32_t j = 0; j < f->falloff; j++) power *= normalized;
        envelope = 1/(1+power);
    }
    const double fade = f->continuous ? 1 : 1-age/(f->life_us/1e6);
    double hue = dist*3+f->algorithm*55+220+age*35;
    if (hue > 36000 || hue < -36000) hue -= 360*floor(hue/360);   /* oklch takes no more. */
    *color = oklch((int32_t)((.62+.12*wave)*1e6),(int32_t)((.05+.04*wave)*1e6),(int32_t)(hue*1000));
    if (f->rings) {
        double peak = 0;
        for (uint32_t k = 0; k < f->rings; k++) {
            const double r = radius-4*band*k;
            if (r < 0) continue;
            const double p = weather_clamp(1-fabs(dist-r)/band,0,1), v = p*p*(3-2*p)/(1+.42*k);
            if (v > peak) peak = v;
        }
        const double p = weather_clamp(fade,0,1);
        *intensity = peak*p*p*(3-2*p)*f->strength;
    } else *intensity = envelope*(.2+.8*wave)*fade*f->strength;
}

/* The dotted ring of optics 3. */
static bool optics_hit(NtTimeUs now, const NtSurfaceField *f, double x, double y)
{
    double cx, cy;
    center(now,f,&cx,&cy);
    const double age = field_age(now,f), radius = f->continuous ? 0 : 2*age*f->speed;
    const double px = floor(2*x+.5), py = floor(4*y+.5), ox = 2*cx, oy = 4*cy;
    for (int j = 0; j < 96; j++)
        if (px == floor(ox+radius*nt_table_cos(j*3.75)+.5) && py == floor(oy+radius*nt_table_sin(j*3.75)+.5)) return true;
    return false;
}

/* A live field mixes its curve into the raster's samples; a plain band
 * reads a 257-step ramp of the curve. */
NtResult nt_surface_field_blend(const NtSurfaceField *f, NtTimeUs now, NtLayerRaster *raster)
{
    if (!raster || check(f)) return NT_RESULT_INVALID_ARGUMENT;
    if (!live(now,f) || f->paint) return NT_RESULT_OK;
    const NtCellSize samples = nt_layer_raster_samples(raster);
    const double age = field_age(now,f);
    const double radius = f->continuous ? 0 : age*f->speed*2, band = f->width*2, extent = radius+band*6;
    double cx, cy;
    center(now,f,&cx,&cy);
    cx *= 2;
    cy *= 4;
    const int x0 = (int)weather_clamp(cx-extent,0,samples.columns), x1 = (int)weather_clamp(cx+extent+1,0,samples.columns);
    const int y0 = (int)weather_clamp(cy-extent,0,samples.rows), y1 = (int)weather_clamp(cy+extent+1,0,samples.rows);
    const bool direct = f->rings || f->optics;
    uint32_t ramp[257];
    double strength[257];
    double start = radius-band*5;
    if (start < 0) start = 0;
    const double range = radius+band*5-start;
    if (!direct)
        for (int j = 0; j <= 256; j++) field_curve(now,f,start+range*j/256,&ramp[j],&strength[j]);
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            const double dist = nt_newton_sqrt((x-cx)*(x-cx)+(y-cy)*(y-cy));
            if ((!direct && fabs(dist-radius) > band*5) || !contains(f,x/2.0,y/4.0)) continue;
            uint32_t color;
            double intensity;
            if (direct) field_curve(now,f,dist,&color,&intensity);
            else {
                const double position = weather_clamp((dist-start)*256/range,0,256-0.000001);
                const int j = (int)position;
                const double fraction = position-j;
                color = mix(ramp[j],ramp[j+1],fraction);
                intensity = strength[j]+(strength[j+1]-strength[j])*fraction;
            }
            if (f->optics == 3 && !optics_hit(now,f,x/2.0,y/4.0)) continue;
            NtRgba under;
            NtResult r = nt_layer_raster_background_at(raster,(NtCellPoint){x,y},&under);
            if (r == NT_RESULT_OK) {
                const uint32_t mixed = mix(((uint32_t)under.red << 16)|((uint32_t)under.green << 8)|under.blue,color,intensity);
                r = nt_layer_raster_background(raster,(NtCellPoint){x,y},weather_rgb(mixed));
            }
            if (r != NT_RESULT_OK) return r;
        }
    return NT_RESULT_OK;
}

/* A field with paint: its algorithm's painter at its own centre, width,
 * speed, strength, life, id, seed and rings. */
NtResult nt_surface_field_paint(const NtSurfaceField *field, NtTimeUs now, NtCellLayer *cells)
{
    if (!cells || check(field)) return NT_RESULT_INVALID_ARGUMENT;
    if (!field->paint || !live(now,field)) return NT_RESULT_OK;
    double x, y;
    center(now,field,&x,&y);
    NtRgba stock[360];
    const NtRgba *inks = field->inks;
    if (!inks) {
        nt_weather_stock_inks_(stock);
        inks = stock;
    }
    NtCellLayer *tile = NULL;
    NtResult r = nt_weather_tile_create_(&tile);
    if (r == NT_RESULT_OK) r = nt_surface_field_tile_(field,(int)field->optics-1,now-field->at_us,inks,tile);
    if (r == NT_RESULT_OK) r = nt_weather_tile_composite_(cells,tile,x,y,1);
    nt_cell_layer_destroy(tile);
    return r;
}

NtResult nt_surface_field_draw_layer(void *field, NtLayerRaster *raster, const NtLayerViewFrame *frame)
{
    if (!frame) return NT_RESULT_INVALID_ARGUMENT;
    return nt_surface_field_blend(field,frame->now,raster);
}

NtResult nt_surface_field_paint_layer(void *field, NtCellLayer *cells, const NtLayerViewFrame *frame)
{
    if (!frame) return NT_RESULT_INVALID_ARGUMENT;
    return nt_surface_field_paint(field,frame->now,cells);
}
