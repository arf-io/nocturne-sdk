/* The simulation view: two views in one tree, redefinition by id, timed
 * redefinition, catch-up, captures and the scene vocabulary. */
#include <nocturne/component.h>
#include <nocturne/json.h>
#include <nocturne/layout.h>
#include <nocturne/scene.h>
#include <nocturne/scene_simulation.h>
#include <nocturne/scene_spatial.h>
#include <nocturne/simulation_view.h>

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"simulation view consumer line %d: %s\n",__LINE__,#condition); \
    exit(EXIT_FAILURE); \
} } while (0)
#define OK(call) CHECK((call) == NT_RESULT_OK)

static NtRgba water_ink(void) { return (NtRgba){23,103,134,255}; }
static const NtRgba water = {23,103,134,255}, stone = {154,140,115,255}, gold = {245,182,66,255}, ink = {113,194,188,255};

typedef struct Scene {
    NtSimTriangle triangles[64];
    NtSimSurface surfaces[2];
    NtAngularWave waves[2];
    NtSimBody bodies[2];
    NtSimEmitter emitters[3];
    uint32_t colliders[1];
    NtSimFlow flow;
    NtFlowStage stage;
    NtSimRate rates[2];
    NtSimSink sink;
    NtSimulationOptions o;
} Scene;

/* A wave pond (surface 1) with a floating sphere and rain on it, leaves
 * settling on a tilted collector (surface 2), and the floor. */
static void pond(Scene *s, bool second_body)
{
    memset(s,0,sizeof(*s));
    size_t n = 0;
    for (int z = 0; z < 4; ++z)
        for (int x = 0; x < 4; ++x) {
            const NtVec3 a = {-4+x*2,0,-4+z*2}, b = {a.x+2,0,a.z}, c = {a.x,0,a.z+2}, d = {b.x,0,c.z};
            s->triangles[n++] = (NtSimTriangle){.vertices={a,c,b},.color=water,.alpha=1,.surface=1};
            s->triangles[n++] = (NtSimTriangle){.vertices={b,c,d},.color=water,.alpha=1,.surface=1};
        }
    s->triangles[n++] = (NtSimTriangle){.vertices={{5,0,-3},{9,2,-3},{9,2,3}},.color=stone,.alpha=.8,.surface=2};
    s->triangles[n++] = (NtSimTriangle){.vertices={{5,0,-3},{9,2,3},{5,0,3}},.color=stone,.alpha=.8,.surface=2};
    s->waves[0] = (NtAngularWave){.amplitude=.2,.kx=.5,.kz=.2,.omega=1.3};
    s->waves[1] = (NtAngularWave){.amplitude=.1,.kx=-.3,.kz=.6,.omega=.8,.phase=1};
    s->surfaces[0] = (NtSimSurface){.id=1,.response={.wetness_gain=.01,.evaporation=.04},.darkening=.35,.restitution=.15,
                                    .friction=.15,.waves=s->waves,.wave_count=2,.foam=true,
                                    .foam_options={.source_rate=.6,.curvature_threshold=.01,.decay=.5,.impact_gain=.08},
                                    .foam_color={226,242,239,255},.flow=1,.reference_flux=2};
    s->surfaces[1] = (NtSimSurface){.id=2,.restitution=.25,.friction=.4,.settle_speed=.6,
                                    .deposits={.max_individual=4,.max_tiles=4,.overflow=NT_DEPOSIT_MERGE_TO_TILE}};
    s->bodies[0] = (NtSimBody){.id=1,.surface=1,.sphere={.radius=.5,.mass=260,.drag=3},.position={-1,0,0},.color=gold};
    s->bodies[1] = (NtSimBody){.id=2,.surface=1,.sphere={.radius=.4,.mass=130,.drag=3},.position={1.5,0,1},.color=ink};
    s->colliders[0] = 1;
    s->emitters[0] = (NtSimEmitter){.id=1,.seed=11,.count=60,.running_us=2000000,.life_min_us=1000000,.life_max_us=1000000,
                                    .position={0,3,0},.extent={6,0,6},.velocity={0,-8,0},.gravity={0,-9.81,0},.size_min=.05,
                                    .size_max=.08,.collision=true,.wets=true,.colliders=s->colliders,.collider_count=1,
                                    .contact=NT_SIM_CONTACT_SPLASH,.alpha=1,.trail_us=60000,.color=ink,.sampling=NT_SAMPLE_BRAILLE};
    static const uint32_t collector[1] = {2};
    s->emitters[1] = (NtSimEmitter){.id=2,.seed=12,.count=20,.running_us=2000000,.life_min_us=4000000,.life_max_us=4000000,
                                    .position={7,6,0},.extent={3,0,4},.velocity={0,-6,0},.gravity={0,-2,0},.size_min=.3,
                                    .size_max=.5,.collision=true,.deposit=true,.colliders=collector,.collider_count=1,
                                    .contact=NT_SIM_CONTACT_REST,.motion=NT_SIM_FLUTTER,.flutter_hz=1.4,.flutter=.5,.alpha=.95,
                                    .color=gold,.sampling=NT_SAMPLE_BRAILLE};
    s->emitters[2] = (NtSimEmitter){.id=3,.seed=13,.rate=20,.running_us=3000000,.life_min_us=2000000,.life_max_us=2000000,
                                    .shape=NT_SIM_SHAPE_ELLIPSOID,.position={-6,4,-4},.extent={2,1,2},.velocity={0,-3,0},
                                    .gravity={0,-6,0},.size_min=.2,.size_max=.3,.collision=true,.floor=true,.deposit=true,
                                    .contact=NT_SIM_CONTACT_REST,.alpha=1,.color=stone,.sampling=NT_SAMPLE_HALF_BLOCK};
    s->stage = (NtFlowStage){.transit_us=200000,.residence_us=400000};
    s->rates[0] = (NtSimRate){0,1};
    s->rates[1] = (NtSimRate){1000000,3};
    s->flow = (NtSimFlow){.id=1,.stages=&s->stage,.stage_count=1,.rates=s->rates,.rate_count=2,.method=NT_FLOW_STEP_EXPONENTIAL};
    s->o = (NtSimulationOptions){.background={8,19,34,255},.sampling=NT_SAMPLE_BRAILLE,.mesh_sampling=NT_SAMPLE_HALF_BLOCK,
        .camera={.position={0,10,16},.pitch=-30,.fov=60},
        .floor={.enabled=true,.visible=true,.restitution=.18,.friction=.65,.settle_speed=.6,.cell_size=3,.alpha=.15,
                .deposits={.max_individual=8,.max_tiles=8,.overflow=NT_DEPOSIT_MERGE_TO_TILE},.sampling=NT_SAMPLE_HALF_BLOCK,
                .line_color={84,123,119,255},.matte_color={55,66,56,255}},
        .triangles=s->triangles,.triangle_count=n,.surfaces=s->surfaces,.surface_count=2,.flows=&s->flow,.flow_count=1,
        .bodies=s->bodies,.body_count=second_body ? 2 : 1,.emitters=s->emitters,.emitter_count=3};
}

/* A second, different scene: a basin filling through a late sink. */
static void basin(Scene *s)
{
    pond(s,false);
    s->o.triangle_count = 2;
    s->triangles[0] = (NtSimTriangle){.vertices={{-4,0,-3},{-4,0,3},{4,0,-3}},.color=stone,.alpha=1,.surface=1};
    s->triangles[1] = (NtSimTriangle){.vertices={{4,0,-3},{-4,0,3},{4,0,3}},.color=stone,.alpha=1,.surface=1};
    s->surfaces[0] = (NtSimSurface){.id=1,.darkening=.6};
    s->o.surface_count = 1;
    s->o.body_count = 0;
    s->o.emitter_count = 0;
    s->sink = (NtSimSink){.surface=1,.flow=1,.fraction=.8,.capacity=3,.evaporation_us=1500000,.created_us=500000};
    s->o.sinks = &s->sink;
    s->o.sink_count = 1;
    s->o.camera = (NtSimCamera){.position={0,8,8},.pitch=-45,.span=12,.orthographic=true};
    s->o.background = (NtRgba){16,24,32,255};
}

static const NtMountOptions plain = {.enabled=true};

static NtBoxItem fixed(uint32_t w, uint32_t h)
{
    return (NtBoxItem){.columns={.min=w,.max=w,.bounded=true},.rows={.min=h,.max=h,.bounded=true}};
}

/* Frame cells as text, region by region. */
static void cells_of(const NtFrame *frame, NtCellRect area, char *out, size_t capacity)
{
    size_t n = 0;
    out[0] = 0;
    for (int32_t y = 0; y < (int32_t)area.size.rows; ++y)
        for (int32_t x = 0; x < (int32_t)area.size.columns; ++x) {
            NtCellView cell;
            OK(nt_frame_cell(frame,(NtCellPoint){area.origin.x+x,area.origin.y+y},&cell));
            n += (size_t)snprintf(out+n,capacity-n,"%.*s%02x%02x%02x%02x%02x%02x|",(int)cell.glyph.count,cell.glyph.data,
                                  cell.style.foreground.red,cell.style.foreground.green,cell.style.foreground.blue,
                                  cell.style.background.red,cell.style.background.green,cell.style.background.blue);
            CHECK(n < capacity);
        }
}

static void render_alone(const NtSimulationOptions *o, NtTimeUs now, char *out, size_t capacity)
{
    NtTree *tree;
    NtNodeId node;
    OK(nt_tree_create(NULL,&tree));
    OK(nt_simulation_view_mount(tree,(NtNodeId){0},plain,&(NtSimulationViewOptions){.simulation=*o},&node));
    OK(nt_tree_tick(tree,now,NT_MOTION_FULL));
    OK(nt_tree_publish(tree,(NtCellSize){40,16}));
    cells_of(nt_tree_frame(tree),(NtCellRect){{0,0},{40,16}},out,capacity);
    nt_tree_destroy(tree);
}

enum { TEXT = 40*16*40 };

/* Two different simulations side by side in one tree, each region equal to
 * that simulation drawn alone; ticking the tree in pieces equals one tick. */
static void two_views(void)
{
    static Scene a, b;
    pond(&a,true);
    basin(&b);
    static char alone_a[TEXT], alone_b[TEXT], left[TEXT], right[TEXT];
    render_alone(&a.o,2500000,alone_a,TEXT);
    render_alone(&b.o,2500000,alone_b,TEXT);
    CHECK(strcmp(alone_a,alone_b));
    for (int pieces = 1; pieces <= 2; ++pieces) {
        NtTree *tree;
        NtNodeId row, va, vb, slot_a, slot_b;
        OK(nt_tree_create(NULL,&tree));
        OK(nt_box_layout_mount(tree,(NtNodeId){0},plain,&(NtBoxLayout){.kind=NT_BOX_LAYOUT_ROW,.fallback=fixed(40,16)},&row));
        OK(nt_box_layout_mount(tree,row,plain,&(NtBoxLayout){.kind=NT_BOX_LAYOUT_STACK,.fallback=fixed(40,16)},&slot_a));
        OK(nt_box_layout_mount(tree,row,plain,&(NtBoxLayout){.kind=NT_BOX_LAYOUT_STACK,.fallback=fixed(40,16)},&slot_b));
        OK(nt_simulation_view_mount(tree,slot_a,plain,&(NtSimulationViewOptions){.simulation=a.o},&va));
        OK(nt_simulation_view_mount(tree,slot_b,plain,&(NtSimulationViewOptions){.simulation=b.o},&vb));
        if (pieces == 2)
            for (NtTimeUs t = 0; t < 2500000; t += 370000) {
                OK(nt_tree_tick(tree,t,NT_MOTION_FULL));
                OK(nt_tree_publish(tree,(NtCellSize){80,16}));
            }
        OK(nt_tree_tick(tree,2500000,NT_MOTION_FULL));
        OK(nt_tree_publish(tree,(NtCellSize){80,16}));
        cells_of(nt_tree_frame(tree),(NtCellRect){{0,0},{40,16}},left,TEXT);
        cells_of(nt_tree_frame(tree),(NtCellRect){{40,0},{40,16}},right,TEXT);
        CHECK(!strcmp(left,alone_a));
        CHECK(!strcmp(right,alone_b));
        NtSimulation *sa, *sb;
        OK(nt_simulation_view_get(tree,va,&sa));
        OK(nt_simulation_view_get(tree,vb,&sb));
        CHECK(sa != sb);
        uint64_t step;
        NtTimeUs at;
        OK(nt_simulation_clock(sa,&step,&at));
        CHECK(step == 300 && at == 2500000);
        size_t count;
        OK(nt_simulation_particles(sb,NULL,0,&count));
        CHECK(count == 0);
        OK(nt_simulation_particles(sa,NULL,0,&count));
        CHECK(count > 0);
        nt_tree_destroy(tree);
    }
}

static void *capture(const NtSimulation *s, size_t *size)
{
    OK(nt_simulation_capture(s,NULL,0,size));
    void *bytes = malloc(*size);
    CHECK(bytes);
    OK(nt_simulation_capture(s,bytes,*size,size));
    return bytes;
}

static bool same_state(const NtSimulation *x, const NtSimulation *y)
{
    size_t a, b;
    void *p = capture(x,&a), *q = capture(y,&b);
    const bool same = a == b && !memcmp(p,q,a);
    free(p);
    free(q);
    return same;
}

/* Steps that find nothing to do are passed over: a simulation that waits for
 * a late emitter, a redefinition and its deposits' end is the same whether it
 * is walked or jumps, and a jump over years ends. */
static void quiet_stretches(void)
{
    const NtTimeUs second = 1000000, year = (NtTimeUs)365*86400*second;
    static Scene s, later;
    pond(&s,false);
    s.surfaces[0].foam = false;
    s.o.body_count = 0;
    s.o.floor.deposits.retention_us = 9*second;
    s.o.floor.evaporation = .2;
    s.emitters[0].cycles = 3;
    s.emitters[0].gap_us = 11*second;
    s.emitters[0].ending = NT_SIM_ENDING_DISSOLVE;
    s.emitters[1].start_us = 55*second;
    s.emitters[1].ending = NT_SIM_ENDING_SETTLE;
    s.emitters[2].stop_us = 70*second;
    later = s;
    later.o.emitters = later.emitters;
    later.o.surfaces = later.surfaces;
    later.o.floor.restitution = .4;
    later.emitters[2].start_us = 100*second;
    later.emitters[2].stop_us = 0;
    NtSimulation *walked, *jumped;
    OK(nt_simulation_create(NULL,&s.o,&walked));
    OK(nt_simulation_create(NULL,&s.o,&jumped));
    OK(nt_simulation_set_at(walked,&later.o,90*second+1234));
    OK(nt_simulation_set_at(jumped,&later.o,90*second+1234));
    static const unsigned stops[] = {2,8,19,33,54,56,64,89,91,99,104,300};
    NtTimeUs now = 0;
    for (size_t k = 0; k < sizeof stops/sizeof *stops; ++k) {
        const NtTimeUs to = stops[k]*second+k*777;
        for (; now < to; now = now+100000 < to ? now+100000 : to) OK(nt_simulation_advance(walked,now));
        OK(nt_simulation_advance(walked,to));
        OK(nt_simulation_advance(jumped,to));
        CHECK(same_state(walked,jumped));
    }
    uint64_t step;
    NtTimeUs at;
    OK(nt_simulation_advance(jumped,400*86400*second));
    OK(nt_simulation_advance(jumped,10*year));
    OK(nt_simulation_clock(jumped,&step,&at));
    CHECK(step == 10*year/second*120 && at == 10*year);
    nt_simulation_destroy(walked);
    nt_simulation_destroy(jumped);
}

/* Redefinition keeps what persists by id; a timed one lands at its step. */
static void redefinition(void)
{
    static Scene one, two;
    pond(&one,false);
    pond(&two,true);
    NtSimulation *a, *b, *c;
    OK(nt_simulation_create(NULL,&one.o,&a));
    OK(nt_simulation_create(NULL,&one.o,&b));
    OK(nt_simulation_create(NULL,&one.o,&c));
    /* One advance equals many small ones. */
    OK(nt_simulation_advance(a,1000000));
    for (NtTimeUs t = 0; t <= 1000000; t += 7919) OK(nt_simulation_advance(b,t));
    OK(nt_simulation_advance(b,1000000));
    CHECK(same_state(a,b));
    /* Adding a body at 1.4 s: set now at 1.4 s, or ahead of time with set_at. */
    OK(nt_simulation_advance(a,1400000));
    NtFloatSphere before, after, never;
    OK(nt_simulation_body_state(a,1,&before));
    OK(nt_simulation_set(a,&two.o));
    OK(nt_simulation_body_state(a,1,&after));
    CHECK(!memcmp(&before,&after,sizeof(before)));
    OK(nt_simulation_body_state(a,2,&after));
    CHECK(after.position.x == 1.5 && after.velocity.y == 0);
    OK(nt_simulation_set_at(b,&two.o,1400000));
    CHECK(nt_simulation_body_state(b,2,&after) == NT_RESULT_OUT_OF_RANGE);
    OK(nt_simulation_advance(b,1400000));
    CHECK(nt_simulation_body_state(b,2,&after) == NT_RESULT_OK);
    OK(nt_simulation_advance(a,2200000));
    OK(nt_simulation_advance(b,2200000));
    CHECK(same_state(a,b));
    /* The first body and the weather never noticed the second. */
    OK(nt_simulation_advance(c,2200000));
    OK(nt_simulation_body_state(a,1,&after));
    OK(nt_simulation_body_state(c,1,&never));
    CHECK(!memcmp(&after,&never,sizeof(after)));
    size_t na, nc;
    static NtSimParticle pa[512], pc[512];
    OK(nt_simulation_particles(a,pa,512,&na));
    OK(nt_simulation_particles(c,pc,512,&nc));
    CHECK(na == nc && na > 0 && !memcmp(pa,pc,na*sizeof(*pa)));
    /* Removing the rain takes its particles and keeps the leaves'. */
    two.o.emitters = &two.emitters[1];
    two.o.emitter_count = 2;
    OK(nt_simulation_set(a,&two.o));
    OK(nt_simulation_particles(a,pa,512,&na));
    size_t leaves = 0;
    for (size_t i = 0; i < nc; ++i) leaves += pc[i].emitter != 1;
    CHECK(na == leaves);
    for (size_t i = 0; i < na; ++i) CHECK(pa[i].emitter != 1);
    /* Re-placing a body: other start, placed again. */
    two.bodies[1].position.x = -2;
    OK(nt_simulation_set(a,&two.o));
    OK(nt_simulation_body_state(a,2,&after));
    CHECK(after.position.x == -2);
    /* Invalid definitions change nothing. */
    two.bodies[1].id = 1;
    CHECK(nt_simulation_set(a,&two.o) == NT_RESULT_INVALID_ARGUMENT);
    OK(nt_simulation_body_state(a,2,&after));
    nt_simulation_destroy(a);
    nt_simulation_destroy(b);
    nt_simulation_destroy(c);
}

/* A capture restored into a fresh simulation continues identically; a
 * corrupted or mismatched one is refused and changes nothing. */
static void captures(void)
{
    static Scene s, other;
    pond(&s,true);
    basin(&other);
    NtSimulation *a, *b, *c;
    OK(nt_simulation_create(NULL,&s.o,&a));
    OK(nt_simulation_create(NULL,&s.o,&b));
    OK(nt_simulation_create(NULL,&other.o,&c));
    OK(nt_simulation_advance(a,1500000));
    size_t size;
    unsigned char *bytes = capture(a,&size);
    CHECK(nt_simulation_restore(c,bytes,size) == NT_RESULT_INVALID_ARGUMENT);
    bytes[size/2] ^= 1;
    CHECK(nt_simulation_restore(b,bytes,size) == NT_RESULT_INVALID_ARGUMENT);
    uint64_t step;
    NtTimeUs at;
    OK(nt_simulation_clock(b,&step,&at));
    CHECK(step == 0);
    bytes[size/2] ^= 1;
    OK(nt_simulation_restore(b,bytes,size));
    free(bytes);
    CHECK(same_state(a,b));
    OK(nt_simulation_advance(a,3500000));
    OK(nt_simulation_advance(b,3500000));
    CHECK(same_state(a,b));
    const NtDeposits *deposits = nt_simulation_deposits(a);
    size_t held, tiles, floor_held, floor_tiles;
    OK(nt_deposits_count(deposits,2,&held,&tiles));
    OK(nt_deposits_count(deposits,0,&floor_held,&floor_tiles));
    CHECK(held == 4 && tiles > 0 && floor_held > 0);
    NtLayerRaster *ra, *rb;
    OK(nt_layer_raster_create(NULL,&(NtLayerRasterOptions){.cells={40,16},.sampling=NT_SAMPLE_BRAILLE},&ra));
    OK(nt_layer_raster_create(NULL,&(NtLayerRasterOptions){.cells={40,16},.sampling=NT_SAMPLE_BRAILLE},&rb));
    OK(nt_simulation_draw(a,ra,3500000));
    OK(nt_simulation_draw(b,rb,3500000));
    for (int32_t y = 0; y < 16; ++y)
        for (int32_t x = 0; x < 40; ++x) {
            NtSampledCell p, q;
            OK(nt_layer_raster_cell(ra,(NtCellPoint){x,y},&p));
            OK(nt_layer_raster_cell(rb,(NtCellPoint){x,y},&q));
            CHECK(p.glyph_size == q.glyph_size && !memcmp(p.glyph,q.glyph,p.glyph_size) &&
                  !memcmp(&p.style,&q.style,sizeof(p.style)));
        }
    nt_layer_raster_destroy(ra);
    nt_layer_raster_destroy(rb);
    /* The late sink counts from its creation. */
    double sink[3];
    OK(nt_simulation_advance(c,400000));
    OK(nt_simulation_sink_state(c,1,400000,sink));
    CHECK(sink[0] == 0 && sink[1] == 0);
    OK(nt_simulation_sink_state(c,1,2000000,sink));
    CHECK(sink[0] > 0 && sink[1] > 0 && sink[1] < sink[0]);
    nt_simulation_destroy(a);
    nt_simulation_destroy(b);
    nt_simulation_destroy(c);
}



/* The particle program stays a formula: hooks run after the stock one. */
static NtResult push(void *user, const NtSimEmitter *emitter, NtParticleState *state, bool *alive)
{
    (void)emitter; (void)alive;
    ++*(int *)user;
    state->velocity[0] += .5;
    return NT_RESULT_OK;
}
static NtResult bigger(void *user, const NtSimEmitter *emitter, NtParticleState *state)
{
    (void)user; (void)emitter;
    state->size *= 2;
    return NT_RESULT_OK;
}

static void programs(void)
{
    static Scene plain_scene, hooked;
    pond(&plain_scene,false);
    pond(&hooked,false);
    int moves = 0;
    hooked.emitters[1].moved = push;
    hooked.emitters[1].spawned = bigger;
    hooked.emitters[1].user = &moves;
    NtSimulation *a, *b;
    OK(nt_simulation_create(NULL,&plain_scene.o,&a));
    OK(nt_simulation_create(NULL,&hooked.o,&b));
    /* Before any leaf can reach its collector. */
    OK(nt_simulation_advance(a,300000));
    OK(nt_simulation_advance(b,300000));
    static NtSimParticle pa[512], pb[512];
    size_t na, nb, leaves = 0;
    OK(nt_simulation_particles(a,pa,512,&na));
    OK(nt_simulation_particles(b,pb,512,&nb));
    CHECK(na == nb && moves > 0);
    for (size_t i = 0; i < na; ++i) {
        CHECK(pa[i].id == pb[i].id);
        if (pa[i].emitter != 2) { CHECK(!memcmp(&pa[i],&pb[i],sizeof(pa[i]))); continue; }
        ++leaves;
        CHECK(pb[i].size == 2*pa[i].size && pb[i].velocity.x > pa[i].velocity.x);
    }
    CHECK(leaves > 0);
    nt_simulation_destroy(a);
    nt_simulation_destroy(b);
}

/* Redefinitions cannot rewrite what was already simulated. */
static void history(void)
{
    static Scene s;
    pond(&s,false);
    NtSimulation *sim;
    OK(nt_simulation_create(NULL,&s.o,&sim));
    OK(nt_simulation_advance(sim,1500000));
    s.rates[1].at_us = 900000;
    CHECK(nt_simulation_set(sim,&s.o) == NT_RESULT_OUT_OF_RANGE);
    CHECK(nt_simulation_set_at(sim,&s.o,2000000) == NT_RESULT_OUT_OF_RANGE);
    s.rates[1].at_us = 1000000;
    NtSimRate later[3] = {s.rates[0],s.rates[1],{2000000,.5}};
    s.flow.rates = later;
    s.flow.rate_count = 3;
    OK(nt_simulation_set(sim,&s.o));
    s.sink = (NtSimSink){.surface=1,.flow=1,.fraction=.5,.capacity=2,.created_us=500000};
    s.o.sinks = &s.sink;
    s.o.sink_count = 1;
    CHECK(nt_simulation_set(sim,&s.o) == NT_RESULT_OUT_OF_RANGE);
    s.sink.created_us = 1600000;
    OK(nt_simulation_set(sim,&s.o));
    OK(nt_simulation_advance(sim,2000000));
    s.sink.fraction = .4;
    CHECK(nt_simulation_set(sim,&s.o) == NT_RESULT_OUT_OF_RANGE);
    nt_simulation_destroy(sim);
}

/* A half-density cube hull dropped onto flat water settles half immersed,
 * turning toward rest, and its pose survives a capture. */
static void hulls(void)
{
    static const NtVec3 corners[8] = {{-.5,-.5,-.5},{.5,-.5,-.5},{.5,.5,-.5},{-.5,.5,-.5},{-.5,-.5,.5},{.5,-.5,.5},{.5,.5,.5},{-.5,.5,.5}};
    static const NtHullTriangle faces[12] = {{{0,2,1}},{{0,3,2}},{{4,5,6}},{{4,6,7}},{{0,1,5}},{{0,5,4}},
                                             {{3,7,6}},{{3,6,2}},{{0,4,7}},{{0,7,3}},{{1,2,6}},{{1,6,5}}};
    const NtSimHull cube = {.vertices=corners,.vertex_count=8,.triangles=faces,.triangle_count=12,.inertia={80,80,80},
                            .angular_velocity={0,.5,0}};
    const NtSimTriangle water[2] = {{.vertices={{-5,0,-5},{-5,0,5},{5,0,-5}},.color=water_ink(),.alpha=1,.surface=1},
                                    {.vertices={{5,0,-5},{-5,0,5},{5,0,5}},.color=water_ink(),.alpha=1,.surface=1}};
    const NtSimSurface pool = {.id=1};
    const NtSimBody body = {.id=1,.surface=1,.sphere={.mass=500,.drag=3},.position={0,1,0},.color=gold,.hull=&cube};
    const NtSimulationOptions o = {.triangles=water,.triangle_count=2,.surfaces=&pool,.surface_count=1,.bodies=&body,.body_count=1,
                                   .camera={.position={0,4,8},.pitch=-25}};
    NtSimulation *a, *b;
    /* A hull with no inertia on an axis cannot be stepped, so it is refused when made. */
    {
        NtSimHull still = cube;
        still.inertia.y = 0;
        NtSimBody stuck = body;
        stuck.hull = &still;
        NtSimulationOptions bad = o;
        bad.bodies = &stuck;
        CHECK(nt_simulation_create(NULL,&bad,&a) == NT_RESULT_INVALID_ARGUMENT);
    }
    OK(nt_simulation_create(NULL,&o,&a));
    OK(nt_simulation_create(NULL,&o,&b));
    OK(nt_simulation_advance(a,2000000));
    size_t size;
    void *bytes = capture(a,&size);
    OK(nt_simulation_restore(b,bytes,size));
    free(bytes);
    OK(nt_simulation_advance(a,6000000));
    OK(nt_simulation_advance(b,6000000));
    CHECK(same_state(a,b));
    NtFloatSphere state;
    OK(nt_simulation_body_state(a,1,&state));
    CHECK(state.immersion > .45 && state.immersion < .55);
    CHECK(state.position.y > -.1 && state.position.y < .1 && state.velocity.y > -.2 && state.velocity.y < .2);
    CHECK(state.buoyant_force > 0);
    NtLayerRaster *r;
    OK(nt_layer_raster_create(NULL,&(NtLayerRasterOptions){.cells={20,8}},&r));
    OK(nt_simulation_draw(a,r,6000000));
    bool found;
    double depth;
    NtLayerTag tag;
    OK(nt_layer_raster_nearest(r,(NtCellPoint){20,16},&found,&depth,&tag));
    CHECK(found && tag.owner == 0x41000001u);
    nt_layer_raster_destroy(r);
    nt_simulation_destroy(a);
    nt_simulation_destroy(b);
}

static NtResult run(NtScene *scene, const char *json)
{
    return nt_scene_command(scene,(NtByteView){json,strlen(json)});
}

/* A simulation-view element: rain (painted through an instance made per
 * realization) over a basin with a floating body, a flow with a sink
 * running from 0 and a spray; the flags drop or change parts. */
enum { DROP_RAIN = 1, DROP_BODY = 2, EXTRA_TRIANGLE = 4, DROP_SINK = 8, DROP_SPRAY = 16 };
static void element_json(char *out, size_t size, const char *id, const char *background, int seed, unsigned change)
{
    snprintf(out,size,
        "{\"op\":\"simulation-view\",\"id\":\"%s\",\"parent\":\"row\",\"background\":\"%s\",\"sampling\":\"braille\","
        "\"camera\":{\"position\":[0,8,8],\"pitch\":-45,\"span\":12,\"orthographic\":true},"
        "\"triangles\":[{\"a\":[-4,0,-3],\"b\":[-4,0,3],\"c\":[4,0,-3],\"color\":\"#466675\",\"alpha\":1,\"surface\":1},"
        "{\"a\":[4,0,-3],\"b\":[-4,0,3],\"c\":[4,0,3],\"color\":\"#466675\",\"alpha\":1,\"surface\":1}%s],"
        "\"surfaces\":[{\"id\":1,\"response\":{\"wetnessGain\":0.05,\"evaporation\":0.02},\"darkening\":0.5,\"foam\":true,"
        "\"foamOptions\":{\"decay\":0.2,\"impactGain\":4},\"foamColor\":\"#e2f2ef\",\"waves\":[[0.2,0.6,0.3,1.5,0]],"
        "\"water\":true,\"waterOptions\":{\"capacity\":1,\"evaporationUs\":500000,\"method\":\"step-exponential\"}}],"
        "\"flows\":[{\"id\":1,\"stages\":[{\"transitUs\":100000,\"residenceUs\":200000}],\"rates\":[{\"atUs\":0,\"rate\":1}],"
        "\"method\":\"step-exponential\"}],"
        "\"sinks\":[%s],"
        "\"bodies\":[%s],"
        "\"emitters\":[%s%s{\"id\":2,\"seed\":%d,\"count\":30,\"runningUs\":3000000,\"lifeMinUs\":3000000,\"lifeMaxUs\":3000000,"
        "\"position\":[2,4,0],\"extent\":[3,0,3],\"velocity\":[0,-2,0],\"gravity\":[0,-3,0],\"sizeMin\":0.2,\"sizeMax\":0.2,"
        "\"collision\":true,\"colliders\":[1],\"contact\":\"settle\",\"alpha\":1,\"color\":\"#d9aa66\"}]}",
        id,background,
        change & EXTRA_TRIANGLE ? ",{\"a\":[-4,0.5,-4],\"b\":[0,0.5,-4],\"c\":[-4,0.5,-3],\"color\":\"#9a8c73\",\"alpha\":1,\"surface\":1}" : "",
        change & DROP_SINK ? "" : "{\"surface\":1,\"flow\":1,\"fraction\":0.5,\"capacity\":2,\"evaporationUs\":800000}",
        change & DROP_BODY ? "" : "{\"id\":1,\"surface\":1,\"radius\":0.6,\"mass\":300,\"drag\":3,\"position\":[1,0.5,0],\"color\":\"#f5b642\"}",
        change & DROP_RAIN ? "" :
            "{\"id\":1,\"seed\":7,\"count\":60,\"runningUs\":3000000,\"lifeMinUs\":1000000,\"lifeMaxUs\":1000000,"
            "\"position\":[0,3,0],\"extent\":[6,0,4],\"velocity\":[0,-8,0],\"gravity\":[0,-9.81,0],\"sizeMin\":0.1,"
            "\"sizeMax\":0.1,\"collision\":true,\"wets\":true,\"colliders\":[1],\"contact\":\"splash\",\"alpha\":1,"
            "\"color\":\"#71c2bc\",\"painter\":{\"callback\":\"test-look\",\"params\":{}}},",
        change & DROP_SPRAY ? "" :
            "{\"id\":3,\"count\":0,\"sprayFlow\":1,\"sprayFraction\":0.3,\"particleVolume\":0.05,\"position\":[-2,2,0],"
            "\"velocity\":[0,-6,0],\"lifeMinUs\":800000,\"lifeMaxUs\":800000,\"collision\":true,\"colliders\":[1],"
            "\"contact\":\"splash\",\"wets\":true,\"alpha\":1,\"color\":\"#9ad0e0\"},",
        seed);
}

/* A painter instance made for every realization, as document formulas with
 * params are. */
static NtResult make_look(void *user, const NtSceneArgs *element, const NtJson *params, uint32_t at, void **instance)
{
    (void)user; (void)element; (void)params; (void)at;
    *instance = malloc(16);
    return *instance ? NT_RESULT_OK : NT_RESULT_ALLOCATION_FAILED;
}
static void release_look(void *user, void *instance) { (void)user; free(instance); }
static NtResult look_paint(void *user, const NtSimParticleDraw *draw) { (void)user; return nt_simulation_paint_particle(draw); }
static NtResult fill_look(void *instance, void *record)
{
    NtSimEmitter *e = record;
    e->paint = look_paint;
    e->user = instance;
    return NT_RESULT_OK;
}

static NtScene *simulation_scene(void)
{
    NtScene *scene;
    OK(nt_scene_create(NULL,NULL,&scene));
    OK(nt_scene_register_stock(scene));
    OK(nt_scene_register_spatial(scene));
    OK(nt_scene_register_simulation(scene));
    const NtSceneCallback look = {.name="test-look",.kind=NT_SCENE_CALLBACK_FUNCTION,.function=(void (*)(void))fill_look,
                                  .signature="simulation-emitter",.make=make_look,.release=release_look,.help="A test painter."};
    OK(nt_scene_register_callback(scene,&look));
    OK(run(scene,"{\"op\":\"box\",\"id\":\"row\",\"kind\":\"row\",\"item\":{\"columns\":{\"min\":30,\"max\":30,\"bounded\":true},"
                 "\"rows\":{\"min\":10,\"max\":10,\"bounded\":true}}}"));
    return scene;
}

static char *snapshot(NtScene *scene, size_t *size)
{
    NtJsonWriter *w;
    OK(nt_json_writer_create(NULL,0,&w));
    OK(nt_scene_snapshot(scene,w));
    const NtByteView v = nt_json_writer_view(w);
    char *copy = malloc(v.count+1);
    CHECK(copy);
    memcpy(copy,v.data,v.count);
    copy[v.count] = 0;
    *size = v.count;
    nt_json_writer_destroy(w);
    return copy;
}

static void frame_text(NtScene *scene, char *out)
{
    const NtFrame *frame;
    OK(nt_scene_render(scene,(NtCellSize){60,10},&frame));
    cells_of(frame,(NtCellRect){{0,0},{60,10}},out,TEXT);
}

/* Two simulation elements in one scene. A batch that redefines one (dropping
 * its rain, its body, or changing its mesh) and then fails leaves the frame
 * and snapshot byte-identical; a snapshot restored elsewhere continues
 * equally. */
static void scene_layer(void)
{
    NtScene *scene = simulation_scene();
    static char a[4096], b[4096], changed[4096], batch[8400];
    (void)batch;
    element_json(a,sizeof a,"left","#081322",8,0);
    element_json(b,sizeof b,"right","#101820",9,0);
    OK(run(scene,a));
    OK(run(scene,b));
    /* A third view, created last and so realized last, whose redefinition
     * passes the table but fails in the component (a repeated surface id). */
    static char trap[4096], broken[4096];
    element_json(trap,sizeof trap,"trap","#000000",3,DROP_RAIN|DROP_BODY|DROP_SINK|DROP_SPRAY);
    OK(run(scene,trap));
    strcpy(broken,trap);
    char *surfaces = strstr(broken,"\"surfaces\":[{");
    CHECK(surfaces);
    memmove(surfaces+22,surfaces+13,strlen(surfaces+13)+1);
    memcpy(surfaces,"\"surfaces\":[{\"id\":1},{",22);
    OK(nt_scene_advance(scene,1200000,NT_MOTION_FULL));
    static char before[TEXT], after[TEXT];
    frame_text(scene,before);
    size_t saved_size, now_size;
    char *saved = snapshot(scene,&saved_size);
    const unsigned changes[] = {DROP_RAIN, DROP_BODY, EXTRA_TRIANGLE, DROP_SINK, DROP_SPRAY};
    for (size_t change = 0; change < sizeof changes/sizeof *changes; ++change) {
        element_json(changed,sizeof changed,"right","#101820",9,changes[change]);
        snprintf(batch,sizeof batch,"[%s,%s]",changed,broken);
        CHECK(run(scene,batch) != NT_RESULT_OK);
        CHECK(strstr(nt_scene_error(scene),"trap"));
        frame_text(scene,after);
        CHECK(!strcmp(before,after));
        char *now = snapshot(scene,&now_size);
        CHECK(now_size == saved_size && !memcmp(now,saved,saved_size));
        free(now);
    }
    /* The same redefinitions committed do change the frame. */
    element_json(changed,sizeof changed,"right","#101820",9,DROP_RAIN);
    OK(run(scene,changed));
    OK(nt_scene_advance(scene,1300000,NT_MOTION_FULL));
    frame_text(scene,after);
    CHECK(strcmp(before,after));
    NtScene *copy = simulation_scene();
    OK(nt_scene_restore(copy,(NtByteView){saved,saved_size}));
    OK(nt_scene_restore(scene,(NtByteView){saved,saved_size}));
    OK(nt_scene_advance(scene,2400000,NT_MOTION_FULL));
    OK(nt_scene_advance(copy,2400000,NT_MOTION_FULL));
    frame_text(scene,before);
    frame_text(copy,after);
    CHECK(!strcmp(before,after));
    free(saved);
    nt_scene_destroy(copy);
    nt_scene_destroy(scene);
}

/* A row the simulation would refuse is refused by name: the scene says
 * which row and member, and why. The same lists with the rows put right are
 * taken. */
static void scene_rows(void)
{
    NtScene *scene = simulation_scene();
    static const char *const head = "{\"op\":\"simulation-view\",\"id\":\"rows\",\"parent\":\"row\","
        "\"surfaces\":[{\"id\":1,\"flow\":1,\"referenceFlux\":2},{\"id\":2}],"
        "\"flows\":[{\"id\":1,\"stages\":[{\"transitUs\":100000,\"residenceUs\":200000}],\"rates\":[{\"atUs\":0,\"rate\":1}]}]";
    static const struct { const char *more, *at, *why; } bad[] = {
        {"\"sinks\":[{}]", "sinks[0].surface", "Required"},
        {"\"sinks\":[{\"surface\":1}]", "sinks[0].flow", "Required"},
        {"\"sinks\":[{\"surface\":1,\"flow\":1}]", "sinks[0].fraction", "Required"},
        {"\"sinks\":[{\"surface\":1,\"flow\":1,\"fraction\":0.5}]", "sinks[0].capacity", "Required"},
        {"\"sinks\":[{\"surface\":7,\"flow\":1,\"fraction\":0.5,\"capacity\":1}]", "sinks[0].surface", "No surface has this id"},
        {"\"sinks\":[{\"surface\":1,\"flow\":9,\"fraction\":0.5,\"capacity\":1}]", "sinks[0].flow", "No flow has this id"},
        {"\"sinks\":[{\"surface\":1,\"flow\":1,\"fraction\":0,\"capacity\":1}]", "sinks[0].fraction", "Above 0 and at most 1"},
        {"\"sinks\":[{\"surface\":1,\"flow\":1,\"fraction\":1.5,\"capacity\":1}]", "sinks[0].fraction", "Above 0 and at most 1"},
        {"\"sinks\":[{\"surface\":1,\"flow\":1,\"fraction\":0.5,\"capacity\":0}]", "sinks[0].capacity", "Above zero"},
        {"\"sinks\":[{\"surface\":1,\"flow\":1,\"fraction\":0.5,\"capacity\":1},{\"surface\":1,\"flow\":1,\"fraction\":0.5,\"capacity\":1}]",
         "sinks[1].surface", "Another sink"},
        {"\"bodies\":[{}]", "bodies[0].id", "Required"},
        {"\"bodies\":[{\"id\":4},{\"id\":4}]", "bodies[1].id", "Another body"},
        {"\"bodies\":[{\"id\":1,\"hull\":{}}]", "bodies[0].hull.vertices", "corners"},
        {"\"bodies\":[{\"id\":1,\"hull\":{\"vertices\":[[0,0,0],[1,0,0],[0,1,0],[0,0,1]]}}]", "bodies[0].hull.triangles", "faces"},
        {"\"bodies\":[{\"id\":1,\"hull\":{\"vertices\":[[0,0,0],[1,0,0],[0,1,0],[0,0,1]],"
         "\"triangles\":[[0,2,1],[0,1,3],[1,2,3],[2,0,3]]}}]", "bodies[0].hull.inertia", "Above zero on every axis"},
        {"\"bodies\":[{\"id\":1,\"hull\":{\"vertices\":[[0,0,0],[1,0,0],[0,1,0],[0,0,1]],"
         "\"triangles\":[[0,2,1],[0,1,3],[1,2,3],[2,0,3]],\"inertia\":[1,0,1]}}]", "bodies[0].hull.inertia", "Above zero on every axis"},
        {"\"emitters\":[{}]", "emitters[0].id", "Required"},
        {"\"emitters\":[{\"id\":1},{\"id\":1}]", "emitters[1].id", "Another emitter"},
        {"\"emitters\":[{\"id\":1,\"rate\":4,\"count\":4}]", "emitters[0].rate", "not both"},
        {"\"emitters\":[{\"id\":1,\"lifeMinUs\":9,\"lifeMaxUs\":3}]", "emitters[0].lifeMaxUs", "lifeMinUs"},
        {"\"emitters\":[{\"id\":1,\"sizeMin\":2,\"sizeMax\":1}]", "emitters[0].sizeMax", "sizeMin"},
        {"\"emitters\":[{\"id\":1,\"sprayFlow\":9,\"particleVolume\":1}]", "emitters[0].sprayFlow", "No flow"},
        {"\"emitters\":[{\"id\":1,\"sprayFlow\":1}]", "emitters[0].particleVolume", "above zero"},
        {"\"thickness\":[{\"surface\":7}]", "thickness[0].surface", "No surface"},
        {"\"thickness\":[{\"surface\":2}]", "thickness[0].surface", "no flow"},
        {"\"thickness\":[{\"surface\":1},{\"surface\":1}]", "thickness[1].surface", "Another row"},
    };
    static char command[2048];
    for (size_t i = 0; i < sizeof bad/sizeof *bad; ++i) {
        snprintf(command,sizeof command,"%s,%s}",head,bad[i].more);
        const NtResult r = run(scene,command);
        const char *error = nt_scene_error(scene);
        if (r == NT_RESULT_OK || !strstr(error,bad[i].at) || !strstr(error,bad[i].why)) {
            fprintf(stderr,"rows: %s gave %d \"%s\", expected %s: %s\n",bad[i].more,(int)r,error,bad[i].at,bad[i].why);
            exit(EXIT_FAILURE);
        }
    }
    /* Whole-list mistakes: ids repeated or missing in surfaces and flows, a flow that is not there, rates out of order. */
    static const struct { const char *document, *at, *why; } whole[] = {
        {"{\"op\":\"simulation-view\",\"id\":\"rows\",\"parent\":\"row\",\"surfaces\":[{}]}", "surfaces[0].id", "Required"},
        {"{\"op\":\"simulation-view\",\"id\":\"rows\",\"parent\":\"row\",\"surfaces\":[{\"id\":1},{\"id\":1}]}", "surfaces[1].id", "Another surface"},
        {"{\"op\":\"simulation-view\",\"id\":\"rows\",\"parent\":\"row\",\"surfaces\":[{\"id\":1,\"flow\":3}]}", "surfaces[0].flow", "No flow"},
        {"{\"op\":\"simulation-view\",\"id\":\"rows\",\"parent\":\"row\",\"surfaces\":[{\"id\":1,\"flow\":1,\"flowStage\":2,\"referenceFlux\":1}],"
         "\"flows\":[{\"id\":1,\"stages\":[{\"transitUs\":1,\"residenceUs\":1}]}]}", "surfaces[0].flowStage", "no such stage"},
        {"{\"op\":\"simulation-view\",\"id\":\"rows\",\"parent\":\"row\",\"surfaces\":[{\"id\":1,\"flow\":1}],"
         "\"flows\":[{\"id\":1,\"stages\":[{\"transitUs\":1,\"residenceUs\":1}]}]}", "surfaces[0].referenceFlux", "above zero"},
        {"{\"op\":\"simulation-view\",\"id\":\"rows\",\"parent\":\"row\",\"flows\":[{}]}", "flows[0].id", "Required"},
        {"{\"op\":\"simulation-view\",\"id\":\"rows\",\"parent\":\"row\",\"flows\":[{\"id\":2},{\"id\":2}]}", "flows[1].id", "Another flow"},
        {"{\"op\":\"simulation-view\",\"id\":\"rows\",\"parent\":\"row\",\"flows\":[{\"id\":2,\"rates\":[{\"atUs\":5,\"rate\":1},{\"atUs\":5,\"rate\":2}]}]}",
         "flows[0].rates", "later"},
    };
    for (size_t i = 0; i < sizeof whole/sizeof *whole; ++i) {
        const NtResult r = run(scene,whole[i].document);
        const char *error = nt_scene_error(scene);
        if (r == NT_RESULT_OK || !strstr(error,whole[i].at) || !strstr(error,whole[i].why)) {
            fprintf(stderr,"rows: %s gave %d \"%s\", expected %s: %s\n",whole[i].document,(int)r,error,whole[i].at,whole[i].why);
            exit(EXIT_FAILURE);
        }
    }
    snprintf(command,sizeof command,"%s,\"sinks\":[{\"surface\":1,\"flow\":1,\"fraction\":0.5,\"capacity\":1}],\"bodies\":[{\"id\":1}],"
             "\"emitters\":[{\"id\":1}]}",head);
    if (run(scene,command)) { fprintf(stderr,"rows: the right rows were refused: %s\n",nt_scene_error(scene)); exit(EXIT_FAILURE); }
    OK(nt_scene_advance(scene,400000,NT_MOTION_FULL));
    nt_scene_destroy(scene);
}

/* A redefinition scheduled at 1 s lands at 1 s whether the scene advances
 * once, in pieces, or is told at 1 s directly. */
static void scheduled(void)
{
    static char a[4096], later[4096], command[8400], texts[3][TEXT];
    element_json(a,sizeof a,"view","#081322",8,0);
    element_json(later,sizeof later,"view","#081322",8,DROP_RAIN|EXTRA_TRIANGLE);
    char *snaps[3];
    size_t sizes[3];
    for (int way = 0; way < 3; ++way) {
        NtScene *scene = simulation_scene();
        OK(run(scene,a));
        OK(nt_scene_advance(scene,500000,NT_MOTION_FULL));
        if (way < 2) {
            snprintf(command,sizeof command,"{\"op\":\"schedule\",\"id\":1,\"atUs\":1000000,\"command\":%s}",later);
            OK(run(scene,command));
        }
        if (way == 0) OK(nt_scene_advance(scene,3000000,NT_MOTION_FULL));
        else if (way == 1) for (NtTimeUs t = 1000000; t <= 3000000; t += 500000) OK(nt_scene_advance(scene,t,NT_MOTION_FULL));
        else {
            OK(nt_scene_advance(scene,1000000,NT_MOTION_FULL));
            OK(run(scene,later));
            OK(nt_scene_advance(scene,3000000,NT_MOTION_FULL));
        }
        frame_text(scene,texts[way]);
        snaps[way] = snapshot(scene,&sizes[way]);
        nt_scene_destroy(scene);
    }
    CHECK(!strcmp(texts[0],texts[1]) && !strcmp(texts[0],texts[2]));
    char *live[3];
    for (int way = 0; way < 3; ++way) {
        live[way] = strstr(snaps[way],"\"live\"");
        CHECK(live[way]);
    }
    CHECK(!strcmp(live[0],live[1]) && !strcmp(live[0],live[2]));
    for (int way = 0; way < 3; ++way) free(snaps[way]);
}

static void invalid_scheduled_definition(void)
{
    const NtSimulationOptions original = {.background={1,2,3,255}};
    const NtSimulationOptions pending = {.background={4,5,6,255}};
    NtSimulationOptions invalid = pending;
    invalid.triangle_count = 1;
    NtSimulation *sim;
    OK(nt_simulation_create(NULL,&original,&sim));
    OK(nt_simulation_set_at(sim,&pending,1000000));
    CHECK(nt_simulation_set_at(sim,&invalid,1500000) == NT_RESULT_INVALID_ARGUMENT);
    OK(nt_simulation_advance(sim,1000000));
    CHECK(nt_simulation_options(sim)->background.red == pending.background.red);
    nt_simulation_destroy(sim);
}

typedef struct HookTrace {
    size_t spawned, born[2], painted, after;
    NtTimeUs now, expected_stop;
    double center_x;
} HookTrace;

static NtResult hook_spawned(void *user, const NtSimEmitter *emitter, NtParticleState *state)
{
    HookTrace *trace = user;
    (void)emitter;
    ++trace->spawned;
    state->size = .25;
    return NT_RESULT_OK;
}

static NtResult hook_born(void *user, const NtSimEmitter *emitter, uint64_t ordinal, NtParticleState *state)
{
    HookTrace *trace = user;
    const size_t i = emitter->id-1;
    CHECK(i < 2 && ordinal == trace->born[i]);
    CHECK(trace->spawned == trace->born[0]+trace->born[1]+1 && state->size == .25);
    ++trace->born[i];
    state->size = .5;
    return NT_RESULT_OK;
}

static NtResult hook_paint(void *user, const NtSimParticleDraw *draw)
{
    HookTrace *trace = user;
    CHECK(draw->now == trace->now && draw->camera->center.x == trace->center_x && draw->particle->size == .5);
    CHECK(draw->ending == (draw->emitter->id == 1));
    CHECK(draw->stop_us == (draw->ending ? trace->expected_stop : 0));
    ++trace->painted;
    return nt_simulation_paint_particle(draw);
}

static NtResult hook_after(void *user, const NtSimulation *simulation, NtLayerRaster *raster, const NtLayerCamera *camera,
                           NtTimeUs now)
{
    HookTrace *trace = user;
    CHECK(simulation && raster && now == trace->now && camera->center.x == trace->center_x);
    CHECK(trace->painted == trace->spawned);
    ++trace->after;
    return NT_RESULT_OK;
}

static void draw_parts_and_hooks(void)
{
    HookTrace trace = {.now=100000,.expected_stop=25000,.center_x=17};
    NtSimEmitter emitters[2] = {{.id=1,.count=2,.life_min_us=1000000,.life_max_us=1000000,.alpha=1,.color=ink,
                                  .size_min=.1,.size_max=.2,.position={0,0,-4},.running_us=25000,.ending=NT_SIM_ENDING_DISSOLVE,
                                  .spawned=hook_spawned,.born=hook_born,.paint=hook_paint,.user=&trace}};
    emitters[1] = emitters[0];
    emitters[1].id = 2;
    emitters[1].stop_us = 0;
    emitters[1].ending = NT_SIM_ENDING_DRAIN;
    const NtSimulationOptions options = {.background=water,.emitters=emitters,.emitter_count=2,
                                          .painters={.particles=hook_after,.user=&trace}};
    NtSimulation *sim;
    OK(nt_simulation_create(NULL,&options,&sim));
    OK(nt_simulation_advance(sim,trace.now));
    CHECK(trace.born[0] == 2 && trace.born[1] == 2);
    const NtCellSize cells = {20,10};
    NtLayerRaster *raster;
    OK(nt_layer_raster_create(NULL,&(NtLayerRasterOptions){.cells=cells},&raster));
    OK(nt_layer_raster_clear(raster,stone));
    NtLayerCamera camera;
    OK(nt_simulation_camera(sim,cells,&camera));
    camera.center.x = trace.center_x;
    NtSimulationDraw draw = {.parts=NT_SIM_DRAW_PARTICLES,.camera=&camera};
    OK(nt_simulation_draw_with(sim,raster,trace.now,&draw));
    CHECK(trace.painted == 4 && trace.after == 1);
    NtRgba bg;
    OK(nt_layer_raster_background_at(raster,(NtCellPoint){0,0},&bg));
    CHECK(bg.red == stone.red);
    draw.parts = NT_SIM_DRAW_ENVIRONMENT;
    OK(nt_simulation_draw_with(sim,raster,trace.now,&draw));
    CHECK(trace.painted == 4 && trace.after == 1);
    OK(nt_layer_raster_background_at(raster,(NtCellPoint){0,0},&bg));
    CHECK(bg.red == water.red);
    draw.parts = 0;
    trace.center_x = cells.columns;
    trace.painted = 0;
    draw.camera = NULL;
    OK(nt_simulation_draw_with(sim,raster,trace.now,&draw));
    CHECK(trace.painted == 4 && trace.after == 2);
    trace.painted = 0;
    OK(nt_simulation_draw(sim,raster,trace.now));
    CHECK(trace.painted == 4 && trace.after == 3);
    nt_layer_raster_destroy(raster);
    nt_simulation_destroy(sim);
}

/* At a full pool a count emitter's due births are dropped without taking
 * particle ids, and a spray's births wait for free slots. */
static void full_pool(void)
{
    const NtFlowStage stage = {.transit_us=0,.residence_us=0};
    const NtSimRate rate = {.at_us=0,.rate=1};
    const NtSimFlow flow = {.id=1,.stages=&stage,.stage_count=1,.rates=&rate,.rate_count=1,.method=NT_FLOW_STEP_EXPONENTIAL};
    const NtSimEmitter e[2] = {
        {.id=1,.seed=5,.count=6,.running_us=1000,.life_min_us=500000,.life_max_us=500000,.extent={4,0,4},.size_min=.1,.size_max=.1,
         .alpha=1,.color=ink},
        {.id=2,.seed=6,.spray_flow=1,.spray_fraction=1,.particle_volume=.1,.life_min_us=2000000,.life_max_us=2000000,
         .size_min=.1,.size_max=.1,.alpha=1,.color=gold}};
    const NtSimulationOptions o = {.flows=&flow,.flow_count=1,.emitters=e,.emitter_count=2,.particle_capacity=4};
    NtSimulation *sim;
    OK(nt_simulation_create(NULL,&o,&sim));
    NtSimParticle p[8];
    size_t n;
    OK(nt_simulation_advance(sim,300000));
    OK(nt_simulation_particles(sim,p,8,&n));
    CHECK(n == 4);
    for (size_t i = 0; i < n; ++i) CHECK(p[i].emitter == 1 && p[i].id == i+1);
    /* The rain expires at 0.5 s; by then five droplets are due and four fit. */
    OK(nt_simulation_advance(sim,600000));
    OK(nt_simulation_particles(sim,p,8,&n));
    CHECK(n == 4);
    for (size_t i = 0; i < n; ++i) CHECK(p[i].emitter == 2 && p[i].id == i+5 && p[i].born_step == p[0].born_step);
    CHECK(p[0].born_step == 62);
    nt_simulation_destroy(sim);
}

/* A view's history alone decides its capture: tree b and its twin do the
 * same, while a third tree redefines its own view between b's steps. */
static void *view_capture(NtTree *tree, NtNodeId node, size_t *size)
{
    NtSimulation *sim;
    OK(nt_simulation_view_get(tree,node,&sim));
    return capture(sim,size);
}
/* Force distinct object representations for equal triangle values. */
static void triangle_padding(Scene *scene, unsigned char fill)
{
    const size_t after_color = offsetof(NtSimTriangle,color)+sizeof(NtRgba);
    const size_t after_surface = offsetof(NtSimTriangle,surface)+sizeof(uint32_t);
    for (size_t i = 0; i < scene->o.triangle_count; ++i) {
        unsigned char *bytes = (unsigned char *)&scene->triangles[i];
        memset(bytes+after_color,fill,offsetof(NtSimTriangle,alpha)-after_color);
        memset(bytes+after_surface,fill,sizeof(NtSimTriangle)-after_surface);
    }
}
static void unrelated_tree(void)
{
    static Scene first, second, twin_second;
    pond(&first,false);
    pond(&second,true);
    pond(&twin_second,true);
    triangle_padding(&first,0x11);
    triangle_padding(&second,0xe7);
    triangle_padding(&twin_second,0x11);
    first.o.emitter_count = second.o.emitter_count = twin_second.o.emitter_count = 2;
    const NtSimulationViewOptions a = {.simulation=first.o}, b2 = {.simulation=second.o}, t2 = {.simulation=twin_second.o};
    NtTree *other, *b, *twin;
    NtNodeId on, nb, nt;
    OK(nt_tree_create(NULL,&other));
    OK(nt_tree_create(NULL,&b));
    OK(nt_simulation_view_mount(other,(NtNodeId){0},plain,&a,&on));
    OK(nt_simulation_view_mount(b,(NtNodeId){0},plain,&a,&nb));
    OK(nt_tree_tick(b,1000000,NT_MOTION_FULL));
    OK(nt_tree_publish(b,(NtCellSize){40,16}));
    OK(nt_simulation_view_set(other,on,&a));
    OK(nt_simulation_view_set_at(b,nb,&b2,1400000));
    OK(nt_tree_tick(b,1400000,NT_MOTION_FULL));
    OK(nt_tree_publish(b,(NtCellSize){40,16}));
    OK(nt_tree_tick(b,2200000,NT_MOTION_FULL));
    OK(nt_tree_publish(b,(NtCellSize){40,16}));
    OK(nt_tree_create(NULL,&twin));
    OK(nt_simulation_view_mount(twin,(NtNodeId){0},plain,&a,&nt));
    OK(nt_tree_tick(twin,1000000,NT_MOTION_FULL));
    OK(nt_tree_publish(twin,(NtCellSize){40,16}));
    OK(nt_simulation_view_set_at(twin,nt,&t2,1400000));
    OK(nt_tree_tick(twin,1400000,NT_MOTION_FULL));
    OK(nt_tree_publish(twin,(NtCellSize){40,16}));
    OK(nt_tree_tick(twin,2200000,NT_MOTION_FULL));
    OK(nt_tree_publish(twin,(NtCellSize){40,16}));
    size_t x, y;
    void *cx = view_capture(b,nb,&x), *cy = view_capture(twin,nt,&y);
    CHECK(x == y && !memcmp(cx,cy,x));
    free(cx);
    free(cy);
    nt_tree_destroy(other);
    nt_tree_destroy(b);
    nt_tree_destroy(twin);
}

/* ---- The document's environment and resolve fields ---------------------- */

/* A sky gradient by sample row, its two grey levels from params; an
 * instance is made at every realization, as a document's formulas are. */
typedef struct Sky { double top, bottom; } Sky;
static NtResult sky_scalar(void *user, const NtBackdropView *view, NtBackdropSample sample, double *out)
{
    (void)user;
    *out = view->size.rows ? sample.y/(double)view->size.rows : 0;
    return NT_RESULT_OK;
}
static NtResult sky_color(void *user, const NtBackdropView *view, double scalar, NtRgba *out)
{
    (void)view;
    const Sky *k = user;
    const uint8_t v = (uint8_t)(k->top+(k->bottom-k->top)*scalar);
    *out = (NtRgba){v,(uint8_t)(v/2),(uint8_t)(255-v),255};
    return NT_RESULT_OK;
}
static NtResult make_sky(void *user, const NtSceneArgs *element, const NtJson *params, uint32_t at, void **instance)
{
    (void)user; (void)element;
    Sky *k = malloc(sizeof *k);
    if (!k) return NT_RESULT_ALLOCATION_FAILED;
    *k = (Sky){40,200};
    const uint32_t top = params ? nt_json_field(params,at,"top") : NT_JSON_NONE;
    if (top != NT_JSON_NONE) k->top = nt_json_token(params,top)->number;
    *instance = k;
    return NT_RESULT_OK;
}
static NtResult fill_sky(void *instance, void *record)
{
    NtBackdropField *f = record;
    f->scalar = sky_scalar;
    f->color = sky_color;
    f->user = instance;
    return NT_RESULT_OK;
}
/* A cell rule: a plus where any sample holds a fragment, the first
 * sample's background beneath. */
static NtResult plus_resolve(void *user, const NtLayerResolveCell *cell, NtSampledCell *out)
{
    (void)user;
    bool any = false;
    for (int k = 0; k < 8; ++k) any |= cell->samples[k].count > 0;
    memset(out,0,sizeof *out);
    out->glyph[0] = any ? '+' : ' ';
    out->glyph_size = 1;
    out->style = (NtCellStyle){.foreground={255,255,255,255},.background=cell->samples[0].background};
    return NT_RESULT_OK;
}

static void register_sky(NtScene *scene)
{
    const NtSceneCallback sky = {.name="test-sky",.kind=NT_SCENE_CALLBACK_FUNCTION,.function=(void (*)(void))fill_sky,
                                 .signature="backdrop-field",.make=make_sky,.release=release_look,.help="A test sky."};
    const NtSceneCallback plus = {.name="test-plus",.kind=NT_SCENE_CALLBACK_FUNCTION,.function=(void (*)(void))plus_resolve,
                                  .signature="layer-resolve",.help="A test cell rule."};
    OK(nt_scene_register_callback(scene,&sky));
    OK(nt_scene_register_callback(scene,&plus));
}

/* An element with the sky as its environment and the plus rule. */
static void sky_json(char *out, size_t size, const char *id, unsigned change, bool rule)
{
    static char base[4096];
    element_json(base,sizeof base,id,"#081322",8,change);
    char *at = strstr(base,"\"parent\":\"row\",");
    CHECK(at);
    at += strlen("\"parent\":\"row\",");
    snprintf(out,size,"%.*s\"environment\":[{\"kind\":\"field\",\"field\":{\"formula\":{\"callback\":\"test-sky\","
             "\"params\":{\"top\":30}},\"grid\":\"samples\",\"sampling\":\"braille\"}}],%s%s",(int)(at-base),base,
             rule ? "\"resolve\":\"test-plus\"," : "",at);
}

/* The document's environment and resolve draw as the record's do; a
 * failed transaction that realized the element again (fresh sky
 * instances) leaves frame and snapshot byte-identical. */
static void document_environment(void)
{
    NtScene *scene = simulation_scene();
    register_sky(scene);
    static char doc[8192], plain_doc[4096], trap[4096], broken[4096], changed[8192], batch[16400];
    sky_json(doc,sizeof doc,"right",0,true);
    OK(run(scene,doc));
    element_json(trap,sizeof trap,"trap","#000000",3,DROP_RAIN|DROP_BODY|DROP_SINK|DROP_SPRAY);
    OK(run(scene,trap));
    strcpy(broken,trap);
    char *surfaces = strstr(broken,"\"surfaces\":[{");
    CHECK(surfaces);
    memmove(surfaces+22,surfaces+13,strlen(surfaces+13)+1);
    memcpy(surfaces,"\"surfaces\":[{\"id\":1},{",22);
    OK(nt_scene_advance(scene,900000,NT_MOTION_FULL));
    static char before[TEXT], after[TEXT];
    frame_text(scene,before);
    /* The same element without the fields draws differently. */
    NtScene *bare = simulation_scene();
    element_json(plain_doc,sizeof plain_doc,"right","#081322",8,0);
    OK(run(bare,plain_doc));
    OK(run(bare,trap));
    OK(nt_scene_advance(bare,900000,NT_MOTION_FULL));
    frame_text(bare,after);
    CHECK(strcmp(before,after));
    nt_scene_destroy(bare);
    size_t saved_size, now_size;
    char *saved = snapshot(scene,&saved_size);
    sky_json(changed,sizeof changed,"right",DROP_RAIN,true);
    snprintf(batch,sizeof batch,"[%s,%s]",changed,broken);
    CHECK(run(scene,batch) != NT_RESULT_OK);
    frame_text(scene,after);
    CHECK(!strcmp(before,after));
    char *now = snapshot(scene,&now_size);
    CHECK(now_size == saved_size && !memcmp(now,saved,saved_size));
    free(now);
    free(saved);
    nt_scene_destroy(scene);

    /* The fields draw as the record's: one triangle under the sky, the rule. */
    NtScene *one = simulation_scene();
    register_sky(one);
    OK(run(one,"{\"op\":\"simulation-view\",\"id\":\"v\",\"parent\":\"row\",\"background\":\"#081322\",\"sampling\":\"braille\","
               "\"camera\":{\"position\":[0,8,8],\"pitch\":-45,\"span\":12,\"orthographic\":true},"
               "\"triangles\":[{\"a\":[-3,0,-2],\"b\":[-3,0,2],\"c\":[3,0,-2],\"color\":\"#d9aa66\",\"alpha\":1}],"
               "\"environment\":[{\"kind\":\"field\",\"field\":{\"formula\":{\"callback\":\"test-sky\",\"params\":{\"top\":30}},"
               "\"grid\":\"samples\",\"sampling\":\"braille\"}}],\"resolve\":\"test-plus\"}"));
    OK(nt_scene_advance(one,100000,NT_MOTION_FULL));
    frame_text(one,before);
    nt_scene_destroy(one);
    Sky sky = {30,200};
    const NtBackdropLayer layer = {.kind=NT_BACKDROP_LAYER_FIELD,.field={.scalar=sky_scalar,.color=sky_color,.user=&sky,
                                                                       .grid=NT_BACKDROP_SAMPLES,.sampling=NT_SAMPLE_BRAILLE}};
    const NtSimTriangle t = {.vertices={{-3,0,-2},{-3,0,2},{3,0,-2}},.color={0xd9,0xaa,0x66,255},.alpha=1};
    const NtSimulationViewOptions o = {.simulation={.background={8,0x13,0x22,255},.sampling=NT_SAMPLE_BRAILLE,
        .camera={.position={0,8,8},.pitch=-45,.span=12,.orthographic=true},.triangles=&t,.triangle_count=1,
        .environment=&layer,.environment_count=1},.resolve=plus_resolve};
    NtTree *tree;
    NtNodeId row, node;
    OK(nt_tree_create(NULL,&tree));
    const NtBoxLayout box = {.kind=NT_BOX_LAYOUT_ROW,.fallback=fixed(30,10)};
    OK(nt_box_layout_mount(tree,(NtNodeId){0},plain,&box,&row));
    OK(nt_simulation_view_mount(tree,row,plain,&o,&node));
    OK(nt_tree_tick(tree,100000,NT_MOTION_FULL));
    OK(nt_tree_publish(tree,(NtCellSize){60,10}));
    cells_of(nt_tree_frame(tree),(NtCellRect){{0,0},{60,10}},after,TEXT);
    nt_tree_destroy(tree);
    CHECK(!strcmp(before,after));
    CHECK(strchr(before,'+'));
}

int main(void)
{
    two_views();
    quiet_stretches();
    redefinition();
    captures();
    programs();
    history();
    hulls();
    scene_layer();
    scene_rows();
    scheduled();
    invalid_scheduled_definition();
    draw_parts_and_hooks();
    document_environment();
    full_pool();
    unrelated_tree();
    puts("simulation view consumer ok");
    return 0;
}
