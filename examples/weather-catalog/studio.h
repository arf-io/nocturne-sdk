#ifndef WEATHER_CATALOG_STUDIO_H
#define WEATHER_CATALOG_STUDIO_H

#include "scene.h"

/* Studio ripples: integer rings in Q8 cell units, coloured by a palette
 * cycled with distance. Shared by pearl-bloom, pressure-shell and silk-tide. */
typedef struct Studio {
    uint32_t seed, duration_ms, speed, width, opacity, rings, aspect, strength, wave_scale;
    uint32_t palette_count, palette[5];
} Studio;

Studio studio_defaults(void);
/* Ring opacity in thousandths at Q8 offset (x, y), and the ring color. */
uint32_t studio_ring(const Studio *studio, uint64_t age_ms, int64_t x, int64_t y);
uint32_t studio_ring_color(const Studio *studio, int64_t x, int64_t y);
/* One tile cell: an upper half block over the two half-cell samples. */
NtLayerCell studio_tile_cell(const Studio *studio, uint64_t age_ms, int x, int y);
/* Fill a tile with the ripple, cell by cell. */
NtResult studio_tile(const Studio *studio, uint64_t age_ms, NtCellLayer *tile);

#endif
