#ifndef NOCTURNE_SCENE_BACKDROP_H
#define NOCTURNE_SCENE_BACKDROP_H

#include <nocturne/backdrop.h>
#include <nocturne/scene.h>

/* The backdrop layer table and its reader, shared by the scene ops of the
 * spatial library (backdrop, layer-view) and of the simulation library
 * (simulation-view environment): fields, starfields, cells and paints whose
 * formulas are the backdrop-field, -stars, -cells and -paint providers.
 * Defined in scene_spatial.c. */
extern const NtSceneField scene_backdrop_layer_fields[5];
NtResult scene_backdrop_layers(NtSceneContext *c, NtSceneArg list, NtBackdropLayer **out, size_t *count);

#endif
