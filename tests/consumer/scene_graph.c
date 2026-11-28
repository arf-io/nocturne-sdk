#include <nocturne/scene_graph.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr,"scene graph consumer line %d: %s\n",__LINE__,#condition); \
    exit(EXIT_FAILURE); \
} } while (0)

static NtResult run(NtScene *scene, const char *json) { return nt_scene_command(scene,(NtByteView){json,strlen(json)}); }

static size_t inked(NtScene *scene)
{
    const NtFrame *frame;
    CHECK(nt_scene_render(scene,(NtCellSize){40,12},&frame) == NT_RESULT_OK);
    size_t n = 0;
    for (int32_t y = 0; y < 12; y++)
        for (int32_t x = 0; x < 40; x++) {
            NtCellView c;
            CHECK(nt_frame_cell(frame,(NtCellPoint){x,y},&c) == NT_RESULT_OK);
            n += c.glyph.count && c.glyph.data[0] != ' ';
        }
    return n;
}

int main(void)
{
    NtScene *scene;
    CHECK(nt_scene_create(NULL,NULL,&scene) == NT_RESULT_OK && nt_scene_register_stock(scene) == NT_RESULT_OK);
    CHECK(run(scene,"{\"op\":\"graph\",\"id\":\"g\"}") != NT_RESULT_OK);   /* not registered yet */
    CHECK(nt_scene_register_graph(scene) == NT_RESULT_OK);
    CHECK(run(scene,"[{\"op\":\"panel\",\"id\":\"root\",\"fill\":\"#101319\"},"
                    "{\"op\":\"graph\",\"id\":\"g\",\"parent\":\"root\",\"node\":\"#71c2bc\",\"edge\":\"#4a6a70\","
                    "\"background\":\"#101319\",\"layout\":{\"kind\":\"layered\"},"
                    "\"nodes\":[{\"id\":1},{\"id\":2},{\"id\":3}],"
                    "\"edges\":[{\"id\":1,\"source\":1,\"target\":2,\"directed\":true},{\"id\":2,\"source\":1,\"target\":3}],"
                    "\"labels\":[{\"node\":1,\"text\":\"root\"}]}]") == NT_RESULT_OK);
    const size_t before = inked(scene);
    CHECK(before > 0);
    /* Data changes update the same view; an edge to a missing node is refused. */
    CHECK(run(scene,"{\"op\":\"graph\",\"id\":\"g\",\"layout\":{\"kind\":\"radial\"}}") == NT_RESULT_OK);
    CHECK(run(scene,"{\"op\":\"graph\",\"id\":\"g\",\"edges\":[{\"id\":9,\"source\":1,\"target\":42}]}") != NT_RESULT_OK);
    CHECK(run(scene,"{\"op\":\"graph\",\"id\":\"g\",\"nodes\":[{\"id\":0}]}") != NT_RESULT_OK);
    CHECK(inked(scene) > 0);
    nt_scene_destroy(scene);
    puts("scene graph ok");
    return 0;
}
