/* Studio family: pearl-bloom, an integer ripple train around a core glyph
 * that swells and fades through a glyph ramp. */
#include "studio.h"

Studio studio_defaults(void)
{
    return (Studio){.seed=2030,.duration_ms=3600,.speed=2560,.width=384,.opacity=280,.rings=2,.aspect=2000,
                    .strength=850,.wave_scale=6144,.palette_count=5,
                    .palette={0x28304f,0x785c89,0x367876,0xae7357,0x504565}};
}

static uint32_t smooth(uint32_t p)
{
    if (p > 1000) p = 1000;
    return (uint32_t)((uint64_t)p*p*(3000-2*p)/1000000);
}

static uint64_t distance_q8(int64_t x, int64_t y)
{
    uint64_t v = (uint64_t)(x*x+y*y), root = 0, bit = (uint64_t)1 << 62;
    while (bit > v) bit >>= 2;
    while (bit) {
        if (v >= root+bit) {
            v -= root+bit;
            root = (root >> 1)+bit;
        } else root >>= 1;
        bit >>= 2;
    }
    return root;
}

/* Integer channel mix by thousandths, truncating toward zero. */
static uint32_t mix(uint32_t a, uint32_t b, uint32_t p)
{
    uint32_t out = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        const int aa = (a >> shift) & 255, bb = (b >> shift) & 255;
        out |= (uint32_t)(aa+(bb-aa)*(int)p/1000) << shift;
    }
    return out;
}

uint32_t studio_ring(const Studio *b, uint64_t age, int64_t x, int64_t y)
{
    if (age >= b->duration_ms) return 0;
    y = y*b->aspect/1000;
    const uint64_t distance = distance_q8(x,y), radius = age*b->speed/1000;
    const uint32_t fade = smooth(1000-(uint32_t)(age*1000/b->duration_ms));
    uint32_t peak = 0;
    for (uint32_t k = 0; k < b->rings; ++k) {
        const uint64_t offset = (uint64_t)k*b->width*4;
        if (radius < offset) continue;
        const uint64_t r = radius-offset, delta = distance > r ? distance-r : r-distance;
        if (delta >= b->width) continue;
        uint32_t a = smooth(1000-(uint32_t)(delta*1000/b->width));
        a = a*fade/1000;
        a = a*b->strength/1000;
        a = a*b->opacity/1000;
        a = a*1000/(1000+k*420);
        if (a > peak) peak = a;
    }
    return peak;
}

uint32_t studio_ring_color(const Studio *b, int64_t x, int64_t y)
{
    const uint64_t distance = distance_q8(x,y*b->aspect/1000);
    const uint32_t phase = (uint32_t)((b->seed%1024+distance*1024/b->wave_scale)%1024), p = phase*b->palette_count;
    const uint32_t index = p/1024, f = smooth((p%1024)*1000/1024);
    return mix(b->palette[index],b->palette[(index+1)%b->palette_count],f);
}

static uint32_t sample(const Studio *b, uint64_t age, int64_t x, int64_t y)
{
    const uint32_t opacity = studio_ring(b,age,x,y);
    return opacity ? mix(0,studio_ring_color(b,x,y),opacity) : 0;
}

NtLayerCell studio_tile_cell(const Studio *b, uint64_t age, int x, int y)
{
    const int64_t dx = (int64_t)(x-TILE_COLUMNS/2)*256, dy = (int64_t)(y-TILE_ROWS/2)*256;
    return (NtLayerCell){.scalar=0x2580,.foreground=rgb(sample(b,age,dx,dy-64)),.background=rgb(sample(b,age,dx,dy+64))};
}

static uint32_t packed(NtRgba c) { return ((uint32_t)c.red << 16)|((uint32_t)c.green << 8)|c.blue; }

typedef struct Bloom {
    const Studio *studio;
    uint64_t age;
    uint32_t core_glyph, core_color, envelope;
} Bloom;

/* Every tile cell is replaced, so it is set directly in row order. */
static NtResult bloom_tile(const Bloom *b, NtCellLayer *tile)
{
    const NtCellSize size = nt_cell_layer_size(tile);
    for (int y = 0; y < TILE_ROWS && y < (int)size.rows; ++y)
        for (int x = 0; x < TILE_COLUMNS && x < (int)size.columns; ++x) {
            NtLayerCell cell = studio_tile_cell(b->studio,b->age,x,y);
            if (b->core_glyph && x == TILE_COLUMNS/2 && y == TILE_ROWS/2) {
                const uint32_t bg = mix(packed(cell.background),packed(cell.foreground),500);
                cell = (NtLayerCell){.scalar=b->core_glyph,.foreground=rgb(mix(bg,b->core_color,b->envelope)),.background=rgb(bg)};
            }
            const NtResult status = nt_cell_layer_set(tile,(NtCellPoint){x,y},cell);
            if (status != NT_RESULT_OK) return status;
        }
    return NT_RESULT_OK;
}

NtResult studio_tile(const Studio *studio, uint64_t age_ms, NtCellLayer *tile)
{
    Bloom bloom = {studio,age_ms,0,0,0};
    return bloom_tile(&bloom,tile);
}

NtResult studio_paint(const Scene *scene, int profile, NtCellLayer *screen)
{
    (void)profile;
    double anchor[2];
    if (!scene_anchor(scene,anchor)) return NT_RESULT_OK;
    Studio b = studio_defaults();
    b.seed = scene->seeded ? scene->seed : 1;
    b.duration_ms = 3600;
    b.speed = 2304;
    b.opacity = 700;
    b.rings = 3;
    b.strength = 1000;
    static const uint32_t glyphs[5] = {0xb7,0x2219,'*',0x2726,0x2727};
    static const uint32_t stars[6] = {0xb6a4c4,0x9fb9b0,0xc7bca7,0x9cacca,0xc6a0aa,0xadbdbb};
    const uint64_t age = scene->now/1000;
    if (age >= b.duration_ms) return NT_RESULT_OK;
    const uint32_t phase = (uint32_t)(age*1000/b.duration_ms);
    const uint32_t envelope = smooth(phase < 240 ? phase*1000/240 : (1000-phase)*1000/760);
    Bloom bloom = {&b,age,glyphs[envelope*(5-1)/1000],stars[b.seed%6],envelope};
    NtCellLayer *tile = NULL;
    NtResult r = tile_create(&tile);
    if (r == NT_RESULT_OK) r = bloom_tile(&bloom,tile);
    if (r == NT_RESULT_OK) r = tile_composite(screen,tile,anchor[0],anchor[1],1);
    nt_cell_layer_destroy(tile);
    return r;
}
