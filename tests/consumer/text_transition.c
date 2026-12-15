/* The stock text transitions: every name resolves and runs; each one changes
 * cells during its run and ends in its documented final state; parameters
 * change the result; unknown names and out-of-range options are refused;
 * the scene's text-effect "transition" field paints the same frames as the
 * C call; and help lists every name. */
#include <nocturne/paint_view.h>
#include <nocturne/scene.h>
#include <nocturne/surface.h>
#include <nocturne/text_layout.h>
#include <nocturne/text_transition.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(condition) do { if (!(condition)) { ++failures; fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)
#define OK(call) CHECK((call) == NT_RESULT_OK)

static const NtCellSize screen = {120, 40};
static const NtRgba backdrop = {0x10, 0x13, 0x19, 255};
static const char *const words = "Nocturne Ink 2030";

/* One run painted over the backdrop at `time`, as the example paints it:
 * the text at (30, 18), 60 columns wide. NULL on failure, with *result set. */
static NtFrame *paint_at(const char *name, uint32_t seed, NtTextTransitionOptions options, NtTimeUs time,
                         NtMotionPolicy motion, NtResult *result)
{
    NtFrame *frame = NULL;
    NtSurfaceView root;
    NtTextLayout *layout = NULL;
    NtTextTransition *transition = NULL;
    NtTextEffect effect;
    options.position = (NtCellPoint){30, 18};
    options.width = 60;
    if (!options.screen.columns) options.screen = screen;
    const NtByteView text = {words, strlen(words)};
    const NtTextLayoutOptions lo = {
        .width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO},
        .bounds = {.columns = {.min = 0, .max = 60, .bounded = true}, .rows = {.min = 0, .max = UINT32_MAX, .bounded = false}},
        .wrap = NT_WRAP_CLUSTER, .tab_stop = 8};
    NtResult r = nt_frame_create(NULL, screen, &frame);
    if (!r) r = nt_surface_root(frame, &root);
    if (!r) r = nt_surface_fill(&root, (NtCellRect){{0, 0}, screen}, backdrop, 0);
    if (!r) r = nt_text_layout_create_borrowed(NULL, text, &lo, &layout);
    if (!r) r = nt_text_transition_create(NULL, name, seed, text, &options, &transition);
    if (!r) r = nt_text_transition_effect(transition, &effect);
    if (!r) {
        const NtRgba ink = options.ink.alpha ? options.ink : (NtRgba){0x71, 0xc2, 0xbc, 255};
        const NtTextPaintOptions paint = {.base = {.color = {.foreground = ink, .background = {0}}}, .elapsed_us = time, .motion = motion};
        r = nt_text_effect_paint(&root, options.position, layout, &paint, &effect);
    }
    nt_text_transition_destroy(transition);
    nt_text_layout_destroy(layout);
    *result = r;
    if (r) { nt_frame_destroy(frame); return NULL; }
    return frame;
}

static NtFrame *frame_at(const char *name, NtTextTransitionOptions options, NtTimeUs time)
{
    NtResult r;
    NtFrame *frame = paint_at(name, 2030, options, time, NT_MOTION_FULL, &r);
    if (r) fprintf(stderr, "%s at %llu: paint failed (%d)\n", name, (unsigned long long)time, (int)r);
    return frame;
}

static bool same_cell(NtCellView a, NtCellView b)
{
    return a.glyph.count == b.glyph.count && (!a.glyph.count || !memcmp(a.glyph.data, b.glyph.data, a.glyph.count)) &&
           !memcmp(&a.style.foreground, &b.style.foreground, sizeof(NtRgba)) &&
           !memcmp(&a.style.background, &b.style.background, sizeof(NtRgba));
}

/* The number of cells two frames of the screen's size disagree on. */
static size_t differ(const NtFrame *a, const NtFrame *b)
{
    size_t n = 0;
    for (int32_t y = 0; y < (int32_t)screen.rows; ++y)
        for (int32_t x = 0; x < (int32_t)screen.columns; ++x) {
            NtCellView p, q;
            if (nt_frame_cell(a, (NtCellPoint){x, y}, &p) || nt_frame_cell(b, (NtCellPoint){x, y}, &q) || !same_cell(p, q)) ++n;
        }
    return n;
}

static bool is_blank(NtCellView c)
{
    return (c.glyph.count == 0 || (c.glyph.count == 1 && c.glyph.data[0] == ' ')) && !memcmp(&c.style.background, &backdrop, sizeof backdrop);
}

/* Settled: the text's glyphs on row 18 from column 30, every other cell the backdrop. */
static bool settled(const NtFrame *frame)
{
    const size_t n = strlen(words);
    for (int32_t y = 0; y < (int32_t)screen.rows; ++y)
        for (int32_t x = 0; x < (int32_t)screen.columns; ++x) {
            NtCellView c;
            if (nt_frame_cell(frame, (NtCellPoint){x, y}, &c)) return false;
            const bool in_text = y == 18 && x >= 30 && x < 30 + (int32_t)n;
            if (in_text && words[x - 30] != ' ') {
                if (c.glyph.count != 1 || c.glyph.data[0] != words[x - 30]) return false;
            } else if (!is_blank(c)) return false;
        }
    return true;
}

static bool empty(const NtFrame *frame)
{
    for (int32_t y = 0; y < (int32_t)screen.rows; ++y)
        for (int32_t x = 0; x < (int32_t)screen.columns; ++x) {
            NtCellView c;
            if (nt_frame_cell(frame, (NtCellPoint){x, y}, &c) || !is_blank(c)) return false;
        }
    return true;
}

#define LATE 12000000u   /* Long after every stock run has settled. */

static void enumeration(void)
{
    const size_t count = nt_text_transition_count();
    CHECK(count == 36);
    size_t sequenced = 0, trails = 0, travel = 0;
    for (size_t i = 0; i < count; ++i) {
        NtTextTransitionInfo info, other;
        size_t found = 99;
        OK(nt_text_transition_info(i, &info));
        CHECK(info.name && info.name[0] && info.description && strlen(info.description) > 10);
        OK(nt_text_transition_find(info.name, &found));
        CHECK(found == i);
        for (size_t k = 0; k < i; ++k) {
            OK(nt_text_transition_info(k, &other));
            CHECK(strcmp(other.name, info.name) != 0);
        }
        sequenced += info.profile == NT_TEXT_TRANSITION_SEQUENCED;
        trails += info.trails;
        travel += info.source_travel;
    }
    CHECK(sequenced == 18 && trails == 8 && travel == 2);
    NtTextTransitionInfo info;
    size_t index;
    CHECK(nt_text_transition_info(count, &info) == NT_RESULT_OUT_OF_RANGE);
    CHECK(nt_text_transition_info(0, NULL) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_text_transition_find("no-such-transition", &index) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_text_transition_find("text/glyph-rain", &index) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_text_transition_find(NULL, &index) == NT_RESULT_INVALID_ARGUMENT);
    puts("text transition: 36 names, each found by name, described and unique");
}

/* Every transition, both directions and both placements. */
static void runs(void)
{
    const NtTimeUs times[] = {100000, 250000, 400000, 600000, 800000, 1000000, 1300000, 1700000, 2200000};
    size_t moving = 0;
    for (size_t i = 0; i < nt_text_transition_count(); ++i) {
        NtTextTransitionInfo info;
        OK(nt_text_transition_info(i, &info));
        const bool still = !strcmp(info.name, "direct-ink") || !strcmp(info.name, "instant-ink");
        for (int model = 0; model < 2; ++model) {
            NtTextTransitionOptions show = {0}, hide = {0};
            show.model = hide.model = model ? NT_TEXT_TRANSITION_SOURCE_PAINT : NT_TEXT_TRANSITION_CANONICAL;
            hide.hide = true;
            NtFrame *first = frame_at(info.name, show, 0), *last = frame_at(info.name, show, LATE);
            NtFrame *gone = frame_at(info.name, hide, LATE), *held = frame_at(info.name, hide, 0);
            if (!first || !last || !gone || !held) { ++failures; continue; }
            /* Reveal ends settled; hide ends with nothing drawn and starts settled. */
            if (!settled(last)) { ++failures; fprintf(stderr, "%s (%s): reveal does not end settled\n", info.name, model ? "paint" : "canonical"); }
            if (!empty(gone)) { ++failures; fprintf(stderr, "%s (%s): hide does not end empty\n", info.name, model ? "paint" : "canonical"); }
            if (still) {
                /* All at once: settled from the first frame, and gone from the first frame when hiding.
                 * Source paint's ink drifts in hue with the clock, so only the glyphs hold still there. */
                if ((model ? !settled(first) : differ(first, last) != 0) || !empty(held)) {
                    ++failures;
                    fprintf(stderr, "%s (%s): not all at once: %zu cells change, hide %s\n", info.name, model ? "paint" : "canonical",
                            differ(first, last), empty(held) ? "empty" : "not empty");
                }
            } else {
                CHECK(differ(first, last) > 0);
                CHECK(settled(held) || differ(held, gone) > 0);
                bool between = false;
                for (size_t t = 0; t < sizeof times / sizeof *times && !between; ++t) {
                    NtFrame *mid = frame_at(info.name, show, times[t]);
                    between = mid && differ(mid, first) > 0 && differ(mid, last) > 0;
                    nt_frame_destroy(mid);
                }
                if (!between) { ++failures; fprintf(stderr, "%s (%s): no frame between start and end\n", info.name, model ? "paint" : "canonical"); }
                moving += between;
            }
            /* local holds the text settled and visible, even while hiding; canonical echo
             * trails still draw while a cluster runs, so they are turned off here. */
            NtTextTransitionOptions local = hide;
            local.local = true;
            local.set = NT_TEXT_TRANSITION_SET_TRAILS;
            NtFrame *steady = frame_at(info.name, local, 300000);
            if (!steady || !settled(steady)) { ++failures; fprintf(stderr, "%s (%s): local is not settled\n", info.name, model ? "paint" : "canonical"); }
            nt_frame_destroy(steady);
            if (info.trails && info.profile == NT_TEXT_TRANSITION_SEQUENCED && !model) {
                local.set = 0;
                NtFrame *echoes = frame_at(info.name, local, 300000);
                CHECK(echoes && !settled(echoes));
                nt_frame_destroy(echoes);
            }
            /* Reduced motion settles at once. */
            NtResult r;
            NtFrame *reduced = paint_at(info.name, 2030, show, 0, NT_MOTION_REDUCED, &r);
            CHECK(reduced && settled(reduced));
            nt_frame_destroy(reduced);
            nt_frame_destroy(first);
            nt_frame_destroy(last);
            nt_frame_destroy(gone);
            nt_frame_destroy(held);
        }
    }
    CHECK(moving == 68);
    printf("text transition: all 36 reveal to settled text and hide to nothing, in both placements; %zu runs move between\n", moving);
}

/* A parameter that changes the frame at a mid time. */
static size_t changes(const char *name, NtTextTransitionOptions a, NtTextTransitionOptions b, NtTimeUs time)
{
    NtFrame *x = frame_at(name, a, time), *y = frame_at(name, b, time);
    const size_t n = x && y ? differ(x, y) : 0;
    nt_frame_destroy(x);
    nt_frame_destroy(y);
    return n;
}

static void parameters(void)
{
    const NtTextTransitionOptions stock = {0};
    /* Stagger moves every moving transition. */
    for (size_t i = 0; i < nt_text_transition_count(); ++i) {
        NtTextTransitionInfo info;
        OK(nt_text_transition_info(i, &info));
        if (!strcmp(info.name, "direct-ink") || !strcmp(info.name, "instant-ink")) continue;
        NtTextTransitionOptions slow = stock;
        slow.set = NT_TEXT_TRANSITION_SET_STAGGER;
        slow.stagger_us = 90000;
        if (!changes(info.name, stock, slow, 500000)) { ++failures; fprintf(stderr, "%s: stagger changes nothing\n", info.name); }
    }
    /* Seed. */
    NtResult r;
    NtFrame *a = paint_at("glyph-rain", 1, stock, 500000, NT_MOTION_FULL, &r), *b = paint_at("glyph-rain", 2, stock, 500000, NT_MOTION_FULL, &r);
    CHECK(a && b && differ(a, b) > 0);
    nt_frame_destroy(a);
    nt_frame_destroy(b);
    /* An explicit zero is a value: no jitter differs from the stock 360 ms. */
    NtTextTransitionOptions o = stock;
    o.set = NT_TEXT_TRANSITION_SET_JITTER;
    CHECK(changes("ink-dissolve", stock, o, 400000) > 0);
    /* Distance, alphabet, trails, hue spread, ink, easing, order and delay. */
    o = stock; o.set = NT_TEXT_TRANSITION_SET_DISTANCE; o.distance = 4;
    CHECK(changes("glyph-rain", stock, o, 500000) > 0);
    o = stock; o.alphabet = (NtByteView){"#*+", 3};
    CHECK(changes("cipher-resolve", stock, o, 500000) > 0);
    o = stock; o.set = NT_TEXT_TRANSITION_SET_TRAILS; o.trail_length = 6;
    CHECK(changes("comet-stitch", stock, o, 500000) > 0);
    o = stock; o.set = NT_TEXT_TRANSITION_SET_HUE_SPREAD; o.hue_spread = -200;
    CHECK(changes("comet-stitch", stock, o, 500000) > 0);
    o = stock; o.ink = (NtRgba){0xd9, 0xa4, 0x80, 255};
    CHECK(changes("velvet-dissolve", stock, o, 500000) > 0);
    o = stock; o.easing = NT_TEXT_TRANSITION_EASE_BACK; o.set = NT_TEXT_TRANSITION_SET_OVERSHOOT; o.overshoot = 2.5;
    CHECK(changes("rising-ink", stock, o, 600000) > 0);
    o = stock; o.random_order = true;
    CHECK(changes("keystep", stock, o, 200000) > 0);
    o = stock; o.reverse_order = true;
    CHECK(changes("keystep", stock, o, 200000) > 0);
    o = stock; o.delay_us = 300000;
    CHECK(changes("velvet-dissolve", stock, o, 400000) > 0);
    o = stock; o.model = NT_TEXT_TRANSITION_SOURCE;
    CHECK(changes("glyph-fall", stock, o, 700000) > 0);
    CHECK(changes("glyph-rain", stock, o, 700000) == 0);
    puts("text transition: stagger moves all 34 moving transitions; seed, jitter 0, distance, alphabet, trails, hue, ink, easing, order, delay and model change frames");
}

static unsigned ink_calls;
static NtResult red_ink(void *user, const NtTextTransitionInkSample *s, NtRgba *color, double *alpha)
{
    (void)user;
    (void)alpha;
    ++ink_calls;
    if (s->model != NT_TEXT_TRANSITION_CANONICAL && s->model != NT_TEXT_TRANSITION_SOURCE_PAINT) return NT_RESULT_INVALID_ARGUMENT;
    *color = (NtRgba){255, 0, 0, 255};
    return NT_RESULT_OK;
}

static void ink_hook(void)
{
    for (int model = 0; model < 2; ++model) {
        NtTextTransitionOptions o = {0};
        o.model = model ? NT_TEXT_TRANSITION_SOURCE_PAINT : NT_TEXT_TRANSITION_CANONICAL;
        o.ink_at = red_ink;
        ink_calls = 0;
        NtFrame *f = frame_at("velvet-dissolve", o, LATE);
        CHECK(f && ink_calls > 0);
        NtCellView c;
        CHECK(f && nt_frame_cell(f, (NtCellPoint){30, 18}, &c) == NT_RESULT_OK && c.glyph.data[0] == 'N' &&
              c.style.foreground.red == 255 && c.style.foreground.green == 0);
        nt_frame_destroy(f);
    }
    /* The public callbacks are the effect's own and can be wrapped. */
    NtTextTransition *t;
    NtTextEffect e;
    OK(nt_text_transition_create(NULL, "comet-stitch", 1, (NtByteView){"ab", 2}, NULL, &t));
    OK(nt_text_transition_effect(t, &e));
    CHECK(e.transform == nt_text_transition_transform && e.schedule_hook == nt_text_transition_schedule && e.context == t &&
          e.trails.count == 2 && e.visibility == NT_TEXT_REVEAL && e.ink == NT_TEXT_INK_FLATTEN && e.transform_all);
    nt_text_transition_destroy(t);
    NtRgba out;
    OK(nt_text_transition_hue((NtRgba){0x71, 0xc2, 0xbc, 255}, 0, &out));
    CHECK(out.red == 0x71 && out.green == 0xc2 && out.blue == 0xbc);
    OK(nt_text_transition_hue((NtRgba){0x71, 0xc2, 0xbc, 255}, 120, &out));
    CHECK(out.red != 0x71 || out.green != 0xc2);
    OK(nt_text_transition_wheel(.83, .1, 0, &out));
    NtRgba later;
    OK(nt_text_transition_wheel(.83, .1, 180.4, &later));
    CHECK(memcmp(&out, &later, sizeof out) != 0);
    OK(nt_text_transition_wheel(.83, .1, 359.6, &later));
    CHECK(!memcmp(&out, &later, sizeof out));   /* Whole degrees: 359.6 rounds to 360, which is 0. */
    CHECK(nt_text_transition_wheel(1.1, .1, 0, &out) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_text_transition_wheel(.5, .5, 0, &out) == NT_RESULT_INVALID_ARGUMENT);
    puts("text transition: an ink hook recolors every pose in both placements; the callbacks, hue and wheel are public");
}

static NtResult made(const char *name, const NtTextTransitionOptions *o)
{
    NtTextTransition *t = NULL;
    const NtResult r = nt_text_transition_create(NULL, name, 1, (NtByteView){"abc", 3}, o, &t);
    nt_text_transition_destroy(t);
    return r;
}

static void refusals(void)
{
    NtTextTransitionOptions o = {0};
    CHECK(made("nope", NULL) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(made(NULL, NULL) == NT_RESULT_INVALID_ARGUMENT);
    OK(made("glyph-rain", NULL));
    OK(made("glyph-rain", &o));
#define REFUSED(assign, expected) do { o = (NtTextTransitionOptions){0}; assign; CHECK(made("glyph-rain", &o) == (expected)); } while (0)
    REFUSED(o.distance = 101, NT_RESULT_OUT_OF_RANGE);
    REFUSED(o.scatter = -1, NT_RESULT_OUT_OF_RANGE);
    REFUSED(o.variation = 2.5, NT_RESULT_OUT_OF_RANGE);
    REFUSED(o.wind = NAN, NT_RESULT_OUT_OF_RANGE);
    REFUSED(o.overshoot = 4, NT_RESULT_OUT_OF_RANGE);
    REFUSED(o.cycles = 51, NT_RESULT_OUT_OF_RANGE);
    REFUSED(o.scramble_hz = 121, NT_RESULT_OUT_OF_RANGE);
    REFUSED(o.hue_spread = 361, NT_RESULT_OUT_OF_RANGE);
    REFUSED(o.duration_us = 60000001, NT_RESULT_OUT_OF_RANGE);
    REFUSED(o.stagger_us = 10000001, NT_RESULT_OUT_OF_RANGE);
    REFUSED(o.trail_length = 9, NT_RESULT_OUT_OF_RANGE);
    REFUSED(o.batch = 129, NT_RESULT_OUT_OF_RANGE);
    REFUSED(o.easing = (NtTextTransitionEasing)10, NT_RESULT_INVALID_ARGUMENT);
    REFUSED(o.model = (NtTextTransitionModel)4, NT_RESULT_INVALID_ARGUMENT);
    REFUSED(o.set = 1u << 12, NT_RESULT_INVALID_ARGUMENT);
    REFUSED(o.alphabet = ((NtByteView){NULL, 3}), NT_RESULT_INVALID_ARGUMENT);
    REFUSED(o.ink_user = &o, NT_RESULT_INVALID_ARGUMENT);
    char *letters = malloc(258);
    memset(letters, 'x', 257);
    letters[257] = 0;
    REFUSED(o.alphabet = ((NtByteView){letters, 257}), NT_RESULT_OUT_OF_RANGE);
    REFUSED(o.alphabet = ((NtByteView){letters, 256}), NT_RESULT_OK);
    free(letters);
#undef REFUSED
    const size_t long_text = 65537;
    char *text = malloc(long_text);
    memset(text, 'a', long_text);
    NtTextTransition *t = NULL;
    CHECK(nt_text_transition_create(NULL, "glyph-rain", 1, (NtByteView){text, long_text}, NULL, &t) == NT_RESULT_OUT_OF_RANGE && !t);
    OK(nt_text_transition_create(NULL, "glyph-rain", 1, (NtByteView){text, long_text - 1}, NULL, &t));
    nt_text_transition_destroy(t);
    free(text);
    CHECK(nt_text_transition_create(NULL, "glyph-rain", 1, (NtByteView){"a", 1}, NULL, NULL) == NT_RESULT_INVALID_ARGUMENT);
    CHECK(nt_text_transition_effect(NULL, &(NtTextEffect){0}) == NT_RESULT_INVALID_ARGUMENT);
    puts("text transition: unknown names, out-of-range and malformed options and oversized text are refused");
}

/* ---- the scene field ---- */

static NtResult command(NtScene *scene, const char *json) { return nt_scene_command(scene, (NtByteView){json, strlen(json)}); }

static NtScene *scene_with(const char *transition, const char *options)
{
    NtScene *scene;
    if (nt_scene_create(NULL, NULL, &scene) || nt_scene_register_stock(scene)) return NULL;
    char doc[2048];
    const bool own_screen = strstr(options, "\"screen\"") != NULL;
    snprintf(doc, sizeof doc,
             "[{\"op\":\"panel\",\"id\":\"screen\",\"fill\":\"#101319\"},"
             "{\"op\":\"text-effect\",\"id\":\"run\",\"parent\":\"screen\",\"text\":\"%s\","
             "\"layout\":{\"columns\":{\"min\":0,\"max\":60,\"bounded\":true},\"rows\":{\"min\":0,\"max\":4294967295},"
             "\"wrap\":\"cluster\",\"tabStop\":8},\"position\":{\"x\":30,\"y\":18},\"foreground\":\"#71c2bc\","
             "\"transition\":\"%s\",\"transitionOptions\":{%s%s%s}}]",
             words, transition, own_screen ? "" : "\"screen\":{\"columns\":120,\"rows\":40}",
             options[0] && !own_screen ? "," : "", options);
    if (command(scene, doc)) {
        fprintf(stderr, "scene refused %s: %s\n", transition, nt_scene_error(scene));
        nt_scene_destroy(scene);
        return NULL;
    }
    return scene;
}

static size_t scene_differs(NtScene *scene, const char *name, uint32_t seed, NtTextTransitionOptions options, NtTimeUs time)
{
    const NtFrame *view;
    NtResult r;
    if (nt_scene_advance(scene, time, NT_MOTION_FULL) || nt_scene_render(scene, screen, &view)) return SIZE_MAX;
    NtFrame *c = paint_at(name, seed, options, time, NT_MOTION_FULL, &r);
    const size_t n = c ? differ(view, c) : SIZE_MAX;
    nt_frame_destroy(c);
    return n;
}

#define S(bit) NT_TEXT_TRANSITION_SET_##bit
static void scene_field(void)
{
    /* One case per member of transitionOptions, on a transition the member
     * shows on: the C frames with the member differ from stock at some time
     * (so the comparison is not vacuous), and the scene paints them exactly. */
    static const struct { const char *name, *json; uint32_t seed; NtTextTransitionOptions c; } cases[] = {
        {"glyph-rain", "", 2030, {0}},
        {"comet-stitch", "", 2030, {0}},
        {"glyph-rain", "\"seed\":77", 77, {0}},
        {"velvet-dissolve", "\"phase\":\"hide\"", 2030, {.hide = true}},
        {"comet-stitch", "\"model\":\"source-paint\"", 2030, {.model = NT_TEXT_TRANSITION_SOURCE_PAINT}},
        {"glyph-fall", "\"model\":\"source\"", 2030, {.model = NT_TEXT_TRANSITION_SOURCE}},
        {"velvet-dissolve", "\"durationUs\":500000", 2030, {.set = S(DURATION), .duration_us = 500000}},
        {"velvet-dissolve", "\"staggerUs\":80000", 2030, {.set = S(STAGGER), .stagger_us = 80000}},
        {"ink-dissolve", "\"jitterUs\":0", 2030, {.set = S(JITTER)}},
        {"velvet-dissolve", "\"delayUs\":200000", 2030, {.delay_us = 200000}},
        {"velvet-dissolve", "\"batchSize\":4", 2030, {.batch = 4}},
        {"glyph-rain", "\"distance\":3", 2030, {.set = S(DISTANCE), .distance = 3}},
        {"glyph-rain", "\"scatter\":30", 2030, {.set = S(SCATTER), .scatter = 30}},
        {"ink-dissolve", "\"variation\":1.5", 2030, {.set = S(VARIATION), .variation = 1.5}},
        {"glyph-fall", "\"wind\":-20", 2030, {.set = S(WIND), .wind = -20}},
        {"elastic-type", "\"overshoot\":2.5", 2030, {.set = S(OVERSHOOT), .overshoot = 2.5}},
        {"satellite-type", "\"cycles\":6", 2030, {.set = S(CYCLES), .cycles = 6}},
        {"cipher-resolve", "\"scrambleHz\":60", 2030, {.set = S(SCRAMBLE), .scramble_hz = 60}},
        {"comet-stitch", "\"hueSpread\":-200", 2030, {.set = S(HUE_SPREAD), .hue_spread = -200}},
        {"comet-stitch", "\"trailLength\":6", 2030, {.set = S(TRAILS), .trail_length = 6}},
        {"rising-ink", "\"easing\":\"bounce\"", 2030, {.easing = NT_TEXT_TRANSITION_EASE_BOUNCE}},
        {"cipher-resolve", "\"alphabet\":\"#*+\"", 2030, {.alphabet = {"#*+", 3}}},
        {"keystep", "\"reverseOrder\":true", 2030, {.reverse_order = true}},
        {"keystep", "\"randomOrder\":true", 2030, {.random_order = true}},
        {"velvet-dissolve", "\"phase\":\"hide\",\"local\":true", 2030, {.hide = true, .local = true}},
        {"comet-stitch", "\"model\":\"source-paint\",\"screen\":{\"columns\":20,\"rows\":30}", 2030,
         {.model = NT_TEXT_TRANSITION_SOURCE_PAINT, .screen = {20, 30}}},
    };
    const size_t count = sizeof cases / sizeof *cases;
    const NtTimeUs times[] = {0, 150000, 400000, 750000, 1300000, 3000000};
    const size_t steps = sizeof times / sizeof *times;
    size_t frames = 0, shown = 0;
    for (size_t k = 0; k < count; ++k) {
        bool visible = !cases[k].json[0] || cases[k].seed != 2030;
        for (size_t t = 0; t < steps && !visible; ++t) {
            NtTextTransitionOptions stock = {0};
            stock.model = cases[k].c.model == NT_TEXT_TRANSITION_SOURCE_PAINT && cases[k].c.screen.columns ? NT_TEXT_TRANSITION_SOURCE_PAINT
                                                                                                              : NT_TEXT_TRANSITION_CANONICAL;
            visible = changes(cases[k].name, stock, cases[k].c, times[t]) > 0;
        }
        if (!visible) { ++failures; fprintf(stderr, "scene case %s %s: the option changes nothing\n", cases[k].name, cases[k].json); }
        shown += visible;
        NtScene *scene = scene_with(cases[k].name, cases[k].json);
        CHECK(scene != NULL);
        if (!scene) continue;
        for (size_t t = 0; t < steps; ++t) {
            const size_t n = scene_differs(scene, cases[k].name, cases[k].seed, cases[k].c, times[t]);
            if (n) { ++failures; fprintf(stderr, "scene %s %s at %llu: %zu cells differ from the C call\n", cases[k].name, cases[k].json, (unsigned long long)times[t], n); }
            frames += !n;
        }
        nt_scene_destroy(scene);
    }
    CHECK(frames == count * steps && shown == count);
#undef S
    /* A realization that fails (an alphabet the field accepts but the
     * transition refuses) rolls back: the element keeps painting the
     * transition it had, from memory kept for that realization, and the
     * same update with a valid alphabet then takes effect. */
    NtScene *kept = scene_with("comet-stitch", "\"trailLength\":4");
    CHECK(kept != NULL);
    if (kept) {
        const NtTextTransitionOptions trails = {.set = NT_TEXT_TRANSITION_SET_TRAILS, .trail_length = 4};
        CHECK(scene_differs(kept, "comet-stitch", 2030, trails, 400000) == 0);
        char update[512];
        snprintf(update, sizeof update, "{\"op\":\"text-effect\",\"id\":\"run\",\"transitionOptions\":{\"trailLength\":4,\"alphabet\":\"%0257d\"}}", 0);
        CHECK(command(kept, update) != NT_RESULT_OK);
        CHECK(scene_differs(kept, "comet-stitch", 2030, trails, 400000) == 0);
        CHECK(scene_differs(kept, "comet-stitch", 2030, trails, 700000) == 0);
        OK(command(kept, "{\"op\":\"text-effect\",\"id\":\"run\",\"transition\":\"glyph-rain\",\"transitionOptions\":{\"seed\":5}}"));
        CHECK(scene_differs(kept, "glyph-rain", 5, (NtTextTransitionOptions){0}, 700000) == 0);
        CHECK(scene_differs(kept, "comet-stitch", 2030, trails, 700000) > 0);
        nt_scene_destroy(kept);
    }
    /* Refusals: an unknown name, an option out of range, transition with effect, options without transition. */
    NtScene *scene;
    OK(nt_scene_create(NULL, NULL, &scene));
    OK(nt_scene_register_stock(scene));
    CHECK(command(scene, "{\"op\":\"text-effect\",\"id\":\"a\",\"text\":\"x\",\"transition\":\"no-such\"}") != NT_RESULT_OK);
    CHECK(command(scene, "{\"op\":\"text-effect\",\"id\":\"a\",\"text\":\"x\",\"transition\":\"glyph-rain\",\"transitionOptions\":{\"distance\":101}}") != NT_RESULT_OK);
    CHECK(command(scene, "{\"op\":\"text-effect\",\"id\":\"a\",\"text\":\"x\",\"transition\":\"glyph-rain\",\"effect\":{\"seed\":1}}") != NT_RESULT_OK);
    CHECK(strstr(nt_scene_error(scene), "transition") != NULL);
    CHECK(command(scene, "{\"op\":\"text-effect\",\"id\":\"a\",\"text\":\"x\",\"transitionOptions\":{\"seed\":1}}") != NT_RESULT_OK);
    OK(command(scene, "{\"op\":\"text-effect\",\"id\":\"a\",\"text\":\"x\",\"transition\":\"glyph-rain\"}"));
    /* The help lists every name, in the SDK's order. */
    NtJsonWriter *writer;
    OK(nt_json_writer_create(NULL, 0, &writer));
    OK(nt_scene_help(scene, writer));
    const NtByteView help = nt_json_writer_view(writer);
    char *text = malloc(help.count + 1);
    memcpy(text, help.data, help.count);
    text[help.count] = 0;
    const char *choices = strstr(text, "\"direct-ink\",\"ink-dissolve\"");
    CHECK(choices != NULL);
    for (size_t i = 0; choices && i < nt_text_transition_count(); ++i) {
        NtTextTransitionInfo info;
        OK(nt_text_transition_info(i, &info));
        const size_t n = strlen(info.name);
        CHECK(choices[0] == '"' && !strncmp(choices + 1, info.name, n) && choices[n + 1] == '"');
        choices += n + 2 + (choices[n + 2] == ',');
    }
    free(text);
    nt_json_writer_destroy(writer);
    nt_scene_destroy(scene);
    printf("text transition: the scene field paints the C call's frames (%zu of %zu, %zu cases, each option shown), refuses bad input, "
           "and help lists all 36 names in order\n", frames, count * steps, count);
}

/* The endsUs the scene's info gives for the element "run", or -1. */
static double ends_of(NtScene *scene)
{
    NtJsonWriter *writer;
    NtJson *json = NULL;
    double ends = -1;
    if (nt_json_writer_create(NULL, 0, &writer)) return ends;
    if (!nt_scene_info(scene, writer) && !nt_json_parse(NULL, nt_json_writer_view(writer), NULL, &json, NULL)) {
        const uint32_t elements = nt_json_field(json, 0, "elements");
        for (uint32_t e = nt_json_first(json, elements); e != NT_JSON_NONE; e = nt_json_after(json, elements, e)) {
            const uint32_t at = nt_json_field(json, e, "endsUs");
            const bool run = nt_json_string_equal(json, nt_json_field(json, e, "id"), "run");
            CHECK(run == (at != NT_JSON_NONE));   /* Only a text run ends. */
            if (run && at != NT_JSON_NONE) ends = nt_json_token(json, at)->number;
        }
    }
    nt_json_destroy(json);
    nt_json_writer_destroy(writer);
    return ends;
}

static bool ended_at(NtScene *scene, double time, bool hide)
{
    const NtFrame *frame;
    if (time < 0 || nt_scene_advance(scene, (NtTimeUs)time, NT_MOTION_FULL) || nt_scene_render(scene, screen, &frame)) return false;
    return hide ? empty(frame) : settled(frame);
}

/* Every transition is over at the element's endsUs, which is not the
 * durationUs of one cluster, and not before its last cluster is. */
static NtResult drifting(void *context, const NtTextEffectSample *sample, NtTextPose *pose)
{
    (void)context;
    pose->offset.x = (double)(sample->elapsed_us / 500000 % 3);
    return NT_RESULT_OK;
}

/* Text that is given no doneUs stops asking for frames when it has settled, and until then and after it every picture is
 * the one of a twin that never stops. */
static void scene_rest(void)
{
    static const char *const effects[] = {
        "", "\"spans\":[{\"begin\":2,\"end\":6,\"foreground\":\"#c080ff\"}]",
        "\"effect\":{\"delayUs\":90000,\"durationUs\":300000,\"schedule\":{\"staggerUs\":9000,\"jitterUs\":40000,\"durationVariationUs\":60000},\"visibility\":\"reveal\"}",
        "\"effect\":{\"durationUs\":300000,\"visibility\":\"hide\",\"schedule\":{\"staggerUs\":9000}}",
        "\"effect\":{\"durationUs\":300000,\"glyphs\":{\"kind\":\"scramble\",\"alphabet\":[\"#\",\"%\",\"&\"],\"intervalUs\":30000},\"schedule\":{\"staggerUs\":9000}}",
        "\"effect\":{\"durationUs\":300000,\"glyphs\":{\"kind\":\"flipboard\",\"alphabet\":[\"a\",\"b\",\"c\"],\"intervalUs\":30000,\"rotations\":2},\"schedule\":{\"staggerUs\":9000}}",
        "\"startUs\":400000,\"effect\":{\"durationUs\":300000,\"schedule\":{\"staggerUs\":9000},\"trails\":{\"count\":4,\"spacingUs\":20000,\"decay\":0.6}}",
    };
    const size_t stock = nt_text_transition_count(), own = sizeof effects / sizeof *effects;
    size_t pictures = 0, resting = 0;
    for (size_t i = 0; i < stock + own; ++i) {
        NtScene *twins[2] = {NULL, NULL};
        for (int k = 0; k < 2; ++k) {
            NtTextTransitionInfo info = {0};
            if (i < stock) {
                OK(nt_text_transition_info(i, &info));
                twins[k] = scene_with(info.name, i % 2 ? "\"phase\":\"hide\"" : "");
            } else {
                char doc[1024];
                const char *more = effects[i - stock];
                OK(nt_scene_create(NULL, NULL, &twins[k]));
                OK(nt_scene_register_stock(twins[k]));
                snprintf(doc, sizeof doc, "{\"op\":\"text-effect\",\"id\":\"run\",\"text\":\"still water, 12 lines\",\"foreground\":\"#71c2bc\"%s%s}", more[0] ? "," : "", more);
                OK(command(twins[k], doc));
            }
            CHECK(twins[k] != NULL);
        }
        if (!twins[0] || !twins[1]) continue;
        OK(command(twins[1], "{\"op\":\"text-effect\",\"id\":\"run\",\"doneUs\":86400000000}"));
        const double ends = ends_of(twins[0]);
        CHECK(ends >= 0 && (i >= stock + 2 || i < stock ? ends > 0 : ends == 0));
        bool same = true;
        for (NtTimeUs at = 0; at < (NtTimeUs)ends + 400000; at += 33000) {
            const NtFrame *a, *b;
            for (int k = 0; k < 2; ++k) OK(nt_scene_advance(twins[k], at, NT_MOTION_FULL));
            OK(nt_scene_render(twins[0], screen, &a));
            OK(nt_scene_render(twins[1], screen, &b));
            same = same && !differ(a, b);
            ++pictures;
            const NtDeadline next = nt_tree_next_update(nt_scene_tree(twins[0]));
            if ((double)at >= ends) { CHECK(!next.scheduled); ++resting; }
            else CHECK(next.scheduled);
            CHECK(nt_tree_next_update(nt_scene_tree(twins[1])).scheduled);
        }
        if (!same) fprintf(stderr, "text %zu draws another picture than its twin\n", i);
        CHECK(same);
        /* Other text starts over. */
        OK(command(twins[0], "{\"op\":\"text-effect\",\"id\":\"run\",\"text\":\"other words\"}"));
        const NtFrame *after;
        OK(nt_scene_render(twins[0], screen, &after));
        for (int k = 0; k < 2; ++k) nt_scene_destroy(twins[k]);
    }
    /* Before its start it stands as it begins, and the next frame is due when it starts. */
    NtScene *scene = scene_with("station-board", "\"durationUs\":880000");
    CHECK(scene != NULL);
    if (scene) {
        OK(command(scene, "{\"op\":\"text-effect\",\"id\":\"run\",\"startUs\":2000000}"));
        OK(nt_scene_advance(scene, 100000, NT_MOTION_FULL));
        const NtDeadline next = nt_tree_next_update(nt_scene_tree(scene));
        CHECK(next.scheduled && next.at == 2000000);
        nt_scene_destroy(scene);
    }
    /* A transform of settled clusters that is not a stock transition's can move for ever, so its text is never at rest. */
    for (int all = 0; all < 2; ++all) {
        NtTree *tree;
        NtNodeId node;
        OK(nt_tree_create(NULL, &tree));
        const NtTextEffectViewOptions options = {
            .text = {words, strlen(words)}, .layout = {.width = {.ambiguous = NT_WIDTH_ONE, .emoji = NT_WIDTH_TWO}, .bounds = {.columns = {.max = 60, .bounded = true}, .rows = {.max = 4, .bounded = true}}},
            .effect = {.duration_us = 100000, .transform = drifting, .transform_all = all != 0}};
        OK(nt_text_effect_view_mount(tree, (NtNodeId){0}, (NtMountOptions){0}, &options, &node));
        for (NtTimeUs at = 0; at <= 5000000; at += 500000) OK(nt_tree_tick(tree, at, NT_MOTION_FULL));
        CHECK(nt_tree_next_update(tree).scheduled == (all != 0));
        nt_tree_destroy(tree);
    }
    printf("text at rest: %zu texts draw the pictures of twins that never stop (%zu), and ask for no frame in %zu of them\n", stock + own, pictures, resting);
}

static void scene_end(void)
{
    size_t later = 0, open = 0, whole = 0;
    const size_t count = nt_text_transition_count();
    for (size_t i = 0; i < count; ++i)
        for (int hide = 0; hide < 2; ++hide) {
            NtTextTransitionInfo info;
            OK(nt_text_transition_info(i, &info));
            NtScene *scene = scene_with(info.name, hide ? "\"durationUs\":880000,\"phase\":\"hide\"" : "\"durationUs\":880000");
            CHECK(scene != NULL);
            if (!scene) continue;
            const double ends = ends_of(scene);
            later += ends > 880000;
            open += ends > 0 && !ended_at(scene, ends * .9, hide);
            if (ended_at(scene, ends, hide)) ++whole;
            else fprintf(stderr, "%s (%s) is not over at its endsUs, %.0f\n", info.name, hide ? "hide" : "show", ends);
            nt_scene_destroy(scene);
        }
    CHECK(whole == count * 2 && later > count && open > count);
    /* No stagger, jitter or variation: the run is one cluster long. Its start and delay count. */
    NtScene *scene = scene_with("station-board", "\"durationUs\":880000,\"staggerUs\":0,\"jitterUs\":0,\"variation\":0,\"delayUs\":50000");
    CHECK(scene != NULL);
    if (scene) {
        CHECK(ends_of(scene) == 930000);
        OK(command(scene, "{\"op\":\"text-effect\",\"id\":\"run\",\"startUs\":1000000}"));
        CHECK(ends_of(scene) == 1930000);
        nt_scene_destroy(scene);
    }
    /* An effect as data: its clusters, then the trail behind the last one. */
    OK(nt_scene_create(NULL, NULL, &scene));
    OK(nt_scene_register_stock(scene));
    OK(command(scene, "{\"op\":\"text-effect\",\"id\":\"run\",\"text\":\"abc\",\"effect\":{\"durationUs\":100000,\"schedule\":{\"staggerUs\":10000}}}"));
    CHECK(ends_of(scene) == 120000);
    OK(command(scene, "{\"op\":\"text-effect\",\"id\":\"run\",\"effect\":{\"durationUs\":100000,\"schedule\":{\"staggerUs\":10000},\"trails\":{\"count\":3,\"spacingUs\":5000,\"decay\":0.5}}}"));
    CHECK(ends_of(scene) == 135000);
    OK(command(scene, "{\"op\":\"text-effect\",\"id\":\"run\",\"text\":\"\"}"));
    CHECK(ends_of(scene) == 0);
    nt_scene_destroy(scene);
    printf("text transition: all %zu are over at endsUs, showing and hiding; %zu of %zu later than durationUs\n",
           count, later, count * 2);
}

int main(void)
{
    enumeration();
    runs();
    parameters();
    ink_hook();
    refusals();
    scene_field();
    scene_end();
    scene_rest();
    if (failures) fprintf(stderr, "%d failures\n", failures);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
