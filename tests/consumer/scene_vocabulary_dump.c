/* Writes the scene vocabulary of the library (stock and spatial ops) as the JSON of nt_scene_help to the file
 * named on the command line. tools/packs/contents.py reads the op titles from it (test pack_contents_current). */
#include <nocturne/json.h>
#include <nocturne/scene.h>
#include <nocturne/scene_spatial.h>
#include <stdio.h>

int main(int argc, char **argv)
{
    if (argc != 2) { fputs("usage: scene_vocabulary_dump OUT.json\n", stderr); return 2; }
    NtScene *scene = NULL;
    NtJsonWriter *writer = NULL;
    if (nt_scene_create(NULL, NULL, &scene) || nt_scene_register_stock(scene) || nt_scene_register_spatial(scene)
        || nt_json_writer_create(NULL, 0, &writer) || nt_scene_help(scene, writer)) {
        fputs("scene_vocabulary_dump: cannot build the vocabulary\n", stderr);
        return 1;
    }
    const NtByteView view = nt_json_writer_view(writer);
    FILE *f = fopen(argv[1], "wb");
    const int ok = f && fwrite(view.data, 1, view.count, f) == view.count && fclose(f) == 0;
    nt_json_writer_destroy(writer);
    nt_scene_destroy(scene);
    if (!ok) { fprintf(stderr, "scene_vocabulary_dump: cannot write %s\n", argv[1]); return 1; }
    return 0;
}
