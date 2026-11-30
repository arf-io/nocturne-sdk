#ifndef STAGE_SCENE_H
#define STAGE_SCENE_H

/* The scene background of a stage screen: the SDK's stage background
 * (<nocturne/stage_background.h>) set from the example's s.<field> names,
 * and its 16- or 256-colour reduction (<nocturne/color_reduction.h>). */
#include <nocturne/color_reduction.h>
#include <nocturne/stage_background.h>

typedef struct StageScene {
    NtStageBackground background;         /* The stock plasma, then the fields. */
    NtStageImpulse impulses[NT_STAGE_IMPULSES];
    int32_t quantize;                     /* 0 none, 1 ansi16, 2 xterm256. */
    NtStage *stage;
    NtBackdropLayer layers[NT_STAGE_LAYERS];
    NtColorReduction reduction;
} StageScene;

/* The defaults, then one "name=value" field under its config name (the
 * values, or palette, starPalette, glyphs and novaGlyphs as comma lists,
 * or events as x:y:atMs:strength:kind:id items separated by ';'). */
void stage_scene_defaults(StageScene *scene);
int stage_scene_field(StageScene *scene, const char *name, size_t length, const char *value);
/* Make the stage and its layers; the scene must stay put. */
NtResult stage_scene_layers(StageScene *scene);
/* Reduce each frame the tree publishes to the scene's palette, if any. */
NtResult stage_scene_quantize(NtTree *tree, StageScene *scene);

#endif
