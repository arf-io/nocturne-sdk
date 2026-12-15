/* The living sky: the SDK's backdrop engine under a slowly drifting camera.
 *
 * Two layers, both the SDK's own: a field (an aurora in the colours of the
 * story, sampled at half-cell height, or the SDK's stock haze sky field)
 * and a lattice starfield projected in three dimensions, so stars at
 * different depths slide past each other when the camera turns. */
#include "nk_sky.h"

#include <nocturne/numeric.h>
#include <nocturne/sky.h>

#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { HUES = 48, LEVELS = 32, GRID_W = 64, GRID_H = 24, HUE_STEPS = 4096 };

struct NkSky {
    NtTree *tree;
    NtNodeId node;
    NtBackdropLayer layers[3];
    NtBackdropOptions options;
    NtStarHash far_hash, near_hash;
    NkSpring yaw, pitch;
    double heading;
    NtRgba lut[HUES][LEVELS];
    NtRgba lut_ink;
    int lut_story;
    float level[GRID_H + 1][GRID_W + 1], hue[GRID_H + 1][GRID_W + 1];
    double energy;
    NtVec3 stream;
    double haze, haze_turn, roam;
    NtSky *haze_sky;                /* the SDK's haze field, while there is a haze */
    NtSkyOptions haze_options;
    NkSpring energy_spring;
    NtTimeUs now;
    /* For a host that draws the sky: the stars last handed over, and what they were made from. */
    bool hosted;
    float *stars;
    size_t star_room;
    struct { int64_t home[3]; double cell, reach; uint32_t per_cell; NtRgba bright, ink; int story; bool made; } star_key;
};

static void build_lut(NkSky *sky)
{
    const NkStory *story = nk_now();
    for (int h = 0; h < HUES; ++h) {
        const NtRgba tint = nk_ramp(story, (double)h / HUES);
        for (int l = 0; l < LEVELS; ++l)
            sky->lut[h][l] = nk_mix(story->ink, tint, 0.62 * (double)l / (LEVELS - 1));
    }
    sky->lut_ink = story->ink;
}

static NtResult field_scalar(void *user, const NtBackdropView *view, NtBackdropSample sample, double *out)
{
    const NkSky *sky = user;
    const double w = view->size.columns ? (double)view->size.columns : 1.0;
    const double h = view->size.rows ? (double)view->size.rows : 1.0;
    double gx = (sample.x + sample.width * 0.5) / w * GRID_W, gy = (sample.y + sample.height * 0.5) / h * GRID_H;
    if (gx < 0) gx = 0;
    if (gy < 0) gy = 0;
    if (gx > GRID_W - 0.001) gx = GRID_W - 0.001;
    if (gy > GRID_H - 0.001) gy = GRID_H - 0.001;
    const int ix = (int)gx, iy = (int)gy;
    const double fx = gx - ix, fy = gy - iy;
#define BILERP(grid) ((grid[iy][ix] * (1 - fx) + grid[iy][ix + 1] * fx) * (1 - fy) + \
                      (grid[iy + 1][ix] * (1 - fx) + grid[iy + 1][ix + 1] * fx) * fy)
    const double level = BILERP(sky->level), hue = BILERP(sky->hue);
#undef BILERP
    /* One number carries both: the whole part is the hue band, the fraction the level. */
    *out = floor(nk_clamp(hue, 0.0, 0.9999) * HUE_STEPS) + nk_clamp(level, 0.0, 0.999);
    return NT_RESULT_OK;
}

static NtResult field_color(void *user, const NtBackdropView *view, double scalar, NtRgba *out)
{
    const NkSky *sky = user;
    (void)view;
    const double hue = fmod(floor(scalar), HUE_STEPS) / HUE_STEPS * HUES;
    const int h0 = (int)hue % HUES, h1 = (h0 + 1) % HUES;
    const double hf = hue - floor(hue);
    const double level = (scalar - floor(scalar)) * (LEVELS - 1);
    const int l0 = (int)level, l1 = l0 + 1 < LEVELS ? l0 + 1 : l0;
    const double lf = level - l0;
    double rgb[3];
    for (int k = 0; k < 3; ++k) {
        const uint8_t *a = &sky->lut[h0][l0].red, *b = &sky->lut[h1][l0].red;
        const uint8_t *c = &sky->lut[h0][l1].red, *d = &sky->lut[h1][l1].red;
        const double low = a[k] + (b[k] - a[k]) * hf, high = c[k] + (d[k] - c[k]) * hf;
        rgb[k] = low + (high - low) * lf;
    }
    *out = (NtRgba){(uint8_t)(rgb[0] + 0.5), (uint8_t)(rgb[1] + 0.5), (uint8_t)(rgb[2] + 0.5), 255};
    return NT_RESULT_OK;
}

static NtResult star_look(void *user, const NtBackdropView *view, const NtStar *star, double distance, double depth,
                          NtStarLook *out)
{
    const NkSky *sky = user;
    (void)depth;
    const NkStory *story = nk_now();
    (void)view;
    /* The twinkle is the layer's (NtStarfield.style.twinkle): the SDK scales
     * these marks, and the streak, by each star's own light. */
    const double near = 1.0 - nk_clamp(distance / 90.0, 0.0, 1.0);
    const double alpha = nk_clamp((0.7 + 0.6 * star->luminance * star->luminance) * (0.8 + 0.5 * near), 0.0, 1.0);
    const NtRgba tint = nk_mix(story->bright, nk_ramp(story, star->hue), 0.32);
    memset(out, 0, sizeof *out);
    out->color = tint;
    out->mark_count = 1;
    out->marks[0] = (NtStarMark){0, 0, alpha * (0.55 + 0.45 * sky->energy), 0, true, NT_STAR_MARK_ALWAYS};
    if (star->luminance > 0.62 && near > 0.12) {
        /* The brighter ones get a glyph instead of a dot: a point, a star,
         * and for the few brightest and nearest a four-pointed one. */
        out->marks[0].dot = false;
        out->marks[0].scalar = star->luminance > 0.965 && near > 0.4 ? 0x2726 : star->luminance > 0.88 ? 0x22c6 : 0x00b7;
        out->marks[0].alpha = nk_clamp(alpha * 1.3, 0.0, 1.0);
    }
    /* A streak behind a star that is streaming: longer and brighter the
     * nearer it passes. */
    if (sky->layers[1].stars.drift.trail_us) out->trail_alpha = nk_clamp(alpha * (0.35 + 0.65 * near), 0.0, 1.0);
    return NT_RESULT_OK;
}

static NtResult star_at(void *user, const NtBackdropView *view, int32_t cx, int32_t cy, int32_t cz, uint32_t index,
                        NtStar *out)
{
    NkSky *sky = user;
    const NtResult result = nt_star_hash(&sky->far_hash, view, cx, cy, cz, index, out);
    const double size = sky->layers[1].stars.cell_size;
    out->position = (NtVec3){(cx + out->position.x) * size, (cy + out->position.y) * size, (cz + out->position.z) * size};
    return result;
}

/* ---- the sky as numbers ---------------------------------------------- */

static float unit_channel(uint8_t v) { return (float)v / 255.0f; }

/* The stars of the lattice cells around at, the place of the camera in the lattice: the homes, light and colours the
 * backdrop gives them, out to reach from anywhere in the camera's cell. They are gone through again only when the
 * camera has come to another cell or the colours have changed. A home is told from the corner of that cell, so that it
 * stays a small number, and as exact, wherever the camera has come to. */
static void hand_over_stars(NkSky *sky, const double at[3], double reach)
{
    const NkStory *story = nk_now();
    const NtStarfield *field = &sky->layers[1].stars;
    const double size = field->cell_size;
    const int64_t wide = (int64_t)(reach / size) + 1;
    int64_t home[3];
    for (int k = 0; k < 3; ++k) home[k] = (int64_t)floor(at[k] / size);
    if (sky->star_key.made && !memcmp(home, sky->star_key.home, sizeof home) && sky->star_key.cell == size && sky->star_key.reach == reach &&
        sky->star_key.per_cell == field->per_cell && sky->star_key.story == nk_story_index() &&
        !memcmp(&sky->star_key.bright, &story->bright, sizeof story->bright) && !memcmp(&sky->star_key.ink, &story->ink, sizeof story->ink))
        return;
    const size_t side = (size_t)(2 * wide + 1), room = side * side * side * field->per_cell * NK_STAR_NUMBERS;
    if (room > sky->star_room) {
        float *grown = realloc(sky->stars, room * sizeof *grown);
        if (!grown) return;
        sky->stars = grown;
        sky->star_room = room;
    }
    size_t n = 0;
    for (int64_t z = -wide; z <= wide; ++z)
        for (int64_t y = -wide; y <= wide; ++y)
            for (int64_t x = -wide; x <= wide; ++x) {
                /* How far apart the cell and the camera's are at their nearest. */
                const double gap[3] = {fmax(fabs((double)x) - 1, 0), fmax(fabs((double)y) - 1, 0), fmax(fabs((double)z) - 1, 0)};
                if ((gap[0] * gap[0] + gap[1] * gap[1] + gap[2] * gap[2]) * size * size >= reach * reach) continue;
                for (uint32_t i = 0; i < field->per_cell; ++i) {
                    NtStar star;
                    if (nt_star_hash(&sky->far_hash, NULL, (int32_t)(home[0] + x), (int32_t)(home[1] + y), (int32_t)(home[2] + z), i,
                                     &star) != NT_RESULT_OK) continue;
                    const NtRgba tint = nk_mix(story->bright, nk_ramp(story, star.hue), 0.32);
                    /* How long its twinkle is: the backdrop's own hash of the star's phase and seed. */
                    const double longer = nt_hash32((uint32_t)(star.phase * 4294967295.0) ^ star.seed * 0x9e3779b1u) / 4294967296.0;
                    float *out = sky->stars + n;
                    out[0] = (float)(((double)x + star.position.x) * size);
                    out[1] = (float)(((double)y + star.position.y) * size);
                    out[2] = (float)(((double)z + star.position.z) * size);
                    out[3] = (float)star.luminance; out[4] = (float)star.phase; out[5] = (float)longer;
                    out[6] = (float)((uint32_t)tint.red << 16 | (uint32_t)tint.green << 8 | tint.blue);
                    n += NK_STAR_NUMBERS;
                }
            }
    memcpy(sky->star_key.home, home, sizeof home);
    sky->star_key.cell = size;
    sky->star_key.reach = reach;
    sky->star_key.per_cell = field->per_cell;
    sky->star_key.bright = story->bright;
    sky->star_key.story = nk_story_index();
    const bool repaper = !sky->star_key.made || memcmp(&sky->star_key.ink, &story->ink, sizeof story->ink);
    sky->star_key.ink = story->ink;
    sky->star_key.made = true;
    nk_app_part(NK_PART_STARS, sky->stars, n);

    if (!repaper || !sky->haze_sky) return;
    /* The haze's colours over this background, asked of the SDK's own field: every third degree of hue, half its levels. */
    enum { HAZE_HUES = 120, HAZE_LEVELS = 17 };
    static float table[2 + HAZE_HUES * HAZE_LEVELS * 3];
    table[0] = HAZE_HUES;
    table[1] = HAZE_LEVELS;
    for (int h = 0; h < HAZE_HUES; ++h)
        for (int l = 0; l < HAZE_LEVELS; ++l) {
            NtRgba c = story->ink;
            (void)nt_sky_field_color(sky->haze_sky, &sky->options.view, h * 30.0 + 0.999 * l / (HAZE_LEVELS - 1), &c);
            float *out = table + 2 + (h * HAZE_LEVELS + l) * 3;
            out[0] = unit_channel(c.red); out[1] = unit_channel(c.green); out[2] = unit_channel(c.blue);
        }
    nk_app_part(NK_PART_HAZE, table, sizeof table / sizeof *table);
}

static void hand_over(NkSky *sky, double t)
{
    const NkStory *story = nk_now();
    const NtBackdropView *view = &sky->options.view;
    const NtStarfield *field = &sky->layers[1].stars;
    const bool still = nk_app_reduced();
    if (still) t = 0.0;         /* less motion asked for: one still sky */
    NtVec3 right = {1, 0, 0}, up = {0, 1, 0}, forward = {0, 0, 1};
    (void)nt_camera_pose_basis(&view->camera, NULL, &right, &up, &forward);
    const NtVec3 go = field->drift.velocity, eye = view->camera.position;
    const double trail = fmin((double)field->drift.trail_us / 1e6, t);
    /* A drift carries the lattice as a whole, as the backdrop has it: the camera goes the other way through its cells. The
     * backdrop draws the cells its radius touches, so a star of theirs can be most of a cell further away. */
    const double at[3] = {eye.x - go.x * t, eye.y - go.y * t, eye.z - go.z * t}, size = field->cell_size, reach = field->radius + size;
    hand_over_stars(sky, at, reach);
    double home[3];
    for (int k = 0; k < 3; ++k) home[k] = (double)sky->star_key.home[k] * sky->star_key.cell - at[k];
    const float numbers[NK_SKY_NUMBERS] = {
        (float)right.x, (float)right.y, (float)right.z, (float)up.x, (float)up.y, (float)up.z,
        (float)forward.x, (float)forward.y, (float)forward.z,
        (float)tan(view->fov_degrees * 3.14159265358979323846 / 360.0), (float)view->near_depth,
        (float)home[0], (float)home[1], (float)home[2],
        (float)(go.x * trail), (float)(go.y * trail), (float)(go.z * trail), (float)reach, (float)field->trail_limit,
        (float)t, (float)sky->energy,
        (float)((double)field->style.twinkle.period_us / 1e6), (float)((double)field->style.twinkle.period_range_us / 1e6),
        (float)field->style.twinkle.floor,
        sky->haze_sky ? 1.0f : 0.0f, (float)sky->heading, (float)sky->energy, (float)sky->haze_turn,
        unit_channel(story->ink.red), unit_channel(story->ink.green), unit_channel(story->ink.blue),
    };
    nk_app_part(NK_PART_SKY, numbers, NK_SKY_NUMBERS);
}

static void refresh_grid(NkSky *sky, double t)
{
    for (int y = 0; y <= GRID_H; ++y)
        for (int x = 0; x <= GRID_W; ++x) {
            const double u = (double)x / GRID_W, v = (double)y / GRID_H;
            /* Curtains: stretched along x, flowing slowly, brighter in a band that wanders. */
            const double flow = nk_noise(u * 2.2 + sky->heading * 0.01, v * 1.1, t * 0.05);
            const double curtain = nk_noise(u * 5.0 + flow * 1.6 + t * 0.03, v * 1.8 - t * 0.02, t * 0.09);
            const double band = exp(-pow((v - (0.34 + 0.22 * (flow - 0.5))) * 2.6, 2.0));
            const double vignette = 1.0 - 0.55 * pow(fabs(u - 0.5) * 2.0, 2.4);
            double level = (0.10 + 0.90 * curtain * curtain) * (0.25 + 0.75 * band) * vignette;
            level *= 0.55 + 0.45 * sky->energy;
            sky->level[y][x] = (float)nk_clamp(level, 0.0, 1.0);
            sky->hue[y][x] = (float)(fmod(0.08 + flow * 0.55 + u * 0.18 + t * 0.004, 1.0));
        }
}

NkSky *nk_sky_mount(NtTree *tree, NtNodeId parent, NtNodeId *out)
{
    NkSky *sky = calloc(1, sizeof *sky);
    if (!sky) return NULL;
    sky->tree = tree;
    sky->far_hash.seed = 2030;
    sky->near_hash.seed = 77;
    sky->energy = 1.0;
    sky->roam = 1.0;
    sky->haze_turn = 90.0;
    sky->lut_story = -1;
    nk_spring_set(&sky->yaw, 0.0, 0.9, 0);
    nk_spring_set(&sky->pitch, 0.0, 0.9, 0);
    nk_spring_set(&sky->energy_spring, 1.0, 0.5, 0);
    build_lut(sky);
    refresh_grid(sky, 0.0);

    sky->layers[0].kind = NT_BACKDROP_LAYER_FIELD;
    sky->layers[0].field = (NtBackdropField){.scalar = field_scalar, .color = field_color, .user = sky,
                                             .grid = NT_BACKDROP_HALF};
    sky->layers[1].kind = NT_BACKDROP_LAYER_STARS;
    sky->layers[1].stars = (NtStarfield){.source = NT_STARS_LATTICE, .cell_size = 22, .radius = 95, .per_cell = 2,
                                         .output = NT_STARS_GLYPHS, .star = star_at, .look = star_look, .user = sky};
    /* Every star keeps its own time: a swell and fade, 1.4 to 4.2 seconds a
     * turn, down to a fifth of its light. */
    sky->layers[1].stars.style.twinkle = (NtTwinkle){.shape = NT_TWINKLE_SINE, .period_us = 1400000,
                                                     .period_range_us = 2800000, .floor = 0.2, .peak = 1.0,
                                                     .exponent = 1.6};
    sky->layers[1].stars.trail_limit = 26;
    sky->options.layers = sky->layers;
    sky->options.count = 2;
    sky->options.view.background = nk_now()->ink;
    sky->options.view.fov_degrees = 70;
    sky->options.view.near_depth = 0.2;
    sky->options.view.far_depth = 400;
    sky->options.repaint_us = 33333;
    sky->hosted = nk_app_draws(NK_PART_SKY);
    if (sky->hosted) {
        if (out) *out = (NtNodeId){0};
        return sky;
    }
    if (nt_backdrop_mount(tree, parent, (NtMountOptions){true, false, false}, &sky->options, &sky->node) != NT_RESULT_OK) {
        free(sky);
        return NULL;
    }
    if (out) *out = sky->node;
    return sky;
}

void nk_sky_free(NkSky *sky)
{
    if (!sky) return;
    nt_sky_destroy(sky->haze_sky);
    free(sky->stars);
    free(sky);
}

void nk_sky_turn(NkSky *sky, double yaw_degrees, double pitch_degrees, NtTimeUs now)
{
    nk_spring_to(&sky->yaw, yaw_degrees, now);
    nk_spring_to(&sky->pitch, pitch_degrees, now);
}

void nk_sky_stream(NkSky *sky, double yaw_degrees, double pitch_degrees, double speed, NtTimeUs trail_us)
{
    const double yaw = yaw_degrees * 3.14159265358979323846 / 180.0, pitch = pitch_degrees * 3.14159265358979323846 / 180.0;
    /* The camera looks along +z; stars heading for it travel toward -z. */
    sky->stream = (NtVec3){sin(yaw) * cos(pitch) * speed, sin(pitch) * speed, -cos(yaw) * cos(pitch) * speed};
    sky->layers[1].stars.drift.trail_us = speed > 0.0 ? trail_us : 0;
}

void nk_sky_stars(NkSky *sky, double cell_size, uint32_t per_cell)
{
    sky->layers[1].stars.cell_size = cell_size >= 8.0 ? cell_size : 8.0;
    sky->layers[1].stars.per_cell = per_cell ? (per_cell < 8 ? per_cell : 8) : 1;
}

/* The haze is the SDK's stock sky field: the kit only says how deep, how
 * fast it turns, and each frame which way the camera faces and how quiet
 * the sky should be. */
void nk_sky_haze(NkSky *sky, double depth, double turn_seconds)
{
    sky->haze = nk_clamp(depth, 0.0, 1.0);
    sky->haze_turn = turn_seconds > 1.0 ? turn_seconds : 90.0;
    if (sky->haze <= 0.0) {
        nt_sky_destroy(sky->haze_sky);
        sky->haze_sky = NULL;
        sky->layers[0].field = (NtBackdropField){.scalar = field_scalar, .color = field_color, .user = sky, .grid = NT_BACKDROP_HALF};
        return;
    }
    sky->haze_options = (NtSkyOptions){.set = NT_SKY_SET_BACKGROUND | NT_SKY_SET_HAZE_DEPTH | NT_SKY_SET_HAZE_TURN | NT_SKY_SET_HAZE_HEADING |
                                               NT_SKY_SET_HAZE_ENERGY,
                                       .background = nk_now()->ink, .haze_depth = sky->haze, .haze_turn_s = sky->haze_turn,
                                       .haze_heading = 0.0, .haze_energy = 1.0};
    if (sky->haze_sky && nt_sky_update(sky->haze_sky, &sky->haze_options) == NT_RESULT_OK) return;
    NtBackdropLayer layers[NT_SKY_LAYERS];
    size_t count = 0;
    if (!sky->haze_sky && nt_sky_create(NULL, "haze", &sky->haze_options, &sky->haze_sky) != NT_RESULT_OK) return;
    if (nt_sky_layers(sky->haze_sky, layers, &count) == NT_RESULT_OK) sky->layers[0] = layers[0];
}

void nk_sky_roam(NkSky *sky, double amount) { sky->roam = amount > 0.0 ? amount : 0.0; }

void nk_sky_energy(NkSky *sky, double energy, NtTimeUs now) { nk_spring_to(&sky->energy_spring, energy, now); }

void nk_sky_update(NkSky *sky, NtTimeUs now)
{
    const double t = (double)now / 1e6;
    sky->now = now;
    sky->energy = nk_spring_at(&sky->energy_spring, now);
    const NkStory *story = nk_now();
    sky->heading = nk_spring_at(&sky->yaw, now);
    if (sky->haze_sky) {
        sky->haze_options.background = story->ink;
        sky->haze_options.haze_heading = nk_clamp(sky->heading, -3600.0, 3600.0);
        sky->haze_options.haze_energy = nk_clamp(sky->energy, 0.0, 1.0);
        (void)nt_sky_update(sky->haze_sky, &sky->haze_options);
    } else {
        if (memcmp(&sky->lut_ink, &story->ink, sizeof story->ink) || sky->lut_story != nk_story_index()) {
            build_lut(sky);
            sky->lut_story = nk_story_index();
        }
        refresh_grid(sky, nk_app_reduced() ? 0.0 : t);
    }
    NtBackdropView *view = &sky->options.view;
    view->background = story->ink;
    const double drift = nk_app_reduced() ? 0.0 : t;
    /* A camera that roams further also turns faster, up to twice as fast. */
    const double r = sky->roam, pace = drift * (r > 1.0 ? (r < 4.0 ? 1.0 + (r - 1.0) / 3.0 : 2.0) : 1.0);
    view->camera.position = (NtVec3){sin(drift * 0.021) * 6.0, cos(drift * 0.017) * 2.0, drift * 0.35};
    view->camera.yaw = sky->heading + sin(pace * 0.05) * 1.5 * r;
    view->camera.pitch = nk_spring_at(&sky->pitch, now) + cos(pace * 0.04) * 1.0 * (1.0 + (r - 1.0) * 0.5);
    view->camera.roll = sin(pace * 0.03) * 1.2 * (1.0 + (r - 1.0) * 0.5);
    sky->layers[1].stars.drift.velocity = nk_app_reduced() ? (NtVec3){0, 0, 0} : sky->stream;
    if (sky->hosted) hand_over(sky, t);
    else (void)nt_backdrop_set(sky->tree, sky->node, &sky->options);
}
