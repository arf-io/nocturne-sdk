#include "looks.h"

#include <math.h>

#define RGB(v) ((NtRgba){(uint8_t)((v) >> 16), (uint8_t)((v) >> 8), (uint8_t)(v), 255})

/* The old compact caret breathes: 0x aaa0a2 mixed into the background at
 * 0.25 + 0.15 sin(t / 12000 degrees), 0.4 under reduced motion. */
NtResult prompt_breathe(void *user, NtCaretState *caret)
{
    (void)user;
    caret->tint_alpha = caret->motion == NT_MOTION_FULL ?
        .25 + .15 * sin(fmod((double)caret->now / 12000.0, 360.0) * 3.14159265358979323846 / 180.0) : .4;
    return NT_RESULT_OK;
}

NtResult prompt_header_fill(void *user, NtPaintContext *paint, NtCellSize size)
{
    (void)user;
    return nt_paint_mix_fill(paint, (NtCellRect){{0, 0}, size}, RGB(0x0b1118u), .9, NULL);
}
