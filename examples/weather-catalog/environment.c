/* The study's environment: the solid background and the default starfield,
 * drawn by the SDK backdrop into the scene's layer raster so that stars and
 * simulated weather share each sample's fragment list, as in the original
 * renderer. The star formulas are the original render.c stars(): a 50-unit
 * lattice around the camera, exposure by distance and a 40 Hz twinkle. */
#include "scene.h"

#include "source/old_math.h"

typedef struct Stars {
    const Scene *scene;
    uint32_t seed;
    double far;
} Stars;

static NtRgba packed_rgb(uint32_t v) { return rgb(v); }

static NtResult solid(void *user, const NtBackdropView *view, double scalar, NtRgba *out)
{
    (void)user; (void)scalar;
    *out = view->background;
    return NT_RESULT_OK;
}

static NtResult star_cell(void *user, const NtBackdropView *view, int32_t x, int32_t y, int32_t z, uint32_t k,
                          NtStar *out)
{
    (void)view;
    const Stars *s = user;
    const double side = 50;
    const uint32_t seed = old_hash(s->seed ^ (uint32_t)x * 0x9e3779b9u ^ (uint32_t)y * 0x85ebca6bu ^
                                   (uint32_t)z * 0xc2b2ae35u);
    *out = (NtStar){.position = {(x + old_random(seed, k, 1)) * side, (y + old_random(seed, k, 2)) * side,
                                 (z + old_random(seed, k, 3)) * side},
                    .luminance = old_random(seed, k, 5), .hue = old_random(seed, k, 6),
                    .phase = old_random(seed, k, 4), .seed = seed};
    return NT_RESULT_OK;
}

static NtResult star_look(void *user, const NtBackdropView *view, const NtStar *star, double unused,
                          double depth, NtStarLook *out)
{
    (void)unused; (void)depth;
    const Stars *s = user;
    const NtVec3 d = {star->position.x - view->camera.position.x, star->position.y - view->camera.position.y,
                      star->position.z - view->camera.position.z};
    const double distance = old_sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    *out = (NtStarLook){0};
    if (distance > s->far || distance < .4) return NT_RESULT_OK;
    double exposure = old_clamp(1 / (.65 + distance * distance / 1800), .12, 1);
    exposure *= old_ease((s->far - distance) / (s->far * .2), 3) * old_ease((distance - .4) / 1.5, 3);
    const double twinkle = .83 + .17 * old_sin(view->time / 1e6 * 40 + star->phase * 360);
    out->color = packed_rgb(old_oklch((int32_t)((.73 + star->luminance * .16) * 1e6), 20000,
                                      (int32_t)((40 + star->hue * 270) * 1000)));
    out->marks[out->mark_count++] = (NtStarMark){.alpha = exposure * twinkle};
    if (exposure > .7) out->marks[out->mark_count++] = (NtStarMark){.dx = 1, .alpha = exposure * .2};
    return NT_RESULT_OK;
}

/* The scene projection, truncated to whole samples as the original pixel
 * writes were. */
static NtResult star_project(void *user, const NtBackdropView *view, const NtCameraPose *camera, NtVec3 world,
                             bool *visible, double *x, double *y, double *depth)
{
    (void)view; (void)camera;
    const Stars *s = user;
    double p[3];
    *visible = false;
    const double point[3] = {world.x, world.y, world.z};
    if (!scene_project(s->scene, TRIG_TABLE, point, p) || !(fabs(p[0]) < 1e9 && fabs(p[1]) < 1e9))
        return NT_RESULT_OK;
    *x = (double)(int)p[0];
    *y = (double)(int)p[1];
    *depth = p[2];
    *visible = true;
    return NT_RESULT_OK;
}

NtResult environment_draw(const Scene *scene, NtLayerRaster *raster)
{
    Stars stars = {scene, scene->scene_seed, scene->star_far > 0 ? scene->star_far : 150};
    NtBackdropLayer layers[2] = {{0}, {0}};
    layers[0].kind = NT_BACKDROP_LAYER_FIELD;
    layers[0].field = scene->env_style ? environment_style(scene->env_style, scene->background) :
        (NtBackdropField){.color = solid, .grid = NT_BACKDROP_SAMPLES, .sampling = NT_SAMPLE_HYBRID,
                          .average = NT_AVERAGE_SRGB};
    layers[1].kind = NT_BACKDROP_LAYER_STARS;
    layers[1].stars = (NtStarfield){.source = NT_STARS_LATTICE, .cell_size = 50, .radius = stars.far,
                                    .per_cell = 1 + scene->stars / 125, .max_extent = 8, .cull = NT_STARS_CUBE,
                                    .output = NT_STARS_DOTS, .star = star_cell, .look = star_look,
                                    .project = star_project, .user = &stars};
    const Camera *c = &scene->camera;
    const NtBackdropView view = {
        .size = scene->size, .time = scene->now, .background = rgb(scene->background),
        .camera = {.position = {c->position[0], c->position[1], c->position[2]}, .yaw = c->yaw, .pitch = c->pitch, .roll = c->roll},
        .fov_degrees = c->fov, .near_depth = c->near, .far_depth = c->far, .target = raster,
        .star_tag = {.owner = STAR_OWNER, .role = NT_LAYER_DETAIL, .priority = 2, .sampling = NT_SAMPLE_BRAILLE}};
    return nt_backdrop_render(layers, scene->stars ? 2 : 1, &view, NULL);
}
