#ifndef WEATHER_CATALOG_KINETIC_H
#define WEATHER_CATALOG_KINETIC_H

#include "scene.h"

enum { EMBERS, SPARKS, NOVA, RAIN, SNOW, RIPPLES };

typedef struct Kinetic {
    int kind;
    double count, life_ms, launch, gravity, drag, wind, flicker_hz, trail_ms, branches, segments, jitter,
           core_ms, shockwave, force, brightness, spread, reach;
    uint32_t seed, glyphs[8], glyph_count;
    double start_ms;            /* Event clock origin. */
    double x, y;                /* Event cell position. */
    double weight;
} Kinetic;

Kinetic kinetic_defaults(int kind);
/* One event of the given kind at (x, y), painted with weight. */
NtResult kinetic_event(Kinetic *k, uint32_t event_id, NtTimeUs now, NtCellLayer *layer);

#endif
