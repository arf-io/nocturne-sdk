/* Electrical arcs: a tree of points grows from its root at a leader speed,
 * every branch starting when the leader reaches its parent, holds, then
 * fades, optionally repeating. Each straight segment is redrawn 30 times a
 * second as twelve jittered steps across its direction, and the whole arc
 * flickers on the same clock. Drawn as layer-raster lines among the stars. */
#include "scene.h"

#include <stdio.h>

typedef struct ArcScene { const char *name; uint32_t count; ElectricalArc arcs[3]; } ArcScene;

/* Each arc in material 2 (0x71c2bc). */
static const ArcScene scenes[] = {
    {"electrical/fork", 1, {{1, 5, {{{0,14,0},-1}, {{4,10,2},0}, {{8,7,0},1}, {{3,6,5},1}, {{11,3,1},2}},
                             20, .4, .8, .15, 0, 300000, 400000, 0, 0, 0x71c2bc, 0}}},
    {"electrical/ladder", 1, {{3, 6, {{{-12,4,0},-1}, {{-8,6,2},0}, {{-4,5,-1},1}, {{0,8,1},2}, {{4,6,-2},3},
                                      {{8,9,0},4}}, 40, .15, .9, .3, 200000, 100000, 150000, 1500000, 0, 0x71c2bc, 0}}},
    {"electrical/pair", 2, {{1, 3, {{{-6,12,0},-1}, {{-2,4,3},0}, {{-9,5,-2},0}}, 25, .8, .7, .5, 0, 600000, 300000, 0, 0, 0x71c2bc, 0},
                            {2, 4, {{{6,2,0},-1}, {{7,9,1},0}, {{3,13,-1},1}, {{10,12,2},1}}, 12, .25, .85, .1,
                             500000, 250000, 250000, 0, 0, 0x71c2bc, 0}}},
    {"electrical/straight", 1, {{4, 4, {{{-10,10,0},-1}, {{0,12,0},0}, {{10,10,0},1}, {{0,3,0},1}},
                                 15, 0, .9, .4, 0, 400000, 300000, 0, 99, 0x71c2bc, 0}}},
    {"electrical/seeded", 1, {{5, 5, {{{0,15,-2},-1}, {{-5,9,0},0}, {{5,9,0},0}, {{-8,3,2},1}, {{8,3,2},2}},
                               18, .6, .8, .2, 0, 500000, 300000, 0, 4242, 0x71c2bc, 0}}},
};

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
static NtVec3 at(const ElectricalArc *a, int i) { return (NtVec3){a->points[i].position[0],a->points[i].position[1],a->points[i].position[2]}; }

NtResult electrical_arc_draw(const Scene *scene, const NtLayerCamera *view, const ElectricalArc *a)
{
    double distance[32] = {0}, maximum = 0;
    for (uint32_t i = 1; i < a->count; ++i) {
        const NtVec3 d = sub(at(a,(int)i),at(a,a->points[i].parent));
        distance[i] = distance[a->points[i].parent]+nt_newton_sqrt(dot(d,d));
        if (distance[i] > maximum) maximum = distance[i];
    }
    uint64_t age = scene->now > a->start_us ? scene->now - a->start_us : 0;
    if (a->period_us) age %= a->period_us;
    if (age < a->delay_us) return NT_RESULT_OK;
    const double time = (age-a->delay_us)/1000000.0, leader_time = maximum/a->speed;
    const double hold = a->hold_us/1000000.0, fade = a->fade_us/1000000.0;
    int phase = time < leader_time ? 1 : time < leader_time+hold ? 2 : fade && time < leader_time+hold+fade ? 3 : 4;
    if (phase == 4) return NT_RESULT_OK;
    const uint32_t seed = a->seed, epoch = (uint32_t)(scene->now/33333);
    double opacity = a->alpha*(phase == 3 ? clamp((leader_time+hold+fade-time)/fade,0,1) : 1);
    opacity *= 1-a->flicker*unit(seed,epoch,0);
    if (opacity <= 0) return NT_RESULT_OK;
    const NtLayerInk ink = {.color=rgb(a->color),.alpha=opacity,.tag={.owner=0x70000000u|a->id,.role=NT_LAYER_DETAIL,.priority=2,.sampling=NT_SAMPLE_BRAILLE}};
    const double leader = time*a->speed;
    for (uint32_t i = 1; i < a->count; ++i) {
        const int parent = a->points[i].parent;
        const double length = distance[i]-distance[parent], fraction = clamp((leader-distance[parent])/length,0,1);
        if (fraction <= 0) continue;
        const NtVec3 from = at(a,parent), to = add(from,scale(sub(at(a,(int)i),from),fraction));
        if (!a->jitter) {
            const NtResult r = nt_layer_raster_line(scene->raster,view,from,to,ink);
            if (r != NT_RESULT_OK) return r;
            continue;
        }
        const NtVec3 direction = normal(sub(to,from));
        const NtVec3 reference = fabs(direction.y) > .9 ? (NtVec3){0,0,1} : (NtVec3){0,1,0};
        const NtVec3 u = normal(cross(direction,reference)), v = normal(cross(direction,u));
        NtVec3 last = from;
        for (int point = 1; point <= 12; ++point) {
            const double step = point/12.0;
            NtVec3 next = add(from,scale(sub(to,from),step));
            if (point < 12) {
                const uint32_t key = i*32+(uint32_t)point;
                const double envelope = nt_table_sin(step*180)*a->jitter;
                next = add(next,add(scale(u,(unit(seed,key,epoch)*2-1)*envelope),
                                    scale(v,(unit(seed,key,epoch+1)*2-1)*envelope)));
            }
            const NtResult r = nt_layer_raster_line(scene->raster,view,last,next,ink);
            if (r != NT_RESULT_OK) return r;
            last = next;
        }
    }
    return NT_RESULT_OK;
}

NtResult electrical_samples(const Scene *scene, int profile)
{
    const ArcScene *s = &scenes[profile];
    const NtLayerCamera view = scene_layer_view(scene);
    for (uint32_t k = 0; k < s->count; ++k) {
        ElectricalArc a = s->arcs[k];
        if (!a.seed) a.seed = nt_hash32(scene->scene_seed^a.id);
        const NtResult r = electrical_arc_draw(scene,&view,&a);
        if (r != NT_RESULT_OK) return r;
    }
    return NT_RESULT_OK;
}

/* The scene's arcs as the original engine's commands, for the parity tool. */
void electrical_commands(int profile, FILE *out)
{
    const ArcScene *s = &scenes[profile];
    for (uint32_t k = 0; k < s->count; ++k) {
        const ElectricalArc *a = &s->arcs[k];
        fprintf(out,"{\"op\":\"electrical-arc\",\"id\":%u,",a->id);
        if (a->seed) fprintf(out,"\"seed\":%u,",a->seed);
        fprintf(out,"\"speed\":%.17g,\"jitter\":%.17g,\"alpha\":%.17g,"
                "\"flicker\":%.17g,\"delayMs\":%.17g,\"holdMs\":%.17g,\"fadeMs\":%.17g,\"repeatMs\":%.17g,\"points\":[",
                a->speed,a->jitter,a->alpha,a->flicker,a->delay_us/1000.0,a->hold_us/1000.0,a->fade_us/1000.0,
                a->period_us/1000.0);
        for (uint32_t i = 0; i < a->count; ++i)
            fprintf(out,"%s{\"position\":[%.17g,%.17g,%.17g],\"parent\":%d}",i ? "," : "",a->points[i].position[0],
                    a->points[i].position[1],a->points[i].position[2],a->points[i].parent);
        fputs("]}\n",out);
    }
}
