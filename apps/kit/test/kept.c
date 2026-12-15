/* nk_scene_render counts the scenes that kept their frame. A bar that moves is painted into the frame the scene
 * already shows, so the same frame comes back: that scene was painted, not kept. */
#include "nk.h"

#include <nocturne/scene.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "line %d: %s\n", __LINE__, #condition); exit(EXIT_FAILURE); \
} } while (0)

static void command(NtScene *scene, const char *text)
{
    CHECK(nt_scene_command(scene, (NtByteView){text, strlen(text)}) == NT_RESULT_OK);
}

int main(void)
{
    const NtCellSize size = {20, 3};
    const NtFrame *first, *second, *third;
    NtScene *scene;
    CHECK(nt_scene_create(NULL, NULL, &scene) == NT_RESULT_OK && nt_scene_register_stock(scene) == NT_RESULT_OK);
    command(scene, "[{\"op\":\"box\",\"id\":\"root\",\"kind\":\"column\",\"item\":{\"growColumns\":true}},"
                   "{\"op\":\"progress\",\"id\":\"bar\",\"parent\":\"root\",\"maximum\":10,\"value\":2}]");
    CHECK(nt_scene_advance(scene, 0, NT_MOTION_FULL) == NT_RESULT_OK);
    CHECK(nk_scene_render(scene, size, &first) == NT_RESULT_OK);
    CHECK(nk_scene_renders(false) == 1 && nk_scene_renders(true) == 0);

    CHECK(nk_scene_render(scene, size, &second) == NT_RESULT_OK);
    CHECK(second == first && nk_scene_renders(false) == 2 && nk_scene_renders(true) == 1);

    command(scene, "{\"op\":\"progress\",\"id\":\"bar\",\"value\":9}");
    CHECK(nk_scene_render(scene, size, &third) == NT_RESULT_OK);
    CHECK(third == second);     /* Painted in place: what makes the frame alone no answer. */
    CHECK(nk_scene_renders(false) == 3 && nk_scene_renders(true) == 1);
    nt_scene_destroy(scene);
    puts("A scene painted in place is counted as painted.");
    return 0;
}
