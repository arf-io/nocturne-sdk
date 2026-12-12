#include "nk.h"

#include <nocturne/blend.h>
#include <nocturne/page_palette.h>

#include <math.h>
#include <string.h>

/* ---- stories --------------------------------------------------------- */

/* The stories are the SDK's page palettes (<nocturne/page_palette.h>), role for role. */
static NkStory stories[NK_STORY_COUNT];
/* The same, as the programs' own words are drawn in them: the two quiet weights of type are raised until they can be
 * read on a panel (nk_now). A document is given the palette as it is (nk_story). */
static NkStory shown[NK_STORY_COUNT];
static bool stories_ready;

double nk_contrast(NtRgba a, NtRgba b)
{
    double light[2];
    const NtRgba c[2] = {a, b};
    for (int i = 0; i < 2; ++i) {
        const uint8_t v[3] = {c[i].red, c[i].green, c[i].blue};
        double l[3];
        for (int k = 0; k < 3; ++k) l[k] = v[k] <= 10 ? v[k] / 255.0 / 12.92 : pow((v[k] / 255.0 + 0.055) / 1.055, 2.4);
        light[i] = 0.2126 * l[0] + 0.7152 * l[1] + 0.0722 * l[2] + 0.05;
    }
    return light[0] > light[1] ? light[0] / light[1] : light[1] / light[0];
}

/* ink, moved toward `toward` only as far as it takes to stand at `least` to 1 on the ground. */
static NtRgba legible(NtRgba ink, NtRgba toward, NtRgba ground, double least)
{
    for (int i = 0; i < 64; ++i) {
        const NtRgba c = nk_mix(ink, toward, i / 64.0);
        if (nk_contrast(c, ground) >= least) return c;
    }
    return toward;
}

static void load_stories(void)
{
    if (stories_ready) return;
    for (int i = 0; i < NK_STORY_COUNT; ++i) {
        NtPagePalette p;
        if (nt_page_palette_get((size_t)i, &p) != NT_RESULT_OK && nt_page_palette_get(0, &p) != NT_RESULT_OK) continue;
        const NtRgba *r = p.roles;
        stories[i] = (NkStory){p.title, p.subtitle, r[NT_PAGE_INK], r[NT_PAGE_DEEP], r[NT_PAGE_RAISED], r[NT_PAGE_LINE],
                               r[NT_PAGE_FAINT], r[NT_PAGE_DIM], r[NT_PAGE_TEXT], r[NT_PAGE_BRIGHT],
                               r[NT_PAGE_A], r[NT_PAGE_B], r[NT_PAGE_C], r[NT_PAGE_D], r[NT_PAGE_E],
                               r[NT_PAGE_GOOD], r[NT_PAGE_WARN], r[NT_PAGE_BAD]};
        shown[i] = stories[i];
        shown[i].faint = legible(stories[i].faint, stories[i].text, stories[i].raised, NK_FAINT_CONTRAST);
        shown[i].dim = legible(stories[i].dim, stories[i].text, stories[i].raised, NK_DIM_CONTRAST);
    }
    stories_ready = true;
}

static struct {
    int from, to;
    NtTimeUs start;
    bool fading;
    NkStory blend;
    bool ready;
} live;

const NkStory *nk_story(int index)
{
    load_stories();
    if (index < 0) index = 0;
    return &stories[index % NK_STORY_COUNT];
}

static void blend_story(double t)
{
    const NkStory *a = &shown[live.from], *b = &shown[live.to];
    NkStory *o = &live.blend;
    o->name = t < 0.5 ? a->name : b->name;
    o->subtitle = t < 0.5 ? a->subtitle : b->subtitle;
#define MIX(field) o->field = nk_mix(a->field, b->field, t)
    MIX(ink); MIX(deep); MIX(raised); MIX(line); MIX(faint); MIX(dim); MIX(text); MIX(bright);
    MIX(a); MIX(b); MIX(c); MIX(d); MIX(e); MIX(good); MIX(warn); MIX(bad);
#undef MIX
}

const NkStory *nk_now(void)
{
    load_stories();
    if (!live.ready) { live.blend = shown[0]; live.ready = true; }
    return &live.blend;
}

int nk_story_index(void) { return live.to; }

void nk_story_set(int index, NtTimeUs now)
{
    load_stories();
    index = ((index % NK_STORY_COUNT) + NK_STORY_COUNT) % NK_STORY_COUNT;
    if (!live.ready) { live.blend = shown[index]; live.from = live.to = index; live.ready = true; return; }
    if (index == live.to) return;
    live.from = live.to;
    live.to = index;
    live.start = now;
    live.fading = true;
}

void nk_story_tick(NtTimeUs now)
{
    if (!live.ready) (void)nk_now();
    if (!live.fading) return;
    double t = (double)(now - live.start) / 900000.0;
    if (t >= 1.0) { t = 1.0; live.fading = false; live.from = live.to; }
    blend_story(nk_smooth(t));
}

/* ---- OKLab ----------------------------------------------------------- */

static float decode_lut[256];
static bool lut_ready;

static void prepare(void)
{
    for (int i = 0; i < 256; ++i) {
        const float c = (float)i / 255.0f;
        decode_lut[i] = c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
    }
    lut_ready = true;
}

static uint8_t encode(float v)
{
    if (v <= 0.0f) return 0;
    if (v >= 1.0f) return 255;
    const float c = v <= 0.0031308f ? v * 12.92f : 1.055f * powf(v, 1.0f / 2.4f) - 0.055f;
    return (uint8_t)(c * 255.0f + 0.5f);
}

static void to_lab(NtRgba color, float lab[3])
{
    if (!lut_ready) prepare();
    const float r = decode_lut[color.red], g = decode_lut[color.green], b = decode_lut[color.blue];
    const float l = cbrtf(0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b);
    const float m = cbrtf(0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b);
    const float s = cbrtf(0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b);
    lab[0] = 0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s;
    lab[1] = 1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s;
    lab[2] = 0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s;
}

static NtRgba from_lab(const float lab[3], uint8_t alpha)
{
    const float l_ = lab[0] + 0.3963377774f * lab[1] + 0.2158037573f * lab[2];
    const float m_ = lab[0] - 0.1055613458f * lab[1] - 0.0638541728f * lab[2];
    const float s_ = lab[0] - 0.0894841775f * lab[1] - 1.2914855480f * lab[2];
    const float l = l_ * l_ * l_, m = m_ * m_ * m_, s = s_ * s_ * s_;
    return (NtRgba){
        encode(4.0767416621f * l - 3.3077115913f * m + 0.2309699292f * s),
        encode(-1.2684380046f * l + 2.6097574011f * m - 0.3413193965f * s),
        encode(-0.0041960863f * l - 0.7034186147f * m + 1.7076147010f * s),
        alpha};
}

NtRgba nk_mix(NtRgba from, NtRgba to, double t)
{
    if (t <= 0.0) return from;
    if (t >= 1.0) return to;
    float a[3], b[3], o[3];
    to_lab(from, a);
    to_lab(to, b);
    const float f = (float)t;
    for (int i = 0; i < 3; ++i) o[i] = a[i] + (b[i] - a[i]) * f;
    return from_lab(o, (uint8_t)((double)from.alpha + ((double)to.alpha - (double)from.alpha) * t + 0.5));
}

NtRgba nk_oklch(double lightness, double chroma, double hue_degrees)
{
    const double h = hue_degrees * 3.14159265358979323846 / 180.0;
    const float lab[3] = {(float)lightness, (float)(chroma * cos(h)), (float)(chroma * sin(h))};
    return from_lab(lab, 255);
}

NtRgba nk_shift(NtRgba color, double lightness_delta)
{
    float lab[3];
    to_lab(color, lab);
    lab[0] += (float)lightness_delta;
    if (lab[0] < 0.0f) lab[0] = 0.0f;
    if (lab[0] > 1.0f) lab[0] = 1.0f;
    return from_lab(lab, color.alpha);
}

NtRgba nk_alpha(NtRgba color, double alpha)
{
    alpha = nk_clamp(alpha, 0.0, 1.0);
    color.alpha = (uint8_t)((double)color.alpha * alpha + 0.5);
    return color;
}

NtRgba nk_ramp(const NkStory *story, double t)
{
    const NtRgba stops[5] = {story->a, story->b, story->c, story->d, story->e};
    t -= floor(t);
    const double scaled = t * 5.0;
    const int i = (int)scaled % 5;
    return nk_mix(stops[i], stops[(i + 1) % 5], scaled - floor(scaled));
}

NtRgba nk_flatten(NtRgba below, NtRgba above)
{
    /* An opaque color covers what is below it and a transparent one leaves it as it is: the compositor's own
     * answer in both cases, given without its linear-light arithmetic. The page flattens two colors of every
     * cell in every frame, nearly all of them opaque. The GTK host's flatten takes the same two shortcuts. */
    if (above.alpha == 255) return above;
    if (above.alpha == 0) return below;
    NtRgba color = below;
    (void)nt_rgba_composite(below, above, NULL, &color);
    return color;
}

NtRgba nk_over(NtRgba below, NtRgba above)
{
    if (above.alpha == 255) return above;
    if (above.alpha == 0) return below;
    const int a = above.alpha;
    return (NtRgba){
        (uint8_t)((below.red * (255 - a) + above.red * a + 127) / 255),
        (uint8_t)((below.green * (255 - a) + above.green * a + 127) / 255),
        (uint8_t)((below.blue * (255 - a) + above.blue * a + 127) / 255),
        (uint8_t)(below.alpha + (255 - below.alpha) * a / 255)};
}

/* ---- small math ------------------------------------------------------ */

double nk_clamp(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
double nk_smooth(double t) { t = nk_clamp(t, 0.0, 1.0); return t * t * (3.0 - 2.0 * t); }

uint32_t nk_hash(uint32_t x)
{
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return x;
}

static double lattice(int x, int y, int z)
{
    return (double)(nk_hash((uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u ^ (uint32_t)z * 83492791u) & 0xffff) / 65535.0;
}

double nk_noise(double x, double y, double t)
{
    const double fx = floor(x), fy = floor(y), ft = floor(t);
    const int ix = (int)fx, iy = (int)fy, it = (int)ft;
    const double ux = nk_smooth(x - fx), uy = nk_smooth(y - fy), ut = nk_smooth(t - ft);
    double plane[2];
    for (int k = 0; k < 2; ++k) {
        const double a = lattice(ix, iy, it + k), b = lattice(ix + 1, iy, it + k);
        const double c = lattice(ix, iy + 1, it + k), d = lattice(ix + 1, iy + 1, it + k);
        plane[k] = a + (b - a) * ux + (c - a) * uy + (a - b - c + d) * ux * uy;
    }
    return plane[0] + (plane[1] - plane[0]) * ut;
}

/* ---- springs --------------------------------------------------------- */

void nk_spring_set(NkSpring *spring, double value, double response_seconds, NtTimeUs now)
{
    spring->response = response_seconds > 0.0 ? response_seconds : 0.12;
    const NtSpringTuning tuning = {(uint64_t)(spring->response * 1e6), 0.0005, 0.005};
    spring->live = nt_spring_init(&spring->spring, tuning, value, 0.0, value, now) == NT_OK;
}

void nk_spring_to(NkSpring *spring, double target, NtTimeUs now)
{
    if (!spring->live) { nk_spring_set(spring, target, spring->response, now); return; }
    if (spring->spring.target == target) return;
    if (now < spring->spring.start_us) now = spring->spring.start_us;
    if (nt_spring_retarget(&spring->spring, now, target, NT_RETARGET_KEEP_VELOCITY) != NT_OK)
        nk_spring_set(spring, target, spring->response, now);
}

double nk_spring_at(const NkSpring *spring, NtTimeUs now)
{
    if (!spring->live) return 0.0;
    NtSpringSample sample;
    if (nt_spring_sample(&spring->spring, now, nk_app_reduced(), &sample) != NT_OK) return spring->spring.target;
    return sample.value;
}

bool nk_spring_moving(const NkSpring *spring, NtTimeUs now)
{
    if (!spring->live) return false;
    NtSpringSample sample;
    if (nt_spring_sample(&spring->spring, now, nk_app_reduced(), &sample) != NT_OK) return false;
    return sample.phase != NT_FINISHED;
}
