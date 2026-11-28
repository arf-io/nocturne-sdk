/* The atlas scenes of the original component reference, drawn whole:
 *   atlas/floor  three resting leaves (ovate, maple, lanceolate) over the
 *                half-block floor, orthographic, on the plasma environment
 *   atlas/field  silk-tide and opal-fronts blended into the plasma samples
 *                under 180 stars, with a drafted prompt
 * Leaves are drawn as the original drawLeaf did: an outline of 32 strokes
 * and a blade fan (braille body), a midrib and three vein pairs. */
#include "scene.h"

#include "source/old_math.h"

#include <string.h>

/* ---- The environment styles (render.c background) -------------------- */

typedef struct Plasma { NtTimeUs time; uint32_t background, palette[256]; int style; bool ready; } Plasma;
static Plasma plasma;

/* The style's palette position at a sample: linear 1, plasma 2, wave 3,
 * caustic 4, contours 5, over the 2 x 4 sample grid of the screen. */
static NtResult plasma_scalar(void *user, const NtBackdropView *view, NtBackdropSample at, double *out)
{
    const Plasma *e = user;
    const double x = at.x * 2, y = at.y * 4, t = view->time / 1e6;
    switch (e->style) {
    case 1: *out = x * .004 + t * .055; break;
    case 3: *out = old_sin(x * .8 + t * 19) + old_sin(y * 1.5 + x * .5 - t * 11); break;
    case 4: *out = old_sin(x * 2 + t * 12) * old_sin(y * 2.6 - t * 14) + old_sin((x + y) * 1.7); break;
    case 5: *out = old_sqrt(x * x + y * y) * .02 + t * .06; break;
    default:
        *out = .25 * (old_sin(x * .9 + t * 24) + old_sin(y * 1.7 - t * 18) + old_sin((x + y) * .55 + t * 11) +
                      old_sin(old_sqrt((x - 180.0) * (x - 180) + (y - 80.0) * (y - 80)) * 1.4 - t * 14));
    }
    return NT_RESULT_OK;
}

static NtResult plasma_color(void *user, const NtBackdropView *view, double p, NtRgba *out)
{
    Plasma *e = user;
    if (!e->ready || e->time != view->time) {
        const double t = view->time / 1e6;
        for (int i = 0; i < 256; i++) {
            const uint32_t c = old_oklch((int32_t)((.32 + .13 * old_sin(i * 360.0 / 256)) * 1e6), 50000,
                                         (int32_t)((220 + i * 1.1 + t * 4) * 1000));
            e->palette[i] = old_mix(e->background, c, .42);
        }
        e->time = view->time;
        e->ready = true;
    }
    int ix = (int)(p * 63 + 128);
    ix = ((ix % 256) + 256) % 256;
    *out = rgb(e->palette[ix]);
    return NT_RESULT_OK;
}

NtBackdropField environment_style(int style, uint32_t background)
{
    plasma = (Plasma){.background = background, .style = style};
    return (NtBackdropField){.scalar = plasma_scalar, .color = plasma_color, .user = &plasma,
                             .grid = NT_BACKDROP_SAMPLES, .sampling = NT_SAMPLE_HYBRID, .average = NT_AVERAGE_SRGB};
}

/* ---- Leaves (weather.c drawLeaf) --------------------------------------- */

typedef struct Leaf {
    NtVec3 position; double size, yaw, roll, pitch, curl, vein, surface; int shape;
    bool on_floor;               /* Lying on the floor: laid into its plane. */
} Leaf;

static NtVec3 leaf_vertex(const Leaf *l, double x, double y)
{
    double vx = x * l->size, vy = y * l->size, vz = l->curl * x * x * l->size;
    const double X = vx * old_cos(l->yaw) - vy * old_sin(l->yaw), Y = vx * old_sin(l->yaw) + vy * old_cos(l->yaw);
    vx = X;
    vy = Y * old_cos(l->roll) - vz * old_sin(l->roll);
    vz = Y * old_sin(l->roll) + vz * old_cos(l->roll);
    const double px = vx * old_cos(l->pitch) + vz * old_sin(l->pitch), pz = -vx * old_sin(l->pitch) + vz * old_cos(l->pitch);
    /* The floor's basis: tangent +X, bitangent -Z, normal +Y. */
    if (l->on_floor) return (NtVec3){l->position.x + px, l->position.y + pz, l->position.z - vy};
    return (NtVec3){l->position.x + px, l->position.y + vy, l->position.z + pz};
}

static NtResult draw_leaf(NtLayerRaster *r, const NtLayerCamera *view, const Leaf *l, uint32_t color, double alpha,
                          uint32_t owner)
{
    const NtLayerTag outline = {.owner = owner, .role = NT_LAYER_DETAIL, .priority = 2, .sampling = NT_SAMPLE_BRAILLE};
    const NtLayerTag blade = {.owner = owner, .role = NT_LAYER_BLADE, .priority = 2, .sampling = NT_SAMPLE_BRAILLE};
    if (!l->on_floor && old_cos(l->roll) * old_cos(l->pitch) < 0) color = old_mix(color, 0xbcaa7c, .3);
    NtVec3 previous = {0, 0, 0};
    NtResult s = NT_RESULT_OK;
    for (int k = 0; k <= 32 && s == NT_RESULT_OK; ++k) {
        const double a = k * 360.0 / 32, lobe = l->shape == 1 ? (.8 + .28 * old_cos(a * 5)) : 1;
        double x = old_sin(a) * .48 * old_sin(a * .5) * lobe;
        const double y = old_cos(a);
        if (l->shape == 2) x *= .42;
        const NtVec3 v = leaf_vertex(l, x, y);
        if (k) {
            s = nt_layer_raster_line(r, view, previous, v, (NtLayerInk){.color = rgb(color), .alpha = alpha, .tag = outline});
            const NtVec3 fan[3] = {l->position, previous, v};
            if (s == NT_RESULT_OK)
                s = nt_layer_raster_triangle(r, view, fan, (NtLayerInk){.color = rgb(old_mix(color, 0x221712, .4)),
                                                                        .alpha = alpha * l->surface, .tag = blade});
        }
        previous = v;
    }
    if (s == NT_RESULT_OK)
        s = nt_layer_raster_line(r, view, leaf_vertex(l, 0, -1.3), leaf_vertex(l, 0, .85),
                                 (NtLayerInk){.color = rgb(old_mix(color, 0xdfcd9c, .2)), .alpha = alpha, .tag = outline});
    for (int k = 0; k < 3 && s == NT_RESULT_OK; ++k) {
        const double y = -.4 + k * .45;
        for (int sign = -1; sign <= 1 && s == NT_RESULT_OK; sign += 2)
            s = nt_layer_raster_line(r, view, leaf_vertex(l, 0, y - .16), leaf_vertex(l, sign * .3, y + .08),
                                     (NtLayerInk){.color = rgb(color), .alpha = alpha * l->vein, .tag = outline});
    }
    return s;
}

/* The visible floor (render.c): a 21 x 21 grid of lines and two
 * translucent triangles at the floor's height, owner 1, in the floor's
 * sampling. In braille the grid lines own their dot detail below other
 * detail owners; the matte never does. */
NtResult floor_draw(NtLayerRaster *r, const NtLayerCamera *view, double h, double alpha, NtSamplingMode sampling)
{
    const NtLayerTag tag = {.owner = 1, .role = NT_LAYER_FILL, .priority = 0, .sampling = sampling};
    const NtLayerTag grid = sampling == NT_SAMPLE_BRAILLE ? (NtLayerTag){.owner = 1, .role = NT_LAYER_DETAIL, .priority = 1, .sampling = sampling} : tag;
    NtResult s = NT_RESULT_OK;
    for (int i = -10; i <= 10 && s == NT_RESULT_OK; i++) {
        s = nt_layer_raster_line(r, view, (NtVec3){i * 5, h, -50}, (NtVec3){i * 5, h, 50}, (NtLayerInk){.color = rgb(0x547b77), .alpha = alpha, .tag = grid});
        if (s == NT_RESULT_OK)
            s = nt_layer_raster_line(r, view, (NtVec3){-50, h, i * 5}, (NtVec3){50, h, i * 5}, (NtLayerInk){.color = rgb(0x547b77), .alpha = alpha, .tag = grid});
    }
    const NtVec3 a[3] = {{-50, h, -50}, {50, h, -50}, {50, h, 50}}, b[3] = {{-50, h, -50}, {50, h, 50}, {-50, h, 50}};
    if (s == NT_RESULT_OK) s = nt_layer_raster_triangle(r, view, a, (NtLayerInk){.color = rgb(0x374238), .alpha = alpha * .18, .tag = tag});
    if (s == NT_RESULT_OK) s = nt_layer_raster_triangle(r, view, b, (NtLayerInk){.color = rgb(0x374238), .alpha = alpha * .18, .tag = tag});
    return s;
}

/* ---- atlas/floor ------------------------------------------------------- */

void atlas_floor_setup(Scene *s)
{
    s->size = (NtCellSize){160, 52};
    s->camera = (Camera){{0, 8, 40}, 0, -8, 0, 65, .15, 500, true, 50};
    s->env_style = 2;
    s->stars = 0;
    const uint32_t ink = old_lab_color(.76, .08 * old_cos(55), .08 * old_sin(55));
    static const char *const names[3] = {"OVATE / stem, midrib, veins", "MAPLE / stem, midrib, veins",
                                          "LANCEOLATE / stem, midrib, veins"};
    for (int i = 0; i < 3; ++i) {
        s->labels[i].x = 8 + 49 * i;
        s->labels[i].y = 4;
        s->labels[i].text = names[i];
        s->labels[i].color = ink;
    }
    s->label_count = 3;
    s->status_text = "LEAF ANATOMY | Orbit the scene. Blade opacity and veins are separate from the half-block ground";
}

NtResult atlas_floor_samples(const Scene *scene, int profile)
{
    (void)profile;
    const NtLayerCamera view = scene_layer_view(scene);
    NtResult r = floor_draw(scene->raster, &view, 0, .14, NT_SAMPLE_HALF_BLOCK);
    /* Each emitter bears one leaf at the first step and holds it still. */
    const uint64_t step = ((scene->now + 1) * 120 - 1) / 1000000;
    if (step < 1) return r;
    const double age = (step - 1) / 120.0, life = 14400 / 120.0;
    const double fade = old_clamp(age / (0 + .001), 0, 1) * old_clamp((life - age) / (.7 + .001), 0, 1) * .95;
    const uint32_t color = old_lab_color(.76, .08 * old_cos(55), .08 * old_sin(55));
    const double xs[3] = {-14, 0, 14};
    for (int i = 0; i < 3 && r == NT_RESULT_OK; ++i) {
        const uint32_t seed = old_hash(scene->scene_seed ^ (uint32_t)(i + 1));
        const double angle = old_random(seed, 0, 5) * 360;
        Leaf leaf = {{xs[i], 2, 0}, 4.8, angle, old_sin(angle) * 55, 0, 0, 1, .12, i, false};
        r = draw_leaf(scene->raster, &view, &leaf, color, fade, PARTICLE_OWNER | (uint32_t)(i + 1));
    }
    return r;
}

/* ---- atlas/field ------------------------------------------------------- */

void atlas_field_setup(Scene *s)
{
    s->size = (NtCellSize){160, 52};
    s->camera = (Camera){{0, 10, 48}, 0, -8, 0, 65, .15, 500, false, 65};
    s->env_style = 2;
    s->stars = 180;
    s->prompt_alpha = .12;
    s->draft = "Every letter keeps the moving background. Type here; data is immediate.";
}

/* A surface field's age in seconds at the scene time. */
static double field_age(const Scene *scene, const SurfaceField *f)
{
    return (double)(scene->now - f->at_us) / 1e6;
}

bool surface_field_live(const Scene *scene, const SurfaceField *f)
{
    return scene->now >= f->at_us && (f->continuous || scene->now - f->at_us < f->life_us);
}

/* fields.c nrFieldCenter: the authored centre, drifting at the velocity,
 * offset by the declared surface. */
void surface_field_center(const Scene *scene, const SurfaceField *f, double *x, double *y)
{
    const double age = field_age(scene, f);
    *x = f->x + age * f->vx + (f->surface ? f->surface_x : 0);
    *y = f->y + age * f->vy + (f->surface ? f->surface_y : 0);
}

bool surface_field_contains(const SurfaceField *f, double x, double y)
{
    return !f->surface || (x >= f->surface_x && x < f->surface_x + f->surface_width && y >= f->surface_y && y < f->surface_y + f->surface_height);
}

/* field_optics.c: the five-stop silk palette. */
static uint32_t silk_color(const SurfaceField *f, double distance)
{
    static const uint32_t palette[] = {0x28304f, 0x785c89, 0x367876, 0xae7357, 0x504565};
    double phase = (f->seed % 1024) / 1024.0 + distance / 48 * f->frequency / 100 + f->phase / 360;
    phase -= old_floor(phase);
    phase *= 5;
    const int a = (int)phase;
    double p = phase - a;
    p = p * p * (3 - 2 * p);
    return old_mix(palette[a], palette[(a + 1) % 5], p);
}

/* field_optics.c nrSourceFieldCurve: the source optics of each algorithm. */
static void optics_curve(const Scene *scene, const SurfaceField *f, double distance, uint32_t *color, double *intensity)
{
    const int profile = f->optics;
    const double age = field_age(scene, f), radius = f->continuous ? 0 : 2 * age * f->speed, band = 2 * f->width;
    const double fade = f->continuous ? 1 : old_clamp(1 - age / (f->life_us / 1e6), 0, 1);
    double value = 0;
    if (profile == 1) {
        const uint32_t count = f->rings ? f->rings : 2;
        for (uint32_t k = 0; k < count; k++) {
            const double r = radius - 4 * band * k;
            if (r < 0) continue;
            const double p = old_clamp(1 - fabs(distance - r) / band, 0, 1), v = p * p * (3 - 2 * p) / (1 + .42 * k);
            if (v > value) value = v;
        }
        value *= fade * fade * (3 - 2 * fade);
    } else if (profile == 2) {
        const double d = (distance - radius) / band;
        if (fabs(d) <= 3) value = old_pow_positive(.3678794411714423216, d * d) * fade * fade * .65;
    } else if (profile == 3) value = old_pow_positive(fade, 1.5);
    else if (profile == 4) value = old_clamp(1 - fabs(distance - radius) / band, 0, 1) * old_pow_positive(fade, 1.8) * .35;
    if (profile == 1) *color = silk_color(f, distance);
    else {
        double hue = (profile == 2 ? f->id * 53.0 + age * 20 : profile == 3 ? 290 : 60) + f->phase;
        hue = old_floor(hue + .5);
        hue -= 360 * old_floor(hue / 360);
        *color = old_oklch(830000, 100000, (int32_t)(hue * 1000));
    }
    *intensity = value * f->strength;
}

/* fields.c nrFieldCurve: a band around the expanding radius (or still,
 * when continuous) with a falloff envelope, a cosine wave with optional
 * interference, OKLCH ink; rings replace the envelope with soft fronts. */
static void field_curve(const Scene *scene, const SurfaceField *f, double dist, uint32_t *color, double *intensity)
{
    if (f->optics) { optics_curve(scene, f, dist, color, intensity); return; }
    const double age = field_age(scene, f);
    const double band = f->width * 2, radius = f->continuous ? 0 : age * f->speed * 2, d = dist - radius;
    const double angle = (dist - age * f->speed * 2) / (band + .01) * f->frequency - age * 90 + f->phase + f->algorithm * 35;
    double wave = .5 + .5 * old_cos(angle);
    if (f->interference) wave = wave * (1 - f->interference) + f->interference * (.5 + .5 * old_cos(2 * angle + f->seed % 360));
    double envelope;
    if (f->falloff == 2) envelope = 1 / (1 + d * d / (band * band));
    else {
        double power = 1;
        const double normalized = fabs(d / band);
        for (int j = 0; j < f->falloff; j++) power *= normalized;
        envelope = 1 / (1 + power);
    }
    const double fade = f->continuous ? 1 : 1 - age / (f->life_us / 1e6);
    double hue = dist * 3 + f->algorithm * 55 + 220 + age * 35;
    if (hue > 2000000 || hue < -2000000) hue -= 360 * old_floor(hue / 360);
    *color = old_oklch((int32_t)((.62 + .12 * wave) * 1e6), (int32_t)((.05 + .04 * wave) * 1e6), (int32_t)(hue * 1000));
    if (f->rings) {
        double peak = 0;
        for (uint32_t k = 0; k < f->rings; k++) {
            const double r = radius - 4 * band * k;
            if (r < 0) continue;
            const double p = old_clamp(1 - fabs(dist - r) / band, 0, 1), v = p * p * (3 - 2 * p) / (1 + .42 * k);
            if (v > peak) peak = v;
        }
        const double p = old_clamp(fade, 0, 1);
        *intensity = peak * p * p * (3 - 2 * p) * f->strength;
    } else *intensity = envelope * (.2 + .8 * wave) * fade * f->strength;
}

/* field_optics.c nrSourceFieldHit: the dotted ring of optics 3. */
static bool optics_hit(const Scene *scene, const SurfaceField *f, double x, double y)
{
    double cx, cy;
    surface_field_center(scene, f, &cx, &cy);
    const double age = field_age(scene, f), radius = f->continuous ? 0 : 2 * age * f->speed;
    const double px = old_floor(2 * x + .5), py = old_floor(4 * y + .5), ox = 2 * cx, oy = 4 * cy;
    for (int j = 0; j < 96; j++)
        if (px == old_floor(ox + radius * old_cos(j * 3.75) + .5) && py == old_floor(oy + radius * old_sin(j * 3.75) + .5)) return true;
    return false;
}

/* render.c background(): a live field mixes its curve into the screen's
 * samples; a plain band reads a 257-step ramp of the curve. */
NtResult surface_field_blend(const Scene *scene, const SurfaceField *f)
{
    if (!surface_field_live(scene, f) || f->paint) return NT_RESULT_OK;
    const NtCellSize samples = nt_layer_raster_samples(scene->raster);
    const double age = field_age(scene, f);
    const double radius = f->continuous ? 0 : age * f->speed * 2, band = f->width * 2, extent = radius + band * 6;
    double cx, cy;
    surface_field_center(scene, f, &cx, &cy);
    cx *= 2;
    cy *= 4;
    const int x0 = (int)old_clamp(cx - extent, 0, samples.columns), x1 = (int)old_clamp(cx + extent + 1, 0, samples.columns);
    const int y0 = (int)old_clamp(cy - extent, 0, samples.rows), y1 = (int)old_clamp(cy + extent + 1, 0, samples.rows);
    const bool direct = f->rings || f->optics;
    uint32_t ramp[257];
    double strength[257];
    double start = radius - band * 5;
    if (start < 0) start = 0;
    const double range = radius + band * 5 - start;
    if (!direct)
        for (int j = 0; j <= 256; j++) field_curve(scene, f, start + range * j / 256, &ramp[j], &strength[j]);
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            const double dist = old_sqrt((x - cx) * (x - cx) + (y - cy) * (y - cy));
            if ((!direct && fabs(dist - radius) > band * 5) || !surface_field_contains(f, x / 2.0, y / 4.0)) continue;
            uint32_t color;
            double intensity;
            if (direct) field_curve(scene, f, dist, &color, &intensity);
            else {
                const double position = old_clamp((dist - start) * 256 / range, 0, 256 - 0.000001);
                const int j = (int)position;
                const double fraction = position - j;
                color = old_mix(ramp[j], ramp[j + 1], fraction);
                intensity = strength[j] + (strength[j + 1] - strength[j]) * fraction;
            }
            if (f->optics == 3 && !optics_hit(scene, f, x / 2.0, y / 4.0)) continue;
            NtRgba under;
            NtResult r = nt_layer_raster_background_at(scene->raster, (NtCellPoint){x, y}, &under);
            if (r == NT_RESULT_OK) {
                const uint32_t mixed = old_mix(((uint32_t)under.red << 16) | ((uint32_t)under.green << 8) | under.blue,
                                               color, intensity);
                r = nt_layer_raster_background(scene->raster, (NtCellPoint){x, y}, rgb(mixed));
            }
            if (r != NT_RESULT_OK) return r;
        }
    return NT_RESULT_OK;
}

NtResult atlas_field_samples(const Scene *scene, int profile)
{
    (void)profile;
    static const SurfaceField fields[2] = {
        {.x = 30, .y = 18, .width = 1.7, .speed = 9, .strength = .68, .life_us = 7000000, .algorithm = 0, .falloff = 2, .frequency = 100},
        {.x = 92, .y = 25, .width = 1.2, .speed = 7, .strength = .52, .life_us = 8000000, .algorithm = 2, .falloff = 2, .frequency = 100}};
    NtResult r = NT_RESULT_OK;
    for (int i = 0; i < 2 && r == NT_RESULT_OK; ++i) r = surface_field_blend(scene, &fields[i]);
    return r;
}

/* ---- atlas/emitter ----------------------------------------------------- */

void atlas_emitter_setup(Scene *s)
{
    s->size = (NtCellSize){160, 52};
    s->camera = (Camera){{24, 16, 36}, -33, -12, 0, 67, .15, 500, false, 65};
    s->env_style = 2;
    s->stars = 100;
    s->status_text = "AUTUMN DRIFT | Drag orbit \xc2\xb7 Shift-drag pan \xc2\xb7 Wheel travel \xc2\xb7 "
                     "Floor and wind are independent";
}

/* Material 1 of the autumn recipe: a five-stop OKLCH gradient, each leaf
 * starting 0.071 along it by its particle number and drifting 0.02 a
 * second, looping (math.c nrPaint and nrTrack). */
uint32_t autumn_color(uint64_t id, NtTimeUs now)
{
    static const double stops[5][3] = {{.74, .11, 35}, {.85, .12, 70}, {.63, .13, 22}, {.78, .08, 110}, {.63, .045, 340}};
    const double n = (double)id;
    double v = (0 + .071 * n + .02 * (double)now / 1000000.0 - 0) / 1;
    v -= old_floor(v);
    double phase = old_clamp(v, 0, 1) + n * 1;
    phase -= old_floor(phase);
    phase *= 5;
    const int a = (int)phase, b = (a + 1) % 5;
    const double t = phase - a;
    double c[3];
    for (int k = 0; k < 3; ++k) {
        double d = stops[b][k] - stops[a][k];
        if (k == 2) {
            while (d > 180) d -= 360;
            while (d < -180) d += 360;
        }
        c[k] = stops[a][k] + d * t;
    }
    return old_lab_color(c[0], c[1] * old_cos(c[2]), c[1] * old_sin(c[2]));
}

NtResult atlas_emitter_samples(const Scene *scene, int profile)
{
    (void)profile;
    const NtLayerCamera view = scene_layer_view(scene);
    NtResult r = floor_draw(scene->raster, &view, 0, .16, NT_SAMPLE_HALF_BLOCK);
    NtParticleEmitter *emitter = NULL;
    if (r == NT_RESULT_OK) r = volume_simulate(scene, 0, &emitter);
    if (r == NT_RESULT_OK && scene->particles && !volume_dump(emitter, scene->particles)) r = NT_RESULT_TRANSPORT_FAILED;
    static NtParticleState states[4096];
    size_t count = 0;
    if (r == NT_RESULT_OK) r = nt_particle_emitter_states(emitter, states, 4096, &count);
    const uint64_t step = ((scene->now + 1) * 120 - 1) / 1000000;
    for (size_t i = 0; r == NT_RESULT_OK && i < count; ++i) {
        const NtParticleState *p = &states[i];
        const double age = (step - p->born_step) / 120.0, life = p->life_steps / 120.0;
        const double fade = old_clamp(age / (.12 + .001), 0, 1) * old_clamp((life - age) / (.7 + .001), 0, 1) * .95;
        const Leaf leaf = {{p->position[0], p->position[1], p->position[2]}, p->size, p->angle + age * 65,
                           old_sin(age * 1.4 * 360 + p->angle) * 55 + age * 90, age * 45, 0, .75, .22, 0, false};
        r = draw_leaf(scene->raster, &view, &leaf, autumn_color(p->serial + 1, scene->now), fade,
                      PARTICLE_OWNER | (p->slot + 1));
    }
    /* Settled leaves lie flat at 0.7, owned as deposits. */
    size_t slots = 0, tiles = 0;
    if (r == NT_RESULT_OK) r = nt_deposits_capacity(volume_deposits(), &slots, &tiles);
    for (uint32_t i = 0; r == NT_RESULT_OK && i < slots; ++i) {
        bool used;
        NtDeposit deposit;
        r = nt_deposits_get(volume_deposits(), i, &used, &deposit);
        if (r != NT_RESULT_OK || !used) continue;
        const NtParticleState *d = &deposit.particle;
        const Leaf leaf = {{d->position[0], d->position[1], d->position[2]}, d->size, d->angle, 0, 0, 0, .75, .22, 0, true};
        r = draw_leaf(scene->raster, &view, &leaf, autumn_color(d->serial + 1, scene->now), .7, DEPOSIT_OWNER | (i + 1));
    }
    /* Past 100 deposits, settled leaves merge into the floor's tiles. */
    if (r == NT_RESULT_OK) r = volume_tiles(scene, emitter);
    nt_particle_emitter_destroy(emitter);
    return r;
}
