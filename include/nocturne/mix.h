#ifndef NOCTURNE_MIX_H
#define NOCTURNE_MIX_H

#include <nocturne/frame.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The rule set every painter that mixes over what is already drawn uses:
 * how a cell reads as one color (flatten) and how a channel moves toward
 * another by a coverage (mix). Every record that carries these rules gives
 * the zero record its own stock meaning, named where the record is.
 *
 * Mix arithmetic for a channel c moving toward t by a coverage a, clamped
 * to 0..1 (not a number is zero), each operation rounded in binary64:
 *   STOCK              the record's own stock; the functions below read
 *                      it as ROUND_NEAREST
 *   ROUND_NEAREST      floor(c + (t - c) * a + 1/2)
 *   ROUND_WEIGHTED     floor(c * (1 - a) + t * a + 1/2)
 *   TRUNCATE_PERMILLE  p = floor(a * 1000 + 1/2), then c + (t - c) * p / 1000
 *                      in integers, the quotient truncated toward zero
 *   LINEAR_LIGHT       decode both channels from sRGB, interpolate, encode,
 *                      then truncate value * 255 + 1/2 into 0..255; alpha
 *                      mixes by ROUND_NEAREST
 *   RATIO_NEAREST      in integers, with the coverage a count p out of the
 *                      rules' scale w: (c * (w - p) + t * p + w / 2) / w,
 *                      w / 2 and the quotient truncated
 *   RATIO_FLOOR        the same without the w / 2
 * All four channels mix. */
typedef enum NtMixRounding {
    NT_MIX_ROUND_STOCK, NT_MIX_ROUND_NEAREST, NT_MIX_ROUND_WEIGHTED, NT_MIX_TRUNCATE_PERMILLE,
    NT_MIX_LINEAR_LIGHT, NT_MIX_RATIO_NEAREST, NT_MIX_RATIO_FLOOR
} NtMixRounding;

/* The coverage of a glyph when its cell flattens to one color.
 *   STOCK        the record's own stock; the functions below read it as
 *                COVERAGE
 *   COVERAGE     a full block covers the cell; an upper or lower half
 *                block one half; braille its raised dots in eighths;
 *                anything else nothing
 *   HALF_BLOCKS  upper, lower, left and right half blocks one half;
 *                anything else, full blocks and braille included, nothing
 *   BACKGROUND   nothing: a cell reads as its background
 * Only a glyph of one scalar is classified. */
typedef enum NtFlatten {
    NT_FLATTEN_STOCK, NT_FLATTEN_COVERAGE, NT_FLATTEN_HALF_BLOCKS, NT_FLATTEN_BACKGROUND
} NtFlatten;

/* How a glyph already in a cell takes part in a mix. Coverage is the share
 * of the cell its ink fills, 0 to 1. Tint marks ink that shades the cell,
 * which a fill tints along with the background. Decorative glyphs survive
 * a fill that erases text. */
typedef struct NtGlyphInk { double coverage; bool tint, decorative; } NtGlyphInk;
/* A custom flatten rule: classify a glyph. */
typedef NtGlyphInk (*NtGlyphInkFn)(void *user, NtByteView glyph);
/* The stock classification: COVERAGE's shares; upper and lower halves and
 * braille tint; space, half blocks, left and right halves and braille are
 * decorative, as is an empty glyph. */
NtGlyphInk nt_glyph_ink(NtByteView glyph);

/* A custom mix rule: the color from moves to toward to by coverage, already
 * divided by the rules' scale and clamped to 0..1. */
typedef NtRgba (*NtMixFn)(void *user, NtRgba from, NtRgba to, double coverage);

/* A zero record is the stock of whatever carries it.
 *   scale     coverage units per whole; zero is one. The RATIO rules need
 *             a whole number of units.
 *   classify  replaces flatten: the glyph's coverage is what it returns.
 *   mix       replaces rounding. */
typedef struct NtMixRules {
    NtMixRounding rounding;
    NtFlatten flatten;
    uint32_t scale;
    NtGlyphInkFn classify;
    NtMixFn mix;
    void *user;
} NtMixRules;

/* Known rounding and flatten. NULL is valid. */
bool nt_mix_rules_valid(const NtMixRules *rules);
/* from moved toward to by coverage / scale under the rules (NULL is the
 * zero record). */
NtRgba nt_rgba_mix(NtRgba from, NtRgba to, double coverage, const NtMixRules *rules);
/* The one opaque color a cell reads as: its background mixed toward its
 * ink by the coverage of its glyph. No coverage is the background and full
 * coverage the ink, whatever the mix. An empty glyph is the background. */
NtRgba nt_glyph_flatten(NtByteView glyph, NtCellStyle style, const NtMixRules *rules);

#ifdef __cplusplus
}
#endif
#endif
