#ifndef CATALOG_HOST_H
#define CATALOG_HOST_H

/* What a host of the catalog vocabulary needs: the scene options of the
 * catalog clock, registration, one catalog command (the catalog time op advances the
 * scene), and the screen size the catalog resize op set. */
#include <nocturne/scene.h>

NtSceneOptions catalog_scene_options(void);
/* Stock, spatial and graph vocabularies, every stream the build has, then
 * the catalog vocabulary; or the catalog vocabulary alone over a scene that has
 * the rest already. */
NtResult catalog_register_all(NtScene *scene);
NtResult catalog_register_vocabulary(NtScene *scene);
/* The catalog's default world, before the first command: a catalog scene's seed. */
NtResult catalog_start(NtScene *scene, double seed);
NtResult catalog_command(NtScene *scene, NtByteView json);
NtResult catalog_scene_size(NtScene *scene, NtCellSize *out);
NtResult catalog_coverage(NtScene *scene, NtJsonWriter *out);

#endif
