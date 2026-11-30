#include "looks.h"

#define RGB(v) ((NtRgba){(uint8_t)((v) >> 16), (uint8_t)((v) >> 8), (uint8_t)(v), 255})

NtResult prompt_header_fill(void *user, NtPaintContext *paint, NtCellSize size)
{
    (void)user;
    return nt_paint_mix_fill(paint, (NtCellRect){{0, 0}, size}, RGB(0x0b1118u), .9, NULL);
}
