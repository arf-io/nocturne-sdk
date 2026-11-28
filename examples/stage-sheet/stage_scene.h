#ifndef STAGE_SCENE_H
#define STAGE_SCENE_H

/* The old source-stage scene background as backdrop layers: a pattern
 * field with ripple impulses, sampled in cells, half blocks or braille,
 * and a twinkling star and nova lattice. The formulas are the old
 * engine's (native/src/source_stage_scene.c); the SDK backdrop supplies
 * the layers, sampling and painting. */
#include <nocturne/backdrop.h>

#include "asset_lab.h"

enum { STAGE_SCENE_VALUES = 54, STAGE_SCENE_EVENTS = 128 };

typedef struct StageScene {
    int32_t values[STAGE_SCENE_VALUES];   /* In the old config order: width, height, pattern, ... reverse. */
    uint32_t palette[32], star_palette[32], glyphs[32], nova_glyphs[16];
    int32_t events[STAGE_SCENE_EVENTS][8];
    uint32_t event_count;
    SourcePattern pattern;                /* Built from the values and palette. */
    /* The impulses live at the last rendered time. */
    int32_t active[512][8];
    uint32_t active_count;
    uint64_t active_time;
    bool active_valid;
    NtBackdropLayer layers[2];
} StageScene;

/* The old defaults, then one "name=value" field under its old config name
 * (values, or palette, starPalette, glyphs and novaGlyphs as comma lists,
 * or events as x:y:atMs:strength:kind:id items separated by ';'). */
void stage_scene_defaults(StageScene *scene);
int stage_scene_field(StageScene *scene, const char *name, size_t length, const char *value);
/* Resolve the pattern and the layers for a screen; the scene must stay put. */
void stage_scene_layers(StageScene *scene, uint32_t width, uint32_t height);
/* Reduce each frame the tree publishes the old way (the scene's quantize 1 or
 * 2) with the SDK's frame post-process, colour map and palette search. */
NtResult stage_scene_quantize(NtTree *tree, const StageScene *scene);
/* The old material palette at a 1024-step phase (main.c). */
uint32_t palette_phase(const SourcePattern *pattern, int64_t phase);

#endif
