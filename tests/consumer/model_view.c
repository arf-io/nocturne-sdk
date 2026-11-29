#include <nocturne/model_view.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"model view line %d: %s\n",__LINE__,#condition); \
    exit(EXIT_FAILURE); \
} } while (0)
#define OK(call) CHECK((call) == NT_RESULT_OK)
#define BYTES(text) ((NtByteView){text,sizeof(text)-1})

static const NtRgba night = {0,0,0,255}, white = {255,255,255,255};

/* A screen-filling quad at view depth `depth`, as two triangles. */
static NtSpatialMesh *wall(double depth, const NtRgba *vertex_colors, const NtRgba *face_colors)
{
    const NtSpatialVertex vertices[] = {
        {.position={-9,-9,-depth},.uv={0,0}}, {.position={9,-9,-depth},.uv={1,0}}, {.position={9,9,-depth},.uv={1,1}}, {.position={-9,9,-depth},.uv={0,1}}};
    const NtSpatialFace faces[] = {{.indices={0,1,2},.primitive_id=10},{.indices={0,2,3},.primitive_id=11}};
    NtSpatialMesh *mesh;
    OK(nt_spatial_mesh_create(NULL,&(NtSpatialMeshData){.vertices=vertices,.vertex_count=4,.faces=faces,.face_count=2,.vertex_colors=vertex_colors,.face_colors=face_colors},&mesh));
    return mesh;
}

static const NtSpatialRasterOptions view = {
    .projection={.kind=NT_SPATIAL_PERSPECTIVE,.half_width=1,.half_height=1,.near_depth=1,.far_depth=100}, .samples={4,4}, .background={0,0,0,255}};

static NtSpatialRasterSample at(const NtSpatialRaster *raster, int32_t x, int32_t y)
{
    NtSpatialRasterSample sample;
    OK(nt_spatial_raster_sample(raster,(NtCellPoint){x,y},&sample));
    return sample;
}

static void mesh_colors(void)
{
    const NtRgba faces[] = {{200,0,0,255},{0,0,200,255}};
    NtSpatialMesh *mesh = wall(2,NULL,faces);
    NtSpatialMeshData data;
    OK(nt_spatial_mesh_data(mesh,&data));
    CHECK(data.face_colors && data.face_colors != faces && data.face_colors[1].blue == 200 && !data.vertex_colors);
    NtSpatialMeshInstance draw = {.mesh=mesh,.object_id=1,.tint=white};
    NtSpatialRaster *raster;
    OK(nt_spatial_rasterize(NULL,&view,&draw,1,&raster));
    CHECK(at(raster,3,3).color.red == 200 && at(raster,3,3).primitive_id == 10);   /* lower right */
    CHECK(at(raster,0,0).color.blue == 200 && at(raster,0,0).primitive_id == 11);  /* upper left */
    nt_spatial_raster_destroy(raster);
    draw.tint = (NtRgba){255,255,255,128};
    OK(nt_spatial_rasterize(NULL,&view,&draw,1,&raster));
    CHECK(at(raster,3,3).covered && at(raster,3,3).color.red > 100 && at(raster,3,3).color.red < 200);
    nt_spatial_raster_destroy(raster);
    nt_spatial_mesh_destroy(mesh);

    /* Vertex colors interpolate: red on the left edge, blue on the right. */
    const NtRgba corners[] = {{255,0,0,255},{0,0,255,255},{0,0,255,255},{255,0,0,255}};
    mesh = wall(9,corners,NULL);
    draw = (NtSpatialMeshInstance){.mesh=mesh,.tint=white};
    OK(nt_spatial_rasterize(NULL,&view,&draw,1,&raster));
    const NtRgba left = at(raster,0,2).color, right = at(raster,3,2).color;
    CHECK(left.red > right.red && right.blue > left.blue && left.red+left.blue >= 254);
    nt_spatial_raster_destroy(raster);
    nt_spatial_mesh_destroy(mesh);

    OK(nt_spatial_mesh_decode_obj(NULL,BYTES("v 0 0 0 1 0 0\nv 1 0 0\nv 0 1 0 0 0.5 1\nf 1 2 3\n"),&mesh));
    OK(nt_spatial_mesh_data(mesh,&data));
    CHECK(data.vertex_colors && data.vertex_colors[0].red == 255 && data.vertex_colors[0].green == 0);
    CHECK(data.vertex_colors[1].red == 255 && data.vertex_colors[1].blue == 255);
    CHECK(data.vertex_colors[2].green == 128 && data.vertex_colors[2].blue == 255);
    nt_spatial_mesh_destroy(mesh);
    NtSpatialMesh *prior = mesh = NULL;
    CHECK(nt_spatial_mesh_decode_obj(NULL,BYTES("v 0 0 0 1 0\n"),&mesh) == NT_RESULT_INVALID_ARGUMENT && mesh == prior);
    CHECK(nt_spatial_mesh_decode_obj(NULL,BYTES("v 0 0 0 -1 0 0\n"),&mesh) == NT_RESULT_INVALID_ARGUMENT);
    OK(nt_spatial_mesh_decode_obj(NULL,BYTES("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n"),&mesh));
    OK(nt_spatial_mesh_data(mesh,&data));
    CHECK(!data.vertex_colors);
    nt_spatial_mesh_destroy(mesh);
}

static void translucent_layers(void)
{
    NtSpatialMesh *back = wall(6,NULL,NULL), *glass = wall(3,NULL,NULL), *veil = wall(2,NULL,NULL);
    const NtSpatialMeshInstance draws[] = {
        {.mesh=glass,.object_id=2,.owner=22,.tint={0,0,255,128}},
        {.mesh=back,.object_id=1,.owner=11,.tint={255,0,0,255}},
        {.mesh=veil,.object_id=3,.owner=33,.tint={0,255,0,64}}};
    NtSpatialRaster *raster;
    NtSpatialRasterOptions options = view;
    const NtCompositeOptions encoded = {.space=NT_COLOR_SRGB};
    options.composite = &encoded;
    OK(nt_spatial_rasterize(NULL,&options,draws,3,&raster));
    NtSpatialRasterSample sample = at(raster,1,1);
    /* Red wall, half blue over it, a quarter green over that; identity is the nearest. */
    CHECK(sample.covered && sample.object_id == 3 && sample.owner == 33 && sample.depth == 2);
    CHECK(abs(sample.color.red-96) <= 2 && abs(sample.color.blue-96) <= 2 && abs(sample.color.green-64) <= 2);
    nt_spatial_raster_destroy(raster);
    options.layers = 1;                 /* Only the nearest translucent layer survives. */
    OK(nt_spatial_rasterize(NULL,&options,draws,3,&raster));
    sample = at(raster,1,1);
    CHECK(sample.object_id == 3 && abs(sample.color.red-191) <= 2 && sample.color.blue <= 2);
    nt_spatial_raster_destroy(raster);
    options.layers = 17;
    NtSpatialRaster *prior = raster = NULL;
    CHECK(nt_spatial_rasterize(NULL,&options,draws,3,&raster) == NT_RESULT_INVALID_ARGUMENT && raster == prior);
    nt_spatial_mesh_destroy(back);
    nt_spatial_mesh_destroy(glass);
    nt_spatial_mesh_destroy(veil);
}

static void lines_and_points(void)
{
    NtSpatialMesh *back = wall(6,NULL,NULL);
    const NtSpatialMeshInstance draw = {.mesh=back,.object_id=1,.tint={40,40,40,255}};
    /* One line in front of the wall across the top row, one behind it. */
    const NtVec3 segments[] = {{-3,2.25,-3},{3,2.25,-3}, {-8,-5.25,-7},{8,-5.25,-7}};
    const NtRgba ends[] = {{255,0,0,255},{0,0,255,255},white,white};
    const NtSpatialLines lines = {.points=segments,.count=4,.colors=ends,.object_id=7,.owner=70};
    const NtVec3 spots[] = {{0,0,-2},{0,0,-9}};
    const NtSpatialPoints points = {.points=spots,.count=2,.color={0,255,0,255},.object_id=8,.owner=80};
    NtSpatialRasterOptions options = view;
    options.lines = &lines;
    options.line_count = 1;
    options.points = &points;
    options.point_count = 1;
    options.samples = (NtCellSize){8,8};
    NtSpatialRaster *raster;
    OK(nt_spatial_rasterize(NULL,&options,&draw,1,&raster));
    NtSpatialRasterSample sample = at(raster,0,1);
    CHECK(sample.object_id == 7 && sample.owner == 70 && sample.depth == 3 && sample.color.red > 200);
    CHECK(at(raster,7,1).object_id == 7 && at(raster,7,1).color.blue > 200);
    CHECK(at(raster,3,1).color.red > 60 && at(raster,3,1).color.blue > 60);
    for (int32_t x = 0; x < 8; ++x) CHECK(at(raster,x,7).object_id == 1);   /* The far line is hidden. */
    /* The near point lands on the sample nearest the center; the far one is hidden. */
    int lit = 0;
    for (int32_t y = 0; y < 8; ++y) for (int32_t x = 0; x < 8; ++x) lit += at(raster,x,y).object_id == 8;
    CHECK(lit == 1 && at(raster,4,4).object_id == 8 && at(raster,4,4).depth == 2);
    nt_spatial_raster_destroy(raster);

    NtSpatialPoints disc = points;
    disc.radius = 2;
    options.points = &disc;
    OK(nt_spatial_rasterize(NULL,&options,&draw,1,&raster));
    lit = 0;
    for (int32_t y = 0; y < 8; ++y) for (int32_t x = 0; x < 8; ++x) lit += at(raster,x,y).object_id == 8;
    CHECK(lit == 12);                  /* The sample centers within two samples of (3.5, 3.5). */
    nt_spatial_raster_destroy(raster);

    /* A line on the wall itself needs a bias to win the tie. */
    const NtVec3 flush[] = {{-5,0.75,-6},{5,0.75,-6}};
    NtSpatialLines on_wall = {.points=flush,.count=2,.color=white,.object_id=9};
    options.lines = &on_wall;
    options.point_count = 0;
    OK(nt_spatial_rasterize(NULL,&options,&draw,1,&raster));
    CHECK(at(raster,4,3).object_id == 1);
    nt_spatial_raster_destroy(raster);
    on_wall.depth_bias = .01;
    OK(nt_spatial_rasterize(NULL,&options,&draw,1,&raster));
    CHECK(at(raster,4,3).object_id == 9);
    nt_spatial_raster_destroy(raster);

    NtSpatialPoints bad = points;
    bad.radius = -1;
    options.points = &bad;
    options.point_count = 1;
    NtSpatialRaster *prior = raster = NULL;
    CHECK(nt_spatial_rasterize(NULL,&options,&draw,1,&raster) == NT_RESULT_INVALID_ARGUMENT && raster == prior);
    nt_spatial_mesh_destroy(back);
}

static NtResult checker(void *user, const NtSpatialFragment *fragment, NtRgba *color)
{
    ++*(int *)user;
    if ((fragment->sample.x+fragment->sample.y)%2) color->alpha = 0;
    else *color = (NtRgba){9,8,7,255};
    return fragment->kind == NT_SPATIAL_TRIANGLE && fragment->normal.z > .99 ? NT_RESULT_OK :
                                                                               NT_RESULT_INVALID_ARGUMENT;
}

static void light_and_shader(void)
{
    NtSpatialMesh *mesh = wall(4,NULL,NULL);
    const NtSpatialMeshInstance draw = {.mesh=mesh,.object_id=1,.tint={200,200,200,255}};
    NtSpatialRasterOptions options = view;
    NtSpatialRaster *raster;
    options.light = (NtSpatialLight){.direction={0,0,-1},.ambient=0};        /* Straight at the wall. */
    OK(nt_spatial_rasterize(NULL,&options,&draw,1,&raster));
    CHECK(at(raster,1,1).color.red == 200);
    nt_spatial_raster_destroy(raster);
    options.light = (NtSpatialLight){.direction={1,0,0},.ambient=.25};       /* Grazing: ambient only. */
    OK(nt_spatial_rasterize(NULL,&options,&draw,1,&raster));
    const uint8_t dim = at(raster,1,1).color.red;
    CHECK(dim > 90 && dim < 120);
    nt_spatial_raster_destroy(raster);
    options.light.ambient = 2;
    NtSpatialRaster *prior = raster = NULL;
    CHECK(nt_spatial_rasterize(NULL,&options,&draw,1,&raster) == NT_RESULT_INVALID_ARGUMENT && raster == prior);

    int calls = 0;
    options.light = (NtSpatialLight){.direction={0}};
    options.shade = checker;
    options.shade_user = &calls;
    OK(nt_spatial_rasterize(NULL,&options,&draw,1,&raster));
    /* Discarded samples on the shared diagonal are offered the second triangle too. */
    CHECK(calls >= 16 && at(raster,0,0).covered && at(raster,0,0).color.red == 9);
    CHECK(!at(raster,1,0).covered && at(raster,1,0).color.red == 0);
    nt_spatial_raster_destroy(raster);
    nt_spatial_mesh_destroy(mesh);
}

static const char cube[] =
    "v -1 -1 -1 1 0 0\nv 1 -1 -1 1 0 0\nv 1 1 -1 0 1 0\nv -1 1 -1 0 1 0\n"
    "v -1 -1 1 0 0 1\nv 1 -1 1 0 0 1\nv 1 1 1 1 1 0\nv -1 1 1 1 1 0\n"
    "f 1 4 3 2\nf 5 6 7 8\nf 1 2 6 5\nf 2 3 7 6\nf 3 4 8 7\nf 4 1 5 8\n";

static unsigned ink(const NtTree *tree, NtCellSize size)
{
    unsigned count = 0;
    for (uint32_t y = 0; y < size.rows; ++y) for (uint32_t x = 0; x < size.columns; ++x) {
        NtCellView cell;
        OK(nt_frame_cell(nt_tree_frame(tree),(NtCellPoint){(int32_t)x,(int32_t)y},&cell));
        count += cell.glyph.count > 1;
    }
    return count;
}

static void mounted_view(void)
{
    NtSpatialMesh *mesh;
    OK(nt_spatial_mesh_decode_obj(NULL,BYTES(cube),&mesh));
    NtTree *tree;
    OK(nt_tree_create(NULL,&tree));
    const NtNodeId root = {0};
    const NtCellSize size = {24,12};
    NtModelViewOptions options = nt_model_view_options(mesh);
    NtNodeId node;
    OK(nt_model_view_mount(tree,root,(NtMountOptions){.enabled=true,.focusable=false,.hit_testable=true},&options,&node));
    OK(nt_tree_tick(tree,0,NT_MOTION_FULL));
    OK(nt_tree_publish(tree,size));
    const unsigned faces = ink(tree,size);
    CHECK(faces > 40 && faces < 24*12);
    CHECK(!nt_tree_next_update(tree).scheduled);
    bool found;
    NtSpatialCellHit hit;
    OK(nt_model_view_hit(tree,node,(NtCellPoint){12,6},&found,&hit));
    CHECK(found && hit.sample.object_id == 1 && hit.sample.depth > 0);
    OK(nt_model_view_hit(tree,node,(NtCellPoint){0,0},&found,&hit));
    CHECK(!found);
    OK(nt_model_view_hit(tree,node,(NtCellPoint){99,0},&found,&hit));
    CHECK(!found);

    /* Wire and point modes draw less ink than faces, and a zero record still paints. */
    options.draw = NT_MODEL_WIRE;
    OK(nt_model_view_set(tree,node,&options));
    OK(nt_tree_publish(tree,size));
    const unsigned wire = ink(tree,size);
    CHECK(wire > 10 && wire < faces);
    options.draw = NT_MODEL_POINTS;
    OK(nt_model_view_set(tree,node,&options));
    OK(nt_tree_publish(tree,size));
    const unsigned dots = ink(tree,size);
    CHECK(dots >= 4 && dots < wire);
    options.draw = NT_MODEL_FACES_AND_WIRE;
    options.wire = (NtRgba){255,255,255,255};
    OK(nt_model_view_set(tree,node,&options));
    OK(nt_tree_publish(tree,size));
    CHECK(ink(tree,size) >= faces);
    OK(nt_model_view_set(tree,node,&(NtModelViewOptions){.mesh=mesh}));
    OK(nt_tree_publish(tree,size));
    NtCellView middle;
    OK(nt_frame_cell(nt_tree_frame(tree),(NtCellPoint){12,6},&middle));
    CHECK(middle.style.background.alpha == 255);

    /* Turning schedules repaints under full motion only, and changes the frame. */
    options = nt_model_view_options(mesh);
    options.turn_per_second = 1;
    OK(nt_model_view_set(tree,node,&options));
    OK(nt_tree_tick(tree,0,NT_MOTION_FULL));
    OK(nt_tree_publish(tree,size));
    const NtDeadline next = nt_tree_next_update(tree);
    CHECK(next.scheduled && next.at == 33000);
    OK(nt_model_view_hit(tree,node,(NtCellPoint){12,6},&found,&hit));
    const double before = hit.sample.depth;
    OK(nt_tree_tick(tree,700000,NT_MOTION_FULL));
    OK(nt_tree_publish(tree,size));
    OK(nt_model_view_hit(tree,node,(NtCellPoint){12,6},&found,&hit));
    CHECK(found && fabs(hit.sample.depth-before) > 1e-6);
    OK(nt_tree_tick(tree,800000,NT_MOTION_REDUCED));
    CHECK(!nt_tree_next_update(tree).scheduled);

    options.draw = (NtModelDraw)9;
    CHECK(nt_model_view_set(tree,node,&options) == NT_RESULT_INVALID_ARGUMENT);
    options = nt_model_view_options(NULL);
    CHECK(nt_model_view_set(tree,node,&options) == NT_RESULT_INVALID_ARGUMENT);
    nt_tree_destroy(tree);
    nt_spatial_mesh_destroy(mesh);
}

static void *counting_allocate(void *context, size_t bytes, size_t alignment)
{
    size_t *live = context;
    (void)alignment;
    if (bytes > 100000) return NULL;      /* Refuse the large edge array. */
    *live += bytes;
    return malloc(bytes);
}

static void counting_release(void *context, void *address, size_t bytes, size_t alignment)
{
    size_t *live = context;
    (void)alignment;
    *live -= bytes;
    free(address);
}

/* Defects found in review, each pinned here. */
static void regressions(void)
{
    /* A dissolve draws per sample: a half-covered wall lights about half of them. */
    NtSpatialMesh *mesh = wall(4,NULL,NULL);
    NtSpatialMeshInstance draw = {.mesh=mesh,.object_id=1,.tint={255,255,255,128}};
    NtSpatialRasterOptions options = view;
    options.samples = (NtCellSize){16,16};
    NtSpatialRaster *raster;
    for (uint64_t seed = 0; seed < 4; ++seed) {
        const NtCompositeOptions dissolve = {.blend=NT_BLEND_DISSOLVE,.seed=seed};
        options.composite = &dissolve;
        OK(nt_spatial_rasterize(NULL,&options,&draw,1,&raster));
        int lit = 0;
        for (int32_t y = 0; y < 16; ++y) for (int32_t x = 0; x < 16; ++x) lit += at(raster,x,y).color.red > 127;
        CHECK(lit > 64 && lit < 192);
        nt_spatial_raster_destroy(raster);
    }
    options.composite = NULL;

    /* Equal depth keeps input order: the earlier translucent wall stays over the later opaque one. */
    const NtCompositeOptions encoded = {.space=NT_COLOR_SRGB};
    options.composite = &encoded;
    const NtSpatialMeshInstance tie[] = {
        {.mesh=mesh,.object_id=1,.tint={255,0,0,128}}, {.mesh=mesh,.object_id=2,.tint={0,0,255,255}}};
    OK(nt_spatial_rasterize(NULL,&options,tie,2,&raster));
    NtSpatialRasterSample sample = at(raster,5,5);
    CHECK(sample.object_id == 1 && abs(sample.color.red-128) <= 2 && abs(sample.color.blue-127) <= 2);
    nt_spatial_raster_destroy(raster);
    options.composite = NULL;

    /* A transparent line or point still covers its samples, as a transparent triangle does. */
    const NtVec3 segment[] = {{-3,0.25,-2},{3,0.25,-2}}, spot[] = {{0,2.4,-3}};
    const NtSpatialLines lines = {.points=segment,.count=2,.color={9,9,9,0},.object_id=7};
    const NtSpatialPoints points = {.points=spot,.count=1,.color={9,9,9,0},.object_id=8};
    draw.tint = (NtRgba){40,40,40,255};
    options.lines = &lines;
    options.line_count = 1;
    options.points = &points;
    options.point_count = 1;
    OK(nt_spatial_rasterize(NULL,&options,&draw,1,&raster));
    int line_hits = 0, point_hits = 0;
    for (int32_t y = 0; y < 16; ++y) for (int32_t x = 0; x < 16; ++x) {
        sample = at(raster,x,y);
        line_hits += sample.object_id == 7;
        point_hits += sample.object_id == 8;
        CHECK(sample.color.red == 40);
    }
    CHECK(line_hits >= 8 && point_hits == 1);
    nt_spatial_raster_destroy(raster);

    /* A huge disc is clipped to the raster before it is walked. */
    NtSpatialPoints sun = points;
    sun.color = (NtRgba){250,0,0,255};
    sun.radius = 1e9;
    options.points = &sun;
    options.line_count = 0;
    OK(nt_spatial_rasterize(NULL,&options,&draw,1,&raster));
    CHECK(at(raster,0,0).object_id == 8 && at(raster,15,15).object_id == 8);
    nt_spatial_raster_destroy(raster);
    options.point_count = 0;

    /* Many screen-filling triangles fall back to the unbinned search with the same result. */
    enum { STACK = 400 };
    NtSpatialVertex *vertices = malloc(STACK*3*sizeof(*vertices));
    NtSpatialFace *faces = malloc(STACK*sizeof(*faces));
    CHECK(vertices && faces);
    for (uint32_t i = 0; i < STACK; ++i) {
        const double depth = 2+i*.01;
        vertices[i*3] = (NtSpatialVertex){.position={-90,-90,-depth},.uv={0,0}};
        vertices[i*3+1] = (NtSpatialVertex){.position={90,-90,-depth},.uv={0,0}};
        vertices[i*3+2] = (NtSpatialVertex){.position={0,90,-depth},.uv={0,0}};
        faces[i] = (NtSpatialFace){.indices={i*3,i*3+1,i*3+2},.primitive_id=i};
    }
    NtSpatialMesh *stack;
    OK(nt_spatial_mesh_create(NULL,&(NtSpatialMeshData){.vertices=vertices,.vertex_count=STACK*3,.faces=faces,.face_count=STACK,.vertex_colors=NULL,.face_colors=NULL},&stack));
    const NtSpatialMeshInstance pile = {.mesh=stack,.object_id=3,.tint=white};
    options.samples = (NtCellSize){24,24};
    OK(nt_spatial_rasterize(NULL,&options,&pile,1,&raster));
    CHECK(at(raster,12,12).primitive_id == 0 && at(raster,12,12).depth == 2);
    nt_spatial_raster_destroy(raster);
    nt_spatial_mesh_destroy(stack);
    free(vertices);
    free(faces);
    nt_spatial_mesh_destroy(mesh);

    /* Colors counted to 255 are read on that scale for the whole file. */
    NtSpatialMeshData data;
    OK(nt_spatial_mesh_decode_obj(NULL,BYTES("v 0 0 0 255 0 0\nv 1 0 0 1 1 1\nv 0 1 0 0 128 64\nf 1 2 3\n"),&mesh));
    OK(nt_spatial_mesh_data(mesh,&data));
    CHECK(data.vertex_colors[0].red == 255 && data.vertex_colors[1].red == 1 && data.vertex_colors[2].green == 128);
    nt_spatial_mesh_destroy(mesh);
    NtSpatialMesh *prior = mesh = NULL;
    CHECK(nt_spatial_mesh_decode_obj(NULL,BYTES("v 0 0 0 256 0 0\n"),&mesh) == NT_RESULT_INVALID_ARGUMENT && mesh == prior);

    /* The model view rejects a bad light when it is set, and a failed mount leaks nothing. */
    OK(nt_spatial_mesh_decode_obj(NULL,BYTES(cube),&mesh));
    NtTree *tree;
    OK(nt_tree_create(NULL,&tree));
    const NtNodeId root = {0};
    NtNodeId node;
    NtModelViewOptions model = nt_model_view_options(mesh);
    OK(nt_model_view_mount(tree,root,(NtMountOptions){.enabled=true,.focusable=false,.hit_testable=false},&model,&node));
    model.light.ambient = 2;
    CHECK(nt_model_view_set(tree,node,&model) == NT_RESULT_INVALID_ARGUMENT);
    model = nt_model_view_options(mesh);
    model.custom_camera = true;                      /* A zero camera and projection. */
    CHECK(nt_model_view_set(tree,node,&model) != NT_RESULT_OK);
    OK(nt_tree_publish(tree,(NtCellSize){8,4}));
    nt_tree_destroy(tree);
    nt_spatial_mesh_destroy(mesh);

    size_t live = 0;
    const NtAllocator counting = {.context=&live,.allocate=counting_allocate,.release=counting_release};
    enum { FACES = 9000 };
    char *source = malloc(64+FACES*8);
    CHECK(source);
    size_t length = (size_t)sprintf(source,"v 0 0 0 1 0 0\nv 1 0 0 0 1 0\nv 0 1 0 0 0 1\n");
    for (int i = 0; i < FACES; ++i) length += (size_t)sprintf(source+length,"f 1 2 3\n");
    OK(nt_spatial_mesh_decode_obj(NULL,(NtByteView){source,length},&mesh));
    free(source);
    OK(nt_tree_create(&counting,&tree));
    const size_t before = live;
    model = nt_model_view_options(mesh);
    model.draw = NT_MODEL_WIRE;
    CHECK(nt_model_view_mount(tree,root,(NtMountOptions){.enabled=true,.focusable=false,.hit_testable=false},&model,&node) == NT_RESULT_ALLOCATION_FAILED);
    CHECK(live == before);
    nt_tree_destroy(tree);
    CHECK(live == 0);
    nt_spatial_mesh_destroy(mesh);
}

int main(void)
{
    regressions();
    mesh_colors();
    translucent_layers();
    lines_and_points();
    light_and_shader();
    mounted_view();
    return 0;
}
