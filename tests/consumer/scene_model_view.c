/* The model-view op's camera fields are in radians and bounded the way the
 * component validates them, so a document in degrees is refused with the
 * field named, and the vocabulary says so. */
#include <nocturne/scene.h>
#include <nocturne/scene_spatial.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "scene model view line %d: %s\n", __LINE__, #condition); \
    exit(EXIT_FAILURE); \
} } while (0)
#define OK(call) CHECK((call) == NT_RESULT_OK)

static const char mesh[] =
    "{\"op\":\"mesh\",\"id\":\"m\",\"obj\":\"v 0 1 0\\nv 1 0 1\\nv 1 0 -1\\nv -1 0 0\\nf 1 2 3\\nf 1 3 4\\nf 1 4 2\\nf 2 4 3\\n\"}";

static NtScene *scene_with_mesh(void)
{
    NtScene *scene = NULL;
    OK(nt_scene_create(NULL, NULL, &scene));
    OK(nt_scene_register_stock(scene));
    OK(nt_scene_register_spatial(scene));
    OK(nt_scene_command(scene, (NtByteView){mesh, strlen(mesh)}));
    return scene;
}

static NtResult view(NtScene *scene, const char *fields)
{
    char command[512];
    snprintf(command, sizeof command, "{\"op\":\"model-view\",\"id\":\"v\",\"mesh\":\"m\",%s}", fields);
    return nt_scene_command(scene, (NtByteView){command, strlen(command)});
}

int main(void)
{
    NtScene *scene = scene_with_mesh();
    /* Degrees where radians belong: refused, and the error names the field. */
    CHECK(view(scene, "\"elevation\":18") != NT_RESULT_OK);
    CHECK(strstr(nt_scene_error(scene), "elevation") != NULL);
    CHECK(view(scene, "\"light\":{\"ambient\":35}") != NT_RESULT_OK);
    CHECK(strstr(nt_scene_error(scene), "ambient") != NULL);
    CHECK(view(scene, "\"fieldOfView\":3") != NT_RESULT_OK);
    CHECK(strstr(nt_scene_error(scene), "fieldOfView") != NULL);
    CHECK(view(scene, "\"distance\":-1") != NT_RESULT_OK);
    /* The same view in radians is accepted and draws. */
    OK(view(scene, "\"elevation\":0.32,\"azimuth\":0.6,\"distance\":4.4,\"fieldOfView\":0.9,\"light\":{\"direction\":[0.4,0.8,0.5],\"ambient\":0.35},"
                   "\"tint\":\"#69a9a5\",\"draw\":\"faces-and-wire\",\"wire\":\"#eeedf8\""));
    /* A moving elevation is checked where it resolves: an expression of time
     * that leaves the range is refused when it does. */
    OK(view(scene, "\"elevation\":{\"expression\":{\"multiply\":[{\"time\":\"s\"},0.5]}}"));
    OK(nt_scene_advance(scene, 1000000, NT_MOTION_FULL));
    CHECK(nt_scene_advance(scene, 4000000, NT_MOTION_FULL) != NT_RESULT_OK);
    nt_scene_destroy(scene);

    /* The vocabulary carries the range and the unit. */
    scene = scene_with_mesh();
    NtJsonWriter *writer = NULL;
    OK(nt_json_writer_create(NULL, 0, &writer));
    OK(nt_scene_help(scene, writer));
    const NtByteView help = nt_json_writer_view(writer);
    char *text = malloc(help.count + 1);
    CHECK(text);
    memcpy(text, help.data, help.count);
    text[help.count] = 0;
    const char *op = strstr(text, "\"op\":\"model-view\"");
    CHECK(op);
    const char *elevation = strstr(op, "\"name\":\"elevation\"");
    CHECK(elevation);
    const char *end = strchr(elevation, '}');
    CHECK(end);
    char record[400] = "";
    const size_t n = (size_t)(end - elevation) < sizeof record - 1 ? (size_t)(end - elevation) : sizeof record - 1;
    memcpy(record, elevation, n);
    CHECK(strstr(record, "\"minimum\":-1.57") != NULL);
    CHECK(strstr(record, "\"maximum\":1.57") != NULL);
    CHECK(strstr(record, "radians") != NULL);
    free(text);
    nt_json_writer_destroy(writer);
    nt_scene_destroy(scene);
    puts("scene model view: ok");
    return 0;
}
