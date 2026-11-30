/* Scenic Art: five landscapes (Pearl Cascade, Copper Causeway, Red Shift,
 * Tidal Glass, Silt) rendered through the component SDK.
 *
 * The geometry in source/ is the example's world-space art sampler and its
 * fixed-point projection. Everything else is the SDK: the
 * depth-tested, alpha-blended sample surface (nt_canvas_fragment), the
 * reduction of each 2 x 4 tile to a braille cell (nt_canvas_render_with)
 * and presentation through NtAnsiPresenter.
 *
 *   scenic_art <scene> [options]
 *     scene            pearl-cascade | copper-causeway | red-shift | tidal-glass | silt
 *     --size CxR       viewport in cells (default 120x40)
 *     --time MS        scene clock in milliseconds (default 1200)
 *     --average NAME   how nt_cell_sample_with mixes the dots of one cell:
 *                      srgb-floor (the rule, default) or linear
 *     --raster NAME    source (default): the fixed-point projection
 *                      drawing into an SDK depth canvas, which reproduces the
 *                      art's own frames exactly. sdk: the art's triangles,
 *                      lines and points drawn by nt_spatial_rasterize
 *     --preset NAME    tidal-glass detail preset: winter-swell
 *     --dump PATH      write x, y, scalar, foreground and background per cell
 *     --animate SEC    play in the terminal for SEC seconds
 *     --world LIST     all 24 world fields as comma-separated Q values, in the
 *                      WORLD_FIELDS order (overrides scene and size)
 *     --detail LIST    all 8 detail fields, in WORLD_DETAIL_FIELDS order
 *     --model PATH     draw a file of model records (nine Q8
 *                      coordinates and a color per triangle) instead of the
 *                      landscape, through the same projection and canvas
 *     --stars N        the default starfield over the landscape
 *                      (0, the default, is off),
 *                      through <nocturne/backdrop.h>, depth-tested against
 *                      the landscape's depth plane
 *     --star-far F     the starfield's reach (default 150)
 *     --seed N         the starfield seed (default 2030)
 *     --far-plane F    the camera far plane that culls stars (default 500)
 */
#include <nocturne/backdrop.h>
#include <nocturne/canvas.h>
#include <nocturne/frame.h>
#include <nocturne/present.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

#include "sdk_raster.h"
#include <nocturne/sky.h>
#include "source/scenic_art.h"
#include "source/scenic_source_raster.h"

static const char *const scene_names[] = {
    "pearl-cascade", "copper-causeway", "red-shift", "tidal-glass", "silt"
};
/* Defaults from the WORLD_FIELDS and WORLD_DETAIL_FIELDS schemas. */
static const int32_t world_default[NR_WORLD_FIELD_COUNT] = {
    120, 40, 0, -17408, 12288, -24576, 8960, -5632, 0, 15872, 1, 37120,
    1000, 0, 2030, 700, 3072, 1, 940, 1053726, 0, 0, 0, 1
};
static const int32_t detail_default[NR_WORLD_DETAIL_FIELD_COUNT] = {
    358, 8704, 5632, 480, 430, 620, 1000, 1
};

static NtRgba rgba(uint32_t rgb)
{
    return (NtRgba){(uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb, 255};
}

/* The compositor contract, stated as an SDK depth rule: larger
 * depth is nearer, color mixes as integers in permille rounded down, and a
 * fragment stores its depth only at or above the caller's alpha threshold. */
static void cover(void *user, int32_t x, int32_t y, int32_t depth, uint32_t rgb,
                  int32_t alpha, int32_t threshold)
{
    if (alpha <= 0) return;
    const NtDepthRule rule = {.compare = NT_DEPTH_GREATER_EQUAL, .mix = NT_MIX_RATIO_FLOOR,
        .opacity_scale = 1000, .write_threshold = threshold > 0 ? (uint32_t)threshold : 0};
    const NtCanvasFragment fragment = {.sample = {x, y}, .depth = depth, .ink = {.color = rgba(rgb)},
        .opacity = alpha > 1000 ? 1000u : (uint32_t)alpha};
    (void)nt_canvas_fragment(user, &rule, fragment, NULL);
}

/* The art draws through the fixed-point projection into an SDK
 * canvas. The canvas depth-tests and blends each sample, and the SDK
 * sampler reduces each 2 x 4 tile to a braille cell. A sample left in the
 * background color reads as empty, which is NT_COVERAGE_CONTRAST. The
 * art averages the lit dots as integers rounded down, which is
 * NT_AVERAGE_SRGB_FLOOR; the stock rule averages in linear light. */
typedef struct Model { int32_t (*records)[10]; size_t count; } Model;

/* The SDK's study starfield (<nocturne/sky.h>) over a landscape, its stars
 * and look the SDK's, projected through the landscape's own fixed-point
 * raster and depth-tested against its depth plane, as nrProject and
 * nrSourceFragmentVisible did. */
typedef struct SceneStars {
    uint32_t seed;
    double far;
    NtSky *sky;
    unsigned count;
    double far_plane;
    NrScenicSourceRaster raster;
    const NtCanvas *canvas;
    bool orthographic;
    double divisor;
} SceneStars;

static double floor_q8(double v) { const double q = v * 256 + .5; return q < 0 && q != (int64_t)q ? (double)(int64_t)q - 1 : (double)(int64_t)q; }

static NtResult star_cell(void *user, const NtBackdropView *view, int32_t x, int32_t y, int32_t z, uint32_t k, NtStar *out)
{
    return nt_sky_study_star(((const SceneStars *)user)->sky, view, x, y, z, k, out);
}

static NtResult star_look(void *user, const NtBackdropView *view, const NtStar *star, double distance, double depth,
                          NtStarLook *out)
{
    return nt_sky_study_look(((const SceneStars *)user)->sky, view, star, distance, depth, out);
}

static NtResult star_project(void *user, const NtBackdropView *view, const NtCameraPose *camera, NtVec3 world,
                             bool *visible, double *x, double *y, double *depth)
{
    (void)view; (void)camera;
    const SceneStars *s = user;
    *visible = false;
    const double qx = floor_q8(world.x), qy = floor_q8(world.y), qz = floor_q8(-world.z);
    if (!(qx >= INT32_MIN && qx <= INT32_MAX && qy >= INT32_MIN && qy <= INT32_MAX && qz >= INT32_MIN && qz <= INT32_MAX))
        return NT_RESULT_OK;
    int32_t cx, cy, cz, sx, sy, d;
    if (!nrScenicSourceRasterProjectPoint(&s->raster, (int32_t)qx, (int32_t)qy, (int32_t)qz, &cx, &cy, &cz, &sx, &sy, &d))
        return NT_RESULT_OK;
    *depth = cz / 256.0;
    if (*depth > s->far_plane) return NT_RESULT_OK;
    /* nrPixel took the integer part of the sample position. */
    *x = (double)(int)(sx / s->divisor);
    *y = (double)(int)(sy / s->divisor);
    *visible = true;
    return NT_RESULT_OK;
}

static NtResult star_visible(void *user, const NtBackdropView *view, NtCellPoint sample, double depth, bool *out)
{
    (void)view;
    const SceneStars *s = user;
    *out = false;
    if (!(depth > 0)) return NT_RESULT_OK;
    const double q = floor_q8(depth);
    if (q < 1 || q > 2147483647.0) return NT_RESULT_OK;
    const int32_t z = (int32_t)q, encoded = s->orthographic ? 268435456 - z : (1 << 26) / z;
    double stored;
    const NtResult r = nt_canvas_depth(s->canvas, sample, &stored);
    *out = r == NT_RESULT_OK && encoded >= stored;
    return r;
}

/* The projection needs no coverage; render.c passed a sink that drops it. */
static void no_coverage(void *user, int32_t x, int32_t y, int32_t depth, uint32_t rgb, int32_t alpha, int32_t threshold)
{
    (void)user; (void)x; (void)y; (void)depth; (void)rgb; (void)alpha; (void)threshold;
}

static int draw_stars(const NrScenicArtConfig *config, uint64_t time_ms, SceneStars *stars, const NtCanvas *canvas,
                      NtCanvasRender options, NtFrame *frame)
{
    const int32_t *w = config->world;
    stars->canvas = canvas;
    stars->orthographic = w[NR_WORLD_PROJECTION] != 0;
    stars->divisor = w[NR_WORLD_SAMPLING] ? 16.0 : 8.0;
    if (!nrScenicSourceRasterInit(&stars->raster, config, w[NR_WORLD_WIDTH], w[NR_WORLD_HEIGHT], no_coverage, NULL)) return 0;
    NtBackdropView view = {0};
    view.size = (NtCellSize){(uint32_t)w[NR_WORLD_WIDTH], (uint32_t)w[NR_WORLD_HEIGHT]};
    view.time = (NtTimeUs)time_ms * 1000;
    view.background = rgba((uint32_t)w[NR_WORLD_BACKGROUND]);
    view.camera = (NtCameraPose){.position = {w[NR_WORLD_CAMERA_X] / 256.0, w[NR_WORLD_CAMERA_Y] / 256.0, -w[NR_WORLD_CAMERA_Z] / 256.0},
                                 .yaw = w[NR_WORLD_YAW] / 256.0, .pitch = w[NR_WORLD_PITCH] / 256.0, .roll = w[NR_WORLD_ROLL] / 256.0};
    view.fov_degrees = w[NR_WORLD_FOV] / 256.0;
    view.near_depth = 0;
    view.far_depth = stars->far_plane;
    /* The fragment store: six layers, three kept, 1/1024 depth units. */
    view.raster = (NtLayerRasterOptions){.layers = 6, .kept_layers = 3, .depth_scale = 1024, .merge_depth = 2};
    const NtSkyOptions o = {.set = NT_SKY_SET_SEED | NT_SKY_SET_STAR_COUNT | NT_SKY_SET_STAR_FAR, .stars = NT_SKY_STUDY_STARS,
                            .seed = stars->seed, .star_count = stars->count, .star_far = stars->far};
    NtBackdropLayer layers[NT_SKY_LAYERS];
    size_t count = 0;
    nt_sky_destroy(stars->sky);
    stars->sky = NULL;
    if (nt_sky_create(NULL, "solid", &o, &stars->sky) != NT_RESULT_OK || nt_sky_layers(stars->sky, layers, &count) != NT_RESULT_OK)
        return 0;
    /* The study starfield alone, its stars and look forwarded to the sky. */
    NtBackdropLayer layer = layers[1];
    layer.stars.star = star_cell;
    layer.stars.look = star_look;
    layer.stars.project = star_project;
    layer.stars.visible = star_visible;
    layer.stars.user = stars;
    return nt_backdrop_render_over(&layer, 1, &view, canvas, options, frame) == NT_RESULT_OK;
}

static int render(const NrScenicArtConfig *config, uint64_t time_ms, bool linear, const Model *model,
                  bool sdk_raster, SceneStars *stars, NtCanvas *canvas, NtFrame **frame)
{
    if (sdk_raster && !model->count)
        return scenic_sdk_render(config, time_ms, linear ? NT_AVERAGE_LINEAR : NT_AVERAGE_SRGB_FLOOR, frame);
    const int32_t columns = config->world[NR_WORLD_WIDTH], rows = config->world[NR_WORLD_HEIGHT];
    if (nt_canvas_clear(canvas, rgba((uint32_t)config->world[NR_WORLD_BACKGROUND])) != NT_RESULT_OK ||
        nt_canvas_depth_clear(canvas, 0) != NT_RESULT_OK) return 0;
    NrScenicSourceRaster raster;
    if (!nrScenicSourceRasterInit(&raster, config, columns, rows, cover, canvas)) return 0;
    const NrScenicArtSink *sink = nrScenicSourceRasterSink(&raster);
    if (model->count) {
        for (size_t i = 0; i < model->count; ++i) {
            const int32_t *v = model->records[i];
            sink->triangle(sink->user, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], (uint32_t)v[9], 1000);
        }
    } else if (!nrScenicArtDraw(config, time_ms, sink)) return 0;
    const NtCanvasRender options = {.sample = {.mode = NT_SAMPLE_BRAILLE, .average = linear ? NT_AVERAGE_LINEAR : NT_AVERAGE_SRGB_FLOOR},
                                    .coverage = NT_COVERAGE_CONTRAST};
    nt_frame_destroy(*frame);
    *frame = NULL;
    if (stars->count) {
        if (nt_frame_create(NULL, (NtCellSize){(uint32_t)columns, (uint32_t)rows}, frame) != NT_RESULT_OK) return 0;
        return draw_stars(config, time_ms, stars, canvas, options, *frame);
    }
    return nt_canvas_render_with(canvas, options, NULL, frame) == NT_RESULT_OK;
}

static NtResult file_write(void *stream, NtByteView bytes)
{
    return fwrite(bytes.data, 1, bytes.count, stream) == bytes.count ?
        NT_RESULT_OK : NT_RESULT_TRANSPORT_FAILED;
}

static uint32_t decode(NtByteView g)
{
    const unsigned char *b = (const unsigned char *)g.data;
    if (g.count == 1) return b[0];
    if (g.count == 3) return ((b[0] & 15u) << 12) | ((b[1] & 63u) << 6) | (b[2] & 63u);
    return 0xfffd;
}

static int dump(const NtFrame *frame, const char *path)
{
    FILE *out = fopen(path, "w");
    if (!out) return 0;
    const NtCellSize size = nt_frame_size(frame);
    for (int32_t y = 0; y < (int32_t)size.rows; ++y) for (int32_t x = 0; x < (int32_t)size.columns; ++x) {
        NtCellView cell;
        if (nt_frame_cell(frame, (NtCellPoint){x, y}, &cell) != NT_RESULT_OK) { fclose(out); return 0; }
        const NtRgba f = cell.style.foreground, b = cell.style.background;
        fprintf(out, "%d\t%d\t%u\t%u\t%u\n", x, y, decode(cell.glyph),
                ((unsigned)f.red << 16) | ((unsigned)f.green << 8) | f.blue,
                ((unsigned)b.red << 16) | ((unsigned)b.green << 8) | b.blue);
    }
    return fclose(out) == 0;
}

static int parse_list(const char *text, int32_t *out, int count)
{
    for (int i = 0; i < count; ++i) {
        char *end;
        const long value = strtol(text, &end, 10);
        if (end == text || (i + 1 < count ? *end != ',' : *end != '\0')) return 0;
        out[i] = (int32_t)value;
        text = end + 1;
    }
    return 1;
}

static void usage(void)
{
    fputs("usage: scenic_art <pearl-cascade|copper-causeway|red-shift|tidal-glass|silt>\n"
          "       [--size CxR] [--time MS] [--average srgb-floor|linear] [--raster source|sdk]\n"
          "       [--preset winter-swell]\n"
          "       [--dump PATH] [--animate SECONDS] [--world Q,...] [--detail Q,...] [--model PATH]\n"
          "       [--stars N] [--star-far F] [--seed N] [--far-plane F]\n", stderr);
    exit(2);
}

int main(int argc, char **argv)
{
    if (argc < 2) usage();
    NrScenicArtConfig config = {{0}, {0}, 1};
    memcpy(config.world, world_default, sizeof(world_default));
    memcpy(config.detail, detail_default, sizeof(detail_default));
    int scene = -1;
    for (int i = 0; i < 5; ++i) if (!strcmp(argv[1], scene_names[i])) scene = i;
    if (scene < 0) usage();
    config.world[NR_WORLD_SCENE] = scene;
    uint64_t time_ms = 1200;
    bool linear = false, sdk_raster = false;
    const char *dump_path = NULL;
    double animate = 0;
    Model model = {0};
    SceneStars stars = {2030, 150, NULL, 0, 500, {0}, NULL, false, 16};
    for (int i = 2; i < argc; i += 2) {
        const char *next = i + 1 < argc ? argv[i + 1] : NULL;
        if (!next) usage();
        if (!strcmp(argv[i], "--size")) {
            int c, r;
            if (sscanf(next, "%dx%d", &c, &r) != 2 || c < 8 || r < 4 || c > 512 || r > 256) usage();
            config.world[NR_WORLD_WIDTH] = c;
            config.world[NR_WORLD_HEIGHT] = r;
        } else if (!strcmp(argv[i], "--time")) {
            time_ms = strtoull(next, NULL, 10);
        } else if (!strcmp(argv[i], "--average")) {
            if (!strcmp(next, "linear")) linear = true;
            else if (strcmp(next, "srgb-floor")) usage();
        } else if (!strcmp(argv[i], "--raster")) {
            if (!strcmp(next, "sdk")) sdk_raster = true;
            else if (strcmp(next, "source")) usage();
        } else if (!strcmp(argv[i], "--preset")) {
            /* The Tidal Glass "winter-swell" preset raises the swell. */
            if (strcmp(next, "winter-swell")) usage();
            config.detail[NR_WORLD_DETAIL_WAVE_HEIGHT] = 794;
        } else if (!strcmp(argv[i], "--dump")) {
            dump_path = next;
        } else if (!strcmp(argv[i], "--animate")) {
            animate = atof(next);
        } else if (!strcmp(argv[i], "--model")) {
            FILE *in = fopen(next, "rb");
            long bytes = 0;
            if (!in || fseek(in, 0, SEEK_END) || (bytes = ftell(in)) <= 0 || bytes % 40 || fseek(in, 0, SEEK_SET) ||
                !(model.records = malloc((size_t)bytes)) ||
                fread(model.records, 40, (size_t)bytes / 40, in) != (size_t)bytes / 40) {
                fputs("scenic_art: cannot read model records\n", stderr);
                return 1;
            }
            fclose(in);
            model.count = (size_t)bytes / 40;
        } else if (!strcmp(argv[i], "--stars")) {
            stars.count = (unsigned)strtoul(next, NULL, 10);
        } else if (!strcmp(argv[i], "--star-far")) {
            stars.far = atof(next);
        } else if (!strcmp(argv[i], "--seed")) {
            stars.seed = (uint32_t)strtoul(next, NULL, 10);
        } else if (!strcmp(argv[i], "--far-plane")) {
            stars.far_plane = atof(next);
        } else if (!strcmp(argv[i], "--world")) {
            if (!parse_list(next, config.world, NR_WORLD_FIELD_COUNT)) usage();
        } else if (!strcmp(argv[i], "--detail")) {
            if (!parse_list(next, config.detail, NR_WORLD_DETAIL_FIELD_COUNT)) usage();
        } else usage();
    }
    if (stars.count && (sdk_raster || model.count)) {
        fputs("scenic_art: --stars draws over the source landscape only\n", stderr);
        return 2;
    }
    if (!nrScenicArtValidateView(&config)) {
        fputs("scenic_art: configuration outside the art's domains\n", stderr);
        return 1;
    }
    const int32_t columns = config.world[NR_WORLD_WIDTH], rows = config.world[NR_WORLD_HEIGHT];
    NtCanvas *canvas = NULL;
    NtFrame *frame = NULL;
    if (nt_canvas_create(NULL, (NtCellSize){(uint32_t)columns * 2, (uint32_t)rows * 4}, &canvas) != NT_RESULT_OK)
        return 1;

    NtAnsiPresenter presenter = {
        .capabilities = {.color = NT_COLOR_TRUECOLOR, .interactive = animate > 0, .utf8 = true,
                         .half_blocks = true, .braille = true,
                         .width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO}},
        .matte = rgba((uint32_t)config.world[NR_WORLD_BACKGROUND]),
        .write = file_write, .write_context = stdout
    };
    const NtFrameSink sink = {.context = &presenter, .present = nt_ansi_present};
    int ok = 1;
    if (animate > 0) {
        const long frames = (long)(animate * 30);
        for (long n = 0; ok && n < frames; ++n) {
            const uint64_t t = time_ms + (uint64_t)n * 1000 / 30;
            ok = render(&config, t, linear, &model, sdk_raster, &stars, canvas, &frame) &&
                 nt_frame_present(&sink, frame, (NtTimeUs)t * 1000) == NT_RESULT_OK;
            fflush(stdout);
#ifdef _WIN32
            Sleep(1000 / 30);
#else
            struct timespec pause = {0, 1000000000L / 30};
            nanosleep(&pause, NULL);
#endif
        }
        fputs("\x1b[0m\n", stdout);
    } else {
        ok = render(&config, time_ms, linear, &model, sdk_raster, &stars, canvas, &frame);
        if (ok && dump_path) ok = dump(frame, dump_path);
        else if (ok) ok = nt_frame_present(&sink, frame, (NtTimeUs)time_ms * 1000) == NT_RESULT_OK;
    }
    nt_frame_destroy(frame);
    nt_canvas_destroy(canvas);
    nt_sky_destroy(stars.sky);
    free(model.records);
    if (!ok) fputs("scenic_art: render failed\n", stderr);
    return ok ? 0 : 1;
}
