#ifndef NOCTURNE_INTERNAL_GLYPH_SHARE_H
#define NOCTURNE_INTERNAL_GLYPH_SHARE_H

#include <stdbool.h>
#include <stdint.h>

/* The share of its cell a block character fills: half and eighth blocks, shades, quadrants, braille, sextants, octants
 * and wedges. False for any other character. */
bool nt_cell_glyph_share(uint32_t scalar, double *share);

#endif
