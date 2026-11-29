/* Motion leaves of the scene's expression language: a keyframe track and a
 * wave move an element's fields with the scene clock, as data. */
#include <nocturne/scene.h>

#include <math.h>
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

int main(void)
{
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

    if (failures) return 1;
    puts("scene motion: ok");
    return 0;
}
