#ifndef NOCTURNE_STAGE_BACKGROUND_H
#define NOCTURNE_STAGE_BACKGROUND_H

#include <nocturne/backdrop.h>
#include <nocturne/pattern_material.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Stage backgrounds (spatial library) --------------------------------
 *
 * A stage background is a pattern field (<nocturne/pattern_material.h>)
 * with ripples spreading from impulses over it, and a twinkling star and
 * nova lattice above, as two backdrop layers (<nocturne/backdrop.h>): a
 * FIELD layer in the record's grid and a PAINT layer over the resolved
 * cells. Every quantity is an integer, as in the pattern material: points
 * in 256ths of a cell (Q8), shares in thousandths, times in whole
 * milliseconds (the view's time, zero when the pattern's motion is off).
 *
 * The field at a sample: the pattern's color at the sample point (whole
 * cells at their corner; half blocks a quarter cell above or below it,
 * side-by-side halves a quarter cell left or right), then, for each live
 * impulse, a ripple: rings `ripple_width` thick spreading at
 * `ripple_speed` / 1000 Q8 units a millisecond (rows counted as
 * pattern.aspect / 1000), `ripple_rings` of them spaced four widths apart,
 * each fading with distance from its crest by a smoothstep, with the
 * impulse's age over its life (`ripple_life_ms`, or `nova_duration_ms` for
 * a nova), by the impulse's strength and `ripple_opacity`, and ring k by
 * 1000 / (1000 + 420 k). The strongest ring mixes the palette color at
 * phase (id mod 1024) + distance * 1024 / pattern.scale over the field.
 *
 * Impulses are the record's own (borrowed while the stage is created; it
 * keeps a copy) and, with stars on and a nonzero nova_chance, novas: the
 * screen is tiled in 32 x 16 cell lattice tiles (offset by the pattern's
 * origin); each tile's nova fires once a `nova_cycle_ms` at a hashed offset
 * and place, with nova_chance / 1000 odds a cycle, and lives
 * nova_duration_ms. At most 512 impulses are live at a time.
 *
 * The paint layer, cell by cell: in the CELLS grid the field's cell takes
 * `ink` as its foreground; in the BRAILLE grid the cell is a braille glyph
 * whose eight dots light where the field's luminance at the dot beats a
 * hashed threshold, in the palette color at the cell's column mixed 48%
 * over the field, on pattern.base. Then a star: a cell whose hash falls
 * under star_density / 1000 (or that is a nova site) twinkles with a
 * period of star_min_ms plus a hashed share of star_range_ms, lit for
 * star_duty / 1000 of it, rising for star_attack / 1000 of that and
 * falling after, both by smoothstep, at most star_peak / 1000; above 6 /
 * 1000 it draws a hashed star glyph in a hashed star color over the cell's
 * background (a half block flattens to the mean of its two colors). A live
 * nova draws over its cell the nova glyph its envelope reaches (rising for
 * 240 / 1000 of its life, falling after) in its star color by that
 * envelope. A star or nova glyph outside the stage's glyph set (printable
 * ASCII, braille, arrows, mathematical operators, box drawing, geometric
 * shapes, U+2726 and U+2727, U+2039 and U+203A, U+00D7, U+00B0, U+00B7,
 * U+2022, U+207A) draws as '?'.
 *
 * Names: one stock background per pattern kind (solid, linear, diagonal,
 * wave, rotating-linear, plasma, concentric, moire, aurora, interference,
 * chevrons, diamond), each the stock record with that kind. */

typedef enum NtStageGrid {
    NT_STAGE_CELLS,             /* whole cells, in the record's ink */
    NT_STAGE_HALVES,            /* upper and lower half blocks */
    NT_STAGE_VERTICAL_HALVES,   /* left and right half blocks */
    NT_STAGE_BRAILLE            /* dithered braille dots */
} NtStageGrid;
typedef enum NtStageImpulseKind { NT_STAGE_RIPPLE, NT_STAGE_NOVA } NtStageImpulseKind;

/* An impulse at (x, y), Q8 cells from the screen's upper left, starting
 * at_ms; strength 0..1000; id selects its palette phase and, for a nova,
 * its star color. */
typedef struct NtStageImpulse {
    int32_t x, y;
    uint64_t at_ms;
    int32_t strength;
    NtStageImpulseKind kind;
    uint32_t id;
} NtStageImpulse;

enum { NT_STAGE_STAR_GLYPHS = 32, NT_STAGE_STAR_COLORS = 32, NT_STAGE_NOVA_GLYPHS = 16, NT_STAGE_IMPULSES = 128 };

/* The record. pattern is the field, and its aspect, scale, base, origin
 * and motion serve the ripples and stars too. Ranges (nt_stage_background_valid
 * refuses others):
 *   pattern                       nt_pattern_material_valid
 *   grid, impulse kinds           their enumerations
 *   star_density, star_duty, star_peak, star_attack, nova_chance,
 *   ripple_opacity, strengths     0..1000
 *   star_min_ms, nova_cycle_ms, nova_duration_ms, ripple_life_ms  1..86400000
 *   star_range_ms                 0..86400000
 *   star_glyph_count              1..32, star_color_count 1..32, nova_glyph_count 1..16
 *   ripple_speed                  0..1000000 (thousandths of a Q8 unit a ms)
 *   ripple_width                  1..1048576 (Q8)
 *   ripple_rings                  0..16
 *   impulse_count                 0..128, impulses non-NULL when nonzero
 *   impulse x, y                  +-2^30; at_ms below 2^53
 * Glyphs are Unicode scalars; colors are read without their alpha. */
typedef struct NtStageBackground {
    NtPatternMaterial pattern;
    NtStageGrid grid;
    NtRgba ink;
    bool stars;
    uint32_t seed;
    int32_t star_density, star_min_ms, star_range_ms, star_duty, star_peak, star_attack;
    uint32_t star_glyphs[NT_STAGE_STAR_GLYPHS];
    uint32_t star_glyph_count;
    NtRgba star_colors[NT_STAGE_STAR_COLORS];
    uint32_t star_color_count;
    int32_t nova_chance, nova_cycle_ms, nova_duration_ms;
    uint32_t nova_glyphs[NT_STAGE_NOVA_GLYPHS];
    uint32_t nova_glyph_count;
    int32_t ripple_speed, ripple_width, ripple_life_ms, ripple_opacity, ripple_rings;
    const NtStageImpulse *impulses;
    size_t impulse_count;
} NtStageBackground;

typedef struct NtStageBackgroundInfo { const char *name, *description; } NtStageBackgroundInfo;

size_t nt_stage_background_count(void);
NtResult nt_stage_background_info(size_t index, NtStageBackgroundInfo *out);
/* The index of a background by name; unknown names are INVALID_ARGUMENT. */
NtResult nt_stage_background_find(const char *name, size_t *index);
/* The named stock record: the pattern material's stock record
 * (nt_pattern_material_defaults) with the name's kind, half blocks, ink
 * #e2d9c9, stars on, seed 7319; star density 38, period 4400 ms plus up to
 * 8200, duty 540, peak 730, attack 340, the 12 star glyphs . · ∙ ⋅ ⠁ ⠂ ⠄ ⡀
 * ⠈ ⠐ ⠠ ⢀ in 6 pale colors; novas at 30 / 1000 a 45 s cycle for 3.6 s, the
 * 5 nova glyphs · ∙ * ✦ ✧; ripples at speed 2560, width 384, life 3.2 s,
 * opacity 280, two rings; no impulses. *out is unchanged on failure. */
NtResult nt_stage_background_stock(const char *name, NtStageBackground *out);
bool nt_stage_background_valid(const NtStageBackground *background);

/* A stage: a background made ready to draw. NULL background is the stock
 * plasma. An invalid record is INVALID_ARGUMENT. */
typedef struct NtStage NtStage;
NtResult nt_stage_create(const NtAllocator *allocator, const NtStageBackground *background, NtStage **out);
void nt_stage_destroy(NtStage *stage);
/* The stage's record (its impulses point into the stage). */
const NtStageBackground *nt_stage_background(const NtStage *stage);

/* The two layers: the field, then the stars. The layers borrow the stage,
 * which must outlive them. The stage keeps the live impulses for the last
 * time and size drawn, so one stage is drawn by one thread at a time. Any
 * formula may be replaced in the layers given, or the layers assembled
 * from these formulas. */
enum { NT_STAGE_LAYERS = 2 };
NtResult nt_stage_layers(NtStage *stage, NtBackdropLayer layers[NT_STAGE_LAYERS]);

/* The formulas; user is the NtStage. The field's scalar is the sampled
 * color itself as 0xRRGGBB, which the color formula unpacks. */
NtResult nt_stage_field_scalar(void *user, const NtBackdropView *view, NtBackdropSample sample, double *out);
NtResult nt_stage_field_color(void *user, const NtBackdropView *view, double scalar, NtRgba *out);
NtResult nt_stage_stars_paint(void *user, const NtBackdropView *view, NtCellLayer *cells);

#ifdef __cplusplus
}
#endif
#endif
