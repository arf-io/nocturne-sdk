#include <nocturne/model_view.h>

#include "canvas_internal.h"
#include "component_internal.h"
#include "model_view_internal.h"
#include "spatial_mesh_internal.h"
#include "spatial_internal.h"

#include <string.h>
#include "nt_math.h"

typedef struct ModelView {
    NtAllocator allocator;
    NtModelViewOptions options;
    NtVec3 center;                 /* Bounds of the posed mesh. */
    double radius;
    NtVec3 *edges;                 /* Six points per face, for the wire modes; the vertices, for the point mode. */
    NtRgba *edge_colors;           /* Their vertex colors, when the mesh has them. */
    size_t edge_points;
    NtModelCamera_ camera;         /* In place of the orbit (nt_model_view_camera_); NULL without one. */
    void *camera_user;
    NtTimeUs camera_until;
    NtTimeUs held;                 /* Time at which reduced motion froze that camera. */
    NtMotionPolicy motion;
    NtSpatialRaster *raster;       /* The last painted frame, kept for hits. */
    /* What that frame was drawn from, when nothing outside the options
     * could have changed it. A paint that would draw the same again (a
     * still camera under a tree that repaints for other reasons) reuses it. */
    bool keyed;
    NtCellSize key_samples;
    NtSpatialCamera key_camera;
    NtSpatialProjection key_projection;
    NtOwnerToken key_owner;
} ModelView;

NT_DECLARE_ALIGNMENT(ModelView);
NT_DECLARE_ALIGNMENT(NtVec3);
NT_DECLARE_ALIGNMENT(NtRgba);
NT_DECLARE_ALIGNMENT(NtSpatialLines);
NT_DECLARE_ALIGNMENT(NtSpatialPoints);

NtModelViewOptions nt_model_view_options(const NtSpatialMesh *mesh)
{
    return (NtModelViewOptions){
        .mesh = mesh, .tint = {255,255,255,255}, .azimuth = .7, .elevation = .35,
        .light = {.direction={.35,-.5,-.8},.ambient=.3,.view_space=true}, .sample = {.mode=NT_SAMPLE_BRAILLE,.average=NT_AVERAGE_LINEAR}};
}

static bool identity_requested(const NtSpatialTransform *transform)
{
    static const NtSpatialTransform zero;
    return !memcmp(transform,&zero,sizeof(zero));
}

static NtSpatialTransform pose(const NtModelViewOptions *options)
{
    return identity_requested(&options->transform) ? nt_spatial_transform_identity() : options->transform;
}

static bool valid_options(const NtModelViewOptions *options)
{
    const double pole = 0x1.921fb54442d18p+0;
    return options->mesh && options->draw >= NT_MODEL_FACES && options->draw <= NT_MODEL_POINTS &&
           options->sample.mode >= NT_SAMPLE_CELL && options->sample.mode <= NT_SAMPLE_HYBRID &&
           nt_average_valid(options->sample.average) &&
           isfinite(options->azimuth) && isfinite(options->elevation) && fabs(options->elevation) <= pole &&
           isfinite(options->distance) && options->distance >= 0 &&
           isfinite(options->field_of_view) && options->field_of_view >= 0 && options->field_of_view < 3 &&
           isfinite(options->turn_per_second) && isfinite(options->point_radius) && options->point_radius >= 0 &&
           (!options->line_count || options->lines) && (!options->point_count || options->points) &&
           options->layers <= 16 && nt_spatial_finite_vec(options->light.direction) &&
           options->light.ambient >= 0 && options->light.ambient <= 1;
}

/* Reject what the raster would refuse on every frame, at set time. */
static NtResult valid_inputs(const NtModelViewOptions *options)
{
    NtResult status = NT_RESULT_OK;
    if (options->custom_camera) {
        NtVec3 unused;
        bool visible;
        NtSpatialProjected projected;
        status = nt_spatial_camera_to_view(&options->camera,options->camera.position,&unused);
        if (status == NT_RESULT_OK)
            status = nt_spatial_project(&options->projection,(NtVec3){0,0,-1},&visible,&projected);
    }
    if (status == NT_RESULT_OK && options->texture) {
        NtRgba texel;
        status = nt_image_sample(options->texture,options->texture_sampling,0,0,&texel);
    }
    if (status == NT_RESULT_OK && options->composite) {
        NtRgba mixed;
        status = nt_rgba_composite((NtRgba){0,0,0,255},(NtRgba){255,255,255,128},options->composite,&mixed);
    }
    return status;
}

static void release_geometry(ModelView *view)
{
    nt_release(&view->allocator,view->edges,view->edge_points*sizeof(NtVec3),NT_ALIGNMENT(NtVec3));
    nt_release(&view->allocator,view->edge_colors,view->edge_points*sizeof(NtRgba),NT_ALIGNMENT(NtRgba));
    view->edges = NULL;
    view->edge_colors = NULL;
    view->edge_points = 0;
}

/* Bounds of the posed mesh, and the points a wire or point mode draws. */
static NtResult prepare(ModelView *view, const NtModelViewOptions *options, ModelView *out)
{
    ModelView next = *view;
    next.options = *options;
    next.keyed = false;
    next.camera = NULL;
    next.camera_user = NULL;
    next.edges = NULL;
    next.edge_colors = NULL;
    next.edge_points = 0;
    const NtSpatialMesh *mesh = options->mesh;
    const NtSpatialTransform transform = pose(options);
    NtVec3 low = {0}, high = {0};
    for (size_t i = 0; i < mesh->vertex_count; ++i) {
        NtVec3 point;
        const NtResult status = nt_spatial_transform_point(&transform,mesh->vertices[i].position,&point);
        if (status != NT_RESULT_OK) return status;
        if (!i) low = high = point;
        low = (NtVec3){fmin(low.x,point.x),fmin(low.y,point.y),fmin(low.z,point.z)};
        high = (NtVec3){fmax(high.x,point.x),fmax(high.y,point.y),fmax(high.z,point.z)};
    }
    next.center = (NtVec3){(low.x+high.x)/2,(low.y+high.y)/2,(low.z+high.z)/2};
    const NtVec3 half = {(high.x-low.x)/2,(high.y-low.y)/2,(high.z-low.z)/2};
    next.radius = sqrt(half.x*half.x+half.y*half.y+half.z*half.z);
    if (!isfinite(next.radius)) return NT_RESULT_OUT_OF_RANGE;
    if (!(next.radius > 0)) next.radius = 1;
    const bool wire = options->draw == NT_MODEL_WIRE || options->draw == NT_MODEL_FACES_AND_WIRE;
    if (wire && mesh->face_count) {
        if (mesh->face_count > SIZE_MAX/sizeof(NtVec3)/6) return NT_RESULT_OUT_OF_RANGE;
        next.edge_points = mesh->face_count*6;
        next.edges = nt_allocate(&view->allocator,next.edge_points*sizeof(NtVec3),NT_ALIGNMENT(NtVec3));
        if (mesh->vertex_colors)
            next.edge_colors = nt_allocate(&view->allocator,next.edge_points*sizeof(NtRgba),NT_ALIGNMENT(NtRgba));
        if (!next.edges || (mesh->vertex_colors && !next.edge_colors)) {
            nt_release(&view->allocator,next.edges,next.edge_points*sizeof(NtVec3),NT_ALIGNMENT(NtVec3));
            nt_release(&view->allocator,next.edge_colors,next.edge_points*sizeof(NtRgba),NT_ALIGNMENT(NtRgba));
            return NT_RESULT_ALLOCATION_FAILED;
        }
        for (size_t f = 0; f < mesh->face_count; ++f)
            for (unsigned j = 0; j < 3; ++j) {
                const uint32_t a = mesh->faces[f].indices[j], b = mesh->faces[f].indices[(j+1)%3];
                next.edges[f*6+j*2] = mesh->vertices[a].position;
                next.edges[f*6+j*2+1] = mesh->vertices[b].position;
                if (next.edge_colors) {
                    next.edge_colors[f*6+j*2] = mesh->vertex_colors[a];
                    next.edge_colors[f*6+j*2+1] = mesh->vertex_colors[b];
                }
            }
    } else if (options->draw == NT_MODEL_POINTS && mesh->vertex_count) {
        next.edges = nt_allocate(&view->allocator,mesh->vertex_count*sizeof(NtVec3),NT_ALIGNMENT(NtVec3));
        if (!next.edges) return NT_RESULT_ALLOCATION_FAILED;
        next.edge_points = mesh->vertex_count;
        for (size_t i = 0; i < mesh->vertex_count; ++i) next.edges[i] = mesh->vertices[i].position;
    }
    *out = next;
    return NT_RESULT_OK;
}

/* Fill a bounded axis; otherwise take the preferred extent. */
static uint32_t fit_extent(uint32_t value, NtExtentRange range)
{
    if (range.bounded) return range.max;
    return value < range.min ? range.min : value;
}

static NtResult measure(const void *value, NtMeasureContext *context, NtConstraints bounds, NtCellSize *out)
{
    if (nt_measure_child_count(context)) return NT_RESULT_INVALID_ARGUMENT;
    const NtCellSize wanted = ((const ModelView *)value)->options.preferred;
    *out = (NtCellSize){fit_extent(wanted.columns ? wanted.columns : 40,bounds.columns),
                        fit_extent(wanted.rows ? wanted.rows : 20,bounds.rows)};
    return NT_RESULT_OK;
}

static NtResult layout(const void *value, NtLayoutContext *context, NtCellSize assigned)
{
    (void)value;
    (void)assigned;
    return nt_layout_child_count(context) ? NT_RESULT_INVALID_ARGUMENT : NT_RESULT_OK;
}

/* The time at which reduced motion froze the view. A policy changed between
 * two updates reaches a paint first, so both look. */
static void hold(ModelView *view, NtTimeUs now, NtMotionPolicy motion)
{
    if (motion != NT_MOTION_FULL && view->motion == NT_MOTION_FULL) view->held = now;
    view->motion = motion;
}

static NtResult update(void *value, NtUpdateInfo info, NtUpdateReply *reply)
{
    ModelView *view = value;
    const NtModelViewOptions *options = &view->options;
    hold(view,info.now,info.motion);
    const bool moves = view->camera || (!options->custom_camera && options->turn_per_second);
    if (!moves || info.motion != NT_MOTION_FULL) return NT_RESULT_OK;
    const NtTimeUs step = options->frame_us ? options->frame_us : 33000;
    const bool rests = view->camera && info.now > view->camera_until;
    if (!rests && step <= UINT64_MAX-info.now) reply->next = (NtDeadline){.scheduled=true,.at=info.now+step};
    reply->invalidate = NT_INVALIDATE_PAINT;
    return NT_RESULT_OK;
}

static double distance_between(NtVec3 a, NtVec3 b)
{
    const double x = a.x-b.x, y = a.y-b.y, z = a.z-b.z;
    return sqrt(x*x+y*y+z*z);
}

/* The camera and projection for one frame of a given sample extent. */
static NtResult frame_view(const ModelView *view, NtCellSize samples, NtTimeUs now, NtMotionPolicy motion,
                           NtSpatialCamera *camera, NtSpatialProjection *projection)
{
    const NtModelViewOptions *options = &view->options;
    if (options->custom_camera) {
        *camera = options->camera;
        *projection = options->projection;
        return NT_RESULT_OK;
    }
    const double aspect = samples.rows ? (double)samples.columns/samples.rows : 1;
    const double field = options->field_of_view > 0 ? options->field_of_view : .7;
    const double slope = nt_tan(field/2), narrow = aspect < 1 ? aspect : 1;
    const double radius = view->radius;
    double distance, near_depth;
    NtResult status;
    if (view->camera) {
        status = view->camera(view->camera_user,motion == NT_MOTION_FULL ? now : view->held,camera);
        if (status != NT_RESULT_OK) return status;
        distance = distance_between(camera->position,view->center);
        near_depth = radius*.001;
    } else {
        distance = options->distance;
        if (!(distance > 0))
            distance = options->orthographic ? radius*3 : radius/nt_sin(nt_atan(slope*narrow))*1.04;
        double azimuth = options->azimuth;
        if (motion == NT_MOTION_FULL) azimuth += options->turn_per_second*((double)now/1e6);
        status = nt_spatial_camera_orbit(view->center,distance,fmod(azimuth,6.283185307179586),
                                         options->elevation,camera);
        if (status != NT_RESULT_OK) return status;
        near_depth = distance > radius*1.5 ? distance-radius*1.5 : distance*.01;
    }
    if (options->orthographic) {
        const double half = radius*1.04/narrow;
        *projection = (NtSpatialProjection){.kind=NT_SPATIAL_ORTHOGRAPHIC,.half_width=half*aspect,.half_height=half,
                                            .near_depth=near_depth,.far_depth=distance+radius*1.5};
    } else {
        *projection = (NtSpatialProjection){.kind=NT_SPATIAL_PERSPECTIVE,.half_width=slope*aspect,.half_height=slope,
                                            .near_depth=near_depth,.far_depth=distance+radius*1.5};
    }
    return NT_RESULT_OK;
}

static bool same_vec(NtVec3 a, NtVec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; }

static bool same_view(const ModelView *view, NtCellSize samples, const NtSpatialCamera *camera,
                      const NtSpatialProjection *projection, NtOwnerToken owner)
{
    const NtSpatialCamera *c = &view->key_camera;
    const NtSpatialProjection *p = &view->key_projection;
    return view->key_samples.columns == samples.columns && view->key_samples.rows == samples.rows &&
        view->key_owner == owner && same_vec(c->position,camera->position) && same_vec(c->right,camera->right) &&
        same_vec(c->up,camera->up) && same_vec(c->backward,camera->backward) && c->tolerance == camera->tolerance &&
        p->kind == projection->kind && p->half_width == projection->half_width && p->half_height == projection->half_height &&
        p->near_depth == projection->near_depth && p->far_depth == projection->far_depth;
}

static NtResult paint(const void *value, NtPaintContext *context, NtCellSize assigned)
{
    /* The view is never defined const; paint refreshes its hit cache. */
    ModelView *view = (ModelView *)(uintptr_t)value;
    const NtModelViewOptions *options = &view->options;
    NtSpatialRaster *kept = view->keyed ? view->raster : NULL;
    if (!kept) nt_spatial_raster_destroy(view->raster);
    view->raster = NULL;
    view->keyed = false;
    NtResult status = NT_RESULT_OK;
    if (!assigned.columns || !assigned.rows) { nt_spatial_raster_destroy(kept); return NT_RESULT_OK; }
    if (assigned.columns > UINT32_MAX/2 || assigned.rows > UINT32_MAX/4) { nt_spatial_raster_destroy(kept); return NT_RESULT_OUT_OF_RANGE; }
    const NtCellSize samples = {assigned.columns*2,assigned.rows*4};
    NtSpatialCamera camera;
    NtSpatialRasterOptions raster = {
        .camera = &camera, .samples = samples, .background = options->background,
        .light = options->light, .layers = options->layers, .composite = options->composite,
        .shade = options->shade, .shade_user = options->shade_user};
    hold(view,nt_paint_time(context),nt_paint_motion(context));
    status = frame_view(view,samples,nt_paint_time(context),nt_paint_motion(context),
                        &camera,&raster.projection);
    if (status != NT_RESULT_OK) { nt_spatial_raster_destroy(kept); return status; }
    /* A callback, a texture or caller-owned line and point sets can change
     * without the options changing, so those frames are always drawn. */
    const bool stable = !options->shade && !options->texture && !options->line_count && !options->point_count;
    if (kept && stable && same_view(view,samples,&camera,&raster.projection,context->owner)) {
        view->raster = kept;
        view->keyed = true;
        return nt_spatial_raster_paint_with(view->raster,context,(NtCellPoint){0,0},options->sample);
    }
    nt_spatial_raster_destroy(kept);
    const NtSpatialTransform transform = pose(options);
    const NtRgba tint = options->tint.alpha ? options->tint : (NtRgba){255,255,255,255};
    const NtRgba wire = options->wire.alpha ? options->wire : tint;
    const NtSpatialMeshInstance instance = {
        .mesh = options->mesh, .transform = &transform, .object_id = 1, .owner = context->owner,
        .tint = tint, .texture = options->texture, .sampling = options->texture_sampling};
    enum { EXTRA = 1 };
    const double bias = view->radius*.004;
    NtSpatialLines edges = {.points = view->edges, .count = view->edge_points, .color = wire,
        .colors = options->wire.alpha ? NULL : view->edge_colors,
        .depth_bias = options->draw == NT_MODEL_FACES_AND_WIRE ? bias : 0, .transform = &transform,
        .object_id = 1, .owner = context->owner};
    NtSpatialPoints vertices = {.color = wire, .radius = options->point_radius, .transform = &transform,
        .object_id = 1, .owner = context->owner};
    NtSpatialLines *lines = NULL;
    NtSpatialPoints *points = NULL;
    const NtSpatialMesh *mesh = options->mesh;
    const bool wired = options->draw == NT_MODEL_WIRE || options->draw == NT_MODEL_FACES_AND_WIRE;
    const bool dotted = options->draw == NT_MODEL_POINTS;
    const size_t line_count = options->line_count+(wired ? EXTRA : 0);
    const size_t point_count = options->point_count+(dotted ? EXTRA : 0);
    if (line_count) {
        lines = nt_allocate(&view->allocator,line_count*sizeof(*lines),NT_ALIGNMENT(NtSpatialLines));
        if (!lines) return NT_RESULT_ALLOCATION_FAILED;
        if (options->line_count) memcpy(lines,options->lines,options->line_count*sizeof(*lines));
        if (wired) lines[options->line_count] = edges;
    }
    if (point_count) {
        points = nt_allocate(&view->allocator,point_count*sizeof(*points),NT_ALIGNMENT(NtSpatialPoints));
        if (!points) status = NT_RESULT_ALLOCATION_FAILED;
        else {
            if (options->point_count) memcpy(points,options->points,options->point_count*sizeof(*points));
            if (dotted) {
                vertices.points = view->edges;
                vertices.count = view->edge_points;
                vertices.colors = options->wire.alpha ? NULL : mesh->vertex_colors;
                points[options->point_count] = vertices;
            }
        }
    }
    raster.lines = lines;
    raster.line_count = line_count;
    raster.points = points;
    raster.point_count = point_count;
    const bool faces = options->draw == NT_MODEL_FACES || options->draw == NT_MODEL_FACES_AND_WIRE;
    if (status == NT_RESULT_OK)
        status = nt_spatial_rasterize(view->allocator.allocate ? &view->allocator : NULL,&raster,&instance,
                                      faces ? 1 : 0,&view->raster);
    if (status == NT_RESULT_OK && stable) {
        view->keyed = true;
        view->key_samples = samples;
        view->key_camera = camera;
        view->key_projection = raster.projection;
        view->key_owner = context->owner;
    }
    if (status == NT_RESULT_OK)
        status = nt_spatial_raster_paint_with(view->raster,context,(NtCellPoint){0,0},options->sample);
    nt_release(&view->allocator,points,point_count*sizeof(*points),NT_ALIGNMENT(NtSpatialPoints));
    nt_release(&view->allocator,lines,line_count*sizeof(*lines),NT_ALIGNMENT(NtSpatialLines));
    return status;
}

static void dispose(void *value)
{
    ModelView *view = value;
    const NtAllocator allocator = view->allocator;
    nt_spatial_raster_destroy(view->raster);
    release_geometry(view);
    nt_release(&allocator,view,sizeof(*view),NT_ALIGNMENT(ModelView));
}

static const NtComponentOps model_ops = {.measure=measure,.layout=layout,.update=update,.paint=paint,.event=NULL,.dispose=dispose};

NtResult nt_model_view_mount(NtTree *tree, NtNodeId parent, NtMountOptions mount,
                             const NtModelViewOptions *options, NtNodeId *out)
{
    if (!tree || !out || !options) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    if (!valid_options(options)) return NT_RESULT_INVALID_ARGUMENT;
    const NtResult inputs = valid_inputs(options);
    if (inputs != NT_RESULT_OK) return inputs;
    if (!nt_node_null(parent)) {
        const NtResult result = nt_node_validate(tree,parent);
        if (result != NT_RESULT_OK) return result;
    }
    tree->busy = true;
    ModelView *state = nt_allocate(&tree->allocator,sizeof(*state),NT_ALIGNMENT(ModelView));
    NtResult result = state ? NT_RESULT_OK : NT_RESULT_ALLOCATION_FAILED;
    if (state) {
        *state = (ModelView){.allocator = tree->allocator,.motion = NT_MOTION_FULL};
        result = prepare(state,options,state);
        if (result != NT_RESULT_OK) nt_release(&tree->allocator,state,sizeof(*state),NT_ALIGNMENT(ModelView));
    }
    tree->busy = false;
    if (result != NT_RESULT_OK) return result;
    NtNodeId node;
    result = nt_tree_mount(tree,parent,&model_ops,state,mount,&node);
    if (result == NT_RESULT_OK) *out = node;
    else {
        tree->busy = true;
        dispose(state);
        tree->busy = false;
    }
    return result;
}

static NtResult model_node(const NtTree *tree, NtNodeId node, NtNode **out)
{
    const NtResult result = nt_node_validate(tree,node);
    if (result != NT_RESULT_OK) return result;
    NtNode *mount = &tree->nodes[node.slot];
    if (mount->ops.paint != paint) return NT_RESULT_INVALID_ARGUMENT;
    *out = mount;
    return NT_RESULT_OK;
}

NtResult nt_model_view_set(NtTree *tree, NtNodeId node, const NtModelViewOptions *options)
{
    if (!tree || !options) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    NtNode *mount;
    NtResult result = model_node(tree,node,&mount);
    if (result != NT_RESULT_OK) return result;
    if (!valid_options(options)) return NT_RESULT_INVALID_ARGUMENT;
    result = valid_inputs(options);
    if (result != NT_RESULT_OK) return result;
    ModelView *state = mount->state, next;
    tree->busy = true;
    result = prepare(state,options,&next);
    if (result == NT_RESULT_OK) {
        release_geometry(state);
        *state = next;
    }
    tree->busy = false;
    if (result != NT_RESULT_OK) return result;
    mount->updated = false; /* A new turn rate reschedules on the next tick. */
    nt_tree_dirty(tree,NT_INVALIDATE_PAINT);
    return NT_RESULT_OK;
}

NtResult nt_model_view_camera_(NtTree *tree, NtNodeId node, NtModelCamera_ camera, void *user, NtTimeUs until)
{
    if (!tree || !camera) return NT_RESULT_INVALID_ARGUMENT;
    if (tree->busy) return NT_RESULT_WRONG_PHASE;
    NtNode *mount;
    const NtResult result = model_node(tree,node,&mount);
    if (result != NT_RESULT_OK) return result;
    ModelView *state = mount->state;
    if (state->options.custom_camera) return NT_RESULT_INVALID_ARGUMENT;
    state->camera = camera;
    state->camera_user = user;
    state->camera_until = until;
    mount->updated = false;
    nt_tree_dirty(tree,NT_INVALIDATE_PAINT);
    return NT_RESULT_OK;
}

NtResult nt_model_view_hit(const NtTree *tree, NtNodeId node, NtCellPoint cell, bool *found,
                           NtSpatialCellHit *out)
{
    if (!tree || !found || !out) return NT_RESULT_INVALID_ARGUMENT;
    NtNode *mount;
    const NtResult result = model_node(tree,node,&mount);
    if (result != NT_RESULT_OK) return result;
    const ModelView *state = mount->state;
    const NtCellSize size = nt_spatial_raster_cell_size(state->raster);
    if (!state->raster || cell.x < 0 || cell.y < 0 || (uint32_t)cell.x >= size.columns ||
        (uint32_t)cell.y >= size.rows) {
        *found = false;
        return NT_RESULT_OK;
    }
    return nt_spatial_raster_cell_hit(state->raster,cell,found,out);
}
