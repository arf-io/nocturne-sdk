/* A layer placed as it is (no remap, the identity pose but for its opacity, no mask) is projected without per-cell
 * geometry. This runs the same layers that way and through the general path, which a remap that changes nothing
 * selects, and requires the same frame cell for cell: glyphs, their footprints, colours and owners. */
#include <nocturne/component.h>
#include <nocturne/panel_transform.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(test) do { if (!(test)) { \
    fprintf(stderr, "%s:%d: %s\n", __func__, __LINE__, #test); exit(EXIT_FAILURE); \
} } while (0)
#define OK(expr) CHECK((expr) == NT_RESULT_OK)
#define P(x, y) ((NtCellPoint){(x), (y)})
#define SIZE(w, h) ((NtCellSize){(w), (h)})
#define RECT(x, y, w, h) ((NtCellRect){P(x, y), SIZE(w, h)})

enum { SOURCE_COLUMNS = 14, SOURCE_ROWS = 6, COLUMNS = 24, ROWS = 10 };

static uint32_t state = 0x2545f491u;

static uint32_t next(void)
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

/* Narrow and wide glyphs, long ones the frame keeps on the heap, empty cells, and backgrounds from clear to solid. */
static void fill(NtFrame *frame, NtOwnerToken first_owner)
{
    static const char *const narrow[] = {"a", "Z", "#", "\xe2\x96\x88", "e\xcc\x81", "\xe2\xa0\xbf"};
    static const char *const wide[] = {"\xe4\xb8\x96", "\xf0\x9f\x91\xa9\xe2\x80\x8d\xf0\x9f\x9a\x80", "\xe7\x95\x8c"};
    static const uint8_t alphas[] = {0, 0, 90, 255, 255, 180};
    const NtCellSize size = nt_frame_size(frame);
    NtSurfaceView root;
    OK(nt_surface_root(frame, &root));
    for (int32_t y = 0; y < (int32_t)size.rows; ++y)
        for (int32_t x = 0; x < (int32_t)size.columns; ++x) {
            const uint32_t r = next();
            const NtRgba background = {(uint8_t)(r >> 8), (uint8_t)(r >> 16), (uint8_t)(r >> 24), alphas[r % 6]};
            const NtRgba foreground = {(uint8_t)(r >> 3), (uint8_t)(r >> 11), (uint8_t)(r >> 19), alphas[2 + (r >> 5) % 4]};
            const NtOwnerToken owner = first_owner + (NtOwnerToken)(r % 5);
            if (background.alpha) OK(nt_surface_fill(&root, RECT(x, y, 1, 1), background, owner));
            const unsigned kind = (r >> 7) % 5;
            if (kind == 0) continue;
            const NtCellStyle style = {.foreground = foreground};
            if (kind == 1 && x + 1 < (int32_t)size.columns) {
                const char *glyph = wide[(r >> 12) % 3];
                OK(nt_frame_set_glyph(frame, P(x, y), (NtByteView){glyph, strlen(glyph)}, 2, style, owner + 1));
                if (background.alpha) OK(nt_surface_fill(&root, RECT(x + 1, y, 1, 1), background, owner));
                ++x;
            } else {
                const char *glyph = narrow[(r >> 12) % 6];
                OK(nt_frame_set_glyph(frame, P(x, y), (NtByteView){glyph, strlen(glyph)}, 1, style, owner + 1));
            }
        }
}

static NtFrame *made(NtCellSize size, uint32_t seed, NtOwnerToken first_owner)
{
    NtFrame *frame;
    OK(nt_frame_create(NULL, size, &frame));
    state = seed;
    fill(frame, first_owner);
    return frame;
}

static bool same(const NtFrame *a, const NtFrame *b)
{
    const NtCellSize size = nt_frame_size(a);
    for (int32_t y = 0; y < (int32_t)size.rows; ++y)
        for (int32_t x = 0; x < (int32_t)size.columns; ++x) {
            NtCellView ca, cb;
            NtCellBackground ba, bb;
            OK(nt_frame_cell(a, P(x, y), &ca));
            OK(nt_frame_cell(b, P(x, y), &cb));
            OK(nt_frame_background(a, P(x, y), &ba));
            OK(nt_frame_background(b, P(x, y), &bb));
            if (ca.glyph.count != cb.glyph.count || (ca.glyph.count && memcmp(ca.glyph.data, cb.glyph.data, ca.glyph.count)) ||
                ca.lead.x != cb.lead.x || ca.lead.y != cb.lead.y || ca.glyph_columns != cb.glyph_columns ||
                memcmp(&ca.style.foreground, &cb.style.foreground, sizeof ca.style.foreground) || ca.owner != cb.owner ||
                memcmp(&ba.color, &bb.color, sizeof ba.color) || ba.owner != bb.owner) {
                fprintf(stderr, "cell %d,%d differs\n", x, y);
                return false;
            }
        }
    return true;
}

/* Changes nothing, and so only selects the general path. */
static NtResult unchanged(void *context, const NtPanelSample *sample, NtPanelPixel *pixel)
{
    ++*(size_t *)context;
    (void)sample;
    (void)pixel;
    return NT_RESULT_OK;
}

static NtResult shifted_owner(void *context, NtOwnerToken source, NtOwnerToken *out)
{
    *out = source + *(NtOwnerToken *)context;
    return NT_RESULT_OK;
}

typedef struct Case {
    const char *name;
    NtCellRect region, viewport, clip;   /* A clip with no size leaves the view as it is. */
    double opacity;
    NtSurfaceOwnerPolicy owners;
    bool alias;                           /* The destination is its own source. */
} Case;

static const Case cases[] = {
    {"whole source inside the frame", {{0, 0}, {SOURCE_COLUMNS, SOURCE_ROWS}}, {{3, 2}, {SOURCE_COLUMNS, SOURCE_ROWS}}, {{0, 0}, {0, 0}}, 1.0, NT_SURFACE_OWNERS_CLEAR, false},
    {"a region that cuts wide glyphs", {{1, 1}, {9, 4}}, {{5, 3}, {9, 4}}, {{0, 0}, {0, 0}}, 1.0, NT_SURFACE_OWNERS_CLEAR, false},
    {"a viewport wider than the region", {{2, 0}, {5, 3}}, {{1, 1}, {12, 7}}, {{0, 0}, {0, 0}}, 1.0, NT_SURFACE_OWNERS_CLEAR, false},
    {"a viewport narrower than the region", {{0, 0}, {SOURCE_COLUMNS, SOURCE_ROWS}}, {{4, 2}, {7, 3}}, {{0, 0}, {0, 0}}, 1.0, NT_SURFACE_OWNERS_CLEAR, false},
    {"off the left and top edges", {{0, 0}, {SOURCE_COLUMNS, SOURCE_ROWS}}, {{-5, -2}, {SOURCE_COLUMNS, SOURCE_ROWS}}, {{0, 0}, {0, 0}}, 1.0, NT_SURFACE_OWNERS_CLEAR, false},
    {"off the right and bottom edges", {{0, 0}, {SOURCE_COLUMNS, SOURCE_ROWS}}, {{15, 7}, {SOURCE_COLUMNS, SOURCE_ROWS}}, {{0, 0}, {0, 0}}, 1.0, NT_SURFACE_OWNERS_CLEAR, false},
    {"a clip that cuts wide glyphs", {{0, 0}, {SOURCE_COLUMNS, SOURCE_ROWS}}, {{3, 2}, {SOURCE_COLUMNS, SOURCE_ROWS}}, {{6, 3}, {7, 3}}, 1.0, NT_SURFACE_OWNERS_CLEAR, false},
    {"half opacity", {{0, 0}, {SOURCE_COLUMNS, SOURCE_ROWS}}, {{3, 2}, {SOURCE_COLUMNS, SOURCE_ROWS}}, {{0, 0}, {0, 0}}, 0.5, NT_SURFACE_OWNERS_CLEAR, false},
    {"faint opacity, shared owners", {{1, 0}, {11, 5}}, {{8, 4}, {11, 5}}, {{0, 0}, {0, 0}}, 0.04, NT_SURFACE_OWNERS_SHARED, false},
    {"mapped owners", {{0, 1}, {12, 4}}, {{2, 5}, {12, 4}}, {{0, 0}, {0, 0}}, 1.0, NT_SURFACE_OWNERS_MAP, false},
    {"the frame onto itself, overlapping", {{0, 0}, {12, 6}}, {{4, 2}, {12, 6}}, {{0, 0}, {0, 0}}, 1.0, NT_SURFACE_OWNERS_CLEAR, true},
    {"the frame onto itself, faded", {{6, 3}, {10, 5}}, {{2, 1}, {10, 5}}, {{0, 0}, {0, 0}}, 0.6, NT_SURFACE_OWNERS_SHARED, true},
};

static void run(const Case *test, uint32_t seed, bool forced_owner)
{
    NtFrame *source = made(SIZE(SOURCE_COLUMNS, SOURCE_ROWS), seed, 40);
    NtFrame *plain = made(SIZE(COLUMNS, ROWS), seed * 7 + 1, 10), *general = made(SIZE(COLUMNS, ROWS), seed * 7 + 1, 10);
    NtOwnerToken shift = 100;
    size_t remapped = 0;
    for (int pass = 0; pass < 2; ++pass) {
        NtFrame *target = pass ? general : plain;
        NtSurfaceView root, view;
        OK(nt_surface_root(target, &root));
        view = root;
        if (test->clip.size.columns) OK(nt_surface_child(&root, test->clip, NULL, &view));
        /* The clip is a child view, so the viewport is placed from its origin. */
        NtCellRect viewport = test->viewport;
        if (test->clip.size.columns) {
            viewport.origin.x -= test->clip.origin.x;
            viewport.origin.y -= test->clip.origin.y;
        }
        const NtPanelLayer layer = {
            .source = test->alias ? target : source, .region = test->region, .viewport = viewport,
            .pose = {.scale = {1, 1}, .opacity = test->opacity},
            .remap = pass ? unchanged : NULL, .remap_context = &remapped,
            .owners = test->owners, .map_owner = test->owners == NT_SURFACE_OWNERS_MAP ? shifted_owner : NULL,
            .owner_context = test->owners == NT_SURFACE_OWNERS_MAP ? &shift : NULL,
        };
        /* Two layers in one call, the second over the first, as a page places one frame over another. */
        NtPanelLayer layers[2] = {layer, layer};
        layers[1].viewport.origin.x += 3;
        layers[1].viewport.origin.y += 1;
        if (test->alias) layers[1].source = target;
        if (forced_owner) {
            /* What a mounted node does: every contribution takes one owner. */
            layers[0].owners = layers[1].owners = NT_SURFACE_OWNERS_SHARED;
            layers[0].map_owner = layers[1].map_owner = NULL;
            layers[0].owner_context = layers[1].owner_context = NULL;
        }
        OK(nt_surface_project_panels(&view, layers, 2));
    }
    CHECK(remapped > 0);
    if (!same(plain, general)) {
        fprintf(stderr, "%s, seed %u: the plain placement differs from the general one\n", test->name, (unsigned)seed);
        exit(EXIT_FAILURE);
    }
    nt_frame_destroy(general);
    nt_frame_destroy(plain);
    nt_frame_destroy(source);
}

/* The general path still takes a layer that is moved, scaled, turned or masked: a moved one lands where the plain
 * placement of a moved viewport does. */
static void moved_layers_take_the_general_path(void)
{
    NtFrame *source = made(SIZE(SOURCE_COLUMNS, SOURCE_ROWS), 77, 40);
    NtFrame *by_offset = made(SIZE(COLUMNS, ROWS), 78, 10), *by_viewport = made(SIZE(COLUMNS, ROWS), 78, 10);
    NtSurfaceView root;
    OK(nt_surface_root(by_offset, &root));
    /* A viewport that holds the layer before and after the move, so the offset alone places it. */
    const NtPanelLayer offset = {.source = source, .region = RECT(0, 0, 8, 4), .viewport = RECT(0, 0, COLUMNS, ROWS),
                                 .pose = {.scale = {1, 1}, .offset = {5, 3}, .opacity = 1}};
    OK(nt_surface_project_panels(&root, &offset, 1));
    OK(nt_surface_root(by_viewport, &root));
    const NtPanelLayer placed = {.source = source, .region = RECT(0, 0, 8, 4), .viewport = RECT(5, 3, 8, 4),
                                 .pose = {.scale = {1, 1}, .opacity = 1}};
    OK(nt_surface_project_panels(&root, &placed, 1));
    CHECK(same(by_offset, by_viewport));
    nt_frame_destroy(by_viewport);
    nt_frame_destroy(by_offset);
    nt_frame_destroy(source);
}

int main(void)
{
    size_t runs = 0;
    for (size_t i = 0; i < sizeof cases / sizeof *cases; ++i)
        for (uint32_t seed = 1; seed <= 40; ++seed)
            for (int forced = 0; forced < 2; ++forced, ++runs) run(&cases[i], seed * 2654435761u + (uint32_t)i, forced);
    moved_layers_take_the_general_path();
    printf("%zu projections placed plainly match the general path cell for cell; a moved layer lands where a moved "
           "viewport puts it\n", runs);
    return 0;
}
