/* Electrical arcs: a tree of points grows from its root at a leader speed,
 * every branch starting when the leader reaches its parent, holds, then
 * fades, optionally repeating. Each straight segment is redrawn 30 times a
 * second as twelve jittered steps across its direction, and the whole arc
 * flickers on the same clock. Drawn as layer raster lines. */
#include "weather_internal.h"

static double unit(uint32_t seed, uint32_t index, uint32_t salt)
{
    return (nt_hash32(seed^(index*0x9e3779b9u)^(salt*0x85ebca6bu)) >> 8)/16777216.0;
}

static NtVec3 sub(NtVec3 a, NtVec3 b) { return (NtVec3){a.x-b.x,a.y-b.y,a.z-b.z}; }
static NtVec3 add(NtVec3 a, NtVec3 b) { return (NtVec3){a.x+b.x,a.y+b.y,a.z+b.z}; }
static NtVec3 scale(NtVec3 a, double s) { return (NtVec3){a.x*s,a.y*s,a.z*s}; }
static double dot(NtVec3 a, NtVec3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
static NtVec3 cross(NtVec3 a, NtVec3 b) { return (NtVec3){a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
static NtVec3 normal(NtVec3 v)
{
    const double l = nt_newton_sqrt(dot(v,v));
    return l > 1e-12 ? scale(v,1/l) : (NtVec3){0,1,0};
}
static NtVec3 at(const NtWeatherArc *a, int i) { return a->points[i].position; }

static bool finite(double v) { return v >= -1e300 && v <= 1e300; }

static bool arc_valid(const NtWeatherArc *a)
{
    if (a->count > 32 || !(a->speed > 0 && a->speed <= 1e12) || !(a->jitter >= 0 && a->jitter <= 1e6) ||
        !(a->alpha >= 0 && a->alpha <= 1) || !(a->flicker >= 0 && a->flicker <= 1) || a->delay_us < 0 || a->hold_us < 0 ||
        a->fade_us < 0 || a->period_us < 0)
        return false;
    for (uint32_t i = 0; i < a->count; ++i) {
        const NtVec3 p = a->points[i].position;
        if (!finite(p.x) || !finite(p.y) || !finite(p.z)) return false;
        if (!i) continue;
        const int parent = a->points[i].parent;
        if (parent < 0 || parent >= (int)i) return false;
        const NtVec3 d = sub(p,a->points[parent].position);
        if (!(dot(d,d) >= 1e-16)) return false;
    }
    return true;
}

NtResult nt_weather_arc_draw(const NtWeatherView *v, const NtWeatherArc *a, NtLayerRaster *raster)
{
    NtLayerCamera view;
    if (!a || !raster || nt_weather_view_camera(v,&view) || !arc_valid(a)) return NT_RESULT_INVALID_ARGUMENT;
    double distance[32] = {0}, maximum = 0;
    for (uint32_t i = 1; i < a->count; ++i) {
        const NtVec3 d = sub(at(a,(int)i),at(a,a->points[i].parent));
        distance[i] = distance[a->points[i].parent]+nt_newton_sqrt(dot(d,d));
        if (distance[i] > maximum) maximum = distance[i];
    }
    uint64_t age = v->now > a->start_us ? (uint64_t)(v->now - a->start_us) : 0;
    if (a->period_us) age %= (uint64_t)a->period_us;
    if (age < (uint64_t)a->delay_us) return NT_RESULT_OK;
    const double time = (age-(uint64_t)a->delay_us)/1000000.0, leader_time = maximum/a->speed;
    const double hold = a->hold_us/1000000.0, fade = a->fade_us/1000000.0;
    int phase = time < leader_time ? 1 : time < leader_time+hold ? 2 : fade && time < leader_time+hold+fade ? 3 : 4;
    if (phase == 4) return NT_RESULT_OK;
    const uint32_t seed = a->seed, epoch = (uint32_t)(v->now/33333);
    double opacity = a->alpha*(phase == 3 ? weather_clamp((leader_time+hold+fade-time)/fade,0,1) : 1);
    opacity *= 1-a->flicker*unit(seed,epoch,0);
    if (opacity <= 0) return NT_RESULT_OK;
    const NtLayerInk ink = {.color=a->color,.alpha=opacity,.tag={.owner=0x70000000u|a->id,.role=NT_LAYER_DETAIL,.priority=2,.sampling=NT_SAMPLE_BRAILLE}};
    const double leader = time*a->speed;
    for (uint32_t i = 1; i < a->count; ++i) {
        const int parent = a->points[i].parent;
        const double length = distance[i]-distance[parent], fraction = weather_clamp((leader-distance[parent])/length,0,1);
        if (fraction <= 0) continue;
        const NtVec3 from = at(a,parent), to = add(from,scale(sub(at(a,(int)i),from),fraction));
        if (!a->jitter) {
            const NtResult r = nt_layer_raster_line(raster,&view,from,to,ink);
            if (r != NT_RESULT_OK) return r;
            continue;
        }
        const NtVec3 direction = normal(sub(to,from));
        const NtVec3 reference = fabs(direction.y) > .9 ? (NtVec3){0,0,1} : (NtVec3){0,1,0};
        const NtVec3 u = normal(cross(direction,reference)), w = normal(cross(direction,u));
        NtVec3 last = from;
        for (int point = 1; point <= 12; ++point) {
            const double step = point/12.0;
            NtVec3 next = add(from,scale(sub(to,from),step));
            if (point < 12) {
                const uint32_t key = i*32+(uint32_t)point;
                const double envelope = nt_table_sin(step*180)*a->jitter;
                next = add(next,add(scale(u,(unit(seed,key,epoch)*2-1)*envelope),
                                    scale(w,(unit(seed,key,epoch+1)*2-1)*envelope)));
            }
            const NtResult r = nt_layer_raster_line(raster,&view,last,next,ink);
            if (r != NT_RESULT_OK) return r;
            last = next;
        }
    }
    return NT_RESULT_OK;
}
