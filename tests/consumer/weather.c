/* Stock weathers, surface fields and electrical arcs (<nocturne/weather.h>):
 * names resolve; every weather changes cells during its run and ends in its
 * documented final state; every parameter a weather lists changes its
 * frames, and out-of-range or unlisted parameters are refused; the stages
 * are replaceable (wrapped draws, the simulation's emitter and deposits, the
 * settled ink, the inks); surface fields paint, blend and refuse bad
 * records; arcs grow and fade; and the layer-view op's weather and
 * surfaceField items draw the same frames as the C calls. */
#include <nocturne/layer_view.h>
#include <nocturne/scene.h>
#include <nocturne/scene_spatial.h>
#include <nocturne/surface.h>
#include <nocturne/weather.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(condition) do { if (!(condition)) { ++failures; fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)
#define OK(call) CHECK((call) == NT_RESULT_OK)

static const NtCellSize study = {100, 40};
static const NtMountOptions plain = {.enabled = true, .focusable = false, .hit_testable = false};
static const NtRgba ink = {0x11, 0x10, 0x18, 255};

static bool same_cell(NtCellView a, NtCellView b)
{
    return a.glyph.count == b.glyph.count && (!a.glyph.count || !memcmp(a.glyph.data, b.glyph.data, a.glyph.count)) &&
           !memcmp(&a.style.foreground, &b.style.foreground, sizeof(NtRgba)) &&
           !memcmp(&a.style.background, &b.style.background, sizeof(NtRgba));
}

static size_t differ(const NtFrame *a, const NtFrame *b)
{
    if (!a || !b) return SIZE_MAX;
    const NtCellSize size = nt_frame_size(a);
    size_t n = 0;
    for (int32_t y = 0; y < (int32_t)size.rows; ++y)
        for (int32_t x = 0; x < (int32_t)size.columns; ++x) {
            NtCellView p, q;
            if (nt_frame_cell(a, (NtCellPoint){x, y}, &p) || nt_frame_cell(b, (NtCellPoint){x, y}, &q) || !same_cell(p, q)) ++n;
        }
    return n;
}

/* A layer view of draws and paints at the root, published at a time. */
static NtFrame *layer_frame(const NtLayerViewDraw *draws, size_t draw_count, const NtLayerViewPaint *paints, size_t paint_count,
                            NtTimeUs time, NtCellSize size)
{
    NtTree *tree;
    NtNodeId node;
    NtFrame *out = NULL;
    if (nt_tree_create(NULL, &tree)) return NULL;
    const NtLayerViewOptions o = {.raster = {.sampling = NT_SAMPLE_HYBRID}, .background = ink, .draws = draws, .draw_count = draw_count,
                                  .paints = paints, .paint_count = paint_count};
    NtResult r = nt_layer_view_mount(tree, (NtNodeId){0}, plain, &o, &node);
    if (!r) r = nt_tree_tick(tree, time, NT_MOTION_FULL);
    if (!r) r = nt_tree_publish(tree, size);
    if (!r) {
        NtSurfaceView root;
        const NtSurfaceLayer copy = {.source = nt_tree_frame(tree), .region = {{0, 0}, size}, .opacity = 1};
        if (nt_frame_create(NULL, size, &out) || nt_surface_root(out, &root) || nt_surface_compose(&root, &copy, 1)) {
            nt_frame_destroy(out);
            out = NULL;
        }
    } else fprintf(stderr, "layer view failed %d\n", (int)r);
    nt_tree_destroy(tree);
    return out;
}

/* A weather drawn and painted by a layer view. */
static NtFrame *weather_frame(NtWeather *w, NtTimeUs time)
{
    NtLayerViewDraw d;
    NtLayerViewPaint p;
    if (!w || nt_weather_layer(w, &d, &p)) return NULL;
    return layer_frame(&d, 1, &p, 1, time, study);
}

static NtFrame *named_frame(const char *name, const NtWeatherOptions *o, NtTimeUs time)
{
    NtWeather *w;
    if (nt_weather_create(NULL, name, o, &w)) return NULL;
    NtFrame *f = weather_frame(w, time);
    nt_weather_destroy(w);
    return f;
}

static NtFrame *blank;

/* ---- names, runs and final states ---- */

static void names(void)
{
    CHECK(nt_weather_count() == 28);
    size_t painted = 0, stepped = 0, index;
    for (size_t i = 0; i < nt_weather_count(); ++i) {
        NtWeatherInfo info;
        OK(nt_weather_info(i, &info));
        CHECK(info.name && info.description && strlen(info.description) > 10 && info.duration_ms > 0);
        CHECK(nt_weather_find(info.name, &index) == NT_RESULT_OK && index == i);
        CHECK((info.parameters & (NT_WEATHER_SET_CAMERA | NT_WEATHER_SET_VIEWPORT | NT_WEATHER_SET_REPEAT | NT_WEATHER_SET_INKS)) == 0);
        painted += info.kind == NT_WEATHER_PAINTED;
        stepped += info.kind == NT_WEATHER_STEPPED;
    }
    CHECK(painted == 26 && stepped == 2);
    CHECK(nt_weather_find("no-such", &index) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_weather_find(NULL, &index) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_weather_info(28, &(NtWeatherInfo){0}) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_surface_field_count() == 4);
    for (size_t i = 0; i < 4; ++i) {
        NtSurfaceFieldInfo info;
        OK(nt_surface_field_info(i, &info));
        CHECK(nt_surface_field_find(info.name, &index) == NT_RESULT_OK && index == i && strlen(info.description) > 10);
    }
    CHECK(nt_surface_field_find("no-such", &index) == NT_RESULT_INVALID_ARGUMENT);
}

static void runs(void)
{
    size_t running = 0, ended = 0;
    for (size_t i = 0; i < nt_weather_count(); ++i) {
        NtWeatherInfo info;
        OK(nt_weather_info(i, &info));
        /* A painted weather draws through its event and nothing after it. */
        const NtTimeUs during[] = {300000, 900000}, after = (NtTimeUs)(info.duration_ms * 1000) + 1000000;
        size_t shown = 0;
        for (size_t t = 0; t < 2; ++t) {
            NtFrame *f = named_frame(info.name, NULL, during[t]);
            const size_t n = differ(f, blank);
            shown += n > 0 && n != SIZE_MAX;
            nt_frame_destroy(f);
        }
        if (shown == 2) ++running;
        else fprintf(stderr, "%s: drew in %zu of 2 frames of its run\n", info.name, shown);
        if (info.kind == NT_WEATHER_PAINTED) {
            NtFrame *f = named_frame(info.name, NULL, after);
            const size_t n = differ(f, blank);
            if (n == 0) ++ended;
            else fprintf(stderr, "%s: %zu cells after its event\n", info.name, n);
            nt_frame_destroy(f);
        } else {
            /* In stock, rain splashes out and snow melts before it lands: nothing is left. */
            NtFrame *a = named_frame(info.name, NULL, 30000000), *b = named_frame(info.name, NULL, 40000000);
            const size_t n = differ(a, blank);
            if (n == 0 && differ(a, b) == 0) ++ended;
            else fprintf(stderr, "%s: final state %zu cells, %zu changing\n", info.name, n, differ(a, b));
            nt_frame_destroy(a);
            nt_frame_destroy(b);
        }
    }
    CHECK(running == 28 && ended == 28);
    printf("weather: all %zu weathers draw during their run and %zu end in their final state\n", running, ended);
}

/* ---- parameters ---- */

static NtResult red_ink(void *user, uint64_t particle, NtTimeUs now, NtRgba *out)
{
    (void)particle; (void)now;
    ++*(int *)user;
    *out = (NtRgba){255, 0, 0, 255};
    return NT_RESULT_OK;
}

static int settled;

/* A value of one parameter other than the stock, and the time it shows at. */
static NtTimeUs vary(uint32_t bit, const NtWeatherInfo *info, NtWeatherOptions *o)
{
    o->set |= bit;
    /* Lifetimes long enough for snow to land, for the floor's parameters. */
    o->lifetime_min_ms = 20000;
    o->lifetime_max_ms = 30000;
    switch (bit) {
    case NT_WEATHER_SET_SEED: o->seed = 7; break;
    case NT_WEATHER_SET_EMITTER: o->emitter = (NtVec3){info->emitter.x + 2, info->emitter.y + 1, info->emitter.z}; break;
    case NT_WEATHER_SET_ORIENTATION: o->orientation = (NtVec3){30, 10, 0}; break;
    case NT_WEATHER_SET_DURATION: o->duration_ms = 800; break;
    case NT_WEATHER_SET_SPEED: o->speed = 30; break;
    case NT_WEATHER_SET_INTENSITY: o->intensity = .3; break;
    case NT_WEATHER_SET_WIDTH: o->width = 4; break;
    case NT_WEATHER_SET_GRAVITY: o->gravity = -20; break;
    case NT_WEATHER_SET_SCALE: o->scale = 1.5; break;
    case NT_WEATHER_SET_OPACITY: o->opacity = .3; break;
    case NT_WEATHER_SET_STRENGTH: o->strength = .4; break;
    case NT_WEATHER_SET_COUNT: o->count = 7; break;
    case NT_WEATHER_SET_RINGS: o->rings = 1; return 1500000;
    case NT_WEATHER_SET_LIFETIME: o->lifetime_min_ms = 500; o->lifetime_max_ms = 900; return 1200000;
    case NT_WEATHER_SET_RUNNING: o->running_ms = 500; return 1200000;
    case NT_WEATHER_SET_VELOCITY: o->velocity = (NtVec3){3, -10, 2}; return 1200000;
    case NT_WEATHER_SET_DRAG: o->drag = 5; return 1200000;
    /* The floor's deposits show as tiles past the limit; re-emission and the
     * settled ink act on tiles. */
    case NT_WEATHER_SET_DEPOSITS: o->set |= NT_WEATHER_SET_LIFETIME; o->deposits = 2; return 14000000;
    case NT_WEATHER_SET_REEMIT:
        o->set |= NT_WEATHER_SET_DEPOSITS | NT_WEATHER_SET_LIFETIME;
        o->deposits = 2;
        o->reemit = (NtWeatherReemit){.at_us = 13000000, .tile = 0, .count = 1, .velocity = {0, 4, 0}};
        return 14000000;
    case NT_WEATHER_SET_SETTLE_INK:
        o->set |= NT_WEATHER_SET_DEPOSITS | NT_WEATHER_SET_LIFETIME;
        o->deposits = 2;
        o->settle_ink = red_ink;
        o->settle_user = &settled;
        return 14000000;
    default: break;
    }
    return info->kind == NT_WEATHER_STEPPED ? 1200000 : 500000;
}

static void parameters(void)
{
    size_t cases = 0, shown = 0;
    for (size_t i = 0; i < nt_weather_count(); ++i) {
        NtWeatherInfo info;
        OK(nt_weather_info(i, &info));
        if (!strcmp(info.name, "silver-squall")) {
            /* Rain never settles: a re-emission finds no tile. */
            NtWeather *w;
            const NtWeatherOptions o = {.set = NT_WEATHER_SET_REEMIT, .reemit = {.at_us = 1000000, .tile = 0, .count = 1}};
            OK(nt_weather_create(NULL, info.name, &o, &w));
            NtLayerRaster *raster;
            OK(nt_layer_raster_create(NULL, &(NtLayerRasterOptions){.cells = study}, &raster));
            CHECK(nt_weather_draw(w, raster, &(NtLayerViewFrame){.cells = study, .now = 2000000}) == NT_RESULT_OUT_OF_RANGE);
            nt_layer_raster_destroy(raster);
            nt_weather_destroy(w);
        }
        for (uint32_t bit = 1; bit < (1u << 20); bit <<= 1) {
            if (!(info.parameters & bit) || (bit == NT_WEATHER_SET_REEMIT && !strcmp(info.name, "silver-squall"))) continue;
            NtWeatherOptions o = {0};
            const NtTimeUs time = vary(bit, &info, &o);
            /* Against the stock, or with the companion deposits limit alone. */
            NtWeatherOptions base = {0};
            if (bit == NT_WEATHER_SET_DEPOSITS) base = (NtWeatherOptions){.set = NT_WEATHER_SET_LIFETIME, .lifetime_min_ms = 20000, .lifetime_max_ms = 30000};
            if (bit == NT_WEATHER_SET_REEMIT || bit == NT_WEATHER_SET_SETTLE_INK)
                base = (NtWeatherOptions){.set = NT_WEATHER_SET_DEPOSITS | NT_WEATHER_SET_LIFETIME, .deposits = 2, .lifetime_min_ms = 20000,
                                          .lifetime_max_ms = 30000};
            NtFrame *a = named_frame(info.name, &base, time), *b = named_frame(info.name, &o, time);
            const size_t n = differ(a, b);
            ++cases;
            if (n > 0 && n != SIZE_MAX) ++shown;
            else fprintf(stderr, "%s: parameter bit %#x changes %zu cells\n", info.name, bit, n);
            nt_frame_destroy(a);
            nt_frame_destroy(b);
        }
    }
    CHECK(shown == cases && settled > 0);
    /* Refusals: out of range, not finite, unlisted, unknown bits, NULLs. */
    size_t refused = 0, tried = 0;
#define REFUSED(name, assign) do { NtWeatherOptions o = {0}; assign; NtWeather *w = (NtWeather *)&o; ++tried; \
        if (nt_weather_create(NULL, name, &o, &w) == NT_RESULT_INVALID_ARGUMENT && w == NULL) ++refused; \
        else fprintf(stderr, "accepted %s %s\n", name, #assign); } while (0)
    REFUSED("hearth-spray", (o.set = NT_WEATHER_SET_DURATION, o.duration_ms = 0));
    REFUSED("hearth-spray", (o.set = NT_WEATHER_SET_DURATION, o.duration_ms = NAN));
    REFUSED("hearth-spray", (o.set = NT_WEATHER_SET_SPEED, o.speed = 1001));
    REFUSED("hearth-spray", (o.set = NT_WEATHER_SET_INTENSITY, o.intensity = -1));
    REFUSED("hearth-spray", (o.set = NT_WEATHER_SET_COUNT, o.count = 0));
    REFUSED("hearth-spray", (o.set = NT_WEATHER_SET_COUNT, o.count = 4097));
    REFUSED("hearth-spray", (o.set = NT_WEATHER_SET_EMITTER, o.emitter.x = INFINITY));
    REFUSED("hearth-spray", (o.set = NT_WEATHER_SET_WIDTH, o.width = 2));
    REFUSED("corona-flare", (o.set = NT_WEATHER_SET_SEED, o.seed = 3));
    REFUSED("corona-flare", (o.set = NT_WEATHER_SET_WIDTH, o.width = .01));
    REFUSED("pearl-bloom", (o.set = NT_WEATHER_SET_RINGS, o.rings = 17));
    REFUSED("pearl-bloom", (o.set = NT_WEATHER_SET_OPACITY, o.opacity = 1.5));
    REFUSED("pressure-shell", (o.set = NT_WEATHER_SET_SCALE, o.scale = 0));
    REFUSED("starburst", (o.set = NT_WEATHER_SET_GRAVITY, o.gravity = 2000));
    REFUSED("snowglobe", (o.set = NT_WEATHER_SET_LIFETIME, o.lifetime_min_ms = 900, o.lifetime_max_ms = 500));
    REFUSED("snowglobe", (o.set = NT_WEATHER_SET_DRAG, o.drag = -1));
    REFUSED("snowglobe", (o.set = NT_WEATHER_SET_DEPOSITS, o.deposits = 0));
    REFUSED("snowglobe", (o.set = NT_WEATHER_SET_REEMIT, o.reemit.at_us = 0, o.reemit.count = 1));
    REFUSED("snowglobe", (o.set = NT_WEATHER_SET_SETTLE_INK));
    REFUSED("snowglobe", (o.set = NT_WEATHER_SET_DURATION, o.duration_ms = 500));
    REFUSED("silver-squall", (o.set = NT_WEATHER_SET_DEPOSITS, o.deposits = 5));
    REFUSED("rain-threads", (o.set = NT_WEATHER_SET_CAMERA, o.camera = nt_weather_camera_default(), o.camera.fov_degrees = 180));
    REFUSED("rain-threads", (o.set = NT_WEATHER_SET_CAMERA, o.camera = nt_weather_camera_default(), o.camera.far_depth = .1));
    REFUSED("rain-threads", (o.set = NT_WEATHER_SET_CAMERA, o.camera = nt_weather_camera_default(), o.camera.orthographic = true));
    REFUSED("rain-threads", (o.set = NT_WEATHER_SET_VIEWPORT, o.viewport_rows = -1));
    REFUSED("rain-threads", (o.set = NT_WEATHER_SET_REPEAT, o.repeat_us = 0));
    REFUSED("rain-threads", (o.set = NT_WEATHER_SET_INKS));
    REFUSED("rain-threads", (o.set = 1u << 30));
    REFUSED("no-such", (void)0);
#undef REFUSED
    CHECK(refused == tried);
    NtWeather *w = NULL;
    CHECK(nt_weather_create(NULL, NULL, NULL, &w) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_weather_create(NULL, "snowglobe", NULL, NULL) == NT_RESULT_INVALID_ARGUMENT);
    printf("weather: %zu of %zu listed parameters change frames; %zu of %zu bad options refused\n", shown, cases, refused, tried);
}

/* ---- replaceable stages ---- */

typedef struct Wrapped { NtWeather *weather; int calls; } Wrapped;
static NtResult wrapped_paint(void *user, NtCellLayer *cells, const NtLayerViewFrame *frame)
{
    Wrapped *w = user;
    ++w->calls;
    return nt_weather_paint(w->weather, cells, frame);
}

static void stages(void)
{
    /* A wrapped paint draws the same frame. */
    NtWeather *w;
    OK(nt_weather_create(NULL, "chrysanthemum", NULL, &w));
    Wrapped wrap = {w, 0};
    const NtLayerViewPaint paint = {.paint = wrapped_paint, .user = &wrap};
    NtFrame *a = weather_frame(w, 600000), *b = layer_frame(NULL, 0, &paint, 1, 600000, study);
    CHECK(differ(a, b) == 0 && wrap.calls > 0);
    nt_frame_destroy(b);
    /* Replaced inks change the frame. */
    static NtRgba red[360];
    for (int h = 0; h < 360; ++h) red[h] = (NtRgba){255, 40, 40, 255};
    b = named_frame("chrysanthemum", &(NtWeatherOptions){.set = NT_WEATHER_SET_INKS, .inks = red}, 600000);
    CHECK(differ(a, b) > 0 && differ(a, b) != SIZE_MAX);
    nt_frame_destroy(b);
    /* The clock repeats; the camera moves. */
    NtWeather *r;
    OK(nt_weather_create(NULL, "chrysanthemum", &(NtWeatherOptions){.set = NT_WEATHER_SET_REPEAT, .repeat_us = 1000000}, &r));
    b = weather_frame(r, 1600000);
    CHECK(differ(a, b) == 0);
    nt_frame_destroy(b);
    NtWeatherCamera moved = nt_weather_camera_default();
    moved.pose.yaw = -20;
    OK(nt_weather_set_camera(r, &moved, -1));
    b = weather_frame(r, 600000);
    CHECK(differ(a, b) > 0 && differ(a, b) != SIZE_MAX);
    moved.fov_degrees = 0;
    CHECK(nt_weather_set_camera(r, &moved, -1) == NT_RESULT_INVALID_ARGUMENT);
    nt_frame_destroy(b);
    nt_frame_destroy(a);
    nt_weather_destroy(r);
    /* The view's camera and projection. */
    NtWeatherView view;
    OK(nt_weather_view(w, &(NtLayerViewFrame){.cells = study, .now = 5}, &view));
    CHECK(view.viewport_rows == 36 && view.now == 5 && view.camera.fov_degrees == 67);
    bool visible;
    NtVec3 p;
    OK(nt_weather_view_project(&view, NT_WEATHER_TRIG_TABLE, (NtVec3){-6, 17, 0}, &visible, &p));
    CHECK(visible && p.x > 0 && p.x < 200 && p.y > 0 && p.y < 144);
    OK(nt_weather_view_project(&view, NT_WEATHER_TRIG_TABLE, (NtVec3){24, 16, 100}, &visible, &p));
    CHECK(!visible);
    NtLayerCamera camera;
    OK(nt_weather_view_camera(&view, &camera));
    CHECK(camera.center.x == 100 && camera.center.y == 72 && camera.near_plane == .15);
    view.camera.near_depth = 0;
    CHECK(nt_weather_view_camera(&view, &camera) == NT_RESULT_INVALID_ARGUMENT);
    nt_weather_destroy(w);
    /* A stepped weather's simulation, read and drawn by the caller. */
    OK(nt_weather_create(NULL, "snowglobe", &(NtWeatherOptions){.set = NT_WEATHER_SET_DEPOSITS | NT_WEATHER_SET_LIFETIME, .deposits = 2,
                                                                .lifetime_min_ms = 20000, .lifetime_max_ms = 30000}, &w));
    const NtLayerViewFrame at = {.cells = study, .now = 14000000};
    CHECK(nt_weather_emitter(w) == NULL && nt_weather_deposits(w) == NULL);
    OK(nt_weather_simulate(w, &at));
    size_t live = 0, slots = 0, tiles = 0;
    OK(nt_particle_emitter_states(nt_weather_emitter(w), NULL, 0, &live));
    OK(nt_deposits_capacity(nt_weather_deposits(w), &slots, &tiles));
    CHECK(slots == 2 && tiles == 128 && live <= 40);
    bool used = false;
    NtDepositTile tile;
    OK(nt_deposits_tile(nt_weather_deposits(w), 0, &used, &tile));
    CHECK(used && tile.count > 0);
    NtLayerRaster *raster;
    OK(nt_layer_raster_create(NULL, &(NtLayerRasterOptions){.cells = study}, &raster));
    OK(nt_weather_draw_tiles(w, raster, &at));
    nt_layer_raster_destroy(raster);
    NtWeather *painted;
    OK(nt_weather_create(NULL, "pinfire", NULL, &painted));
    CHECK(nt_weather_simulate(painted, &at) == NT_RESULT_WRONG_PHASE);
    nt_weather_destroy(painted);
    nt_weather_destroy(w);
    printf("weather: wrapped stages, inks, the repeating clock, the camera, the view and the stepped simulation\n");
}

/* ---- surface fields ---- */

static size_t layer_changed(const NtCellLayer *a, NtCellSize size, NtLayerCell blank_cell)
{
    size_t n = 0;
    for (int32_t y = 0; y < (int32_t)size.rows; ++y)
        for (int32_t x = 0; x < (int32_t)size.columns; ++x) {
            NtLayerCell c;
            if (nt_cell_layer_get(a, (NtCellPoint){x, y}, &c) || memcmp(&c, &blank_cell, sizeof c)) ++n;
        }
    return n;
}

static size_t painted_cells(const NtSurfaceField *f, NtTimeUs now)
{
    NtCellLayer *layer;
    if (nt_cell_layer_create(NULL, study, &layer)) return SIZE_MAX;
    NtLayerCell before;
    memset(&before, 0, sizeof before);
    nt_cell_layer_get(layer, (NtCellPoint){0, 0}, &before);
    const NtResult r = nt_surface_field_paint(f, now, layer);
    const size_t n = r ? SIZE_MAX : layer_changed(layer, study, before);
    nt_cell_layer_destroy(layer);
    return n;
}

static size_t blended_samples(const NtSurfaceField *f, NtTimeUs now)
{
    NtLayerRaster *raster;
    if (nt_layer_raster_create(NULL, &(NtLayerRasterOptions){.cells = study}, &raster) || nt_layer_raster_clear(raster, ink)) return SIZE_MAX;
    const NtResult r = nt_surface_field_blend(f, now, raster);
    const NtCellSize samples = nt_layer_raster_samples(raster);
    size_t n = 0;
    for (int32_t y = 0; !r && y < (int32_t)samples.rows; ++y)
        for (int32_t x = 0; x < (int32_t)samples.columns; ++x) {
            NtRgba under;
            if (nt_layer_raster_background_at(raster, (NtCellPoint){x, y}, &under) || memcmp(&under, &ink, sizeof ink)) ++n;
        }
    nt_layer_raster_destroy(raster);
    return r ? SIZE_MAX : n;
}

/* A continuous field stays as long as its screen: its colours turn once in
 * 72/7 s and come back after hours, days and ten years. */
static void continuous_field(void)
{
    static const uint64_t hours[] = {1, 24, 9600, 87600};
    NtSurfaceField f;
    OK(nt_surface_field_stock("silk-tide", NT_SURFACE_FIELD_BAND, &f));
    f.continuous = true;
    f.speed = 0;
    f.x = 50;
    f.y = 20;
    NtLayerRaster *raster[2];
    for (int i = 0; i < 2; ++i) OK(nt_layer_raster_create(NULL, &(NtLayerRasterOptions){.cells = study}, &raster[i]));
    const NtCellSize samples = nt_layer_raster_samples(raster[0]);
    size_t drawn = 0, off = 0;
    for (size_t k = 0; k < sizeof hours / sizeof *hours; ++k) {
        for (int i = 0; i < 2; ++i) {
            OK(nt_layer_raster_clear(raster[i], ink));
            OK(nt_surface_field_blend(&f, 10000000 + (i ? hours[k] * 3600000000u : 0), raster[i]));
        }
        for (int32_t y = 0; y < (int32_t)samples.rows; ++y)
            for (int32_t x = 0; x < (int32_t)samples.columns; ++x) {
                NtRgba a, b;
                OK(nt_layer_raster_background_at(raster[0], (NtCellPoint){x, y}, &a));
                OK(nt_layer_raster_background_at(raster[1], (NtCellPoint){x, y}, &b));
                drawn += memcmp(&a, &ink, sizeof a) != 0;
                off += abs(a.red - b.red) > 1 || abs(a.green - b.green) > 1 || abs(a.blue - b.blue) > 1;
            }
    }
    CHECK(drawn > 400 && !off);
    for (int i = 0; i < 2; ++i) nt_layer_raster_destroy(raster[i]);
}

static void fields(void)
{
    static const char *const names[] = {"silk-tide", "satin-rings", "opal-fronts", "interference-tide"};
    NtSurfaceField f;
    OK(nt_surface_field_stock("silk-tide", NT_SURFACE_FIELD_PAINT, &f));
    CHECK(f.paint && f.optics == 1 && f.width == 1.5 && f.speed == 9 && f.strength == 1 && f.life_us == 3600000 && f.seed == 1);
    OK(nt_surface_field_stock("opal-fronts", NT_SURFACE_FIELD_BAND, &f));
    CHECK(!f.paint && f.optics == 0 && f.algorithm == 2 && f.width == 1.4 && f.falloff == 2 && f.frequency == 100);
    CHECK(nt_surface_field_stock("no-such", NT_SURFACE_FIELD_BAND, &f) == NT_RESULT_INVALID_ARGUMENT);
    size_t ok = 0, cases = 0;
    for (size_t i = 0; i < 4; ++i)
        for (int mode = 0; mode < 3; ++mode) {
            OK(nt_surface_field_stock(names[i], (NtSurfaceFieldMode)mode, &f));
            f.x = 50;
            f.y = 20;
            const NtTimeUs end = f.life_us + 1;
            const bool paint = mode == NT_SURFACE_FIELD_PAINT;
            const size_t during = paint ? painted_cells(&f, 600000) : blended_samples(&f, 600000);
            const size_t after = paint ? painted_cells(&f, end) : blended_samples(&f, end);
            const size_t other = paint ? blended_samples(&f, 600000) : painted_cells(&f, 600000);
            ++cases;
            if (during > 0 && during != SIZE_MAX && after == 0 && other == 0) ++ok;
            else fprintf(stderr, "field %s mode %d: %zu during, %zu after, %zu in the other stage\n", names[i], mode, during, after, other);
        }
    CHECK(ok == cases);
    /* Members change what is drawn. */
    size_t changed = 0, tried = 0;
#define CHANGES(name, mode, assign) do { NtSurfaceField a, b; nt_surface_field_stock(name, mode, &a); a.x = 50; a.y = 20; b = a; assign; \
        const bool p = (mode) == NT_SURFACE_FIELD_PAINT; ++tried; \
        NtLayerRaster *ra, *rb; NtCellLayer *la, *lb; size_t n = 0; \
        if (p) { nt_cell_layer_create(NULL, study, &la); nt_cell_layer_create(NULL, study, &lb); \
                 nt_surface_field_paint(&a, 900000, la); nt_surface_field_paint(&b, 900000, lb); \
                 for (int32_t y = 0; y < (int32_t)study.rows; ++y) for (int32_t x = 0; x < (int32_t)study.columns; ++x) { \
                     NtLayerCell ca, cb; nt_cell_layer_get(la, (NtCellPoint){x, y}, &ca); nt_cell_layer_get(lb, (NtCellPoint){x, y}, &cb); \
                     n += memcmp(&ca, &cb, sizeof ca) != 0; } \
                 nt_cell_layer_destroy(la); nt_cell_layer_destroy(lb); } \
        else { nt_layer_raster_create(NULL, &(NtLayerRasterOptions){.cells = study}, &ra); nt_layer_raster_create(NULL, &(NtLayerRasterOptions){.cells = study}, &rb); \
               nt_layer_raster_clear(ra, ink); nt_layer_raster_clear(rb, ink); nt_surface_field_blend(&a, 900000, ra); nt_surface_field_blend(&b, 900000, rb); \
               const NtCellSize s = nt_layer_raster_samples(ra); \
               for (int32_t y = 0; y < (int32_t)s.rows; ++y) for (int32_t x = 0; x < (int32_t)s.columns; ++x) { \
                   NtRgba ca, cb; nt_layer_raster_background_at(ra, (NtCellPoint){x, y}, &ca); nt_layer_raster_background_at(rb, (NtCellPoint){x, y}, &cb); \
                   n += memcmp(&ca, &cb, sizeof ca) != 0; } \
               nt_layer_raster_destroy(ra); nt_layer_raster_destroy(rb); } \
        if (n) ++changed; else fprintf(stderr, "field %s: %s changes nothing\n", name, #assign); } while (0)
    CHANGES("silk-tide", NT_SURFACE_FIELD_PAINT, b.width = 3);
    CHANGES("silk-tide", NT_SURFACE_FIELD_PAINT, b.rings = 1);
    CHANGES("satin-rings", NT_SURFACE_FIELD_PAINT, b.seed = 9);
    CHANGES("opal-fronts", NT_SURFACE_FIELD_PAINT, b.speed = 20);
    CHANGES("interference-tide", NT_SURFACE_FIELD_PAINT, b.strength = .3);
    CHANGES("silk-tide", NT_SURFACE_FIELD_BAND, b.frequency = 300);
    CHANGES("silk-tide", NT_SURFACE_FIELD_BAND, b.interference = .5);
    CHANGES("satin-rings", NT_SURFACE_FIELD_BAND, b.falloff = 4);
    CHANGES("opal-fronts", NT_SURFACE_FIELD_BAND, b.rings = 3);
    CHANGES("interference-tide", NT_SURFACE_FIELD_BAND, (b.vx = 20, b.vy = -5));
    CHANGES("silk-tide", NT_SURFACE_FIELD_BAND, (b.surface = true, b.surface_x = 50, b.surface_y = 0, b.surface_width = 50, b.surface_height = 40));
    CHANGES("satin-rings", NT_SURFACE_FIELD_OPTICS, b.phase = 120);
    CHANGES("opal-fronts", NT_SURFACE_FIELD_OPTICS, b.speed = 20);
    CHANGES("silk-tide", NT_SURFACE_FIELD_OPTICS, b.continuous = true);
#undef CHANGES
    CHECK(changed == tried);
    size_t refused = 0, bad = 0;
#define REFUSED(assign) do { NtSurfaceField g; nt_surface_field_stock("silk-tide", NT_SURFACE_FIELD_PAINT, &g); assign; ++bad; bool l; \
        refused += nt_surface_field_live(&g, 0, &l) == NT_RESULT_INVALID_ARGUMENT && painted_cells(&g, 0) == SIZE_MAX; } while (0)
    REFUSED(g.algorithm = 4);
    REFUSED(g.optics = 5);
    REFUSED(g.optics = 0);
    REFUSED(g.falloff = 9);
    REFUSED(g.rings = 17);
    REFUSED(g.width = 0);
    REFUSED(g.strength = 2);
    REFUSED(g.x = NAN);
    REFUSED(g.vx = 101);
    REFUSED((g.surface = true, g.surface_width = 0, g.surface_height = 3));
#undef REFUSED
    CHECK(refused == bad);
    printf("weather: 4 surface fields paint and blend in %zu of %zu modes and stop after their life; %zu of %zu members change them; "
           "%zu of %zu bad records refused\n", ok, cases, changed, tried, refused, bad);
}

/* ---- electrical arcs ---- */

static void arcs(void)
{
    NtWeatherArc a = {.id = 1, .count = 5, .points = {{{0, 14, 0}, -1}, {{4, 10, 2}, 0}, {{8, 7, 0}, 1}, {{3, 6, 5}, 1}, {{11, 3, 1}, 2}},
                      .speed = 20, .jitter = .4, .alpha = .8, .flicker = .15, .hold_us = 300000, .fade_us = 400000, .seed = 9,
                      .color = {0x71, 0xc2, 0xbc, 255}};
    NtWeatherView view = {.size = study, .viewport_rows = 36, .camera = nt_weather_camera_default()};
    size_t drawn[4];
    const NtTimeUs times[4] = {0, 300000, 1000000, 2000000};
    for (int t = 0; t < 4; ++t) {
        NtLayerRaster *raster;
        OK(nt_layer_raster_create(NULL, &(NtLayerRasterOptions){.cells = study}, &raster));
        OK(nt_layer_raster_clear(raster, ink));
        view.now = times[t];
        OK(nt_weather_arc_draw(&view, &a, raster));
        drawn[t] = 0;
        for (int32_t y = 0; y < (int32_t)study.rows; ++y)
            for (int32_t x = 0; x < (int32_t)study.columns; ++x) {
                NtSampledCell c;
                nt_layer_raster_cell(raster, (NtCellPoint){x, y}, &c);
                drawn[t] += c.glyph_size && c.glyph[0] != ' ';
            }
        nt_layer_raster_destroy(raster);
    }
    /* Nothing before the leader moves, a growing arc, then gone after hold and fade. */
    CHECK(drawn[0] == 0 && drawn[1] > 0 && drawn[2] > 0 && drawn[3] == 0);
    NtLayerRaster *raster;
    OK(nt_layer_raster_create(NULL, &(NtLayerRasterOptions){.cells = study}, &raster));
    NtWeatherArc b = a;
    b.points[2].parent = 3;
    CHECK(nt_weather_arc_draw(&view, &b, raster) == NT_RESULT_INVALID_ARGUMENT);
    b = a;
    b.speed = 0;
    CHECK(nt_weather_arc_draw(&view, &b, raster) == NT_RESULT_INVALID_ARGUMENT);
    b = a;
    b.points[1].position = b.points[0].position;
    CHECK(nt_weather_arc_draw(&view, &b, raster) == NT_RESULT_INVALID_ARGUMENT);
    b = a;
    b.count = 33;
    CHECK(nt_weather_arc_draw(&view, &b, raster) == NT_RESULT_INVALID_ARGUMENT);
    nt_layer_raster_destroy(raster);
    printf("weather: an arc grows (%zu, %zu cells), is gone after its fade, and bad arcs are refused\n", drawn[1], drawn[2]);
}

/* ---- the scene fields ---- */

static NtResult command(NtScene *scene, const char *json) { return nt_scene_command(scene, (NtByteView){json, strlen(json)}); }

static NtScene *scene_of(const char *doc)
{
    NtScene *scene;
    if (nt_scene_create(NULL, NULL, &scene) || nt_scene_register_stock(scene) || nt_scene_register_spatial(scene)) return NULL;
    if (command(scene, doc)) {
        fprintf(stderr, "scene refused %s: %s\n", doc, nt_scene_error(scene));
        nt_scene_destroy(scene);
        return NULL;
    }
    return scene;
}

static size_t scene_differs(NtScene *scene, NtTimeUs time, const NtFrame *c)
{
    const NtFrame *view;
    if (!c || nt_scene_advance(scene, time, NT_MOTION_FULL) || nt_scene_render(scene, study, &view)) return SIZE_MAX;
    return differ(view, c);
}

static void scene_fields(void)
{
    size_t frames = 0, expected = 0;
    const NtTimeUs times[] = {400000, 1300000};
    /* Every weather, stock, in both stages. */
    for (size_t i = 0; i < nt_weather_count(); ++i) {
        NtWeatherInfo info;
        OK(nt_weather_info(i, &info));
        char doc[512];
        snprintf(doc, sizeof doc, "{\"op\":\"layer-view\",\"id\":\"w\",\"background\":\"#111018\",\"raster\":{\"sampling\":\"hybrid\"},"
                                  "\"draws\":[{\"weather\":\"%s\"}],\"paints\":[{\"weather\":\"%s\"}]}", info.name, info.name);
        NtScene *scene = scene_of(doc);
        CHECK(scene != NULL);
        NtWeather *w;
        OK(nt_weather_create(NULL, info.name, NULL, &w));
        for (size_t t = 0; scene && t < 2; ++t) {
            NtFrame *c = weather_frame(w, times[t]);
            const size_t n = scene_differs(scene, times[t], c);
            if (n) { ++failures; fprintf(stderr, "scene weather %s at %lld: %zu cells differ\n", info.name, (long long)times[t], n); }
            frames += !n;
            nt_frame_destroy(c);
        }
        expected += 2;
        nt_weather_destroy(w);
        nt_scene_destroy(scene);
    }
    /* Options as fields. */
    static const struct { const char *name, *json; NtWeatherOptions c; } cases[] = {
        {"hearth-spray", "\"seed\":7,\"count\":20,\"durationMs\":2500,\"intensity\":0.5,\"speed\":20,\"gravity\":3",
         {.set = NT_WEATHER_SET_SEED | NT_WEATHER_SET_COUNT | NT_WEATHER_SET_DURATION | NT_WEATHER_SET_INTENSITY | NT_WEATHER_SET_SPEED |
                 NT_WEATHER_SET_GRAVITY, .seed = 7, .count = 20, .duration_ms = 2500, .intensity = .5, .speed = 20, .gravity = 3}},
        {"pressure-shell", "\"orientation\":[0,20,10],\"emitter\":[0,8,0],\"rings\":2,\"opacity\":0.9",
         {.set = NT_WEATHER_SET_ORIENTATION | NT_WEATHER_SET_EMITTER | NT_WEATHER_SET_RINGS | NT_WEATHER_SET_OPACITY,
          .orientation = {0, 20, 10}, .emitter = {0, 8, 0}, .rings = 2, .opacity = .9}},
        {"corona-flare", "\"camera\":{\"position\":[0,10,40],\"yaw\":0,\"pitch\":-5},\"viewportRows\":30,\"width\":3",
         {.set = NT_WEATHER_SET_CAMERA | NT_WEATHER_SET_VIEWPORT | NT_WEATHER_SET_WIDTH,
          .camera = {.pose = {.position = {0, 10, 40}, .yaw = 0, .pitch = -5}, .fov_degrees = 67, .near_depth = .15, .far_depth = 500},
          .viewport_rows = 30, .width = 3}},
        {"snowglobe", "\"count\":60,\"lifetimeMinMs\":20000,\"lifetimeMaxMs\":30000,\"runningMs\":900,\"velocity\":[1,-2,0],\"drag\":1,"
                      "\"deposits\":2,\"reemit\":{\"atUs\":13000000,\"tile\":0,\"count\":1}",
         {.set = NT_WEATHER_SET_COUNT | NT_WEATHER_SET_LIFETIME | NT_WEATHER_SET_RUNNING | NT_WEATHER_SET_VELOCITY | NT_WEATHER_SET_DRAG |
                 NT_WEATHER_SET_DEPOSITS | NT_WEATHER_SET_REEMIT, .count = 60, .lifetime_min_ms = 20000, .lifetime_max_ms = 30000,
          .running_ms = 900, .velocity = {1, -2, 0}, .drag = 1, .deposits = 2, .reemit = {.at_us = 13000000, .tile = 0, .count = 1}}},
        {"ejecta-shell", "\"repeatUs\":900000,\"scale\":1.2", {.set = NT_WEATHER_SET_REPEAT | NT_WEATHER_SET_SCALE, .repeat_us = 900000, .scale = 1.2}},
    };
    for (size_t k = 0; k < sizeof cases / sizeof *cases; ++k) {
        char doc[1024];
        snprintf(doc, sizeof doc, "{\"op\":\"layer-view\",\"id\":\"w\",\"background\":\"#111018\",\"raster\":{\"sampling\":\"hybrid\"},"
                                  "\"draws\":[{\"weather\":\"%s\",\"weatherOptions\":{%s}}],\"paints\":[{\"weather\":\"%s\",\"weatherOptions\":{%s}}]}",
                 cases[k].name, cases[k].json, cases[k].name, cases[k].json);
        NtScene *scene = scene_of(doc);
        CHECK(scene != NULL);
        NtWeather *w;
        OK(nt_weather_create(NULL, cases[k].name, &cases[k].c, &w));
        /* 14 s: after the snow's re-emission. */
        const NtTimeUs at[3] = {times[0], times[1], 14000000};
        for (size_t t = 0; scene && t < 3; ++t) {
            NtFrame *c = weather_frame(w, at[t]);
            const size_t n = scene_differs(scene, at[t], c);
            if (n) { ++failures; fprintf(stderr, "scene weather %s {%s} at %lld: %zu cells differ\n", cases[k].name, cases[k].json, (long long)at[t], n); }
            frames += !n;
            nt_frame_destroy(c);
        }
        expected += 3;
        nt_weather_destroy(w);
        nt_scene_destroy(scene);
    }
    /* Surface fields: a band in draws, a painted field in paints. */
    NtScene *scene = scene_of("{\"op\":\"layer-view\",\"id\":\"f\",\"background\":\"#111018\",\"raster\":{\"sampling\":\"hybrid\"},"
                              "\"draws\":[{\"surfaceField\":\"satin-rings\",\"surfaceFieldOptions\":{\"x\":30,\"y\":15,\"frequency\":200,\"lifeUs\":5000000}},"
                              "{\"surfaceField\":\"silk-tide\",\"surfaceFieldOptions\":{\"mode\":\"optics\",\"x\":70,\"y\":25}}],"
                              "\"paints\":[{\"surfaceField\":\"opal-fronts\",\"surfaceFieldOptions\":{\"x\":50,\"y\":20,\"seed\":3}}]}");
    CHECK(scene != NULL);
    NtSurfaceField f[3];
    OK(nt_surface_field_stock("satin-rings", NT_SURFACE_FIELD_BAND, &f[0]));
    f[0].x = 30; f[0].y = 15; f[0].frequency = 200; f[0].life_us = 5000000;
    OK(nt_surface_field_stock("silk-tide", NT_SURFACE_FIELD_OPTICS, &f[1]));
    f[1].x = 70; f[1].y = 25;
    OK(nt_surface_field_stock("opal-fronts", NT_SURFACE_FIELD_PAINT, &f[2]));
    f[2].x = 50; f[2].y = 20; f[2].seed = 3;
    const NtLayerViewDraw draws[2] = {{nt_surface_field_draw_layer, &f[0]}, {nt_surface_field_draw_layer, &f[1]}};
    const NtLayerViewPaint paints[1] = {{nt_surface_field_paint_layer, &f[2]}};
    for (size_t t = 0; scene && t < 2; ++t) {
        NtFrame *c = layer_frame(draws, 2, paints, 1, times[t], study);
        const size_t n = scene_differs(scene, times[t], c);
        if (n) { ++failures; fprintf(stderr, "scene fields at %lld: %zu cells differ\n", (long long)times[t], n); }
        frames += !n && differ(c, blank) > 0;
        nt_frame_destroy(c);
    }
    expected += 2;
    nt_scene_destroy(scene);
    CHECK(frames == expected);
    /* Refusals, each naming its rule. */
    OK(nt_scene_create(NULL, NULL, &scene));
    OK(nt_scene_register_stock(scene));
    OK(nt_scene_register_spatial(scene));
    static const char *const bad[] = {
        "{\"op\":\"layer-view\",\"id\":\"a\",\"draws\":[{\"weather\":\"no-such\"}]}",
        "{\"op\":\"layer-view\",\"id\":\"a\",\"draws\":[{}]}",
        "{\"op\":\"layer-view\",\"id\":\"a\",\"draws\":[{\"weather\":\"snowglobe\",\"surfaceField\":\"silk-tide\"}]}",
        "{\"op\":\"layer-view\",\"id\":\"a\",\"draws\":[{\"surfaceField\":\"silk-tide\",\"weatherOptions\":{\"seed\":1}}]}",
        "{\"op\":\"layer-view\",\"id\":\"a\",\"paints\":[{\"weather\":\"corona-flare\",\"weatherOptions\":{\"seed\":1}}]}",
        "{\"op\":\"layer-view\",\"id\":\"a\",\"paints\":[{\"weather\":\"pinfire\",\"weatherOptions\":{\"durationMs\":0}}]}",
        "{\"op\":\"layer-view\",\"id\":\"a\",\"paints\":[{\"weather\":\"pinfire\",\"weatherOptions\":{\"count\":0}}]}",
        "{\"op\":\"layer-view\",\"id\":\"a\",\"draws\":[{\"weather\":\"snowglobe\",\"weatherOptions\":{\"lifetimeMinMs\":100}}]}",
        "{\"op\":\"layer-view\",\"id\":\"a\",\"draws\":[{\"weather\":\"snowglobe\",\"weatherOptions\":{\"camera\":{\"fov\":200}}}]}",
        "{\"op\":\"layer-view\",\"id\":\"a\",\"draws\":[{\"surfaceField\":\"silk-tide\",\"surfaceFieldOptions\":{\"mode\":\"paint\"}}]}",
        "{\"op\":\"layer-view\",\"id\":\"a\",\"paints\":[{\"surfaceField\":\"silk-tide\",\"surfaceFieldOptions\":{\"mode\":\"band\"}}]}",
        "{\"op\":\"layer-view\",\"id\":\"a\",\"draws\":[{\"surfaceField\":\"silk-tide\",\"surfaceFieldOptions\":{\"width\":0}}]}",
        "{\"op\":\"layer-view\",\"id\":\"a\",\"draws\":[{\"surfaceField\":\"satin\"}]}",
    };
    size_t refused = 0;
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i)
        if (command(scene, bad[i]) != NT_RESULT_OK) ++refused;
        else fprintf(stderr, "scene accepted %s\n", bad[i]);
    CHECK(refused == sizeof bad / sizeof *bad);
    /* A failed update keeps drawing the weather it had; a valid one then takes effect. */
    static const struct { const char *stage, *kept, *other; NtTimeUs time; } updates[] = {
        {"paints", "chrysanthemum", "pinfire", 1000000}, {"draws", "snowglobe", "silver-squall", 1500000}};
    size_t kept = 0;
    for (size_t k = 0; k < 2; ++k) {
        char doc[256];
        snprintf(doc, sizeof doc, "{\"op\":\"layer-view\",\"id\":\"kept%zu\",\"background\":\"#111018\",\"raster\":{\"sampling\":\"hybrid\"},\"%s\":[{\"weather\":\"%s\"}]}",
                 k, updates[k].stage, updates[k].kept);
        OK(command(scene, doc));
        const NtFrame *view;
        OK(nt_scene_advance(scene, updates[k].time, NT_MOTION_FULL));
        OK(nt_scene_render(scene, study, &view));
        NtFrame *expected = named_frame(updates[k].kept, NULL, updates[k].time);
        const size_t before = differ(view, expected);
        snprintf(doc, sizeof doc, "{\"op\":\"layer-view\",\"id\":\"kept%zu\",\"%s\":[{\"weather\":\"%s\",\"weatherOptions\":{\"count\":0}}]}",
                 k, updates[k].stage, updates[k].kept);
        const NtResult refused_update = command(scene, doc);
        OK(nt_scene_render(scene, study, &view));
        const size_t after = differ(view, expected);
        snprintf(doc, sizeof doc, "{\"op\":\"layer-view\",\"id\":\"kept%zu\",\"%s\":[{\"weather\":\"%s\"}]}", k, updates[k].stage, updates[k].other);
        OK(command(scene, doc));
        OK(nt_scene_render(scene, study, &view));
        const size_t changed = differ(view, expected);
        if (before == 0 && refused_update != NT_RESULT_OK && after == 0 && changed > 0 && changed != SIZE_MAX) ++kept;
        else fprintf(stderr, "kept %s: %zu before, refused %d, %zu after, %zu changed\n", updates[k].kept, before, (int)refused_update, after, changed);
        nt_frame_destroy(expected);
        snprintf(doc, sizeof doc, "{\"op\":\"remove\",\"id\":\"kept%zu\"}", k);
        OK(command(scene, doc));
    }
    CHECK(kept == 2);
    /* The help lists every weather and field name, in the SDK's order. */
    NtJsonWriter *writer;
    OK(nt_json_writer_create(NULL, 0, &writer));
    OK(nt_scene_help(scene, writer));
    const NtByteView help = nt_json_writer_view(writer);
    char *text = malloc(help.count + 1);
    memcpy(text, help.data, help.count);
    text[help.count] = 0;
    const char *choices = strstr(text, "\"hearth-spray\",\"branchlight\"");
    CHECK(choices != NULL);
    for (size_t i = 0; choices && i < nt_weather_count(); ++i) {
        NtWeatherInfo info;
        OK(nt_weather_info(i, &info));
        const size_t n = strlen(info.name);
        CHECK(choices[0] == '"' && !strncmp(choices + 1, info.name, n) && choices[n + 1] == '"');
        choices += n + 2 + (choices[n + 2] == ',');
    }
    choices = strstr(text, "\"silk-tide\",\"satin-rings\"");
    for (size_t i = 0; choices && i < nt_surface_field_count(); ++i) {
        NtSurfaceFieldInfo info;
        OK(nt_surface_field_info(i, &info));
        const size_t n = strlen(info.name);
        CHECK(choices[0] == '"' && !strncmp(choices + 1, info.name, n) && choices[n + 1] == '"');
        choices += n + 2 + (choices[n + 2] == ',');
    }
    CHECK(choices != NULL);
    free(text);
    nt_json_writer_destroy(writer);
    nt_scene_destroy(scene);
    printf("weather: the layer-view op's weather and surfaceField items draw the C calls' frames (%zu of %zu), refuse %zu of %zu "
           "bad items, keep a failed update's weather (%zu of 2), and help lists all 28 weathers and 4 fields in order\n", frames, expected, refused,
           sizeof bad / sizeof *bad, kept);
}

int main(void)
{
    blank = layer_frame(NULL, 0, NULL, 0, 0, study);
    CHECK(blank != NULL);
    names();
    runs();
    parameters();
    stages();
    fields();
    continuous_field();
    arcs();
    scene_fields();
    nt_frame_destroy(blank);
    if (failures) fprintf(stderr, "%d failures\n", failures);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
