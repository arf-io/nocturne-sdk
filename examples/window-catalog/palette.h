/* The original window palette: five OKLCh stops spread over a 2048-step
 * ramp, at a locked lightness and capped chroma, dimmed toward the
 * background, plus a 360-step text ink wheel. Art data of the example. */
#ifndef WINDOW_CATALOG_PALETTE_H
#define WINDOW_CATALOG_PALETTE_H

#include <stdbool.h>
#include <stdint.h>

typedef struct PaletteConfig {
    uint32_t colors[32], count;
    double weights[32];
    uint32_t weight_count;
    uint32_t background, ink;
    bool lock_lightness;
    double lightness, chroma, brightness, hue_offset, feather, text_lightness, text_chroma;
} PaletteConfig;

typedef struct Palette {
    uint32_t ramp[2048], wheel[360];
    double stop_total;
} Palette;

PaletteConfig palette_defaults(void);
void palette_prepare(const PaletteConfig *config, Palette *out);
uint32_t palette_color_at(const Palette *palette, double phase);
uint32_t palette_ink(const Palette *palette, double hue);
/* Fixed-point OKLCh in L/1000, C/10000 and hue/1000 degree units. */
uint32_t palette_oklch(int32_t lightness, int32_t chroma, int32_t hue);

#endif
