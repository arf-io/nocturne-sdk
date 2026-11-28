/* Flow stage responses, flow prisms, swept surface contacts, surface
 * and foam transport. Reference values marked "original" were
 * produced by nocturne-tui-sdk 1.0.0 for the same input. */
#include <nocturne/numeric.h>
#include <nocturne/simulation.h>
#include <nocturne/spatial_ribbon.h>

#include <math.h>
#include <stdio.h>

/* The original engine's square root as an NtMath member. */
static double newton(void *user, double value) { (void)user; return nt_newton_sqrt(value); }
static const NtMath newton_math = {.square_root = newton};
static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#c); ++failures; } } while (0)
#define OK(call) CHECK((call) == NT_RESULT_OK)

static bool same(NtVec3 a, NtVec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; }
static bool near(double a, double b, double e) { return fabs(a-b) <= e; }

/* Three reservoirs behind delays, inlet 2, then 0.5 from 0.6 s, then 3
 * from 1.5 s, sampled at 3 s: original volumes and rates per port. */
static void stage_response(void)
{
    const NtFlowStage stages[3] = {{.transit_us=200000,.residence_us=300000},{.transit_us=100000,.residence_us=150000},{.transit_us=0,.residence_us=400000}};
    const NtFlowInput inputs[3] = {{.begin_us=0,.end_us=600000,.rate=2},{.begin_us=600000,.end_us=1500000,.rate=.5},{.begin_us=1500000,.end_us=UINT64_MAX,.rate=3}};
    const NtFlow flow = {.stages=stages,.stage_count=3,.inputs=inputs,.input_count=3,.method=NT_FLOW_STEP_EXPONENTIAL,.series_terms=0,.scaling_norm=0};
    static const double volume[4] = {0x1.899999999999ap+2,0x1.2a36ea9424e45p+2,0x1.f69d4b55b2a4ep+1,
                                     0x1.764ab19704dbcp+1};
    static const double rate[4] = {0x1.8000000000000p+1,0x1.7be73979b4b90p+1,0x1.74ac12b1be7fbp+1,
                                   0x1.40ce805cb2750p+1};
    NtFlowSample s;
    OK(nt_flow_sample(&flow,3000000,&s));
    for (int k = 0; k < 4; ++k) CHECK(s.ports[k].volume == volume[k] && s.ports[k].rate == rate[k]);
    /* The stock method agrees to rounding. */
    NtFlow stock = flow;
    stock.method = NT_FLOW_UNIFORMIZED;
    NtFlowSample u;
    OK(nt_flow_sample(&stock,3000000,&u));
    for (int k = 0; k < 4; ++k) CHECK(near(u.ports[k].volume,volume[k],1e-12) && near(u.ports[k].rate,rate[k],1e-12));
    NtFlow bad = flow;
    bad.series_terms = 65;
    CHECK(nt_flow_sample(&bad,0,&s) == NT_RESULT_INVALID_ARGUMENT);
    bad = flow;
    bad.method = (NtFlowMethod)7;
    CHECK(nt_flow_sample(&bad,0,&s) == NT_RESULT_INVALID_ARGUMENT);
    /* A water cell evaporating by the same response: about exp(-t/tau). */
    const NtWaterCellOptions cell = {.capacity=1,.evaporation_us=500000,.method=NT_FLOW_STEP_EXPONENTIAL};
    NtWaterCell water = {0};
    OK(nt_water_cell_receive(&cell,&water,.1,0));
    NtWaterCellSample w;
    OK(nt_water_cell_sample(&cell,&water,100000,&w));
    CHECK(near(w.stored,.1*exp(-.2),1e-15) && w.received == .1);
}

/* The original flow-thickness volume over a two-segment ribbon at 0.7 s:
 * rate from a 0.25 s reservoir, depth = rate / (width * speed), each face
 * equal to the original's. */
static const NtWaterTriangle original_prism[20] = {
    {.vertices={{0x1.0000000000000p+0,0x1.0000000000000p+0,-0x1.8000000000000p+1},{0x1.0000000000000p+0,0x1.0000000000000p-1,-0x1.e3779b97f4a7dp-3},{-0x1.0000000000000p+0,0x1.0000000000000p+0,-0x1.8000000000000p+1}}},
    {.vertices={{-0x1.0000000000000p+0,0x1.0000000000000p+0,-0x1.8000000000000p+1},{0x1.0000000000000p+0,0x1.0000000000000p-1,-0x1.e3779b97f4a7dp-3},{-0x1.0000000000000p+0,0x1.0000000000000p-1,0x1.e3779b97f4a7dp-3}}},
    {.vertices={{0x1.0000000000000p+0,0x1.0000000000000p-1,-0x1.e3779b97f4a7dp-3},{0x1.e4f92e2dff6ecp+0,0x1.999999999999ap-3,0x1.8d8368e90048ap+0},{-0x1.0000000000000p+0,0x1.0000000000000p-1,0x1.e3779b97f4a7dp-3}}},
    {.vertices={{-0x1.0000000000000p+0,0x1.0000000000000p-1,0x1.e3779b97f4a7dp-3},{0x1.e4f92e2dff6ecp+0,0x1.999999999999ap-3,0x1.8d8368e90048ap+0},{0x1.b06d1d2009138p-4,0x1.999999999999ap-3,0x1.393e4b8b7fdbbp+1}}},
    {.vertices={{0x1.0000000000000p+0,0x1.8d6e5315bd492p+0,-0x1.8000000000000p+1},{-0x1.0000000000000p+0,0x1.8d6e5315bd492p+0,-0x1.8000000000000p+1},{0x1.0000000000000p+0,0x1.0d6e5315bd492p+0,-0x1.e3779b97f4a7dp-3}}},
    {.vertices={{0x1.0000000000000p+0,0x1.0000000000000p+0,-0x1.8000000000000p+1},{-0x1.0000000000000p+0,0x1.0000000000000p+0,-0x1.8000000000000p+1},{0x1.0000000000000p+0,0x1.8d6e5315bd492p+0,-0x1.8000000000000p+1}}},
    {.vertices={{-0x1.0000000000000p+0,0x1.0000000000000p+0,-0x1.8000000000000p+1},{-0x1.0000000000000p+0,0x1.8d6e5315bd492p+0,-0x1.8000000000000p+1},{0x1.0000000000000p+0,0x1.8d6e5315bd492p+0,-0x1.8000000000000p+1}}},
    {.vertices={{0x1.0000000000000p+0,0x1.0000000000000p-1,-0x1.e3779b97f4a7dp-3},{0x1.0000000000000p+0,0x1.0000000000000p+0,-0x1.8000000000000p+1},{0x1.0000000000000p+0,0x1.0d6e5315bd492p+0,-0x1.e3779b97f4a7dp-3}}},
    {.vertices={{0x1.0000000000000p+0,0x1.0000000000000p+0,-0x1.8000000000000p+1},{0x1.0000000000000p+0,0x1.8d6e5315bd492p+0,-0x1.8000000000000p+1},{0x1.0000000000000p+0,0x1.0d6e5315bd492p+0,-0x1.e3779b97f4a7dp-3}}},
    {.vertices={{-0x1.0000000000000p+0,0x1.8d6e5315bd492p+0,-0x1.8000000000000p+1},{-0x1.0000000000000p+0,0x1.0d6e5315bd492p+0,0x1.e3779b97f4a7dp-3},{0x1.0000000000000p+0,0x1.0d6e5315bd492p+0,-0x1.e3779b97f4a7dp-3}}},
    {.vertices={{-0x1.0000000000000p+0,0x1.0000000000000p+0,-0x1.8000000000000p+1},{-0x1.0000000000000p+0,0x1.0000000000000p-1,0x1.e3779b97f4a7dp-3},{-0x1.0000000000000p+0,0x1.8d6e5315bd492p+0,-0x1.8000000000000p+1}}},
    {.vertices={{-0x1.0000000000000p+0,0x1.0000000000000p-1,0x1.e3779b97f4a7dp-3},{-0x1.0000000000000p+0,0x1.0d6e5315bd492p+0,0x1.e3779b97f4a7dp-3},{-0x1.0000000000000p+0,0x1.8d6e5315bd492p+0,-0x1.8000000000000p+1}}},
    {.vertices={{0x1.0000000000000p+0,0x1.0d6e5315bd492p+0,-0x1.e3779b97f4a7dp-3},{-0x1.0000000000000p+0,0x1.0d6e5315bd492p+0,0x1.e3779b97f4a7dp-3},{0x1.e4f92e2dff6ecp+0,0x1.81430c91e0f8cp-1,0x1.8d8368e90048ap+0}}},
    {.vertices={{0x1.e4f92e2dff6ecp+0,0x1.999999999999ap-3,0x1.8d8368e90048ap+0},{0x1.0000000000000p+0,0x1.0000000000000p-1,-0x1.e3779b97f4a7dp-3},{0x1.e4f92e2dff6ecp+0,0x1.81430c91e0f8cp-1,0x1.8d8368e90048ap+0}}},
    {.vertices={{0x1.0000000000000p+0,0x1.0000000000000p-1,-0x1.e3779b97f4a7dp-3},{0x1.0000000000000p+0,0x1.0d6e5315bd492p+0,-0x1.e3779b97f4a7dp-3},{0x1.e4f92e2dff6ecp+0,0x1.81430c91e0f8cp-1,0x1.8d8368e90048ap+0}}},
    {.vertices={{-0x1.0000000000000p+0,0x1.0d6e5315bd492p+0,0x1.e3779b97f4a7dp-3},{0x1.b06d1d2009138p-4,0x1.81430c91e0f8cp-1,0x1.393e4b8b7fdbbp+1},{0x1.e4f92e2dff6ecp+0,0x1.81430c91e0f8cp-1,0x1.8d8368e90048ap+0}}},
    {.vertices={{-0x1.0000000000000p+0,0x1.0000000000000p-1,0x1.e3779b97f4a7dp-3},{0x1.b06d1d2009138p-4,0x1.999999999999ap-3,0x1.393e4b8b7fdbbp+1},{-0x1.0000000000000p+0,0x1.0d6e5315bd492p+0,0x1.e3779b97f4a7dp-3}}},
    {.vertices={{0x1.b06d1d2009138p-4,0x1.999999999999ap-3,0x1.393e4b8b7fdbbp+1},{0x1.b06d1d2009138p-4,0x1.81430c91e0f8cp-1,0x1.393e4b8b7fdbbp+1},{-0x1.0000000000000p+0,0x1.0d6e5315bd492p+0,0x1.e3779b97f4a7dp-3}}},
    {.vertices={{0x1.b06d1d2009138p-4,0x1.999999999999ap-3,0x1.393e4b8b7fdbbp+1},{0x1.e4f92e2dff6ecp+0,0x1.999999999999ap-3,0x1.8d8368e90048ap+0},{0x1.b06d1d2009138p-4,0x1.81430c91e0f8cp-1,0x1.393e4b8b7fdbbp+1}}},
    {.vertices={{0x1.e4f92e2dff6ecp+0,0x1.999999999999ap-3,0x1.8d8368e90048ap+0},{0x1.e4f92e2dff6ecp+0,0x1.81430c91e0f8cp-1,0x1.8d8368e90048ap+0},{0x1.b06d1d2009138p-4,0x1.81430c91e0f8cp-1,0x1.393e4b8b7fdbbp+1}}},
};

static void prism(void)
{
    const NtVec3 path[3] = {{0,1,-3},{0,.5,0},{1,.2,2}};
    const NtRibbonOptions ribbon = {.points=path,.count=3,.width=2,.math=&newton_math};
    NtVec3 v[12];
    size_t n;
    OK(nt_ribbon_triangles(&ribbon,v,12,&n));
    NtWaterTriangle sources[4];
    for (int i = 0; i < 4; ++i) sources[i] = (NtWaterTriangle){.vertices={v[3*i],v[3*i+1],v[3*i+2]}};
    const NtFlowStage stage = {.transit_us=0,.residence_us=250000};
    const NtFlowInput input = {.begin_us=0,.end_us=UINT64_MAX,.rate=1.3};
    const NtFlow flow = {.stages=&stage,.stage_count=1,.inputs=&input,.input_count=1,.method=NT_FLOW_STEP_EXPONENTIAL,.series_terms=0,.scaling_norm=0};
    NtFlowSample s;
    OK(nt_flow_sample(&flow,700000,&s));
    const NtFlowSection section = {.width=1.7,.speed=1.3,.maximum_depth=.9,.arithmetic=NT_FLOW_SECTION_BINARY64};
    NtFlowSectionSample depth;
    OK(nt_flow_section_sample(&section,s.ports[1].rate,&depth));
    CHECK(depth.depth == 0x1.1adca62b7a925p-1);
    NtFlowPrismFace faces[32];
    size_t count;
    CHECK(nt_flow_prism(sources,4,(NtVec3){0,1,0},.9,NULL,0,&count) == NT_RESULT_INSUFFICIENT_BUFFER && count == 20);
    OK(nt_flow_prism(sources,4,(NtVec3){0,1,0},.9,faces,32,&count));
    for (size_t i = 0; i < count; ++i) {
        NtVec3 placed[3];
        OK(nt_flow_prism_place(&faces[i],(NtVec3){0,1,0},depth.depth,.9,placed));
        for (int k = 0; k < 3; ++k) CHECK(same(placed[k],original_prism[i].vertices[k]));
    }
    CHECK(faces[0].role == NT_FLOW_PRISM_BOTTOM && faces[4].role == NT_FLOW_PRISM_TOP && faces[5].role == NT_FLOW_PRISM_WALL);
    /* A closed surface has no boundary; a direction in a face plane fails. */
    const NtWaterTriangle flat = {.vertices={{0,0,0},{1,0,0},{0,0,1}}};
    CHECK(nt_flow_prism(&flat,1,(NtVec3){1,0,0},1,faces,32,&count) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_flow_prism(&flat,1,(NtVec3){0,2,0},1,faces,32,&count) == NT_RESULT_INVALID_ARGUMENT);
    OK(nt_flow_prism(&flat,1,(NtVec3){0,1,0},1,faces,32,&count));
    CHECK(count == 8);
}

static NtResult stop_on_second(void *user, const NtSurfaceHit *hit, NtVec3 velocity, NtVec3 resume,
                               NtContactResponse *response)
{
    int *calls = user;
    (void)hit; (void)velocity; (void)resume;
    response->restitution = .5;
    response->friction = .25;
    if (++*calls == 2) response->action = NT_CONTACT_STOP;
    return NT_RESULT_OK;
}

static void contacts(void)
{
    /* A fixed floor and a wave field over it. */
    const NtSurfaceCollider floor[2] = {{.vertices={{-10,0,-10},{10,0,-10},{-10,0,10}},.surface=3,.waves=NULL,.wave_count=0},
                                        {.vertices={{10,0,-10},{10,0,10},{-10,0,10}},.surface=3,.waves=NULL,.wave_count=0}};
    NtSurfaceSweepOptions o = {.colliders=floor,.count=2,.math=&newton_math};
    bool found;
    NtSurfaceHit hit;
    OK(nt_surface_sweep(&o,(NtVec3){1,2,1},(NtVec3){1,-2,1},0,1,&found,&hit));
    CHECK(found && hit.fraction == .5 && same(hit.normal,(NtVec3){0,1,0}) && hit.surface == 3);
    CHECK(same(hit.position,(NtVec3){1,0,1}) && same(hit.surface_velocity,(NtVec3){0,0,0}));
    OK(nt_surface_sweep(&o,(NtVec3){1,2,1},(NtVec3){1,1,1},0,1,&found,&hit));
    CHECK(!found);
    /* A standing wave lifting the plane by 0.25 everywhere at t = 0: amplitude
     * 0.25, no spatial phase, omega 1 moving it at -0.25 sin(t). */
    const NtAngularWave wave = {.amplitude=.25,.kx=0,.kz=0,.omega=1,.phase=0};
    const NtSurfaceCollider lifted[1] = {{.vertices={{-10,0,-10},{10,0,-10},{-10,0,10}},.surface=4,.waves=&wave,.wave_count=1}};
    o = (NtSurfaceSweepOptions){.colliders=lifted,.count=1,.math=&newton_math};
    OK(nt_surface_sweep(&o,(NtVec3){-1,1,-1},(NtVec3){-1,-1,-1},0,1e-6,&found,&hit));
    CHECK(found && near(hit.fraction,.375,1e-9) && near(hit.position.y,.25,1e-8) && hit.surface == 4);
    CHECK(near(hit.normal.y,1,1e-12));
    /* Bounce, then stop on the second contact against two facing floors. */
    const NtSurfaceCollider box[2] = {{.vertices={{-10,0,-10},{10,0,-10},{-10,0,10}},.surface=1,.waves=NULL,.wave_count=0},
                                      {.vertices={{-10,1,-10},{-10,1,10},{10,1,-10}},.surface=2,.waves=NULL,.wave_count=0}};
    int calls = 0;
    const NtParticleSweepOptions p = {.sweep={.colliders=box,.count=2,.math=&newton_math},.max_contacts=0,.separation=0,.contact=stop_on_second,.user=&calls};
    NtParticleSweep result;
    OK(nt_particle_sweep(&p,(NtVec3){-2,.5,0},(NtVec3){1,-4,0},0,1,&result));
    CHECK(calls == 2 && result.stopped && result.contacts == 2);
    CHECK(near(result.velocity.x,.75,1e-15) && near(result.velocity.y,2,1e-15));
    CHECK(near(result.position.y,1-.001,1e-12));
    /* No contact: the free move. */
    calls = 0;
    OK(nt_particle_sweep(&p,(NtVec3){0,.5,0},(NtVec3){1,0,0},0,1,&result));
    CHECK(!result.contacts && same(result.position,(NtVec3){1,.5,0}));
}

static void foam(void)
{
    /* Two triangles sharing the diagonal of a unit square; current along +x. */
    const NtWaterTriangle t[2] = {{.vertices={{0,0,0},{0,0,1},{1,0,0}}},{.vertices={{1,0,0},{0,0,1},{1,0,1}}}};
    NtFoamCell cells[2] = {{.density=.5,.generated=.5,.decayed=0,.saturated=0},{.density=0,.generated=0,.decayed=0,.saturated=0}};
    NtFoamTransfer moved[2] = {{.incoming=0,.outgoing=0},{.incoming=0,.outgoing=0}};
    OK(nt_foam_transport(t,2,(NtPoint){1,0},cells,moved,120));
    /* Rate (1, 0) . (1, 1) / 0.5 = 2 per second through the diagonal. */
    CHECK(near(cells[0].density,.5-.5*2/120,1e-15) && near(cells[1].density,.5*2/120,1e-15));
    CHECK(moved[0].outgoing == moved[1].incoming && near(cells[0].density+cells[1].density,.5,1e-15));
    /* Against the current nothing moves back. */
    NtFoamCell back[2] = {{.density=0,.generated=0,.decayed=0,.saturated=0},{.density=.5,.generated=.5,.decayed=0,.saturated=0}};
    OK(nt_foam_transport(t,2,(NtPoint){1,0},back,NULL,120));
    CHECK(back[1].density == .5 && back[0].density == 0);
}

/* The facet normal normalized with the chosen square root. */
static void facets(void)
{
    const NtWaterFacet f = {.vertices={{0,0,0},{0,.3,1},{1,.7,0}},.vertical_velocity={0,0,0}};
    bool found;
    NtWaterSurfacePoint p, q;
    OK(nt_water_facets_sample_with(&f,1,(NtPoint){.2,.3},&newton_math,&found,&p));
    CHECK(found);
    OK(nt_water_facets_sample(&f,1,(NtPoint){.2,.3},&found,&q));
    const NtVec3 n = {.3*0-1*.7,1*1-0*0,0*.7-.3*1};
    const double inverse = 1/nt_newton_sqrt(n.x*n.x+n.y*n.y+n.z*n.z);
    CHECK(p.normal.x == n.x*inverse && p.normal.y == n.y*inverse && p.normal.z == n.z*inverse);
    CHECK(p.height == q.height && near(p.normal.y,q.normal.y,1e-15));
}

int main(void)
{
    facets();
    stage_response();
    prism();
    contacts();
    foam();
    if (failures) fprintf(stderr,"%d failures\n",failures);
    return failures != 0;
}
