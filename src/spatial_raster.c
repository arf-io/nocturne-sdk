#include "spatial_projection_internal.h"
#include "spatial_mesh_internal.h"
#include "canvas_internal.h"
#include "component_internal.h"
#include "surface_internal.h"

#include <string.h>
#include "nt_math.h"

struct NtSpatialRaster {
    NtAllocator allocator;
    NtCellSize size;
    NtRgba background;
    NtSpatialRasterSample *pixels;
};

typedef struct TriangleInk {
    const NtSpatialMeshInstance *instance;
    NtPoint uv[3];
    NtRgba colors[3], face;        /* White where the mesh carries none. */
    NtVec3 normal;                 /* View space, unit, or zero for a degenerate face. */
    bool colored;
} TriangleInk;

/* One translucent fragment. The nearest opaque fragment of a sample lives
 * in the raster's own sample record until the layers are resolved. */
typedef struct Layer {
    double depth;
    NtRgba color;
    NtOwnerToken owner;
    uint64_t object_id, primitive_id;
    NtPoint uv;
} Layer;

typedef struct Build {
    const NtSpatialRasterOptions *options;
    NtSpatialRaster *raster;
    Layer *layers;                 /* cap per sample, nearest first. */
    uint8_t *counts;
    uint32_t cap;
    NtVec3 to_light;               /* View space, unit. */
    bool lit;
} Build;

/* Triangles are binned by the sample tiles their screen bounds touch, so
 * a sample tests only the triangles near it. Each bin lists ascending
 * triangle indices, which keeps input order on depth ties. */
enum { BIN_SAMPLES = 8 };
typedef struct RasterScene {
    NtSpatialPickTriangle *triangles;
    NtSpatialScreenBounds *bounds;
    TriangleInk *inks;
    size_t count;
    uint32_t *bin_start, *bin_items;
    size_t bins_x, bins_y, bin_entries;
} RasterScene;

NT_DECLARE_ALIGNMENT(NtSpatialRaster);
NT_DECLARE_ALIGNMENT(NtSpatialRasterSample);
NT_DECLARE_ALIGNMENT(NtSpatialPickTriangle);
NT_DECLARE_ALIGNMENT(NtSpatialScreenBounds);
NT_DECLARE_ALIGNMENT(TriangleInk);
NT_DECLARE_ALIGNMENT(Layer);
NT_DECLARE_ALIGNMENT(uint32_t);
NT_DECLARE_ALIGNMENT(NtVec3);

static size_t sample_count(NtCellSize size)
{
    return (size_t)size.columns*size.rows;
}

void nt_spatial_raster_destroy(NtSpatialRaster *raster)
{
    if (!raster) return;
    const NtAllocator allocator = raster->allocator;
    nt_release(&allocator,raster->pixels,sample_count(raster->size)*sizeof(raster->pixels[0]),
               NT_ALIGNMENT(NtSpatialRasterSample));
    nt_release(&allocator,raster,sizeof(*raster),NT_ALIGNMENT(NtSpatialRaster));
}

NtCellSize nt_spatial_raster_size(const NtSpatialRaster *raster)
{
    return raster ? raster->size : (NtCellSize){0};
}

static bool contains(NtCellSize size, int64_t x, int64_t y)
{
    return x >= 0 && y >= 0 && x < size.columns && y < size.rows;
}

NtResult nt_spatial_raster_sample(const NtSpatialRaster *raster, NtCellPoint position,
                                  NtSpatialRasterSample *out)
{
    if (!raster || !out) return NT_RESULT_INVALID_ARGUMENT;
    if (!contains(raster->size,position.x,position.y)) return NT_RESULT_OUT_OF_RANGE;
    *out = raster->pixels[(size_t)position.y*raster->size.columns+(uint32_t)position.x];
    return NT_RESULT_OK;
}

static void release_scene(const NtAllocator *allocator, RasterScene *scene)
{
    nt_release(allocator,scene->bin_items,scene->bin_entries*sizeof(uint32_t),NT_ALIGNMENT(uint32_t));
    nt_release(allocator,scene->bin_start,(scene->bins_x*scene->bins_y+1)*sizeof(uint32_t),NT_ALIGNMENT(uint32_t));
    nt_release(allocator,scene->inks,scene->count*sizeof(scene->inks[0]),NT_ALIGNMENT(TriangleInk));
    nt_release(allocator,scene->bounds,scene->count*sizeof(scene->bounds[0]),NT_ALIGNMENT(NtSpatialScreenBounds));
    nt_release(allocator,scene->triangles,scene->count*sizeof(scene->triangles[0]),NT_ALIGNMENT(NtSpatialPickTriangle));
}

static NtResult scene_storage(const NtAllocator *allocator, RasterScene *scene)
{
    const size_t count = scene->count;
    if (!count) return NT_RESULT_OK;
    scene->triangles = nt_allocate(allocator,count*sizeof(scene->triangles[0]),NT_ALIGNMENT(NtSpatialPickTriangle));
    if (!scene->triangles) return NT_RESULT_ALLOCATION_FAILED;
    scene->bounds = nt_allocate(allocator,count*sizeof(scene->bounds[0]),NT_ALIGNMENT(NtSpatialScreenBounds));
    if (!scene->bounds) return NT_RESULT_ALLOCATION_FAILED;
    scene->inks = nt_allocate(allocator,count*sizeof(scene->inks[0]),NT_ALIGNMENT(TriangleInk));
    return scene->inks ? NT_RESULT_OK : NT_RESULT_ALLOCATION_FAILED;
}

static NtResult validate_scene(const NtSpatialRasterOptions *options, const NtSpatialMeshInstance *instances,
                                size_t count, size_t *triangles)
{
    if (count > SIZE_MAX/sizeof(instances[0])) return NT_RESULT_OUT_OF_RANGE;
    NtVec3 unused;
    if (options->camera) {
        const NtResult status = nt_spatial_camera_to_view(options->camera,options->camera->position,&unused);
        if (status != NT_RESULT_OK) return status;
    }
    size_t total = 0;
    for (size_t i = 0; i < count; ++i) {
        const NtSpatialMeshInstance *draw = &instances[i];
        if (!draw->mesh) return NT_RESULT_INVALID_ARGUMENT;
        if (draw->mesh->face_count > SIZE_MAX-total) return NT_RESULT_OUT_OF_RANGE;
        total += draw->mesh->face_count;
        if (draw->transform) {
            const NtResult status = nt_spatial_transform_direction(draw->transform,(NtVec3){0},&unused);
            if (status != NT_RESULT_OK) return status;
        }
        if (draw->texture) {
            NtRgba value;
            const NtResult status = nt_image_sample(draw->texture,draw->sampling,0,0,&value);
            if (status != NT_RESULT_OK) return status;
        }
    }
    if ((options->line_count && !options->lines) || (options->point_count && !options->points) ||
        options->layers > 16 || !nt_spatial_finite_vec(options->light.direction) ||
        !(options->light.ambient >= 0 && options->light.ambient <= 1)) return NT_RESULT_INVALID_ARGUMENT;
    for (size_t i = 0; i < options->line_count; ++i) {
        const NtSpatialLines *set = &options->lines[i];
        if ((set->count && !set->points) || !isfinite(set->depth_bias)) return NT_RESULT_INVALID_ARGUMENT;
    }
    for (size_t i = 0; i < options->point_count; ++i) {
        const NtSpatialPoints *set = &options->points[i];
        if ((set->count && !set->points) || !isfinite(set->depth_bias) ||
            !(set->radius >= 0 && isfinite(set->radius)) ||
            !(set->world_radius >= 0 && isfinite(set->world_radius))) return NT_RESULT_INVALID_ARGUMENT;
    }
    if ((options->triangle_limit && total > options->triangle_limit) ||
        total > SIZE_MAX/sizeof(NtSpatialPickTriangle) ||
        total > SIZE_MAX/sizeof(NtSpatialScreenBounds) ||
        total > SIZE_MAX/sizeof(TriangleInk)) return NT_RESULT_OUT_OF_RANGE;
    *triangles = total;
    return NT_RESULT_OK;
}

/* A triangle clear of every clip plane is its own clipped polygon, so its
 * bounds are those of its three projected vertices and need no exact clip.
 * Bounds only select candidates: bins, and the reject before the exact ray
 * test, which alone decides a sample. So a box that contains the exact one
 * changes no result, and this one is widened by far more than rounding can
 * move a coordinate. Anything near a plane takes the exact path. */
static bool clear_bounds(const NtSpatialProjection *projection, const NtVec3 view[3],
                         NtSpatialScreenBounds *out)
{
    const double margin = 1e-9, widen = 1e-12;
    NtSpatialScreen low = {.x=1,.y=1}, high = {.x=-1,.y=-1};
    for (unsigned i = 0; i < 3; ++i) {
        const double depth = -view[i].z;
        if (!(depth > projection->near_depth*(1+margin)) || !(depth < projection->far_depth*(1-margin))) return false;
        const double scale = projection->kind == NT_SPATIAL_PERSPECTIVE ? depth : 1;
        const double width = projection->half_width*scale, height = projection->half_height*scale;
        if (!isfinite(width) || !isfinite(height) ||
            !(fabs(view[i].x) < width*(1-margin)) || !(fabs(view[i].y) < height*(1-margin))) return false;
        const double x = view[i].x/width, y = view[i].y/height;
        low.x = fmin(low.x,x); low.y = fmin(low.y,y);
        high.x = fmax(high.x,x); high.y = fmax(high.y,y);
    }
    *out = (NtSpatialScreenBounds){{.x=low.x-widen,.y=low.y-widen},{.x=high.x+widen,.y=high.y+widen},false};
    return true;
}

static NtResult face_bounds(const NtSpatialProjection *projection, const NtVec3 view[3],
                              NtSpatialScreenBounds *out)
{
    if (clear_bounds(projection,view,out)) return NT_RESULT_OK;
    for (NtSpatialPlane plane = NT_SPATIAL_NEAR; plane <= NT_SPATIAL_TOP; ++plane) {
        bool outside = true;
        for (unsigned i = 0; i < 3 && outside; ++i) {
            NtSpatialExact score;
            nt_spatial_plane_score(projection,plane,view[i],&score);
            outside = score.negative;
        }
        if (outside) { *out = (NtSpatialScreenBounds){.empty=true}; return NT_RESULT_OK; }
    }
    NtSpatialClippedPolygon polygon;
    const NtResult status = nt_spatial_clip_triangle(projection,view,&polygon);
    if (status != NT_RESULT_OK) return status;
    /* The polygon clip omits line or point contact. Keep those candidates
     * so a ray on a closed near or far boundary can still hit. */
    NtSpatialScreenBounds bounds = {{.x=-1,.y=-1},{.x=1,.y=1},false};
    if (polygon.count) {
        bounds.minimum = bounds.maximum = polygon.vertices[0].projected.screen;
        for (size_t i = 1; i < polygon.count; ++i) {
            const NtSpatialScreen point = polygon.vertices[i].projected.screen;
            bounds.minimum.x = fmin(bounds.minimum.x,point.x);
            bounds.minimum.y = fmin(bounds.minimum.y,point.y);
            bounds.maximum.x = fmax(bounds.maximum.x,point.x);
            bounds.maximum.y = fmax(bounds.maximum.y,point.y);
        }
    }
    *out = bounds;
    return NT_RESULT_OK;
}

static NtResult view_position(const NtSpatialRasterOptions *options, const NtSpatialTransform *transform,
                               NtVec3 point, NtVec3 *out)
{
    if (transform) {
        const NtResult status = nt_spatial_transform_point(transform,point,&point);
        if (status != NT_RESULT_OK) return status;
    }
    if (options->camera) return nt_spatial_camera_to_view(options->camera,point,out);
    *out = point;
    return NT_RESULT_OK;
}

static NtVec3 unit(NtVec3 v)
{
    const double length = sqrt(v.x*v.x+v.y*v.y+v.z*v.z);
    return length > 0 && isfinite(length) ? (NtVec3){v.x/length,v.y/length,v.z/length} : (NtVec3){0};
}

static NtVec3 face_normal(const NtVec3 view[3])
{
    const NtVec3 a = {view[1].x-view[0].x,view[1].y-view[0].y,view[1].z-view[0].z};
    const NtVec3 b = {view[2].x-view[0].x,view[2].y-view[0].y,view[2].z-view[0].z};
    return unit((NtVec3){a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x});
}

/* A vertex shared by several faces is carried into view space once. The
 * memo is filled as faces ask, so a vertex no face uses is never visited,
 * as before; without memory for it every corner is transformed directly. */
typedef struct ViewMemo { NtVec3 *view; uint8_t *known; size_t count; } ViewMemo;

static NtResult corner_view(const NtSpatialRasterOptions *options, const NtSpatialMeshInstance *draw,
                              ViewMemo *memo, uint32_t vertex, NtVec3 *out)
{
    if (memo->view && memo->known[vertex]) { *out = memo->view[vertex]; return NT_RESULT_OK; }
    const NtResult status = view_position(options,draw->transform,draw->mesh->vertices[vertex].position,out);
    if (status == NT_RESULT_OK && memo->view) { memo->view[vertex] = *out; memo->known[vertex] = 1; }
    return status;
}

static NtResult prepare_instance(const NtSpatialRasterOptions *options, const NtSpatialMeshInstance *draw,
                                   ViewMemo *memo, RasterScene *scene, size_t *at);

static NtResult prepare_scene(const NtAllocator *allocator, const NtSpatialRasterOptions *options,
                                const NtSpatialMeshInstance *instances, size_t count, RasterScene *scene)
{
    size_t index = 0;
    NtResult status = NT_RESULT_OK;
    for (size_t i = 0; i < count && status == NT_RESULT_OK; ++i) {
        const NtSpatialMesh *mesh = instances[i].mesh;
        ViewMemo memo = {0};
        if (mesh->vertex_count && mesh->vertex_count <= SIZE_MAX/sizeof(NtVec3)) {
            memo.count = mesh->vertex_count;
            memo.view = nt_allocate(allocator,memo.count*sizeof(NtVec3),NT_ALIGNMENT(NtVec3));
            memo.known = nt_allocate(allocator,memo.count,1);
            if (memo.view && memo.known) memset(memo.known,0,memo.count);
            else {
                nt_release(allocator,memo.view,memo.count*sizeof(NtVec3),NT_ALIGNMENT(NtVec3));
                nt_release(allocator,memo.known,memo.count,1);
                memo.view = NULL; memo.known = NULL;
            }
        }
        status = prepare_instance(options,&instances[i],&memo,scene,&index);
        if (memo.view) {
            nt_release(allocator,memo.view,memo.count*sizeof(NtVec3),NT_ALIGNMENT(NtVec3));
            nt_release(allocator,memo.known,memo.count,1);
        }
    }
    return status;
}

static NtResult prepare_instance(const NtSpatialRasterOptions *options, const NtSpatialMeshInstance *draw,
                                   ViewMemo *memo, RasterScene *scene, size_t *at)
{
    size_t index = *at;
    {
        const NtSpatialMesh *mesh = draw->mesh;
        for (size_t f = 0; f < mesh->face_count; ++f, ++index) {
            const NtSpatialFace *face = &mesh->faces[f];
            NtSpatialPickTriangle *triangle = &scene->triangles[index];
            TriangleInk *ink = &scene->inks[index];
            triangle->object_id = draw->object_id;
            triangle->primitive_id = face->primitive_id;
            ink->instance = draw;
            ink->colored = mesh->vertex_colors != NULL;
            ink->face = mesh->face_colors ? mesh->face_colors[f] : (NtRgba){255,255,255,255};
            for (unsigned j = 0; j < 3; ++j) {
                const NtSpatialVertex *vertex = &mesh->vertices[face->indices[j]];
                const NtResult status = corner_view(options,draw,memo,face->indices[j],&triangle->view[j]);
                if (status != NT_RESULT_OK) return status;
                ink->uv[j] = vertex->uv;
                ink->colors[j] = mesh->vertex_colors ? mesh->vertex_colors[face->indices[j]] :
                                                       (NtRgba){255,255,255,255};
            }
            ink->normal = face_normal(triangle->view);
            const NtResult status = face_bounds(&options->projection,triangle->view,&scene->bounds[index]);
            if (status != NT_RESULT_OK) return status;
        }
    }
    *at = index;
    return NT_RESULT_OK;
}

static uint8_t modulate(uint8_t first, uint8_t last)
{
    return (uint8_t)(((unsigned)first*last+127)/255);
}

/* A triangle under a sample. Its weights are pairs of doubles first; the exact ones are worked out when a value needs them. */
typedef struct Weights {
    const NtSpatialProjection *projection;
    NtSpatialScreenRatio screen;
    const NtVec3 *view;
    bool quickly, exactly;
    NtSpatialQuick quick;
    NtSpatialWeights exact;
} Weights;

/* The weighted mean of the corners' values, correctly rounded whichever arithmetic finds it. */
static double mean(Weights *weights, double a, double b, double c)
{
    if (a == b && b == c) return a+0.0;             /* The weights are over their own sum. */
    double value;
    if (weights->quickly && nt_spatial_quick_mean(&weights->quick,a,b,c,&value)) return value;
    if (!weights->exactly) {
        (void)nt_spatial_ray_weights(weights->projection,weights->screen,weights->view,&weights->exact);
        weights->exactly = true;
    }
    NtSpatialExact sum;
    nt_spatial_weighted(&weights->exact,a,b,c,&sum);
    return nt_spatial_exact_quotient(&sum,&weights->exact.divisor);
}

typedef struct BinRange { size_t x0, x1, y0, y1; bool empty; } BinRange;

/* The bins a triangle's bounds can reach, widened by a sample for rounding. */
static BinRange bin_range(const RasterScene *scene, NtCellSize size, size_t index)
{
    const NtSpatialScreenBounds *bounds = &scene->bounds[index];
    if (bounds->empty) return (BinRange){.empty=true};
    const double left = ((bounds->minimum.x+1)*size.columns-1)/2-1, right = ((bounds->maximum.x+1)*size.columns-1)/2+1;
    const double top = ((1-bounds->maximum.y)*size.rows-1)/2-1, bottom = ((1-bounds->minimum.y)*size.rows-1)/2+1;
    if (!(right >= 0) || !(bottom >= 0) || !(left < size.columns) || !(top < size.rows)) return (BinRange){.empty=true};
    BinRange range = {0};
    range.x0 = left > 0 ? (size_t)left/BIN_SAMPLES : 0;
    range.y0 = top > 0 ? (size_t)top/BIN_SAMPLES : 0;
    range.x1 = right < size.columns-1 ? (size_t)right/BIN_SAMPLES : scene->bins_x-1;
    range.y1 = bottom < size.rows-1 ? (size_t)bottom/BIN_SAMPLES : scene->bins_y-1;
    if (range.x1 >= scene->bins_x) range.x1 = scene->bins_x-1;
    if (range.y1 >= scene->bins_y) range.y1 = scene->bins_y-1;
    return range;
}

static NtResult bin_scene(const NtAllocator *allocator, RasterScene *scene, NtCellSize size)
{
    if (!scene->count || !size.columns || !size.rows || scene->count > UINT32_MAX) return NT_RESULT_OK;
    scene->bins_x = (size.columns+BIN_SAMPLES-1)/BIN_SAMPLES;
    scene->bins_y = (size.rows+BIN_SAMPLES-1)/BIN_SAMPLES;
    const size_t bins = scene->bins_x*scene->bins_y;
    scene->bin_start = nt_allocate(allocator,(bins+1)*sizeof(uint32_t),NT_ALIGNMENT(uint32_t));
    if (!scene->bin_start) { scene->bins_x = scene->bins_y = 0; return NT_RESULT_ALLOCATION_FAILED; }
    memset(scene->bin_start,0,(bins+1)*sizeof(uint32_t));
    uint64_t total = 0;
    for (size_t i = 0; i < scene->count; ++i) {
        const BinRange range = bin_range(scene,size,i);
        if (range.empty) continue;
        for (size_t y = range.y0; y <= range.y1; ++y)
            for (size_t x = range.x0; x <= range.x1; ++x) ++scene->bin_start[y*scene->bins_x+x+1];
        total += (uint64_t)(range.y1-range.y0+1)*(range.x1-range.x0+1);
    }
    /* Keep temporary storage proportional to the triangle and sample counts.
     * A scene of many screen-filling triangles is searched without bins. */
    const uint64_t budget = 16*(uint64_t)scene->count+4*(uint64_t)size.columns*size.rows;
    if (total > budget || total > UINT32_MAX || total > SIZE_MAX/sizeof(uint32_t)) {
        nt_release(allocator,scene->bin_start,(bins+1)*sizeof(uint32_t),NT_ALIGNMENT(uint32_t));
        scene->bin_start = NULL;
        scene->bins_x = scene->bins_y = 0;
        return NT_RESULT_OK;
    }
    for (size_t b = 0; b < bins; ++b) scene->bin_start[b+1] += scene->bin_start[b];
    scene->bin_entries = (size_t)total;
    if (!total) return NT_RESULT_OK;
    scene->bin_items = nt_allocate(allocator,(size_t)total*sizeof(uint32_t),NT_ALIGNMENT(uint32_t));
    uint32_t *cursor = nt_allocate(allocator,bins*sizeof(uint32_t),NT_ALIGNMENT(uint32_t));
    if (!scene->bin_items || !cursor) {
        nt_release(allocator,cursor,bins*sizeof(uint32_t),NT_ALIGNMENT(uint32_t));
        return NT_RESULT_ALLOCATION_FAILED;
    }
    memcpy(cursor,scene->bin_start,bins*sizeof(uint32_t));
    for (size_t i = 0; i < scene->count; ++i) {
        const BinRange range = bin_range(scene,size,i);
        if (range.empty) continue;
        for (size_t y = range.y0; y <= range.y1; ++y)
            for (size_t x = range.x0; x <= range.x1; ++x)
                scene->bin_items[cursor[y*scene->bins_x+x]++] = (uint32_t)i;
    }
    nt_release(allocator,cursor,bins*sizeof(uint32_t),NT_ALIGNMENT(uint32_t));
    return NT_RESULT_OK;
}

static NtRgba modulate_color(NtRgba a, NtRgba b)
{
    return (NtRgba){modulate(a.red,b.red),modulate(a.green,b.green),modulate(a.blue,b.blue),
                    modulate(a.alpha,b.alpha)};
}

static uint8_t channel(double value)
{
    return value <= 0 ? 0 : value >= 255 ? 255 : (uint8_t)(value+.5);
}

static NtRgba mix_color(NtRgba a, NtRgba b, double t)
{
    return (NtRgba){channel(a.red+(b.red-(double)a.red)*t),channel(a.green+(b.green-(double)a.green)*t),
                    channel(a.blue+(b.blue-(double)a.blue)*t),channel(a.alpha+(b.alpha-(double)a.alpha)*t)};
}

static double linear_light(uint8_t encoded)
{
    const double c = encoded/255.0;
    return c <= .04045 ? c/12.92 : nt_pow((c+.055)/1.055,2.4);
}

static uint8_t encoded_light(double linear)
{
    const double c = linear <= .0031308 ? linear*12.92 : 1.055*nt_pow(linear,1/2.4)-.055;
    return channel(c*255);
}

/* Flat light on the side of the face that looks at the viewer. */
static NtRgba lit(const Build *build, NtRgba color, NtVec3 normal, NtVec3 view, NtVec3 *facing)
{
    const bool perspective = build->options->projection.kind == NT_SPATIAL_PERSPECTIVE;
    const double away = perspective ? normal.x*view.x+normal.y*view.y+normal.z*view.z : -normal.z;
    if (away > 0) normal = (NtVec3){-normal.x,-normal.y,-normal.z};
    *facing = normal;
    if (!build->lit || (!normal.x && !normal.y && !normal.z)) return color;
    const double cosine = normal.x*build->to_light.x+normal.y*build->to_light.y+normal.z*build->to_light.z;
    const double ambient = build->options->light.ambient;
    const double level = ambient+(1-ambient)*(cosine > 0 ? cosine : 0);
    return (NtRgba){encoded_light(linear_light(color.red)*level),encoded_light(linear_light(color.green)*level),
                    encoded_light(linear_light(color.blue)*level),color.alpha};
}

/* Keep the fragment if it can still be seen at this sample. */
static void push(Build *build, size_t at, const Layer *layer)
{
    NtSpatialRasterSample *solid = &build->raster->pixels[at];
    if (solid->covered && layer->depth >= solid->depth) return;
    Layer *layers = build->layers ? &build->layers[at*build->cap] : NULL;
    uint32_t count = build->counts ? build->counts[at] : 0;
    if (layer->color.alpha == 255) {
        *solid = (NtSpatialRasterSample){.color=layer->color,.owner=layer->owner,.covered=true,.object_id=layer->object_id,.primitive_id=layer->primitive_id,
                                         .depth=layer->depth,.uv=layer->uv};
        uint32_t kept = 0;
        /* An earlier fragment at the same depth stays in front. */
        while (kept < count && layers[kept].depth <= layer->depth) ++kept;
        if (build->counts) build->counts[at] = (uint8_t)kept;
        return;
    }
    if (!layers) return;
    uint32_t slot = count;
    while (slot && layers[slot-1].depth > layer->depth) --slot;
    if (slot == build->cap) return;
    const uint32_t last = count < build->cap ? count : build->cap-1;
    for (uint32_t i = last; i > slot; --i) layers[i] = layers[i-1];
    layers[slot] = *layer;
    if (count < build->cap) build->counts[at] = (uint8_t)(count+1);
}

/* A shade callback that returns alpha zero discards the fragment. Without
 * one a transparent fragment still covers its sample geometrically. */
static NtResult finish_fragment(const Build *build, NtSpatialFragment *fragment, bool *keep)
{
    *keep = true;
    if (!build->options->shade) return NT_RESULT_OK;
    NtRgba color = fragment->color;
    const NtResult status = build->options->shade(build->options->shade_user,fragment,&color);
    fragment->color = color;
    *keep = color.alpha != 0;
    return status;
}

static NtResult triangle_layer(const Build *build, const RasterScene *scene, NtCellPoint sample, size_t index,
                               Weights *weights, Layer *out, bool *keep)
{
    const TriangleInk *ink = &scene->inks[index];
    const NtSpatialMeshInstance *draw = ink->instance;
    const NtVec3 *view = scene->triangles[index].view;
    const NtPoint uv = {
        mean(weights,ink->uv[0].x,ink->uv[1].x,ink->uv[2].x),
        mean(weights,ink->uv[0].y,ink->uv[1].y,ink->uv[2].y)};
    NtRgba color = modulate_color(draw->tint,ink->face);
    if (ink->colored) {
        const NtRgba *c = ink->colors;
        color = modulate_color(color,(NtRgba){
            channel(mean(weights,c[0].red,c[1].red,c[2].red)),
            channel(mean(weights,c[0].green,c[1].green,c[2].green)),
            channel(mean(weights,c[0].blue,c[1].blue,c[2].blue)),
            channel(mean(weights,c[0].alpha,c[1].alpha,c[2].alpha))});
    }
    if (draw->texture) {
        NtRgba texel;
        const NtResult status = nt_image_sample(draw->texture,draw->sampling,uv.x,uv.y,&texel);
        if (status != NT_RESULT_OK) return status;
        color = modulate_color(color,texel);
    }
    NtSpatialFragment fragment = {
        .kind=NT_SPATIAL_TRIANGLE, .object_id=draw->object_id,
        .primitive_id=scene->triangles[index].primitive_id, .sample=sample,
        .depth=mean(weights,-view[0].z,-view[1].z,-view[2].z), .uv=uv};
    if (build->options->shade)
        fragment.weights = (NtVec3){mean(weights,1,0,0),mean(weights,0,1,0),mean(weights,0,0,1)};
    if (build->options->shade || build->lit)
        fragment.view = (NtVec3){mean(weights,view[0].x,view[1].x,view[2].x),
                                 mean(weights,view[0].y,view[1].y,view[2].y),-fragment.depth};
    fragment.color = lit(build,color,ink->normal,fragment.view,&fragment.normal);
    const NtResult status = finish_fragment(build,&fragment,keep);
    *out = (Layer){fragment.depth,fragment.color,draw->owner,fragment.object_id,fragment.primitive_id,uv};
    return status;
}

/* The triangles under a sample, nearest first, as far as doubles are certain of them: which are hit, and in what order.
 * More than this many in one place, or a doubt, and the exact search takes over. */
enum { QUICK_HITS = 24 };
typedef struct Hit { double low, high; size_t index; } Hit;

static size_t certain_hits(const Build *build, const RasterScene *scene, NtSpatialScreenRatio screen,
                           const uint32_t *candidates, size_t count, Hit *hits, bool *complete)
{
    const NtSpatialProjection *projection = &build->options->projection;
    const NtSpatialScreen rounded = {.x=screen.numerator.x/screen.denominator.x,
                                     .y=screen.numerator.y/screen.denominator.y};
    size_t found = 0;
    *complete = false;
    for (size_t at = 0; at < count; ++at) {
        const size_t i = candidates ? candidates[at] : at;
        if (nt_spatial_outside(&scene->bounds[i],rounded)) continue;
        const NtSpatialEstimate estimate = nt_spatial_estimate(projection,screen,scene->triangles[i].view);
        if (estimate.miss) continue;
        if (!estimate.hit || !estimate.ranged) return 0;
        if (estimate.high < projection->near_depth || estimate.low > projection->far_depth) continue;
        if (estimate.low < projection->near_depth || estimate.high > projection->far_depth || found == QUICK_HITS) return 0;
        size_t slot = found++;
        for (; slot && hits[slot-1].low > estimate.low; --slot) hits[slot] = hits[slot-1];
        hits[slot] = (Hit){estimate.low,estimate.high,i};
    }
    /* Two whose depths may be the same are for the exact arithmetic, with everything behind them. */
    double deepest = -INFINITY;
    for (size_t i = 0; i < found; ++i) {
        if (hits[i].high > deepest) deepest = hits[i].high;
        if (i+1 < found && hits[i+1].low <= deepest) return i;
    }
    *complete = true;
    return found;
}

/* Peel triangles nearest first until an opaque one closes the sample.
 * Translucent ones past the layer cap are passed over, not kept. */
static NtResult triangles(Build *build, const RasterScene *scene, NtSpatialScreenRatio screen,
                          NtCellPoint sample, size_t at)
{
    const uint32_t *candidates = NULL;
    size_t count = scene->count;
    if (scene->bin_start) {
        const size_t bin = ((size_t)sample.y/BIN_SAMPLES)*scene->bins_x+(size_t)sample.x/BIN_SAMPLES;
        count = scene->bin_start[bin+1]-scene->bin_start[bin];
        if (!count) return NT_RESULT_OK;    /* Where every bin is empty there are no items to point into. */
        candidates = scene->bin_items+scene->bin_start[bin];
    }
    const NtSpatialProjection *projection = &build->options->projection;
    Hit hits[QUICK_HITS];
    bool complete;
    const size_t certain = certain_hits(build,scene,screen,candidates,count,hits,&complete);
    Weights weights = {.projection=projection,.screen=screen};
    for (size_t i = 0; i < certain; ++i) {
        Layer layer;
        bool keep;
        weights.view = scene->triangles[hits[i].index].view;
        weights.quickly = nt_spatial_quick_weights(projection,screen,weights.view,&weights.quick);
        weights.exactly = false;
        const NtResult status = triangle_layer(build,scene,sample,hits[i].index,&weights,&layer,&keep);
        if (status != NT_RESULT_OK) return status;
        if (keep) push(build,at,&layer);
        if (keep && layer.color.alpha == 255) return NT_RESULT_OK;
    }
    if (complete) return NT_RESULT_OK;

    /* The exact search goes on behind the last certain one. */
    NtSpatialExact depth, floor_depth, floor_divisor;
    size_t index, floor_index = 0;
    bool peeled = certain != 0;
    if (peeled) {
        const NtVec3 *view = scene->triangles[hits[certain-1].index].view;
        (void)nt_spatial_ray_weights(projection,screen,view,&weights.exact);
        nt_spatial_weighted(&weights.exact,-view[0].z,-view[1].z,-view[2].z,&floor_depth);
        nt_spatial_exact_copy(&floor_divisor,&weights.exact.divisor);
        floor_index = hits[certain-1].index;
    }
    while (nt_spatial_nearest_candidate(projection,screen,scene->triangles,scene->bounds,candidates,count,
               peeled ? &floor_depth : NULL,peeled ? &floor_divisor : NULL,floor_index,&index,&weights.exact,&depth)) {
        Layer layer;
        bool keep;
        weights.view = scene->triangles[index].view;
        weights.quickly = nt_spatial_quick_weights(projection,screen,weights.view,&weights.quick);
        weights.exactly = true;
        const NtResult status = triangle_layer(build,scene,sample,index,&weights,&layer,&keep);
        if (status != NT_RESULT_OK) return status;
        if (keep) push(build,at,&layer);
        if (keep && layer.color.alpha == 255) break;
        nt_spatial_exact_copy(&floor_depth,&depth);
        nt_spatial_exact_copy(&floor_divisor,&weights.exact.divisor);
        floor_index = index;
        peeled = true;
    }
    return NT_RESULT_OK;
}

static double sample_x(const Build *build, double screen)
{
    return ((screen+1)*build->raster->size.columns-1)/2;
}

static double sample_y(const Build *build, double screen)
{
    return ((1-screen)*build->raster->size.rows-1)/2;
}

static NtResult place(Build *build, NtSpatialFragment *fragment, NtOwnerToken owner)
{
    const NtCellSize size = build->raster->size;
    if (!contains(size,fragment->sample.x,fragment->sample.y)) return NT_RESULT_OK;
    bool keep;
    const NtResult status = finish_fragment(build,fragment,&keep);
    if (status != NT_RESULT_OK || !keep) return status;
    const Layer layer = {fragment->depth,fragment->color,owner,fragment->object_id,fragment->primitive_id,{0,0}};
    push(build,(size_t)fragment->sample.y*size.columns+(size_t)fragment->sample.x,&layer);
    return NT_RESULT_OK;
}

static NtResult draw_segment(Build *build, const NtSpatialLines *set, size_t index, NtVec3 a, NtVec3 b,
                             NtRgba first, NtRgba last)
{
    const NtSpatialProjection *projection = &build->options->projection;
    bool visible;
    NtSpatialClippedSegment clip;
    a.z += set->depth_bias;
    b.z += set->depth_bias;
    NtResult status = nt_spatial_clip_segment(projection,a,b,&visible,&clip);
    if (status != NT_RESULT_OK || !visible) return status;
    const double x0 = sample_x(build,clip.first.projected.screen.x), y0 = sample_y(build,clip.first.projected.screen.y);
    const double dx = sample_x(build,clip.last.projected.screen.x)-x0;
    const double dy = sample_y(build,clip.last.projected.screen.y)-y0;
    const double d0 = clip.first.projected.depth, d1 = clip.last.projected.depth;
    const double span = fmax(fabs(dx),fabs(dy));
    const int64_t steps = span < (double)INT32_MAX ? (int64_t)ceil(span) : INT32_MAX;
    const bool perspective = projection->kind == NT_SPATIAL_PERSPECTIVE;
    NtCellPoint previous = {INT32_MIN,INT32_MIN};
    for (int64_t k = 0; k <= steps; ++k) {
        const double t = steps ? (double)k/(double)steps : 0;
        const NtCellPoint sample = {(int32_t)floor(x0+dx*t+.5),(int32_t)floor(y0+dy*t+.5)};
        if (sample.x == previous.x && sample.y == previous.y) continue;
        previous = sample;
        /* Depth and attributes are linear in 1/depth across a perspective screen. */
        double along = t, depth = d0+(d1-d0)*t;
        if (perspective && d0 > 0 && d1 > 0 && d0 != d1) {
            const double inverse = (1-t)/d0+t/d1;
            depth = 1/inverse;
            along = (t/d1)/inverse;
        }
        const double weight = clip.first.weights.y+(clip.last.weights.y-clip.first.weights.y)*along;
        NtSpatialFragment fragment = {
            .kind=NT_SPATIAL_LINE, .object_id=set->object_id, .primitive_id=index, .sample=sample,
            .depth=depth, .weights={1-weight,weight,0}, .color=mix_color(first,last,weight)};
        fragment.view = (NtVec3){a.x+(b.x-a.x)*weight,a.y+(b.y-a.y)*weight,-depth};
        status = place(build,&fragment,set->owner);
        if (status != NT_RESULT_OK) return status;
    }
    return NT_RESULT_OK;
}

static NtResult draw_lines(Build *build, const NtSpatialLines *set)
{
    const size_t stride = set->strip ? 1 : 2;
    for (size_t i = 0; i+1 < set->count; i += stride) {
        NtVec3 a, b;
        NtResult status = view_position(build->options,set->transform,set->points[i],&a);
        if (status == NT_RESULT_OK) status = view_position(build->options,set->transform,set->points[i+1],&b);
        if (status == NT_RESULT_OK)
            status = draw_segment(build,set,i/stride,a,b,set->colors ? set->colors[i] : set->color,
                                  set->colors ? set->colors[i+1] : set->color);
        if (status != NT_RESULT_OK) return status;
    }
    return NT_RESULT_OK;
}

static NtResult draw_points(Build *build, const NtSpatialPoints *set)
{
    const NtSpatialProjection *projection = &build->options->projection;
    const NtCellSize size = build->raster->size;
    for (size_t i = 0; i < set->count; ++i) {
        NtVec3 view;
        NtResult status = view_position(build->options,set->transform,set->points[i],&view);
        if (status != NT_RESULT_OK) return status;
        view.z += set->depth_bias;
        bool visible;
        NtSpatialProjected projected;
        status = nt_spatial_project(projection,view,&visible,&projected);
        if (status != NT_RESULT_OK) return status;
        if (!visible) continue;
        const double cx = sample_x(build,projected.screen.x), cy = sample_y(build,projected.screen.y);
        const double reach = projection->half_width*(projection->kind == NT_SPATIAL_PERSPECTIVE ? projected.depth : 1);
        double radius = set->radius+(reach > 0 ? set->world_radius*size.columns/(2*reach) : 0);
        if (radius > size.columns+(double)size.rows) radius = size.columns+(double)size.rows;
        NtSpatialFragment fragment = {
            .kind=NT_SPATIAL_POINT, .object_id=set->object_id, .primitive_id=i, .depth=projected.depth,
            .view=view, .weights={1,0,0}};
        const NtRgba color = set->colors ? set->colors[i] : set->color;
        int64_t left = (int64_t)ceil(cx-radius), right = (int64_t)floor(cx+radius);
        int64_t top = (int64_t)ceil(cy-radius), bottom = (int64_t)floor(cy+radius);
        const bool single = radius <= 0 || left > right || top > bottom;
        if (left < 0) left = 0;
        if (top < 0) top = 0;
        if (right >= size.columns) right = (int64_t)size.columns-1;
        if (bottom >= size.rows) bottom = (int64_t)size.rows-1;
        if (single) {
            fragment.sample = (NtCellPoint){(int32_t)floor(cx+.5),(int32_t)floor(cy+.5)};
            fragment.color = color;
            status = place(build,&fragment,set->owner);
            if (status != NT_RESULT_OK) return status;
            continue;
        }
        for (int64_t y = top; y <= bottom; ++y) for (int64_t x = left; x <= right; ++x) {
            if ((x-cx)*(x-cx)+(y-cy)*(y-cy) > radius*radius) continue;
            fragment.sample = (NtCellPoint){(int32_t)x,(int32_t)y};
            fragment.color = color;
            status = place(build,&fragment,set->owner);
            if (status != NT_RESULT_OK) return status;
        }
    }
    return NT_RESULT_OK;
}

/* Mix each sample's layers back to front over its opaque fragment. */
static NtResult resolve(Build *build)
{
    const NtSpatialRasterOptions *options = build->options;
    const size_t count = sample_count(build->raster->size);
    /* A dissolve draws per sample and per layer, as the canvas does. */
    const bool dissolve = options->composite && options->composite->blend == NT_BLEND_DISSOLVE;
    NtCompositeOptions local = dissolve ? *options->composite : (NtCompositeOptions){0};
    const NtCompositeOptions *composite = dissolve ? &local : options->composite;
    for (size_t at = 0; at < count; ++at) {
        NtSpatialRasterSample *sample = &build->raster->pixels[at];
        const uint32_t layers = build->counts ? build->counts[at] : 0;
        NtRgba color = options->background;
        if (sample->covered) {
            if (dissolve) local.sample_index = options->composite->sample_index+(uint64_t)at;
            const NtResult status = nt_rgba_composite(color,sample->color,composite,&color);
            if (status != NT_RESULT_OK) return status;
        }
        for (uint32_t i = layers; i-- > 0;) {
            if (dissolve)
                local.sample_index = options->composite->sample_index+(uint64_t)at+((uint64_t)i+1)*(uint64_t)count;
            const NtResult status = nt_rgba_composite(color,build->layers[at*build->cap+i].color,composite,&color);
            if (status != NT_RESULT_OK) return status;
        }
        if (layers) {
            const Layer *front = &build->layers[at*build->cap];
            *sample = (NtSpatialRasterSample){.color=color,.owner=front->owner,.covered=true,.object_id=front->object_id,.primitive_id=front->primitive_id,
                                              .depth=front->depth,.uv=front->uv};
        } else sample->color = color;
    }
    return NT_RESULT_OK;
}

static NtResult render(Build *build, const RasterScene *scene)
{
    const NtSpatialRasterOptions *options = build->options;
    const NtCellSize size = build->raster->size;
    const size_t count = sample_count(size);
    for (size_t at = 0; at < count; ++at) build->raster->pixels[at] = (NtSpatialRasterSample){0};
    NtSpatialScreenRatio screen = {.denominator={.x=size.columns,.y=size.rows}};
    for (uint32_t y = 0; scene->count && size.columns && y < size.rows; ++y) {
        screen.numerator.y = (double)size.rows-2*(double)y-1;
        for (uint32_t x = 0; x < size.columns; ++x) {
            screen.numerator.x = 2*(double)x+1-size.columns;
            const NtResult status = triangles(build,scene,screen,(NtCellPoint){(int32_t)x,(int32_t)y},
                                              (size_t)y*size.columns+x);
            if (status != NT_RESULT_OK) return status;
        }
    }
    for (size_t i = 0; count && i < options->line_count; ++i) {
        const NtResult status = draw_lines(build,&options->lines[i]);
        if (status != NT_RESULT_OK) return status;
    }
    for (size_t i = 0; count && i < options->point_count; ++i) {
        const NtResult status = draw_points(build,&options->points[i]);
        if (status != NT_RESULT_OK) return status;
    }
    return resolve(build);
}

static bool opaque_colors(const NtRgba *colors, size_t count)
{
    for (size_t i = 0; colors && i < count; ++i) if (colors[i].alpha != 255) return false;
    return true;
}

/* Layer storage is only paid for when something can be translucent. */
static bool may_be_translucent(const NtSpatialRasterOptions *options, const NtSpatialMeshInstance *instances,
                               size_t count)
{
    if (options->shade) return true;
    for (size_t i = 0; i < count; ++i) {
        const NtSpatialMesh *mesh = instances[i].mesh;
        if (instances[i].tint.alpha != 255 || instances[i].texture ||
            !opaque_colors(mesh->vertex_colors,mesh->vertex_count) ||
            !opaque_colors(mesh->face_colors,mesh->face_count)) return true;
    }
    for (size_t i = 0; i < options->line_count; ++i) {
        const NtSpatialLines *set = &options->lines[i];
        if (set->colors ? !opaque_colors(set->colors,set->count) : set->color.alpha != 255) return true;
    }
    for (size_t i = 0; i < options->point_count; ++i) {
        const NtSpatialPoints *set = &options->points[i];
        if (set->colors ? !opaque_colors(set->colors,set->count) : set->color.alpha != 255) return true;
    }
    return false;
}

static NtResult prepare_light(const NtSpatialRasterOptions *options, Build *build)
{
    NtVec3 direction = options->light.direction;
    if (!direction.x && !direction.y && !direction.z) return NT_RESULT_OK;
    if (options->camera && !options->light.view_space) {
        const NtSpatialCamera *camera = options->camera;
        direction = (NtVec3){
            direction.x*camera->right.x+direction.y*camera->right.y+direction.z*camera->right.z,
            direction.x*camera->up.x+direction.y*camera->up.y+direction.z*camera->up.z,
            direction.x*camera->backward.x+direction.y*camera->backward.y+direction.z*camera->backward.z};
    }
    const NtVec3 toward = unit((NtVec3){-direction.x,-direction.y,-direction.z});
    build->to_light = toward;
    build->lit = toward.x || toward.y || toward.z;
    return NT_RESULT_OK;
}

NtResult nt_spatial_rasterize(const NtAllocator *allocator, const NtSpatialRasterOptions *options,
                              const NtSpatialMeshInstance *instances, size_t count, NtSpatialRaster **out)
{
    NtAllocator resolved;
    if (!options || !out || (count && !instances) || !nt_allocator_get(allocator,&resolved))
        return NT_RESULT_INVALID_ARGUMENT;
    const NtCellSize size = options->samples;
    const uint32_t limit = (uint32_t)INT32_MAX+1;
    if (size.columns > limit || size.rows > limit ||
        (size.columns && size.rows > (SIZE_MAX/sizeof(NtSpatialRasterSample))/size.columns))
        return NT_RESULT_OUT_OF_RANGE;
    const size_t samples = sample_count(size);
    if (options->sample_limit && samples > options->sample_limit) return NT_RESULT_OUT_OF_RANGE;
    fenv_t saved;
    NtResult status = nt_spatial_begin_projection(&options->projection,&saved);
    if (status != NT_RESULT_OK) return status;
    RasterScene scene = {0};
    status = nt_spatial_end_projection(&saved,validate_scene(options,instances,count,&scene.count));
    if (status != NT_RESULT_OK) return status;

    NtSpatialRaster *raster = nt_allocate(&resolved,sizeof(*raster),NT_ALIGNMENT(NtSpatialRaster));
    if (!raster) return NT_RESULT_ALLOCATION_FAILED;
    *raster = (NtSpatialRaster){.allocator=resolved,.size=size,.background=options->background};
    if (samples) raster->pixels = nt_allocate(&resolved,samples*sizeof(raster->pixels[0]),
                                               NT_ALIGNMENT(NtSpatialRasterSample));
    status = samples && !raster->pixels ? NT_RESULT_ALLOCATION_FAILED : scene_storage(&resolved,&scene);
    Build build = {.options=options,.raster=raster};
    size_t layer_bytes = 0;
    if (status == NT_RESULT_OK && samples && may_be_translucent(options,instances,count)) {
        build.cap = options->layers ? options->layers : 4;
        if (samples > SIZE_MAX/sizeof(Layer)/build.cap) status = NT_RESULT_OUT_OF_RANGE;
        else {
            layer_bytes = samples*build.cap*sizeof(Layer);
            build.layers = nt_allocate(&resolved,layer_bytes,NT_ALIGNMENT(Layer));
            build.counts = nt_allocate(&resolved,samples,1);
            if (!build.layers || !build.counts) status = NT_RESULT_ALLOCATION_FAILED;
            else memset(build.counts,0,samples);
        }
    }
    if (status == NT_RESULT_OK) {
        status = nt_spatial_begin_projection(&options->projection,&saved);
        if (status == NT_RESULT_OK) {
            status = prepare_scene(&resolved,options,instances,count,&scene);
            if (status == NT_RESULT_OK) status = bin_scene(&resolved,&scene,size);
            if (status == NT_RESULT_OK) status = prepare_light(options,&build);
            if (status == NT_RESULT_OK) status = render(&build,&scene);
            status = nt_spatial_end_projection(&saved,status);
        }
    }
    nt_release(&resolved,build.counts,samples,1);
    nt_release(&resolved,build.layers,layer_bytes,NT_ALIGNMENT(Layer));
    release_scene(&resolved,&scene);
    if (status == NT_RESULT_OK) *out = raster;
    else nt_spatial_raster_destroy(raster);
    return status;
}

NtCellSize nt_spatial_raster_cell_size(const NtSpatialRaster *raster)
{
    const NtCellSize size = nt_spatial_raster_size(raster);
    return (NtCellSize){(size.columns+1)/2,(size.rows+3)/4};
}

static const NtSpatialRasterSample *tile_sample(const NtSpatialRaster *raster, NtCellPoint cell,
                                                 unsigned offset, NtCellPoint *position)
{
    const int64_t x = 2*(int64_t)cell.x+offset%2, y = 4*(int64_t)cell.y+offset/2;
    if (!contains(raster->size,x,y)) return NULL;
    if (position) *position = (NtCellPoint){(int32_t)x,(int32_t)y};
    return &raster->pixels[(size_t)y*raster->size.columns+(size_t)x];
}

NtResult nt_spatial_raster_cell_hit(const NtSpatialRaster *raster, NtCellPoint cell,
                                    bool *found, NtSpatialCellHit *out)
{
    if (!raster || !found || !out) return NT_RESULT_INVALID_ARGUMENT;
    if (!contains(nt_spatial_raster_cell_size(raster),cell.x,cell.y)) return NT_RESULT_OUT_OF_RANGE;
    static const unsigned by_distance[8] = {2,3,4,5,0,1,6,7};
    for (unsigned i = 0; i < 8; ++i) {
        NtCellPoint position;
        const NtSpatialRasterSample *sample = tile_sample(raster,cell,by_distance[i],&position);
        if (sample && sample->covered) {
            *out = (NtSpatialCellHit){.sample_position=position,.sample=*sample};
            *found = true;
            return NT_RESULT_OK;
        }
    }
    *found = false;
    return NT_RESULT_OK;
}

static bool sample_options_valid(NtSampleOptions options)
{
    return nt_sampling_valid(options.mode) && nt_average_valid(options.average);
}

static NtResult raster_cell(const NtSpatialRaster *raster, NtCellPoint cell, NtSampleOptions mode,
                             NtSampledCell *out)
{
    NtCellSamples tile;
    for (unsigned i = 0; i < 8; ++i) {
        tile.background[i] = raster->background;
        const NtSpatialRasterSample *sample = tile_sample(raster,cell,i,NULL);
        tile.pixels[i] = sample ? (NtCanvasPixel){.color=sample->color,.owner=sample->owner,.covered=sample->covered} :
                                 (NtCanvasPixel){.color=raster->background};
    }
    fenv_t saved;
    if (!nt_begin_standard_fp(&saved)) return NT_RESULT_OUT_OF_RANGE;
    return nt_spatial_end_projection(&saved,nt_cell_sample_with(&tile,mode,out));
}

NtResult nt_spatial_raster_frame(const NtSpatialRaster *raster, NtSamplingMode mode,
                                 const NtAllocator *allocator, NtFrame **out)
{
    return nt_spatial_raster_frame_with(raster,(NtSampleOptions){.mode=mode,.average=NT_AVERAGE_LINEAR},allocator,out);
}

NtResult nt_spatial_raster_frame_with(const NtSpatialRaster *raster, NtSampleOptions mode,
                                      const NtAllocator *allocator, NtFrame **out)
{
    if (!raster || !out || !sample_options_valid(mode)) return NT_RESULT_INVALID_ARGUMENT;
    const NtCellSize size = nt_spatial_raster_cell_size(raster);
    NtFrame *frame;
    NtResult status = nt_frame_create(allocator,size,&frame);
    if (status != NT_RESULT_OK) return status;
    for (uint32_t y = 0; size.columns && y < size.rows && status == NT_RESULT_OK; ++y) {
        for (uint32_t x = 0; x < size.columns && status == NT_RESULT_OK; ++x) {
            const NtCellPoint cell = {(int32_t)x,(int32_t)y};
            NtSampledCell sampled;
            status = raster_cell(raster,cell,mode,&sampled);
            if (status == NT_RESULT_OK) status = nt_frame_write_sampled_cell(frame,cell,&sampled);
        }
    }
    if (status == NT_RESULT_OK) *out = frame;
    else nt_frame_destroy(frame);
    return status;
}

NtResult nt_spatial_raster_paint(const NtSpatialRaster *raster, NtPaintContext *paint,
                                 NtCellPoint origin, NtSamplingMode mode)
{
    return nt_spatial_raster_paint_with(raster,paint,origin,(NtSampleOptions){.mode=mode,.average=NT_AVERAGE_LINEAR});
}

NtResult nt_spatial_raster_paint_with(const NtSpatialRaster *raster, NtPaintContext *paint,
                                      NtCellPoint origin, NtSampleOptions mode)
{
    if (!raster || !paint || !sample_options_valid(mode)) return NT_RESULT_INVALID_ARGUMENT;
    const NtCellSize size = nt_spatial_raster_cell_size(raster);
    const NtCellRect clip = nt_paint_clip(paint);
    const int64_t left = origin.x > clip.origin.x ? origin.x : clip.origin.x;
    const int64_t top = origin.y > clip.origin.y ? origin.y : clip.origin.y;
    const int64_t raster_right = (int64_t)origin.x+size.columns;
    const int64_t raster_bottom = (int64_t)origin.y+size.rows;
    const int64_t limit = (int64_t)INT32_MAX+1;
    const int64_t clip_end_x = (int64_t)clip.origin.x+clip.size.columns;
    const int64_t clip_end_y = (int64_t)clip.origin.y+clip.size.rows;
    const int64_t clip_right = clip_end_x < limit ? clip_end_x : limit;
    const int64_t clip_bottom = clip_end_y < limit ? clip_end_y : limit;
    const int64_t right = raster_right < clip_right ? raster_right : clip_right;
    const int64_t bottom = raster_bottom < clip_bottom ? raster_bottom : clip_bottom;
    for (int64_t y = top; left < right && y < bottom; ++y) {
        for (int64_t x = left; x < right; ++x) {
            const NtCellPoint cell = {(int32_t)(x-origin.x),(int32_t)(y-origin.y)};
            NtSampledCell sampled;
            NtResult status = raster_cell(raster,cell,mode,&sampled);
            if (status != NT_RESULT_OK) return status;
            if (!sampled.style.foreground.alpha && !sampled.style.background.alpha) continue;
            status = nt_surface_write_glyph(paint->surface,(NtCellPoint){(int32_t)x,(int32_t)y},
                    (NtByteView){sampled.glyph,sampled.glyph_size},1,sampled.style,paint->owner,true);
            if (status != NT_RESULT_OK) return status;
        }
    }
    return NT_RESULT_OK;
}
