/* Stock weathers by name: the identity table, options, the view and its
 * projection, and the two layer view stages. */
#include "weather_internal.h"

#include "allocator.h"

#include <nocturne/text_transition.h>

#include <string.h>

typedef NtResult (*Painter)(const WeatherScene *scene, int profile, NtCellLayer *screen);

typedef struct Identity {
    const char *name, *description;
    Painter paint;                  /* NULL: stepped. */
    int profile;
    bool burst;                     /* The burst emitter, else the anchor. */
    uint32_t parameters;
    double duration_ms;
} Identity;

enum {
    SEED = NT_WEATHER_SET_SEED, EMITTER = NT_WEATHER_SET_EMITTER, ORIENTATION = NT_WEATHER_SET_ORIENTATION,
    DURATION = NT_WEATHER_SET_DURATION, SPEED = NT_WEATHER_SET_SPEED, INTENSITY = NT_WEATHER_SET_INTENSITY,
    WIDTH = NT_WEATHER_SET_WIDTH, GRAVITY = NT_WEATHER_SET_GRAVITY, SCALE = NT_WEATHER_SET_SCALE,
    OPACITY = NT_WEATHER_SET_OPACITY, STRENGTH = NT_WEATHER_SET_STRENGTH, COUNT = NT_WEATHER_SET_COUNT,
    RINGS = NT_WEATHER_SET_RINGS, LIFETIME = NT_WEATHER_SET_LIFETIME, RUNNING = NT_WEATHER_SET_RUNNING,
    VELOCITY = NT_WEATHER_SET_VELOCITY, DRAG = NT_WEATHER_SET_DRAG, DEPOSITS = NT_WEATHER_SET_DEPOSITS,
    REEMIT = NT_WEATHER_SET_REEMIT, SETTLE = NT_WEATHER_SET_SETTLE_INK,
    STAGE = NT_WEATHER_SET_CAMERA | NT_WEATHER_SET_VIEWPORT | NT_WEATHER_SET_REPEAT | NT_WEATHER_SET_INKS,
    KINETIC = SEED | EMITTER | COUNT | DURATION | INTENSITY | SPEED,
    ATELIER = SEED | EMITTER | DURATION | SPEED | INTENSITY,
    OBSERVATORY = SEED | EMITTER | SPEED | INTENSITY | DURATION,
    WORLD = SEED | EMITTER | COUNT | SCALE | DURATION,
    STEPPED = SEED | EMITTER | COUNT | LIFETIME | RUNNING | VELOCITY | DRAG
};

#define K nt_weather_kinetic_paint_
#define A nt_weather_atelier_paint_
#define O nt_weather_observatory_paint_
#define W nt_weather_world_paint_
#define T nt_weather_thermal_paint_
static const Identity identities[] = {
    {"hearth-spray", "Embers thrown up from a hearth, drifting on the wind and burning out on short trails.", K, 0, true, KINETIC | GRAVITY, 5000},
    {"branchlight", "Branching sparks crackling out from a point under a fading core.", K, 1, true, KINETIC, 5000},
    {"chrysanthemum", "A shell bursting into trailing stars around a core flash.", K, 2, true, KINETIC, 5000},
    {"wire-rain", "Rain falling in straight wires.", K, 3, true, KINETIC, 5000},
    {"pearl-flurry", "Pearls of snow flurrying down and swaying.", K, 4, true, KINETIC, 5000},
    {"fractured-sun", "A nova: fragments flung out on trails, a ring of rays and a glowing core.", A, 0, true, ATELIER | COUNT, 4200},
    {"livewire", "Jagged arcs forking out from a glowing point, flashing as they fade.", A, 1, true, ATELIER, 4200},
    {"copper-cinders", "Copper cinders rising and falling on turbulence, glinting.", A, 2, true, ATELIER | COUNT | GRAVITY, 4200},
    {"slantfall", "Rain slanting down in hairlines.", A, 3, true, ATELIER | COUNT, 4200},
    {"crystalline-drift", "Crystals drifting down on a slow sway.", A, 4, true, ATELIER | COUNT, 4200},
    {"rain-threads", "Threads of rain in one hue, fading with the event.", O, 0, false, OBSERVATORY, 3200},
    {"snow-dust", "Dust-fine snow drifting down.", O, 1, false, OBSERVATORY, 3200},
    {"lantern-motes", "Motes rising and spreading like lantern light.", O, 2, false, OBSERVATORY, 3200},
    {"pinfire", "Pins of fire thrown outward and falling.", O, 3, false, OBSERVATORY, 3200},
    {"corona-flare", "A soft ring expanding from a bright core.", nt_weather_corona_paint_, 0, false,
     EMITTER | SPEED | WIDTH | INTENSITY | DURATION, 3200},
    {"pearl-bloom", "Rings of pearl colour rippling out around a core glyph that swells and fades.", nt_weather_studio_paint_, 0, false,
     SEED | EMITTER | DURATION | SPEED | OPACITY | RINGS | STRENGTH, 3600},
    {"starburst", "Stars flung out in three dimensions, arcing under gravity on trails.", W, 0, false, WORLD | GRAVITY, 5000},
    {"forked-voltage", "Branches of voltage forking out in space and flickering.", W, 1, false, WORLD, 5000},
    {"solar-cinders", "Cinders rising in a swirling column in solar hues.", W, 2, false, WORLD | GRAVITY, 5000},
    {"leaf-ribbon", "Ribbons of leaf glyphs rising and turning.", W, 3, false, WORLD | GRAVITY, 5000},
    {"storm-volume", "A volume of storm rain falling past the camera.", W, 4, false, WORLD, 5000},
    {"snowfall-volume", "A volume of snow falling and swaying.", W, 5, false, WORLD, 5000},
    {"ejecta-shell", "A shell of ejecta expanding and clumping as its hue sweeps.", W, 6, false, WORLD, 5000},
    {"pressure-shell", "Ripple rings spreading over a plane through the emitter.", W, 7, false,
     EMITTER | ORIENTATION | DURATION | SCALE | SPEED | OPACITY | RINGS, 5000},
    {"thermal-cinders", "Cinders rising on a thermal, arcing over and burning out; a few reach the ground.", T, 0, false,
     SEED | EMITTER | DURATION | COUNT, 6500},
    {"autumn-drift", "Leaves falling and turning, drawn as outline, midrib and veins.", T, 1, false, SEED | EMITTER | DURATION | COUNT, 6500},
    {"silver-squall", "Simulated rain gusting down; drops splash into spreading rings on the floor.", NULL, VOLUME_RAIN, true,
     STEPPED | REEMIT, 2000},
    {"snowglobe", "Simulated snow fluttering down and settling on the floor, merging into drifts.", NULL, VOLUME_SNOW, true,
     STEPPED | DEPOSITS | REEMIT | SETTLE, 2000},
};
#undef K
#undef A
#undef O
#undef W
#undef T
enum { IDENTITY_COUNT = sizeof identities / sizeof *identities };

static const NtVec3 anchor = {-0.2430007859470365,8.97469229831892,-1.3309475280092349}, burst = {-6,17,0};
static const NtVec3 plane = {-12,33,0};

/* pressure-shell's plane is turned -12, 33, 0 degrees in stock. */
static bool oriented(const Identity *i) { return !strcmp(i->name,"pressure-shell"); }

struct NtWeather {
    NtAllocator allocator;
    size_t bytes;                   /* Zero for memory the caller owns. */
    const Identity *identity;
    NtWeatherOptions options;       /* inks point at this weather's own. */
    NtWeatherCamera camera;
    int32_t viewport_rows;
    bool viewport_set;
    NtRgba inks[360];
    WeatherStepped stepped;
};

size_t nt_weather_count(void) { return IDENTITY_COUNT; }

NtResult nt_weather_info(size_t index, NtWeatherInfo *out)
{
    if (!out || index >= IDENTITY_COUNT) return NT_RESULT_INVALID_ARGUMENT;
    const Identity *i = &identities[index];
    *out = (NtWeatherInfo){.name=i->name,.description=i->description,.kind=i->paint ? NT_WEATHER_PAINTED : NT_WEATHER_STEPPED,
                           .parameters=i->parameters,.emitter=i->burst ? burst : anchor,
                           .orientation=oriented(i) ? plane : (NtVec3){0,0,0},.duration_ms=i->duration_ms};
    return NT_RESULT_OK;
}

NtResult nt_weather_find(const char *name, size_t *index)
{
    if (!name || !index) return NT_RESULT_INVALID_ARGUMENT;
    for (size_t i = 0; i < IDENTITY_COUNT; i++)
        if (!strcmp(identities[i].name,name)) { *index = i; return NT_RESULT_OK; }
    return NT_RESULT_INVALID_ARGUMENT;
}

/* ---- Shared painter helpers ---- */

NtResult nt_weather_tile_create_(NtCellLayer **out)
{
    return nt_cell_layer_create(NULL,(NtCellSize){WEATHER_TILE_COLUMNS,WEATHER_TILE_ROWS},out);
}

NtResult nt_weather_tile_composite_(NtCellLayer *screen, const NtCellLayer *tile, double x, double y, double weight)
{
    NtCellCompositeOptions options = nt_cell_composite_options_default();
    options.origin_x = x;
    options.origin_y = y;
    options.pivot = (NtCellPoint){WEATHER_TILE_COLUMNS/2,WEATHER_TILE_ROWS/2};
    options.foreground_weight = .95*weight;
    options.background_weight = .7*weight;
    return nt_cell_layer_composite(screen,tile,&options);
}

NtParticleEmitterOptions nt_weather_event_emitter_(uint32_t count, double start_ms, double life_ms, const NtParticleProgram *program)
{
    NtParticleEmitterOptions options = nt_particle_emitter_options_default();
    options.start_us = (NtTimeUs)(start_ms*1000);
    options.period_us = 0;
    options.births_per_tick = count ? count : 1;
    options.capacity = options.births_per_tick;
    options.lifetime_min_us = options.lifetime_max_us = (NtTimeUs)(life_ms*1000);
    options.program = program;
    return options;
}

NtCellRect nt_weather_cells_between_(double left, double right, double top, double bottom)
{
    const double columns = ceil(right)-left, rows = ceil(bottom)-top;
    return (NtCellRect){{(int32_t)left,(int32_t)top},
                        {columns > 0 ? (uint32_t)columns : 0,rows > 0 ? (uint32_t)rows : 0}};
}

NtRgba nt_weather_ink_(const NtRgba *inks, double hue)
{
    int h = (int)floor(hue+.5)%360;
    if (h < 0) h += 360;
    return inks[h];
}

NtPaletteView nt_weather_inks_palette_(const NtRgba *inks)
{
    return (NtPaletteView){.colors=inks,.count=360};
}

void nt_weather_stock_inks_(NtRgba out[360])
{
    for (int h = 0; h < 360; ++h) {
        out[h] = (NtRgba){0,0,0,255};
        nt_text_transition_wheel(.83,.1,h,&out[h]);
        out[h].alpha = 255;
    }
}

/* ---- The camera ---- */

static double dot(const double a[3], const double b[3])
{
    return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
}

/* Yaw about +Y, pitch, then roll; forward is -Z at zero yaw. */
static void basis(const NtWeatherCamera *c, NtWeatherTrig trig, double right[3], double up[3], double forward[3])
{
    double cy, sy, cp, sp, cr, sr;
    if (trig == NT_WEATHER_TRIG_TABLE) {
        cy = nt_table_cos(c->pose.yaw); sy = nt_table_sin(c->pose.yaw);
        cp = nt_table_cos(c->pose.pitch); sp = nt_table_sin(c->pose.pitch);
        cr = nt_table_cos(c->pose.roll); sr = nt_table_sin(c->pose.roll);
    } else {
        const double yaw = c->pose.yaw*PI/180, pitch = c->pose.pitch*PI/180, roll = c->pose.roll*PI/180;
        cy = nt_series_cos(yaw); sy = nt_series_sin(yaw);
        cp = nt_series_cos(pitch); sp = nt_series_sin(pitch);
        cr = nt_series_cos(roll); sr = nt_series_sin(roll);
    }
    const double a[3] = {cy,0,sy}, b[3] = {-sy*sp,cp,cy*sp};
    forward[0] = sy*cp; forward[1] = sp; forward[2] = -cy*cp;
    for (int k = 0; k < 3; ++k) {
        right[k] = a[k]*cr+b[k]*sr;
        up[k] = b[k]*cr+a[k]*-sr;
    }
}

static bool project(NtCellSize size, int32_t viewport_rows, const NtWeatherCamera *c, NtWeatherTrig trig, const double world[3],
                    double out[3])
{
    double right[3], up[3], forward[3];
    basis(c,trig,right,up,forward);
    const double cx = size.columns, cy = viewport_rows*2;
    const double focal = trig == NT_WEATHER_TRIG_TABLE ?
        viewport_rows*2*nt_table_cos(c->fov_degrees*.5)/nt_table_sin(c->fov_degrees*.5) :
        cy*nt_series_cos(c->fov_degrees*PI/360)/nt_series_sin(c->fov_degrees*PI/360);
    const double d[3] = {world[0]-c->pose.position.x,world[1]-c->pose.position.y,world[2]-c->pose.position.z};
    const double z = dot(d,forward);
    if (z < c->near_depth || z > c->far_depth) return false;
    const double f = c->orthographic ? size.columns*2/c->span : focal/z;
    out[0] = cx+dot(d,right)*f;
    out[1] = cy-dot(d,up)*f;
    out[2] = z;
    return true;
}

static NtLayerCamera layer_camera(NtCellSize size, int32_t viewport_rows, const NtWeatherCamera *c)
{
    const double cy = nt_table_cos(c->pose.yaw), sy = nt_table_sin(c->pose.yaw), cp = nt_table_cos(c->pose.pitch);
    const double sp = nt_table_sin(c->pose.pitch), cr = nt_table_cos(c->pose.roll), sr = nt_table_sin(c->pose.roll);
    const NtVec3 a = {cy,0,sy}, b = {-sy*sp,cp,cy*sp};
    return (NtLayerCamera){.position=c->pose.position,
        .right={a.x*cr+b.x*sr,a.y*cr+b.y*sr,a.z*cr+b.z*sr},.up={b.x*cr+a.x*-sr,b.y*cr+a.y*-sr,b.z*cr+a.z*-sr},
        .forward={sy*cp,sp,-cy*cp},.center={size.columns,viewport_rows*2},
        .focal=viewport_rows*2*nt_table_cos(c->fov_degrees*.5)/nt_table_sin(c->fov_degrees*.5),
        .scale=c->span > 0 ? size.columns*2/c->span : 0,.orthographic=c->orthographic,.near_plane=c->near_depth,
        .far_plane=c->far_depth};
}

bool nt_weather_project_(const WeatherScene *scene, NtWeatherTrig trig, const double world[3], double out[3])
{
    return project(scene->size,scene->viewport_rows,&scene->camera,trig,world,out);
}

bool nt_weather_anchor_(const WeatherScene *scene, double out[2])
{
    double p[3];
    if (!nt_weather_project_(scene,NT_WEATHER_TRIG_TABLE,scene->emitter,p)) return false;
    out[0] = p[0]*.5;
    out[1] = p[1]*.25;
    return true;
}

NtLayerCamera nt_weather_layer_camera_(const WeatherScene *scene)
{
    return layer_camera(scene->size,scene->viewport_rows,&scene->camera);
}

NtWeatherCamera nt_weather_camera_default(void)
{
    return (NtWeatherCamera){.pose={.position={24,16,36},.yaw=-33,.pitch=-12,.roll=0},.fov_degrees=67,.near_depth=.15,
                             .far_depth=500,.orthographic=false,.span=0};
}

static bool finite_within(double v, double limit) { return v >= -limit && v <= limit; }
static bool vector_within(NtVec3 v, double limit) { return finite_within(v.x,limit) && finite_within(v.y,limit) && finite_within(v.z,limit); }

static bool camera_valid(const NtWeatherCamera *c)
{
    return vector_within(c->pose.position,1e15) && finite_within(c->pose.yaw,1e9) && finite_within(c->pose.pitch,1e9) &&
           finite_within(c->pose.roll,1e9) && c->fov_degrees > 0 && c->fov_degrees < 180 && c->near_depth > 0 &&
           c->far_depth > c->near_depth && c->far_depth <= 1e15 && finite_within(c->span,1e15) && c->span >= 0 &&
           (!c->orthographic || c->span > 0);
}

static bool view_valid(const NtWeatherView *v)
{
    return v && camera_valid(&v->camera) && v->viewport_rows >= -(1 << 20) && v->viewport_rows <= (1 << 20);
}

NtResult nt_weather_view_camera(const NtWeatherView *view, NtLayerCamera *out)
{
    if (!out || !view_valid(view)) return NT_RESULT_INVALID_ARGUMENT;
    *out = layer_camera(view->size,view->viewport_rows,&view->camera);
    return NT_RESULT_OK;
}

NtResult nt_weather_view_project(const NtWeatherView *view, NtWeatherTrig trig, NtVec3 world, bool *visible, NtVec3 *out)
{
    if (!visible || !out || !view_valid(view) || (trig != NT_WEATHER_TRIG_TABLE && trig != NT_WEATHER_TRIG_SERIES) ||
        !vector_within(world,1e300))
        return NT_RESULT_INVALID_ARGUMENT;
    const double w[3] = {world.x,world.y,world.z};
    double p[3] = {0,0,0};
    *visible = project(view->size,view->viewport_rows,&view->camera,trig,w,p);
    *out = (NtVec3){p[0],p[1],p[2]};
    return NT_RESULT_OK;
}

/* ---- Options ---- */

static bool in(double v, double lo, double hi) { return v >= lo && v <= hi; }

static NtResult check_options(const Identity *id, const NtWeatherOptions *o)
{
    const uint32_t formula = SEED | EMITTER | ORIENTATION | DURATION | SPEED | INTENSITY | WIDTH | GRAVITY | SCALE | OPACITY |
                             STRENGTH | COUNT | RINGS | LIFETIME | RUNNING | VELOCITY | DRAG | DEPOSITS | REEMIT | SETTLE;
    const uint32_t set = o->set;
    if (set & ~(formula | STAGE)) return NT_RESULT_INVALID_ARGUMENT;
    if ((set & formula) & ~id->parameters) return NT_RESULT_INVALID_ARGUMENT;
#define BAD(bit, test) ((set & (bit)) && !(test))
    if (BAD(EMITTER, vector_within(o->emitter,1e6)) || BAD(ORIENTATION, vector_within(o->orientation,1e6)) ||
        BAD(DURATION, in(o->duration_ms,1,600000)) || BAD(SPEED, in(o->speed,0,1000)) || BAD(INTENSITY, in(o->intensity,0,4)) ||
        BAD(WIDTH, in(o->width,.05,100)) || BAD(GRAVITY, in(o->gravity,-1000,1000)) || BAD(SCALE, in(o->scale,.01,100)) ||
        BAD(OPACITY, in(o->opacity,0,1)) || BAD(STRENGTH, in(o->strength,0,1)) || BAD(COUNT, o->count >= 1 && o->count <= 4096) ||
        BAD(RINGS, o->rings >= 1 && o->rings <= 16) ||
        BAD(LIFETIME, in(o->lifetime_min_ms,1,86400000) && in(o->lifetime_max_ms,o->lifetime_min_ms,86400000)) ||
        BAD(RUNNING, in(o->running_ms,1,86400000)) || BAD(VELOCITY, vector_within(o->velocity,1000)) ||
        BAD(DRAG, in(o->drag,0,100)) || BAD(DEPOSITS, o->deposits >= 1 && o->deposits <= 4096) ||
        BAD(REEMIT, o->reemit.at_us > 0 && o->reemit.at_us < INT64_C(86400000000) && o->reemit.count >= 1 &&
                    o->reemit.count <= 4096 && vector_within(o->reemit.velocity,1e6)) ||
        BAD(SETTLE, o->settle_ink != NULL) || BAD(NT_WEATHER_SET_CAMERA, camera_valid(&o->camera)) ||
        BAD(NT_WEATHER_SET_VIEWPORT, o->viewport_rows >= 0 && o->viewport_rows <= (1 << 20)) ||
        BAD(NT_WEATHER_SET_REPEAT, o->repeat_us >= 1 && o->repeat_us <= INT64_C(86400000000)) ||
        BAD(NT_WEATHER_SET_INKS, o->inks != NULL))
        return NT_RESULT_INVALID_ARGUMENT;
#undef BAD
    return NT_RESULT_OK;
}

size_t nt_weather_size_(void) { return sizeof(NtWeather); }

NtResult nt_weather_init_(void *memory, const char *name, const NtWeatherOptions *given)
{
    size_t index;
    if (!memory || nt_weather_find(name,&index)) return NT_RESULT_INVALID_ARGUMENT;
    const NtWeatherOptions zero = {0};
    const NtWeatherOptions *o = given ? given : &zero;
    const NtResult r = check_options(&identities[index],o);
    if (r) return r;
    NtWeather *w = memory;
    memset(w,0,sizeof *w);
    w->identity = &identities[index];
    w->options = *o;
    if (o->set & NT_WEATHER_SET_INKS) {
        memcpy(w->inks,o->inks,sizeof w->inks);
        for (int h = 0; h < 360; h++) w->inks[h].alpha = 255;
    } else nt_weather_stock_inks_(w->inks);
    w->options.inks = w->inks;
    w->camera = (o->set & NT_WEATHER_SET_CAMERA) ? o->camera : nt_weather_camera_default();
    w->viewport_set = (o->set & NT_WEATHER_SET_VIEWPORT) != 0;
    w->viewport_rows = o->viewport_rows;
    return NT_RESULT_OK;
}

NtResult nt_weather_create(const NtAllocator *allocator, const char *name, const NtWeatherOptions *options, NtWeather **out)
{
    NtAllocator a;
    if (!out || !nt_allocator_get(allocator,&a)) return NT_RESULT_INVALID_ARGUMENT;
    *out = NULL;
    NtWeather *w = nt_allocate(&a,sizeof *w,8);
    if (!w) return NT_RESULT_ALLOCATION_FAILED;
    const NtResult r = nt_weather_init_(w,name,options);
    if (r) { nt_release(&a,w,sizeof *w,8); return r; }
    w->allocator = a;
    w->bytes = sizeof *w;
    *out = w;
    return NT_RESULT_OK;
}

void nt_weather_destroy(NtWeather *weather)
{
    if (!weather) return;
    nt_weather_volume_release_(&weather->stepped);
    if (!weather->bytes) return;
    const NtAllocator a = weather->allocator;
    nt_release(&a,weather,weather->bytes,8);
}

NtResult nt_weather_set_camera(NtWeather *weather, const NtWeatherCamera *camera, int32_t viewport_rows)
{
    if (!weather || !camera || !camera_valid(camera) || viewport_rows < -1 || viewport_rows > (1 << 20))
        return NT_RESULT_INVALID_ARGUMENT;
    weather->camera = *camera;
    weather->viewport_set = viewport_rows >= 0;
    weather->viewport_rows = viewport_rows;
    return NT_RESULT_OK;
}

NtResult nt_weather_view(const NtWeather *weather, const NtLayerViewFrame *frame, NtWeatherView *out)
{
    if (!weather || !frame || !out) return NT_RESULT_INVALID_ARGUMENT;
    const NtWeatherOptions *o = &weather->options;
    *out = (NtWeatherView){.size=frame->cells,
                           .viewport_rows=weather->viewport_set ? weather->viewport_rows : (int32_t)frame->cells.rows-4,
                           .camera=weather->camera,
                           .now=(o->set & NT_WEATHER_SET_REPEAT) ? frame->now%o->repeat_us : frame->now};
    return NT_RESULT_OK;
}

static WeatherScene scene_of(const NtWeather *w, const NtWeatherView *view, NtLayerRaster *raster)
{
    const NtWeatherOptions *o = &w->options;
    const NtVec3 e = (o->set & EMITTER) ? o->emitter : w->identity->burst ? burst : anchor;
    const NtVec3 a = (o->set & ORIENTATION) ? o->orientation : oriented(w->identity) ? plane : (NtVec3){0,0,0};
    return (WeatherScene){.size=view->size,.viewport_rows=view->viewport_rows,.camera=view->camera,.emitter={e.x,e.y,e.z},
                          .orientation={a.x,a.y,a.z},.now=view->now,.seed=o->seed,.seeded=(o->set & SEED) != 0,
                          .raster=raster,.options=o,.inks=w->inks};
}

static NtResult simulate(NtWeather *w, const NtLayerViewFrame *frame, NtLayerRaster *raster, WeatherScene *scene)
{
    NtWeatherView view;
    NtResult r = nt_weather_view(w,frame,&view);
    if (r) return r;
    *scene = scene_of(w,&view,raster);
    if (w->identity->paint) return NT_RESULT_WRONG_PHASE;
    r = nt_weather_volume_prepare_(&w->stepped,w->identity->profile,scene);
    return r ? r : nt_weather_volume_simulate_(w->allocator.allocate ? &w->allocator : NULL,&w->stepped,scene);
}

NtResult nt_weather_draw(void *context, NtLayerRaster *raster, const NtLayerViewFrame *frame)
{
    NtWeather *w = context;
    if (!w || !raster || !frame) return NT_RESULT_INVALID_ARGUMENT;
    if (w->identity->paint) return NT_RESULT_OK;
    WeatherScene scene;
    NtResult r = simulate(w,frame,raster,&scene);
    if (r == NT_RESULT_OK) r = nt_weather_volume_draw_(&w->stepped,&scene);
    /* Memory the caller owns keeps nothing past a draw. */
    if (!w->bytes) nt_weather_volume_release_(&w->stepped);
    return r;
}

NtResult nt_weather_paint(void *context, NtCellLayer *cells, const NtLayerViewFrame *frame)
{
    NtWeather *w = context;
    if (!w || !cells || !frame) return NT_RESULT_INVALID_ARGUMENT;
    if (!w->identity->paint) return NT_RESULT_OK;
    NtWeatherView view;
    NtResult r = nt_weather_view(w,frame,&view);
    if (r) return r;
    const WeatherScene scene = scene_of(w,&view,NULL);
    return w->identity->paint(&scene,w->identity->profile,cells);
}

NtResult nt_weather_layer(NtWeather *weather, NtLayerViewDraw *draw, NtLayerViewPaint *paint)
{
    if (!weather || (!draw && !paint)) return NT_RESULT_INVALID_ARGUMENT;
    if (draw) *draw = (NtLayerViewDraw){.draw=nt_weather_draw,.user=weather};
    if (paint) *paint = (NtLayerViewPaint){.paint=nt_weather_paint,.user=weather};
    return NT_RESULT_OK;
}

NtResult nt_weather_simulate(NtWeather *weather, const NtLayerViewFrame *frame)
{
    if (!weather || !frame) return NT_RESULT_INVALID_ARGUMENT;
    WeatherScene scene;
    return simulate(weather,frame,NULL,&scene);
}

const NtParticleEmitter *nt_weather_emitter(const NtWeather *weather)
{
    return weather ? weather->stepped.emitter : NULL;
}

NtDeposits *nt_weather_deposits(NtWeather *weather)
{
    return weather ? weather->stepped.deposits : NULL;
}

NtResult nt_weather_draw_tiles(NtWeather *weather, NtLayerRaster *raster, const NtLayerViewFrame *frame)
{
    if (!weather || !raster || !frame) return NT_RESULT_INVALID_ARGUMENT;
    if (weather->identity->paint) return NT_RESULT_WRONG_PHASE;
    NtWeatherView view;
    NtResult r = nt_weather_view(weather,frame,&view);
    if (r) return r;
    const WeatherScene scene = scene_of(weather,&view,raster);
    return nt_weather_volume_tiles_(&weather->stepped,&scene);
}
