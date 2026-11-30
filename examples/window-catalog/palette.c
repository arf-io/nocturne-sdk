#include "palette.h"

static uint32_t packed(NtRgba c) { return ((uint32_t)c.red << 16) | ((uint32_t)c.green << 8) | c.blue; }

uint32_t palette_ink(const Palette *palette, double hue)
{
    NtRgba ink = {0, 0, 0, 0};
    (void)nt_window_palette_ink(palette, hue, &ink);
    return packed(ink);
}

uint32_t palette_ramp(const Palette *palette, uint32_t index) { return packed(palette->ramp[index]); }
