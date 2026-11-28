#include "scene.h"

#include "palette.inc"

#include <nocturne/color.h>

static double dot(const double a[3], const double b[3])
{
    return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
}

/* Yaw about +Y, pitch, then roll; forward is -Z at zero yaw. */
static void basis(const Camera *c, Trig trig, double right[3], double up[3], double forward[3])
{
    double cy, sy, cp, sp, cr, sr;
    if (trig == TRIG_TABLE) {
        cy = nt_table_cos(c->yaw); sy = nt_table_sin(c->yaw);
        cp = nt_table_cos(c->pitch); sp = nt_table_sin(c->pitch);
        cr = nt_table_cos(c->roll); sr = nt_table_sin(c->roll);
    } else {
        const double yaw = c->yaw*PI/180, pitch = c->pitch*PI/180, roll = c->roll*PI/180;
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

bool scene_project(const Scene *scene, Trig trig, const double world[3], double out[3])
{
    const Camera *c = &scene->camera;
    double right[3], up[3], forward[3];
    basis(c,trig,right,up,forward);
    const double cx = scene->size.columns, cy = scene->viewport_rows*2;
    const double focal = trig == TRIG_TABLE ?
        scene->viewport_rows*2*nt_table_cos(c->fov*.5)/nt_table_sin(c->fov*.5) :
        cy*nt_series_cos(c->fov*PI/360)/nt_series_sin(c->fov*PI/360);
    const double d[3] = {world[0]-c->position[0],world[1]-c->position[1],world[2]-c->position[2]};
    const double z = dot(d,forward);
    if (z < c->near || z > c->far) return false;
    const double f = c->orthographic ? scene->size.columns*2/c->span : focal/z;
    out[0] = cx+dot(d,right)*f;
    out[1] = cy-dot(d,up)*f;
    out[2] = z;
    return true;
}

bool scene_anchor(const Scene *scene, double out[2])
{
    double p[3];
    if (!scene_project(scene,TRIG_TABLE,scene->emitter,p)) return false;
    out[0] = p[0]*.5;
    out[1] = p[1]*.25;
    return true;
}

/* The ink wheel. The original computed it with a Q20 fixed-point OKLCH
 * converter (window_palette_kernel.inc), whose bytes the SDK's floating
 * conversion misses by one unit on 99 hues; the table holds those bytes.
 * The seam: with WHEEL_SDK the same wheel comes from nt_color_to_rgba, so
 * an SDK conversion that reproduces the fixed-point rounding replaces the
 * table without touching any painter. */
static NtRgba wheel_colors[360];
static bool wheel_ready;
WheelSource wheel_source = WHEEL_TABLE;

static void build_wheel(void)
{
    for (int h = 0; h < 360; ++h) {
        if (wheel_source == WHEEL_SDK) {
            const NtColor c = {.space = NT_COLOR_OKLCH, .channel = {.83, .1, h, 0}, .alpha = 1};
            NtRgba out = rgb(ink_wheel[h]);
            if (nt_color_to_rgba(c, NT_GAMUT_REDUCE_CHROMA, &out) == NT_RESULT_OK) out.alpha = 255;
            wheel_colors[h] = out;
        } else wheel_colors[h] = rgb(ink_wheel[h]);
    }
    wheel_ready = true;
}

NtPaletteView ink_palette(void)
{
    if (!wheel_ready) build_wheel();
    return (NtPaletteView){.colors=wheel_colors,.count=360};
}

NtRgba ink_at(double hue)
{
    if (!wheel_ready) build_wheel();
    int h = (int)floor(hue+.5)%360;
    if (h < 0) h += 360;
    return wheel_colors[h];
}

NtResult tile_create(NtCellLayer **out)
{
    return nt_cell_layer_create(NULL,(NtCellSize){TILE_COLUMNS,TILE_ROWS},out);
}

NtResult tile_composite(NtCellLayer *screen, const NtCellLayer *tile, double x, double y, double weight)
{
    NtCellCompositeOptions options = nt_cell_composite_options_default();
    options.origin_x = x;
    options.origin_y = y;
    options.pivot = (NtCellPoint){TILE_COLUMNS/2,TILE_ROWS/2};
    options.foreground_weight = .95*weight;
    options.background_weight = .7*weight;
    return nt_cell_layer_composite(screen,tile,&options);
}

NtParticleEmitterOptions event_emitter(uint32_t count, double start_ms, double life_ms,
                                       const NtParticleProgram *program)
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

NtCellRect cells_between(double left, double right, double top, double bottom)
{
    const double columns = ceil(right)-left, rows = ceil(bottom)-top;
    return (NtCellRect){{(int32_t)left,(int32_t)top},
                        {columns > 0 ? (uint32_t)columns : 0,rows > 0 ? (uint32_t)rows : 0}};
}

/* The study camera as a layer view: table-sine basis, the vertical focal
 * length over the scene viewport, centred on its sample grid. */
NtLayerCamera scene_layer_view(const Scene *scene)
{
    const Camera *c = &scene->camera;
    const double cy = nt_table_cos(c->yaw), sy = nt_table_sin(c->yaw), cp = nt_table_cos(c->pitch);
    const double sp = nt_table_sin(c->pitch), cr = nt_table_cos(c->roll), sr = nt_table_sin(c->roll);
    const NtVec3 a = {cy,0,sy}, b = {-sy*sp,cp,cy*sp};
    return (NtLayerCamera){.position={c->position[0],c->position[1],c->position[2]},
        .right={a.x*cr+b.x*sr,a.y*cr+b.y*sr,a.z*cr+b.z*sr},.up={b.x*cr+a.x*-sr,b.y*cr+a.y*-sr,b.z*cr+a.z*-sr},
        .forward={sy*cp,sp,-cy*cp},.center={scene->size.columns,scene->viewport_rows*2},
        .focal=scene->viewport_rows*2*nt_table_cos(c->fov*.5)/nt_table_sin(c->fov*.5),
        .scale=c->span > 0 ? scene->size.columns*2/c->span : 0,.orthographic=c->orthographic,.near_plane=c->near,.far_plane=c->far};
}

