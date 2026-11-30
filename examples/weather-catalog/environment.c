/* The study's environment: a sky field of <nocturne/sky.h> (solid, or the
 * scene's style) under the study starfield, drawn by the SDK backdrop into
 * the scene's layer raster so that stars and simulated weather share each
 * sample's fragment list. The stars keep the SDK's formulas and project
 * through the scene's own camera, which may be orthographic. */
#include "scene.h"

#include <nocturne/sky.h>

typedef struct Stars { NtSky *sky; const Scene *scene; } Stars;

static NtResult star_cell(void *user, const NtBackdropView *view, int32_t x, int32_t y, int32_t z, uint32_t k, NtStar *out)
{
    return nt_sky_study_star(((const Stars *)user)->sky, view, x, y, z, k, out);
}

static NtResult star_look(void *user, const NtBackdropView *view, const NtStar *star, double distance, double depth,
                          NtStarLook *out)
{
    return nt_sky_study_look(((const Stars *)user)->sky, view, star, distance, depth, out);
}

/* The scene projection, truncated to whole samples. */
static NtResult star_project(void *user, const NtBackdropView *view, const NtCameraPose *camera, NtVec3 world,
                             bool *visible, double *x, double *y, double *depth)
{
    (void)view; (void)camera;
    const Stars *s = user;
    double p[3];
    *visible = false;
    const double point[3] = {world.x, world.y, world.z};
    if (!scene_project(s->scene, point, p) || !(fabs(p[0]) < 1e9 && fabs(p[1]) < 1e9))
        return NT_RESULT_OK;
    *x = (double)(int)p[0];
    *y = (double)(int)p[1];
    *depth = p[2];
    *visible = true;
    return NT_RESULT_OK;
}

NtResult environment_draw(const Scene *scene, NtLayerRaster *raster)
{
    static const char *const styles[] = {"solid", "linear", "plasma", "wave", "caustic", "contours"};
    if (scene->env_style < 0 || scene->env_style > 5) return NT_RESULT_INVALID_ARGUMENT;
    const NtSkyOptions o = {
        .set = NT_SKY_SET_BACKGROUND | NT_SKY_SET_SEED | NT_SKY_SET_STAR_COUNT | NT_SKY_SET_STAR_FAR,
        .background = rgb(scene->background), .stars = scene->stars ? NT_SKY_STUDY_STARS : NT_SKY_NO_STARS,
        .seed = scene->scene_seed, .star_count = scene->stars, .star_far = scene->star_far > 0 ? scene->star_far : 150};
    Stars stars = {NULL, scene};
    NtBackdropLayer layers[NT_SKY_LAYERS];
    size_t count = 0;
    NtResult r = nt_sky_create(NULL, styles[scene->env_style], &o, &stars.sky);
    if (r == NT_RESULT_OK) r = nt_sky_layers(stars.sky, layers, &count);
    if (r == NT_RESULT_OK && count > 1) {
        layers[1].stars.star = star_cell;
        layers[1].stars.look = star_look;
        layers[1].stars.project = star_project;
        layers[1].stars.user = &stars;
    }
    const Camera *c = &scene->camera;
    const NtBackdropView view = {
        .size = scene->size, .time = scene->now, .background = rgb(scene->background),
        .camera = {.position = {c->position[0], c->position[1], c->position[2]}, .yaw = c->yaw, .pitch = c->pitch, .roll = c->roll},
        .fov_degrees = c->fov, .near_depth = c->near, .far_depth = c->far, .target = raster};
    if (r == NT_RESULT_OK) r = nt_backdrop_render(layers, count, &view, NULL);
    nt_sky_destroy(stars.sky);
    return r;
}
