#include <nocturne/backdrop.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "backdrop line %d: %s\n", __LINE__, #condition); return 1; \
} } while (0)
#define OK(call) CHECK((call) == NT_RESULT_OK)

static uint32_t scalar_at(const NtFrame *frame, int32_t x, int32_t y, NtCellStyle *style)
{
    NtCellView v;
    if (nt_frame_cell(frame, (NtCellPoint){x, y}, &v) != NT_RESULT_OK) return 0;
    if (style) *style = v.style;
    const unsigned char *b = (const unsigned char *)v.glyph.data;
    if (!v.glyph.count) return ' ';
    if (v.glyph.count == 1) return b[0];
    if (v.glyph.count == 2) return ((b[0] & 31u) << 6) | (b[1] & 63u);
    return ((b[0] & 15u) << 12) | ((b[1] & 63u) << 6) | (b[2] & 63u);
}
static bool same(NtRgba a, NtRgba b) { return a.red == b.red && a.green == b.green && a.blue == b.blue; }

static const NtRgba red = {200, 0, 0, 255}, blue = {0, 0, 200, 255}, black = {0, 0, 0, 255};

static NtResult column_scalar(void *user, const NtBackdropView *view, NtBackdropSample at, double *out)
{
    (void)user; (void)view;
    *out = at.x + at.width / 2;  /* Sample center, in cells. */
    return NT_RESULT_OK;
}
static NtResult split_color(void *user, const NtBackdropView *view, double scalar, NtRgba *out)
{
    (void)user; (void)view;
    *out = fmod(scalar, 1) < .5 ? red : blue;  /* Left half of each cell red. */
    return NT_RESULT_OK;
}
static NtResult half_threshold(void *user, int32_t x, int32_t y, unsigned dot, double *out)
{
    (void)user; (void)x; (void)y; (void)dot;
    *out = .5;
    return NT_RESULT_OK;
}
static NtResult left_dots(void *user, const NtRgba pixels[8], unsigned *dots)
{
    (void)user;
    *dots = 0;
    for (unsigned k = 0; k < 8; ++k) if (pixels[k].red) *dots |= 1u << k;
    return NT_RESULT_OK;
}

static NtBackdropView view_of(NtCellSize size)
{
    NtBackdropView v = {0};
    v.size = size;
    v.background = black;
    v.camera = (NtCameraPose){.position = {0, 0, 0}, .yaw = 0, .pitch = 0, .roll = 0};
    v.fov_degrees = 90;
    v.near_depth = .1;
    v.far_depth = 100;
    return v;
}

static int fields(void)
{
    NtFrame *frame;
    OK(nt_frame_create(NULL, (NtCellSize){4, 2}, &frame));
    const NtBackdropView view = view_of((NtCellSize){4, 2});
    NtBackdropLayer layer = {0};
    layer.kind = NT_BACKDROP_LAYER_FIELD;
    layer.field = (NtBackdropField){.scalar = column_scalar, .color = split_color, .threshold = half_threshold,
                                    .grid = NT_BACKDROP_SAMPLES, .sampling = NT_SAMPLE_HALF_BLOCK,
                                    .average = NT_AVERAGE_SRGB, .background = black};
    NtCellStyle style;
    /* Samples, half-block reduction: each half averages one red and one blue column. */
    OK(nt_backdrop_render(&layer, 1, &view, frame));
    CHECK(scalar_at(frame, 2, 1, &style) == 0x2580 && same(style.foreground, (NtRgba){100, 0, 100, 255}));
    /* A contrast rule splits the cell into braille over the remaining samples. */
    layer.field.sampling = NT_SAMPLE_BRAILLE;
    layer.field.contrast = left_dots;
    OK(nt_backdrop_render(&layer, 1, &view, frame));
    CHECK(scalar_at(frame, 0, 0, &style) == 0x2800 + 1 + 2 + 4 + 64 && same(style.foreground, red) &&
          same(style.background, blue));
    layer.field.contrast = NULL;
    /* Direct encodings. */
    layer.field.grid = NT_BACKDROP_VERTICAL;
    OK(nt_backdrop_render(&layer, 1, &view, frame));
    CHECK(scalar_at(frame, 1, 0, &style) == 0x258c && same(style.foreground, red) && same(style.background, blue));
    layer.field.grid = NT_BACKDROP_HALF;
    OK(nt_backdrop_render(&layer, 1, &view, frame));
    CHECK(scalar_at(frame, 3, 1, &style) == 0x2580 && same(style.foreground, blue) && same(style.background, blue));
    layer.field.grid = NT_BACKDROP_CELL;
    OK(nt_backdrop_render(&layer, 1, &view, frame));
    CHECK(scalar_at(frame, 0, 0, &style) == ' ' && same(style.background, blue));
    /* Dither: the right samples' scalars have fraction .75 > .5, the left .25. */
    layer.field.grid = NT_BACKDROP_DITHER;
    OK(nt_backdrop_render(&layer, 1, &view, frame));
    CHECK(scalar_at(frame, 2, 0, &style) == 0x2800 + 8 + 16 + 32 + 128 && same(style.background, black));
    layer.field.threshold = NULL;
    CHECK(nt_backdrop_render(&layer, 1, &view, frame) == NT_RESULT_INVALID_ARGUMENT);
    nt_frame_destroy(frame);
    return 0;
}

typedef struct Count { unsigned calls; double depth; } Count;

static NtResult ahead(void *user, const NtBackdropView *view, int32_t cx, int32_t cy, int32_t cz, uint32_t i, NtStar *out)
{
    (void)view; (void)cx; (void)cy; (void)cz;
    Count *c = user;
    ++c->calls;
    *out = (NtStar){.position = {0, 0, -(i ? c->depth * 2 : c->depth)}, .luminance = 1, .seed = i};
    return NT_RESULT_OK;
}
static NtResult bright(void *user, const NtBackdropView *view, const NtStar *star, double d, double z, NtStarLook *out)
{
    (void)user; (void)view; (void)d; (void)z;
    *out = (NtStarLook){.color = star->seed ? blue : red, .mark_count = 1, .trail_alpha = 1};
    out->marks[0] = (NtStarMark){.alpha = 1, .scalar = '+'};
    return NT_RESULT_OK;
}
static NtResult lattice_star(void *user, const NtBackdropView *view, int32_t cx, int32_t cy, int32_t cz, uint32_t i, NtStar *out)
{
    ++((Count *)user)->calls;
    return nt_star_hash(NULL, view, cx, cy, cz, i, out);
}
static NtResult failing(void *user, const NtBackdropView *view, NtCellLayer *cells)
{
    (void)user; (void)view; (void)cells;
    return NT_RESULT_INVALID_ARGUMENT;
}

static int stars(void)
{
    NtFrame *frame;
    OK(nt_frame_create(NULL, (NtCellSize){20, 10}, &frame));
    NtBackdropView view = view_of((NtCellSize){20, 10});
    NtBackdropLayer layer = {0};
    Count count = {0, 10};
    layer.kind = NT_BACKDROP_LAYER_STARS;
    layer.stars = (NtStarfield){.source = NT_STARS_LIST, .count = 1, .star = ahead, .look = bright, .user = &count};
    /* The stock projection puts a star straight ahead at the center cell. */
    OK(nt_backdrop_render(&layer, 1, &view, frame));
    NtCellStyle style;
    CHECK(scalar_at(frame, 10, 5, &style) == '+' && same(style.foreground, red) && count.calls == 1);
    /* Two dots on one sample: the nearer, opaque red covers the farther blue. */
    layer.stars.count = 2;
    layer.stars.output = NT_STARS_DOTS;
    OK(nt_backdrop_render(&layer, 1, &view, frame));
    CHECK(scalar_at(frame, 10, 5, &style) == 0x2800 + 1 && same(style.foreground, red) && same(style.background, black));
    /* A trail from the previous camera reaches across cells before the mark. */
    layer.stars.count = 1;
    layer.stars.output = NT_STARS_GLYPHS;
    view.previous = (NtCameraPose){.position = {-4, 0, 0}, .yaw = 0, .pitch = 0, .roll = 0};
    view.has_previous = true;
    OK(nt_backdrop_render(&layer, 1, &view, frame));
    CHECK(scalar_at(frame, 10, 5, NULL) == '+' && scalar_at(frame, 13, 5, NULL) >= 0x2800);
    layer.stars.trail_limit = 2;
    OK(nt_backdrop_render(&layer, 1, &view, frame));
    CHECK(scalar_at(frame, 13, 5, NULL) == 0x2580 || scalar_at(frame, 13, 5, NULL) == ' ');
    view.has_previous = false;

    /* Lattice culling: a sphere visits only cells meeting it; a cube is capped. */
    Count visits = {0, 0};
    layer.stars = (NtStarfield){.cell_size = 10, .radius = 4, .per_cell = 1, .star = lattice_star, .user = &visits};
    view.camera.position = (NtVec3){5, 5, 5};
    OK(nt_backdrop_render(&layer, 1, &view, frame));
    CHECK(visits.calls == 1);
    visits.calls = 0;
    layer.stars.cull = NT_STARS_CUBE;
    layer.stars.radius = 100;
    layer.stars.max_extent = 2;
    OK(nt_backdrop_render(&layer, 1, &view, frame));
    CHECK(visits.calls == 125);

    /* Stock stars are deterministic and inside their unit cell. */
    NtStar a, b;
    const NtStarHash seed = {.seed=7};
    OK(nt_star_hash((void *)&seed, &view, 3, -2, 9, 4, &a));
    OK(nt_star_hash((void *)&seed, &view, 3, -2, 9, 4, &b));
    CHECK(a.position.x == b.position.x && a.position.y == b.position.y && a.position.z == b.position.z);
    CHECK(a.previous.x == b.previous.x && a.previous.y == b.previous.y && a.previous.z == b.previous.z);
    CHECK(a.has_previous == b.has_previous && a.luminance == b.luminance && a.hue == b.hue &&
          a.phase == b.phase && a.seed == b.seed);
    CHECK(a.position.x >= 0 && a.position.x < 1 && a.hue >= 0 && a.hue < 1);

    /* Order and failure rules. */
    NtBackdropLayer two[2] = {{0}, {0}};
    two[0].kind = NT_BACKDROP_LAYER_PAINT;
    two[0].paint.paint = failing;
    two[1] = layer;
    two[1].stars.output = NT_STARS_DOTS;
    CHECK(nt_backdrop_render(two, 2, &view, frame) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_backdrop_render(two, 1, &view, frame) == NT_RESULT_CALLBACK_FAILED);
    view.near_depth = 5;
    view.far_depth = 1;
    CHECK(nt_backdrop_render(&layer, 1, &view, frame) == NT_RESULT_INVALID_ARGUMENT);
    nt_frame_destroy(frame);
    return 0;
}

/* Zero records are stock: a zero view, a zero field and zero starfields render. */
static int zero(void)
{
    NtFrame *frame;
    OK(nt_frame_create(NULL, (NtCellSize){40, 12}, &frame));
    NtBackdropLayer layers[3] = {{0}, {0}, {0}};
    layers[0].kind = NT_BACKDROP_LAYER_FIELD;
    layers[1].kind = NT_BACKDROP_LAYER_STARS;
    layers[1].stars.output = NT_STARS_DOTS;
    layers[2].kind = NT_BACKDROP_LAYER_STARS;
    layers[2].stars.mirror_z = true;  /* A different lattice, so glyphs do not cover every dot. */
    NtBackdropView view = {0};
    OK(nt_backdrop_render(layers, 3, &view, frame));
    unsigned dots = 0, glyphs = 0;
    for (int32_t y = 0; y < 12; ++y) for (int32_t x = 0; x < 40; ++x) {
        const uint32_t s = scalar_at(frame, x, y, NULL);
        dots += s > 0x2800 && s <= 0x28ff;
        glyphs += s == 0xb7;
    }
    CHECK(dots > 0 && glyphs > 0);
    nt_frame_destroy(frame);
    return 0;
}

/* Over a scene: stars pass a depth test against the scene's plane, and cells
 * no star owns encode exactly as the scene canvas encodes them. */
typedef struct Over { Count count; NtCanvas *scene; } Over;

static NtResult behind_wall(void *user, const NtBackdropView *view, NtCellPoint sample, double depth, bool *out)
{
    (void)view;
    double stored;
    const NtResult r = nt_canvas_depth(((Over *)user)->scene, sample, &stored);
    *out = r == NT_RESULT_OK && depth < stored;
    return r;
}

static bool same_cell(const NtFrame *frame, const NtCanvas *scene, NtCanvasRender encode, int32_t x, int32_t y)
{
    NtSampledCell expected;
    NtCellStyle style;
    if (nt_canvas_cell(scene, (NtCellPoint){x, y}, encode, &expected) != NT_RESULT_OK) return false;
    const uint32_t s = scalar_at(frame, x, y, &style);
    char bytes[4] = {0};
    if (s < 0x80) bytes[0] = (char)s;
    else { bytes[0] = (char)(0xe0 | (s >> 12)); bytes[1] = (char)(0x80 | ((s >> 6) & 63)); bytes[2] = (char)(0x80 | (s & 63)); }
    return !memcmp(bytes, expected.glyph, expected.glyph_size) && same(style.background, expected.style.background) &&
           (s == ' ' || same(style.foreground, expected.style.foreground));
}

static int over(void)
{
    Over user = {{0, 10}, NULL};
    OK(nt_canvas_create(NULL, (NtCellSize){40, 40}, &user.scene));
    OK(nt_canvas_clear(user.scene, black));
    OK(nt_canvas_depth_clear(user.scene, 1e9));
    for (int32_t y = 0; y < 40; ++y) for (int32_t x = 0; x < 20; ++x)  /* A wall at depth 5, left half. */
        OK(nt_canvas_fragment(user.scene, NULL, (NtCanvasFragment){.sample = {x, y}, .depth = 5, .ink = {.color = blue}, .opacity = 0}, NULL));
    NtFrame *frame;
    OK(nt_frame_create(NULL, (NtCellSize){20, 10}, &frame));
    NtBackdropView view = view_of((NtCellSize){20, 10});
    NtBackdropLayer layer = {0};
    layer.kind = NT_BACKDROP_LAYER_STARS;
    layer.stars = (NtStarfield){.source = NT_STARS_LIST, .count = 1, .output = NT_STARS_DOTS, .star = ahead,
                                .look = bright, .visible = behind_wall, .user = &user};
    const NtCanvasRender encode = {.sample = {.mode = NT_SAMPLE_BRAILLE, .average = NT_AVERAGE_SRGB_FLOOR}, .coverage = NT_COVERAGE_CONTRAST};
    NtCellStyle style;
    /* Straight ahead, right of the wall: the star owns its cell. */
    OK(nt_backdrop_render_over(&layer, 1, &view, user.scene, encode, frame));
    CHECK(scalar_at(frame, 10, 5, &style) == 0x2801 && same(style.foreground, red));
    for (int32_t y = 0; y < 10; ++y) for (int32_t x = 0; x < 20; ++x)
        if (x != 10 || y != 5) CHECK(same_cell(frame, user.scene, encode, x, y));
    /* Seen from x = 4 the star falls behind the wall and every cell is the scene's. */
    view.camera.position.x = 4;
    OK(nt_backdrop_render_over(&layer, 1, &view, user.scene, encode, frame));
    for (int32_t y = 0; y < 10; ++y) for (int32_t x = 0; x < 20; ++x) CHECK(same_cell(frame, user.scene, encode, x, y));
    CHECK(scalar_at(frame, 6, 5, NULL) == 0x28ff);
    CHECK(nt_backdrop_render_over(&layer, 1, &view, NULL, encode, frame) == NT_RESULT_INVALID_ARGUMENT);
    nt_frame_destroy(frame);
    nt_canvas_destroy(user.scene);
    return 0;
}

static NtResult plain_color(void *user, const NtBackdropView *view, double scalar, NtRgba *out)
{
    (void)user; (void)view; (void)scalar;
    *out = (NtRgba){20, 30, 40, 255};
    return NT_RESULT_OK;
}

static NtResult one_star(void *user, const NtBackdropView *view, int32_t x, int32_t y, int32_t z, uint32_t i, NtStar *out)
{
    (void)user; (void)view; (void)x; (void)y; (void)z; (void)i;
    *out = (NtStar){.position = {0, 0, -5}};
    return NT_RESULT_OK;
}

static NtResult star_at(void *user, const NtBackdropView *view, const NtCameraPose *camera, NtVec3 world,
                        bool *visible, double *x, double *y, double *depth)
{
    (void)user; (void)view; (void)camera; (void)world;
    *visible = true; *x = 3; *y = 5; *depth = 5;
    return NT_RESULT_OK;
}

static NtResult first_fragment(void *user, const NtLayerResolveCell *cell, NtSampledCell *out)
{
    const NtLayerSampleView *s = &cell->samples[3];   /* Sample (3, 5) of cell (1, 1). */
    *(uint32_t *)user = s->count ? s->fragments[0].tag.owner : 0;
    *out = (NtSampledCell){.glyph = " ", .glyph_size = 1, .style = {.foreground = s->background, .background = s->background}, .owner = 0};
    return NT_RESULT_OK;
}

/* The sample stage drawn into a layer raster: field backgrounds and star
 * fragments with the view's tag, left for the caller to resolve. */
static int raster(void)
{
    NtLayerRaster *r = NULL;
    CHECK(nt_layer_raster_create(NULL, &(NtLayerRasterOptions){.cells = {3, 2}, .sampling = NT_SAMPLE_HYBRID}, &r) == NT_RESULT_OK);
    NtBackdropLayer layers[2] = {{0}, {0}};
    layers[0].kind = NT_BACKDROP_LAYER_FIELD;
    layers[0].field = (NtBackdropField){.color = plain_color, .grid = NT_BACKDROP_SAMPLES, .sampling = NT_SAMPLE_HYBRID};
    layers[1].kind = NT_BACKDROP_LAYER_STARS;
    layers[1].stars = (NtStarfield){.source = NT_STARS_LIST, .count = 1, .output = NT_STARS_DOTS, .star = one_star,
                                    .project = star_at};
    NtBackdropView view = {.size = {3, 2}, .target = r,
                           .star_tag = {.owner = 77, .role = NT_LAYER_DETAIL, .priority = 2, .sampling = NT_SAMPLE_BRAILLE}};
    CHECK(nt_backdrop_render(layers, 2, &view, NULL) == NT_RESULT_OK);
    uint32_t owner = 0;
    NtSampledCell cell;
    CHECK(nt_layer_raster_cell_with(r, (NtCellPoint){1, 1}, first_fragment, &owner, &cell) == NT_RESULT_OK);
    CHECK(owner == 77 && cell.style.background.red == 20 && cell.style.background.blue == 40);
    NtBackdropLayer cells = {0};
    cells.kind = NT_BACKDROP_LAYER_CELLS;
    cells.cells.cell = NULL;
    CHECK(nt_backdrop_render(&cells, 1, &view, NULL) == NT_RESULT_INVALID_ARGUMENT);
    nt_layer_raster_destroy(r);
    return 0;
}

int main(void)
{
    if (fields() || stars() || zero() || over() || raster()) return 1;
    puts("backdrop: ok");
    return 0;
}
