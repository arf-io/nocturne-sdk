/* The example's skies, composed from the SDK: the sky fields and starfields
 * of <nocturne/sky.h>, and the window backgrounds with the warp's starfield
 * of <nocturne/window_background_warp.h> for the application skies. This
 * file chooses which and sets the view; every formula is the SDK's. */
#include "camera_sky.h"

#include <nocturne/sky.h>
#include <nocturne/window_background_warp.h>

#include <stdlib.h>
#include <string.h>

static NtRgba rgba(uint32_t rgb) { return (NtRgba){(uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb, 255}; }

struct Sky {
    NtSky *sky;
    NtWindowBackground *background;
    NtBackdropLayer layers[4];
    size_t count;
};

static int application(const SkyOptions *o, Sky *sky)
{
    static const NtWindowBackgroundSampling samplings[] = {NT_WINDOW_BACKGROUND_HALF, NT_WINDOW_BACKGROUND_VERTICAL,
                                                           NT_WINDOW_BACKGROUND_BRAILLE, NT_WINDOW_BACKGROUND_CELL};
    NtWindowBackgroundInfo info;
    const NtWindowPaletteOptions po = {.set = NT_WINDOW_PALETTE_SET_BACKGROUND, .background = rgba(o->background)};
    NtWindowPalette palette;
    /* A blank cell's foreground is its own background, as the sky's cell grid draws it. */
    const NtWindowBackgroundOptions wo = {.sampling = samplings[o->app_sampling], .palette = &palette,
                                          .variant = o->observatory ? NT_WINDOW_BACKGROUND_OBSERVATORY : NT_WINDOW_BACKGROUND_WORKSPACE,
                                          .cell_ink = NT_WINDOW_BACKGROUND_CELL_MATCH};
    if (nt_window_background_info((size_t)o->app_style, &info) || nt_window_palette_prepare(&po, &palette) ||
        nt_window_background_create(NULL, info.name, &wo, &sky->background) ||
        nt_window_background_warp(sky->background, sky->layers))
        return 0;
    /* The warp flies its starfield; every other style twinkles in its cells. */
    sky->count = strcmp(info.name, "warp") ? 1 : NT_WINDOW_WARP_LAYERS;
    return 1;
}

int camera_sky_scene(const SkyOptions *o, NtBackdropView *view, Sky **out)
{
    Sky *sky = calloc(1, sizeof(*sky));
    if (!sky) return 0;
    *view = (NtBackdropView){0};
    view->size = o->size;
    view->time = o->time_us;
    view->background = rgba(o->background);
    view->camera = o->camera;
    view->fov_degrees = o->fov;
    view->near_depth = o->near_depth;
    view->far_depth = o->far_depth;
    if (o->kind == SKY_APPLICATION) {
        if (!application(o, sky)) { camera_sky_free(sky); return 0; }
        *out = sky;
        return 1;
    }
    NtSkyInfo info;
    NtSkyOptions so = {.set = NT_SKY_SET_BACKGROUND | NT_SKY_SET_SAMPLING | NT_SKY_SET_SEED, .background = rgba(o->background),
                       .sampling = o->sampling, .seed = o->seed};
    if (o->kind == SKY_ENVIRONMENT && o->stars) {
        so.stars = NT_SKY_STUDY_STARS;
        so.set |= NT_SKY_SET_STAR_COUNT | NT_SKY_SET_STAR_FAR;
        so.star_count = o->stars;
        so.star_far = o->star_far;
        so.viewport = o->viewport;
        /* The fragment store: six layers, three kept, depth in 1/1024
         * units, duplicates within two units merged. */
        view->raster = (NtLayerRasterOptions){.layers = 6, .kept_layers = 3, .depth_scale = 1024, .merge_depth = 2};
    }
    if (o->kind == SKY_SOURCE) {
        so.stars = NT_SKY_SOURCE_STARS;
        so.set |= NT_SKY_SET_DENSITY | NT_SKY_SET_RADIUS | NT_SKY_SET_EXPOSURE | NT_SKY_SET_TRAIL | NT_SKY_SET_TEXT_LIGHTNESS |
                  NT_SKY_SET_TEXT_CHROMA;
        so.density = o->sky_density;
        so.radius = o->sky_radius;
        so.exposure = o->sky_exposure;
        so.trail_ms = o->trail_ms;
        so.text_lightness = o->text_lightness;
        so.text_chroma = o->text_chroma;
        view->previous = o->previous;
        view->has_previous = o->trail_ms > 0;
    }
    if (nt_sky_info((size_t)o->style, &info) || nt_sky_create(NULL, info.name, &so, &sky->sky) ||
        nt_sky_layers(sky->sky, sky->layers, &sky->count)) {
        camera_sky_free(sky);
        return 0;
    }
    *out = sky;
    return 1;
}

const NtBackdropLayer *camera_sky_layers(const Sky *sky, size_t *count)
{
    *count = sky->count;
    return sky->layers;
}

int camera_sky_render(Sky *sky, const NtBackdropView *view, NtFrame *frame)
{
    return nt_backdrop_render(sky->layers, sky->count, view, frame) == NT_RESULT_OK;
}

void camera_sky_free(Sky *sky)
{
    if (!sky) return;
    nt_sky_destroy(sky->sky);
    nt_window_background_destroy(sky->background);
    free(sky);
}

int camera_sky_app_style(const char *name)
{
    size_t index;
    return nt_window_background_find(name, &index) ? -1 : (int)index;
}

int camera_sky_style(const char *name)
{
    size_t index;
    return nt_sky_find(name, &index) ? -1 : (int)index;
}
