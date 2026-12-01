/* Every mix choice the scene layer names reaches the rule it names: the
 * mix options' rounding (mix-text) and cell art's base and mix. Each frame
 * cell is checked against the shared functions of <nocturne/mix.h> under
 * the constant the name stands for; text-effect's FLATTEN mix rules and
 * wait's mixed sequence ink likewise. */
#include <nocturne/scene.h>
#include <nocturne/mix.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"scene_mix_choices line %d: %s\n",__LINE__,#condition); exit(EXIT_FAILURE); } } while (0)

static const NtCellStyle under = {.foreground = {0x20, 0x40, 0x60, 255}, .background = {0xc8, 0x0a, 0x00, 255}};
static const NtByteView upper = {"\xe2\x96\x80", 3};

static NtCellView render(const char *const *steps, size_t count)
{
    static NtScene *scene;
    if (scene) nt_scene_destroy(scene);
    CHECK(nt_scene_create(NULL, NULL, &scene) == NT_RESULT_OK && nt_scene_register_stock(scene) == NT_RESULT_OK);
    for (size_t i = 0; i < count; ++i)
        if (nt_scene_command(scene, (NtByteView){steps[i], strlen(steps[i])}) != NT_RESULT_OK) {
            fprintf(stderr, "command failed: %s\n  %s\n", nt_scene_error(scene), steps[i]);
            exit(EXIT_FAILURE);
        }
    CHECK(nt_scene_advance(scene, 0, NT_MOTION_FULL) == NT_RESULT_OK);
    const NtFrame *frame;
    CHECK(nt_scene_render(scene, (NtCellSize){4, 1}, &frame) == NT_RESULT_OK);
    NtCellView cell;
    CHECK(nt_frame_cell(frame, (NtCellPoint){0, 0}, &cell) == NT_RESULT_OK);
    return cell;
}

static int same(NtRgba a, NtRgba b) { return a.red == b.red && a.green == b.green && a.blue == b.blue; }
static NtRgba opaque(NtRgba c) { c.alpha = 255; return c; }

static const char screen[] = "{\"op\":\"box\",\"id\":\"screen\",\"kind\":\"stack\",\"item\":{\"columns\":{\"min\":4,\"max\":4,"
                             "\"bounded\":true},\"rows\":{\"min\":1,\"max\":1,\"bounded\":true}}}";
static const char under_art[] = "{\"op\":\"art\",\"id\":\"under\",\"size\":{\"columns\":1,\"rows\":1},\"cells\":[[9600,2113632,13109760]]}";
static const char under_cell[] = "{\"op\":\"cell-art\",\"id\":\"beneath\",\"parent\":\"screen\",\"art\":\"under\"}";

static void mix_text(void)
{
    static const char *const names[] = {"nearest", "truncate-permille"};
    static const NtMixRounding rules[] = {NT_MIX_ROUND_NEAREST, NT_MIX_TRUNCATE_PERMILLE};
    NtRgba seen[2];
    for (int i = 0; i < 2; ++i) {
        char text[512];
        snprintf(text, sizeof text, "{\"op\":\"mix-text\",\"id\":\"text\",\"parent\":\"screen\",\"text\":\"a\",\"ink\":{\"color\":\"#0064ff\",\"alpha\":0.3335},"
                 "\"scrim\":{\"color\":\"#0064ff\",\"alpha\":0.3335},\"mix\":{\"rounding\":\"%s\"}}", names[i]);
        const char *const steps[] = {screen, under_art, under_cell, text};
        const NtCellView cell = render(steps, 4);
        const NtMixRules r = {.rounding = rules[i]};
        const NtRgba ink = {0, 0x64, 0xff, 255};
        const NtRgba bg = opaque(nt_rgba_mix(nt_glyph_flatten(upper, under, &r), ink, .3335, &r));
        CHECK(cell.glyph.count == 1 && cell.glyph.data[0] == 'a');
        CHECK(same(cell.style.background, bg) && same(cell.style.foreground, opaque(nt_rgba_mix(bg, ink, .3335, &r))));
        seen[i] = cell.style.background;
    }
    CHECK(!same(seen[0], seen[1]));
}

static void cell_art(void)
{
    static const char *const bases[] = {"flatten", "background"}, *const mixes[] = {"encoded", "linear"};
    static const NtFlatten flattens[] = {NT_FLATTEN_COVERAGE, NT_FLATTEN_BACKGROUND};
    static const NtMixRounding roundings[] = {NT_MIX_ROUND_NEAREST, NT_MIX_LINEAR_LIGHT};
    static const char over_art[] = "{\"op\":\"art\",\"id\":\"over\",\"size\":{\"columns\":1,\"rows\":1},\"cells\":[[65,16777215,255]]}";
    NtRgba seen[4];
    for (int b = 0; b < 2; ++b)
        for (int m = 0; m < 2; ++m) {
            char over[256];
            snprintf(over, sizeof over, "{\"op\":\"cell-art\",\"id\":\"top\",\"parent\":\"screen\",\"art\":\"over\",\"opacity\":0.4,\"base\":\"%s\",\"mix\":\"%s\"}",
                     bases[b], mixes[m]);
            const char *const steps[] = {screen, under_art, over_art, under_cell, over};
            const NtCellView cell = render(steps, 5);
            const NtMixRules r = {.rounding = roundings[m], .flatten = flattens[b]};
            const NtRgba base = nt_glyph_flatten(upper, under, &r);
            CHECK(cell.glyph.count == 1 && cell.glyph.data[0] == 'A');
            CHECK(same(cell.style.foreground, nt_rgba_mix(base, (NtRgba){255, 255, 255, 255}, .4, &r)));
            CHECK(same(cell.style.background, nt_rgba_mix(base, (NtRgba){0, 0, 255, 255}, .4, &r)));
            seen[b * 2 + m] = cell.style.background;
        }
    for (int i = 0; i < 4; ++i)
        for (int j = i + 1; j < 4; ++j) CHECK(!same(seen[i], seen[j]));
    /* The packed form is three words a cell: any other count is refused and says so; the right count is taken. */
    NtScene *scene;
    CHECK(nt_scene_create(NULL, NULL, &scene) == NT_RESULT_OK && nt_scene_register_stock(scene) == NT_RESULT_OK);
    static const char *const short_art[] = {
        "{\"op\":\"art\",\"id\":\"packed\",\"size\":{\"columns\":1,\"rows\":1},\"words\":[65]}",
        "{\"op\":\"art\",\"id\":\"packed\",\"size\":{\"columns\":2,\"rows\":1},\"words\":[65,16777215,255]}",
        "{\"op\":\"art\",\"id\":\"packed\",\"size\":{\"columns\":1,\"rows\":1},\"words\":[65,16777215,255,66]}",
    };
    for (size_t i = 0; i < sizeof short_art / sizeof *short_art; ++i) {
        CHECK(nt_scene_command(scene, (NtByteView){short_art[i], strlen(short_art[i])}) != NT_RESULT_OK);
        CHECK(strstr(nt_scene_error(scene), "words") && strstr(nt_scene_error(scene), "Three words a cell"));
    }
    static const char packed[] = "{\"op\":\"art\",\"id\":\"packed\",\"size\":{\"columns\":1,\"rows\":1},\"words\":[65,16777215,255]}";
    CHECK(nt_scene_command(scene, (NtByteView){packed, strlen(packed)}) == NT_RESULT_OK);
    nt_scene_destroy(scene);
}

/* text-effect's effect.mix reaches the FLATTEN ink's rules: the background
 * flatten keeps the beneath cell's background, the stock flatten mixes the
 * half block's ink in. */
static void text_effect_mix(void)
{
    NtRgba seen[2];
    for (int i = 0; i < 2; ++i) {
        char text[512];
        snprintf(text, sizeof text, "{\"op\":\"text-effect\",\"id\":\"text\",\"parent\":\"screen\",\"text\":\"a\",\"foreground\":\"#0064ff\","
                 "\"effect\":{\"visibility\":\"visible\",\"ink\":\"flatten\"%s}}", i ? ",\"mix\":{\"rounding\":\"weighted\",\"flatten\":\"background\"}" : "");
        const char *const steps[] = {screen, under_art, under_cell, text};
        const NtCellView cell = render(steps, 4);
        CHECK(cell.glyph.count == 1 && cell.glyph.data[0] == 'a');
        const NtMixRules r = i ? (NtMixRules){.rounding = NT_MIX_ROUND_WEIGHTED, .flatten = NT_FLATTEN_BACKGROUND} : (NtMixRules){0};
        CHECK(same(cell.style.background, opaque(nt_glyph_flatten(upper, under, &r))));
        seen[i] = cell.style.background;
    }
    CHECK(!same(seen[0], seen[1]));
}

/* wait's sequence and mixed ink: the first frame of the sequence, its ink
 * mixed at inkAlpha over the flattened cell beneath. */
static void wait_ink(void)
{
    static const char wait[] = "{\"op\":\"wait\",\"id\":\"spin\",\"parent\":\"screen\",\"phaseUs\":1000000,\"sequence\":\"xy\","
                               "\"ink\":\"#0064ff\",\"inkAlpha\":0.5}";
    const char *const steps[] = {screen, under_art, under_cell, wait};
    const NtCellView cell = render(steps, 4);
    CHECK(cell.glyph.count == 1 && cell.glyph.data[0] == 'x');
    const NtRgba beneath = opaque(nt_glyph_flatten(upper, under, NULL)), ink = {0, 0x64, 0xff, 255};
    CHECK(same(cell.style.foreground, opaque(nt_rgba_mix(beneath, ink, .5, NULL))));
}

int main(void)
{
    mix_text();
    cell_art();
    text_effect_mix();
    wait_ink();
    puts("scene_mix_choices: every named rule reached");
    return 0;
}
