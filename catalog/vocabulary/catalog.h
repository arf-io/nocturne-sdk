#ifndef CATALOG_HOST_H
#define CATALOG_HOST_H

/* What a host of the old vocabulary needs: the scene options of the old
 * clock, registration, one old command (the old time op advances the
 * scene), and the screen size the old resize op set. */
#include <nocturne/scene.h>

NtSceneOptions catalog_scene_options(void);
/* Stock, spatial and graph vocabularies, every stream the build has, then
 * the old vocabulary; or the old vocabulary alone over a scene that has
 * the rest already. */
NtResult catalog_register_all(NtScene *scene);
NtResult catalog_register_vocabulary(NtScene *scene);
/* The old default world, before the first command: an old scene's seed. */
NtResult catalog_start(NtScene *scene, double seed);
NtResult catalog_command(NtScene *scene, NtByteView json);
NtResult catalog_scene_size(NtScene *scene, NtCellSize *out);
NtResult catalog_coverage(NtScene *scene, NtJsonWriter *out);

#endif
