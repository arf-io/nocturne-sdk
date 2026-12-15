#include "canvas_internal.h"
#include "camera_rig_internal.h"
#include "allocator.h"

#include <nocturne/backdrop.h>

#include <math.h>
#include <string.h>
#include "nt_math.h"

#define STOCK_CELL 10.0
#define STOCK_RADIUS 100.0

/* ---- Projection and stock stars -------------------------------------------- */

NtResult nt_backdrop_project(void *user, const NtBackdropView *view, const NtCameraPose *camera, NtVec3 world,
                             bool *visible, double *x, double *y, double *depth)
{
    (void)user;
    if (!view || !camera || !visible || !x || !y || !depth) return NT_RESULT_INVALID_ARGUMENT;
    NtVec3 r, u, f;
    nt_camera_basis(camera, view->math, &r, &u, &f);
    const NtVec3 d = v_sub(world, camera->position);
    const double z = v_dot(d, f);
    *visible = false;
    if (!(z >= view->near_depth && z <= view->far_depth)) return NT_RESULT_OK;
    const double half = view->fov_degrees / 2;
    const double tangent = view->math ? nt_camera_sin(view->math, half) / nt_camera_cos(view->math, half) :
                                        nt_tan(view->fov_degrees * NT_CAMERA_PI / 360);
    const double focal = view->size.columns / (2 * tangent);
    *x = view->size.columns / 2.0 + v_dot(d, r) * focal / z;
    *y = view->size.rows / 2.0 - v_dot(d, u) * (focal / 2) / z;
    *depth = z;
    *visible = isfinite(*x) && isfinite(*y);
    return NT_RESULT_OK;
}

static uint32_t mix32(uint32_t x)
{
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu;
    return x ^ (x >> 16);
}
static double unit(uint32_t seed, uint32_t index) { return mix32(seed ^ ((index + 1u) * 0x9e3779b1u)) / 4294967296.0; }

NtResult nt_star_hash(void *user, const NtBackdropView *view, int32_t cx, int32_t cy, int32_t cz, uint32_t index,
                      NtStar *out)
{
    (void)view;
    if (!out) return NT_RESULT_INVALID_ARGUMENT;
    const uint32_t seed = mix32((user ? ((const NtStarHash *)user)->seed : 0) ^ (uint32_t)cx * 73856093u ^
                                (uint32_t)cy * 19349663u ^ (uint32_t)cz * 83492791u);
    *out = (NtStar){.position = {unit(seed, index * 6), unit(seed, index * 6 + 1), unit(seed, index * 6 + 2)}, .previous = {0, 0, 0}, .has_previous = false,
                    .luminance = unit(seed, index * 6 + 3), .hue = unit(seed, index * 6 + 4), .phase = unit(seed, index * 6 + 5), .seed = seed};
    return NT_RESULT_OK;
}

static bool share(double v) { return v >= 0 && v <= 1; }

static double wrap_unit(double v)
{
    if (!isfinite(v)) return 0;
    v -= floor(v);
    return v < 1 ? v : 0;
}

static bool twinkles(const NtTwinkle *t)
{
    return t->shape != NT_TWINKLE_NONE && (t->period_us || t->period_range_us);
}

static const NtRgba PALE = {235, 235, 245, 255};

static NtRgba pick(const NtRgba *palette, size_t count, double at, NtRgba fallback)
{
    if (!count) return fallback;
    size_t i = (size_t)(wrap_unit(at) * (double)count);
    return palette[i < count ? i : count - 1];
}

static bool style_valid(const NtStarStyle *s)
{
    return (s->palette || !s->palette_count) && share(s->alpha) && share(s->trail_alpha) && nt_twinkle_valid(&s->twinkle) &&
           (!s->glyph || (s->glyph >= 32 && s->glyph <= 0x10ffff)) &&
           (!s->glyphs[0] || (s->glyphs[0] >= 32 && s->glyphs[0] <= 0x10ffff)) &&
           (!s->glyphs[1] || (s->glyphs[1] >= 32 && s->glyphs[1] <= 0x10ffff)) &&
           (!s->glyphs[2] || (s->glyphs[2] >= 32 && s->glyphs[2] <= 0x10ffff));
}

static NtResult stock_look(const NtStarfield *layer, const NtStar *star, double distance, NtStarLook *out)
{
    const NtStarStyle *style = &layer->style;
    const double reach = layer->radius > 0 ? layer->radius : STOCK_RADIUS;
    const double light = (1 - distance / reach) * (.35 + .65 * star->luminance);
    double alpha = light;
    if (style->alpha) alpha *= style->alpha;
    *out = (NtStarLook){.color = pick(style->palette, style->palette_count, star->hue, style->color.alpha ? style->color : PALE),
                        .mark_count = alpha > 0, .trail_alpha = style->trail_alpha * (style->trail_by_light ? (light > 0 ? light : 0) : 1)};
    uint32_t glyph = style->glyph ? style->glyph : 0xb7;
    static const double steps[3] = {.45, .62, .8};
    for (int i = 0; i < 3; ++i)
        if (light >= steps[i] && style->glyphs[i]) glyph = style->glyphs[i];
    out->marks[0] = (NtStarMark){.alpha = alpha, .scalar = layer->output == NT_STARS_DOTS ? 0 : glyph};
    return NT_RESULT_OK;
}

/* The style's twinkle on a look, stock or custom. */
static void twinkle_look(const NtStarfield *layer, const NtBackdropView *view, const NtStar *star, NtStarLook *look)
{
    const NtStarStyle *style = &layer->style;
    if (!twinkles(&style->twinkle)) return;
    const double variation = mix32((uint32_t)(wrap_unit(star->phase) * 4294967295.0) ^ star->seed * 0x9e3779b1u) / 4294967296.0;
    double rise;
    const double level = nt_twinkle_level(&style->twinkle, view->time, star->phase, variation, &rise);
    for (size_t i = 0; i < look->mark_count && i < NT_STAR_MARKS; ++i) look->marks[i].alpha *= level;
    look->trail_alpha *= level;
    if (style->peak.alpha) look->color = nt_rgba_mix(look->color, style->peak, rise, NULL);
}

/* ---- Sample stage: field samples, then star fragments in a layer raster ------- */

typedef struct Stage {
    uint32_t width, height;
    NtRgba *base;                  /* Field or scene samples beneath any fragment. */
    NtLayerRaster *raster;         /* Dot starfields; NULL when there are none. */
    NtSamplingMode sampling;
    NtSampleAverage average;
    const NtBackdropField *field;
    const NtCanvas *scene;
    NtCanvasRender encode;
    bool fields;                   /* A SAMPLES field replaced the scene's samples. */
} Stage;

NT_DECLARE_ALIGNMENT(NtRgba);

/* The sampler's average of the selected samples, through nt_cell_sample_with. */
static NtResult mean(const NtCanvasPixel pixels[8], unsigned selected, NtSampleAverage average, NtRgba *out)
{
    NtCellSamples part = {0};
    for (unsigned k = 0; k < 8; ++k) {
        part.pixels[k] = pixels[k];
        if (!(selected & (1u << k))) part.pixels[k].color.alpha = 0;
        part.pixels[k].covered = false;
    }
    NtSampledCell cell;
    const NtResult result = nt_cell_sample_with(&part, (NtSampleOptions){.mode = NT_SAMPLE_CELL, .average = average}, &cell);
    if (result != NT_RESULT_OK) return result;
    *out = cell.style.background;
    out->alpha = 255;
    return NT_RESULT_OK;
}

static NtResult contrast_cell(const Stage *s, const NtCellSamples *samples, bool *done, NtSampledCell *cell)
{
    *done = false;
    const NtBackdropField *f = s->field;
    if (!f || !f->contrast || (s->sampling != NT_SAMPLE_BRAILLE && s->sampling != NT_SAMPLE_HYBRID)) return NT_RESULT_OK;
    NtRgba pixels[8];
    for (unsigned k = 0; k < 8; ++k) pixels[k] = samples->pixels[k].color;
    unsigned dots = 0;
    if (f->contrast(f->user, pixels, &dots) != NT_RESULT_OK || dots > 255) return NT_RESULT_CALLBACK_FAILED;
    if (!dots) {
        if (s->sampling == NT_SAMPLE_HYBRID) return NT_RESULT_OK;
        *cell = (NtSampledCell){.glyph = " ", .glyph_size = 1, .style = {.foreground = {0}, .background = {0}}, .owner = 0};
        *done = true;
        return mean(samples->pixels, 255, s->average, &cell->style.background);
    }
    static const unsigned bits[8] = {1, 8, 2, 16, 4, 32, 64, 128};
    unsigned braille = 0;
    for (unsigned k = 0; k < 8; ++k) if (dots & (1u << k)) braille |= bits[k];
    const uint32_t scalar = 0x2800 + braille;
    *cell = (NtSampledCell){.glyph = {(char)(0xe0 | (scalar >> 12)), (char)(0x80 | ((scalar >> 6) & 63)), (char)(0x80 | (scalar & 63)), 0},
                            .glyph_size = 3, .style = {.foreground = {0}, .background = {0}}, .owner = 0};
    *done = true;
    NtResult r = mean(samples->pixels, dots, s->average, &cell->style.foreground);
    if (r == NT_RESULT_OK && dots != 255) r = mean(samples->pixels, 255 ^ dots, s->average, &cell->style.background);
    return r;
}

/* A cell a star owns resolves through the layer raster; any other cell
 * through the scene's own encoding, the field's contrast rule or the sampler. */
static NtResult encode_cells(const Stage *s, NtFrame *frame)
{
    const uint32_t columns = s->width / 2, rows = s->height / 4;
    const bool contrast = s->field && s->field->contrast;
    bool remembered = false;
    NtRgba remembered_color = {0};
    NtSampledCell remembered_cell = {0};
    for (uint32_t y = 0; y < rows; ++y) for (uint32_t x = 0; x < columns; ++x) {
        const NtCellPoint at = {(int32_t)x, (int32_t)y};
        NtSampledCell cell = {0};
        NtResult result = NT_RESULT_OK;
        if (s->raster) result = nt_layer_raster_cell(s->raster, at, &cell);
        if (result == NT_RESULT_OK && !cell.owner) {
            if (s->scene && !s->fields) result = nt_canvas_cell(s->scene, at, s->encode, &cell);
            else {
                NtCellSamples samples;
                bool uniform = true;
                for (unsigned k = 0; k < 8; ++k) {
                    const size_t index = (size_t)(y * 4 + k / 2) * s->width + x * 2 + k % 2;
                    samples.pixels[k] = (NtCanvasPixel){.color = s->base[index]};
                    samples.background[k] = s->base[index];
                    uniform = uniform && !memcmp(&s->base[index], &samples.background[0], sizeof(NtRgba));
                }
                /* A cell of one color (a sky's whole background, most of a field)
                 * reduces as the previous such cell did: the reduction reads the
                 * samples alone. A contrast callback sees every cell itself. */
                const bool reuse = uniform && remembered && !contrast &&
                                   !memcmp(&remembered_color, &samples.background[0], sizeof(NtRgba));
                if (reuse) cell = remembered_cell;
                else {
                    bool done = false;
                    result = contrast_cell(s, &samples, &done, &cell);
                    if (result == NT_RESULT_OK && !done)
                        result = nt_cell_sample_with(&samples, (NtSampleOptions){.mode = s->sampling, .average = s->average}, &cell);
                    if (result == NT_RESULT_OK && uniform && !contrast) {
                        remembered = true;
                        remembered_color = samples.background[0];
                        remembered_cell = cell;
                    }
                }
            }
        }
        if (result == NT_RESULT_OK)
            result = nt_frame_set_glyph(frame, at, (NtByteView){cell.glyph, cell.glyph_size}, 1, cell.style, 0);
        if (result != NT_RESULT_OK) return result;
    }
    return NT_RESULT_OK;
}

/* ---- Layers ----------------------------------------------------------------- */

static bool field_valid(const NtBackdropField *f)
{
    return f->grid >= NT_BACKDROP_SAMPLES && f->grid <= NT_BACKDROP_DITHER &&
           (f->grid != NT_BACKDROP_DITHER || f->threshold) && f->sampling >= NT_SAMPLE_CELL &&
           f->sampling <= NT_SAMPLE_HYBRID && nt_average_valid(f->average);
}

static bool paint_valid(NtMixRules r)
{
    return nt_mix_rules_valid(&r);
}

static bool stars_valid(const NtStarfield *s)
{
    if (s->source < NT_STARS_LATTICE || s->source > NT_STARS_LIST || s->output < NT_STARS_GLYPHS ||
        s->output > NT_STARS_DOTS || !isfinite(s->trail_limit) || s->trail_limit < 0 || !paint_valid(s->paint) ||
        !style_valid(&s->style) || !isfinite(s->drift.velocity.x) || !isfinite(s->drift.velocity.y) ||
        !isfinite(s->drift.velocity.z) || !isfinite(s->drift.wrap) || s->drift.wrap < 0 ||
        s->tag.role < NT_LAYER_FILL || s->tag.role > NT_LAYER_BLADE || s->tag.sampling < NT_SAMPLE_CELL ||
        s->tag.sampling > NT_SAMPLE_HYBRID) return false;
    if (s->source == NT_STARS_LIST) return s->count <= 1000000;
    return isfinite(s->cell_size) && s->cell_size >= 0 && isfinite(s->radius) && s->radius >= 0 &&
           s->per_cell <= 4096 && (s->cull == NT_STARS_SPHERE || s->cull == NT_STARS_CUBE) &&
           s->radius / (s->cell_size ? s->cell_size : STOCK_CELL) < 4096;
}

static bool sample_stage(const NtBackdropLayer *l)
{
    return (l->kind == NT_BACKDROP_LAYER_FIELD && l->field.grid == NT_BACKDROP_SAMPLES) ||
           (l->kind == NT_BACKDROP_LAYER_STARS && l->stars.output == NT_STARS_DOTS);
}

static NtResult field_scalar(const NtBackdropField *f, const NtBackdropView *view, NtBackdropSample at, double *out)
{
    if (!f->scalar) { *out = 0; return NT_RESULT_OK; }
    return f->scalar(f->user, view, at, out);
}
static NtResult field_rgba(const NtBackdropField *f, const NtBackdropView *view, double value, NtRgba *out)
{
    if (!f->color) { *out = view->background; return NT_RESULT_OK; }
    return f->color(f->user, view, value, out);
}

static NtResult run_field_samples(const NtBackdropField *f, const NtBackdropView *view, Stage *s)
{
    for (uint32_t y = 0; y < s->height; ++y) for (uint32_t x = 0; x < s->width; ++x) {
        double value;
        NtRgba color;
        const NtBackdropSample at = {.x = x * .5, .y = y * .25, .width = .5, .height = .25};
        if (field_scalar(f, view, at, &value) != NT_RESULT_OK || !isfinite(value) ||
            field_rgba(f, view, value, &color) != NT_RESULT_OK) return NT_RESULT_CALLBACK_FAILED;
        s->base[(size_t)y * s->width + x] = color;
        if (s->raster && nt_layer_raster_background(s->raster, (NtCellPoint){(int32_t)x, (int32_t)y}, color) != NT_RESULT_OK)
            return NT_RESULT_CALLBACK_FAILED;
    }
    s->sampling = f->sampling;
    s->average = f->average;
    s->field = f;
    s->fields = true;
    return NT_RESULT_OK;
}

static NtResult field_color(const NtBackdropField *f, const NtBackdropView *view, NtBackdropSample at, NtRgba *out,
                            double *scalar)
{
    double value;
    if (field_scalar(f, view, at, &value) != NT_RESULT_OK || !isfinite(value)) return NT_RESULT_CALLBACK_FAILED;
    if (scalar) *scalar = value;
    if (out && field_rgba(f, view, value, out) != NT_RESULT_OK) return NT_RESULT_CALLBACK_FAILED;
    return NT_RESULT_OK;
}

static NtResult run_field_cells(const NtBackdropField *f, const NtBackdropView *view, NtCellLayer *cells)
{
    static const unsigned bits[8] = {1, 8, 2, 16, 4, 32, 64, 128};
    for (uint32_t y = 0; y < view->size.rows; ++y) for (uint32_t x = 0; x < view->size.columns; ++x) {
        NtLayerCell c = {.scalar = ' ', .foreground = {0}, .background = {0}};
        NtResult r = NT_RESULT_OK;
        if (f->grid == NT_BACKDROP_HALF || f->grid == NT_BACKDROP_VERTICAL) {
            const bool vertical = f->grid == NT_BACKDROP_VERTICAL;
            c.scalar = vertical ? 0x258c : 0x2580;
            const NtBackdropSample a = {.x = x, .y = y, .width = vertical ? .5 : 1, .height = vertical ? 1 : .5};
            const NtBackdropSample b = {.x = vertical ? x + .5 : x, .y = vertical ? y : y + .5, .width = a.width, .height = a.height};
            r = field_color(f, view, a, &c.foreground, NULL);
            if (r == NT_RESULT_OK) r = field_color(f, view, b, &c.background, NULL);
        } else if (f->grid == NT_BACKDROP_CELL) {
            r = field_color(f, view, (NtBackdropSample){.x = x, .y = y, .width = 1, .height = 1}, &c.background, NULL);
            c.foreground = c.background;
        } else {
            unsigned mask = 0;
            for (unsigned k = 0; k < 8 && r == NT_RESULT_OK; ++k) {
                double value, threshold;
                r = field_color(f, view, (NtBackdropSample){.x = x + (k % 2) * .5, .y = y + (k / 2) * .25, .width = .5, .height = .25}, NULL, &value);
                if (r == NT_RESULT_OK && f->threshold(f->user, (int32_t)x, (int32_t)y, k, &threshold) != NT_RESULT_OK)
                    r = NT_RESULT_CALLBACK_FAILED;
                if (r == NT_RESULT_OK && value - floor(value) > threshold) mask |= bits[k];
            }
            c.scalar = 0x2800 + mask;
            if (r == NT_RESULT_OK) r = field_color(f, view, (NtBackdropSample){.x = x, .y = y, .width = 1, .height = 1}, &c.foreground, NULL);
            c.background = f->background;
        }
        if (r == NT_RESULT_OK) r = nt_cell_layer_set(cells, (NtCellPoint){(int32_t)x, (int32_t)y}, c);
        if (r != NT_RESULT_OK) return r;
    }
    return NT_RESULT_OK;
}

typedef struct StarRun {
    const NtStarfield *layer;
    const NtBackdropView *view;
    NtCellLayer *cells;
    NtLayerRaster *raster;
    NtLayerTag tag;
} StarRun;

static NtResult project(const StarRun *run, const NtCameraPose *camera, NtVec3 world, bool *visible, double *x,
                        double *y, double *depth)
{
    const NtStarfield *l = run->layer;
    const NtResult r = l->project ? l->project(l->user, run->view, camera, world, visible, x, y, depth) :
                                    nt_backdrop_project(NULL, run->view, camera, world, visible, x, y, depth);
    if (r != NT_RESULT_OK) return NT_RESULT_CALLBACK_FAILED;
    if (!l->project && l->output == NT_STARS_DOTS && *visible) {
        *x *= 2;
        *y *= 4;
    }
    if (*visible && !(isfinite(*x) && isfinite(*y) && isfinite(*depth) && fabs(*x) < 1e9 && fabs(*y) < 1e9))
        *visible = false;
    return NT_RESULT_OK;
}

static double unit_alpha(double a) { return a < 0 ? 0 : a > 1 ? 1 : a; }

static NtResult add_dot(const StarRun *run, int64_t x, int64_t y, double depth, NtRgba color, double alpha)
{
    const NtCellSize grid = nt_layer_raster_samples(run->raster);
    if (x < 0 || y < 0 || x >= grid.columns || y >= grid.rows || !(alpha > 0)) return NT_RESULT_OK;
    const NtCellPoint sample = {(int32_t)x, (int32_t)y};
    const NtStarfield *l = run->layer;
    if (l->visible) {
        bool visible = false;
        if (l->visible(l->user, run->view, sample, depth, &visible) != NT_RESULT_OK) return NT_RESULT_CALLBACK_FAILED;
        if (!visible) return NT_RESULT_OK;
    }
    const NtLayerFragment fragment = {.sample = sample, .depth = depth, .color = color, .alpha = unit_alpha(alpha), .tag = run->tag};
    return nt_layer_raster_fragment(run->raster, &fragment);
}

static NtResult draw_star(const StarRun *run, const NtStar *star)
{
    const NtStarfield *l = run->layer;
    const NtBackdropView *v = run->view;
    const NtVec3 d = v_sub(star->position, v->camera.position);
    const double distance = sqrt(v_dot(d, d));
    bool visible;
    double x, y, depth;
    NtResult r = project(run, &v->camera, star->position, &visible, &x, &y, &depth);
    if (r != NT_RESULT_OK || !visible) return r;
    const bool dots = l->output == NT_STARS_DOTS;
    if (!dots && (x < 0 || y < 0 || x >= v->size.columns || y >= v->size.rows)) return NT_RESULT_OK;
    NtStarLook look;
    r = l->look ? l->look(l->user, v, star, distance, depth, &look) : stock_look(l, star, distance, &look);
    if (r != NT_RESULT_OK || look.mark_count > NT_STAR_MARKS) return NT_RESULT_CALLBACK_FAILED;
    if (!look.mark_count) return NT_RESULT_OK;
    twinkle_look(l, v, star, &look);
    bool trail = false;
    if (!dots && look.trail_alpha > 0 && (star->has_previous || v->has_previous)) {
        double px, py, pz;
        r = star->has_previous ? project(run, &v->camera, star->previous, &visible, &px, &py, &pz) :
                                 project(run, &v->previous, star->position, &visible, &px, &py, &pz);
        if (r != NT_RESULT_OK) return r;
        if (visible && (!l->trail_limit || nt_hypot(x - px, (y - py) * 2) < l->trail_limit)) {
            r = nt_cell_layer_line(run->cells, x, y, px, py, look.color, unit_alpha(look.trail_alpha), l->paint);
            if (r != NT_RESULT_OK) return r;
            trail = true;
        }
    }
    for (size_t i = 0; i < look.mark_count; ++i) {
        const NtStarMark *m = &look.marks[i];
        if (isnan(m->alpha)) return NT_RESULT_CALLBACK_FAILED;
        if (dots) {
            r = add_dot(run, (int64_t)floor(x) + m->dx, (int64_t)floor(y) + m->dy, depth, look.color, m->alpha);
            if (r != NT_RESULT_OK) return r;
            continue;
        }
        if (m->when < NT_STAR_MARK_ALWAYS || m->when > NT_STAR_MARK_WITH_TRAIL) return NT_RESULT_CALLBACK_FAILED;
        if ((m->when == NT_STAR_MARK_WITHOUT_TRAIL && trail) || (m->when == NT_STAR_MARK_WITH_TRAIL && !trail)) continue;
        if (m->dot) {
            const double sx = floor((x + m->dx) * 2 + .5), sy = floor((y + m->dy) * 4 + .5);
            if (sx < 0 || sy < 0 || sx >= v->size.columns * 2.0 || sy >= v->size.rows * 4.0) continue;
            r = nt_cell_layer_dot(run->cells, (NtCellPoint){(int32_t)sx, (int32_t)sy}, look.color, unit_alpha(m->alpha),
                                  l->paint);
        } else {
            if (m->scalar < 32 || m->scalar > 0x10ffff) return NT_RESULT_CALLBACK_FAILED;
            const double cx = floor(x + m->dx), cy = floor(y + m->dy);
            if (cx < 0 || cy < 0 || cx >= v->size.columns || cy >= v->size.rows) continue;
            r = nt_cell_layer_glyph(run->cells, (NtCellPoint){(int32_t)cx, (int32_t)cy}, m->scalar, look.color,
                                    unit_alpha(m->alpha), l->paint);
        }
        if (r != NT_RESULT_OK) return r;
    }
    return NT_RESULT_OK;
}

static bool drifts(const NtStarDrift *d) { return d->velocity.x != 0 || d->velocity.y != 0 || d->velocity.z != 0; }

static double wrap_axis(double value, double center, double half)
{
    const double span = 2 * half, local = value - center + half;
    return center - half + (local - span * floor(local / span));
}

static NtVec3 drifted(const NtStarfield *l, const NtBackdropView *v, NtVec3 at, double seconds)
{
    const double half = l->drift.wrap > 0 ? l->drift.wrap : l->radius > 0 ? l->radius : STOCK_RADIUS;
    const NtVec3 c = v->camera.position, moved = v_add(at, v_scale(l->drift.velocity, seconds));
    return (NtVec3){wrap_axis(moved.x, c.x, half), wrap_axis(moved.y, c.y, half), wrap_axis(moved.z, c.z, half)};
}

static double cell_size_of(const NtStarfield *l) { return l->cell_size ? l->cell_size : STOCK_CELL; }

/* How far a lattice has been carried by the view's time. After 2^30 cells along an axis it starts over, so a cell's number
 * stays one at any velocity and time. */
static NtVec3 carried(const NtStarfield *l, const NtBackdropView *v)
{
    const double seconds = (double)v->time / 1e6, most = cell_size_of(l) * 1073741824.0;
    const double way[3] = {l->drift.velocity.x * seconds, l->drift.velocity.y * seconds, l->drift.velocity.z * seconds};
    double out[3];
    for (int k = 0; k < 3; ++k) out[k] = isfinite(way[k]) && isfinite(most) ? fmod(way[k], most) : 0;
    return (NtVec3){out[0], out[1], out[2]};
}

static NtResult generate_still(const NtStarfield *l, const NtBackdropView *v, int32_t x, int32_t y, int32_t z, uint32_t i,
                               NtStar *out);

/* A star where its layer's drift has carried it by the view's time. */
static NtResult generate(const NtStarfield *l, const NtBackdropView *v, int32_t x, int32_t y, int32_t z, uint32_t i,
                         NtStar *out)
{
    const NtResult r = generate_still(l, v, x, y, z, i, out);
    if (r != NT_RESULT_OK || !drifts(&l->drift)) return r;
    const NtVec3 home = out->position;
    if (l->source == NT_STARS_LATTICE) {
        /* The whole lattice moves as one: run_stars visits the cells the camera is among now. */
        out->position = v_add(home, carried(l, v));
        if (l->drift.trail_us) {
            const NtTimeUs shown = v->time > l->drift.trail_us ? l->drift.trail_us : v->time;
            out->previous = v_sub(out->position, v_scale(l->drift.velocity, (double)shown / 1e6));
            out->has_previous = true;
        }
        return NT_RESULT_OK;
    }
    const double now = (double)v->time / 1e6, half = l->drift.wrap > 0 ? l->drift.wrap : l->radius > 0 ? l->radius : STOCK_RADIUS;
    out->position = drifted(l, v, home, now);
    if (l->drift.trail_us) {
        const double before = v->time > l->drift.trail_us ? (double)(v->time - l->drift.trail_us) / 1e6 : 0;
        const NtVec3 was = drifted(l, v, home, before), d = v_sub(out->position, was);
        /* A star that wrapped during the exposure has no streak across the box. */
        if (fabs(d.x) < half && fabs(d.y) < half && fabs(d.z) < half) {
            out->previous = was;
            out->has_previous = true;
        }
    }
    return NT_RESULT_OK;
}

static NtResult generate_still(const NtStarfield *l, const NtBackdropView *v, int32_t x, int32_t y, int32_t z, uint32_t i,
                               NtStar *out)
{
    if (!l->star) {
        const NtResult r = nt_star_hash(NULL, v, x, y, z, i, out);
        const double size = cell_size_of(l);
        out->position = l->source == NT_STARS_LIST ?
            v_add(v->camera.position, v_scale(v_sub(out->position, (NtVec3){.5, .5, .5}), 2 * (l->radius ? l->radius : STOCK_RADIUS))) :
            (NtVec3){(x + out->position.x) * size, (y + out->position.y) * size, (l->mirror_z ? -1 : 1) * (z + out->position.z) * size};
        return r;
    }
    return l->star(l->user, v, x, y, z, i, out);
}

static bool beyond(NtVec3 d, double half) { return fabs(d.x) > half || fabs(d.y) > half || fabs(d.z) > half; }

static NtResult run_stars(const StarRun *run)
{
    const NtStarfield *l = run->layer;
    const NtBackdropView *v = run->view;
    NtStar star;
    if (l->source == NT_STARS_LIST) {
        for (size_t i = 0; i < l->count; ++i) {
            if (generate(l, v, 0, 0, 0, (uint32_t)i, &star) != NT_RESULT_OK) return NT_RESULT_CALLBACK_FAILED;
            const NtResult r = draw_star(run, &star);
            if (r != NT_RESULT_OK) return r;
        }
        return NT_RESULT_OK;
    }
    /* Where the camera is among the lattice's cells: a drift carries them past it. */
    const NtVec3 among = drifts(&l->drift) ? v_sub(v->camera.position, carried(l, v)) : v->camera.position;
    const double s = cell_size_of(l), cx = among.x, cy = among.y, cz = l->mirror_z ? -among.z : among.z,
                 rr = l->radius ? l->radius : STOCK_RADIUS;
    const unsigned per_cell = l->per_cell ? l->per_cell : 1;
    int64_t lo[3], hi[3];
    if (l->cull == NT_STARS_SPHERE) {
        const double c[3] = {cx, cy, cz};
        for (int k = 0; k < 3; ++k) { lo[k] = (int64_t)floor((c[k] - rr) / s); hi[k] = (int64_t)floor((c[k] + rr) / s); }
    } else {
        int64_t n = (int64_t)(rr / s) + 1;
        if (l->max_extent && n > (int64_t)l->max_extent) n = l->max_extent;
        const double c[3] = {cx, cy, cz};
        for (int k = 0; k < 3; ++k) { const int64_t m = (int64_t)floor(c[k] / s); lo[k] = m - n; hi[k] = m + n; }
    }
    for (int64_t z = lo[2]; z <= hi[2]; ++z) for (int64_t y = lo[1]; y <= hi[1]; ++y) for (int64_t x = lo[0]; x <= hi[0]; ++x) {
        if (l->cull == NT_STARS_SPHERE) {
            double dx = fmax(x * s - cx, 0), dy = fmax(y * s - cy, 0), dz = fmax(z * s - cz, 0);
            if (cx - (x + 1) * s > dx) dx = cx - (x + 1) * s;
            if (cy - (y + 1) * s > dy) dy = cy - (y + 1) * s;
            if (cz - (z + 1) * s > dz) dz = cz - (z + 1) * s;
            if (dx * dx + dy * dy + dz * dz > rr * rr) continue;
        }
        for (uint32_t i = 0; i < per_cell; ++i) {
            if (generate(l, v, (int32_t)x, (int32_t)y, (int32_t)z, i, &star) != NT_RESULT_OK)
                return NT_RESULT_CALLBACK_FAILED;
            if (l->drift.wrap > 0 && drifts(&l->drift) && beyond(v_sub(star.position, v->camera.position), l->drift.wrap)) continue;
            const NtResult r = draw_star(run, &star);
            if (r != NT_RESULT_OK) return r;
        }
    }
    return NT_RESULT_OK;
}

static NtResult run_cells(const NtBackdropCells *c, const NtBackdropView *view, NtCellLayer *cells)
{
    for (uint32_t y = 0; y < view->size.rows; ++y) for (uint32_t x = 0; x < view->size.columns; ++x) {
        bool visible = false;
        uint32_t scalar = ' ';
        NtRgba color = {0};
        double alpha = 0;
        const NtResult got = c->cell ? c->cell(c->user, view, (int32_t)x, (int32_t)y, &visible, &scalar, &color, &alpha) :
                                       nt_cell_stars_sample(&c->stars, view->time, (int32_t)x, (int32_t)y, &visible, &scalar, &color, &alpha);
        if (got != NT_RESULT_OK || (visible && (scalar < 32 || scalar > 0x10ffff || isnan(alpha)))) return NT_RESULT_CALLBACK_FAILED;
        if (!visible) continue;
        const NtResult r = nt_cell_layer_glyph(cells, (NtCellPoint){(int32_t)x, (int32_t)y}, scalar, color,
                                               unit_alpha(alpha), c->paint);
        if (r != NT_RESULT_OK) return r;
    }
    return NT_RESULT_OK;
}

static bool view_valid(const NtBackdropView *v)
{
    return v->size.columns && v->size.rows && v->size.columns <= 65536 && v->size.rows <= 65536 &&
           nt_camera_pose_valid(&v->camera) && (!v->has_previous || nt_camera_pose_valid(&v->previous)) &&
           v->fov_degrees > 0 && v->fov_degrees < 180 && isfinite(v->near_depth) && isfinite(v->far_depth) &&
           v->near_depth <= v->far_depth;
}

static NtResult render(const NtBackdropLayer *layers, size_t count, const NtBackdropView *given,
                       const NtCanvas *scene, NtCanvasRender encode, NtFrame *frame)
{
    if ((!layers && count) || !given || (!frame && !given->target)) return NT_RESULT_INVALID_ARGUMENT;
    const NtCellSize size = frame ? nt_frame_size(frame) : given->size;
    NtBackdropView resolved = *given;
    if (!resolved.size.columns && !resolved.size.rows) resolved.size = size;
    if (!resolved.fov_degrees) resolved.fov_degrees = 60;
    if (!resolved.near_depth && !resolved.far_depth) {
        resolved.near_depth = .1;
        resolved.far_depth = 1000;
    }
    if (resolved.flight) {
        const NtTimeUs elapsed = resolved.time > resolved.flight_start_us ? resolved.time - resolved.flight_start_us : 0;
        const NtTimeUs before = elapsed > resolved.exposure_us ? elapsed - resolved.exposure_us : 0;
        if (nt_flight_pose(resolved.flight, elapsed, resolved.math, &resolved.camera) != NT_RESULT_OK ||
            nt_flight_pose(resolved.flight, before, resolved.math, &resolved.previous) != NT_RESULT_OK)
            return NT_RESULT_INVALID_ARGUMENT;
        resolved.has_previous = resolved.exposure_us > 0;
    }
    const NtBackdropView *view = &resolved;
    if (!view_valid(view) || size.columns != view->size.columns || size.rows != view->size.rows)
        return NT_RESULT_INVALID_ARGUMENT;
    if (scene) {
        const NtCellSize samples = nt_canvas_size(scene);
        if (samples.columns != size.columns * 2 || samples.rows != size.rows * 4) return NT_RESULT_INVALID_ARGUMENT;
    }
    NtLayerRaster *const target = view->target;
    if (target) {
        const NtCellSize samples = nt_layer_raster_samples(target);
        if (scene || samples.columns != size.columns * 2 || samples.rows != size.rows * 4)
            return NT_RESULT_INVALID_ARGUMENT;
    }
    bool cell_stage = false, any_dots = false;
    for (size_t i = 0; i < count; ++i) {
        const NtBackdropLayer *l = &layers[i];
        if (l->kind < NT_BACKDROP_LAYER_FIELD || l->kind > NT_BACKDROP_LAYER_PAINT ||
            (l->kind == NT_BACKDROP_LAYER_FIELD && !field_valid(&l->field)) ||
            (l->kind == NT_BACKDROP_LAYER_STARS && !stars_valid(&l->stars)) ||
            (l->kind == NT_BACKDROP_LAYER_CELLS && (!paint_valid(l->cells.paint) ||
                                                    (!l->cells.cell && !nt_cell_stars_valid(&l->cells.stars)))) ||
            (l->kind == NT_BACKDROP_LAYER_PAINT && !l->paint.paint)) return NT_RESULT_INVALID_ARGUMENT;
        if (sample_stage(l)) {
            if (cell_stage) return NT_RESULT_INVALID_ARGUMENT;
            any_dots |= l->kind == NT_BACKDROP_LAYER_STARS;
        } else cell_stage = true;
    }
    if (target && cell_stage) return NT_RESULT_INVALID_ARGUMENT;
    NtAllocator heap;
    if (!nt_allocator_get(view->allocator, &heap)) return NT_RESULT_INVALID_ARGUMENT;
    Stage s = {size.columns * 2, size.rows * 4, NULL, NULL, NT_SAMPLE_HYBRID, NT_AVERAGE_LINEAR, NULL, scene, encode,
               false};
    const size_t n = (size_t)s.width * s.height;
    s.base = nt_allocate(&heap, n * sizeof(*s.base), NT_ALIGNMENT(NtRgba));
    if (!s.base) return NT_RESULT_ALLOCATION_FAILED;
    NtResult result = NT_RESULT_OK;
    for (size_t i = 0; i < n; ++i) {
        NtCanvasPixel pixel = {.color = view->background};
        if (scene) result = nt_canvas_pixel(scene, (NtCellPoint){(int32_t)(i % s.width), (int32_t)(i / s.width)}, &pixel);
        if (result != NT_RESULT_OK) break;
        s.base[i] = pixel.color;
    }
    if (target) s.raster = target;
    else if (result == NT_RESULT_OK && any_dots) {
        NtLayerRasterOptions options = view->raster;
        options.cells = size;
        options.sampling = NT_SAMPLE_BRAILLE;
        result = nt_layer_raster_create(view->allocator, &options, &s.raster);
        for (size_t i = 0; result == NT_RESULT_OK && i < n; ++i)
            result = nt_layer_raster_background(s.raster, (NtCellPoint){(int32_t)(i % s.width), (int32_t)(i / s.width)},
                                                s.base[i]);
    }
    NtCellLayer *cells = NULL;
    for (size_t i = 0; i < count && result == NT_RESULT_OK; ++i) {
        const NtBackdropLayer *l = &layers[i];
        if (!sample_stage(l) && !cells) {
            result = encode_cells(&s, frame);
            if (result == NT_RESULT_OK) result = nt_cell_layer_create(view->allocator, size, &cells);
            if (result == NT_RESULT_OK) result = nt_cell_layer_read_frame(cells, frame);
            if (result != NT_RESULT_OK) break;
        }
        switch (l->kind) {
        case NT_BACKDROP_LAYER_FIELD:
            result = l->field.grid == NT_BACKDROP_SAMPLES ? run_field_samples(&l->field, view, &s) :
                                                            run_field_cells(&l->field, view, cells);
            break;
        case NT_BACKDROP_LAYER_STARS: {
            NtLayerTag tag = l->stars.tag;
            if (!tag.owner && target && view->star_tag.owner) tag = view->star_tag;
            if (!tag.owner) tag = (NtLayerTag){.owner = (uint32_t)i + 1, .role = NT_LAYER_DETAIL, .priority = 2, .sampling = NT_SAMPLE_BRAILLE};
            const StarRun run = {&l->stars, view, cells, s.raster, tag};
            result = run_stars(&run);
            break;
        }
        case NT_BACKDROP_LAYER_CELLS: result = run_cells(&l->cells, view, cells); break;
        case NT_BACKDROP_LAYER_PAINT:
            result = l->paint.paint(l->paint.user, view, cells) == NT_RESULT_OK ? NT_RESULT_OK : NT_RESULT_CALLBACK_FAILED;
            break;
        }
    }
    if (result == NT_RESULT_OK && !target)
        result = cells ? nt_cell_layer_write_frame(cells, frame) : encode_cells(&s, frame);
    nt_cell_layer_destroy(cells);
    if (!target) nt_layer_raster_destroy(s.raster);
    nt_release(&heap, s.base, n * sizeof(*s.base), NT_ALIGNMENT(NtRgba));
    return result;
}

bool nt_backdrop_animates(const NtBackdropLayer *layers, size_t count, const NtBackdropView *view)
{
    if (view && view->flight) return true;
    for (size_t i = 0; layers && i < count; ++i) {
        const NtBackdropLayer *l = &layers[i];
        if (l->kind == NT_BACKDROP_LAYER_STARS && (twinkles(&l->stars.style.twinkle) || drifts(&l->stars.drift))) return true;
        if (l->kind == NT_BACKDROP_LAYER_CELLS && !l->cells.cell && twinkles(&l->cells.stars.twinkle)) return true;
    }
    return false;
}

NtResult nt_backdrop_render(const NtBackdropLayer *layers, size_t count, const NtBackdropView *view, NtFrame *frame)
{
    return render(layers, count, view, NULL, (NtCanvasRender){.sample = {.mode = NT_SAMPLE_HYBRID, .average = NT_AVERAGE_LINEAR}, .coverage = NT_COVERAGE_GEOMETRIC},
                  frame);
}

NtResult nt_backdrop_render_over(const NtBackdropLayer *layers, size_t count, const NtBackdropView *view,
                                 const NtCanvas *scene, NtCanvasRender encode, NtFrame *frame)
{
    if (!scene) return NT_RESULT_INVALID_ARGUMENT;
    return render(layers, count, view, scene, encode, frame);
}
