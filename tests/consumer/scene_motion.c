/* Motion leaves of the scene's expression language: a keyframe track and a
 * wave move an element's fields with the scene clock, as data. */
#include <nocturne/color.h>
#include <nocturne/scene.h>

#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition) do { if (!(condition)) { ++failures; fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); } } while (0)

static NtResult command(NtScene *scene, const char *json)
{
    return nt_scene_command(scene, (NtByteView){json, strlen(json)});
}

/* The resolved "value" of the progress element, read from the scene's info. */
static double resolved_value(NtScene *scene, const char *id)
{
    NtJsonWriter *writer;
    if (nt_json_writer_create(NULL, 0, &writer) != NT_RESULT_OK) return NAN;
    double value = NAN;
    NtJson *json = NULL;
    if (nt_scene_info(scene, writer) == NT_RESULT_OK && nt_json_parse(NULL, nt_json_writer_view(writer), NULL, &json, NULL) == NT_RESULT_OK) {
        const uint32_t elements = nt_json_field(json, 0, "elements");
        for (uint32_t at = nt_json_first(json, elements); at != NT_JSON_NONE; at = nt_json_after(json, elements, at)) {
            const uint32_t name = nt_json_field(json, at, "id");
            if (name == NT_JSON_NONE || !nt_json_string_equal(json, name, id)) continue;
            const uint32_t resolved = nt_json_field(json, at, "resolved");
            const uint32_t field = resolved == NT_JSON_NONE ? NT_JSON_NONE : nt_json_field(json, resolved, "value");
            if (field != NT_JSON_NONE) value = nt_json_token(json, field)->number;
        }
        nt_json_destroy(json);
    }
    nt_json_writer_destroy(writer);
    return value;
}

static double at(NtScene *scene, NtTimeUs time, const char *id)
{
    CHECK(nt_scene_advance(scene, time, NT_MOTION_FULL) == NT_RESULT_OK);
    return resolved_value(scene, id);
}

/* A resolved field of an element as JSON text, or "" when absent. */
static void resolved_text(NtScene *scene, const char *id, const char *name, char *out, size_t capacity)
{
    out[0] = 0;
    NtJsonWriter *writer;
    if (nt_json_writer_create(NULL, 0, &writer) != NT_RESULT_OK) return;
    NtJson *json = NULL;
    if (nt_scene_info(scene, writer) == NT_RESULT_OK && nt_json_parse(NULL, nt_json_writer_view(writer), NULL, &json, NULL) == NT_RESULT_OK) {
        const uint32_t elements = nt_json_field(json, 0, "elements");
        for (uint32_t e = nt_json_first(json, elements); e != NT_JSON_NONE; e = nt_json_after(json, elements, e)) {
            const uint32_t ident = nt_json_field(json, e, "id");
            if (ident == NT_JSON_NONE || !nt_json_string_equal(json, ident, id)) continue;
            const uint32_t resolved = nt_json_field(json, e, "resolved");
            const uint32_t field = resolved == NT_JSON_NONE ? NT_JSON_NONE : nt_json_field(json, resolved, name);
            if (field == NT_JSON_NONE) continue;
            const NtByteView span = nt_json_span(json, field);
            snprintf(out, capacity, "%.*s", (int)span.count, span.data);
        }
        nt_json_destroy(json);
    }
    nt_json_writer_destroy(writer);
}

/* The foreground of a frame's cell. */
static NtRgba ink_at(NtScene *scene, int x, int y)
{
    const NtFrame *frame;
    NtCellView cell = {0};
    CHECK(nt_scene_render(scene, (NtCellSize){20, 2}, &frame) == NT_RESULT_OK);
    CHECK(nt_frame_cell(frame, (NtCellPoint){x, y}, &cell) == NT_RESULT_OK);
    return cell.style.foreground;
}

static bool same_rgba(NtRgba a, NtRgba b) { return a.red == b.red && a.green == b.green && a.blue == b.blue && a.alpha == b.alpha; }

/* Whether a resolved color object is in space with these channels and alpha (to 1e-9). */
static bool color_is(const char *text, const char *space, double a, double b, double c, double alpha)
{
    NtJson *json = NULL;
    if (nt_json_parse(NULL, (NtByteView){text, strlen(text)}, NULL, &json, NULL) != NT_RESULT_OK) return false;
    const uint32_t name = nt_json_field(json, 0, "space"), list = nt_json_field(json, 0, "channels"), opacity = nt_json_field(json, 0, "alpha");
    bool ok = name != NT_JSON_NONE && nt_json_string_equal(json, name, space) && list != NT_JSON_NONE && nt_json_token(json, list)->count == 3;
    const double want[3] = {a, b, c};
    int k = 0;
    for (uint32_t at = ok ? nt_json_first(json, list) : NT_JSON_NONE; at != NT_JSON_NONE; at = nt_json_after(json, list, at), ++k)
        ok = ok && nt_json_token(json, at)->type == NT_JSON_NUMBER && fabs(nt_json_token(json, at)->number - want[k]) < 1e-9;
    const double got = opacity == NT_JSON_NONE ? 1.0 : nt_json_token(json, opacity)->number;
    ok = ok && fabs(got - alpha) < 1e-9;
    nt_json_destroy(json);
    return ok;
}

/* A color moves channel by channel: each channel and the alpha of a color
 * object may be an expression, so a track keys a color as it keys a number. */
static void moving_colors(void)
{
    NtScene *scene;
    CHECK(nt_scene_create(NULL, NULL, &scene) == NT_RESULT_OK);
    CHECK(nt_scene_register_stock(scene) == NT_RESULT_OK);
    CHECK(command(scene, "{\"op\":\"box\",\"id\":\"root\",\"kind\":\"column\"}") == NT_RESULT_OK);
    CHECK(command(scene,
        "{\"op\":\"label\",\"id\":\"tint\",\"parent\":\"root\",\"text\":\"Tint\",\"foreground\":{\"space\":\"oklch\",\"channels\":["
        "{\"expression\":{\"track\":{\"keys\":[{\"value\":0.4},{\"atUs\":2000000,\"value\":0.8}]}}},0.12,"
        "{\"expression\":{\"track\":{\"keys\":[{\"value\":30},{\"atUs\":2000000,\"value\":250}]}}}],"
        "\"alpha\":{\"expression\":{\"wave\":{\"shape\":\"square\",\"periodUs\":4000000,\"min\":1,\"max\":0.5}}},\"gamut\":\"clip\"}}") == NT_RESULT_OK);
    char text[256];
    resolved_text(scene, "tint", "foreground", text, sizeof text);
    CHECK(color_is(text, "oklch", 0.4, 0.12, 30, 1) && strstr(text, "\"gamut\":\"clip\""));
    NtRgba want;
    CHECK(nt_color_to_rgba((NtColor){NT_COLOR_OKLCH, {0.4, 0.12, 30, 0}, 1}, NT_GAMUT_CLIP, &want) == NT_RESULT_OK);
    CHECK(same_rgba(ink_at(scene, 0, 0), want));
    /* Half way: both tracks halfway, the square wave still at its minimum. */
    CHECK(nt_scene_advance(scene, 1000000, NT_MOTION_FULL) == NT_RESULT_OK);
    resolved_text(scene, "tint", "foreground", text, sizeof text);
    CHECK(color_is(text, "oklch", 0.6, 0.12, 140, 1));
    CHECK(nt_color_to_rgba((NtColor){NT_COLOR_OKLCH, {0.6, 0.12, 140, 0}, 1}, NT_GAMUT_CLIP, &want) == NT_RESULT_OK);
    NtRgba got = ink_at(scene, 0, 0);
    CHECK(abs(got.red - want.red) <= 1 && abs(got.green - want.green) <= 1 && abs(got.blue - want.blue) <= 1);
    /* At 3 s the tracks hold their last keys and the wave is at its maximum, 0.5. */
    CHECK(nt_scene_advance(scene, 3000000, NT_MOTION_FULL) == NT_RESULT_OK);
    resolved_text(scene, "tint", "foreground", text, sizeof text);
    CHECK(color_is(text, "oklch", 0.8, 0.12, 250, 0.5));
    CHECK(nt_color_to_rgba((NtColor){NT_COLOR_OKLCH, {0.8, 0.12, 250, 0}, 0.5}, NT_GAMUT_CLIP, &want) == NT_RESULT_OK);
    CHECK(same_rgba(ink_at(scene, 0, 0), want));

    /* A list of colors moves item by item. */
    CHECK(command(scene,
        "{\"op\":\"color-reduction\",\"id\":\"few\",\"parent\":\"root\",\"colors\":[\"#000000\",{\"space\":\"srgb\",\"channels\":[1,"
        "{\"expression\":{\"track\":{\"keys\":[{\"atUs\":3000000,\"value\":0},{\"atUs\":5000000,\"value\":1}]}}},1]}]}") == NT_RESULT_OK);
    CHECK(nt_scene_advance(scene, 4000000, NT_MOTION_FULL) == NT_RESULT_OK);
    resolved_text(scene, "few", "colors", text, sizeof text);
    CHECK(!strncmp(text, "[\"#000000\",", 11) && strlen(text) > 12);
    if (strlen(text) > 12) text[strlen(text) - 1] = 0;         /* the second item, without the list's bracket */
    CHECK(color_is(text + 11, "srgb", 1, 0.5, 1, 1));
    CHECK(command(scene, "{\"op\":\"remove\",\"id\":\"few\"}") == NT_RESULT_OK);

    /* Refused, changing nothing: a channel that is text, an expression that
     * does not compile, a wrong channel count, and a moving color in a
     * resource, whose fields hold still. At 4 s the square wave is back at 1. */
    static const char *const refused[] = {
        "{\"op\":\"label\",\"id\":\"tint\",\"foreground\":{\"space\":\"oklch\",\"channels\":[\"a\",0.1,{\"expression\":{\"time\":\"s\"}}]}}",
        "{\"op\":\"label\",\"id\":\"tint\",\"foreground\":{\"space\":\"oklch\",\"channels\":[0.5,0.1,{\"expression\":{\"wave\":{\"periodUs\":0}}}]}}",
        "{\"op\":\"label\",\"id\":\"tint\",\"foreground\":{\"space\":\"cmyk\",\"channels\":[0.5,0.1,{\"expression\":{\"time\":\"s\"}}]}}",
        "{\"op\":\"label\",\"id\":\"tint\",\"foreground\":{\"space\":\"lab\",\"channels\":[0.5,0.1,{\"expression\":{\"time\":\"s\"}}]}}",
        "{\"op\":\"paint\",\"id\":\"p\",\"stageInk\":\"solid\",\"stageInkOptions\":{\"color\":{\"space\":\"oklch\",\"channels\":[0.5,0.1,{\"expression\":{\"time\":\"s\"}}]}}}",
    };
    for (size_t i = 0; i < sizeof refused / sizeof refused[0]; ++i) {
        CHECK(command(scene, refused[i]) != NT_RESULT_OK);
        resolved_text(scene, "tint", "foreground", text, sizeof text);
        CHECK(color_is(text, "oklch", 0.8, 0.12, 250, 1));
    }
    /* The same paint with a fixed base is accepted: only the motion was refused. */
    CHECK(command(scene, "{\"op\":\"paint\",\"id\":\"p\",\"stageInk\":\"solid\",\"stageInkOptions\":{\"color\":{\"space\":\"oklch\",\"channels\":[0.5,0.1,40]}}}") == NT_RESULT_OK);
    nt_scene_destroy(scene);
}

/* A track takes as many keys as the scene says it does, 64, each with an easing; one more is refused. So is an
 * expression that is itself too long, however many of its tokens are a track's. */
static void check_many_keys(void)
{
    static char text[8192];
    NtScene *scene;
    CHECK(nt_scene_create(NULL, NULL, &scene) == NT_RESULT_OK);
    CHECK(nt_scene_register_stock(scene) == NT_RESULT_OK);
    CHECK(command(scene, "{\"op\":\"box\",\"id\":\"root\",\"kind\":\"column\"}") == NT_RESULT_OK);
    for (int keys = 64; keys <= 65; ++keys) {
        size_t n = (size_t)snprintf(text, sizeof text, "{\"op\":\"progress\",\"id\":\"%s\",\"parent\":\"root\",\"maximum\":100,\"value\":"
                                    "{\"expression\":{\"round\":{\"track\":{\"keys\":[", keys == 64 ? "many" : "x");
        for (int k = 0; k < keys; ++k)
            n += (size_t)snprintf(text + n, sizeof text - n, "%s{\"atUs\":%d,\"value\":%d,\"easing\":\"cubic-in-out\"}", k ? "," : "", k * 100000, k);
        snprintf(text + n, sizeof text - n, "],\"repeat\":\"once\"}}}}}");
        CHECK((command(scene, text) == NT_RESULT_OK) == (keys == 64));
    }
    size_t n = (size_t)snprintf(text, sizeof text, "{\"op\":\"progress\",\"id\":\"x\",\"parent\":\"root\",\"value\":{\"expression\":{\"if\":"
                                "{\"condition\":true,\"then\":{\"track\":{\"keys\":[{\"value\":1}]}},\"else\":{\"literal\":[0");
    for (int k = 0; k < 130; ++k) n += (size_t)snprintf(text + n, sizeof text - n, ",0");
    snprintf(text + n, sizeof text - n, "]}}}}}");
    CHECK(command(scene, text) != NT_RESULT_OK);
    CHECK(isnan(resolved_value(scene, "x")));
    CHECK(resolved_value(scene, "many") == 0);
    CHECK(at(scene, 1000000, "many") == 10);
    CHECK(at(scene, 6300000, "many") == 63);
    CHECK(at(scene, 9000000, "many") == 63);
    nt_scene_destroy(scene);
}

int main(void)
{
    check_many_keys();

    NtScene *scene;
    CHECK(nt_scene_create(NULL, NULL, &scene) == NT_RESULT_OK);
    CHECK(nt_scene_register_stock(scene) == NT_RESULT_OK);
    CHECK(command(scene, "{\"op\":\"box\",\"id\":\"root\",\"kind\":\"column\"}") == NT_RESULT_OK);

    /* A track: holds before its first key, eases between keys, holds after the last. */
    CHECK(command(scene,
        "{\"op\":\"progress\",\"id\":\"a\",\"parent\":\"root\",\"maximum\":100,\"value\":{\"expression\":{\"round\":"
        "{\"track\":{\"keys\":[{\"atUs\":1000000,\"value\":10},{\"atUs\":2000000,\"value\":50,\"easing\":\"step-end\"},"
        "{\"atUs\":3000000,\"value\":90}]}}}}}") == NT_RESULT_OK);
    CHECK(resolved_value(scene, "a") == 10);
    CHECK(at(scene, 500000, "a") == 10);
    CHECK(at(scene, 1500000, "a") == 30);
    CHECK(at(scene, 2000000, "a") == 50);
    CHECK(at(scene, 2500000, "a") == 50);      /* step-end holds until the next key */
    CHECK(at(scene, 3000000, "a") == 90);
    CHECK(at(scene, 9000000, "a") == 90);

    /* Repeats and a start time. */
    CHECK(command(scene,
        "{\"op\":\"progress\",\"id\":\"b\",\"parent\":\"root\",\"maximum\":100,\"value\":{\"expression\":{\"round\":"
        "{\"track\":{\"keys\":[{\"value\":0},{\"atUs\":1000000,\"value\":100}],\"repeat\":\"ping-pong\",\"startUs\":10000000}}}}}") == NT_RESULT_OK);
    CHECK(at(scene, 10250000, "b") == 25);
    CHECK(at(scene, 11250000, "b") == 75);     /* travelling back */
    CHECK(at(scene, 12500000, "b") == 50);

    /* A wave: starts at min, reaches max half a period later; phase is in turns. */
    CHECK(command(scene,
        "{\"op\":\"progress\",\"id\":\"c\",\"parent\":\"root\",\"maximum\":100,\"value\":{\"expression\":{\"round\":"
        "{\"wave\":{\"shape\":\"sine\",\"periodUs\":4000000,\"min\":20,\"max\":80,\"startUs\":12500000}}}}}") == NT_RESULT_OK);
    CHECK(resolved_value(scene, "c") == 20);
    CHECK(at(scene, 13500000, "c") == 50);
    CHECK(at(scene, 14500000, "c") == 80);
    CHECK(command(scene,
        "{\"op\":\"progress\",\"id\":\"d\",\"parent\":\"root\",\"maximum\":100,\"value\":{\"expression\":{\"round\":"
        "{\"wave\":{\"shape\":\"saw\",\"periodUs\":1000000,\"min\":0,\"max\":100,\"phase\":0.25}}}}}") == NT_RESULT_OK);
    CHECK(resolved_value(scene, "d") == 75);   /* 14.5 s: half a period in, plus a quarter turn */

    /* Refused, with the scene unchanged: no keys, descending keys, unknown members, a zero period. */
    static const char *const refused[] = {
        "{\"op\":\"progress\",\"id\":\"x\",\"parent\":\"root\",\"value\":{\"expression\":{\"track\":{\"keys\":[]}}}}",
        "{\"op\":\"progress\",\"id\":\"x\",\"parent\":\"root\",\"value\":{\"expression\":{\"track\":{\"keys\":[{\"atUs\":5,\"value\":1},{\"atUs\":5,\"value\":2}]}}}}",
        "{\"op\":\"progress\",\"id\":\"x\",\"parent\":\"root\",\"value\":{\"expression\":{\"track\":{\"keys\":[{\"value\":1,\"ease\":\"sine\"}]}}}}",
        "{\"op\":\"progress\",\"id\":\"x\",\"parent\":\"root\",\"value\":{\"expression\":{\"track\":{\"keys\":[{\"value\":1}],\"speed\":2}}}}",
        "{\"op\":\"progress\",\"id\":\"x\",\"parent\":\"root\",\"value\":{\"expression\":{\"wave\":{\"periodUs\":0}}}}",
        "{\"op\":\"progress\",\"id\":\"x\",\"parent\":\"root\",\"value\":{\"expression\":{\"wave\":{\"periodUs\":10,\"shape\":\"round\"}}}}",
    };
    for (size_t i = 0; i < sizeof refused / sizeof refused[0]; ++i) {
        CHECK(command(scene, refused[i]) != NT_RESULT_OK);
        CHECK(isnan(resolved_value(scene, "x")));
    }

    /* A snapshot keeps the motion: restored into a new scene it continues from the same time. */
    NtJsonWriter *writer;
    CHECK(nt_json_writer_create(NULL, 0, &writer) == NT_RESULT_OK);
    CHECK(nt_scene_snapshot(scene, writer) == NT_RESULT_OK);
    NtScene *copy;
    CHECK(nt_scene_create(NULL, NULL, &copy) == NT_RESULT_OK);
    CHECK(nt_scene_register_stock(copy) == NT_RESULT_OK);
    CHECK(nt_scene_restore(copy, nt_json_writer_view(writer)) == NT_RESULT_OK);
    CHECK(resolved_value(copy, "c") == 80);
    CHECK(at(copy, 16500000, "c") == 20);
    nt_json_writer_destroy(writer);
    nt_scene_destroy(copy);
    nt_scene_destroy(scene);
    moving_colors();

    if (failures) return 1;
    puts("scene motion: ok");
    return 0;
}
