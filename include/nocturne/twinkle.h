#ifndef NOCTURNE_TWINKLE_H
#define NOCTURNE_TWINKLE_H

#include <nocturne/base.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Twinkle ---------------------------------------------------------- */

/* How a light's brightness varies with time. Every light has its own
 * period, period_us plus its `variation` share of period_range_us, and
 * starts at its own `phase` of that period.
 *   SINE      floor + (peak - floor) * (1 + sin(2 pi u)) / 2.
 *   PULSE     floor + (peak - floor) * sin(pi u)^exponent: one brief flare
 *             a period. A zero exponent is 8.
 *   ENVELOPE  lit for `duty` of the period, rising for `attack` of the lit
 *             time and falling for the rest; at floor otherwise. A zero
 *             duty is 0.5 and a zero attack 0.35.
 * A zero peak is 1. NONE, or a zero period, is a steady light at 1. */
typedef enum NtTwinkleShape { NT_TWINKLE_NONE, NT_TWINKLE_SINE, NT_TWINKLE_PULSE, NT_TWINKLE_ENVELOPE } NtTwinkleShape;
typedef struct NtTwinkle {
    NtTwinkleShape shape;
    NtTimeUs period_us, period_range_us;
    double floor, peak, exponent, duty, attack;
} NtTwinkle;
bool nt_twinkle_valid(const NtTwinkle *twinkle);
/* The brightness in [0, 1] at `time` of a light with `phase` and
 * `variation` in [0, 1). A NULL or invalid twinkle is 1. `rise`, when not
 * NULL, receives how far the light is from floor (0) toward peak (1). */
double nt_twinkle_level(const NtTwinkle *twinkle, NtTimeUs time, double phase, double variation, double *rise);

/* Stock twinkling cells: a flat sky of stars fixed to the screen. A cell
 * holds a star with probability `density` (zero: 0.03), chosen by an
 * integer hash of seed and the cell. The star draws one of `glyphs`
 * (Unicode scalars; none: a middle dot, a period, a plus and an asterisk)
 * in one of `palette` (none: color, or a pale white), at alpha (zero: 1)
 * times the twinkle. The arrays are borrowed. */
typedef struct NtCellStars {
    uint32_t seed;
    double density;
    const uint32_t *glyphs;
    size_t glyph_count;
    const NtRgba *palette;
    size_t palette_count;
    NtRgba color;
    double alpha;
    NtTwinkle twinkle;
} NtCellStars;
bool nt_cell_stars_valid(const NtCellStars *stars);
/* The star of one cell at `time`: visible is false for an empty cell or a
 * star whose light is out. Any component may call it: a backdrop cell
 * layer does, and so can a shade or a paint hook that wants the same sky. */
NtResult nt_cell_stars_sample(const NtCellStars *stars, NtTimeUs time, int32_t x, int32_t y, bool *visible,
                              uint32_t *scalar, NtRgba *color, double *alpha);

#ifdef __cplusplus
}
#endif
#endif
