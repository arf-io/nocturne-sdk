#ifndef ASSET_LAB_H
#define ASSET_LAB_H

#include <nocturne/paint_sample.h>

#include <stddef.h>
#include <stdint.h>

enum {
    PATTERN_SOLID, PATTERN_LINEAR, PATTERN_DIAGONAL, PATTERN_WAVE, PATTERN_ROTATING_LINEAR, PATTERN_PLASMA,
    PATTERN_CONCENTRIC, PATTERN_MOIRE, PATTERN_AURORA, PATTERN_INTERFERENCE, PATTERN_CHEVRONS, PATTERN_DIAMOND
};

typedef struct SourcePattern {
    uint32_t kind, focus_mode;
    int32_t focus_x_q8, focus_y_q8;
    uint32_t period_ms;
    int32_t saturation_milli, brightness_milli;
    uint32_t speed_falloff_milli, saturation_falloff_milli, brightness_falloff_milli, cell_aspect_milli, scale_q8;
    int32_t angle_milli_degrees, pivot_x_q8, pivot_y_q8;
    uint32_t rotation_period_ms, rotation_mode;
    int32_t swing_milli_degrees, phase_1024;
    uint32_t base_rgb, palette_count, gradient_wrap, interpolation, color_mode;
    int32_t hue_offset_degrees;
    uint32_t motion;
    int32_t origin_x_cells, origin_y_cells;
    uint32_t wave_amplitude_milli, reverse;
    uint32_t palette[32];
} SourcePattern;

void source_pattern_init(void);
void source_pattern_defaults(SourcePattern *pattern);
uint32_t source_pattern_sample(const SourcePattern *pattern, uint64_t time_us, int32_t x_q8, int32_t y_q8);
NtResult source_pattern_paint(void *user, NtPaintSample sample, double index, NtColor *out);

/* Font files built from the example's own glyph designs. */
size_t lab_tdf_font(unsigned char *out, size_t capacity);
size_t lab_ttf_font(unsigned char *out, size_t capacity);

#endif
